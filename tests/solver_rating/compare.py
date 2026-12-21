"""Generate a self-contained solver comparison and machine-readable data."""
import argparse
from html import escape
import json
from pathlib import Path
from statistics import mean

from study import compare_matrix, examine
from swatches import read_lab


def change(value):
    kind = "up" if value > .005 else "down" if value < -.005 else ""
    return f'<span class="{kind}">{value:+.2f}</span>'


def table(head, rows):
    return ('<div class="scroll"><table><thead><tr>'+''.join(f'<th>{escape(x)}</th>' for x in head)+
            '</tr></thead><tbody>'+''.join('<tr>'+''.join(f'<td>{x}</td>' for x in row)+'</tr>'
                                           for row in rows)+'</tbody></table></div>')


def chart(series, scale):
    def line(values, color):
        points = ' '.join(f'{4+i*172/(len(values)-1):.2f},{36-32*x/scale:.2f}' for i,x in enumerate(values))
        return f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="2"/>'
    return ('<svg viewBox="0 0 180 40" width="180" height="40" role="img" aria-label="Sample history">'
            '<path d="M4 36H176" stroke="#bccbc9"/>'+
            ''.join(line(s, color) for s,color in zip(series, ["#06776d","#b65029","#596aa5"]))+'</svg>')


def name_of(key, c):
    return escape(c["name"].split(",")[0])+" · "+key


def diagnostics(runs, rows):
    def fmt(x):
        return "—" if x is None else f"{x:.2f}"
    def rev(row):
        base, sep, suffix = row["revision"].partition("+")
        return escape((base[:10] if len(base)==40 else base)+sep+suffix)
    page = ['<section id="history"><h2>Revision history</h2><p>In recording order. Repeat runs are separate observations. Compare timings only on the same machine and build configuration.</p>']
    fields = ["quality","speed","pacing","scale"]
    page.append(table(["Run","UTC date","Revision","Machine","Quality","Speed","Pacing","Scaling"],
        [[escape(row["label"]),escape(row["recorded"][:10]),rev(row),escape(row["machine"]),
          *[fmt(row[f]) for f in fields]] for row in rows]))
    trends = []
    for field in fields+list(rows[0]["groups"]):
        values = [row[field] if field in fields else row["groups"][field] for row in rows]
        if len(values)<2 or None in values or (field in fields[1:] and len({row["machine"] for row in rows})>1):
            continue
        low, high = min(values),max(values)
        span = max(1,high-low)
        trends.append([escape(field.capitalize()),chart([[v-low+.1*span for v in values]],1.2*span),
                       fmt(low),fmt(high),change(values[-1]-values[-2]),change(values[-1]-values[0])])
    if trends:
        page.append(table(["Measure","Trend · own range","Min","Max","Last change","Since first"],trends))
    page.append('</section><section id="performance"><h2>Solver performance</h2><p>Higher is better. Each fixture has one vote. Speed earns 50 at a median step of 16.67 ms. Pacing measures median / p95. Scaling tracks the worst increase in cost per triangle over coarse meshes. These ratings have no weight in quality.</p>')
    page.append("<p>Single-run measurements can fluctuate with background load. Repeat on an idle host before drawing performance conclusions.</p>")
    details, scaling = [], []
    for label, run in runs.items():
        perf = run["performance"]
        if not perf:
            page.append(f'<p>{escape(label)} has no individual step timings.</p>')
            continue
        for key,d in perf["cases"].items():
            details.append([f'<a href="viewer.html?candidate={list(runs).index(label)}#{key}">{key}</a>',escape(label),d["steps"],
                            *[fmt(d[f]) for f in ["median_ms","p95_ms","within_budget","speed","pacing"]],
                            fmt(d.get("handling",{}).get("p95_ms"))])
        for key,d in perf["scaling"].items():
            scaling.append([key,escape(label),*map(fmt,d["ms_per_1k"]),fmt(d["score"])])
    if scaling:
        page.append(table(["ms / 1k triangles","Build","Coarse","Medium","Fine","Scaling"],scaling))
    if details:
        page.append('<p>Solver time per step, excluding rendering. Handling isolates the sleeve grabs and releases. Click a case to compare shapes.</p>')
        page.append(table(["Case","Build","Steps","Median ms","p95 ms","≤16.67 ms %","Speed","Pacing","Handling p95 ms"],details))
    changes = []
    for label,run in list(runs.items())[1:]:
        for key,case in run["cases"].items():
            track = case["displacement"]
            worst = max(track,key=lambda x:x["rms_mm"])
            changes.append([f'<a href="viewer.html?candidate={list(runs).index(label)}#{key}">{key}</a>',escape(label),
                            fmt(track[-1]["rms_mm"]),fmt(track[-1]["peak_mm"]),
                            fmt(worst["rms_mm"]),fmt(worst["step"]/60)])
    if not changes:
        page.append('<p id="shapes">Add a second build to measure shape changes.</p>')
    if changes:
        page.append('</section><section id="shapes"><h2>Shape changes</h2><p>World-space movement from the first build, including rigid motion. Sorted by final RMS. Differences carry no quality weight.</p>')
        page.append(table(["Case","Build","Final RMS mm","Final peak mm","Largest RMS mm","At second"],
                          sorted(changes,key=lambda row:-float(row[2]))))
    return "".join(page)+"</section>"


