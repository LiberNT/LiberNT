#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Damage part collection honors 16-slot repair capacity without overflow or losing full-screen fallback
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

dwm_source = (pathlib.Path(args.root) / 'base/system/dwm/dwm.c').read_text()

union_match = re.search(
    r'^static void\nDwmUnionDamage\([^;{]*?\)\n\{.*?^\}\n',
    dwm_source,
    re.M | re.S,
)
if not union_match:
    raise RuntimeError('DwmUnionDamage not found in base/system/dwm/dwm.c')

damage_match = re.search(
    r'^            LONG pl, pt, pr, pb;\n.*?^            for \(i = 0; i < hdr->Count; \+\+i\)\n',
    dwm_source,
    re.M | re.S,
)
if not damage_match:
    raise RuntimeError('damage collection block not found in base/system/dwm/dwm.c')

damage_block = damage_match.group(0).rsplit('\n            for (i = 0; i < hdr->Count; ++i)\n', 1)[0]

fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, LONG;
typedef long long LONGLONG;
typedef unsigned int ULONG, UINT;
typedef unsigned long long ULONGLONG;
typedef void *HWND;

#define TRUE 1
#define FALSE 0
#define DWM_MAX_WINDOWS 128
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct {
    BOOL FullDamage;
    LONG DmgL, DmgT, DmgR, DmgB;
    LONG ContentL, ContentT, ContentR, ContentB;
    ULONG Count;
} DWM_FRAME_HEADER;
typedef struct {
    ULONG DCompTargetFlags;
    HWND WindowHandle;
    LONG x, y, cx, cy;
    ULONG SurfaceId;
    ULONGLONG DxGlobalShare;
    ULONGLONG DxUpdateId;
    LONG DxClientX, DxClientY;
    ULONG DxWidth, DxHeight;
    ULONG DxDrawWidth, DxDrawHeight;
} DWM_WIN;
typedef struct {
    BOOL Composed;
    RECT Drawn;
    RECT Rect;
} DWM_POINTER;

static LONG g_W = 1280, g_H = 800;
static LONG g_originX = 0, g_originY = 0;
static LONG g_shadowMarginLeft = 0, g_shadowMarginTop = 0;
static LONG g_shadowMarginRight = 0, g_shadowMarginBottom = 0;
static DWM_POINTER g_pointer;

