# PROJECT:     LiberNT build tool tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exercise the local delta command in isolated Git repositories
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_libernt_checks import (
    DANGLING_NEGATIVE,
    DANGLING_POSITIVE,
    GOTO_CLEANUP_POSITIVE,
    LOOP_UAF_INLINE,
)

RUNNER = Path(__file__).resolve().with_name("cppcheck-libernt.sh")


class DeltaTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.entries = []
        self.git("init", "-q")
        self.commit()
        self.git("branch", "target")

    def git(self, *args):
        subprocess.run(["git", *args], cwd=self.root, check=True, capture_output=True)

    def commit(self):
        self.git("add", "-A")
        self.git("-c", "user.name=Test", "-c", "user.email=test@example.invalid",
                 "-c", "commit.gpgSign=false", "commit", "--allow-empty", "-qm", "fixture")

    def source(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        self.entries.append({"directory": str(self.root), "file": name,
                             "command": f'cc -DENABLED=1 -c "{name}"'})

    def check(self, expected, *args):
        (self.root / "db.json").write_text(json.dumps(self.entries))
        result = subprocess.run([RUNNER, "--base", "target", "--compdb", "db.json", *args],
                                cwd=self.root, text=True, check=False, capture_output=True)
        self.assertEqual(expected, result.returncode, result.stdout + result.stderr)
        self.assertFalse(list(self.root.rglob("*.dump")))
        return result.stdout + result.stderr

    def test_kernel_userland_and_cpp(self):
        self.source("ntos/ex/pool.c", "#if ENABLED\n" + DANGLING_POSITIVE.replace(
            "malloc", "ExAllocatePool2").replace("free", "ExFreePool") + "\n#endif\n")
        self.source("base/services/test.c", GOTO_CLEANUP_POSITIVE)
        self.source("dll/user space/list.cpp", LOOP_UAF_INLINE)
        self.commit()
        result = self.check(1)
        self.assertIn("ntos/ex/pool.c:", result)
        self.assertIn("libernt_checks-danglingOutParam", result)
        self.assertIn("libernt_checks-uninitGotoCleanup", result)
        self.assertIn("dll/user space/list.cpp:", result)
        self.assertIn("libernt_checks-loopIteratorUaf", result)
        self.assertEqual(3, result.count("[libernt_checks-"))

    def test_shifted_finding_and_stock_errors_are_quiet(self):
        self.source("old.c", DANGLING_POSITIVE)
        self.commit()
        self.git("branch", "-f", "target")
        self.git("mv", "old.c", "new.c")
        self.source("new.c", "int stock(void) { return 1 / 0; }\n" + DANGLING_POSITIVE)
        self.commit()
        self.assertEqual("", self.check(0))

    def test_uncommitted_edits_are_opt_in(self):
        self.source("edit.c", "int a;\n")
        self.commit()
        self.source("edit.c", LOOP_UAF_INLINE)
        self.assertEqual("", self.check(0))
        self.assertIn("loopIteratorUaf", self.check(1, "--worktree"))

    def test_deleted_sources_and_docs_need_no_build(self):
        self.source("deleted.c", LOOP_UAF_INLINE)
        self.commit()
        self.git("branch", "-f", "target")
        self.git("rm", "deleted.c")
        (self.root / "README").write_text("text")
        self.commit()
        self.assertIn("No changed", self.check(0))

    def test_advisory_does_not_block(self):
        guarded = GOTO_CLEANUP_POSITIVE.replace("if (ProfileInfo.", "if (x && ProfileInfo.")
        self.source("service.c", guarded)
        self.commit()
        self.assertEqual("", self.check(0))
        self.assertIn("warning:", self.check(0, "--advisories"))

    def test_unconditional_read_after_bypassed_zero_is_blocking(self):
        self.source("service.c", GOTO_CLEANUP_POSITIVE)
        self.commit()
        self.assertIn("error:", self.check(1))

    def test_target_only_change_does_not_enter_delta(self):
        self.source("branch.c", "int a;\n")
        self.commit()
        self.git("checkout", "-q", "target")
        self.source("target.c", LOOP_UAF_INLINE)
        self.commit()
        self.git("checkout", "-q", "-")
        self.assertEqual("", self.check(0))

    def test_ninja_database_and_unmodified_files(self):
        self.source("untouched.c", LOOP_UAF_INLINE)
        self.commit()
        self.git("branch", "-f", "target")
        self.source("changed.c", "#if ENABLED\n" + LOOP_UAF_INLINE + "\n#endif\n")
        self.commit()
        (self.root / "build.ninja").write_text(
            "rule cc\n  command = cc -DENABLED=1 -c $in -o $out\n"
            "build untouched.o: cc untouched.c\nbuild changed.o: cc changed.c\n")
        result = subprocess.run([RUNNER, "--base", "target", "--build-dir", "."],
                                cwd=self.root, text=True, check=False, capture_output=True)
        self.assertEqual(1, result.returncode, result.stdout + result.stderr)
        self.assertIn("changed.c:", result.stdout)
        self.assertNotIn("untouched.c", result.stdout)
        self.assertFalse((self.root / "changed.o").exists())

    def test_deleting_a_reset_exposes_unchanged_free(self):
        self.source("acl.c", DANGLING_NEGATIVE)
        self.commit()
        self.git("branch", "-f", "target")
        self.source("acl.c", DANGLING_NEGATIVE.replace("    *sid = 0;\n", ""))
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))

    def test_new_duplicate_is_not_hidden_by_baseline(self):
        self.source("acl.c", DANGLING_POSITIVE)
        self.commit()
        self.git("branch", "-f", "target")
        self.source("acl.c", DANGLING_POSITIVE.replace("free(*sid);", "free(*sid);\n    free(*sid);"))
        self.commit()
        self.assertEqual(1, self.check(1).count("danglingOutParam"))

    def test_missing_command_is_incomplete(self):
        self.source("new.c", DANGLING_POSITIVE)
        self.commit()
        self.entries.clear()
        self.assertIn("no compile command", self.check(2))

    def test_pre_push_rejects_regression_and_accepts_repair(self):
        bare = tempfile.TemporaryDirectory()
        self.addCleanup(bare.cleanup)
        remote = Path(bare.name)
        self.git("init", "--bare", str(remote))
        self.git("config", "core.hooksPath", str(RUNNER.parent / "hooks"))
        self.source("acl.c", DANGLING_NEGATIVE)
        (self.root / "build.ninja").write_text(
            "rule cc\n  command = cc -c $in -o $out\nbuild acl.o: cc acl.c\n")
        self.commit()
        self.git("branch", "-f", "target")
        env = dict(os.environ, LIBERNT_CPPCHECK_BASE="target", LIBERNT_CPPCHECK_BUILD=".")

        def push():
            return subprocess.run(["git", "push", str(remote), "HEAD:refs/heads/topic"],
                                  cwd=self.root, env=env, text=True, check=False, capture_output=True)

        self.source("acl.c", DANGLING_NEGATIVE.replace("    *sid = 0;\n", ""))
        self.commit()
        rejected = push()
        self.assertNotEqual(0, rejected.returncode)
        self.assertIn("danglingOutParam", rejected.stderr)
        self.assertFalse((remote / "refs/heads/topic").exists())
        self.source("acl.c", DANGLING_NEGATIVE + "\nint stock(void) { return 1 / 0; }\n")
        self.commit()
        accepted = push()
        self.assertEqual(0, accepted.returncode, accepted.stderr)
        self.assertTrue((remote / "refs/heads/topic").exists())

    def test_parse_failure_is_incomplete(self):
        self.source("bad.c", "int f(void) {\n")
        self.commit()
        self.assertIn("analysis incomplete", self.check(2))


if __name__ == "__main__":
    unittest.main()
