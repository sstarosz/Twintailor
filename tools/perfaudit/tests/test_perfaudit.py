"""python -m unittest discover -s tools/perfaudit/tests"""
import contextlib
import io
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

from perfaudit import clang, rules, run  # noqa: E402

CASES = os.path.join(HERE, "cases")


def project(folder, names):
    for name in names:
        shutil.copy(os.path.join(CASES, name), folder)
    compiler = ["clang-cl", "/std:c++20", "/EHsc", "/c"] if sys.platform == "win32" else ["clang++", "-std=c++20", "-c"]
    with open(os.path.join(folder, "compile_commands.json"), "w", encoding="utf-8") as file:
        json.dump([{"directory": folder, "file": n, "arguments": compiler + [n]} for n in names], file)


def audit(folder, *options):
    """The findings of a run, and what it printed."""
    printed = io.TextIOWrapper(io.BytesIO(), encoding="utf-8")
    with contextlib.redirect_stdout(printed), contextlib.redirect_stderr(io.StringIO()):
        run.main(["--root", folder, "--build", folder, "--json", "--all", *options])
    printed.seek(0)
    return json.loads(printed.read())


class Cases(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.names = sorted(n for n in os.listdir(CASES) if n.endswith(".cpp"))
        cls.folder = tempfile.mkdtemp(prefix="perfaudit-")
        cls.addClassCleanup(shutil.rmtree, cls.folder, True)
        project(cls.folder, cls.names)
        cls.report = audit(cls.folder)

    def test_the_cases_are_read_without_errors(self):
        self.assertEqual(self.report["notes"], [])

    def test_each_case_is_found_and_nothing_else(self):
        for name in self.names:
            with open(os.path.join(CASES, name), encoding="utf-8") as file:
                expected = {(i, rule) for i, line in enumerate(file, 1) for rule in re.findall(r"// finds: (\S+)", line)}
            found = {(f["line"], f["rule"]) for f in self.report["findings"] if f["file"] == name}
            with self.subTest(name):
                self.assertEqual(sorted(expected - found), [], "missed")
                self.assertEqual(sorted(found - expected), [], "found without reason")

    def test_every_rule_has_a_case_and_guidance(self):
        found = {f["rule"].split(":")[0] for f in self.report["findings"]}
        self.assertEqual(found, set(rules.WEIGHTS))
        self.assertEqual(set(run.guidance()) - {"how-to-work"}, set(rules.WEIGHTS))

    def test_a_finding_keeps_its_id_when_the_code_above_it_changes(self):
        with tempfile.TemporaryDirectory() as folder:
            project(folder, ["repeated_work.cpp"])
            earlier = os.path.join(folder, "earlier.json")
            before = audit(folder, "--no-tidy")
            shutil.copy(os.path.join(folder, "out", "perfaudit", "report.json"), earlier)
            path = os.path.join(folder, "repeated_work.cpp")
            with open(path, encoding="utf-8") as file:
                text = file.read()
            with open(path, "w", encoding="utf-8") as file:
                file.write("// One more line.\n" + text + """
double twiceMore(const Shape& shape) { return shape.area() * shape.area(); }
""")
            self.assertEqual({f["id"] for f in before["findings"]} - {f["id"] for f in audit(folder, "--no-tidy")["findings"]}, set())
            new = audit(folder, "--no-tidy", "--new-since", earlier)["findings"]
            self.assertEqual([(f["rule"], f["function"]) for f in new], [("repeated-call", "twiceMore")])

    def test_recursion_is_not_taken_for_a_loop(self):
        of = rules.components({"a": ["b"], "b": ["a", "c"], "c": []})
        self.assertEqual(of["a"], of["b"])
        self.assertNotEqual(of["a"], of["c"])


if __name__ == "__main__":
    unittest.main()
