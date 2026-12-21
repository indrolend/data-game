import subprocess
import re
import sys
import time
import tempfile
from pathlib import Path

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
def run(commands):
    with tempfile.TemporaryDirectory(prefix="data-deck-") as directory:
        output = Path(directory) / "frame.ppm"
        result = subprocess.run(
            [exe, "--agent-playtest", "--agent-frame", str(output),
             "--capture-room-seed", "1", "--capture-room-index", "2"],
            input="\n".join(commands)+"\n", text=True, capture_output=True, timeout=30
        )
        if result.returncode or "AGENT_PLAYTEST_ERROR" in result.stdout+result.stderr:
            raise RuntimeError(result.stdout+result.stderr)
        return result

p = run(commands)

def records(prefix):
    return [
        dict(re.findall(r"(\w+)=([^\s]+)", line))
        for line in p.stdout.splitlines()
        if line.startswith(prefix+" ")
    ]

c = records("AGENT_CODEC")
s = records("AGENT_STATE")
if len(c) != 9 or len(s) != 9:
    raise RuntimeError('missing developer deck observations')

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

p = run([
    "key grave press", "codec function sacrifice", "codec soul spawn",
    "key escape press", "step frames=120 moveZ=0.5 sprint=1 vacuum=1 capture=off",
    "key c press", "key up press", "step frames=30 moveZ=0.2 vacuum=1 capture=off",
    "observe", "key enter press", "key enter repeat", "observe",
    "key c release", "key v press", "step frames=1 capture=off", "quit"
])
r = records("AGENT_TERMINAL")
s = records("AGENT_STATE")
if len(r) != 16 or len(s) != 16:
    raise RuntimeError("missing terminal observations")
before, after = s[9], s[10]
terminal_checks = {
    "test_install": r[2]["sacrifice"] == "1" and r[2]["test_run"] == "1",
    "terminal_hold": r[6]["held"] == "1" and r[7]["selection"] == "4",
    "movement_while_held": s[8]["frame"] == "150" and s[8]["pos"] != s[6]["pos"],
    "vacuum_while_held": r[8]["vacuum_active"] == "1" and float(r[8]["vacuum_power"]) > 0.3,
    "sacrifice_conversion": int(before["souls"]) == 1 and int(after["souls"]) == 0
        and abs(float(after["battery"])-min(100.,float(before["battery"])+20.)) < .001
        and r[10]["executed"] == "4" and r[10]["executions"] == "1",
    "one_execution": s[11]["state_digest"] == after["state_digest"] and r[11]["executions"] == "1",
    "distinct_frame_receipts": s[9]["frame_file"] != s[12]["frame_file"],
    "terminal_release": r[13]["held"] == "0" and r[13]["selection"] == "4",
    "camera_toggle": r[15]["first_person"] == "1",
}
for name, passed in terminal_checks.items():
    print(name, "PASS" if passed else "FAIL")
checks.update(terminal_checks)
print("ELAPSED_MS", round((time.perf_counter()-t)*1000,3))
sys.exit(0 if all(checks.values()) else 1)
