"""Validate and score recorded solver workloads. Keep lab errors separate."""
import json
from statistics import mean

from collect import digest
from matrix import suite
from rate import FOLDS, WEIGHTS, evaluate, credit
from swatches import errors, rim


def score_case(c, fixture):
    rows = c["history"]
    metrics = c["metrics"]
    weights = WEIGHTS.copy()
    group = fixture["group"]
    if group == "Layers":
        # Split the contact allocation between all defects and inter-layer ones.
        between = [r["between layers"] for r in rows[8:17]]
        c["layer_peak"] = max(between)
        metrics["layers"] = mean(credit(x,2) for x in between)
        weights.update(crossings=20, layers=20)
    if group == "Pleats":
        samples = [[r[k] for k in FOLDS] for r in rows[8:17]]
        if any(v is None or v<0 for row in samples for v in row):
            raise ValueError("Missing or invalid pleat observation")
        c["fold_pct"] = [[100*v for v in row] for row in samples]
        # Penalize flattening and over-folding symmetrically.
        metrics["pleats"] = 100*mean(max(0,1-abs(v-1)) for row in samples for v in row)
        weights["pleats"] = 40
    c["score"] = sum(weights[k]*v for k,v in metrics.items())/sum(weights[k] for k in metrics)


def aggregate(cases, specs):
    groups = sorted({s["group"] for s in specs.values()})
    return {g:mean(cases[k]["score"] for k,s in specs.items() if s["group"]==g) for g in groups}


def validate_files(folder, key, recorded):
    expected = [folder/(key+ext) for ext in (".csv",".txt")]+list((folder/key).glob("*.obj"))
    tracks = list((folder/key).glob("*.bin"))
    if len(expected)!=3 or len(tracks)>1 or {f.relative_to(folder).as_posix():digest(f) for f in expected+tracks} != recorded:
        raise ValueError(f"{key}: changed or missing evidence")


def examine(folder, lab, quick=False):
    data = json.loads((folder/"matrix.json").read_text(encoding="utf8"))
    original = data["spec"]
    if original != suite(original["profile"]):
        raise ValueError("Unrecognized protocol")
    protocol = suite("quick") if quick else original
    cases = {}
    for key, spec in protocol["cases"].items():
        if original["cases"][key] != spec:
            raise ValueError("Incompatible fixture")
        validate_files(folder, key, data["recordings"][key])
        c = evaluate(folder, key, fixture=spec)
        score_case(c, spec)
        if spec["group"] == "Swatches":
            c.update(rim(next((folder/key).glob("*.obj"))))
            if spec["name"] in lab:
                c["physical"] = errors(c,lab[spec["name"]])
        cases[key] = c
    groups = aggregate(cases,protocol["cases"])
    # Compare variants of one pattern within each run. Never equate fewer
    # wrinkles with a better cloth model.
    spread = {}
    for key, field in [("poplin","drape_pct"),("poplin","drop_mm"),("shirt","lowest cm")]:
        values = {k:c[field] if field in c else c["history"][-1][field]
                  for k,c in cases.items() if k == key or k.startswith(key+"-")}
        if len(values)>1:
            spread[field] = max(values.values())-min(values.values())
    return dict(manifest=data, protocol=protocol, cases=cases, groups=groups,
                score=mean(groups.values()), spread=spread)


def compare_matrix(runs):
    ref = next(iter(runs.values()))
    if any(run["protocol"] != ref["protocol"] for run in runs.values()):
        raise ValueError("Different profiles. Use --quick to compare the matching subset.")
    for run in runs.values():
        run["delta"] = run["score"]-ref["score"]
        for key,c in run["cases"].items():
            baseline = ref["cases"][key]
            if any(c[q] != baseline[q] for q in ("mesh","initial","name")):
                raise ValueError(f"{key} mesh, label or arrangement changed. Establish a new baseline.")
            c["delta"] = c["score"]-baseline["score"]
        run["without_group"] = {
            g:mean(run["groups"][j]-ref["groups"][j] for j in ref["groups"] if j!=g)
            for g in ref["groups"]}
        # Omit only cases whose family still has coverage.
        run["without_case"] = {}
        specs = run["protocol"]["cases"]
        for key in specs:
            rest = {k:v for k,v in specs.items() if k != key}
            groups = aggregate(run["cases"],rest)
            if len(groups) == len(run["groups"]):
                run["without_case"][key] = mean(groups.values())-mean(aggregate(ref["cases"],rest).values())
        run["crossing_regressions"] = {
            k:int(c["crossings"]-ref["cases"][k]["crossings"])
            for k,c in run["cases"].items() if c["crossings"] > ref["cases"][k]["crossings"]}
    return runs
