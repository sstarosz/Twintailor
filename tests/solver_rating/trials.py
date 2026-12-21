"""Run a balanced series of independent solver examinations."""
import argparse
import json
from pathlib import Path
import platform
import random

from collect import digest
from matrix import collect


def schedule(count, repeats, seed):
    if not 3 <= repeats <= 31 or count < 1:
        raise ValueError("Choose 3 to 31 measured rounds and at least one build")
    rng = random.Random(seed)
    blocks = []
    while len(blocks) < repeats:
        order = list(range(count))
        rng.shuffle(order)
        for i in range(count):
            blocks.append(order[i:]+order[:i])
    return blocks[:repeats]


def measure(args):
    builds = []
    for label, revision, exe in args.build:
        path = Path(exe).resolve(strict=True)
        if not label.strip() or not revision.strip() or any(b["label"] == label for b in builds):
            raise ValueError("Each build needs a unique label and a revision")
        builds.append(dict(label=label, revision=revision, path=str(path), sha256=digest(path)))
    order = schedule(len(builds), args.repeats, args.seed)
    steps = getattr(args, "warmup_steps", None)
    if steps is not None and not 1 <= steps <= 240:
        raise ValueError("Choose 1 to 240 in-process warm-up steps")
    root = args.out
    root.mkdir(parents=True, exist_ok=False)
    plan = dict(version=1, profile=args.profile, machine=args.machine, builds=builds,
                seed=args.seed, order=order, warmup=args.warmup)
    if steps is not None:
        plan.update(version=2, warmup_steps=steps)
    (root/"plan.json").write_text(json.dumps(plan, indent=2), encoding="utf8")
    for number, block in enumerate(order if not args.warmup else [order[0][::-1]]+order,
                                   start=0 if args.warmup else 1):
        for index in block:
            build = builds[index]
            probe = Path(build["path"])
            if digest(probe) != build["sha256"]:
                raise ValueError("Build changed between repeats")
            print("Round", number, build["label"], flush=True)
            collect(probe, root/f"round-{number:02}-{index}", args.profile,
                    build["revision"], args.machine, steps)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--build", nargs=3, action="append", metavar=("LABEL","REVISION","PROBE"))
    parser.add_argument("--profile", choices=["quick","full"], default="quick")
    parser.add_argument("--repeats", type=int, default=6)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--machine", default=platform.node())
    parser.add_argument("--performance", action="store_true", help="Monitor background CPU and warm each fixture in process (Windows)")
    parser.add_argument("--warmup-steps", type=int, help="Performance warm-up length, default 60")
    parser.add_argument("--warmup", action="store_true", help="Extra unscored round")
    parser.add_argument("--history", type=Path)
    parser.add_argument("--collect-only", action="store_true")
    parser.add_argument("--replay", action="store_true", help="Rescore a completed experiment")
    args = parser.parse_args()
    if args.warmup_steps is not None and not args.performance:
        parser.error("--warmup-steps requires --performance")
    if args.performance and args.warmup_steps is None:
        args.warmup_steps = 60
    if args.replay and args.performance:
        parser.error("--replay reads the recorded mode from plan.json")
    if args.replay and args.collect_only:
        parser.error("--replay and --collect-only are mutually exclusive")
    if args.replay == bool(args.build):
        parser.error("Choose --replay or supply one or more --build triples")
    if not args.replay:
        measure(args)
    if not args.collect_only:
        from uncertainty import publish
        publish(args.out, args.history)
