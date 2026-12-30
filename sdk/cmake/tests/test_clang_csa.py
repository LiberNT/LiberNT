#!/usr/bin/env python3
# PROJECT:     LiberNT build tool tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Unit tests for the Clang static analyzer helper
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

HELPER = Path(__file__).resolve().parents[2] / "tools" / "clang-csa.py"
SPEC = importlib.util.spec_from_file_location("clang_csa", HELPER)
clang_csa = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(clang_csa)


class AnalyzerCommandTests(unittest.TestCase):
    def test_compile_command_transformation(self):
        compile_command = [
            "clang", "--target=x86_64-w64-mingw32", "-DTEST=1", "-Iinclude",
            "-MD", "-MT", "objects/test.obj", "-MF", "objects/test.obj.d",
            "-o", "objects/test.obj", "-c", "source/test.c",
        ]
        command = clang_csa.analyzer_command(compile_command, "report.sarif")
        self.assertEqual(command[0], "clang")
        self.assertIn("--target=x86_64-w64-mingw32", command)
        self.assertIn("-DTEST=1", command)
        self.assertIn("-Iinclude", command)
        self.assertIn("--analyze", command)
        self.assertIn("source/test.c", command)
        self.assertNotIn("-c", command)
        self.assertNotIn("-MD", command)
        self.assertNotIn("objects/test.obj", command)
        self.assertNotIn("objects/test.obj.d", command)
        self.assertEqual(command[-1], "report.sarif")

    def test_report_paths_follow_the_object_tree(self):
        sarif, log, status = clang_csa.safe_report_paths(
            Path("reports"), "dll/win32/kernel32/CMakeFiles/kernel32.dir/client/find.c.obj", Path("build"))
        self.assertEqual(
            sarif.as_posix(),
            "reports/objects/dll/win32/kernel32/CMakeFiles/kernel32.dir/client/find.c.obj.sarif")
        self.assertEqual(log.suffix, ".log")
        self.assertEqual(status.name, "find.c.obj.status.json")

    def test_compilation_database_entry_preparation(self):
        raw_entries = [{
            "directory": "/build",
            "command": "ccache clang -DTEST=1 -o dll/x/CMakeFiles/x.dir/x.c.obj -c /src/dll/x/x.c",
            "file": "/src/dll/x/x.c",
            "output": "dll/x/CMakeFiles/x.dir/x.c.obj",
        }]
        entries, invalid, duplicates = clang_csa.prepare_entries(raw_entries, Path("/build"))
        self.assertEqual((invalid, duplicates), (0, 0))
        self.assertEqual(len(entries), 1)
        self.assertEqual(entries[0]["command"][0], "clang")
        self.assertEqual(entries[0]["source_path"], Path("/src/dll/x/x.c"))
        self.assertEqual(clang_csa.target_from_object(entries[0]["output"]), "x")

    def test_scope_defaults_to_everything_and_filters_when_requested(self):
        entry = {
            "source_path": Path("/src/ntos/mm/test.c"),
            "output": "ntos/CMakeFiles/ntoskrnl.dir/mm/test.c.obj",
        }
        self.assertTrue(clang_csa.entry_matches(entry, [], [], set(), []))
        self.assertTrue(clang_csa.entry_matches(entry, [Path("/src/ntos")], [], {"ntoskrnl"}, []))
        self.assertFalse(clang_csa.entry_matches(entry, [Path("/src/dll")], [], set(), []))
        self.assertFalse(clang_csa.entry_matches(entry, [], [Path("/src/ntos")], set(), []))
        self.assertFalse(clang_csa.entry_matches(entry, [], [], {"kernel32"}, []))
        self.assertTrue(clang_csa.entry_matches(entry, [], [], set(), ["mm/test.c"]))


class SummaryTests(unittest.TestCase):
    def test_summary_counts_results_and_failures(self):
        with tempfile.TemporaryDirectory() as temporary:
            report_dir = Path(temporary)
            object_dir = report_dir / "objects" / "dll" / "x" / "CMakeFiles" / "x.dir"
            object_dir.mkdir(parents=True)
            sarif = {
                "version": "2.1.0",
                "runs": [{
                    "tool": {"driver": {"name": "clang"}},
                    "results": [{"ruleId": "core.NullDereference", "level": "warning"}],
                }],
            }
            sarif_name = "x.c.obj.sarif"
            (object_dir / sarif_name).write_text(json.dumps(sarif), encoding="utf-8")
            status = {
                "object": "dll/x/CMakeFiles/x.dir/x.c.obj",
                "source": "x.c",
                "sarif": f"objects/dll/x/CMakeFiles/x.dir/{sarif_name}",
                "log": "objects/dll/x/CMakeFiles/x.dir/x.c.obj.log",
                "returncode": 1,
                "timed_out": False,
                "error": "",
            }
            clang_csa.write_json_atomic(object_dir / "x.c.obj.status.json", status)
            summary = clang_csa.summarize(report_dir)
            self.assertEqual(summary["translation_units"], 1)
            self.assertEqual(summary["analysis_failures"], 1)
            self.assertEqual(summary["findings"], 1)
            self.assertEqual(summary["by_checker"], {"core.NullDereference": 1})
            self.assertEqual(summary["by_target"]["x"]["findings"], 1)
            merged = json.loads((report_dir / "clang-csa.sarif").read_text(encoding="utf-8"))
            self.assertEqual(len(merged["runs"]), 1)
            self.assertEqual(len(merged["runs"][0]["results"]), 1)
            self.assertEqual(summary["by_target"]["x"]["report"], "targets/x.sarif")
            self.assertTrue((report_dir / "targets" / "x.sarif").exists())
            self.assertTrue((report_dir / "summary.txt").exists())


if __name__ == "__main__":
    unittest.main()
