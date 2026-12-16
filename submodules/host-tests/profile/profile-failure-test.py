# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the section link after a failed first key allocation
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

typedef const wchar_t *LPCWSTR;
typedef wchar_t WCHAR;
typedef int BOOL;
typedef struct key
{
    struct key *next;
    int name_len;
    WCHAR *value, name[8];
} PROFILEKEY;
typedef struct sec
{
    struct sec *next;
    int has_header;
    PROFILEKEY *key;
    WCHAR name[8];
} PROFILESECTION;
static PROFILESECTION allocated;
static void *released;
static int calls;
#define PROFILE_isspaceW(c) 0
#define lstrlenW wcslen
#define lstrcpyW wcscpy
#define wcsnicmp wcsncmp
#define HeapAlloc(h, f, n) (++calls == 1 ? (void *)&allocated : NULL)
#define HeapFree(h, f, p) (released = (p))
""",
            region(
                "dll/win32/kernel32/wine/profile.c",
                "static PROFILEKEY *PROFILE_Find(",
                "/*****",
            ),
            r"""
int main(void)
{
    PROFILESECTION parent = {0}, *head = &parent;
    PROFILEKEY *k = PROFILE_Find(&head, L"new", L"key", 1, 0);
    printf("result=%p allocations=%d tail_is_released=%d\n", (void *)k, calls,
           parent.next == released);
    return k || calls != 2 || released != &allocated || parent.next != NULL;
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
