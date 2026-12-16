# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check driver path ownership across service creation failure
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
typedef size_t SIZE_T;
typedef wchar_t WCHAR;
typedef struct
{
    unsigned Length;
    WCHAR *Buffer;
} UNICODE_STRING;
static WCHAR storage[128];
static int released;
#define DPRINT(...)
#define ASSERT(s) ((void)0)
#define NO_ERROR 0
#define ERROR_SUCCESS 0
#define SERVICE_BOOT_START 0
#define ERROR_INVALID_PARAMETER 87
#define ERROR_NOT_ENOUGH_MEMORY 8
#define RtlDosPathNameToNtPathName_U(a, b, c, d)                                                   \
    (*(b) = (UNICODE_STRING){sizeof(L"test"), L"test"}, 1)
#define RtlFreeUnicodeString(a) ((void)0)
#define ScmConvertToBootPathName(a, b) ERROR_INVALID_PARAMETER
#define HeapFree(h, f, p) (released += ((p) == storage))
#define HeapAlloc(h, f, n) storage
#define _wcsnicmp wcsncmp
""",
            region(
                "base/system/services/rpcserver.c",
                "DWORD\nScmCanonDriverImagePath(",
                "/* Recursively search",
            ),
            r"""
int main(void)
{
    DWORD dwStartType = SERVICE_BOOT_START, dwError;
    WCHAR *lpImagePath = NULL, *lpBinaryPathName = L"C:\\test";
""",
            region(
                "base/system/services/rpcserver.c",
                "        dwError = ScmCanonDriverImagePath(dwStartType,",
                "\n    }",
            ),
            r"""
done:
""",
            region(
                "base/system/services/rpcserver.c",
                "    if (lpImagePath != NULL)",
                '    DPRINT("RCreateServiceW()',
                "dwError = ScmCanonDriverImagePath(dwStartType,",
            ),
            r"""
    printf("error=%u releases=%d\n", dwError, released);
    return dwError != ERROR_INVALID_PARAMETER || released != 1;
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
