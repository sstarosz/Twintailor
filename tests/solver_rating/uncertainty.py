"""Summarize paired rounds. The sampling unit is one complete examination."""
from html import escape
import json
from math import isfinite, sqrt
from pathlib import Path
from statistics import mean, stdev

from compare import report, table
from reliability import assess, check_measurement, panel
from geometry import export
from metrics import performance, series, fingerprint
from study import compare_matrix, examine

# Two-sided Student t critical values, 0.975 quantile, indexed by df.
T = (None, 12.706205, 4.302653, 3.182446, 2.776445, 2.570582, 2.446912,
     2.364624, 2.306004, 2.262157, 2.228139, 2.200985, 2.178813, 2.160369,
     2.144787, 2.131450, 2.119905, 2.109816, 2.100922, 2.093024, 2.085963,
     2.079614, 2.073873, 2.068658, 2.063899, 2.059539, 2.055529, 2.051831,
     2.048407, 2.045230, 2.042272)


def interval(xs):
    n = len(xs)
    if not 3 <= n <= len(T) or not all(map(isfinite, xs)):
        raise ValueError("Expected 3 to 31 complete finite observations")
    avg, sd = mean(xs), stdev(xs)
    half = T[n-1]*sd/sqrt(n)
    return dict(n=n, mean=avg, sd=sd, low=avg-half, high=avg+half, values=xs)


def measures(run):
    p = run["performance"]
    values = dict(quality=run["score"], speed=p["speed"], pacing=p["pacing"])
    if p["scale"] is not None:
        values["scaling"] = p["scale"]
    for field in ("median_ms","p95_ms","within_budget"):
        values[field] = mean(d[field] for d in p["cases"].values())
    for key, case in run["cases"].items():
        values[key+"/quality"] = case["score"]
        for field in ("median_ms","p95_ms","speed"):
            values[key+"/"+field] = p["cases"][key][field]
    return values


def summarize(rounds):
    if not rounds or not rounds[0]:
        raise ValueError("No complete rounds")
    labels = list(rounds[0])
    fields = list(rounds[0][labels[0]])
    if any(list(block) != labels or any(set(row)!=set(fields) for row in block.values())
           for block in rounds):
        raise ValueError("Incomplete paired measurements")
    summaries, paired = {}, {}
    for label in labels:
        summaries[label] = {}
        if label != labels[0]:
            paired[label] = {}
        for field in fields:
            samples = [b[label][field] for b in rounds]
            stats = interval(samples)
            # Intersect marginal intervals with the known support of the mean.
            stats["raw_low"], stats["raw_high"] = stats["low"], stats["high"]
            stats["low"] = max(0, stats["low"])
            if not field.endswith("_ms"):
                stats["high"] = min(100, stats["high"])
            summaries[label][field] = stats
            if label != labels[0]:
                paired[label][field] = interval([x-b[labels[0]][field] for x,b in zip(samples, rounds)])
    return dict(builds=summaries, paired=paired)


def check_run(run, plan, index, seen):
    m = run["manifest"]
    build = plan["builds"][index]
    if (m["machine"] != plan["machine"] or run["protocol"]["profile"] != plan["profile"]
            or any(m[k] != build[k] for k in ("revision","sha256"))):
        raise ValueError("Machine, profile or build changed during experiment")
    evidence = fingerprint([m["sha256"],m["recordings"]])
    if evidence in seen:
        raise ValueError("Duplicate recording cannot count as another repeat")
    seen.add(evidence)
    if not run["performance"] or any(not any(f.endswith(".bin") for f in files)
                                     for files in m["recordings"].values()):
        raise ValueError("Experiments require step timings and mesh tracks")


def publish(root, history=None):
    plan = json.loads((root/"plan.json").read_text(encoding="utf8"))
    labels = [b["label"] for b in plan["builds"]]
    n = len(plan["order"])
    monitored = plan["version"] == 2
    if monitored and not 1<=plan["warmup_steps"]<=240:
        raise ValueError("Invalid warm-up count")
    if (plan["version"] not in (1,2) or len(set(labels))!=len(labels) or not labels or not 3<=n<=31
            or any(sorted(block)!=list(range(len(labels))) for block in plan["order"])):
        raise ValueError("Invalid trial plan")
    rounds, all_runs, seen, readings = [], {}, set(), []
    for number in range(1,n+1):
        runs, folders = {}, {}
        readings.append({})
        for index,label in enumerate(labels):
            folder = root/f"round-{number:02}-{index}"
            run = examine(folder,{})
            run["performance"] = performance(folder,run)
            check_run(run,plan,index,seen)
            if monitored:
                readings[-1][label] = check_measurement(folder,run,plan)
            elif "warmup_steps" in run["manifest"]:
                raise ValueError("Monitored recordings require a performance plan")
            runs[label], folders[label] = run, folder
            all_runs[f"{label} / {number}"] = run
        compare_matrix(runs)
        out = root/f"detail-{number}"
        out.mkdir(exist_ok=True)
        export(runs,folders,out)
        for label,run in runs.items():
            for key,case in run["cases"].items():
                ref = all_runs[f"{labels[0]} / 1"]["cases"][key]
                if any(case[k]!=ref[k] for k in ("mesh","initial","name","geometry","pose_hash")):
                    raise ValueError(f"{key} changed between rounds")
        (out/"results.json").write_text(json.dumps(dict(runs=runs,lab={}),allow_nan=False),encoding="utf8")
        (out/"index.html").write_text(report(runs,{},series(runs,None)),encoding="utf8")
        rounds.append({label:measures(run) for label,run in runs.items()})
    result = summarize(rounds)
    result["plan"] = plan
    if monitored:
        audit = assess(result["builds"],readings)
        result["timing"] = audit
        print("Timing session",audit["status"],audit["reasons"])
        if audit["reasons"]:
            if history:
                print("Shared history skipped. Keeping all measurements in the session directory.")
            history = None
    page = dashboard(result)
    series(all_runs,history or root/"history.json")
    (root/"summary.json").write_text(json.dumps(result,indent=2,allow_nan=False),encoding="utf8")
    (root/"index.html").write_text(page,encoding="utf8")
    print((root/"index.html").resolve())

