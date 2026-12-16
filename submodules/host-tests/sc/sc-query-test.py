# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check ownership of service enumeration results on partial and empty replies
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import subprocess
import tempfile
from pathlib import Path

PREFIX = r"""
#include <stdio.h>
#include <stddef.h>
typedef unsigned DWORD;
typedef int BOOL, ENUM_SERVICE_STATUS_PROCESS;
typedef const char *LPCTSTR;
typedef unsigned char *LPBYTE;
typedef void *SC_HANDLE;
enum { ERROR_MORE_DATA = 234 };
enum { Partial, Empty, Success, ProbeFailure, AllocationFailure };
static int mode, closed, released, reported, entry;
#define OpenSCManager(a,b,c) (&entry)
#define CloseServiceHandle(h) (++closed)
#define ReportLastError() (++reported)
#define GetLastError() (mode == ProbeFailure ? 5 : ERROR_MORE_DATA)
#define HeapAlloc(heap, flags, size) (mode == AllocationFailure ? NULL : &entry)
#define HeapFree(heap, flags, data) (++released)
#define EnumServicesStatusEx(h,level,type,state,buf,size,needed,count,resume,group) \
    Enumerate(size, needed, count)

static BOOL Enumerate(DWORD size, DWORD *needed, DWORD *count)
{
    *needed = sizeof(entry);
    *count = size && mode != Empty;
    return size && mode != Partial;
}
"""

MAIN = r"""
int main(void)
{
    int errors = 0;
    for (mode = Partial; mode <= AllocationFailure; ++mode)
    {
        ENUM_SERVICE_STATUS_PROCESS *out = NULL;
        closed = released = reported = 0;
        DWORD count = EnumServices(&out, 0, 0, mode == Partial ? sizeof(entry) : 0, 0, NULL);
        if (count != (mode == Success) || out != (mode == Success ? &entry : NULL) ||
            closed != 1 || released != (mode == Partial || mode == Empty) ||
            reported != (mode != Empty && mode != Success))
        {
            fprintf(stderr, "mode %d: count=%u output=%p closes=%d frees=%d reports=%d\n",
                    mode, count, (void *)out, closed, released, reported);
            ++errors;
        }
    }
    return errors;
}
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", required=True)
    args = parser.parse_args()
    source = (args.root / "base/applications/sc/query.c").read_text()
    start = source.index("static\nDWORD\nEnumServices(")
    end = source.index("static\nBOOL\nParseQueryArguments(", start)
    with tempfile.TemporaryDirectory() as directory:
        test = Path(directory) / "test.c"
        test.write_text(PREFIX + source[start:end] + MAIN)
        binary = test.with_suffix(".exe")
        subprocess.run([args.cc, "-std=c99", str(test), "-o", str(binary)], check=True)
        raise SystemExit(subprocess.run([str(binary)], check=False).returncode)


if __name__ == "__main__":
    main()
