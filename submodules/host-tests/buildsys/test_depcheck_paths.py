#!/usr/bin/env python3
#
# PROJECT:     LiberNT Host Tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test depcheck Ninja path handling
# COPYRIGHT:   Copyright 2026 LiberNT
#
"""Regression tests for Ninja path escaping in sdk/tools/depcheck.py."""

import importlib.util
import pathlib
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[3]
MODULE_PATH = ROOT / "sdk" / "tools" / "depcheck.py"
SPEC = importlib.util.spec_from_file_location("depcheck", MODULE_PATH)
DEPCHECK = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(DEPCHECK)


class DepcheckPathTests(unittest.TestCase):
    def test_braced_workdir(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = generated/\n"
                "build ${cmake_ninja_workdir}file.h: phony\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            self.assertIn(str(build / "generated" / "file.h"), graph.producer)

    def test_unbraced_workdir(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = generated/\n"
                "build $cmake_ninja_workdir/file.h: phony\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            self.assertIn(str(build / "generated" / "file.h"), graph.producer)

    def test_relative_workdir_is_normalized(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = ./generated/\n"
                "build ${cmake_ninja_workdir}file.h: phony\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            self.assertIn(str(build / "generated" / "file.h"), graph.producer)

    def test_dollar_in_workdir_stays_literal(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = generated/$$cache/\n"
                "build ${cmake_ninja_workdir}file.h: phony\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            self.assertIn(str(build / "generated" / "$cache" / "file.h"), graph.producer)

    def test_workdir_assignment_expands_known_variable(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "prefix = generated/\n"
                "cmake_ninja_workdir = $prefix\n"
                "build " + "${cmake_ninja_workdir}" + "file.h: phony\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            self.assertIn(str(build / "generated" / "file.h"), graph.producer)

    def test_default_reaches_generated_dependency(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = generated/\n"
                "build generated.h | ${cmake_ninja_workdir}generated.h: phony\n"
                "build consumer.o: phony | ${cmake_ninja_workdir}generated.h\n"
                "default consumer.o\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            generated = str(build / "generated" / "generated.h")
            self.assertIn(generated, graph.default_nodes)
            self.assertIsNotNone(graph.producer[generated])

    def test_fallback_workdir_preserves_dollar(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory) / "build $cache"
            build.mkdir()
            (build / "build.ninja").write_text(
                "build ${cmake_ninja_workdir}file.h: phony\n"
                "build consumer.o: phony | file.h\n"
                "default consumer.o\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(str(build))
            generated = str(build / "file.h")
            self.assertIn(generated, graph.producer)
            self.assertIn(generated, graph.default_nodes)
            self.assertTrue(graph.built_by_default(graph.producer[generated]))

    def test_literal_dollar(self):
        self.assertEqual(DEPCHECK.unescape("$$literal"), "$literal")

    def test_ordinary_escape(self):
        self.assertEqual(DEPCHECK.unescape("directory$ with"), "directory with")

    def test_variable_name_boundary(self):
        self.assertEqual(
            DEPCHECK.unescape(
                "$cmake_ninja_workdir-extra/generated.h",
                {"cmake_ninja_workdir": "generated/"},
            ),
            "$cmake_ninja_workdir-extra/generated.h",
        )

    def test_unknown_variable_is_preserved(self):
        self.assertEqual(DEPCHECK.unescape("$unknown/path", {"cmake_ninja_workdir": "generated/"}), "$unknown/path")

    def test_dotted_braced_variable_is_preserved(self):
        self.assertEqual(DEPCHECK.unescape("${unknown.value}/path", {"cmake_ninja_workdir": "generated/"}), "${unknown.value}/path")

    def test_malformed_variable_and_trailing_dollar(self):
        self.assertEqual(DEPCHECK.unescape("${cmake_ninja_workdir"), "{cmake_ninja_workdir")
        self.assertEqual(DEPCHECK.unescape("trailing$"), "trailing$")


if __name__ == "__main__":
    unittest.main()

