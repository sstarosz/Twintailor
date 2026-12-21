"""Run an existing TwinTailor cloth probe without touching its source tree."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

CASES = {"waist": "1", "circle": "2", "torso": "6", "trousers": "7", "shirt": "9",
         "fitted": "12", "drape": "drape", "roll": "sleeve1"}
SPEC = dict(cases=CASES, seconds=4, every=.25, particles_cm=2, version=1)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def collect(probe, out):
    probe, out = probe.resolve(), out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    for key in ("PULLS", "NOLED", "XT", "CARRY", "KEPT"):
        env.pop(key, None)
    manifest = dict(spec=SPEC, probe=str(probe), sha256=digest(probe))
    for key, name in CASES.items():
        cmd = [str(probe), name, "--seconds", str(SPEC["seconds"]), "--every", str(SPEC["every"]),
               "--particles", str(SPEC["particles_cm"]), "--budget", "600", "--csv", key+".csv",
               "--obj", key]
        print(out.name, key, flush=True)
        with (out/(key+".txt")).open("wb") as stream:
            subprocess.run(cmd, env=env, cwd=out, stdout=stream, stderr=subprocess.STDOUT,
                           check=True, timeout=1000)
    if digest(probe) != manifest["sha256"]:
        raise ValueError("Probe changed during collection")
    (out/"run.json").write_text(json.dumps(manifest, indent=2), encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    collect(args.probe, args.output)