def report(runs, lab, rows=None):
    ref = next(iter(runs.values()))
    spec = ref["protocol"]
    head = list(runs)
    page = ["""<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Cloth solver • comparison</title><style>
*{box-sizing:border-box}body{background:#f6f5f0;color:#1b383b;margin:32px auto;max-width:1220px;padding:0 24px;font:15px/1.5 system-ui}
h1,h2{font-family:Georgia;font-weight:400;margin:6px 0}h1{font-size:38px}h2{font-size:26px}
section,details{background:white;border:1px solid #dedfd8;padding:18px 22px;margin-top:18px;border-radius:12px}
a{color:#11685e;text-decoration:none}nav{display:flex;flex-wrap:wrap;gap:18px;margin:12px 0 18px;font-weight:600}
.cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(230px,1fr));gap:15px}
article{background:#123e40;color:#fff;padding:19px 24px;border-radius:12px}article b{font:40px Georgia;display:block}
article small{color:#c5e1d6}p,small{color:#526a6a;margin:5px 0 12px}small{font-size:12px;letter-spacing:.04em}
.scroll{overflow:auto}table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums}th,td{text-align:right;padding:8px;white-space:nowrap;border-bottom:1px solid #ebefec}
td:first-child,th:first-child{text-align:left}th{font-size:12px;color:#57706e}td span{display:inline-block;width:64px;font-weight:600}
.up{color:#006c5b}.down{color:#b03819}summary{cursor:pointer;font-weight:600}
svg{vertical-align:middle}i{display:inline-block;width:92px;height:7px;border-radius:4px;margin-right:8px;background:linear-gradient(to right,#08796e var(--v),#e2edeb var(--v))}
</style><body>""",
        f'<small>TWIN TAILOR &nbsp; / &nbsp; SOLVER LAB &nbsp; / &nbsp; 02 &nbsp; • &nbsp; {spec["profile"].upper()}</small>',
        '<h1>Cloth solver comparison</h1>',
        f'<p>{len(spec["cases"])} cases · 5 equally weighted families · changes relative to {escape(head[0])} · '
        + (f'{len(lab)} physical reference sets' if lab else 'Physical accuracy unmeasured')+'</p>',
        '<nav><a href="viewer.html">Compare shapes</a><a href="#shapes">Shape changes</a><a href="#history">History</a><a href="#performance">Performance</a><a href="#cases">Cases</a><a href="#layer">Layers</a><a href="#hands">Handling</a><a href="#pleats">Pleats</a><a href="#lab">Swatches</a><a href="#mesh">Mesh sensitivity</a></nav><div class="cards">']
    for label,r in runs.items():
        page.append(f'<article>{escape(label)}<b>{r["score"]:.2f}</b><small>{r["delta"]:+.2f} points · '
                    f'{sum(c["delta"]>.005 for c in r["cases"].values())} higher · '
                    f'{sum(c["delta"]<-.005 for c in r["cases"].values())} lower</small></article>')
    page.append('</div><section><h2>Engineering scores</h2><p>Higher is better under this protocol. These points measure observed behavior. They do not measure physical accuracy.</p>')
    def cols(get):
        return [f'<i style="--v:{get(r):.4f}%"></i>{get(r):.2f}'+(change(get(r)-get(ref)) if i else "")
                for i,r in enumerate(runs.values())]
    page.append(table(["Family",*head],[[group]+cols(lambda r:r["groups"][group]) for group in ref["groups"]]))
    for label,r in list(runs.items())[1:]:
        w = r["without_group"]
        page.append(f'<p>{escape(label)} · omitting one family at a time gives a change of {min(w.values()):+.2f} to {max(w.values()):+.2f} points.</p>')
        if r["without_case"]:
            omitted = min(r["without_case"], key=r["without_case"].get)
            page.append(f'<p>Smallest change when one case is omitted and all families remain covered · '
                        f'{r["without_case"][omitted]:+.2f} points without {omitted}.</p>')
        worse = r["crossing_regressions"]
        if worse:
            page.append(f'<h2>More final crossings · {escape(label)}</h2>')
            page.append(table(["Fixture","Baseline","Candidate","Extra pairs","Case score Δ"],
                         [[key,int(ref["cases"][key]["crossings"]),int(r["cases"][key]["crossings"]),
                           f'+{worse[key]}',change(r["cases"][key]["delta"])]
                          for key in sorted(worse,key=worse.get,reverse=True)]))
    page.append('</section><section id="cases"><h2>Case scores</h2><p>Crossings count intersecting triangle pairs at the last observation. Mesh spacing is in cm.</p>')
    page.append(table(["Fixture","Spacing","Triangles",*head,"Final crossings¹"],
        [[f'<a href="viewer.html#{k}">{name_of(k,c)}</a>',spec["cases"][k]["spacing"],c["mesh"][2]]+cols(lambda r:r["cases"][k]["score"])+
          [" / ".join(str(int(r["cases"][k]["crossings"])) for r in runs.values())] for k,c in ref["cases"].items()]))
    page.append('<small>¹ In column order. Compare like meshes only. Full histories and timings are in results.json.</small></section>')

    def group_rows(group):
        for k,case in spec["cases"].items():
            if case["group"] == group:
                for label,r in runs.items():
                    yield k,escape(label),r["cases"][k]

    page.append('<section id="layer"><h2>Garments worn together</h2><p>Crossings between wear orders at 2–4 s, shown separately from all crossings. A clean final pose can hide an earlier snag.</p>')
    scale = max(1,max(c["layer_peak"] for _,_,c in group_rows("Layers")))
    page.append(table(["Case","Build","Between layers","Peak","Final","All final"],
        [[k,n,chart([[r["between layers"] for r in c["history"][8:17]]],scale),int(c["layer_peak"]),
          int(c["history"][-1]["between layers"]),int(c["crossings"])] for k,n,c in group_rows("Layers")]))
    page.append('</section><section id="hands"><h2>Roll and release</h2><p>Four grips per round, each requesting 12 cm of lift. Pinned grips stay fixed. Compare held and released crossings with the actual lift.</p>')
    page.append(table(["Case","Build","Mean lift cm","Min lift cm","Peak held","Peak released","After settling"],
        [[k,n,f'{mean(c["lift_cm"]):.2f}',f'{min(c["lift_cm"]):.2f}',max(c["held"]),max(c["released"]),int(c["crossings"])]
         for k,n,c in group_rows("Handling")]))
    page.append('</section><section id="pleats"><h2>Fold preservation</h2><p>Turn angle as a percentage of the requested angle, 2–4 s. Top in green, middle in orange and bottom in blue. The table shows final values.</p>')
    scale = max(100,max(max(max(row) for row in c["fold_pct"]) for _,_,c in group_rows("Pleats")))
    page.append(table(["Case","Build","Angle history","Top","Middle","Bottom","All final crossings"],
        [[k,n,chart(zip(*c["fold_pct"]),scale),*[f"{v:.1f}%" for v in c["fold_pct"][-1]],int(c["crossings"])]
         for k,n,c in group_rows("Pleats")]))
    page.append('</section><section id="lab"><h2>Physical swatches</h2><p>60 cm round cloth on a 24 cm support at 4 s. Differences are simulation minus measured mean. Blank references stay unscored.</p>')
    if lab:
        page.append(table(["Fabric","Lot","Trials","Drape mean ± SD (%)","Drop mean ± SD (mm)"],
            [[escape(f),escape(x["lot"]),x["n"],f'{x["drape_pct"]:.2f} ± {x["sd_pct"]:.2f}',f'{x["drop_mm"]:.2f} ± {x["sd_mm"]:.2f}'] for f,x in lab.items()]))
    page.append(table(["Swatch","Build","Drape %","Drop mm","Rim radial RMS mm","Drape Δ pp","Drop Δ mm"],
        [[escape(spec["cases"][k]["name"])+f' · {spec["cases"][k]["spacing"]} cm', n,
          f'{c["drape_pct"]:.2f}',f'{c["drop_mm"]:.1f}',f'{c["radial_rms_mm"]:.1f}',
          *([f'{c["physical"]["drape_pp"]:+.2f}',f'{c["physical"]["drop_mm"]:+.1f}'] if "physical" in c else ["—","—"])]
         for k,n,c in group_rows("Swatches")]))
    page.append('</section><section id="mesh"><h2>Mesh sensitivity</h2><p>Maximum minus minimum across sampled spacings. A smaller spread indicates consistency. It cannot certify the shape.</p>')
    page.append(table(["Build","Poplin drape pp","Poplin drop mm","Shirt lowest point mm"],
        [[escape(n),f'{r["spread"]["drape_pct"]:.2f}',f'{r["spread"]["drop_mm"]:.2f}',
          f'{10*r["spread"]["lowest cm"]:.2f}' if "lowest cm" in r["spread"] else "—"] for n,r in runs.items()]))
    page.append('</section><details><summary>Timing, stretch and stitch diagnostics</summary><p>Mean ms/step over the initial 4 s. Final stretch and gap use the worst edge and stitch. These timings depend on system load.</p>')
    page.append(table(["Fixture","Build","ms/step","Stretch %","Gap mm","Max speed cm/s","Final state"],
        [[k,escape(n),f'{c["ms_step"]:.1f}',f'{c["stretch_pct"]:.1f}',f'{c["gap_mm"]:.3f}',f'{c["speed_cm_s"]:.2f}',escape(c["state"])]
         for n,r in runs.items() for k,c in r["cases"].items()]))
    page.append('</details>')
    if rows:
        page.append(diagnostics(runs,rows))
    return "".join(page)+'</body></html>'


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", help="label=directory, baseline first")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--quick", action="store_true", help="Take the quick subset from full recordings")
    parser.add_argument("--lab", type=Path, help="Matched swatch measurements")
    from geometry import export
    from metrics import performance, series
    parser.add_argument("--history", type=Path)
    args = parser.parse_args()
    folders = {}
    lab = read_lab(args.lab)
    runs = {}
    for pair in args.runs:
        name, _, folder = pair.partition("=")
        if not name or not folder or name in runs:
            parser.error("Provide a unique label=directory per recording")
        folders[name] = Path(folder)
        runs[name] = examine(Path(folder),lab,args.quick)
    compare_matrix(runs)
    if set(lab)-{c["name"] for c in next(iter(runs.values()))["protocol"]["cases"].values()}:
        parser.error("Measured fabric not included in this profile")
    args.out.mkdir(exist_ok=True, parents=True)
    for label,run in runs.items():
        run["performance"] = performance(folders[label],run)
    export(runs, folders, args.out)
    rows = series(runs, args.history)
    (args.out/"results.json").write_text(json.dumps(dict(runs=runs,lab=lab),indent=2,allow_nan=False),encoding="utf8")
    (args.out/"index.html").write_text(report(runs,lab,rows),encoding="utf8")
    for name,r in runs.items():
        print(name, round(r["score"],2),round(r["delta"],2),r["groups"],r["spread"])