def display(stats, signed=False):
    x = stats["mean"]
    avg = f"{x:+.2f}" if signed else f"{x:.2f}"
    spread = f'[{stats["low"]:.2f}, {stats["high"]:.2f}]' if stats["sd"] else "identical"
    return f"<b>{avg}</b> <small>{spread}</small>"


def dashboard(result):
    plan = result["plan"]
    labels = list(result["builds"])
    fields = dict(quality="Quality", speed="Speed", pacing="Pacing", scaling="Scaling",
                  median_ms="Median ms", p95_ms="p95 ms", within_budget="Within budget %")
    first = result["builds"][labels[0]]
    keys = [k for k in fields if k in first]
    fixtures = [k.split("/")[0] for k in first if k.endswith("/quality")]
    rows = []
    for label,values in result["builds"].items():
        rows.append([escape(label)]+[display(values[k]) for k in keys])
    parts = [f'<small>SOLVER LAB &nbsp; / &nbsp; {plan["profile"].upper()} &nbsp; / &nbsp; {len(plan["order"])} ROUNDS &nbsp; / &nbsp; {escape(plan["machine"])}</small>',
             '<h1>Quality and performance</h1>',
             '<p>Each dot represents one complete run. Diamonds show means. Whiskers show separate 95% confidence intervals for each mean.</p>',
             '<section><nav><select id="fixture" aria-label="Fixture"><option value="">All cases</option>'+
             ''.join(f'<option value="{k}/">{k}</option>' for k in fixtures)+'</select>'+
             '<select id="metric" aria-label="Performance metric"><option value="speed">Speed score</option><option value="median_ms">Median step time (ms)</option><option value="p95_ms">p95 step time (ms)</option></select>'+
             '<label><input id="full" type="checkbox"> Start axes at zero</label></nav>',
             '<div id="legend"></div><svg id="plot" viewBox="0 0 960 340" role="img" aria-label="Quality versus performance"></svg></section>',
             '<section><h2>Run averages</h2><p>Mean and 95% interval across rounds. Identical means every round returned the same reading. Timing columns average the per-case statistics. Mean intervals respect metric bounds. Original limits are saved in summary.json.</p>',
             table(["Build"]+[fields[k] for k in keys],rows),'</section>']
    if "timing" in result:
        parts.insert(2,panel(result["timing"],plan["warmup_steps"],table))
    if result["paired"]:
        parts += [f'<section><h2>Paired changes from {escape(labels[0])}</h2><p>Each comparison subtracts the baseline from the same round. Positive scores and lower milliseconds favor the candidate. A range spanning zero leaves the direction uncertain.</p>']
        parts.append(table(["Measure"]+labels[1:],[[fields[k]]+[display(d[k],True) for d in result["paired"].values()] for k in keys]))
        parts.append('</section><section><h2>Changes by case</h2>')
        parts.append(table(["Fixture","Candidate","Quality","Speed","Median ms","p95 ms"],
            [[key,escape(name)]+[display(d[key+"/"+f],True) for f in ("quality","speed","median_ms","p95_ms")]
             for key in fixtures for name,d in result["paired"].items()]))
        parts.append('</section>')
    parts.append('<section><h2>Recorded rounds</h2>')
    parts.append(table(["Round","Execution order","Inspect"]+labels,
        [[i+1,escape(" → ".join(labels[j] for j in block)),
          f'<a href="detail-{i+1}/index.html">Scores</a> · <a href="detail-{i+1}/viewer.html">Shapes</a>']+
         [f'{d["quality"]["values"][i]:.2f} / {d["speed"]["values"][i]:.2f}' for d in result["builds"].values()]
         for i,block in enumerate(plan["order"])]))
    parts.append('<p>Round columns show quality / speed. Revisions recorded at collection</p>')
    parts.extend(f'<div>{escape(b["label"])} · <code>{escape(b["revision"])}</code></div>' for b in plan["builds"])
    parts.append('</section><section><h2>Reading uncertainty</h2><p>Two-sided Student t intervals use complete rounds as independent observations. Paired intervals use within-round differences. They assume approximately normal run means or differences. Small samples and background load can make estimates unstable. Intervals are pointwise, with no adjustment for multiple comparisons.</p><p>Fixed results describe repeatability on these cases only. They cannot establish physical accuracy or predict behavior on unseen garments. Speed is a solver rating, independent of quality. Rendering time is excluded.</p></section>')
    template = Path(__file__).with_name("trials.html").read_text(encoding="utf-8-sig")
    data = json.dumps(list(result["builds"].items()),allow_nan=False).replace("<","\\u003c")
    start, end = template.split("<!--REPORT-->")
    return start+"".join(parts)+end.replace("/*DATA*/",data)
