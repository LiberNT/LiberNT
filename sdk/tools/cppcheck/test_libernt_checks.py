# PROJECT:     LiberNT build tool tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Positive and negative controls for the LiberNT cppcheck customization
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

import importlib.util
import shutil
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("libernt_checks", HERE / "libernt_checks.py")
libernt_checks = importlib.util.module_from_spec(SPEC)
sys.modules.setdefault("libernt_checks", libernt_checks)
SPEC.loader.exec_module(libernt_checks)
cppcheckdata = libernt_checks.cppcheckdata

CPPCHECK = shutil.which("cppcheck")


def make_dump(testcase, source):
    tmp = tempfile.TemporaryDirectory()
    testcase.addCleanup(tmp.cleanup)
    path = Path(tmp.name) / "control.c"
    path.write_text(source)
    subprocess.run([CPPCHECK, "--dump", "--platform=win64", "--quiet", str(path)],
                   check=True, capture_output=True)
    return str(path) + ".dump"


def run_checks(testcase, source):
    """Analyze a C source snippet and return the (errorId, line) pairs reported."""
    reports = []
    libernt_checks.run_checks(make_dump(testcase, source),
                              lambda tok, level, msg, addon, rule: reports.append((rule, tok.linenr)))
    return reports


DANGLING_POSITIVE = """
void free(void *p);
void *malloc(unsigned long);
int CreateWellKnownSid(int type, void *d, void *sid, unsigned long *len);
unsigned long GetLastError(void);

static int create_unknownsid(int type, void **sid, unsigned long *sid_len)
{
    int status;
    *sid_len = 0;
    *sid = malloc(*sid_len);
    if (*sid == 0)
        return 1;
    status = CreateWellKnownSid(type, 0, *sid, sid_len);
    if (status)
        return 0;
    free(*sid);
    status = GetLastError();
    return status;
}
"""

DANGLING_NEGATIVE = """
void free(void *p);
void *malloc(unsigned long);
int CreateWellKnownSid(int type, void *d, void *sid, unsigned long *len);

static int create_unknownsid(int type, void **sid, unsigned long *sid_len)
{
    int status;
    *sid = malloc(*sid_len);
    if (*sid == 0)
        return 1;
    status = CreateWellKnownSid(type, 0, *sid, sid_len);
    if (status)
        return 0;
    free(*sid);
    *sid = 0;
    return status;
}
"""

GOTO_CLEANUP_POSITIVE = """
typedef void *HANDLE;
typedef struct _PI { HANDLE hProfile; void *p; } PI;
void ZeroMemory(void *p, unsigned long n);
int SeclOpenCaller(void);
int LoadUserProfile(HANDLE h, PI *pi);
void use(HANDLE h);

int create_process(int x)
{
    PI ProfileInfo;
    HANDLE hToken = 0;
    int err = 0;
    if (!SeclOpenCaller()) {
        err = 1;
        goto done;
    }
    ZeroMemory(&ProfileInfo, sizeof(ProfileInfo));
    if (!LoadUserProfile(hToken, &ProfileInfo)) {
        err = 2;
        goto done;
    }
done:
    if (ProfileInfo.hProfile != 0)
        use(ProfileInfo.hProfile);
    if (hToken != 0)
        use(hToken);
    return err;
}
"""

GOTO_CLEANUP_NEGATIVE_INIT = """
typedef void *HANDLE;
void init_out(HANDLE *h);
void use(HANDLE h);

int n2(int x)
{
    HANDLE hProf;
    hProf = 0;
    if (!x) goto done;
    init_out(&hProf);
done:
    if (hProf)
        use(hProf);
    return 0;
}
"""

GOTO_CLEANUP_NEGATIVE_REWRITE = """
typedef void *HANDLE;
void init_out(HANDLE *h);
void use(HANDLE h);

int n3(int x)
{
    HANDLE hProf;
    if (!x) goto done;
    init_out(&hProf);
done:
    hProf = 0;
    if (hProf)
        use(hProf);
    return 0;
}
"""

GOTO_CLEANUP_NEGATIVE_RETURN = """
void free(void *p);
void *malloc(unsigned long);
int init(void);

int convert(void)
{
    int status = 1;
    void *dacl;
    void *sids = malloc(64);
    if (sids == 0) {
        goto out;
    }
    dacl = malloc(64);
    if (dacl == 0)
        goto out_free_sids;
    status = init();
    if (!status)
        goto out_free_dacl;
    return status;
out:
    return status;
out_free_dacl:
    free(dacl);
out_free_sids:
    free(sids);
    goto out;
}
"""

