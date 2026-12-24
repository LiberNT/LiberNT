# PROJECT:     LiberNT build tool tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exercise the local delta command in isolated Git repositories
# COPYRIGHT:   Copyright 2026 LiberNT

import json
import os
import signal
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import check_delta
from test_libernt_checks import (
    DANGLING_NEGATIVE,
    GOTO_CLEANUP_POSITIVE,
    LOOP_UAF_INLINE,
    STABILITY_CASES,
    WAIT_EXPRESSION,
    WAIT_LOOP,
    stability_source,
)
from test_libernt_checks import (
    DANGLING_POSITIVE as OUTPUT_ONLY,
)

DANGLING_POSITIVE = OUTPUT_ONLY + """
void consume(void) {
    void *sid = 0;
    unsigned long len;
    create_unknownsid(1, &sid, &len);
    free(sid);
}
"""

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
        base = [] if "--audit-tree" in args else ["--base", "target"]
        result = subprocess.run([RUNNER, *base, "--compdb", "db.json", *args],
                                cwd=self.root, text=True, check=False, capture_output=True)
        self.assertEqual(expected, result.returncode, result.stdout + result.stderr)
        self.assertFalse(list(self.root.rglob("*.dump")))
        return result.stdout + result.stderr

    def test_audit_includes_existing_findings_without_changing_delta(self):
        self.source("legacy/file.cpp", LOOP_UAF_INLINE)
        self.source("clean.c", "int clean;")
        self.commit()
        self.git("branch", "-f", "target")
        self.assertIn("No changed", self.check(0))
        result = self.check(1, "--audit-tree")
        self.assertIn("libernt_checks-loopIteratorUaf", result)
        self.assertIn("tracked=2 analyzed=2 incomplete=0 missing_commands=0 errors=1", result)

    def test_audit_missing_command_keeps_other_findings(self):
        self.source("a.c", "int x;")
        self.entries.clear()
        self.source("b.cc", GOTO_CLEANUP_POSITIVE)
        self.commit()
        result = self.check(2, "--audit-tree")
        self.assertIn("a.c: analysis incomplete: no compile command", result)
        self.assertIn("libernt_checks-uninitGotoCleanup", result)
        self.assertIn("tracked=2 analyzed=1 incomplete=1 missing_commands=1 errors=1", result)

    def test_audit_uses_tracked_checkout_without_target(self):
        self.source("file with spaces.cxx", LOOP_UAF_INLINE)
        self.commit()
        self.git("branch", "-D", "target")
        (self.root / "file with spaces.cxx").write_text("int fixed;")
        self.source("ignored.c", GOTO_CLEANUP_POSITIVE)
        self.assertIn("tracked=1 analyzed=1 incomplete=0", self.check(0, "--audit-tree"))
        (self.root / "file with spaces.cxx").unlink()
        self.assertIn("analyzed=0 incomplete=1 missing_commands=0", self.check(2, "--audit-tree"))

    def test_audit_empty_tree_and_conflicting_modes(self):
        self.assertIn("No tracked", self.check(2, "--audit-tree"))
        self.assertIn("--base", self.check(2, "--audit-tree", "--base", "target"))
        self.assertIn("--worktree", self.check(2, "--audit-tree", "--worktree"))

    def test_audit_advisories_are_counted_but_optional(self):
        self.source("output.c", OUTPUT_ONLY)
        self.commit()
        result = self.check(0, "--audit-tree")
        self.assertIn("errors=0 warnings=1", result)
        self.assertNotIn("danglingOutParam", result)
        self.assertIn("danglingOutParam", self.check(0, "--audit-tree", "--advisories"))

    def test_audit_parser_failure_continues(self):
        self.source("bad.c", "int f(void) {\n")
        self.source("good.c", "int value;")
        self.commit()
        result = self.check(2, "--audit-tree")
        self.assertIn("bad.c: analysis incomplete", result)
        self.assertIn("tracked=2 analyzed=1 incomplete=1 missing_commands=0", result)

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

    def test_persistent_field_survives_error_return(self):
        source = OUTPUT_ONLY + """
struct state { void *data; };
int start(struct state *s) {
    unsigned long len;
    int rc = create_unknownsid(1, (void **)&s->data, &len);
    if (rc != 0) return rc;
    return 0;
}
"""
        self.source("state.c", source)
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))
        self.source("state.c", source.replace("return rc;", "{ s->data = 0; return rc; }"))
        self.commit()
        self.assertEqual("", self.check(0))

    def test_failed_call_jumps_to_shared_release(self):
        source = OUTPUT_ONLY + """
int start(void) {
    unsigned long len;
    void *value = 0;
    int rc = create_unknownsid(1, &value, &len);
    if (rc != 0) goto done;
    use(value);
done:
    if (value) free(value);
    return rc;
}
"""
        self.source("cleanup.c", source)
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))
        self.source("cleanup.c", source.replace("if (value)", "if (value != NULL)"))
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))
        self.source("cleanup.c", source.replace("if (value)", "if (value != ((void *)0))"))
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))
        for repair in ("return rc;", "{ value = 0; goto done; }"):
            self.source("cleanup.c", source.replace("goto done;", repair))
            self.commit()
            self.assertEqual("", self.check(0))

    def test_assert_is_not_a_runtime_status_guard(self):
        source = OUTPUT_ONLY + """
int start(void) {
    unsigned long len;
    void *value = 0;
    int status = create_unknownsid(1, &value, &len);
    ASSERT(NT_SUCCESS(status));
    status = install(value);
    return status;
}
"""
        self.source("init.c", source)
        self.commit()
        self.assertIn("assertOnlyOutput", self.check(1))
        macros = """
#define NT_SUCCESS(s) (((long)(s)) >= 0)
#define ASSERT(e) ((void)(!(e) ? RtlAssert(#e, __FILE__, __LINE__, 0) : 0))
"""
        self.source("init.c", macros + source)
        self.commit()
        self.assertIn("assertOnlyOutput", self.check(1))
        for repair in ("if (!NT_SUCCESS(status)) return status;", "value = 0;"):
            self.source("init.c", source.replace("status = install", repair + " status = install"))
            self.commit()
            self.assertEqual("", self.check(0))

    def test_stability_advisories_are_optional_and_delta_only(self):
        source = stability_source(*(pair[0] for pair in STABILITY_CASES.values()))
        self.source("desktop.c", source)
        self.commit()
        self.assertEqual("", self.check(0))
        report = self.check(0, "--advisories")
        for key in STABILITY_CASES:
            self.assertEqual(1, report.count("[libernt_checks-" + key + "]"), report)
        self.assertIn(f"errors=0 warnings={len(STABILITY_CASES)}", self.check(0, "--audit-tree"))
        self.git("branch", "-f", "target")
        self.source("desktop.c", "\n" + source)
        self.commit()
        self.assertEqual("", self.check(0, "--advisories"))

    def test_wait_advisories_do_not_block_push(self):
        self.source("nt.c", WAIT_EXPRESSION)
        self.source("events.c", WAIT_LOOP)
        self.commit()
        self.assertEqual("", self.check(0))
        result = self.check(0, "--advisories")
        for rule in ("absoluteWaitExpression", "repeatedWaitTimeout"):
            self.assertEqual(1, result.count("[libernt_checks-" + rule + "]"), result)
        self.assertIn("errors=0 warnings=2", self.check(0, "--audit-tree"))
        self.git("branch", "-f", "target")
        self.source("events.c", "\n" + WAIT_LOOP)
        self.commit()
        self.assertEqual("", self.check(0, "--advisories"))

    def test_indexed_alertable_wait_in_cpp(self):
        source = WAIT_LOOP.replace("++i", "i++").replace(
            "WaitForSingleObject(handles[i], period);",
            "if (handles[i]) WaitForSingleObjectEx(handles[i], period, 1);")
        self.source("worker.cpp", source)
        self.commit()
        result = self.check(0, "--advisories")
        self.assertEqual(1, result.count("repeatedWaitTimeout"), result)
        self.assertIn("WaitForSingleObjectEx", result)

    def test_positive_nt_wait_literal(self):
        source = """
typedef union { long long QuadPart; } LARGE_INTEGER;
void run(void) {
    LARGE_INTEGER timeout;
    timeout.QuadPart = 0xFA0A1F00;
    status = KeWaitForSingleObject(object, reason, mode, 0, &timeout);
}
"""
        self.source("drivers/wait.c", source)
        self.commit()
        self.assertIn("absoluteWaitLiteral", self.check(1))
        for literal in ("0", "-4200000000LL", "133800000000000000LL", "now + 4200000000LL"):
            self.source("drivers/wait.c", source.replace("0xFA0A1F00", literal))
            self.commit()
            self.assertEqual("", self.check(0, "--advisories"))
        for replacement in ("timeout.QuadPart = -timeout.QuadPart; status =", "adjust(&timeout); status ="):
            self.source("drivers/wait.c", source.replace("status =", replacement))
            self.commit()
            self.assertEqual("", self.check(0, "--advisories"))
        self.source("drivers/wait.c", source.replace("0xFA0A1F00", "10000000L").replace(
            "KeWaitForSingleObject(object, reason, mode, 0,", "KeDelayExecutionThread(mode, 0,"))
        self.commit()
        self.assertIn("absoluteWaitLiteral", self.check(1))

    def test_wait_interval_changed_in_sequence(self):
        self.source("wait.c", """
typedef union { long long QuadPart; } LARGE_INTEGER;
int delay(void) {
    LARGE_INTEGER interval;
    interval.QuadPart = 10000000;
    return (interval.QuadPart *= -1, KeDelayExecutionThread(mode, 0, &interval));
}
""")
        self.commit()
        self.assertEqual("", self.check(0))

    def test_byte_swap_source_is_still_zero(self):
        source = """
typedef struct { unsigned char hi, lo; } *Bytes;
#define REVERSE_BYTES_SHORT(dst,src) { Bytes a = (Bytes)(dst); Bytes b = (Bytes)(src); a->hi = b->lo; a->lo = b->hi; }
struct Request { unsigned short Length; };
int read_length(struct Request *req, unsigned int size) {
    unsigned short length = 0;
    REVERSE_BYTES_SHORT(&(req->Length), &length);
    if (size <= length) return 1;
    return 0;
}
"""
        self.source("drivers/swap.c", source)
        self.commit()
        self.assertIn("reversedByteCopy", self.check(1))
        for control in (source.replace("&(req->Length), &length", "&length, &(req->Length)"),
                        source.replace("length = 0", "length = size"),
                        source.replace("size <= length", "size <= req->Length")):
            self.source("drivers/swap.c", control)
            self.commit()
            self.assertEqual("", self.check(0, "--advisories"))

    def test_list_link_cleanup(self):
        source = """
struct node { struct node *next; };
int append(struct node **link) {
    while (*link) link = &(*link)->next;
    *link = malloc(sizeof(struct node));
    if (!*link) return 0;
    if (!init(*link)) {
        free(*link);
        return 0;
    }
    return 1;
}
"""
        self.source("profile.c", source)
        self.commit()
        self.assertIn("freedListLink", self.check(1))
        self.source("profile.c", source.replace("free(*link);", "free(*link); *link = 0;"))
        self.commit()
        self.assertEqual("", self.check(0, "--advisories"))

    def test_output_only_failure_is_advisory(self):
        self.source("fail.c", OUTPUT_ONLY)
        self.commit()
        self.assertEqual("", self.check(0))
        self.assertIn("danglingOutParam", self.check(0, "--advisories"))

    def test_retry_overwrites_output_before_exit(self):
        source = """
void retry(void **out, int n) {
    for (;;) {
        *out = malloc(n);
        if (!*out || enough(*out)) return;
        free(*out);
        n = n + 1;
    }
}
"""
        self.source("retry.c", source)
        self.commit()
        self.assertEqual("", self.check(0, "--advisories"))
        self.source("retry.c", source.replace("n = n + 1;", "if (++n > 64) break;"))
        self.commit()
        self.assertIn("danglingOutParam", self.check(0, "--advisories"))

    def test_non_count_result_after_release(self):
        source = """
unsigned lookup(void **out) {
    unsigned account = 0;
    *out = malloc(256);
    if (query(*out, &account)) return account;
    free(*out);
    return account;
}
"""
        for name in ("account", "discount", "numberOfRetriesLeft", "numericStatus"):
            with self.subTest(name=name):
                self.source("lookup.c", source.replace("account", name))
                self.commit()
                self.assertEqual("", self.check(0))

    def test_partial_count_after_free(self):
        source = """
unsigned enumerate(void **out) {
    unsigned count = 0;
    *out = malloc(256);
    if (query((char *)*out, &count)) return count;
    if (*out) free(*out);
    close_service();
    return count;
}
"""
        self.source("query.c", source)
        self.commit()
        self.assertIn("freedOutputCount", self.check(1))
        self.source("query.c", source.replace("(char *)", "(LPBYTE)"))
        self.commit()
        self.assertIn("freedOutputCount", self.check(1))
        for repair in ("return 0;", "count = 0; return count;"):
            self.source("query.c", source.replace("close_service();\n    return count;", repair))
            self.commit()
            self.assertEqual("", self.check(0))
        self.source("query.c", source.replace("query((char *)*out, &count)", "query(other, &count)"))
        self.commit()
        self.assertEqual("", self.check(0))

    def test_com_method_return_type(self):
        self.source("base/tool.cpp", """
struct Tool {
    STDMETHODIMP_(unsigned long) Release() { return 0; }
};
""" + DANGLING_POSITIVE)
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))

    def test_driver_declarations_do_not_hide_lifetime_errors(self):
        self.source("drivers/context.c", """
typedef struct { int tag; } CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(CONTEXT, GetContext)
""" + LOOP_UAF_INLINE)
        self.source("drivers/acpi.c", 'ACPI_MODULE_NAME("test")\n' + DANGLING_POSITIVE)
        self.commit()
        result = self.check(1)
        self.assertIn("loopIteratorUaf", result)
        self.assertIn("danglingOutParam", result)

    def test_cdfs_lock_annotation(self):
        self.source("drivers/create.c", LOOP_UAF_INLINE.replace(
            "free(pCurrent);", "{ _Analysis_assume_same_lock_(lock1, lock2); free(pCurrent); }"))
        self.commit()
        self.assertIn("loopIteratorUaf", self.check(1))

    def test_mount_manager_pool_wrapper(self):
        source = DANGLING_NEGATIVE.replace("malloc", "AllocatePool").replace("free", "FreePool")
        self.source("drivers/links.c", source)
        self.commit()
        self.git("branch", "-f", "target")
        self.source("drivers/links.c", source.replace("    *sid = 0;\n", ""))
        self.commit()
        self.assertIn("danglingOutParam", self.check(1))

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

    @unittest.skipUnless(hasattr(signal, "setitimer"), "requires POSIX timers")
    def test_python_analysis_timeout_and_cleanup(self):
        name = str(self.root / "slow.c")
        entry = {"directory": str(self.root), "file": name, "command": "cc -c " + name}
        handler = signal.getsignal(signal.SIGALRM)

        def expire(*args, **kwargs):
            self.assertGreater(signal.getitimer(signal.ITIMER_REAL)[0], 0)
            signal.raise_signal(signal.SIGALRM)

        patched = mock.patch.object(check_delta.libernt_checks, "run_checks", side_effect=expire)
        with patched, self.assertRaises(subprocess.TimeoutExpired):
            check_delta.analyze(name, b"int x;", entry, [], timeout=30)
        self.assertEqual(handler, signal.getsignal(signal.SIGALRM))
        self.assertEqual((0.0, 0.0), signal.getitimer(signal.ITIMER_REAL))
        self.assertEqual([], check_delta.analyze(name, b"int x;", entry, [], timeout=30))

    def test_invalid_timeout(self):
        for value in ("0", "-1", "nan", "inf"):
            with self.subTest(value=value):
                self.assertIn("finite positive", self.check(2, "--timeout", value))

    def test_cppcheck_timeout_is_incomplete(self):
        fakebin = self.root / "fakebin"
        fakebin.mkdir()
        fake = fakebin / "cppcheck"
        fake.write_text('#!/bin/sh\ncase "$1" in --version) echo "Cppcheck 2.99";; *) exec sleep 3600;; esac\n')
        fake.chmod(0o755)
        self.source("hang.c", DANGLING_POSITIVE)
        self.commit()
        (self.root / "db.json").write_text(json.dumps(self.entries))
        env = dict(os.environ, PATH=str(fakebin) + os.pathsep + os.environ["PATH"])
        result = subprocess.run(
            [RUNNER, "--base", "target", "--compdb", "db.json", "--timeout", "1"],
            cwd=self.root, env=env, text=True, check=False, capture_output=True, timeout=60)
        output = result.stdout + result.stderr
        self.assertEqual(2, result.returncode, output)
        self.assertIn("hang.c: analysis incomplete: cppcheck timed out", output)

    def test_parse_failure_is_incomplete(self):
        self.source("bad.c", "int f(void) {\n")
        self.commit()
        self.assertIn("analysis incomplete", self.check(2))


if __name__ == "__main__":
    unittest.main()
