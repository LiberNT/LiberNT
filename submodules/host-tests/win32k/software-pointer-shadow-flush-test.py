#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Software pointer batch and draw-end updates publish to shadow surfaces without closing an outer shadow batch
# COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>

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

root = pathlib.Path(args.root)
mouse_source = (root / 'subsystems/win/win32k/gdi/eng/mouse.c').read_text()
shadow_source = (root / 'subsystems/win/win32k/drivers/displays/framebuf/shadow.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('software pointer shadow flush: FAIL')
    sys.exit(1)


def extract_function(source, pattern, name):
    m = re.search(pattern, source)
    if m is None:
        fail(f'{name} found')
    return m.group(0)


mouse_funcs = (
    extract_function(
        mouse_source,
        r'(?ms)^BOOL\nNTAPI\nMouseSafetyOnDrawEnd\(.*?^\}\n',
        'MouseSafetyOnDrawEnd',
    )
    + '\n'
    + extract_function(
        mouse_source,
        r'(?ms)^static VOID\nIntSynchronizeMousePointerRects\(.*?^\}\n',
        'IntSynchronizeMousePointerRects',
    )
    + '\n'
    + extract_function(
        mouse_source,
        r'(?ms)^static VOID\nIntBeginMousePointerBatch\(.*?^\}\n',
        'IntBeginMousePointerBatch',
    )
    + '\n'
    + extract_function(
        mouse_source,
        r'(?ms)^static VOID\nIntEndMousePointerBatch\(.*?^\}\n',
        'IntEndMousePointerBatch',
    )
)

shadow_funcs = ''
for fname, prefix in [
    ('IntClipShadowRect', r'static BOOL'),
    ('IntShadowRowBytes', r'static ULONG'),
    ('IntCopyShadowRect', r'static VOID'),
    ('IntUnionShadowRect', r'static VOID'),
    ('IntAccumulateShadowRect', r'static VOID'),
    ('IntQueueShadowRect', r'static VOID'),
    ('IntSubmitShadowRect', r'static VOID'),
    ('IntPromotePendingShadowRect', r'static VOID'),
    ('IntFlushShadowStripe', r'static VOID'),
    ('IntSynchronizeShadowSurface', r'VOID'),
]:
    shadow_funcs += (
        extract_function(
            shadow_source,
            r'(?ms)^' + prefix + r'\n' + fname + r'\(.*?^\}\n',
            fname,
        )
        + '\n'
    )

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef void VOID, *PVOID, *DHPDEV, *DHSURF;
typedef int LONG, BOOL;
typedef unsigned int ULONG, FLONG, *PULONG;
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned long long ULONGLONG;

typedef struct _POINTL { LONG x, y; } POINTL;
typedef struct _SIZEL { LONG cx, cy; } SIZEL;
typedef struct _RECTL { LONG left, top, right, bottom; } RECTL, *PRECTL;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Inout_
#define _Out_
#define UNREFERENCED_PARAMETER(x) ((void)(x))

#define DSS_TIMER_EVENT 0x0001
#define DSS_FLUSH_EVENT 0x0002
#define DSS_RESERVED    0x0004

#define PDEV_HARDWARE_POINTER 0x0001
#define PDEV_SOFTWARE_POINTER 0x0002

#define FRAMEBUF_DEFERRED_FLUSH_BYTES (1024 * 1024)
#define FRAMEBUF_TIMER_FLUSH_BYTES    (1024 * 1024)

#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

static int Failures;
#define ASSERT(e) do { if (!(e)) { printf("FAIL assertion %s\n", #e); Failures++; } } while (0)

typedef struct _SURFOBJ SURFOBJ;
typedef struct _CLIPOBJ CLIPOBJ;

typedef enum _FRAMEBUF_SHADOW_OPERATION {
    FramebufShadowSynchronize = 1,
} FRAMEBUF_SHADOW_OPERATION;

typedef VOID (*PFN_SHADOW_PUBLISH)(SURFOBJ *, const RECTL *, CLIPOBJ *, FRAMEBUF_SHADOW_OPERATION);

typedef struct _FB_PDEV {
    ULONG ScreenWidth;
    ULONG ScreenHeight;
    ULONG ScreenDelta;
    ULONG BitsPerPixel;
    PVOID ScreenPtr;
    PUCHAR ShadowPtr;
    SURFOBJ *psoShadow;
    BOOL ShadowActive;
    BOOL ShadowBatchActive;
    BOOL ShadowBatchValid;
    RECTL ShadowBatchRect;
    BOOL ShadowFlushValid;
    BOOL ShadowFlushStarted;
    RECTL ShadowFlushRect;
    BOOL ShadowPendingValid;
    RECTL ShadowPendingRect;
    PFN_SHADOW_PUBLISH ShadowPublish;
} FB_PDEV, *PPDEV;

struct _SURFOBJ {
    DHSURF dhsurf;
    DHPDEV dhpdev;
    SIZEL sizlBitmap;
};

typedef struct _GDIDEVFUNCS_T {
    VOID (*SynchronizeSurface)(SURFOBJ *pso, RECTL *prcl, FLONG fl);
} GDIDEVFUNCS_T;

static GDIDEVFUNCS_T g_DevFuncs;
#define GDIDEVFUNCS(pso) (g_DevFuncs)

typedef struct _SURFACE {
    SURFOBJ SurfObj;
} SURFACE;

typedef struct _GDIPOINTER {
    RECTL Exclude;
    SURFOBJ *psoSafetyBatch;
    SURFOBJ *psoCursorBatch;
} GDIPOINTER;

typedef struct _PDEVOBJ {
    SURFACE *pSurface;
    GDIPOINTER Pointer;
    ULONG flFlags;
    POINTL ptlOrigion;
    LONG SafetyRemoveCount;
    LONG SafetyRemoveLevel;
    BOOL SafetyWrote;
    VOID (*pfnMovePointer)(SURFOBJ *, LONG, LONG, RECTL *);
} PDEVOBJ, *PPDEVOBJ;

typedef struct _SERVERINFO {
    POINTL ptCursor;
} SERVERINFO;

static SERVERINFO g_ServerInfo;
static SERVERINFO *gpsi = &g_ServerInfo;

static BOOL RECTL_bUnionRect(RECTL *prclDst, const RECTL *prcl1, const RECTL *prcl2)
{
    prclDst->left = min(prcl1->left, prcl2->left);
    prclDst->top = min(prcl1->top, prcl2->top);
    prclDst->right = max(prcl1->right, prcl2->right);
    prclDst->bottom = max(prcl1->bottom, prcl2->bottom);
    return TRUE;
}

#define TEST_W 320
#define TEST_H 200
#define TEST_BPP 32
#define TEST_DELTA (TEST_W * 4)

static UCHAR g_ShadowBuf[TEST_H * TEST_DELTA];
static UCHAR g_ScreenBuf[TEST_H * TEST_DELTA];
static ULONG g_SyncCalls;
static RECTL g_EngMoveRect;
static UCHAR g_EngMovePixel;
static BOOL g_EngMoveWriteShadow;

static VOID FillRectBytes(PUCHAR Buf, const RECTL *r, UCHAR Val)
{
    LONG y;
    for (y = r->top; y < r->bottom; ++y)
    {
        memset(Buf + y * TEST_DELTA + r->left * 4, Val, (size_t)(r->right - r->left) * 4);
    }
}

static BOOL CheckRectBytes(const UCHAR *Buf, const RECTL *r, UCHAR Expected)
{
    LONG y, x;
    for (y = r->top; y < r->bottom; ++y)
    {
        const UCHAR *Row = Buf + y * TEST_DELTA + r->left * 4;
        for (x = 0; x < (r->right - r->left) * 4; ++x)
        {
            if (Row[x] != Expected)
                return FALSE;
        }
    }
    return TRUE;
}

static VOID EngMovePointer(SURFOBJ *pso, LONG x, LONG y, RECTL *prcl)
{
    (void)pso;
    (void)x;
    (void)y;
    if (g_EngMoveWriteShadow)
        FillRectBytes(g_ShadowBuf, &g_EngMoveRect, g_EngMovePixel);
    *prcl = g_EngMoveRect;
}

'''

driver = r'''
static VOID TestSyncSurface(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    g_SyncCalls++;
    IntSynchronizeShadowSurface(pso, prcl, fl);
}

static int Checks;
#define CHECK(e, what) do { ++Checks; if (!(e)) { printf("FAIL %s\n", what); Failures++; } } while (0)

static VOID ResetState(FB_PDEV *fb, PDEVOBJ *pdev, SURFACE *surf, UCHAR bg)
{
    memset(fb, 0, sizeof(*fb));
    memset(pdev, 0, sizeof(*pdev));
    memset(surf, 0, sizeof(*surf));
    memset(g_ShadowBuf, bg, sizeof(g_ShadowBuf));
    memset(g_ScreenBuf, bg, sizeof(g_ScreenBuf));
    g_SyncCalls = 0;
    g_EngMoveWriteShadow = FALSE;

    surf->SurfObj.dhsurf = (DHSURF)fb;
    surf->SurfObj.dhpdev = (DHPDEV)fb;
    surf->SurfObj.sizlBitmap.cx = TEST_W;
    surf->SurfObj.sizlBitmap.cy = TEST_H;

    fb->ScreenWidth = TEST_W;
    fb->ScreenHeight = TEST_H;
    fb->ScreenDelta = TEST_DELTA;
    fb->BitsPerPixel = TEST_BPP;
    fb->ScreenPtr = g_ScreenBuf;
    fb->ShadowPtr = g_ShadowBuf;
    fb->psoShadow = &surf->SurfObj;
    fb->ShadowActive = TRUE;

    g_DevFuncs.SynchronizeSurface = TestSyncSurface;

    pdev->pSurface = surf;
    pdev->flFlags = PDEV_SOFTWARE_POINTER;
    pdev->Pointer.Exclude.left = 0;
    pdev->Pointer.Exclude.top = 0;
    pdev->Pointer.Exclude.right = 16;
    pdev->Pointer.Exclude.bottom = 16;
}

int main(void)
{
    FB_PDEV fb;
    PDEVOBJ pdev;
    SURFACE surf;
    RECTL oldRect, newRect, gapRect, outerRect, drawRect;

    /* 1. Near cursor move: restore old rect and publish new rect without another draw. */
    ResetState(&fb, &pdev, &surf, 0x10);
    oldRect = (RECTL){ 16, 16, 32, 32 };
    newRect = (RECTL){ 24, 20, 40, 36 };
    FillRectBytes(g_ScreenBuf, &oldRect, 0xCC);
    FillRectBytes(g_ShadowBuf, &oldRect, 0xCC);
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    FillRectBytes(g_ShadowBuf, &oldRect, 0x10);
    FillRectBytes(g_ShadowBuf, &newRect, 0xDD);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    CHECK(pdev.Pointer.psoCursorBatch == NULL, "near move clears psoCursorBatch");
    CHECK(CheckRectBytes(g_ScreenBuf, &(RECTL){ 16, 16, 24, 32 }, 0x10),
          "near move restores uncovered old cursor rect on screen");
    CHECK(CheckRectBytes(g_ScreenBuf, &newRect, 0xDD),
          "near move publishes new cursor rect on screen");

    /* 2. Distant cursor move (teleport): restore old, publish new, leave gap rows untouched. */
    ResetState(&fb, &pdev, &surf, 0x10);
    oldRect = (RECTL){ 0, 0, 16, 16 };
    newRect = (RECTL){ 256, 160, 272, 176 };
    gapRect = (RECTL){ 64, 64, 192, 96 };
    FillRectBytes(g_ScreenBuf, &oldRect, 0xAA);
    FillRectBytes(g_ShadowBuf, &oldRect, 0xAA);
    FillRectBytes(g_ShadowBuf, &gapRect, 0x77);
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    FillRectBytes(g_ShadowBuf, &oldRect, 0x10);
    FillRectBytes(g_ShadowBuf, &newRect, 0xBB);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    CHECK(CheckRectBytes(g_ScreenBuf, &oldRect, 0x10),
          "distant move restores old cursor rect on screen");
    CHECK(CheckRectBytes(g_ScreenBuf, &newRect, 0xBB),
          "distant move publishes new cursor rect on screen");
    CHECK(CheckRectBytes(g_ScreenBuf, &gapRect, 0x10),
          "distant move leaves gap rows untouched on screen");

    /* 3. MouseSafetyOnDrawEnd with Wrote=TRUE publishes the redrawn cursor rect. */
    ResetState(&fb, &pdev, &surf, 0x20);
    drawRect = (RECTL){ 64, 40, 80, 56 };
    g_EngMoveRect = drawRect;
    g_EngMovePixel = 0xEE;
    g_EngMoveWriteShadow = TRUE;
    pdev.SafetyRemoveCount = 1;
    pdev.SafetyRemoveLevel = 1;
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    gpsi->ptCursor.x = 64;
    gpsi->ptCursor.y = 40;
    CHECK(MouseSafetyOnDrawEnd(&pdev, TRUE) == TRUE, "draw-end returns TRUE");
    CHECK(pdev.Pointer.psoSafetyBatch == NULL, "draw-end clears psoSafetyBatch");
    CHECK(CheckRectBytes(g_ScreenBuf, &drawRect, 0xEE),
          "draw-end publishes redrawn cursor rect on screen");

    /* 4. MouseSafetyOnDrawEnd with Wrote=FALSE (read-only path) does not flush. */
    ResetState(&fb, &pdev, &surf, 0x20);
    g_EngMoveRect = drawRect;
    g_EngMovePixel = 0xEE;
    g_EngMoveWriteShadow = TRUE;
    pdev.SafetyRemoveCount = 1;
    pdev.SafetyRemoveLevel = 1;
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    CHECK(MouseSafetyOnDrawEnd(&pdev, FALSE) == TRUE, "read-only draw-end returns TRUE");
    CHECK(g_SyncCalls == 0, "read-only draw-end does not call SynchronizeSurface");
    CHECK(CheckRectBytes(g_ScreenBuf, &drawRect, 0x20),
          "read-only draw-end leaves screen unchanged");

    /* 5. Outer shadow batch active during IntEndMousePointerBatch stays open until outer flush. */
    ResetState(&fb, &pdev, &surf, 0x30);
    outerRect = (RECTL){ 0, 100, 32, 116 };
    oldRect = (RECTL){ 16, 16, 32, 32 };
    newRect = (RECTL){ 32, 16, 48, 32 };
    FillRectBytes(g_ShadowBuf, &outerRect, 0x44);
    IntSynchronizeShadowSurface(&surf.SurfObj, &outerRect, DSS_RESERVED);
    CHECK(fb.ShadowBatchActive == TRUE, "outer shadow batch is active");
    FillRectBytes(g_ShadowBuf, &newRect, 0x55);
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    CHECK(fb.ShadowBatchActive == TRUE,
          "cursor batch end does not close an active outer shadow batch");
    CHECK(CheckRectBytes(g_ScreenBuf, &newRect, 0x30),
          "screen waits for outer shadow batch to finish");
    IntSynchronizeShadowSurface(&surf.SurfObj, NULL, DSS_RESERVED | DSS_FLUSH_EVENT);
    CHECK(fb.ShadowBatchActive == FALSE, "outer shadow batch closes on its own flush");
    CHECK(CheckRectBytes(g_ScreenBuf, &outerRect, 0x44) &&
          CheckRectBytes(g_ScreenBuf, &newRect, 0x55),
          "outer shadow batch flush publishes both outer and cursor rects");

    /* 6. Outer shadow batch active during MouseSafetyOnDrawEnd stays open until outer flush. */
    ResetState(&fb, &pdev, &surf, 0x30);
    IntSynchronizeShadowSurface(&surf.SurfObj, &outerRect, DSS_RESERVED);
    FillRectBytes(g_ShadowBuf, &outerRect, 0x66);
    g_EngMoveRect = drawRect;
    g_EngMovePixel = 0x88;
    g_EngMoveWriteShadow = TRUE;
    pdev.SafetyRemoveCount = 1;
    pdev.SafetyRemoveLevel = 1;
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    MouseSafetyOnDrawEnd(&pdev, TRUE);
    CHECK(fb.ShadowBatchActive == TRUE,
          "draw-end does not close an active outer shadow batch");
    IntSynchronizeShadowSurface(&surf.SurfObj, NULL, DSS_RESERVED | DSS_FLUSH_EVENT);
    CHECK(fb.ShadowBatchActive == FALSE, "outer shadow batch closes after draw-end");
    CHECK(CheckRectBytes(g_ScreenBuf, &drawRect, 0x88),
          "outer shadow batch flush publishes draw-end cursor rect");

    /* 7. Cursor batch inside safety batch defers flushing to MouseSafetyOnDrawEnd. */
    ResetState(&fb, &pdev, &surf, 0x10);
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    CHECK(pdev.Pointer.psoCursorBatch == NULL, "nested cursor batch clears psoCursorBatch");
    CHECK(g_SyncCalls == 0, "nested cursor batch defers SynchronizeSurface to safety batch");

    printf("software pointer shadow flush: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test'
    c.write_text(fixture + shadow_funcs + mouse_funcs + driver)
    build = subprocess.run(
        [args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function',
         '-fsanitize=address,undefined', '-o', str(exe), str(c)],
        capture_output=True, text=True,
    )
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        fail('the extracted code compiled')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout + run.stderr)
    if run.returncode != 0:
        print('software pointer shadow flush: FAIL')
        sys.exit(1)

print('software pointer shadow flush: PASS')
