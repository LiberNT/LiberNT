#!/usr/bin/env python3
#
# PROJECT:     LiberNT Host Tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Test depcheck Ninja path handling
# COPYRIGHT:   Copyright 2026 LiberNT
#
"""Regression tests for Ninja path escaping in sdk/tools/depcheck.py."""

import importlib.util
import ntpath
import pathlib
import tempfile
import types
import unittest
from unittest import mock


ROOT = pathlib.Path(__file__).resolve().parents[3]
MODULE_PATH = ROOT / "sdk" / "tools" / "depcheck.py"
SPEC = importlib.util.spec_from_file_location("depcheck", MODULE_PATH)
DEPCHECK = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(DEPCHECK)


class DepcheckPathTests(unittest.TestCase):
    def test_comment_dollar_does_not_consume_following_line(self):
        for newline in ("\n", "\r\n"):
            for prefix in ("", "  "):
                for dollars in ("$", "$$", "$$$"):
                    with self.subTest(newline=repr(newline), prefix=repr(prefix), dollars=dollars), tempfile.TemporaryDirectory() as directory:
                        build = pathlib.Path(directory)
                        text = ("build first: phony\n" + prefix + "# comment " + dollars + "\n" +
                                "build output: phony\ndefault output\n")
                        (build / "build.ninja").write_bytes(text.replace("\n", newline).encode("utf-8"))
                        graph = DEPCHECK.Graph(directory)
                        output = str(build / "output")
                        self.assertIn(output, graph.producer)
                        self.assertIn(output, graph.default_nodes)

    def test_hash_on_continued_line_is_value_text(self):
        for newline in ("\n", "\r\n"):
            for indent in ("", "  "):
                with self.subTest(newline=repr(newline), indent=repr(indent)), tempfile.TemporaryDirectory() as directory:
                    build = pathlib.Path(directory)
                    text = ("cmake_ninja_workdir = a$\n" + indent + "#part\n"
                            "build ${cmake_ninja_workdir}/file: phony\n")
                    (build / "build.ninja").write_bytes(text.replace("\n", newline).encode("utf-8"))
                    graph = DEPCHECK.Graph(directory)
                    self.assertIn(str(build / "a#part" / "file"), graph.producer)

    def test_windows_separators_on_any_host(self):
        windows = types.SimpleNamespace(sep="\\", path=ntpath)
        edge = types.SimpleNamespace(rule="phony", outs=[r"C:\b\gen\CMakeFiles\genhdr"],
                                     ins=[r"C:\b\gen\header.h"], implicit_ins=[])
        graph = types.SimpleNamespace(build_dir=r"C:\b", edges=[edge])
        with mock.patch.object(DEPCHECK, "os", windows):
            self.assertEqual(DEPCHECK.target_of(r"C:\b\a\lib\CMakeFiles\consumer.dir\s.obj", r"C:\b"),
                             ("consumer", r"a\lib"))
            self.assertEqual(DEPCHECK.owners_of(graph)[r"C:\b\gen\header.h"], {"genhdr"})

    def test_unhandled_edge_variable_does_not_invent_generator(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "sub = gen\n"
                "build $sub/file.h: phony\n"
                "  sub = other\n"
                "build consumer: phony | gen/file.h\n"
                "default consumer\n", encoding="utf-8")
            graph = DEPCHECK.Graph(directory)
            generated = str(build / "gen" / "file.h")
            self.assertNotIn(generated, graph.producer)
            self.assertIn(str(build / "$sub" / "file.h"), graph.producer)
            self.assertIn(generated, graph.default_nodes)

    def test_literal_dollar_at_end_does_not_join_next_line(self):
        for count in range(1, 7):
            with self.subTest(dollars=count), tempfile.TemporaryDirectory() as directory:
                build = pathlib.Path(directory)
                continuation = "  tail\n" if count % 2 else ""
                (build / "build.ninja").write_text(
                    "name = a" + "$" * count + "\n" + continuation +
                    "build output: phony\n", encoding="utf-8")
                graph = DEPCHECK.Graph(directory)
                value = "a" + "$" * (count // 2) + ("tail" if count % 2 else "")
                self.assertEqual(graph.globals["name"], value)
                self.assertIn(str(build / "output"), graph.producer)

    def test_native_paths_identify_target_and_generator(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "rule gen\n  command = generate\n"
                "build gen/header.h: gen\n"
                "build gen/CMakeFiles/genhdr: phony gen/header.h\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            obj = build / "lib" / "CMakeFiles" / "consumer.dir" / "source.obj"
            with self.subTest("consumer target"):
                self.assertEqual(DEPCHECK.target_of(str(obj), directory), ("consumer", "lib"))
            with self.subTest("generator target"):
                self.assertEqual(DEPCHECK.owners_of(graph)[str(build / "gen" / "header.h")], {"genhdr"})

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

    def test_bound_dollar_workdir_reaches_default_dependency(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cache = other\n"
                "cmake_ninja_workdir = generated/$$cache/\n"
                "build ${cmake_ninja_workdir}file.h: phony\n"
                "build consumer.o: phony | generated/$$cache/file.h\n"
                "default consumer.o\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            generated = str(build / "generated" / "$cache" / "file.h")
            self.assertIn(generated, graph.producer)
            self.assertIn(generated, graph.default_nodes)
            self.assertTrue(graph.built_by_default(graph.producer[generated]))

    def test_workdir_preserves_two_literal_dollars(self):
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = generated/$$$$cache/\n"
                "build ${cmake_ninja_workdir}file.h: phony\n"
                "build consumer.o: phony | generated/$$$$cache/file.h\n"
                "default consumer.o\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            generated = str(build / "generated" / "$$cache" / "file.h")
            self.assertIn(generated, graph.producer)
            self.assertIn(generated, graph.default_nodes)
            self.assertTrue(graph.built_by_default(graph.producer[generated]))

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

            (build / "build.ninja").write_text(
                "prefix = build$ \n"
                "cmake_ninja_workdir = ${prefix}dir/\n"
                "build ${cmake_ninja_workdir}f: phony\n"
                "build consumer: phony | build$ dir/f\n"
                "default consumer\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            generated = str(build / "build dir" / "f")
            self.assertIn(generated, graph.producer)
            self.assertIn(generated, graph.default_nodes)
            self.assertTrue(graph.built_by_default(graph.producer[generated]))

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
        self.assertEqual(DEPCHECK.unescape("$unknown/path", {}), "$unknown/path")
        with tempfile.TemporaryDirectory() as directory:
            build = pathlib.Path(directory)
            (build / "build.ninja").write_text(
                "cmake_ninja_workdir = $unknown/\n"
                "build ${cmake_ninja_workdir}file.h: phony\n",
                encoding="utf-8",
            )
            graph = DEPCHECK.Graph(directory)
            self.assertIn(str(build / "$unknown" / "file.h"), graph.producer)

    def test_dotted_braced_variable_is_preserved(self):
        self.assertEqual(DEPCHECK.unescape("${unknown.value}/path", {"cmake_ninja_workdir": "generated/"}), "${unknown.value}/path")

    def test_malformed_variable_and_trailing_dollar(self):
        self.assertEqual(DEPCHECK.unescape("${cmake_ninja_workdir"), "{cmake_ninja_workdir")
        self.assertEqual(DEPCHECK.unescape("trailing$"), "trailing$")


if __name__ == "__main__":
    unittest.main()
