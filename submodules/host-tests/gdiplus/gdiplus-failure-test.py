# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check pen cleanup after a failed custom cap clone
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

typedef float REAL;
typedef int PointF, GpStatus;
enum
{
    Ok,
    OutOfMemory,
    InvalidParameter,
    CustomLineCapTypeDefault = 0
};
typedef struct
{
    int type;
    struct
    {
        int Count;
        PointF *Points;
        char *Types;
    } pathdata;
} GpCustomLineCap, GpAdjustableArrowCap;
typedef struct
{
    GpCustomLineCap *customstart, *customend;
    void *brush, *dashes, *compound_array;
    int numdashes, compound_array_size;
} GpPen;
#define WINGDIPAPI
#define TRACE(...)
#define GdipCloneBrush(a, b) Ok
#define GdipDeleteBrush(a) ((void)0)
static int calls, repeats, n;
static void *seen[8];
static void *allocate(size_t size)
{
    return ++calls == 3 ? NULL : calloc(1, size);
}
static void release(void *p)
{
    if (!p)
        return;
    for (int i = 0; i < n; i++)
        if (p == seen[i])
        {
            repeats++;
            return;
        }
    seen[n++] = p;
}
#define malloc allocate
#define free release
""",
            region(
                "dll/win32/gdiplus/customlinecap.c",
                "GpStatus WINGDIPAPI GdipCloneCustomLineCap(",
                "static GpStatus init_custom_linecap",
            ),
            region(
                "dll/win32/gdiplus/customlinecap.c",
                "GpStatus WINGDIPAPI GdipDeleteCustomLineCap(",
                "GpStatus WINGDIPAPI GdipGetCustomLineCapStrokeJoin(",
            ),
            region(
                "dll/win32/gdiplus/pen.c",
                "GpStatus WINGDIPAPI GdipDeletePen(",
                "GpStatus WINGDIPAPI GdipGetPenBrushFill(",
            ),
            region(
                "dll/win32/gdiplus/pen.c",
                "GpStatus WINGDIPAPI GdipClonePen(",
                "GpStatus WINGDIPAPI GdipCreatePen1(",
            ),
            r"""
#undef free
int main(void)
{
    GpCustomLineCap cap = {0};
    cap.pathdata.Count = 1;
    GpPen pen = {.customstart = &cap}, *clone = NULL;
    int result = GdipClonePen(&pen, &clone);
    printf("result=%d repeated_releases=%d\n", result, repeats);
    for (int i = 0; i < n; i++)
        free(seen[i]);
    return result != OutOfMemory || repeats != 0 || n != calls - 1 || clone != NULL;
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