GOTO_CLEANUP_NEGATIVE_STACK_COMPARE = """
void ExFreePool(void *p);
void *ExAllocatePool2(unsigned long flags, unsigned long bytes, unsigned long tag);

int capture(int x)
{
    char StackBuffer[128];
    char *Captured = StackBuffer;
    if (!x)
        goto Done;
    Captured = ExAllocatePool2(0, 100, 0);
Done:
    if (Captured != StackBuffer)
        ExFreePool(Captured);
    return 0;
}
"""

GOTO_CLEANUP_NEGATIVE_SECURE_ZERO = """
void RtlSecureZeroMemory(void *p, unsigned long n);

int wipe(int x)
{
    char Credential[64];
    if (!x)
        goto Failed;
    Credential[0] = 1;
Failed:
    RtlSecureZeroMemory(Credential, sizeof(Credential));
    return Credential[0];
}
"""

GOTO_CLEANUP_NEGATIVE_MEMSET = """
void *memset(void *p, int c, unsigned long n);

int wipe_memset(int x)
{
    char Credential[64];
    if (!x)
        goto Failed;
    Credential[0] = 1;
Failed:
    memset(Credential, 0, sizeof(Credential));
    return Credential[0];
}
"""

GOTO_CLEANUP_NEGATIVE_RTL_ZERO_ARRAY = """
void RtlZeroMemory(void *p, unsigned long n);

int zero_array(int x)
{
    void *Entries[2];
    if (!x)
        goto done;
    Entries[0] = 0;
done:
    RtlZeroMemory(Entries, sizeof(Entries));
    return Entries[0] != 0;
}
"""

GOTO_CLEANUP_NEGATIVE_SIZEOF = """
typedef struct _DATA { int entries[4]; } DATA;

int measure(int x)
{
    DATA data;
    unsigned long size = 0;
    if (!x)
        goto done;
    data.entries[0] = 1;
done:
    size = sizeof(data.entries[0]);
    return (int)size;
}
"""

GOTO_CLEANUP_POSITIVE_ARRAY_INDEX = """
int read_array(int x)
{
    char buf[10];
    if (!x)
        goto done;
    buf[0] = 1;
done:
    if (buf[0])
        return 1;
    return 0;
}
"""

GOTO_CLEANUP_NEGATIVE_DECLARATION_INIT_AFTER_LABEL = """
void use(int x);

int declared_after_label(int x)
{
    if (!x)
        goto done;
    use(x);
done:
    int y = x + 1;
    use(y);
    return y;
}
"""

LOOP_UAF_INLINE = """
typedef struct NODE { struct NODE *pNext; int flags; } NODE;
void free(void *p);
static NODE *head;

void process(void)
{
    NODE *pCurrent;
    for (pCurrent = head; pCurrent != 0; pCurrent = pCurrent->pNext)
    {
        if (pCurrent->flags & 1)
            free(pCurrent);
    }
}
"""

LOOP_UAF_HELPER = """
typedef struct NODE { struct NODE *pNext; int flags; } NODE;
void free(void *p);
static NODE *head;
static void RemoveNode(NODE *pNode)
{
    NODE *pCurrent = pNode;
    if (pCurrent != 0)
        free(pCurrent);
}
void process(void)
{
    NODE *pCurrent;
    for (pCurrent = head; pCurrent != 0; pCurrent = pCurrent->pNext)
    {
        if (pCurrent->flags & 1)
            RemoveNode(pCurrent);
    }
}
"""

LOOP_UAF_NEGATIVE_NEXT = """
typedef struct NODE { struct NODE *pNext; int flags; } NODE;
void free(void *p);
static NODE *head;
static void RemoveNode(NODE *pNode)
{
    free(pNode);
}
void process(void)
{
    NODE *pCurrent, *pNext;
    for (pCurrent = head; pCurrent != 0; pCurrent = pNext)
    {
        pNext = pCurrent->pNext;
        if (pCurrent->flags & 1)
            RemoveNode(pCurrent);
    }
}
"""

