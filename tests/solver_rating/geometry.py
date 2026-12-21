"""Generate per-case offline viewer data from validated recordings."""
import base64
import hashlib
import json
import math
from pathlib import Path
import struct

from metrics import fingerprint


def frames(folder, case):
    positions, faces = [], []
    for line in next(folder.glob("*.obj")).read_text().splitlines():
        if line.startswith("v "):
            positions.extend(map(float, line.split()[1:]))
        if line.startswith("f "):
            faces.extend(int(x)-1 for x in line.split()[1:])
    n, m = case["mesh"][1:3]
    if len(positions)!=3*n or len(faces)!=3*m or min(faces)<0 or max(faces)>=n:
        raise ValueError("Invalid OBJ topology")
    end = round(case["history"][-1]["cloth seconds"]*60)
    track = next(folder.glob("*.bin"), None)
    if not track:
        data = {end:struct.pack(f"<{3*n}f", *positions)}
    else:
        chunk = 12*n+4
        raw = track.read_bytes()
        ticks = list(range(0,241,15))
        if end>240:
            ticks += [step+d for step in range(240,end-120,80) for d in (60,80)]+[end]
        if len(raw)!=chunk*len(ticks) or any(struct.unpack_from("<I",raw,i*chunk)[0]!=t for i,t in enumerate(ticks)):
            raise ValueError("Incomplete or mistimed mesh capture")
        data = {t:raw[i*chunk+4:(i+1)*chunk] for i,t in enumerate(ticks)}
        if any(abs(a-b)>.005 for a,(b,) in zip(positions,struct.iter_unpack("<f",data[end]))):
            raise ValueError("Final geometry differs from OBJ")
    if not all(math.isfinite(x) for frame in data.values() for x, in struct.iter_unpack("<f",frame)):
        raise ValueError("Non-finite mesh")
    return faces, data


def displacement(a,b):
    pairs = zip(struct.iter_unpack("<3f",a),struct.iter_unpack("<3f",b))
    d = [10*math.dist(x,y) for x,y in pairs]
    return dict(rms_mm=math.sqrt(sum(x*x for x in d)/len(d)), peak_mm=max(d))


def export(runs, folders, out):
    cases = next(iter(runs.values()))["cases"]
    for key in cases:
        faces, tracks = None, []
        for label, run in runs.items():
            case = run["cases"][key]
            indices, data = frames(folders[label]/key,case)
            if faces is not None and faces != indices:
                raise ValueError(f"{key} vertex connectivity changed")
            faces = indices
            case["geometry"] = fingerprint(indices)
            case["pose_hash"] = hashlib.sha256(data[0]).hexdigest() if 0 in data else None
            tracks.append(data)
        ticks = sorted(set.intersection(*(set(track) for track in tracks)))
        if not ticks or len({t[0] for t in tracks if 0 in t})>1:
            raise ValueError(f"{key} incompatible arrangements")
        for run,track in zip(runs.values(), tracks):
            run["cases"][key]["displacement"] = [
                dict(step=t, **displacement(tracks[0][t],track[t])) for t in ticks]
        values = [[base64.b64encode(track[t]).decode() for t in ticks] for track in tracks]
        payload = dict(key=key, ticks=ticks, faces=faces, values=values)
        (out/(key+".js")).write_text("showCase("+json.dumps(payload,separators=(",",":"))+")", encoding="utf8")
    page = Path(__file__).with_name("viewer.html").read_text(encoding="utf-8-sig")
    config = json.dumps([list(runs), list(cases)]).replace("<", "\\u003c")
    (out/"viewer.html").write_text(page.replace("/*CONFIG*/",config), encoding="utf8")
