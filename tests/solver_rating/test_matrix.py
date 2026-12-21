from pathlib import Path
import tempfile
import unittest

from matrix import suite
from study import aggregate, compare_matrix, score_case, validate_files
from swatches import FIELDS, errors, read_lab, rim
from rate import FOLDS
from collect import digest


class MatrixTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.d = Path(tmp.name)

    def test_quick_is_a_subset(self):
        small = suite("quick")["cases"]
        full = suite("full")["cases"]
        self.assertEqual(len(small),8)
        self.assertEqual(len(full),20)
        for k,case in small.items():
            self.assertEqual(full[k],case)
        self.assertEqual(len({s["group"] for s in small.values()}),5)

    def test_extra_presets_do_not_add_weight(self):
        cases = {"a":{"score":0},"b":{"score":80},"c":{"score":60}}
        specs = {"a":{"group":"A"},"b":{"group":"B"},"c":{"group":"B"}}
        self.assertEqual(aggregate(cases,specs),{"A":0,"B":70})

    def test_pleats(self):
        def score(v):
            c = dict(history=[dict.fromkeys(FOLDS,v)]*17, metrics={"motion":80})
            score_case(c,dict(group="Pleats"))
            return c["score"]
        self.assertGreater(score(1.),score(.6))
        self.assertAlmostEqual(score(.8),score(1.2))
        with self.assertRaises(ValueError):
            score(None)

    def test_layers(self):
        case = dict(history=[{"between layers":0} for _ in range(17)], metrics={"crossings":70})
        score_case(case,dict(group="Layers"))
        clean = case["score"]
        case["history"][8]["between layers"] = 4
        score_case(case,dict(group="Layers"))
        self.assertLess(case["score"],clean)
        self.assertEqual(case["layer_peak"],4)

    def test_lab(self):
        file = self.d/"lab.csv"
        header = ",".join(FIELDS)+"\n"
        rows = [f"Silk Satin,lot A,{i},600,240,4,{20+i},{110+i}\n" for i in range(3)]
        file.write_text(header+"".join(rows))
        sample = read_lab(file)["Silk Satin"]
        self.assertEqual(sample["sd_pct"],1)
        self.assertEqual(errors(dict(drape_pct=23,drop_mm=108),sample),dict(drape_pp=2,drop_mm=-3))
        for bad in [rows[:2],rows+[rows[0]],[rows[0].replace("600","300"),*rows[1:]],
                    [rows[0].replace("110","nan"),*rows[1:]], [rows[0].replace("lot A","lot B"),*rows[1:]]]:
            file.write_text(header+"".join(bad))
            with self.assertRaises(ValueError):
                read_lab(file)

    def test_rim(self):
        file = self.d/"rim.obj"
        file.write_text("o panel1\nv 1 98 0\nv 0 98 1\nv -1 98 0\nv 0 98 -1\nv 0 99 0\n"
                        "f 1 2 5\nf 2 3 5\nf 3 4 5\nf 4 1 5\n")
        result = rim(file)
        self.assertEqual(result["rim_vertices"],4)
        self.assertEqual(result["drop_mm"],20)
        self.assertEqual(result["radial_rms_mm"],0)

    def test_evidence(self):
        (self.d/"a").mkdir()
        files = ["a.txt","a.csv","a/f.obj"]
        for f in files:
            (self.d/f).touch()
        expected = {f:digest(self.d/f) for f in files}
        validate_files(self.d,"a",expected)
        (self.d/"a.csv").write_text("different")
        with self.assertRaises(ValueError):
            validate_files(self.d,"a",expected)

    def test_one_case_and_raw_regressions(self):
        def run(changed):
            specs = {"one":{"group":"A"},"two":{"group":"A"},"three":{"group":"B"}}
            cases = {k:dict(name=k,mesh=[2,2,2,2],initial=[],score=v,crossings=0)
                     for k,v in zip(specs,[80,40,50] if changed else [50,50,50])}
            if changed:
                cases["one"]["crossings"] = 20
            return dict(protocol={"cases":specs},cases=cases,groups=aggregate(cases,specs),
                        score=55 if changed else 50)
        candidate = compare_matrix({"main":run(False),"new":run(True)})["new"]
        self.assertEqual(candidate["without_case"]["one"], -5)
        self.assertNotIn("three",candidate["without_case"])
        self.assertEqual(candidate["crossing_regressions"], {"one":20})

    def test_profiles_cannot_be_mixed(self):
        a = dict(protocol=suite("quick"),cases={},score=0,groups={})
        b = dict(protocol=suite("full"),cases={},score=0,groups={})
        with self.assertRaises(ValueError):
            compare_matrix(dict(a=a,b=b))


if __name__ == "__main__":
    unittest.main()
