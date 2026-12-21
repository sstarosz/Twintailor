import math
from unittest import TestCase
from unittest.mock import patch
from pathlib import Path
from tempfile import TemporaryDirectory
from argparse import Namespace

from trials import schedule, measure
from uncertainty import interval, summarize, check_run, dashboard


class RepeatedTrials(TestCase):
    def test_schedule(self):
        for size in (1, 2, 3, 5):
            blocks = schedule(size, 3*size, 10)
            self.assertEqual(blocks, schedule(size, 3*size, 10))
            for order in blocks:
                self.assertEqual(sorted(order), list(range(size)))
            for slot in zip(*blocks):
                for i in range(size):
                    self.assertEqual(slot.count(i), 3)
        for n in (0, 2, 32):
            with self.assertRaises(ValueError):
                schedule(2, n, 42)

    def test_t_interval(self):
        stats = interval([1, 2, 3, 4, 5])
        self.assertEqual(stats["mean"], 3)
        self.assertAlmostEqual(stats["sd"], math.sqrt(2.5))
        self.assertAlmostEqual(stats["low"], 1.03676, places=5)
        self.assertAlmostEqual(stats["high"], 4.96324, places=5)
        self.assertEqual(interval([7]*31)["high"], 7)
        for xs in ([1,2], [1,2,math.inf], [1,2,math.nan], [1]*32):
            with self.assertRaises(ValueError):
                interval(xs)

    def test_paired_statistics(self):
        rounds = [{"base":{"speed":x},"new":{"speed":x+2}} for x in [20,30,15,80]]
        stats = summarize(rounds)
        self.assertGreater(stats["builds"]["new"]["speed"]["sd"],10)
        self.assertEqual(stats["paired"]["new"]["speed"]["low"],2)
        self.assertEqual(stats["paired"]["new"]["speed"]["high"],2)
        rounds[1].pop("base")
        with self.assertRaises(ValueError):
            summarize(rounds)

    def test_duplicate_and_changed_build(self):
        build = dict(revision="abc",sha256="digest")
        plan = dict(machine="host",profile="quick",builds=[build])
        run = dict(protocol=dict(profile="quick"),performance={"speed":50},
                   manifest=dict(machine="host",recordings={"shirt":{"file.bin":"hash"}},**build))
        seen = set()
        check_run(run,plan,0,seen)
        with self.assertRaises(ValueError):
            check_run(run,plan,0,seen)
        for key in ["revision","sha256","machine"]:
            invalid = dict(run,manifest={**run["manifest"],key:"changed"})
            with self.assertRaises(ValueError):
                check_run(invalid,plan,0,set())

    def test_single_build_report(self):
        label = "A</script>"
        data = summarize([{label:dict(quality=30,speed=50)}]*3)
        data["plan"] = dict(profile="quick",machine="test",builds=[dict(label=label,revision="abc")],
                            order=[[0]]*3)
        html = dashboard(data)
        self.assertNotIn(label,html)
        self.assertIn("identical",html)
        self.assertNotIn("Paired changes from",html)

    def test_warmup_and_execution_order(self):
        with TemporaryDirectory() as work, patch("trials.collect") as collect:
            root = Path(work)
            probe = root/"probe"
            probe.write_bytes(b"fixture")
            args = Namespace(build=[("A","abc",probe),("B","xyz",probe)], repeats=4,
                             seed=42, out=root/"trial", machine="host", profile="quick", warmup=True)
            measure(args)
            calls = [c.args[1].name for c in collect.call_args_list]
            self.assertEqual(len(calls),10)
            self.assertEqual(calls[:2],["round-00-0","round-00-1"])
            self.assertEqual(calls[-2:],["round-04-0","round-04-1"])
            with self.assertRaises(FileExistsError):
                measure(args)

    def test_bounds(self):
        data = summarize([{"A":dict(speed=x,p95_ms=x*10)} for x in (0,100,100)])
        a = data["builds"]["A"]
        self.assertEqual(a["speed"]["low"],0)
        self.assertEqual(a["speed"]["high"],100)
        self.assertGreater(a["speed"]["raw_high"],100)
        self.assertGreater(a["p95_ms"]["high"],100)
