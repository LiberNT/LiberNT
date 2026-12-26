"""Host checks for selection, completion accounting and report comparisons."""
from pathlib import PureWindowsPath as Path
import unittest
from unittest.mock import patch

import compare
import runner


class RunnerTests(unittest.TestCase):
    def test_paths(self):
        for value in ("D:\\", "C:\\foo", "E:\\foo", "D:foo", "D:\\..",
                      "D:\\parent\\child", "\\\\host\\share\\foo", "D:\\foo."):
            with self.subTest(path=value), self.assertRaises(ValueError):
                runner.validate(Path(value), Path("E:\\results"), Path("C:\\Windows"))

    def test_select(self):
        self.assertEqual(list(runner.cases(None, None, "FS-04")), ["stream02"])
        self.assertNotIn("base10", runner.cases("winfstest", None, None))
        inventory = "rename_test getsecurity_test setvolinfo_test"
        with patch("runner.subprocess.check_output", return_value=inventory):
            self.assertEqual(list(runner.cases("winfsp", None, None)), ["rename_test"])
            with self.assertRaises(ValueError):
                runner.cases(None, "setvolinfo_test", None)

    def test_tap(self):
        for log in ("", "ok 1\n", "ok 1\nok 1\n1..2", "ok 2\n1..1", "ok 1\n1..2"):
            self.assertEqual(runner.verdict("base00", "winfstest", 0, log)[0], "incomplete")
        self.assertEqual(runner.verdict("base00", "winfstest", 0, "ok 1\nnot ok 2\n1..2"),
                         ("fail", {"1": "pass", "2": "fail"}))

    def test_completion(self):
        log = "rename_test....... OK 0.00s\n--- COMPLETE ---\n"
        for code, name, status in [(0, "rename_test", "pass"), (1, "rename_test", "incomplete"),
                                   (0, "rename_ex_test", "incomplete")]:
            self.assertEqual(runner.verdict(name, "winfsp", code, log)[0], status)
        self.assertEqual(runner.verdict("fsx", "fsx", 0, "")[0], "incomplete")
        self.assertEqual(runner.verdict("fsx", "fsx", 1, "READ BAD DATA")[0], "fail")

    def test_compare(self):
        left = {"hashes": {}, "filesystem": "NTFS", "cases": {
            "base": {"status": "fail", "checks": {"1": "fail", "2": "pass"}},
            "rename": {"status": "interrupted"}}}
        right = dict(left, cases={"base": {"status": "fail", "checks": {"1": "fail", "2": "fail"}}})
        rows = list(compare.compare(left, right))
        self.assertIn(("base/2", "pass", "fail", "regression"), rows)
        self.assertIn(("rename", "interrupted", "missing", "review"), rows)
        self.assertIn(("base/1", "fail", "fail", "shared-failure"), rows)
        with self.assertRaises(ValueError):
            list(compare.compare(left, dict(right, hashes={"file": "changed"})))


if __name__ == "__main__":
    unittest.main()