static BOOL SetRect(RECT *Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

static BOOL UnionRect(RECT *Dest, const RECT *Src1, const RECT *Src2)
{
    BOOL Empty1 = Src1->left >= Src1->right || Src1->top >= Src1->bottom;
    BOOL Empty2 = Src2->left >= Src2->right || Src2->top >= Src2->bottom;
    if (Empty1 && Empty2)
    {
        SetRect(Dest, 0, 0, 0, 0);
        return FALSE;
    }
    if (Empty1)
    {
        *Dest = *Src2;
        return TRUE;
    }
    if (Empty2)
    {
        *Dest = *Src1;
        return TRUE;
    }
    Dest->left = min(Src1->left, Src2->left);
    Dest->top = min(Src1->top, Src2->top);
    Dest->right = max(Src1->right, Src2->right);
    Dest->bottom = max(Src1->bottom, Src2->bottom);
    return TRUE;
}

static BOOL DwmVisualTreeHasWindow(HWND Window)
{
    (void)Window;
    return FALSE;
}
'''

runner_head = r'''
static void CollectDamage(const DWM_FRAME_HEADER *hdr, const DWM_WIN *wins,
                          BOOL forceFull, BOOL pointerChanged, ULONG screenRead,
                          BOOL dcompChanged, BOOL dcompAnimating,
                          RECT *OutParts, ULONG OutCapacity, ULONG *OutCount, RECT *OutBounds)
{
    ULONG i;
'''

runner_tail = r'''
    assert(damagePartCount <= ARRAYSIZE(damageParts));
    if (!refreshBackdrop && damagePartCount != 0)
    {
        ULONG CopyCount = min(damagePartCount, OutCapacity);
        memcpy(OutParts, damageParts, CopyCount * sizeof(damageParts[0]));
        *OutCount = damagePartCount;
    }
    else
    {
        SetRect(&OutParts[0], pl, pt, pr, pb);
        *OutCount = 1;
    }
    SetRect(OutBounds, pl, pt, pr, pb);
    (void)refreshBackdrop;
}

static int Failures;
static ULONG NextSurfaceId = 100;

static BOOL RectEqual(const RECT *A, LONG L, LONG T, LONG R, LONG B)
{
    return A->left == L && A->top == T && A->right == R && A->bottom == B;
}

static void TestDxSplitCount(ULONG WindowCount, BOOL WithWindowAndPointer, ULONG ExpectedCount)
{
    DWM_FRAME_HEADER Header;
    DWM_WIN Wins[DWM_MAX_WINDOWS];
    RECT OutParts[32];
    RECT OutBounds;
    ULONG OutCount = 0;
    ULONG Index;

    memset(&Header, 0, sizeof(Header));
    memset(Wins, 0, sizeof(Wins));
    memset(&g_pointer, 0, sizeof(g_pointer));

    Header.Count = WindowCount;
    Header.ContentL = g_W;
    Header.ContentT = g_H;
    Header.ContentR = 0;
    Header.ContentB = 0;
    for (Index = 0; Index < WindowCount; ++Index)
    {
        LONG X = 20 + (LONG)(Index % 6) * 200;
        LONG Y = 20 + (LONG)(Index / 6) * 200;
        Wins[Index].SurfaceId = NextSurfaceId++;
        Wins[Index].DxGlobalShare = 1;
        Wins[Index].DxUpdateId = 1;
        Wins[Index].x = X;
        Wins[Index].y = Y;
        Wins[Index].cx = 40;
        Wins[Index].cy = 40;
        Wins[Index].DxWidth = 40;
        Wins[Index].DxHeight = 40;
        Header.ContentL = min(Header.ContentL, X);
        Header.ContentT = min(Header.ContentT, Y);
        Header.ContentR = max(Header.ContentR, X + 40);
        Header.ContentB = max(Header.ContentB, Y + 40);
    }
    if (WithWindowAndPointer)
    {
        Header.DmgL = 10;
        Header.DmgT = 700;
        Header.DmgR = 80;
        Header.DmgB = 740;
        g_pointer.Composed = TRUE;
        SetRect(&g_pointer.Drawn, 1200, 10, 1232, 42);
        SetRect(&g_pointer.Rect, 1204, 14, 1236, 46);
    }
    CollectDamage(&Header, Wins, FALSE, WithWindowAndPointer, 0, FALSE, FALSE,
                  OutParts, ARRAYSIZE(OutParts), &OutCount, &OutBounds);
    if (OutCount != ExpectedCount)
    {
        printf("FAIL dx_split(%u, wp=%d): got %u parts, expected %u\n",
               WindowCount, WithWindowAndPointer, OutCount, ExpectedCount);
        Failures++;
    }
}

static void TestDCompBoundsAndFallback(void)
{
    ULONG DCompCount;

    for (DCompCount = 0; DCompCount <= 18; ++DCompCount)
    {
        DWM_FRAME_HEADER Header;
        DWM_WIN Wins[DWM_MAX_WINDOWS];
        RECT OutParts[32];
        RECT OutBounds;
        ULONG OutCount = 0;
        ULONG Index;

        memset(&Header, 0, sizeof(Header));
        memset(Wins, 0, sizeof(Wins));
        memset(&g_pointer, 0, sizeof(g_pointer));

        Header.Count = DCompCount + 1;
        for (Index = 0; Index < DCompCount; ++Index)
        {
            Wins[Index].DCompTargetFlags = 1;
            Wins[Index].x = 10 + (LONG)(Index % 6) * 180;
            Wins[Index].y = 10 + (LONG)(Index / 6) * 180;
            Wins[Index].cx = 40;
            Wins[Index].cy = 40;
        }
        Wins[DCompCount].SurfaceId = NextSurfaceId++;
        Wins[DCompCount].DxGlobalShare = 1;
        Wins[DCompCount].DxUpdateId = 1;
        Wins[DCompCount].x = 900;
        Wins[DCompCount].y = 600;
        Wins[DCompCount].cx = 40;
        Wins[DCompCount].cy = 40;
        Wins[DCompCount].DxWidth = 40;
        Wins[DCompCount].DxHeight = 40;

        Header.DmgL = 10;
        Header.DmgT = 700;
        Header.DmgR = 60;
        Header.DmgB = 740;
        Header.ContentL = 900;
        Header.ContentT = 600;
        Header.ContentR = 940;
        Header.ContentB = 640;

        g_pointer.Composed = TRUE;
        SetRect(&g_pointer.Drawn, 1200, 10, 1232, 42);
        SetRect(&g_pointer.Rect, 1204, 14, 1236, 46);

        CollectDamage(&Header, Wins, FALSE, TRUE, 0, TRUE, FALSE,
                      OutParts, ARRAYSIZE(OutParts), &OutCount, &OutBounds);

        if (DCompCount == 0 || DCompCount > 12)
        {
            if (OutCount != 1 || !RectEqual(&OutParts[0], 0, 0, g_W, g_H))
            {
                printf("FAIL dcomp_fallback(%u): got %u parts (first %d,%d-%d,%d), expected full screen 0,0-%d,%d\n",
                       DCompCount, OutCount,
                       OutParts[0].left, OutParts[0].top, OutParts[0].right, OutParts[0].bottom,
                       g_W, g_H);
                Failures++;
            }
        }
        else
        {
            ULONG Expected = DCompCount + 4;
            if (OutCount != Expected)
            {
                printf("FAIL dcomp_parts(%u): got %u parts, expected %u\n",
                       DCompCount, OutCount, Expected);
                Failures++;
            }
        }
    }
}

static void TestDirectUnionOverflow(void)
{
    LONG Left = g_W, Top = g_H, Right = 0, Bottom = 0;
    RECT Parts[3];
    ULONG Count = 0;
    BOOL Overflow = FALSE;

    DwmUnionDamage(&Left, &Top, &Right, &Bottom, Parts, &Count, ARRAYSIZE(Parts), &Overflow, 10, 20, 30, 40);
    DwmUnionDamage(&Left, &Top, &Right, &Bottom, Parts, &Count, ARRAYSIZE(Parts), &Overflow, 100, 110, 120, 130);
    DwmUnionDamage(&Left, &Top, &Right, &Bottom, Parts, &Count, ARRAYSIZE(Parts), &Overflow, 200, 210, 220, 230);
    if (Count != 3 || Overflow)
    {
        printf("FAIL direct_union(3): count=%u overflow=%d\n", Count, Overflow);
        Failures++;
    }
    DwmUnionDamage(&Left, &Top, &Right, &Bottom, Parts, &Count, ARRAYSIZE(Parts), &Overflow, 300, 310, 350, 360);
    DwmUnionDamage(&Left, &Top, &Right, &Bottom, Parts, &Count, ARRAYSIZE(Parts), &Overflow, 5, 10, 400, 450);
    if (Count != 0 || !Overflow || Left != 5 || Top != 10 || Right != 400 || Bottom != 450)
    {
        printf("FAIL direct_union(overflow): count=%u overflow=%d bounds=%d,%d-%d,%d\n",
               Count, Overflow, Left, Top, Right, Bottom);
        Failures++;
    }
}

int main(void)
{
    TestDxSplitCount(10, FALSE, 10);
    TestDxSplitCount(12, TRUE, 15);
    TestDxSplitCount(13, FALSE, 1);
    TestDCompBoundsAndFallback();
    TestDirectUnionOverflow();

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''


def sanitizers(work):
    flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    probe = pathlib.Path(work) / 'probe.c'
    probe.write_text('int main(void) { return 0; }\n')
    built = subprocess.run([args.cc, *flags, str(probe), '-o', str(probe.with_suffix(''))], capture_output=True)
    return flags if built.returncode == 0 else []


with tempfile.TemporaryDirectory() as work:
    unit = pathlib.Path(work) / 'damage-parts.c'
    program = pathlib.Path(work) / 'damage-parts'
    unit.write_text(fixture + union_match.group(0) + runner_head + damage_block + runner_tail)
    subprocess.run(
        [args.cc, '-std=gnu11', '-Wall', '-Werror', '-g', '-O1', *sanitizers(work), str(unit), '-o', str(program)],
        check=True,
    )
    sys.exit(subprocess.run([str(program)]).returncode)