LOOP_UAF_NEGATIVE_MACRO = """
typedef struct NODE { struct NODE *next; int flags; } NODE;
typedef struct LIST { NODE *next; } LIST;
void free(void *p);
static LIST head;

#define LIST_FOR_EACH_ENTRY_SAFE(cursor, cursor2, list, type, field) \\
    for ((cursor) = (list)->next, \\
         (cursor2) = (cursor)->field.next; \\
         &(cursor)->field != (list); \\
         (cursor) = (cursor2), \\
         (cursor2) = (cursor)->field.next)

void process_macro_safe(void)
{
    NODE *cur, *cur2;
    LIST_FOR_EACH_ENTRY_SAFE(cur, cur2, &head, NODE, next)
    {
        if (cur->flags & 1)
            free(cur);
    }
}
"""

LOOP_UAF_NEGATIVE_BREAK = """
typedef struct NODE { struct NODE *pNext; int flags; } NODE;
void free(void *p);
static NODE *head;

void remove_one(NODE *match)
{
    NODE *pCurrent;
    for (pCurrent = head; pCurrent != 0; pCurrent = pCurrent->pNext)
    {
        if (pCurrent == match)
        {
            free(pCurrent);
            break;
        }
    }
}
"""


WAIT_LITERAL = """
typedef union { long long QuadPart; } LARGE_INTEGER;
void wait(void) {
    LARGE_INTEGER timeout;
    timeout.QuadPart = 10000000L;
    KeDelayExecutionThread(0, 0, &timeout);
}
"""

BYTE_COPY = """
typedef struct { unsigned char hi, lo; } *Bytes;
#define REVERSE_BYTES(dst,src) { Bytes a = (Bytes)(dst); Bytes b = (Bytes)(src); a->hi = b->lo; a->lo = b->hi; }
struct Request { unsigned int Length; };
int test(struct Request *req, unsigned size) {
    unsigned int length = 0;
    REVERSE_BYTES(&(req->Length), &length);
    if (size <= length) return 1;
    return 0;
}
"""


