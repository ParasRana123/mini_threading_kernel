"""
Backend HTTP & SSE Server for Mini Threading Kernel Dashboard
Serves the web dashboard, provides interactive kernel simulation endpoints,
and streams live execution logs from compiled C binaries.
"""

import http.server
import socketserver
import json
import os
import urllib.parse
from kernel_engine import KernelSimulation, execute_c_binary

PORT = 8080
FRONTEND_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "frontend"))


class ThreadingKernelHandler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=FRONTEND_DIR, **kwargs)

    def _send_json(self, data, status=200):
        body = json.dumps(data).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.end_headers()
        self.wfile.write(body)

    def do_OPTIONS(self):
        self.send_response(200)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "Content-Type")
        self.end_headers()

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)

        if parsed.path == "/api/scenarios":
            scenarios = [
                {
                    "id": "cooperative",
                    "name": "1. Cooperative Round-Robin",
                    "description": "3 worker threads voluntarily yielding CPU via uthread_yield(). Demonstrates FIFO ready queue and context switching.",
                    "default_quantum": 4,
                    "binary": "ex1_basic"
                },
                {
                    "id": "producer_consumer",
                    "name": "2. Mutex & Condvar Bounded Buffer",
                    "description": "2 Producers and 2 Consumers synchronized via uthread_mutex_t and uthread_cond_t with Mesa-style condvar predicates.",
                    "default_quantum": 4,
                    "binary": "ex2_producer_consumer"
                },
                {
                    "id": "preemption",
                    "name": "3. SIGALRM Preemption & Semaphore",
                    "description": "CPU-bound busy loops preempted by SIGALRM timer quantum without voluntary yielding, plus counting semaphore synchronization.",
                    "default_quantum": 3,
                    "binary": "ex3_preemption"
                },
                {
                    "id": "join",
                    "name": "4. Thread Join & Retval Collection",
                    "description": "Coordinator thread spawns mathematical compute workers (Fibonacci, Sum of Squares) and collects return values via uthread_join().",
                    "default_quantum": 4,
                    "binary": "ex4_join"
                },
                {
                    "id": "custom",
                    "name": "5. Custom Interactive Thread Lab",
                    "description": "Configure your own threads, workloads, burst durations, and quantum slices interactively.",
                    "default_quantum": 4,
                    "binary": None
                }
            ]
            self._send_json({"status": "success", "scenarios": scenarios})
            return

        elif parsed.path == "/api/stream-binary":
            query = urllib.parse.parse_qs(parsed.query)
            binary_name = query.get("binary", ["ex1_basic"])[0]

            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-cache")
            self.send_header("Connection", "keep-alive")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()

            try:
                self.wfile.write(f"data: {json.dumps({'type': 'start', 'msg': f'Running ./{binary_name} in Linux WSL runtime...'})}\n\n".encode("utf-8"))
                self.wfile.flush()

                for line in execute_c_binary(binary_name):
                    msg_payload = json.dumps({"type": "log", "text": line.rstrip()})
                    self.wfile.write(f"data: {msg_payload}\n\n".encode("utf-8"))
                    self.wfile.flush()

                self.wfile.write(f"data: {json.dumps({'type': 'end', 'msg': 'Process finished with exit code 0'})}\n\n".encode("utf-8"))
                self.wfile.flush()
            except Exception as e:
                pass
            return

        # Fallback to static file serving from frontend directory
        super().do_GET()

    def do_POST(self):
        parsed = urllib.parse.urlparse(self.path)

        if parsed.path == "/api/simulate":
            content_len = int(self.headers.get("Content-Length", 0))
            body_data = json.loads(self.rfile.read(content_len)) if content_len > 0 else {}

            scenario = body_data.get("scenario", "cooperative")
            quantum = int(body_data.get("quantum", 4))
            custom_threads = body_data.get("custom_threads", [])

            sim = KernelSimulation(scenario_name=scenario, quantum=quantum, custom_threads=custom_threads)
            frames = sim.generate_all_frames()

            self._send_json({
                "status": "success",
                "scenario": scenario,
                "quantum": quantum,
                "total_frames": len(frames),
                "frames": frames
            })
            return

        self._send_json({"status": "error", "message": "Endpoint not found"}, status=404)


def run_server():
    os.chdir(FRONTEND_DIR)
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("", PORT), ThreadingKernelHandler) as httpd:
        print(f"==================================================")
        print(f"  Mini Threading Kernel Visualizer Server Running")
        print(f"  URL: http://localhost:{PORT}")
        print(f"==================================================")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nShutting down server.")


if __name__ == "__main__":
    run_server()
