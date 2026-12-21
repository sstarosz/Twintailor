"""Independent solver timing scores and a persistent series per test setup."""
import hashlib
import json
import math
from statistics import mean, median


def timing(values, count):
    if len(values) != count or not all(math.isfinite(x) and x > 0 for x in values):
        raise ValueError("Invalid step timing trace")
    p50 = median(values)
    p95 = sorted(values)[math.ceil(.95*count)-1]
    return dict(steps=count, median_ms=p50, p95_ms=p95, mean_ms=mean(values),
                speed=100/(1+p50*60/1000), pacing=100*p50/p95,
                within_budget=100*mean(x <= 1000/60 for x in values))


def performance(folder, run):
    details = {}
    for key, case in run["cases"].items():
        lines = [line for line in (folder/(key+".txt")).read_text(errors="replace").splitlines()
                 if line.startswith("TIMINGS,")]
        if not lines:
            if "recorded" in run["manifest"] and any(f.endswith(".bin") for f in run["manifest"]["recordings"][key]):
                raise ValueError("Missing timing evidence")
            continue
        if len(lines) != 1:
            raise ValueError("Duplicate timing evidence")
        samples = list(map(float, lines[0].split(",")[1:]))
        details[key] = timing(samples, round(case["history"][-1]["cloth seconds"]*60))
        if len(samples) > 240:
            details[key]["handling"] = timing(samples[240:-120], len(samples)-360)
    if not details:
        return None
    if len(details) != len(run["cases"]):
        raise ValueError("Partial timing evidence")
    scaling = {}
    for pattern in ("shirt", "poplin"):
        keys = [pattern+"-coarse", pattern, pattern+"-fine"]
        if not all(k in details for k in keys):
            continue
        costs = [details[k]["mean_ms"]/run["cases"][k]["mesh"][2] for k in keys]
        scaling[pattern] = dict(ms_per_1k=[1000*x for x in costs],
                                score=100*min(1, costs[0]/costs[1], costs[0]/costs[2]))
    return dict(cases=details, scaling=scaling,
                scale=mean(v["score"] for v in scaling.values()) if scaling else None,
                speed=mean(v["speed"] for v in details.values()),
                pacing=mean(v["pacing"] for v in details.values()))


def fingerprint(obj):
    return hashlib.sha256(json.dumps(obj, sort_keys=True, allow_nan=False).encode()).hexdigest()


def series(runs, path):
    first = next(iter(runs.values()))
    setup = fingerprint([1, first["protocol"], {k:[v["mesh"], v["initial"], v["name"], v["geometry"]]
                                               for k,v in first["cases"].items()}])
    steps = first["manifest"].get("warmup_steps")
    if any(r["manifest"].get("warmup_steps")!=steps for r in runs.values()):
        raise ValueError("Incompatible warm-up settings")
    if steps is not None:
        setup = fingerprint([setup, "performance", steps])
    history = dict(setup=setup, entries=[])
    if path and path.exists():
        history = json.loads(path.read_text(encoding="utf8"))
        if history["setup"] != setup:
            raise ValueError("Different profile, geometry or scoring version. Choose another history file.")
    rows = history["entries"]
    for label, run in runs.items():
        m = run["manifest"]
        key = fingerprint([m["sha256"], m["recordings"], m.get("recorded")])
        if any(row["id"] == key for row in rows):
            continue
        perf = run["performance"]
        rows.append(dict(id=key, label=label, revision=m.get("revision","unattributed"),
                         machine=m.get("machine","unknown"), recorded=m.get("recorded",""),
                         probe=m["sha256"], quality=run["score"], groups=run["groups"],
                         fixtures={k:v["score"] for k,v in run["cases"].items()},
                         **{k:perf[k] if perf else None for k in ("speed","pacing","scale")}))
    rows.sort(key=lambda row:row["recorded"])
    if path:
        path.parent.mkdir(parents=True, exist_ok=True)
        tmp = path.with_suffix(path.suffix+".tmp")
        tmp.write_text(json.dumps(history, indent=2, allow_nan=False), encoding="utf8")
        tmp.replace(path)
    return rows
