#!/usr/bin/env python3
# PROJECT:     LiberNT build tool tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Positive and negative controls for the LiberNT cppcheck customization
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree

HERE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("libernt_checks", HERE / "libernt_checks.py")
libernt_checks = importlib.util.module_from_spec(SPEC)
sys.modules.setdefault("libernt_checks", libernt_checks)
SPEC.loader.exec_module(libernt_checks)
cppcheckdata = libernt_checks.cppcheckdata

CPPCHECK = shutil.which("cppcheck")


def run_checks(testcase, source):
    """Analyze a C source snippet and return the (errorId, line) pairs reported."""
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "t.c"
        src.write_text(source)
        subprocess.run(
            [CPPCHECK, "--dump", "--platform=win64", "--quiet", str(src)],
            check=True, capture_output=True)
        reports = []
        original = cppcheckdata.reportError
        cppcheckdata.reportError = lambda location, severity, message, addon, errorId, extra='': \
            reports.append((errorId, location.linenr))
        try:
            data = cppcheckdata.CppcheckData(str(src) + ".dump")
            for cfg in data.configurations:
                libernt_checks.check_dangling_outparam(cfg, "libernt_checks")
                libernt_checks.check_uninit_goto_cleanup(cfg, "libernt_checks")
                libernt_checks.check_loop_iterator_uaf(cfg, "libernt_checks")
        finally:
            cppcheckdata.reportError = original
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


@unittest.skipUnless(CPPCHECK, "cppcheck binary not available")
class AddonControlTests(unittest.TestCase):
    def test_dangling_outparam_positive(self):
        ids = [errorId for errorId, line in run_checks(self, DANGLING_POSITIVE)]
        self.assertIn("danglingOutParam", ids)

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
                capture_output=True, text=True)
            self.assertIn("doubleFree", result.stderr)


if __name__ == "__main__":
    unittest.main()
