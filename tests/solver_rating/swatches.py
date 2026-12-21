"""Reference-free rim measurements and matched physical validation."""
from collections import Counter, defaultdict
import csv
import math
from statistics import mean, pstdev, stdev

from matrix import FABRICS


def rim(path):
    vertices, edges = [], Counter()
    panel = None
    for line in path.read_text().splitlines():
        key, *args = line.split()
        if key == "o":
            panel = args[0]
        elif key == "v":
            point = tuple(map(float, args))
            if len(point) != 3 or not all(map(math.isfinite, point)):
                raise ValueError("Invalid vertex")
            vertices.append(point)
        elif key == "f" and panel == "panel1":
            face = [int(i)-1 for i in args]
            if len(face) != 3 or min(face)<0 or max(face)>=len(vertices):
                raise ValueError("Invalid face")
            for a,b in zip(face, face[1:]+face[:1]):
                edges[tuple(sorted((a,b)))] += 1
    border = defaultdict(set)
    for (a,b), count in edges.items():
        if count == 1:
            border[a].add(b)
            border[b].add(a)
        elif count != 2:
            raise ValueError("Nonmanifold swatch")
    if len(border) < 3 or any(len(n)!=2 for n in border.values()):
        raise ValueError("Expected a round swatch with a closed rim")
    seen, todo = set(), [next(iter(border))]
    while todo:
        i = todo.pop()
        if i not in seen:
            seen.add(i)
            todo.extend(border[i]-seen)
    if len(seen) != len(border):
        raise ValueError("Expected a single rim")
    # The plate lies at y=100 cm. Use the fixed support centre for radii.
    radius = [10*math.hypot(vertices[i][0], vertices[i][2]) for i in border]
    drop = [10*(100-vertices[i][1]) for i in border]
    return dict(rim_vertices=len(border), drop_mm=mean(drop), radial_rms_mm=pstdev(radius),
                height_rms_mm=pstdev(drop))


FIELDS = ["fabric", "lot", "trial", "specimen_mm", "support_mm", "seconds", "drape_pct", "drop_mm"]


def read_lab(path):
    if path is None:
        return {}
    by_fabric, seen = defaultdict(list), set()
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if reader.fieldnames != FIELDS:
            raise ValueError("Use the supplied swatch template")
        for r in reader:
            name = r["fabric"]
            if name not in FABRICS or not r["lot"].strip() or not r["trial"].strip() or None in r:
                raise ValueError("Unknown fabric or missing lot or trial")
            if (name, r["trial"]) in seen:
                raise ValueError("Duplicate physical trial")
            seen.add((name,r["trial"]))
            if tuple(float(r[k]) for k in FIELDS[3:6]) != (600.,240.,4.):
                raise ValueError("Mismatch in swatch geometry or elapsed time")
            dc, drop = float(r["drape_pct"]), float(r["drop_mm"])
            if not 0 <= dc <= 100 or not math.isfinite(drop):
                raise ValueError("Invalid measurement")
            by_fabric[name].append((r["lot"],dc,drop))
    result = {}
    for name, records in by_fabric.items():
        lots, dc, drop = zip(*records)
        if len(set(lots)) != 1 or len(records)<3:
            raise ValueError("Use at least three repeats of one lot per fabric")
        result[name] = dict(lot=lots[0], n=len(dc), drape_pct=mean(dc), drop_mm=mean(drop),
                            sd_pct=stdev(dc), sd_mm=stdev(drop))
    return result


def errors(simulated, measured):
    return dict(drape_pp=simulated["drape_pct"]-measured["drape_pct"],
                drop_mm=simulated["drop_mm"]-measured["drop_mm"])
