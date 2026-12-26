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
static int calls, repeats, n, fail_at;
static void *seen[16];
static void *allocate(size_t size)
{
    ++calls;
    if (fail_at && calls == fail_at) return NULL;
    return calloc(1, size);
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
static PointF src_points[1];
static char src_types[1];

static void reset_shim(void)
{
    calls = repeats = n = 0;
    for (int i = 0; i < 16; i++) seen[i] = NULL;
}

static int scenario_fail(int use_end, int at)
{
    GpCustomLineCap cap = {0};
    GpPen pen = {0}, *clone = NULL;
    int result;
    cap.pathdata.Count = 1;
    cap.pathdata.Points = src_points;
    cap.pathdata.Types = src_types;
    if (use_end)
        pen.customend = &cap;
    else
        pen.customstart = &cap;
    reset_shim();
    fail_at = at;
    result = GdipClonePen(&pen, &clone);
    printf("fail pos=%d at=%d result=%d repeats=%d released=%d calls=%d\n",
           use_end, at, result, repeats, n, calls);
    for (int i = 0; i < n; i++)
        free(seen[i]);
    return result != OutOfMemory || repeats != 0 || n != calls - 1 || clone != NULL;
}

static int scenario_success(void)
{
    GpCustomLineCap cap = {0};
    GpPen pen = {0}, *clone = NULL;
    int result, independent;
    cap.pathdata.Count = 1;
    cap.pathdata.Points = src_points;
    cap.pathdata.Types = src_types;
    pen.customstart = &cap;
    pen.customend = &cap;
    reset_shim();
    fail_at = 0;
    result = GdipClonePen(&pen, &clone);
    independent = clone != NULL && clone->customstart != &cap && clone->customend != &cap &&
                  clone->customstart->pathdata.Points != src_points &&
                  clone->customstart != clone->customend;
    printf("success result=%d independent=%d\n", result, independent);
    if (result != Ok || !independent)
        return 1;
    if (clone)
    {
        GdipDeletePen(clone);
        printf("teardown repeats=%d released=%d calls=%d\n", repeats, n, calls);
    }
    for (int i = 0; i < n; i++)
        free(seen[i]);
    return repeats != 0 || n != calls;
}

int main(void)
{
    int failures = 0;
    for (int pos = 0; pos < 2; pos++)
        for (int at = 3; at <= 4; at++)
            failures += scenario_fail(pos, at);
    failures += scenario_success();
    printf("scenarios_failed=%d\n", failures);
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
