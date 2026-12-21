"""Run a frozen XPBD examination with a headless Release probe."""
import argparse
import platform
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import subprocess
import time

from collect import digest

FABRICS = ["Cotton Poplin", "Wool Suiting", "Silk Satin", "Classic Cotton Denim", "Cotton Single Jersey"]


def suite(profile):
    if profile not in ("quick", "full"):
        raise ValueError("Unknown profile")
    cases = {}

    def add(key, group, sample, spacing=2., fabric=None):
        cases[key] = dict(group=group, sample=sample, spacing=spacing, fabric=fabric,
                          name=FABRICS[fabric-1] if fabric else None)

    add("shirt", "Garments", "9")
    add("fitted", "Garments", "12")
    add("layers", "Layers", "8")
    add("roll", "Handling", "sleeve1")
    add("knife", "Pleats", "strip-pleats-knife", 1.5)
    add("poplin", "Swatches", "drape", 2., 1)
    add("silk", "Swatches", "drape", 2., 3)
    add("poplin-coarse", "Swatches", "drape", 2.5, 1)
    if profile == "full":
        add("waist", "Garments", "1")
        for label, h in [("coarse", 2.5), ("fine", 1.5)]:
            add("shirt-"+label, "Garments", "9", h)
        add("layer-fitted", "Layers", "14")
        add("double", "Handling", "sleeve2")
        add("pinned", "Handling", "sleevepin2")
        add("box", "Pleats", "strip-pleats-box", 1.5)
        add("creased", "Pleats", "strip-creases-knife", 1.5)
        add("poplin-fine", "Swatches", "drape", 1.5, 1)
        for key, fabric in [("denim", 4), ("wool", 2), ("jersey", 5)]:
            add(key, "Swatches", "drape", 2., fabric)
    return dict(version=2, profile=profile, seconds=4, every=.25, cases=cases)


def collect(probe, out, profile, revision=None, machine=None, warmup_steps=None):
    probe, out = probe.resolve(), out.resolve()
    spec = suite(profile)
    stamp = digest(probe)
    out.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    for k in ("PULLS", "NOLED", "XT", "CARRY", "KEPT"):
        env.pop(k, None)
    run = dict(spec=spec, revision=revision or "unattributed",
               machine=machine or platform.node(), recorded=datetime.now(timezone.utc).isoformat(), probe=str(probe), sha256=stamp, recordings={})
    if warmup_steps is not None:
        from monitor import monitored
        from reliability import warmup_duration
        run.update(warmup_steps=warmup_steps, cpu={})
    start = time.monotonic()
    for key, case in spec["cases"].items():
        print(out.name, key, flush=True)
        cmd = [str(probe), case["sample"], "--seconds", str(spec["seconds"]), "--every", str(spec["every"]),
               "--particles", str(case["spacing"]), "--budget", "600", "--rating",
               "--csv", key+".csv", "--obj", key]
        if case["fabric"]:
            cmd.extend(["--fabrics", str(case["fabric"])])
        with (out/(key+".txt")).open("wb") as stream:
            if warmup_steps is None:
                subprocess.run(cmd, env=env, cwd=out, stdout=stream, stderr=subprocess.STDOUT,
                               check=True, timeout=1000)
            else:
                cmd.extend(["--warmup-steps", str(warmup_steps)])
                run["cpu"][key] = monitored(cmd,env,out,stream)
        if warmup_steps is not None:
            run["cpu"][key]["warmup_ms"] = warmup_duration(out,key,warmup_steps)
        files = [out/(key+ext) for ext in (".csv", ".txt")]+list((out/key).glob("*.obj"))
        if len(files) != 3:
            raise ValueError(f"{key} did not return one mesh")
        files.extend((out/key).glob("*.bin"))
        run["recordings"][key] = {f.relative_to(out).as_posix():digest(f) for f in files}
    if digest(probe) != stamp:
        raise ValueError("Probe changed during collection")
    run["wall_seconds"] = time.monotonic()-start
    (out/"matrix.json").write_text(json.dumps(run, indent=2), encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--profile", choices=["quick", "full"], default="quick")
    parser.add_argument("--revision")
    parser.add_argument("--machine")
    args = parser.parse_args()
    collect(args.probe, args.output, args.profile, args.revision, args.machine)
