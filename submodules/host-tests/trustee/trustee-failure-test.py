# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check owner cleanup after failed trustee name conversion
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()

    def region(path, start, end, after=""):
        source = (args.root / path).read_text()
        begin = source.index(start, source.index(after))
        return source[begin : source.index(end, begin)] + "\n"

    code = "".join(
        [
            r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define TRUE 1
#define FALSE 0

typedef unsigned DWORD;
typedef int TRUSTEE_FORM, INT;
typedef wchar_t WCHAR, *PWSTR;
typedef char *PSTR;
typedef void *PVOID;
typedef struct
{
    PWSTR ptstrName;
} TRUSTEE_W, *PTRUSTEE_W;
typedef struct
{
    PSTR ptstrName;
} TRUSTEE_A, *PTRUSTEE_A;
#define IN
#define OUT
#define VOID void
#define ERROR_SUCCESS 0
#define ERROR_NOT_ENOUGH_MEMORY 8
#define TRUSTEE_IS_NAME 1
#define GetTrusteeFormA(a) TRUSTEE_IS_NAME
#define GetTrusteeNameA(a) ((a)->ptstrName)
#define RtlAllocateHeap(a, b, c) storage
#define RtlFreeHeap(a, b, c) (released += ((c) == storage))
#define RtlCopyMemory(a, b, c) ((void)0)
#define MultiByteToWideChar(...) 0
#define GetLastError() 1113
static TRUSTEE_W storage[16];
static int released;
""",
            region(
                "dll/win32/advapi32/sec/ac.c",
                "DWORD\nInternalTrusteeAToW(",
                "        case TRUSTEE_IS_OBJECTS_AND_NAME:",
            ),
            region(
                "dll/win32/advapi32/sec/ac.c",
                "        default:\n        {\nNothingToConvert:",
                "DWORD\nInternalExplicitAccessAToW",
            ),
            r"""
int main(void)
{
    DWORD Error;
    TRUSTEE_A owner = {"test"}, *pOwner = &owner;
    PTRUSTEE_W OwnerW = NULL;
""",
            region(
                "dll/win32/advapi32/sec/sec.c",
                "    if (pOwner != NULL)",
                "    if (pGroup != NULL)",
                "BuildSecurityDescriptorA(",
            ),
            r"""
Cleanup:
""",
            region(
                "dll/win32/advapi32/sec/sec.c",
                "    if (pOwner != NULL && OwnerW != NULL)",
                "    return Error;",
                "BuildSecurityDescriptorA(",
            ),
            r"""
    printf("error=%u releases=%d\n", Error, released);
    return Error != 1113 || released != 1;
}
""",
        ]
    )
    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "test.exe"
        subprocess.run(
            [args.cc, "-x", "c", "-std=c11", "-Werror", "-o", binary, "-"],
            input=code,
            text=True,
            check=True,
        )
        raise SystemExit(subprocess.run([binary], check=False).returncode)


if __name__ == "__main__":
    main()
