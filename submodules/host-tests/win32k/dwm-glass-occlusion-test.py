#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A glass base must leave the lower scene drawable at the old pointer position
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
dwm = args.root / 'base/system/dwm'


def function(file, name):
    source = (dwm / file).read_text()
    match = re.search(r'(?ms)^(?:static )?(?:BOOL|VOID|void)\n' + name + r'\(.*?^}\n', source)
    if not match:
        raise RuntimeError(f'{name} missing in {file}')
    return match.group()


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef int BOOL, LONG;
typedef unsigned int ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG, LUID;
typedef uintptr_t ULONG_PTR;
typedef void VOID, *HANDLE, *PVOID;
typedef struct { LONG left, top, right, bottom; } RECT, RECTL;
typedef struct { LONG x, y; } POINTL;
#define TRUE 1
#define FALSE 0
#define ANYSIZE_ARRAY 1
#define MAXLONG INT32_MAX
#define min(a,b) ((a) < (b) ? (a) : (b))
#define max(a,b) ((a) > (b) ? (a) : (b))
#define ZeroMemory(p,n) memset(p,0,n)
#include <libernt/dwmframe.h>
#include "gpugeometry.h"
#include "gpublurdamage.h"

static struct {
    LONG Width, Height;
    struct { struct { LONG OriginX, OriginY; } Space; } Scene;
} State = {800, 520};

static void InflateRect(RECT *R, LONG X, LONG Y)
{
    R->left -= X;
    R->right += X;
    R->top -= Y;
    R->bottom += Y;
}

static void OffsetRect(RECT *R, LONG X, LONG Y)
{
    R->left += X;
    R->right += X;
    R->top += Y;
    R->bottom += Y;
}

static void SetRect(RECT *R, LONG L, LONG T, LONG Right, LONG B)
{
    *R = (RECT){L, T, Right, B};
}

static BOOL IntersectRect(RECT *R, const RECT *A, const RECT *B)
{
    SetRect(R, max(A->left, B->left), max(A->top, B->top),
            min(A->right, B->right), min(A->bottom, B->bottom));
    return R->left < R->right && R->top < R->bottom;
}
'''

test = r'''
int main(void)
{
    DWM_WIN Window = {0};
    RECT Pointer = {196, 187, 228, 219}, Cover, Overlap;
    int Failures = 0;

    Window.Generation = Window.BaseUpdateId = 1;
    Window.x = 140;
    Window.y = 130;
    Window.cx = Window.ClientWidth = 260;
    Window.cy = Window.ClientHeight = 180;
    Window.CornerRadius = 7;
    Window.BackdropType = DWM_BACKDROP_TRANSIENT;
    Window.BackdropOpacity = 100;
    Window.BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
    for (int Filter = 0; Filter <= 1; ++Filter)
    {
        Window.BackdropGlass = Filter ? DWM_BACKDROP_GLASS(40, 170) : DWM_BACKDROP_GLASS(0, 100);
        if (OpaqueBaseRect(&Window, &Cover) && IntersectRect(&Overlap, &Cover, &Pointer))
        {
            printf("FAIL glass with filter=%d hides the old pointer's background\n", Filter);
            ++Failures;
        }
    }
    Window.BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
    Window.ChromeFlags = DWM_CHROME_DWM_FRAME;
    Window.ClientY = 36;
    Window.ClientHeight -= Window.ClientY;
    if (!OpaqueBaseRect(&Window, &Cover) || Cover.top != Window.y + Window.ClientY ||
        !IntersectRect(&Overlap, &Cover, &Pointer))
    {
        puts("FAIL a glass frame must retain its opaque interior only");
        ++Failures;
    }
    printf("glass occlusion: %d failures\n", Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    work = pathlib.Path(directory)
    (work / 'windows.h').touch()
    source = work / 'test.c'
    source.write_text(fixture + function('framebuttons.c', 'DwmFrameInterior') +
                      function('gpud3d.cpp', 'OpaqueBaseRect') + test)
    subprocess.run([args.cc, '-std=c11', '-I', work, '-I', args.root / 'sdk/include',
                    '-I', dwm, source, '-o', work / 'test'], check=True)
    raise SystemExit(subprocess.run([work / 'test']).returncode)
