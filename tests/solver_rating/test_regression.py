import math
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

from geometry import frames, displacement
from metrics import series, timing, performance


class Regression(unittest.TestCase):
    def setUp(self):
        work = TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.case = dict(mesh=[1,3,1,0], initial=[0], geometry="mesh", name="flat",
                         score=50, history=[{"cloth seconds":4}])
        self.run = dict(protocol={"profile":"quick"}, cases={"shirt":self.case}, groups={"G":50},
                        score=50, manifest=dict(sha256="probe",recordings={"shirt":"sample"},
                                                revision="abc",recorded="2026-01-01"), performance=None)

    def test_budget_and_tail(self):
        self.assertAlmostEqual(timing([1000/60]*240,240)["speed"],50)
        self.assertEqual(timing([1]*94+[10]*6,100)["pacing"],10)
        for values in ([0], [math.nan], [-1], [1,2]):
            with self.assertRaises(ValueError):
                timing(values,1)

    def test_handling_and_missing(self):
        log = self.root/"shirt.txt"
        log.write_text("legacy")
        self.assertIsNone(performance(self.root,self.run))
        log.write_text("TIMINGS"+",1"*240+",3"*320+",2"*120)
        self.case["history"][0]["cloth seconds"] = 680/60
        result = performance(self.root,self.run)
        self.assertEqual(result["cases"]["shirt"]["handling"]["median_ms"],3)
        self.assertIsNone(result["scale"])

    def test_scaling(self):
        for suffix, count, ms in [("-coarse",1,1),("",2,2),("-fine",4,8)]:
            k = "shirt"+suffix
            self.run["cases"][k] = dict(self.case, mesh=[1,3,count,0])
            (self.root/(k+".txt")).write_text("TIMINGS"+(","+str(ms))*240)
        self.assertEqual(performance(self.root,self.run)["scale"],50)

    def test_history(self):
        path = self.root/"trend.json"
        def add():
            return series({"build":self.run}, path)
        self.assertEqual(len(add()),1)
        self.assertEqual(len(add()),1)
        self.run["manifest"]["recorded"] = "2026-01-02"
        self.assertEqual(len(add()),2)
        self.case["geometry"] = "changed"
        with self.assertRaises(ValueError):
            add()

    def test_geometry(self):
        (self.root/"test.obj").write_text("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n")
        faces,data = frames(self.root,self.case)
        self.assertEqual(faces,[0,1,2])
        self.assertEqual(list(data),[240])
        frame = data[240]
        track = self.root/"test.bin"
        raw = b"".join(struct.pack("<I",i)+frame for i in range(0,241,15))
        track.write_bytes(raw)
        self.assertEqual(len(frames(self.root,self.case)[1]),17)
        track.write_bytes(raw[1:])
        with self.assertRaises(ValueError):
            frames(self.root,self.case)

    def test_distance_units(self):
        a,b = struct.pack("<3f",0,0,0),struct.pack("<3f",3,4,0)
        self.assertEqual(displacement(a,b),dict(rms_mm=50, peak_mm=50))
