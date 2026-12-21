"""Continuous engineering score for a fixed set of TwinTailor probe recordings."""
import argparse
import csv
import html
import json
import math
from pathlib import Path
import re
from statistics import mean

from collect import CASES, SPEC

WEIGHTS = {"crossings": 40, "body": 20, "gap": 20, "closure": 10, "motion": 10}


def credit(value, scale):
    return 100 / (1 + value/scale)


def projection(triangles, pitch=.05):
    """Union of projected triangles, integrating merged scanline spans in cm."""
    lines = {}
    for tri in triangles:
        y = [v[1] for v in tri]
        for j in range(math.ceil(min(y)/pitch-.5), math.ceil(max(y)/pitch-.5)):
            height = (j+.5)*pitch
            hits = []
            for (x0,y0),(x1,y1) in zip(tri, tri[1:]+tri[:1]):
                if (y0 <= height < y1) or (y1 <= height < y0):
                    hits.append(x0+(height-y0)*(x1-x0)/(y1-y0))
            if len(hits) == 2:
                lines.setdefault(j, []).append(tuple(sorted(hits)))
    area = 0.
    for spans in lines.values():
        end = -math.inf
        for a,b in sorted(spans):
            area += max(0, b-max(a,end))*pitch
            end = max(b,end)
    return area


def drape(path):
    vertices, triangles = [], []
    panel = None
    for line in path.read_text().splitlines():
        key, *args = line.split()
        if key == "o":
            panel = args[0]
        if key == "v":
            vertices.append((float(args[0]), float(args[2])))
        if key == "f" and panel == "panel1":
            triangles.append([vertices[int(idx)-1] for idx in args])
    if not triangles:
        raise ValueError("Missing round cloth")
    return 100*(projection(triangles)/math.pi-12**2)/(30**2-12**2)


FOLDS = ("fold top", "fold middle", "fold bottom")


