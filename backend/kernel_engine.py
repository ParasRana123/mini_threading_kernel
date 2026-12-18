"""
Kernel Engine: Microkernel-Style Threading Simulation & Binary Runner
Mirrors the C runtime (tcb_t, ready_q, mutex_t, cond_t, sem_t, preemption)
to generate high-fidelity execution frames for the interactive visualizer.
"""

import copy
import subprocess
import os

THREAD_COLORS = [
    "#38bdf8",  # Sky Blue (Thread 1)
    "#a855f7",  # Purple (Thread 2)
    "#ec4899",  # Pink (Thread 3)
    "#10b981",  # Emerald (Thread 4)
    "#f59e0b",  # Amber (Thread 5)
    "#06b6d4",  # Cyan (Thread 6)
    "#8b5cf6",  # Violet (Thread 7)
    "#f43f5e",  # Rose (Thread 8)
]


class KernelSimulation:
    def __init__(self, scenario_name="cooperative", quantum=4, custom_threads=None):
        self.scenario_name = scenario_name
        self.quantum = quantum
        self.custom_threads = custom_threads or []
        self.reset()

    def reset(self):
        self.tick = 0
        self.tid_counter = 1
        self.context_switches = 0
        self.current_tid = None
        self.current_quantum_left = self.quantum
        self.threads = {}
        self.ready_q = []
        self.mutexes = {
            "m1": {"locked": False, "owner": None, "waiters": []}
        }
        self.condvars = {
            "c_not_empty": {"waiters": []},
            "c_not_full": {"waiters": []},
            "c_generic": {"waiters": []}
        }
        self.semaphores = {
            "sem1": {"value": 1, "waiters": []}
        }
        self.timeline = []
        self.logs = []
        self.frames = []
        self.setup_scenario()

    def create_thread(self, name, instructions, joinable=True, color=None):
        tid = self.tid_counter
        self.tid_counter += 1
        c = color or THREAD_COLORS[(tid - 1) % len(THREAD_COLORS)]
        thread = {
            "tid": tid,
            "name": name,
            "state": "TS_READY",
            "instructions": instructions,
            "pc": 0,
            "stack_size": 256 * 1024,
            "stack_used": 12 * 1024,
            "retval": None,
            "joinable": joinable,
            "joiner": None,
            "color": c,
            "cpu_time": 0
        }
        self.threads[tid] = thread
        self.ready_q.append(tid)
        self.logs.append({
            "tick": self.tick,
            "level": "INFO",
            "msg": f"Kernel: Thread [{tid}: {name}] created -> TS_READY"
        })
        return tid

    def setup_scenario(self):
        if self.scenario_name == "cooperative":
            for i in range(1, 4):
                instrs = [
                    {"op": "compute", "burst": 2, "msg": f"Thread {i} computing iteration 0"},
                    {"op": "yield", "msg": f"Thread {i} voluntary uthread_yield()"},
                    {"op": "compute", "burst": 2, "msg": f"Thread {i} computing iteration 1"},
                    {"op": "yield", "msg": f"Thread {i} voluntary uthread_yield()"},
                    {"op": "compute", "burst": 2, "msg": f"Thread {i} computing iteration 2"},
                    {"op": "exit", "retval": f"OK_{i}", "msg": f"Thread {i} uthread_exit(0)"}
                ]
                self.create_thread(f"Worker {i}", instrs)

        elif self.scenario_name == "producer_consumer":
            # 2 producers, 2 consumers sharing bounded buffer (capacity 2)
            self.buffer = []
            self.buffer_capacity = 2

            p_instrs = [
                {"op": "mutex_lock", "mutex": "m1", "msg": "Producer acquiring buffer mutex"},
                {"op": "cond_wait_if_full", "cond": "c_not_full", "mutex": "m1", "msg": "Buffer full check"},
                {"op": "produce", "msg": "Produced item into buffer"},
                {"op": "cond_signal", "cond": "c_not_empty", "msg": "Signaled c_not_empty"},
                {"op": "mutex_unlock", "mutex": "m1", "msg": "Released buffer mutex"},
                {"op": "yield", "msg": "Producer voluntary yield"},
                {"op": "mutex_lock", "mutex": "m1", "msg": "Producer acquiring buffer mutex (item 2)"},
                {"op": "cond_wait_if_full", "cond": "c_not_full", "mutex": "m1", "msg": "Buffer full check"},
                {"op": "produce", "msg": "Produced item 2 into buffer"},
                {"op": "cond_signal", "cond": "c_not_empty", "msg": "Signaled c_not_empty"},
                {"op": "mutex_unlock", "mutex": "m1", "msg": "Released buffer mutex"},
                {"op": "exit", "retval": "P_DONE", "msg": "Producer finished"}
            ]

            c_instrs = [
                {"op": "mutex_lock", "mutex": "m1", "msg": "Consumer acquiring buffer mutex"},
                {"op": "cond_wait_if_empty", "cond": "c_not_empty", "mutex": "m1", "msg": "Buffer empty check"},
                {"op": "consume", "msg": "Consumed item from buffer"},
                {"op": "cond_signal", "cond": "c_not_full", "msg": "Signaled c_not_full"},
                {"op": "mutex_unlock", "mutex": "m1", "msg": "Released buffer mutex"},
                {"op": "yield", "msg": "Consumer voluntary yield"},
                {"op": "mutex_lock", "mutex": "m1", "msg": "Consumer acquiring buffer mutex (item 2)"},
                {"op": "cond_wait_if_empty", "cond": "c_not_empty", "mutex": "m1", "msg": "Buffer empty check"},
                {"op": "consume", "msg": "Consumed item 2 from buffer"},
                {"op": "cond_signal", "cond": "c_not_full", "msg": "Signaled c_not_full"},
                {"op": "mutex_unlock", "mutex": "m1", "msg": "Released buffer mutex"},
                {"op": "exit", "retval": "C_DONE", "msg": "Consumer finished"}
            ]

            self.create_thread("Producer 1", copy.deepcopy(p_instrs))
            self.create_thread("Producer 2", copy.deepcopy(p_instrs))
            self.create_thread("Consumer 1", copy.deepcopy(c_instrs))
            self.create_thread("Consumer 2", copy.deepcopy(c_instrs))

        elif self.scenario_name == "preemption":
            # 2 CPU-bound threads (never yield) + 2 semaphore workers
            for i in range(1, 3):
                cpu_instrs = [
                    {"op": "compute", "burst": 6, "msg": f"CPU Worker {i} Epoch 0 (busy loop)"},
                    {"op": "compute", "burst": 6, "msg": f"CPU Worker {i} Epoch 1 (busy loop)"},
                    {"op": "compute", "burst": 6, "msg": f"CPU Worker {i} Epoch 2 (busy loop)"},
                    {"op": "exit", "retval": f"CPU_{i}_DONE", "msg": f"CPU Worker {i} finished"}
                ]
                self.create_thread(f"CPU-Bound {i}", cpu_instrs)

            for i in range(1, 3):
                sem_instrs = [
                    {"op": "sem_wait", "sem": "sem1", "msg": f"Sync Worker {i} waiting on semaphore"},
                    {"op": "compute", "burst": 2, "msg": f"Sync Worker {i} inside critical section"},
                    {"op": "sem_post", "sem": "sem1", "msg": f"Sync Worker {i} posting semaphore"},
                    {"op": "exit", "retval": f"SEM_{i}_DONE", "msg": f"Sync Worker {i} finished"}
                ]
                self.create_thread(f"Sync-Worker {i}", sem_instrs)

        elif self.scenario_name == "join":
            # Coordinator thread joins 3 worker threads
            w1_instrs = [
                {"op": "compute", "burst": 3, "msg": "Worker 1 computing fibonacci(10)"},
                {"op": "yield", "msg": "Worker 1 yielding"},
                {"op": "compute", "burst": 2, "msg": "Worker 1 completing calculation"},
                {"op": "exit", "retval": 55, "msg": "Worker 1 uthread_exit(55)"}
            ]
            w2_instrs = [
                {"op": "compute", "burst": 4, "msg": "Worker 2 computing fibonacci(20)"},
                {"op": "yield", "msg": "Worker 2 yielding"},
                {"op": "compute", "burst": 3, "msg": "Worker 2 completing calculation"},
                {"op": "exit", "retval": 6765, "msg": "Worker 2 uthread_exit(6765)"}
            ]
            w3_instrs = [
                {"op": "compute", "burst": 2, "msg": "Worker 3 computing sum of squares"},
                {"op": "yield", "msg": "Worker 3 yielding"},
                {"op": "compute", "burst": 4, "msg": "Worker 3 completing calculation"},
                {"op": "exit", "retval": 338350, "msg": "Worker 3 uthread_exit(338350)"}
            ]

            coord_instrs = [
                {"op": "join", "target_tid": 2, "msg": "Coordinator calling uthread_join(Worker 1)"},
                {"op": "compute", "burst": 1, "msg": "Coordinator processed Worker 1 return value"},
                {"op": "join", "target_tid": 3, "msg": "Coordinator calling uthread_join(Worker 2)"},
                {"op": "compute", "burst": 1, "msg": "Coordinator processed Worker 2 return value"},
                {"op": "join", "target_tid": 4, "msg": "Coordinator calling uthread_join(Worker 3)"},
                {"op": "compute", "burst": 1, "msg": "Coordinator processed Worker 3 return value"},
                {"op": "exit", "retval": "ALL_JOINED", "msg": "Coordinator finished all joins"}
            ]

            self.create_thread("Coordinator", coord_instrs)
            self.create_thread("Worker 1 (Fib 10)", w1_instrs)
            self.create_thread("Worker 2 (Fib 20)", w2_instrs)
            self.create_thread("Worker 3 (SumSq)", w3_instrs)

        elif self.scenario_name == "custom":
            for ct in self.custom_threads:
                name = ct.get("name", "Custom Thread")
                burst = ct.get("burst", 3)
                yield_count = ct.get("yield_count", 2)
                instrs = []
                for y in range(yield_count):
                    instrs.append({"op": "compute", "burst": burst, "msg": f"{name} compute burst {y}"})
                    instrs.append({"op": "yield", "msg": f"{name} voluntary yield"})
                instrs.append({"op": "compute", "burst": burst, "msg": f"{name} final computation"})
                instrs.append({"op": "exit", "retval": "SUCCESS", "msg": f"{name} exit"})
                self.create_thread(name, instrs)

    def snapshot(self, event_type="TICK", event_desc=""):
        frame = {
            "tick": self.tick,
            "event_type": event_type,
            "event_desc": event_desc,
            "current_tid": self.current_tid,
            "current_quantum_left": self.current_quantum_left,
            "quantum": self.quantum,
            "context_switches": self.context_switches,
            "ready_q": list(self.ready_q),
            "threads": copy.deepcopy(self.threads),
            "mutexes": copy.deepcopy(self.mutexes),
            "condvars": copy.deepcopy(self.condvars),
            "semaphores": copy.deepcopy(self.semaphores),
            "timeline": list(self.timeline),
            "logs": list(self.logs[-20:])
        }
        self.frames.append(frame)

    def generate_all_frames(self, max_ticks=250):
        self.snapshot(event_type="INIT", event_desc="Scheduler Initialized. Ready queue populated.")

        buffer_items = []

        while self.tick < max_ticks:
            # Check if any thread is alive
            alive_threads = [t for t in self.threads.values() if t["state"] in ("TS_READY", "TS_RUNNING", "TS_BLOCKED")]
            if not alive_threads:
                self.current_tid = None
                self.logs.append({
                    "tick": self.tick,
                    "level": "SUCCESS",
                    "msg": "Kernel: All threads terminated normally. Scheduler exiting to main_ctx."
                })
                self.snapshot(event_type="SCHED_EXIT", event_desc="All threads completed. Swapped back to host main().")
                break

            # If no current running thread, schedule next from ready queue
            if self.current_tid is None:
                if not self.ready_q:
                    # Deadlock detected
                    self.logs.append({
                        "tick": self.tick,
                        "level": "ERROR",
                        "msg": "Kernel: Deadlock detected! Ready queue empty while threads remain blocked."
                    })
                    self.snapshot(event_type="DEADLOCK", event_desc="Deadlock! No runnable threads.")
                    break

                next_tid = self.ready_q.pop(0)
                self.current_tid = next_tid
                self.threads[next_tid]["state"] = "TS_RUNNING"
                self.current_quantum_left = self.quantum
                self.context_switches += 1
                self.logs.append({
                    "tick": self.tick,
                    "level": "SCHED",
                    "msg": f"Scheduler: swapcontext(sched_ctx -> Thread {next_tid} [{self.threads[next_tid]['name']}])"
                })
                self.snapshot(event_type="CONTEXT_SWAP", event_desc=f"Swapped into Thread {next_tid} ({self.threads[next_tid]['name']})")

            cur = self.threads[self.current_tid]
            self.tick += 1
            cur["cpu_time"] += 1
            cur["stack_used"] = min(cur["stack_size"], 12 * 1024 + cur["cpu_time"] * 256)
            self.current_quantum_left -= 1

            self.timeline.append({
                "tick": self.tick,
                "tid": cur["tid"],
                "color": cur["color"],
                "name": cur["name"],
                "state": "RUNNING"
            })

            # Execute thread instruction
            if cur["pc"] >= len(cur["instructions"]):
                # Implicit exit
                cur["state"] = "TS_ZOMBIE" if cur["joinable"] else "TS_TERMINATED"
                if cur["joiner"] and cur["joiner"] in self.threads:
                    j_tid = cur["joiner"]
                    self.threads[j_tid]["state"] = "TS_READY"
                    self.ready_q.append(j_tid)
                    cur["joiner"] = None
                self.logs.append({
                    "tick": self.tick,
                    "level": "INFO",
                    "msg": f"Thread {cur['tid']} finished execution -> TS_ZOMBIE"
                })
                self.snapshot(event_type="THREAD_EXIT", event_desc=f"Thread {cur['tid']} exited.")
                self.current_tid = None
                continue

            instr = cur["instructions"][cur["pc"]]
            op = instr.get("op")

            if op == "compute":
                burst = instr.get("burst", 1)
                burst -= 1
                instr["burst"] = burst
                if burst <= 0:
                    cur["pc"] += 1

                # Check preemption quantum expiration
                if self.current_quantum_left <= 0 and cur["state"] == "TS_RUNNING":
                    cur["state"] = "TS_READY"
                    self.ready_q.append(cur["tid"])
                    self.logs.append({
                        "tick": self.tick,
                        "level": "PREEMPT",
                        "msg": f"Timer: SIGALRM quantum expired! Thread {cur['tid']} preempted -> TS_READY"
                    })
                    self.snapshot(event_type="PREEMPTION", event_desc=f"SIGALRM timer preempted Thread {cur['tid']}")
                    self.current_tid = None
                else:
                    self.snapshot(event_type="COMPUTE", event_desc=instr.get("msg", "Computing"))

            elif op == "yield":
                cur["pc"] += 1
                cur["state"] = "TS_READY"
                self.ready_q.append(cur["tid"])
                self.logs.append({
                    "tick": self.tick,
                    "level": "INFO",
                    "msg": f"Thread {cur['tid']} called uthread_yield() -> TS_READY"
                })
                self.snapshot(event_type="YIELD", event_desc=f"Thread {cur['tid']} voluntarily yielded.")
                self.current_tid = None

            elif op == "mutex_lock":
                m_name = instr.get("mutex", "m1")
                m = self.mutexes[m_name]
                if not m["locked"]:
                    m["locked"] = True
                    m["owner"] = cur["tid"]
                    cur["pc"] += 1
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Thread {cur['tid']} acquired mutex {m_name}"
                    })
                    self.snapshot(event_type="MUTEX_LOCK", event_desc=f"Thread {cur['tid']} acquired {m_name}")
                else:
                    # Contention -> block
                    m["waiters"].append(cur["tid"])
                    cur["state"] = "TS_BLOCKED"
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Thread {cur['tid']} blocked waiting on mutex {m_name} (owner: {m['owner']})"
                    })
                    self.snapshot(event_type="MUTEX_BLOCK", event_desc=f"Thread {cur['tid']} blocked on {m_name}")
                    self.current_tid = None

            elif op == "mutex_unlock":
                m_name = instr.get("mutex", "m1")
                m = self.mutexes[m_name]
                m["locked"] = False
                m["owner"] = None
                if m["waiters"]:
                    w_tid = m["waiters"].pop(0)
                    self.threads[w_tid]["state"] = "TS_READY"
                    self.ready_q.append(w_tid)
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Mutex {m_name} unlocked -> Thread {w_tid} unblocked -> TS_READY"
                    })
                cur["pc"] += 1
                self.snapshot(event_type="MUTEX_UNLOCK", event_desc=f"Thread {cur['tid']} released {m_name}")

            elif op == "cond_wait_if_full":
                c_name = instr.get("cond", "c_not_full")
                m_name = instr.get("mutex", "m1")
                m = self.mutexes[m_name]
                if len(buffer_items) >= getattr(self, "buffer_capacity", 2):
                    # Buffer full -> wait
                    self.condvars[c_name]["waiters"].append(cur["tid"])
                    # Release mutex
                    m["locked"] = False
                    m["owner"] = None
                    if m["waiters"]:
                        w_tid = m["waiters"].pop(0)
                        self.threads[w_tid]["state"] = "TS_READY"
                        self.ready_q.append(w_tid)
                    cur["state"] = "TS_BLOCKED"
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Thread {cur['tid']} blocked on condvar {c_name} (buffer full)"
                    })
                    self.snapshot(event_type="COND_WAIT", event_desc=f"Thread {cur['tid']} cond_wait on {c_name}")
                    self.current_tid = None
                else:
                    cur["pc"] += 1
                    self.snapshot(event_type="COND_CHECK", event_desc="Buffer not full, proceeding")

            elif op == "cond_wait_if_empty":
                c_name = instr.get("cond", "c_not_empty")
                m_name = instr.get("mutex", "m1")
                m = self.mutexes[m_name]
                if len(buffer_items) == 0:
                    # Buffer empty -> wait
                    self.condvars[c_name]["waiters"].append(cur["tid"])
                    # Release mutex
                    m["locked"] = False
                    m["owner"] = None
                    if m["waiters"]:
                        w_tid = m["waiters"].pop(0)
                        self.threads[w_tid]["state"] = "TS_READY"
                        self.ready_q.append(w_tid)
                    cur["state"] = "TS_BLOCKED"
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Thread {cur['tid']} blocked on condvar {c_name} (buffer empty)"
                    })
                    self.snapshot(event_type="COND_WAIT", event_desc=f"Thread {cur['tid']} cond_wait on {c_name}")
                    self.current_tid = None
                else:
                    cur["pc"] += 1
                    self.snapshot(event_type="COND_CHECK", event_desc="Buffer not empty, proceeding")

            elif op == "produce":
                item_val = (cur["tid"] * 100) + len(buffer_items)
                buffer_items.append(item_val)
                cur["pc"] += 1
                self.logs.append({
                    "tick": self.tick,
                    "level": "INFO",
                    "msg": f"Thread {cur['tid']} produced item {item_val} (Buffer: {len(buffer_items)}/{self.buffer_capacity})"
                })
                self.snapshot(event_type="PRODUCE", event_desc=f"Produced item {item_val}")

            elif op == "consume":
                if buffer_items:
                    item_val = buffer_items.pop(0)
                    self.logs.append({
                        "tick": self.tick,
                        "level": "INFO",
                        "msg": f"Thread {cur['tid']} consumed item {item_val} (Buffer: {len(buffer_items)}/{self.buffer_capacity})"
                    })
                    self.snapshot(event_type="CONSUME", event_desc=f"Consumed item {item_val}")
                cur["pc"] += 1

            elif op == "cond_signal":
                c_name = instr.get("cond", "c_not_empty")
                cv = self.condvars[c_name]
                if cv["waiters"]:
                    w_tid = cv["waiters"].pop(0)
                    self.threads[w_tid]["state"] = "TS_READY"
                    self.ready_q.append(w_tid)
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"cond_signal({c_name}) woke up Thread {w_tid} -> TS_READY"
                    })
                cur["pc"] += 1
                self.snapshot(event_type="COND_SIGNAL", event_desc=f"Signaled condvar {c_name}")

            elif op == "cond_broadcast":
                c_name = instr.get("cond", "c_generic")
                cv = self.condvars[c_name]
                woken = []
                while cv["waiters"]:
                    w_tid = cv["waiters"].pop(0)
                    self.threads[w_tid]["state"] = "TS_READY"
                    self.ready_q.append(w_tid)
                    woken.append(w_tid)
                if woken:
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"cond_broadcast({c_name}) woke up threads {woken} -> TS_READY"
                    })
                cur["pc"] += 1
                self.snapshot(event_type="COND_BROADCAST", event_desc=f"Broadcasted condvar {c_name}")

            elif op == "sem_wait":
                s_name = instr.get("sem", "sem1")
                sem = self.semaphores[s_name]
                sem["value"] -= 1
                if sem["value"] < 0:
                    sem["waiters"].append(cur["tid"])
                    cur["state"] = "TS_BLOCKED"
                    cur["pc"] += 1
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Thread {cur['tid']} blocked on semaphore {s_name} (val: {sem['value']})"
                    })
                    self.snapshot(event_type="SEM_BLOCK", event_desc=f"Blocked on semaphore {s_name}")
                    self.current_tid = None
                else:
                    cur["pc"] += 1
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Thread {cur['tid']} acquired semaphore {s_name} (val: {sem['value']})"
                    })
                    self.snapshot(event_type="SEM_ACQUIRE", event_desc=f"Acquired semaphore {s_name}")

            elif op == "sem_post":
                s_name = instr.get("sem", "sem1")
                sem = self.semaphores[s_name]
                sem["value"] += 1
                if sem["value"] <= 0 and sem["waiters"]:
                    w_tid = sem["waiters"].pop(0)
                    self.threads[w_tid]["state"] = "TS_READY"
                    self.ready_q.append(w_tid)
                    self.logs.append({
                        "tick": self.tick,
                        "level": "SYNC",
                        "msg": f"Semaphore {s_name} posted -> Thread {w_tid} unblocked -> TS_READY"
                    })
                cur["pc"] += 1
                self.snapshot(event_type="SEM_POST", event_desc=f"Posted semaphore {s_name}")

            elif op == "join":
                target_tid = instr.get("target_tid")
                target = self.threads.get(target_tid)
                if not target:
                    cur["pc"] += 1
                elif target["state"] in ("TS_ZOMBIE", "TS_TERMINATED"):
                    target["state"] = "TS_TERMINATED"
                    cur["pc"] += 1
                    self.logs.append({
                        "tick": self.tick,
                        "level": "INFO",
                        "msg": f"Thread {cur['tid']} joined Thread {target_tid} (retval: {target['retval']})"
                    })
                    self.snapshot(event_type="JOIN_SUCCESS", event_desc=f"Joined Thread {target_tid} (ret: {target['retval']})")
                else:
                    target["joiner"] = cur["tid"]
                    cur["state"] = "TS_BLOCKED"
                    self.logs.append({
                        "tick": self.tick,
                        "level": "INFO",
                        "msg": f"Thread {cur['tid']} waiting to join Thread {target_tid} -> TS_BLOCKED"
                    })
                    self.snapshot(event_type="JOIN_BLOCK", event_desc=f"Waiting for Thread {target_tid} to exit")
                    self.current_tid = None

            elif op == "exit":
                cur["state"] = "TS_ZOMBIE" if cur["joinable"] else "TS_TERMINATED"
                cur["retval"] = instr.get("retval", "SUCCESS")
                if cur["joiner"] and cur["joiner"] in self.threads:
                    j_tid = cur["joiner"]
                    self.threads[j_tid]["state"] = "TS_READY"
                    self.ready_q.append(j_tid)
                    self.logs.append({
                        "tick": self.tick,
                        "level": "INFO",
                        "msg": f"Thread {cur['tid']} exit woke up joiner Thread {j_tid} -> TS_READY"
                    })
                    cur["joiner"] = None
                self.logs.append({
                    "tick": self.tick,
                    "level": "INFO",
                    "msg": f"Thread {cur['tid']} exited with retval: {cur['retval']}"
                })
                self.snapshot(event_type="THREAD_EXIT", event_desc=f"Thread {cur['tid']} exited with retval={cur['retval']}")
                self.current_tid = None

        return self.frames


def execute_c_binary(binary_name="ex1_basic"):
    """
    Executes compiled C binary inside WSL and yields output line by line.
    """
    cmd = ["wsl", "-d", "Ubuntu", "sh", "-c", f"./{binary_name}"]
    try:
        proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
            cwd=os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
        )
        for line in iter(proc.stdout.readline, ''):
            if line:
                yield line
        proc.stdout.close()
        proc.wait()
    except Exception as e:
        yield f"[Error executing {binary_name}]: {str(e)}\n"