@unittest.skipUnless(CPPCHECK, "cppcheck binary not available")
class AddonControlTests(unittest.TestCase):
    def test_fast_parser_matches_reference_diagnostics(self):
        def diagnostics(configurations):
            results = []

            def report(tok, *details):
                results.append((tok.file, tok.linenr, tok.column, *details))

            libernt_checks._run_configurations(configurations, report, record_resets=True)
            return results

        for source, rule in ((DANGLING_POSITIVE, "danglingOutParam"),
                             (DANGLING_NEGATIVE, "outputReset"),
                             (GOTO_CLEANUP_POSITIVE, "uninitGotoCleanup"),
                             (LOOP_UAF_HELPER, "loopIteratorUaf"),
                             (WAIT_LITERAL, "absoluteWaitLiteral"),
                             (BYTE_COPY, "reversedByteCopy")):
            with self.subTest(rule=rule):
                filename = make_dump(self, source)
                expected = diagnostics(libernt_checks._reference_configurations(filename))
                self.assertIn(rule, [result[-1] for result in expected])
                self.assertEqual(expected, diagnostics(libernt_checks._fast_configurations(filename)))

    def test_variables_scanned_once_per_configuration(self):
        class CountedVariables(list):
            scans = 0

            def __iter__(self):
                self.scans += 1
                return super().__iter__()

        filename = make_dump(self, GOTO_CLEANUP_POSITIVE + LOOP_UAF_HELPER)
        cfg, = libernt_checks._fast_configurations(filename)
        cfg.variables = CountedVariables(cfg.variables)
        rules = []
        libernt_checks._run_configurations([cfg], lambda *args: rules.append(args[-1]))
        self.assertIn("uninitGotoCleanup", rules)
        self.assertIn("loopIteratorUaf", rules)
        self.assertEqual(1, cfg.variables.scans)

    def test_caller_scan_is_shared_but_severity_is_per_function(self):
        filename = make_dump(self, """void *malloc(unsigned long);
void free(void *);
int first(void **p) { *p = malloc(8); free(*p); return 1; }
int second(void **p) { *p = malloc(8); free(*p); return 1; }
void consumer(void) { void *value; second(&value); free(value); }
""")
        findings = []

        def report(token, level, message, addon, rule):
            findings.append((token.linenr, level, rule))

        with mock.patch.object(libernt_checks, "_calls_by_function",
                               wraps=libernt_checks._calls_by_function) as scan:
            libernt_checks.run_checks(filename, report)
            scan.assert_called_once()
        self.assertEqual([(3, "warning", "danglingOutParam"),
                          (4, "error", "danglingOutParam")], findings)

    def test_split_tokenlist_marker_and_reused_ids(self):
        # Split the opening tag across the parser's first two reads.
        prefix = b"<dumps><dump>".ljust(1024 * 1024 - 4)
        body = b'<tokenlist><token id="1" str="%s" link="1"/></tokenlist></dump>'
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "multi.dump"
            path.write_bytes(prefix + body % b"first" + b"<dump>" + body % b"second" + b"</dumps>")
            first, second = libernt_checks._fast_configurations(path)
        for cfg, spelling in ((first, "first"), (second, "second")):
            token, = cfg.tokenlist
            self.assertEqual(spelling, token.str)
            self.assertIs(token, token.link)
            self.assertIsNone(token.previous)
            self.assertIsNone(token.next)

    def test_reference_fallback_reports_once(self):
        filename = make_dump(self, DANGLING_POSITIVE)
        with mock.patch.object(libernt_checks, "_fast_configurations", side_effect=ValueError):
            rules = []
            libernt_checks.run_checks(filename, lambda *args: rules.append(args[-1]))
        self.assertEqual(["danglingOutParam"], rules)

    def test_byte_copy_without_variable_ids(self):
        cfg = cppcheckdata.CppcheckData(make_dump(self, BYTE_COPY)).configurations[0]
        for token in cfg.tokenlist:
            if token.str == "length":
                token.varId = None
                token.variable = None
        reports = []
        libernt_checks.check_reversed_byte_copy(cfg, "test", lambda *args: reports.append(args[-1]))
        self.assertEqual(["reversedByteCopy"], reports)

    def test_dangling_outparam_positive(self):
        ids = [errorId for errorId, line in run_checks(self, DANGLING_POSITIVE)]
        self.assertIn("danglingOutParam", ids)

    def test_reset_on_later_split_failure_does_not_fix_earlier_return(self):
        source = DANGLING_NEGATIVE.replace("    free(*sid);", """
    if (type == 1) {
        free(*sid);
        return 1;
    }
    free(*sid);""")
        self.assertEqual([("danglingOutParam", 17)], run_checks(self, source))

    def test_dangling_outparam_reset_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, DANGLING_NEGATIVE)]
        self.assertNotIn("danglingOutParam", ids)

    def test_uninit_goto_cleanup_positive(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_POSITIVE)]
        self.assertIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_initialized_before_goto(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_INIT)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_rewritten_after_label(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_REWRITE)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_return_window(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_RETURN)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_stack_pool_address_compare_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_STACK_COMPARE)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_secure_zero_overwrite_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_SECURE_ZERO)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_memset_full_overwrite_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_MEMSET)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_rtl_zero_array_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_RTL_ZERO_ARRAY)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_sizeof_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_SIZEOF)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_array_content_positive(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_POSITIVE_ARRAY_INDEX)]
        self.assertIn("uninitGotoCleanup", ids)

    def test_uninit_goto_cleanup_declaration_initialization_after_label_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, GOTO_CLEANUP_NEGATIVE_DECLARATION_INIT_AFTER_LABEL)]
        self.assertNotIn("uninitGotoCleanup", ids)

    def test_heap_free_releases_the_third_argument(self):
        for name in ("HeapFree", "RtlFreeHeap"):
            with self.subTest(name=name):
                source = LOOP_UAF_INLINE.replace("free(pCurrent);", name + "(heap, 0, pCurrent);")
                self.assertEqual(["loopIteratorUaf"], [rule for rule, _ in run_checks(self, source)])
                source = source.replace("heap, 0, pCurrent", "pCurrent, 0, other")
                self.assertEqual([], run_checks(self, source))

    def test_helper_releasing_another_argument_is_silent(self):
        helper = "void release(void *owner, void *other) { free(other); }"
        source = LOOP_UAF_INLINE.replace("static NODE", helper + "\nstatic NODE")
        self.assertEqual([], run_checks(self, source.replace("free(pCurrent);", "release(pCurrent, other);")))

    def test_loop_iterator_uaf_inline_free(self):
        ids = [errorId for errorId, line in run_checks(self, LOOP_UAF_INLINE)]
        self.assertIn("loopIteratorUaf", ids)

    def test_loop_iterator_uaf_helper_free(self):
        ids = [errorId for errorId, line in run_checks(self, LOOP_UAF_HELPER)]
        self.assertIn("loopIteratorUaf", ids)

    def test_loop_iterator_next_pointer_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, LOOP_UAF_NEGATIVE_NEXT)]
        self.assertNotIn("loopIteratorUaf", ids)

    def test_loop_iterator_destructor_safe_macro_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, LOOP_UAF_NEGATIVE_MACRO)]
        self.assertNotIn("loopIteratorUaf", ids)

    def test_loop_iterator_return_after_remove_is_silent(self):
        source = LOOP_UAF_NEGATIVE_BREAK.replace("break;", "head = 0; return;")
        self.assertEqual([], run_checks(self, source))

    def test_return_after_nested_free_is_silent(self):
        source = LOOP_UAF_NEGATIVE_BREAK.replace("free(pCurrent);", "if (head) free(pCurrent);")
        self.assertEqual([], run_checks(self, source.replace("break;", "return;")))

    def test_loop_iterator_continue_can_bypass_exit(self):
        for exit_statement in ("break;", "return;"):
            source = LOOP_UAF_NEGATIVE_BREAK.replace("break;", "if (head) continue; " + exit_statement)
            self.assertIn("loopIteratorUaf", [rule for rule, _ in run_checks(self, source)])

    def test_switch_break_does_not_exit_loop(self):
        source = LOOP_UAF_INLINE.replace("free(pCurrent);", "switch (head->flags) { case 1: free(pCurrent); break; }")
        self.assertIn("loopIteratorUaf", [rule for rule, _ in run_checks(self, source)])

    def test_loop_iterator_replaced_before_increment(self):
        source = LOOP_UAF_NEGATIVE_BREAK.replace("break;", "pCurrent = other;").replace(
            "static NODE *head;", "static NODE *head, *other;")
        self.assertEqual([], run_checks(self, source))
        conditional = source.replace("pCurrent = other;", "if (other) pCurrent = other;")
        self.assertIn("loopIteratorUaf", [rule for rule, _ in run_checks(self, conditional)])

    def test_loop_iterator_goto_outside_loop(self):
        source = LOOP_UAF_NEGATIVE_BREAK.replace("break;", "goto done;").rstrip()[:-1] + "done: return; }"
        self.assertEqual([], run_checks(self, source))
        inside = source.replace("goto done;", "goto again;").replace("    }\ndone:", "again: ; }\ndone:")
        self.assertIn("loopIteratorUaf", [rule for rule, _ in run_checks(self, inside)])

    def test_loop_iterator_break_after_remove_is_silent(self):
        ids = [errorId for errorId, line in run_checks(self, LOOP_UAF_NEGATIVE_BREAK)]
        self.assertNotIn("loopIteratorUaf", ids)