def evaluate(folder, key, *, fixture=None):
    log = (folder/(key+".txt")).read_text(encoding="utf8", errors="replace")
    with (folder/(key+".csv")).open(newline="", encoding="utf8") as f:
        rows = list(csv.DictReader(f))
    times = [i/4 for i in range(17)]
    sample = fixture["sample"] if fixture else CASES[key]
    roll = sample.startswith("sleeve")
    rounds = int(sample[-1]) if roll else 0
    if roll:
        times.append(4+(4*80*rounds+120)/60)
    if "the pattern has a problem" in log:
        raise ValueError(f"{key} has a pattern error")
    if fixture and rows:
        label = rows[0]["case"]
        prefix = sample+("." if sample.isdigit() else ",")
        suffix = f', particles {fixture["spacing"]:.2f} cm'
        if fixture["name"]:
            suffix += ", "+fixture["name"]
        if not label.startswith(prefix) or not label.endswith(suffix):
            raise ValueError(f"{key} fixture mismatch: {label}")
    if len(rows) != len(times) or "over the budget" in log or "BROKEN" in log:
        raise ValueError(f"{folder}/{key} incomplete or broken")
    for t, r in zip(times, rows):
        for k in r.keys()-{"case", "state"}:
            if k in FOLDS and r[k] == "":
                r[k] = None
                continue
            r[k] = float(r[k])
            if not math.isfinite(r[k]):
                raise ValueError("Nonfinite probe reading")
        if fixture and not 0 <= r["between layers"] <= r["crossings"]:
            raise ValueError("Invalid inter-layer crossing count")
        if (abs(r["cloth seconds"]-t) > .0001 or r["case"] != rows[0]["case"]
                or not re.fullmatch(r"sewn|sewing|[0-9]+ open", r["state"])
                or min(r[k] for k in ("crossings","in body","fastest cm/s","widest stitch cm")) < 0):
            raise ValueError(f"Bad sample in {folder}/{key} at {t}")
    mesh = re.search(r"(\d+) panels, (\d+) particles, (\d+) triangles, (\d+) stitches", log)
    if not mesh:
        raise ValueError(f"Missing mesh for {key}")
    panels, points, faces, seams = map(int, mesh.groups())
    late = rows[8:17]
    final = rows[-1]
    # The arranged pose can already intersect. Record it for matching, never grade it.
    def during(fn):
        value = mean(fn(r) for r in late)
        return (value+fn(final))/2 if roll else value
    def depth(r):
        return max(0., -10*r["deepest cm"])
    crossings = during(lambda r: credit(r["crossings"], 2))
    held, released, lift = [], [], []
    if roll:
        pairs = re.findall(r"^ROLL,.*?,(\d+),([1-4]),(\d+),(\d+)$", log, re.M)
        lift = [float(x) for x in re.findall(r"^UP,([-\d.]+) of 12,", log, re.M)]
        sequence = [(str(i+1),q) for i in range(rounds) for q in "1234"]
        if [(i,q) for i,q,_,_ in pairs] != sequence or len(lift) != len(sequence) or not all(map(math.isfinite,lift)):
            raise ValueError("Missing sleeve events")
        held, released = [int(x) for _,_,x,_ in pairs], [int(x) for _,_,_,x in pairs]
        # Refusing to follow the hand must not earn full contact credit.
        tracking = mean(max(0., 1-abs(x-12)/12) for x in lift)
        crossings = tracking*(.5*credit(final["crossings"],2)+.5*mean(credit(x,2) for x in held+released))
    motion = mean(credit(r["fastest cm/s"],5) for r in rows[13:17])
    if roll:
        motion = (motion+credit(final["fastest cm/s"],5))/2
    metrics = dict(crossings=crossings, motion=motion)
    if sample != "drape" and not sample.startswith("strip-"):
        metrics["body"] = during(lambda r: (credit(depth(r),1)+credit(r["in body"],2))/2)
    if seams:
        metrics["gap"] = during(lambda r: credit(10*r["widest stitch cm"],1))
        metrics["closure"] = 100*mean(r["state"] == "sewn" for r in rows[1:17])
    score = sum(WEIGHTS[k]*v for k,v in metrics.items())/sum(WEIGHTS[k] for k in metrics)
    objects = list((folder/key).glob("*.obj"))
    if len(objects) != 1:
        raise ValueError(f"Missing or ambiguous geometry in {key}")
    return dict(name=final["case"], mesh=[panels,points,faces,seams],
                initial=[rows[0][k] for k in ("crossings","in body","lowest cm","highest cm","widest stitch cm")],
                score=score, metrics=metrics, crossings=final["crossings"], held=held, released=released,
                lift_cm=lift, depth_mm=depth(final), gap_mm=10*final["widest stitch cm"],
                speed_cm_s=final["fastest cm/s"], stretch_pct=final["stretch %"], state=final["state"],
                first_sewn_s=next((r["cloth seconds"] for r in rows[:17] if r["state"]=="sewn"),None),
                ms_step=mean(r["ms a step"] for r in rows[1:17]),
                drape_pct=drape(objects[0]) if sample=="drape" else None,
                history=rows)


def evaluate_run(folder):
    run = json.loads((folder/"run.json").read_text())
    if run["spec"] != SPEC:
        raise ValueError("Different suite configuration")
    cases = {k:evaluate(folder,k) for k in CASES}
    summary = {k:mean(c["metrics"][k] for c in cases.values() if k in c["metrics"]) for k in WEIGHTS}
    return dict(manifest=run, cases=cases, metrics=summary, score=mean(c["score"] for c in cases.values()))


def compare(runs):
    baseline = next(iter(runs.values()))
    for run in runs.values():
        for key,c in run["cases"].items():
            ref = baseline["cases"][key]
            if any(c[k] != ref[k] for k in ("name","mesh","initial")):
                raise ValueError(f"Unmatched starting conditions for {key}")
            c["delta"] = c["score"]-ref["score"]
        run["delta"] = run["score"]-baseline["score"]
        run["without"] = {key:mean(c["delta"] for k,c in run["cases"].items() if k != key)
                          for key in CASES}
    return runs


