"""
Automated Python Test Suite for Kernel Simulation Engine & Visualizer Server
Tests thread scheduling, synchronization primitives, concurrent scenarios,
deadlock detection, and HTTP/JSON API endpoints without requiring external servers.
"""

import json
import os
import socketserver
import sys
import threading
import unittest
import urllib.error
import urllib.request

ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
BACKEND_DIR = os.path.join(ROOT_DIR, "backend")
if BACKEND_DIR not in sys.path:
    sys.path.insert(0, BACKEND_DIR)

from kernel_engine import KernelSimulation  # noqa: E402
from server import ThreadingKernelHandler  # noqa: E402


class TestKernelSimulationScheduling(unittest.TestCase):
    def test_cooperative_round_robin_and_completion(self):
        sim = KernelSimulation(scenario_name="cooperative", quantum=4)
        frames = sim.generate_all_frames(max_ticks=250)

        self.assertGreater(len(frames), 0)
        last = frames[-1]
        self.assertEqual(last["event_type"], "SCHED_EXIT")
        self.assertIsNone(last["current_tid"])
        self.assertEqual(last["ready_q"], [])

        yield_events = [f for f in frames if f["event_type"] == "YIELD"]
        self.assertEqual(len(yield_events), 6)

        for tid, thread in last["threads"].items():
            self.assertEqual(thread["state"], "TS_ZOMBIE")
            self.assertEqual(thread["retval"], f"OK_{tid}")

    def test_preemption_quantum_interleaving(self):
        sim = KernelSimulation(scenario_name="preemption", quantum=3)
        frames = sim.generate_all_frames(max_ticks=250)

        last = frames[-1]
        self.assertEqual(last["event_type"], "SCHED_EXIT")

        preemptions = [f for f in frames if f["event_type"] == "PREEMPTION"]
        self.assertGreaterEqual(len(preemptions), 4)

        sem_acquires = [f for f in frames if f["event_type"] == "SEM_ACQUIRE"]
        sem_posts = [f for f in frames if f["event_type"] == "SEM_POST"]
        self.assertGreaterEqual(len(sem_acquires), 1)
        self.assertEqual(len(sem_posts), 2)
        self.assertEqual(last["semaphores"]["sem1"]["value"], 1)

    def test_custom_workload_parameters(self):
        custom = [
            {"name": "Alpha", "burst": 2, "yield_count": 2},
            {"name": "Beta", "burst": 3, "yield_count": 1},
        ]
        sim = KernelSimulation(scenario_name="custom", quantum=2, custom_threads=custom)
        frames = sim.generate_all_frames(max_ticks=200)

        last = frames[-1]
        self.assertEqual(last["event_type"], "SCHED_EXIT")
        self.assertEqual(len(last["threads"]), 2)
        self.assertGreaterEqual(last["context_switches"], 4)


class TestKernelSimulationSynchronization(unittest.TestCase):
    def test_producer_consumer_mutex_and_condvar_invariants(self):
        sim = KernelSimulation(scenario_name="producer_consumer", quantum=4)
        frames = sim.generate_all_frames(max_ticks=250)

        last = frames[-1]
        self.assertEqual(last["event_type"], "SCHED_EXIT")

        produced = [f for f in frames if f["event_type"] == "PRODUCE"]
        consumed = [f for f in frames if f["event_type"] == "CONSUME"]
        self.assertEqual(len(produced), 4)
        self.assertEqual(len(consumed), 4)

        m1 = last["mutexes"]["m1"]
        self.assertFalse(m1["locked"])
        self.assertIsNone(m1["owner"])
        self.assertEqual(m1["waiters"], [])

    def test_join_blocking_and_return_values(self):
        sim = KernelSimulation(scenario_name="join", quantum=4)
        frames = sim.generate_all_frames(max_ticks=250)

        last = frames[-1]
        self.assertEqual(last["event_type"], "SCHED_EXIT")

        join_events = [
            f for f in frames if f["event_type"] in ("JOIN_BLOCK", "JOIN_SUCCESS")
        ]
        self.assertGreaterEqual(len(join_events), 3)

        self.assertEqual(last["threads"][1]["retval"], "ALL_JOINED")
        self.assertEqual(last["threads"][2]["retval"], 55)
        self.assertEqual(last["threads"][3]["retval"], 6765)
        self.assertEqual(last["threads"][4]["retval"], 338350)
        for tid in (2, 3, 4):
            self.assertEqual(last["threads"][tid]["state"], "TS_TERMINATED")

    def test_deadlock_detection_on_non_recursive_mutex(self):
        sim = KernelSimulation(scenario_name="custom", quantum=4, custom_threads=[])
        sim.create_thread(
            "SelfDeadlock",
            [
                {"op": "mutex_lock", "mutex": "m1", "msg": "First lock"},
                {"op": "mutex_lock", "mutex": "m1", "msg": "Recursive lock attempt"},
                {"op": "exit", "retval": "UNREACHABLE", "msg": "Exit"},
            ],
        )
        frames = sim.generate_all_frames(max_ticks=50)
        self.assertEqual(frames[-1]["event_type"], "DEADLOCK")


class TestServerAPIEndpoints(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        socketserver.TCPServer.allow_reuse_address = True
        cls.httpd = socketserver.TCPServer(("127.0.0.1", 0), ThreadingKernelHandler)
        cls.port = cls.httpd.server_address[1]
        cls.thread = threading.Thread(target=cls.httpd.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.httpd.shutdown()
        cls.httpd.server_close()

    def _url(self, path):
        return f"http://127.0.0.1:{self.port}{path}"

    def test_get_scenarios(self):
        with urllib.request.urlopen(self._url("/api/scenarios")) as res:
            self.assertEqual(res.status, 200)
            data = json.loads(res.read().decode("utf-8"))
        self.assertEqual(data["status"], "success")
        ids = [s["id"] for s in data["scenarios"]]
        self.assertEqual(
            ids, ["cooperative", "producer_consumer", "preemption", "join", "custom"]
        )

    def test_post_simulate_all_scenarios(self):
        for sc in ["cooperative", "producer_consumer", "preemption", "join", "custom"]:
            payload = {"scenario": sc, "quantum": 4}
            if sc == "custom":
                payload["custom_threads"] = [{"name": "T1", "burst": 2, "yield_count": 1}]
            req = urllib.request.Request(
                self._url("/api/simulate"),
                data=json.dumps(payload).encode("utf-8"),
                headers={"Content-Type": "application/json"},
            )
            with urllib.request.urlopen(req) as res:
                self.assertEqual(res.status, 200)
                data = json.loads(res.read().decode("utf-8"))
            self.assertEqual(data["status"], "success")
            self.assertGreater(data["total_frames"], 1)
            self.assertEqual(data["frames"][-1]["event_type"], "SCHED_EXIT")

    def test_post_unknown_endpoint_returns_404(self):
        req = urllib.request.Request(
            self._url("/api/nonexistent"),
            data=b"{}",
            headers={"Content-Type": "application/json"},
        )
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(req)
        self.assertEqual(ctx.exception.code, 404)

    def test_static_frontend_assets_served(self):
        for path in ["/", "/index.html", "/index.css", "/app.js"]:
            with urllib.request.urlopen(self._url(path)) as res:
                self.assertEqual(res.status, 200)


if __name__ == "__main__":
    unittest.main(verbosity=2)
