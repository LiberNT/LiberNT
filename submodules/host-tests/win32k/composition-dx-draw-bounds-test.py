#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Composition DX damage and frame size tracking use drawn dimensions rather than backing dimensions
# COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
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

source = (pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser/composition.c').read_text()
m = re.search(
    r'(?ms)/\*\s*A publication alone replaces only the client layer;.*?(?=\n    \}\n\n    IntCompositionUnlockDevice)',
    source,
)
if m is None:
    print('FAIL DX damage block not found in IntCompositionDwmGetFrame')
    sys.exit(1)

damage_block = m.group(0)

fixture = r'''
#include <stdio.h>
#include <string.h>

typedef int LONG, BOOL;
typedef unsigned int ULONG;
typedef unsigned char BOOLEAN;
typedef struct { LONG left, top, right, bottom; } RECTL, *PRECTL, RECT;

#define TRUE 1
#define FALSE 0

typedef struct
{
    ULONG Width;
    ULONG Height;
} DX_INFO;

typedef struct
{
    DX_INFO DxInfo;
    ULONG DxDrawWidth;
    ULONG DxDrawHeight;
    ULONG DxFrameWidth;
    ULONG DxFrameHeight;
    LONG DxClientX;
    LONG DxClientY;
    LONG DxFrameClientX;
    LONG DxFrameClientY;
    BOOLEAN FrontScaled;
    LONG FrontCx;
    LONG FrontCy;
    RECTL BaseDirtyRect;
} REDIRECT_DATA;

typedef struct
{
    REDIRECT_DATA Redirect;
} REDIRECT_ENTRY;

typedef struct
{
    RECT rcWindow;
} WND;

static void RECTL_vOffsetRect(RECTL *r, LONG dx, LONG dy)
{
    r->left += dx;
    r->right += dx;
    r->top += dy;
    r->bottom += dy;
}

static void RECTL_bUnionRect(RECTL *dst, const RECTL *a, const RECTL *b)
{
    if (a->right <= a->left || a->bottom <= a->top)
    {
        *dst = *b;
        return;
    }
    if (b->right <= b->left || b->bottom <= b->top)
    {
        *dst = *a;
        return;
    }
    dst->left = a->left < b->left ? a->left : b->left;
    dst->top = a->top < b->top ? a->top : b->top;
    dst->right = a->right > b->right ? a->right : b->right;
    dst->bottom = a->bottom > b->bottom ? a->bottom : b->bottom;
}

static void EvalDamage(
    REDIRECT_ENTRY *e,
    const WND *w,
    RECTL Shown,
    BOOLEAN wasDamaged,
    BOOLEAN DxPending,
    BOOLEAN EntryDamaged,
    BOOLEAN BackingChanged,
    BOOLEAN Held,
    RECTL *outDmg,
    RECTL *outContent)
{
    RECTL rcDmg = {0, 0, 0, 0};
    RECTL rcContent = {0, 0, 0, 0};

''' + damage_block + r'''

    *outDmg = rcDmg;
    *outContent = rcContent;
}

static int Failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL %s\n", msg); ++Failures; } } while (0)
static int RectEq(RECTL r, LONG l, LONG t, LONG ri, LONG b)
{
    return r.left == l && r.top == t && r.right == ri && r.bottom == b;
}

int main(void)
{
    WND w = {{100, 50, 1400, 820}};
    RECTL Shown = {100, 50, 1400, 820};
    RECTL dmg, content;

    /* 1. Cropped DX surface (DxDraw < DxInfo): steady-state content damage must match DxDraw, not DxInfo. */
    {
        REDIRECT_ENTRY e;
        memset(&e, 0, sizeof(e));
        e.Redirect.DxInfo.Width = 1920;
        e.Redirect.DxInfo.Height = 1080;
        e.Redirect.DxDrawWidth = 1280;
        e.Redirect.DxDrawHeight = 720;
        e.Redirect.DxClientX = 8;
        e.Redirect.DxClientY = 32;

        EvalDamage(&e, &w, Shown, TRUE, TRUE, TRUE, FALSE, FALSE, &dmg, &content);
        CHECK(RectEq(dmg, 100, 50, 1400, 820), "initial frame damages full window");
        CHECK(e.Redirect.DxFrameWidth == 1280 && e.Redirect.DxFrameHeight == 720,
              "initial frame records drawn dimensions");

        EvalDamage(&e, &w, Shown, TRUE, TRUE, FALSE, FALSE, FALSE, &dmg, &content);
        CHECK(RectEq(dmg, 0, 0, 0, 0), "unchanged cropped DX layer emits no window damage");
        CHECK(RectEq(content, 108, 82, 108 + 1280, 82 + 720),
              "steady-state cropped DX layer damages only drawn client bounds");

        /* 2. Drawn crop shrinks while backing DxInfo stays constant: must damage window to uncover base pixels. */
        e.Redirect.DxDrawWidth = 800;
        e.Redirect.DxDrawHeight = 600;
        EvalDamage(&e, &w, Shown, TRUE, TRUE, FALSE, FALSE, FALSE, &dmg, &content);
        CHECK(RectEq(dmg, 100, 50, 1400, 820),
              "shrinking drawn dimensions without backing resize forces full window damage");
        CHECK(RectEq(content, 0, 0, 0, 0),
              "shrinking drawn dimensions does not take content-only fast path");
        CHECK(e.Redirect.DxFrameWidth == 800 && e.Redirect.DxFrameHeight == 600,
              "shrunk drawn dimensions update tracked frame size");
    }

    /* 3. Scaled/DPI-virtualized DX surface (DxDraw > DxInfo): steady-state content damage must cover full DxDraw. */
    {
        REDIRECT_ENTRY e;
        memset(&e, 0, sizeof(e));
        e.Redirect.DxInfo.Width = 640;
        e.Redirect.DxInfo.Height = 480;
        e.Redirect.DxDrawWidth = 960;
        e.Redirect.DxDrawHeight = 720;
        e.Redirect.DxClientX = 12;
        e.Redirect.DxClientY = 48;

        EvalDamage(&e, &w, Shown, TRUE, TRUE, TRUE, FALSE, FALSE, &dmg, &content);
        EvalDamage(&e, &w, Shown, TRUE, TRUE, FALSE, FALSE, FALSE, &dmg, &content);
        CHECK(RectEq(dmg, 0, 0, 0, 0), "steady-state scaled DX layer emits no window damage");
        CHECK(RectEq(content, 112, 98, 112 + 960, 98 + 720),
              "steady-state scaled DX layer damages full drawn client bounds");
    }

    /* 4. Zero DxDrawWidth/DxDrawHeight falls back to DxInfo dimensions. */
    {
        REDIRECT_ENTRY e;
        memset(&e, 0, sizeof(e));
        e.Redirect.DxInfo.Width = 640;
        e.Redirect.DxInfo.Height = 480;
        e.Redirect.DxClientX = 4;
        e.Redirect.DxClientY = 24;

        EvalDamage(&e, &w, Shown, TRUE, TRUE, TRUE, FALSE, FALSE, &dmg, &content);
        EvalDamage(&e, &w, Shown, TRUE, TRUE, FALSE, FALSE, FALSE, &dmg, &content);
        CHECK(e.Redirect.DxFrameWidth == 640 && e.Redirect.DxFrameHeight == 480,
              "zero drawn dimensions fall back to DxInfo dimensions");
        CHECK(RectEq(content, 104, 74, 104 + 640, 74 + 480),
              "zero drawn dimensions fall back to DxInfo bounds");
    }

    if (Failures == 0)
        puts("composition dx draw bounds: PASS");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    d = pathlib.Path(tmp)
    c_path = d / 'dx_draw_bounds.c'
    exe = d / 'dx_draw_bounds'
    c_path.write_text(fixture)
    build = subprocess.run([args.cc, '-std=c89', '-fsanitize=address,undefined',
                            '-Wall', '-Wextra', str(c_path), '-o', str(exe)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture build failed')
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.stderr.write(run.stderr)
    sys.exit(run.returncode)
