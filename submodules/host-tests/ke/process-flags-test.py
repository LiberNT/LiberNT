# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check previous process flags and checked-kernel assertions
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", required=True)
    args = parser.parse_args()
    source = (args.root / "ntos/ke/procctrl.c").read_text()
    flags = (args.root / "sdk/include/ndk/pstypes.h").read_text()
    start = source.index("BOOLEAN\nNTAPI\nKeSetDisableBoostProcess(")
    end = source.index("\n}", source.index("KeSetCheckStackExtentsProcess(", start))
    bits = re.findall(r"^#define KPSF_(?:AUTO_ALIGNMENT|DISABLE_BOOST|CHECK_STACK_EXTENTS)_BIT +[0-9]+",
                      flags, re.MULTILINE)
    fixture = r"""
#include <stdio.h>
typedef unsigned char BOOLEAN;
typedef struct _ENTRY { struct _ENTRY *Flink; } *PLIST_ENTRY;
typedef struct {
    union {
        struct {
            FIELD AutoAlignment:1, DisableBoost:1, Other:3, CheckStackExtents:1;
        };
        int ProcessFlags;
    };
    struct _ENTRY ThreadListHead;
} KPROCESS, *PKPROCESS;
typedef int KLOCK_QUEUE_HANDLE;
typedef void *PKTHREAD;
static int failures;
#define NTAPI
#define _In_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define ASSERT_PROCESS(p) ((void)(p))
#define ASSERT(x) do { if (!(x)) { puts(#x); ++failures; } } while (0)
#define KiAcquireProcessLockRaiseToSynch(p,l) (*(l) = 0)
#define KiReleaseProcessLock(l) ((void)(l))
#define CONTAINING_RECORD(entry,type,field) (entry)
#define KeSetDisableBoostThread(t,d) ((void)(t))
#define InterlockedOr(p,m) (*(p) |= (m))
#define InterlockedAnd(p,m) (*(p) &= (m))
"""
    checks = r"""
int main(void)
{
    KPROCESS p = {0};
    BOOLEAN (*setters[])(PKPROCESS, BOOLEAN) = {
        KeSetDisableBoostProcess, KeSetAutoAlignmentProcess, KeSetCheckStackExtentsProcess
    };
    int bits[] = {KPSF_DISABLE_BOOST_BIT, KPSF_AUTO_ALIGNMENT_BIT, KPSF_CHECK_STACK_EXTENTS_BIT};
    p.ThreadListHead.Flink = &p.ThreadListHead;
    for (unsigned i = 0; i < sizeof(bits) / sizeof(bits[0]); ++i)
    {
        p.ProcessFlags = 0x4000;
        ASSERT(setters[i](&p, TRUE) == FALSE);
        ASSERT(p.ProcessFlags == (0x4000 | (1 << bits[i])));
        ASSERT(setters[i](&p, TRUE) == TRUE);
        ASSERT(setters[i](&p, FALSE) == TRUE);
        ASSERT(p.ProcessFlags == 0x4000);
        ASSERT(setters[i](&p, FALSE) == FALSE);
    }
    return failures != 0;
}
"""
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "process-flags.c"
        path.write_text(fixture + "\n".join(bits) + "\n" + source[start:end + 2] + checks)
        for field in ("signed", "unsigned"):
            exe = path.with_suffix(".exe")
            subprocess.run([args.cc, "-std=c11", "-Wall", "-Werror", "-DFIELD=" + field,
                            str(path), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
