"""Exercise accounting, evidence checks and session classification."""
import math
import os
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from monitor import monitored, utilization
from reliability import inspect_case, stability, check_measurement, assess
from uncertainty import publish
from unittest.mock import patch
import json


def observation(bg=4, seconds=.5):
    return dict(seconds=seconds,cpu=dict(background=bg))


class TimingDiagnostics(unittest.TestCase):
    @unittest.skipUnless(os.name=="nt" and (os.cpu_count() or 0)<=64, "Windows counters")
    def test_real_process(self):
        with TemporaryDirectory() as work, (Path(work)/"log").open("wb") as stream:
            cmd = [sys.executable,"-B","-c","import time; time.sleep(.8)"]
            readings = monitored(cmd,os.environ,work,stream)
            self.assertIsNotNone(readings["before"])
            self.assertTrue(any(sample["cpu"] for sample in readings["samples"]))
            self.assertGreater(sum(sample["seconds"] for sample in readings["samples"]),.7)

    def test_idle_included_in_kernel_and_probe_subtracted(self):
        reading = utilization((10,20,30,40),(60,90,60,70))
        self.assertEqual(reading,dict(total=50,probe=30,background=20))
        self.assertIsNone(utilization((0,0,0,0),(0,0,0,0)))
        self.assertIsNone(utilization((10,20,30,40),(10,50,45,20)))

    def test_time_weighting_and_tail(self):
        data = dict(before=dict(background=4),
                    samples=[observation(),observation(100,.05),dict(cpu=None,seconds=0)])
        result = inspect_case(data)
        self.assertEqual(result["issues"],[])
        self.assertAlmostEqual(result["background"],7/.55)
        data["samples"] = [observation(80)]+[observation()]*4
        self.assertIn("background CPU",inspect_case(data)["issues"])

    def test_missing_and_invalid(self):
        self.assertIn("missing CPU data",inspect_case({})["issues"])
        data = dict(before=dict(background=0),samples=[observation(1,2),observation(None)])
        self.assertEqual(inspect_case(data)["issues"],["missing CPU data","sampling gap"])
        for dt in [-1,math.inf,math.nan]:
            with self.assertRaises(ValueError):
                inspect_case(dict(samples=[observation(seconds=dt)]))

    def test_repeat_flags(self):
        self.assertEqual(stability([9,10,10,10])["issues"],[])
        self.assertIn("repeat variation",stability([10,30,30,10])["issues"])
        self.assertIn("timing drift",stability([10,10,12.5,12.5])["issues"])

    def test_marker(self):
        with TemporaryDirectory() as work:
            folder = Path(work)
            run = dict(manifest=dict(warmup_steps=60),cases={"x":{}})
            plan = dict(warmup_steps=60)
            for log in ["", "WARMUP,12,100", "WARMUP,60,nan", "WARMUP,60,10\nWARMUP,60,10"]:
                (folder/"x.txt").write_text(log)
                with self.assertRaises(ValueError):
                    check_measurement(folder,run,plan)
            (folder/"x.txt").write_text("WARMUP,60,123.4")
            self.assertIn("missing CPU data",check_measurement(folder,run,plan)["x"]["issues"])

    def test_case_noise_survives_aggregation(self):
        builds = {"A":{"median_ms":{"values":[12]*4},"shirt/median_ms":{"values":[9,12,9,12]}}}
        report = assess(builds,[])
        self.assertEqual(report["status"],"unreliable")
        self.assertEqual(report["reasons"],{"repeat variation":1})
        builds["A"]["shirt/median_ms"]["values"] = [10]*4
        self.assertEqual(assess(builds,[])["status"],"no flags")

    def test_report_and_history(self):
        with TemporaryDirectory() as work:
            root = Path(work)
            plan = dict(version=2,profile="quick",machine="test",warmup_steps=60,
                        builds=[dict(label="A",revision="abc")],order=[[0]]*3)
            (root/"plan.json").write_text(json.dumps(plan))
            m = dict(quality=80,speed=50,median_ms=10,p95_ms=14)
            history = root/"shared.json"
            with (patch("uncertainty.examine",return_value=dict(cases={})),
                  patch("uncertainty.performance"),patch("uncertainty.check_run"),
                  patch("uncertainty.compare_matrix"),patch("uncertainty.export"),
                  patch("uncertainty.report",return_value=""),patch("uncertainty.series") as series,
                  patch("uncertainty.measures",return_value=m),patch("uncertainty.check_measurement") as check):
                import uncertainty
                uncertainty.performance.return_value = None
                for bg in [60,5]:
                    check.return_value = {"x":inspect_case(dict(before=dict(background=2),
                                          samples=[observation(bg)],warmup_ms=12))}
                    publish(root,history)
                    self.assertEqual(series.call_args.args[1],root/"history.json" if bg==60 else history)
                    self.assertIn("Unreliable timing" if bg==60 else "No timing flags",
                                  (root/"index.html").read_text(encoding="utf8"))
