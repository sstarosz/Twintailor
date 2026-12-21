"""Timing diagnostics for controlled trials. Never remove individual rounds."""
from html import escape
from math import isfinite
from statistics import mean, stdev

LIMITS = dict(busy_pct=20, busy_fraction=.20, coverage=.95, variation_pct=15,
              drift_pct=20, gap_seconds=1.5)


def background(cpu):
    if not isinstance(cpu, dict):
        return None
    x = cpu.get("background")
    return x if isinstance(x,(int,float)) and isfinite(x) and 0<=x<=100 else None


def inspect_case(record):
    before = background(record.get("before"))
    duration = valid = busy = weighted = 0.
    longest = 0.
    samples = record.get("samples",[])
    for i, sample in enumerate(samples):
        dt = sample["seconds"]
        # Process exit can fall on the same clock tick as the preceding poll.
        if dt==0 and i==len(samples)-1 and sample.get("cpu") is None:
            continue
        if not isfinite(dt) or dt<=0:
            raise ValueError("Invalid CPU sample duration")
        duration += dt
        longest = max(dt,longest)
        value = background(sample.get("cpu"))
        if value is not None:
            valid += dt
            weighted += dt*value
            if value > LIMITS["busy_pct"]:
                busy += dt
    issues = []
    if not duration or valid < LIMITS["coverage"]*duration or before is None:
        issues.append("missing CPU data")
    if longest > LIMITS["gap_seconds"]:
        issues.append("sampling gap")
    if valid and busy/valid >= LIMITS["busy_fraction"]:
        issues.append("background CPU")
    return dict(before=before, seconds=duration, coverage=valid/duration if duration else 0,
                background=weighted/valid if valid else None, busy_seconds=busy,
                warmup_ms=record.get("warmup_ms"), issues=issues)


def warmup_duration(folder,key,steps):
    lines = (folder/(key+".txt")).read_text(errors="replace").splitlines()
    markers = [line.split(",") for line in lines if line.startswith("WARMUP,")]
    if len(markers)!=1 or len(markers[0])!=3 or int(markers[0][1])!=steps:
        raise ValueError(f"{key} missing expected warm-up")
    ms = float(markers[0][2])
    if not isfinite(ms) or ms<=0:
        raise ValueError("Invalid warm-up duration")
    return ms


def check_measurement(folder,run,plan):
    m = run["manifest"]
    if m.get("warmup_steps")!=plan["warmup_steps"]:
        raise ValueError("Warm-up length changed")
    cases = {}
    for key in run["cases"]:
        ms = warmup_duration(folder,key,plan["warmup_steps"])
        record = m.get("cpu",{}).get(key,{})
        if record and record.get("warmup_ms")!=ms:
            raise ValueError("Warm-up evidence mismatch")
        cases[key] = inspect_case(dict(record,warmup_ms=ms))
    return cases


def stability(values):
    cv = 100*stdev(values)/mean(values)
    half = len(values)//2
    drift = 100*(mean(values[-half:])/mean(values[:half])-1)
    issues = []
    if cv>LIMITS["variation_pct"]:
        issues.append("repeat variation")
    if abs(drift)>LIMITS["drift_pct"]:
        issues.append("timing drift")
    return dict(cv=cv,drift=drift,issues=issues)


def assess(builds,readings):
    counts, spread = {}, {}
    for block in readings:
        for cases in block.values():
            for case in cases.values():
                for reason in case["issues"]:
                    counts[reason] = counts.get(reason,0)+1
    for label, metrics in builds.items():
        spread[label] = {}
        for field,stats in metrics.items():
            if field=="median_ms" or field.endswith("/median_ms"):
                item = stability(stats["values"])
                spread[label][field] = item
                for reason in item["issues"]:
                    counts[reason] = counts.get(reason,0)+1
    return dict(status="unreliable" if counts else "no flags",reasons=counts,
                limits=LIMITS, stability=spread, rounds=readings)


def panel(audit,steps,table):
    def pct(x):
        return "missing" if x is None else f"{x:.1f}%"
    reasons = " · ".join(f"{escape(key)} ({n})" for key,n in audit["reasons"].items())
    if reasons:
        message = ('<strong style="color:#96391c">Unreliable timing session</strong> · '
                   'Keep these readings for diagnosis. Repeat under stable load before comparing speed.')
    else:
        message = '<strong>No timing flags</strong> · Review the paired intervals before drawing conclusions.'
    page = ['<section>',message,f'<p>{steps} unscored steps on a disposable cloth per case. {reasons}</p>',
            '<details><summary>Inspect CPU load and repeat stability</summary>',
            '<p>CPU percentages exclude the probe. Busy time counts intervals above 20% background CPU. '
            'Flags apply at 20% busy time per fixture, missing preflight, under 95% sample coverage, '
            'a gap over 1.5 s, over 15% relative standard deviation or over 20% drift in median step time.</p>']
    page.append(table(["Build","Fixture","Relative SD","Drift","Flags"],[
        [escape(label),escape(k.split("/")[0]) if "/" in k else "All",pct(d["cv"]),pct(d["drift"]),", ".join(d["issues"])]
        for label,fields in audit["stability"].items() for k,d in fields.items()]))
    page.append(table(["Round","Build","Fixture","Warm-up ms","Before","During","Busy s","Coverage","Flags"],[
        [i,escape(label),escape(key),f'{d["warmup_ms"]:.1f}',pct(d["before"]),pct(d["background"]),
         f'{d["busy_seconds"]:.2f}',pct(100*d["coverage"]),", ".join(d["issues"])]
        for i,block in enumerate(audit["rounds"],1) for label,cases in block.items() for key,d in cases.items()]))
    return "".join(page)+"</details></section>"
