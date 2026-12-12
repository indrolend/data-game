import subprocess
import re
import sys
import time

exe = sys.argv[1]
commands = [
    "key grave press",
    "step frames=60 capture=off",
    "key tab press",
    "key down press",
    "key down release",
    "key enter press",
    "key escape press",
    "step frames=60 capture=off",
    "quit"
]

t = time.perf_counter()
p = subprocess.run(
    [exe, "--agent-playtest", "--agent-frame", "/tmp/db-agent-frame.ppm"],
    input="\n".join(commands)+"\n",
    text=True, capture_output=True, timeout=30
)

assert p.returncode == 0, p.stderr
assert "AGENT_PLAYTEST_ERROR" not in p.stdout+p.stderr

def records(prefix):
    return [
        dict(re.findall(r"(\w+)=([^\s]+)", line))
        for line in p.stdout.splitlines()
        if line.startswith(prefix+" ")
    ]

c = records("AGENT_CODEC")
s = records("AGENT_STATE")
assert len(c) == len(s) == 9

checks = {
    "open": c[1]["open"] == "1",
    "live_simulation": c[2]["frame"] == "60"
        and c[2]["paused"] == "0",
    "focus": c[3]["focus"] == "1",
    "navigation": c[4]["selection"] == "2",
    "release": c[5]["selection"] == c[4]["selection"],
    "quick_action": int(s[6]["souls"])-int(s[5]["souls"]) == 1,
    "close": c[7]["open"] == "0",
    "capture_restored": c[7]["captured"] == c[0]["captured"],
    "simulation_continues": c[8]["frame"] == "120"
}

for name, passed in checks.items():
    print(name, "PASS" if passed else "FAIL")

print("ELAPSED_MS", round((time.perf_counter()-t)*1000,3))
sys.exit(0 if all(checks.values()) else 1)
