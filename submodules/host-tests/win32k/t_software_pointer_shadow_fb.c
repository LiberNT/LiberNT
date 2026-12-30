/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Real framebuf shadow surface harness for win32k.software_pointer_shadow_flush
 * COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>
 */

#include <string.h>
#include "subsystems/win/win32k/drivers/displays/framebuf/shadow.c"

#define TEST_W 320
#define TEST_H 200
#define TEST_BPP 32
#define TEST_DELTA (TEST_W * 4)

static PDEV g_FbPdev;
static UCHAR g_ShadowBuf[TEST_H * TEST_DELTA];
static UCHAR g_ScreenBuf[TEST_H * TEST_DELTA];
static ULONG g_SyncCalls;

VOID FbShadowReset(SURFOBJ *pso, UCHAR bg)
{
    memset(&g_FbPdev, 0, sizeof(g_FbPdev));
    memset(g_ShadowBuf, bg, sizeof(g_ShadowBuf));
    memset(g_ScreenBuf, bg, sizeof(g_ScreenBuf));
    g_SyncCalls = 0;

    pso->dhsurf = (DHSURF)&g_FbPdev;
    pso->dhpdev = (DHPDEV)&g_FbPdev;
    pso->sizlBitmap.cx = TEST_W;
    pso->sizlBitmap.cy = TEST_H;

    g_FbPdev.ScreenWidth = TEST_W;
    g_FbPdev.ScreenHeight = TEST_H;
    g_FbPdev.ScreenDelta = TEST_DELTA;
    g_FbPdev.BitsPerPixel = TEST_BPP;
    g_FbPdev.ScreenPtr = g_ScreenBuf;
    g_FbPdev.ShadowPtr = g_ShadowBuf;
    g_FbPdev.psoShadow = pso;
    g_FbPdev.ShadowActive = TRUE;
}

VOID APIENTRY FbShadowSync(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    g_SyncCalls++;
    IntSynchronizeShadowSurface(pso, prcl, fl);
}

VOID FbShadowDirectSync(SURFOBJ *pso, RECTL *prcl, FLONG fl)
{
    IntSynchronizeShadowSurface(pso, prcl, fl);
}

ULONG FbShadowGetSyncCalls(VOID)
{
    return g_SyncCalls;
}

BOOL FbShadowIsBatchActive(VOID)
{
    return g_FbPdev.ShadowBatchActive;
}

VOID FbShadowFillShadow(const RECTL *r, UCHAR val)
{
    LONG y;
    for (y = r->top; y < r->bottom; ++y)
        memset(g_ShadowBuf + y * TEST_DELTA + r->left * 4, val, (size_t)(r->right - r->left) * 4);
}

VOID FbShadowFillScreen(const RECTL *r, UCHAR val)
{
    LONG y;
    for (y = r->top; y < r->bottom; ++y)
        memset(g_ScreenBuf + y * TEST_DELTA + r->left * 4, val, (size_t)(r->right - r->left) * 4);
}

BOOL FbShadowCheckScreen(const RECTL *r, UCHAR expected)
{
    LONG y, x;
    for (y = r->top; y < r->bottom; ++y)
    {
        const UCHAR *Row = g_ScreenBuf + y * TEST_DELTA + r->left * 4;
        for (x = 0; x < (r->right - r->left) * 4; ++x)
        {
            if (Row[x] != expected)
                return FALSE;
        }
    }
    return TRUE;
}