class LibraryTests(unittest.TestCase):
    def test_library_xml_valid_and_key_contracts_present(self):
        tree = xml.etree.ElementTree.parse(HERE / "libernt.cfg")
        root = tree.getroot()
        defines = [d.get("name") for d in root.iter("define")]
        self.assertEqual(len(defines), len(set(defines)))
        allocs = [a.text for a in root.iter("alloc")]
        for expected in ("ExAllocatePool2", "ExAllocatePoolZero", "IoAllocateMdl", "IoAllocateIrp"):
            self.assertIn(expected, allocs)
        deallocs = [d.text for d in root.iter("dealloc")]
        for expected in ("ExFreePool", "ExFreePool2", "IoFreeMdl", "IoFreeIrp", "CloseHandle"):
            self.assertIn(expected, deallocs)

    def test_library_activates_pool_lifecycle_checks(self):
        source = """
void *ExAllocatePool2(unsigned long flags, unsigned long bytes, unsigned long tag);
void ExFreePool(void *p);
static void f(void) {
    void *p = ExAllocatePool2(0x40, 128, 0);
    ExFreePool(p);
    ExFreePool(p);
}
"""
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "t.c"
            src.write_text(source)
            result = subprocess.run(
                [CPPCHECK, "--library=" + str(HERE / "libernt.cfg"), "--quiet",
                 "--platform=win64", str(src)],
                check=False, capture_output=True, text=True)
            self.assertIn("doubleFree", result.stderr)


if __name__ == "__main__":
    unittest.main()
