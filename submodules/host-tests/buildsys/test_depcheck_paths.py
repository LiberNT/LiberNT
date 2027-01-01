# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check CMake Ninja workdir expansion in depcheck
# COPYRIGHT:   Copyright 2026 LiberNT

from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "sdk" / "tools"))
from depcheck import Graph, Reachability


class DepcheckPaths(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.build = Path(self.temp.name) / "build $directory"
        self.build.mkdir()
        workdir = str(self.build).replace("$", "$$") + "/"
        (self.build / "build.ninja").write_text(
            "cmake_ninja_workdir = " + workdir + "\n"
            "rule generate\n"
            "  command = generate\n"
            "build generated.h | ${cmake_ninja_workdir}generated.h: generate\n"
            "build consumer.o | ${cmake_ninja_workdir}consumer.o: phony | ${cmake_ninja_workdir}generated.h\n"
            "cmake_ninja_workdir-extra = alt\n"
            "build alt/generated.h: phony\n"
            "build -extra/generated.h: phony\n"
            "rule consume\n"
            "  command = consume $cmake_ninja_workdir-extra ${cmake_ninja_workdir-extra}\n"
            "build other.o: consume | $cmake_ninja_workdir-extra/generated.h\n"
            "default $cmake_ninja_workdir/consumer.o\n",
            encoding="utf-8")
        self.graph = Graph(str(self.build))

    def test_braced_workdir(self):
        self.assertEqual(self.graph.path("${cmake_ninja_workdir}generated.h"),
                         str(self.build / "generated.h"))

    def test_unbraced_workdir(self):
        self.assertEqual(self.graph.path("$cmake_ninja_workdir/generated.h"),
                         str(self.build / "generated.h"))

    def test_default_target(self):
        consumer = str(self.build / "consumer.o")
        self.assertTrue(self.graph.built_by_default(self.graph.producer[consumer]))

    def test_dependency_reachability(self):
        generated = str(self.build / "generated.h")
        consumer = str(self.build / "consumer.o")
        edge = self.graph.producer[consumer]
        self.assertEqual(Reachability(self.graph, {generated}).of_edge(edge), 1)

    def test_hyphenated_variable(self):
        edge = self.graph.producer[str(self.build / "other.o")]
        unrelated = str(self.build / "-extra" / "generated.h")
        self.assertEqual(Reachability(self.graph, {unrelated}).of_edge(edge), 0)
        self.assertEqual(edge.implicit_ins, [str(self.build / "$cmake_ninja_workdir-extra" / "generated.h")])

    def test_hyphenated_command_variable(self):
        edge = self.graph.producer[str(self.build / "other.o")]
        self.assertEqual(self.graph.command(edge), "consume alt alt")

    def test_variable_boundaries(self):
        self.assertEqual(self.graph.path("$cmake_ninja_workdir.suffix"),
                         str(self.build / ".suffix"))
        for token in ("${cmake_ninja_workdir-extra}", "$cmake_ninja_workdir2", "$cmake_ninja_workdir_other"):
            with self.subTest(token=token):
                self.assertEqual(self.graph.path(token), str(self.build / token))

    def test_literal_dollar(self):
        self.assertEqual(self.graph.path("literal$$cmake_ninja_workdir/file"),
                         str(self.build / "literal$cmake_ninja_workdir/file"))

    def test_ordinary_path_escapes(self):
        self.assertEqual(self.graph.path("a$ b$:c$$d"),
                         str(self.build / "a b:c$d"))


if __name__ == "__main__":
    unittest.main()
