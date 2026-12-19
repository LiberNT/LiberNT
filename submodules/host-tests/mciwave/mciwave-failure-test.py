# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check temporary recording file cleanup after creation failures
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

typedef int DWORD, HMMIO;
typedef wchar_t WCHAR, *LPWSTR;
typedef struct
{
    HMMIO hFile;
    int fTmpFile;
    LPWSTR lpFileName;
} WINE_MCIWAVE;
enum
{
    MAX_PATH = 260,
    MMSYSERR_NOERROR = 0,
    MCIERR_FILE_NOT_FOUND = 1,
    MCIERR_OUT_OF_MEMORY = 2
};
static WCHAR storage[260];
static int mode, releases;
#define GetTempPathW(a, b) 1
#define GetTempFileNameW(a, b, c, d) (mode)
#define mmioOpenW(a, b, c) 0
#define mmioClose(a, b) ((void)0)
#define DeleteFileW(a) ((void)0)
#define WARN(...)
#define TRACE(...)
static int alloc_fails;
#define calloc(a, b) (alloc_fails ? NULL : (void *)storage)
#define free(p)                                                                                    \
    do                                                                                             \
    {                                                                                              \
        if ((p) == storage)                                                                        \
            ++releases;                                                                            \
    } while (0)
""",
            region(
                "dll/win32/mciwave/mciwave.c",
                "static DWORD create_tmp_file(",
                "static LRESULT WAVE_mciOpenFile",
            ),
            r"""
int main(void)
{
    int failures = 0;
    {
        WINE_MCIWAVE state = {0};
        releases = 0;
        alloc_fails = 1;
        int status = create_tmp_file(&state.hFile, &state.lpFileName);
        WAVE_mciCloseFile(&state);
        printf("alloc-fail status=%d releases=%d name=%p\n", status, releases,
               (void *)state.lpFileName);
        failures += status != MCIERR_OUT_OF_MEMORY || releases != 0 || state.lpFileName != NULL;
        alloc_fails = 0;
    }
    for (mode = 0; mode < 2; ++mode)
    {
        WINE_MCIWAVE state = {0};
        releases = 0;
        storage[0] = 'a';
        int status = create_tmp_file(&state.hFile, &state.lpFileName);
        int stale = state.lpFileName != NULL;
        WAVE_mciCloseFile(&state);
        WAVE_mciCloseFile(&state);
        printf("mode=%d status=%d releases=%d\n", mode, status, releases);
        failures += status != MCIERR_FILE_NOT_FOUND || stale || releases != 1 || state.lpFileName != NULL;
    }
    return failures;
}
""",
        ]
    )
    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "test.exe"
        subprocess.run(
            [args.cc, "-x", "c", "-std=c11", "-Werror", "-D__LIBERNT__", "-o", binary, "-"],
            input=code,
            text=True,
            check=True,
        )
        raise SystemExit(subprocess.run([binary], check=False).returncode)


if __name__ == "__main__":
    main()
