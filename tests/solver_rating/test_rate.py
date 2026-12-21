import csv
import json
from pathlib import Path
import tempfile
import unittest

from rate import CASES, compare, credit, evaluate, projection


class RatingTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d = Path(tmp.name)
        (self.d/"shirt").mkdir()
        (self.d/"shirt"/"a.obj").touch()
        (self.d/"shirt.txt").write_text("2 panels, 20 particles, 30 triangles, 2 stitches")
        self.rows = [["shirt", i/4, 1, 2, 0, 0, 0, 0, 0, 0, 1, 0, "sewn"] for i in range(17)]

    def score(self):
        with (self.d/"shirt.csv").open("w",newline="") as out:
            out.write("case,cloth seconds,ms a step,worst ms,fastest cm/s,crossings,in body,deepest cm,widest stitch cm,lowest cm,highest cm,stretch %,state\n")
            csv.writer(out).writerows(self.rows)
        return evaluate(self.d,"shirt")

    def test_scales(self):
        self.assertEqual(credit(0,2),100)
        self.assertEqual(credit(2,2),50)
        self.assertLess(credit(3,2),credit(2,2))

    def test_cost_and_initial_pose_do_not_change_quality(self):
        self.rows[0][5] = 100
        self.rows[-1][2] = 5000
        self.assertEqual(self.score()["score"],100)

    def test_intermittent_and_persistent_crossings(self):
        self.rows[-1][5] = 2
        a = self.score()["score"]
        for row in self.rows[8:]:
            row[5] = 2
        self.assertLess(a,100)
        self.assertGreater(a,self.score()["score"])
        self.assertEqual(self.score()["score"],80)

    def test_penetration_sign_and_units(self):
        for row in self.rows[8:]:
            row[7] = .3
        self.assertEqual(self.score()["metrics"]["body"],100)
        self.rows[-1][7] = -.1
        self.assertEqual(self.score()["depth_mm"],1)
        self.assertLess(self.score()["metrics"]["body"],100)

    def test_bad_recordings(self):
        for field,bad in [(1,.5),(4,"nan"),(5,""),(12,"broken")]:
            old = self.rows[-1][field]
            self.rows[-1][field] = bad
            with self.assertRaises(ValueError):
                self.score()
            self.rows[-1][field] = old
        self.rows.pop()
        with self.assertRaises(ValueError):
            self.score()

    def test_union(self):
        a,b,c,d = (0,0),(1,0),(1,1),(0,1)
        self.assertAlmostEqual(projection([[a,b,c],[a,c,d],[a,c,d]]),1)

    def test_matching(self):
        run = dict(cases={k:self.score() for k in CASES}, score=100)
        other = json.loads(json.dumps(run))
        compare({"before":run, "after":other})
        self.assertEqual(other["delta"],0)
        other["cases"]["shirt"]["mesh"][2] += 1
        with self.assertRaises(ValueError):
            compare({"before":run, "after":other})


if __name__ == "__main__":
    unittest.main()
