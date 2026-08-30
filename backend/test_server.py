import urllib.request
import json

def test_endpoints():
    # 1. Scenarios
    res = urllib.request.urlopen("http://localhost:8080/api/scenarios")
    data = json.loads(res.read().decode())
    assert data["status"] == "success", "Scenarios endpoint failed"
    print(f"PASS: /api/scenarios ({len(data['scenarios'])} scenarios)")

    # 2. Simulation for each scenario
    for sc in ["cooperative", "producer_consumer", "preemption", "join", "custom"]:
        req = urllib.request.Request(
            "http://localhost:8080/api/simulate",
            data=json.dumps({"scenario": sc, "quantum": 4}).encode("utf-8"),
            headers={"Content-Type": "application/json"}
        )
        res = urllib.request.urlopen(req)
        d = json.loads(res.read().decode())
        assert d["status"] == "success"
        print(f"PASS: /api/simulate ({sc}) -> {d['total_frames']} frames")

    # 3. Static assets
    for path in ["/", "/index.html", "/index.css", "/app.js"]:
        res = urllib.request.urlopen(f"http://localhost:8080{path}")
        assert res.status == 200, f"Static asset {path} failed"
        print(f"PASS: GET {path} (HTTP 200)")

    print("\nAll Backend & Frontend Integration Tests PASSED!")

if __name__ == "__main__":
    test_endpoints()
