"""Run a solver examination as a single optional development command."""
import argparse
from pathlib import Path
import subprocess
import sys

from matrix import collect


def run(args):
    if args.baseline and not (args.baseline/"matrix.json").is_file():
        raise ValueError("Expected a complete baseline with matrix.json")
    if args.lab:
        from swatches import read_lab
        read_lab(args.lab)
    args.output.mkdir(parents=True, exist_ok=False)
    recording = args.output/"recording"
    collect(args.probe, recording, args.profile, args.revision, args.machine)
    cmd = [sys.executable, "-B", str(Path(__file__).with_name("compare.py"))]
    if args.baseline:
        cmd.append(f"Baseline={args.baseline}")
    cmd.extend([f"Candidate={recording}", "--out", str(args.output)])
    if args.profile == "quick":
        cmd.append("--quick")
    if args.lab:
        cmd.extend(["--lab", str(args.lab)])
    if args.history:
        cmd.extend(["--history", str(args.history)])
    subprocess.run(cmd, check=True)
    print((args.output/"index.html").resolve())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--lab", type=Path)
    parser.add_argument("--profile", choices=["quick", "full"], default="quick")
    parser.add_argument("--revision", help="Source commit of this executable, plus any local edits")
    parser.add_argument("--machine", help="Stable host and build configuration label")
    parser.add_argument("--history", type=Path)
    args = parser.parse_args()
    if args.history and not args.revision:
        parser.error("--history requires --revision for the measured binary")
    run(args)