def dashboard(runs, target=None):
    esc = html.escape
    def delta(x):
        return f'<span class="{"up" if x>=0 else "down"}">{x:+.2f}</span>'
    def table(headers, rows):
        return '<div class="scroll"><table><thead><tr>'+''.join(f'<th>{esc(k)}</th>' for k in headers)+'</tr></thead><tbody>'+''.join(
            '<tr>'+''.join(f'<td>{x}</td>' for x in row)+'</tr>' for row in rows)+'</tbody></table></div>'
    def mark(x):
        return f'<i style="--pct:{x:.4f}%"></i> {x:.2f}'
    base = esc(next(iter(runs)))
    page = ["""<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Cloth solver · Engineering comparison</title><style>
*{box-sizing:border-box}body{background:#f6f6f1;color:#19353c;font:15px/1.5 system-ui;margin:32px auto;max-width:1180px;padding:0 22px}
header,section,details{margin:18px 0;background:white;border:1px solid #dfe4de;border-radius:12px;padding:18px 24px}
h1{font:36px Georgia;margin:5px 0}h2,summary{font-size:18px;font-weight:600;margin:0 0 10px}summary{cursor:pointer}
small,th{font-size:12px;letter-spacing:.04em;color:#52666b}p{margin:8px 0}.scroll{overflow:auto}
.cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:16px}
article{background:#153e41;color:white;border-radius:12px;padding:16px 24px}b{font:40px Georgia;display:block}
article .up,article .down{color:white}article p{color:#c4e6de;margin:0}
.up{color:#09715e}.down{color:#af411d}span{font-weight:600;margin-left:8px}
table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums}th,td{text-align:right;padding:7px;white-space:nowrap;border-bottom:1px solid #eef0ed}
th:first-child,td:first-child{text-align:left}i{display:inline-block;width:64px;height:7px;border-radius:6px;background:linear-gradient(to right,#118276 var(--pct),#e6eeec var(--pct))}
</style><small>TWIN TAILOR &nbsp; / &nbsp; SOLVER LAB &nbsp; / &nbsp; SUITE 01</small>
<h1>Cloth solver comparison</h1>""",
        f'<p>Engineering score out of 100 · 8 cases · 2 cm spacing · changes relative to {base}</p><div class="cards">']
    for name,r in runs.items():
        page.append(f'<article>{esc(name)}<b>{r["score"]:.2f}</b><p>{delta(r["delta"])} points · {sum(int(c["crossings"]) for c in r["cases"].values())} final crossings</p></article>')
    page.append('</div>')
    if any("repeat" in r for r in runs.values()):
        page.append('<p>Repeat scores · '+' &nbsp; / &nbsp; '.join(
            f'{esc(n)} {r["repeat"]["score"]:.2f} (largest case shift {r["repeat"]["max_case_change"]:.2f})'
            for n,r in runs.items() if "repeat" in r)+'</p>')
    page.append('<section><h2>Quality by garment</h2>')
    page.append(table(["Case",*runs], [[esc(c["name"].split(",")[0])]+[
        mark(r["cases"][k]["score"])+(delta(r["cases"][k]["delta"]) if j else "")
        for j,r in enumerate(runs.values())] for k,c in next(iter(runs.values()))["cases"].items()]))
    page.append('</section><section><h2>Where points changed</h2>')
    page.append(table(["Component",*runs], [[k.title()]+[mark(r["metrics"][k]) for r in runs.values()] for k in WEIGHTS]))
    page.append('<p>Component means cover applicable cases. Each garment has equal weight overall. Higher scores indicate fewer observed problems under this protocol.</p></section>')
    page.append('<section><h2>Round fabric on a plate</h2><p>Projected drape coefficient · 60 cm specimen on a 24 cm support. Compare with a physical swatch of the same fabric and dimensions.</p>')
    page.append(table(["Build","Coefficient","Absolute difference"],[[esc(name),f'{r["cases"]["drape"]["drape_pct"]:.2f}%',
              "No measurement" if target is None else f'{abs(r["cases"]["drape"]["drape_pct"]-target):.2f} pp'] for name,r in runs.items()]))
    page.append('</section><section><h2>Raw observations</h2><p>Final values except for mean cost over the initial 4 s and first observed closure. The sleeve includes a subsequent hand roll. Timings are descriptive.</p>')
    for key in CASES:
        case = next(iter(runs.values()))["cases"][key]
        page.append(f'<details><summary>{esc(case["name"])} · {case["mesh"][2]:,} triangles · {int(case["initial"][0])} initial crossings</summary>')
        rows = []
        for name,r in runs.items():
            c = r["cases"][key]
            rows.append([esc(name),int(c["crossings"]),f'{c["depth_mm"]:.2f}',f'{c["gap_mm"]:.3f}',
                         c["first_sewn_s"] if c["first_sewn_s"] is not None else "open",
                         f'{c["speed_cm_s"]:.2f}',f'{c["stretch_pct"]:.1f}',f'{c["ms_step"]:.1f}'])
        page.append(table(["Build","Crossings","Inside mm","Gap mm","Sewn s","cm/s","Stretch %","ms/step"],rows))
        if key == "roll":
            page.append(table(["Build","Held crossings","Released crossings","Lift cm / 12"],
                              [[esc(n)]+[", ".join(map(str,r["cases"][key][k])) for k in ("held","released","lift_cm")] for n,r in runs.items()]))
        page.append(table(["Build","Crossings sampled every 0.25 s from 0 to 4 s"],
                          [[esc(n)," · ".join(str(int(t["crossings"])) for t in r["cases"][key]["history"][:17])] for n,r in runs.items()]))
        page.append("</details>")
    page.append("""</section><section><h2>Reading the score</h2>
<p>Crossings 40%, body penetration 20%, seam gap 20%, sewn time fraction 10%, residual motion 10%. Missing dimensions are excluded and remaining weights rescaled. The first pose is excluded. See the protocol for time windows and credit curves.</p>
<p>The score measures solver behavior on these fixtures. It cannot certify fit, material fidelity or collision freedom between samples. Drape and stretch need material references. Runtime is separate.</p></section>""")
    return "".join(page)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", help="label=directory, baseline first")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--drape-pct", type=float, help="Measured matching swatch, percentage points")
    parser.add_argument("--repeat", action="append", default=[], help="label=directory for a second run")
    args = parser.parse_args()
    if args.drape_pct is not None and not 0 <= args.drape_pct <= 100:
        parser.error("Expected a drape coefficient between 0 and 100")
    runs = {}
    for pair in args.runs:
        label, _, folder = pair.partition("=")
        if not label or not folder or label in runs:
            parser.error("Use a unique label=directory per recording")
        runs[label] = evaluate_run(Path(folder))
    compare(runs)
    for pair in args.repeat:
        label, _, folder = pair.partition("=")
        if label not in runs or not folder or "repeat" in runs[label]:
            parser.error("Provide one repeat per known label")
        repeat = evaluate_run(Path(folder))
        original = runs[label]
        if original["manifest"]["sha256"] != repeat["manifest"]["sha256"]:
            raise ValueError("Repeat requires the same executable")
        for key,c in repeat["cases"].items():
            if any(c[k] != original["cases"][key][k] for k in ("name","mesh","initial")):
                raise ValueError("Repeat has a different starting condition")
        repeat["max_case_change"] = max(abs(c["score"]-original["cases"][k]["score"])
                                        for k,c in repeat["cases"].items())
        original["repeat"] = repeat
    data = dict(protocol=SPEC, weights=WEIGHTS, measured_drape_pct=args.drape_pct, runs=runs)
    args.out.mkdir(exist_ok=True, parents=True)
    (args.out/"results.json").write_text(json.dumps(data, indent=2, allow_nan=False), encoding="utf8")
    (args.out/"index.html").write_text(dashboard(runs, args.drape_pct), encoding="utf8")
    for label, run in runs.items():
        print(f'{label}: {run["score"]:.2f} ({run["delta"]:+.2f})')
