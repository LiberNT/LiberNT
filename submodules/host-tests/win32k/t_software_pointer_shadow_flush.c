/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Software pointer batch and draw-end updates publish to shadow surfaces without closing an outer shadow batch
 * COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>
 */

#include <win32k.h>
#include "subsystems/win/win32k/gdi/eng/mouse.c"
#include <hostrt.h>

extern VOID FbShadowReset(SURFOBJ *pso, UCHAR bg);
extern VOID APIENTRY FbShadowSync(SURFOBJ *pso, RECTL *prcl, FLONG fl);
extern VOID FbShadowDirectSync(SURFOBJ *pso, RECTL *prcl, FLONG fl);
extern ULONG FbShadowGetSyncCalls(VOID);
extern BOOL FbShadowIsBatchActive(VOID);
extern VOID FbShadowFillShadow(const RECTL *r, UCHAR val);
extern VOID FbShadowFillScreen(const RECTL *r, UCHAR val);
extern BOOL FbShadowCheckScreen(const RECTL *r, UCHAR expected);

static SERVERINFO g_ServerInfo;
PSERVERINFO gpsi = &g_ServerInfo;
UCHAR gajBitsPerFormat[11] = { 0, 1, 4, 8, 16, 24, 32, 4, 8, 0, 0 };
EXLATEOBJ gexloTrivial;
PALETTE gpalRGB;
PPALETTE gppalMono;

static RECTL g_EngMoveRect;
static UCHAR g_EngMovePixel;
static BOOL g_EngMoveWriteShadow;

BOOL
FASTCALL
RECTL_bUnionRect(
    _Out_ RECTL *prclDst,
    _In_ const RECTL *prcl1,
    _In_ const RECTL *prcl2)
{
    prclDst->left = min(prcl1->left, prcl2->left);
    prclDst->top = min(prcl1->top, prcl2->top);
    prclDst->right = max(prcl1->right, prcl2->right);
    prclDst->bottom = max(prcl1->bottom, prcl2->bottom);
    return TRUE;
}

static VOID APIENTRY TestMovePointer(SURFOBJ *pso, LONG x, LONG y, RECTL *prcl)
{
    (void)pso;
    (void)x;
    (void)y;
    if (g_EngMoveWriteShadow)
        FbShadowFillShadow(&g_EngMoveRect, g_EngMovePixel);
    if (prcl)
        *prcl = g_EngMoveRect;
}

static VOID ResetState(PDEVOBJ *pdev, SURFACE *surf, UCHAR bg)
{
    memset(pdev, 0, sizeof(*pdev));
    memset(surf, 0, sizeof(*surf));
    g_EngMoveWriteShadow = FALSE;

    FbShadowReset(&surf->SurfObj, bg);
    surf->SurfObj.hdev = (HDEV)pdev;

    pdev->DriverFunctions.SynchronizeSurface = FbShadowSync;
    pdev->pfnMovePointer = TestMovePointer;
    pdev->pSurface = surf;
    pdev->flFlags = PDEV_HARDWARE_POINTER | PDEV_SOFTWARE_POINTER;
    pdev->Pointer.Exclude.left = 0;
    pdev->Pointer.Exclude.top = 0;
    pdev->Pointer.Exclude.right = 16;
    pdev->Pointer.Exclude.bottom = 16;
}

int main(void)
{
    PDEVOBJ pdev;
    SURFACE surf;
    RECTL oldRect, newRect, gapRect, outerRect, drawRect;

    /* 1. Near cursor move: restore old rect and publish new rect without another draw. */
    ResetState(&pdev, &surf, 0x10);
    oldRect = (RECTL){ 16, 16, 32, 32 };
    newRect = (RECTL){ 24, 20, 40, 36 };
    FbShadowFillScreen(&oldRect, 0xCC);
    FbShadowFillShadow(&oldRect, 0xCC);
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    FbShadowFillShadow(&oldRect, 0x10);
    FbShadowFillShadow(&newRect, 0xDD);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    HOST_CHECK_MSG(pdev.Pointer.psoCursorBatch == NULL, "near move clears psoCursorBatch");
    HOST_CHECK_MSG(FbShadowCheckScreen(&(RECTL){ 16, 16, 24, 32 }, 0x10),
                   "near move restores uncovered old cursor rect on screen");
    HOST_CHECK_MSG(FbShadowCheckScreen(&newRect, 0xDD),
                   "near move publishes new cursor rect on screen");

    /* 2. Distant cursor move (teleport): restore old, publish new, leave gap rows untouched. */
    ResetState(&pdev, &surf, 0x10);
    oldRect = (RECTL){ 0, 0, 16, 16 };
    newRect = (RECTL){ 256, 160, 272, 176 };
    gapRect = (RECTL){ 64, 64, 192, 96 };
    FbShadowFillScreen(&oldRect, 0xAA);
    FbShadowFillShadow(&oldRect, 0xAA);
    FbShadowFillShadow(&gapRect, 0x77);
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    FbShadowFillShadow(&oldRect, 0x10);
    FbShadowFillShadow(&newRect, 0xBB);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    HOST_CHECK_MSG(FbShadowCheckScreen(&oldRect, 0x10),
                   "distant move restores old cursor rect on screen");
    HOST_CHECK_MSG(FbShadowCheckScreen(&newRect, 0xBB),
                   "distant move publishes new cursor rect on screen");
    HOST_CHECK_MSG(FbShadowCheckScreen(&gapRect, 0x10),
                   "distant move leaves gap rows untouched on screen");

    /* 3. MouseSafetyOnDrawEnd with Wrote=TRUE publishes the redrawn cursor rect. */
    ResetState(&pdev, &surf, 0x20);
    drawRect = (RECTL){ 64, 40, 80, 56 };
    g_EngMoveRect = drawRect;
    g_EngMovePixel = 0xEE;
    g_EngMoveWriteShadow = TRUE;
    pdev.SafetyRemoveCount = 1;
    pdev.SafetyRemoveLevel = 1;
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    gpsi->ptCursor.x = 64;
    gpsi->ptCursor.y = 40;
    HOST_CHECK_MSG(MouseSafetyOnDrawEnd(&pdev, TRUE) == TRUE, "draw-end returns TRUE");
    HOST_CHECK_MSG(pdev.Pointer.psoSafetyBatch == NULL, "draw-end clears psoSafetyBatch");
    HOST_CHECK_MSG(FbShadowCheckScreen(&drawRect, 0xEE),
                   "draw-end publishes redrawn cursor rect on screen");

    /* 4. MouseSafetyOnDrawEnd with Wrote=FALSE (read-only path) does not flush. */
    ResetState(&pdev, &surf, 0x20);
    g_EngMoveRect = drawRect;
    g_EngMovePixel = 0xEE;
    g_EngMoveWriteShadow = TRUE;
    pdev.SafetyRemoveCount = 1;
    pdev.SafetyRemoveLevel = 1;
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    HOST_CHECK_MSG(MouseSafetyOnDrawEnd(&pdev, FALSE) == TRUE, "read-only draw-end returns TRUE");
    HOST_CHECK_MSG(FbShadowGetSyncCalls() == 0, "read-only draw-end does not call SynchronizeSurface");
    HOST_CHECK_MSG(FbShadowCheckScreen(&drawRect, 0x20),
                   "read-only draw-end leaves screen unchanged");

    /* 5. Outer shadow batch active during IntEndMousePointerBatch stays open until outer flush. */
    ResetState(&pdev, &surf, 0x30);
    outerRect = (RECTL){ 0, 100, 32, 116 };
    oldRect = (RECTL){ 16, 16, 32, 32 };
    newRect = (RECTL){ 32, 16, 48, 32 };
    FbShadowFillShadow(&outerRect, 0x44);
    FbShadowDirectSync(&surf.SurfObj, &outerRect, DSS_RESERVED);
    HOST_CHECK_MSG(FbShadowIsBatchActive() == TRUE, "outer shadow batch is active");
    FbShadowFillShadow(&newRect, 0x55);
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    HOST_CHECK_MSG(FbShadowIsBatchActive() == TRUE,
                   "cursor batch end does not close an active outer shadow batch");
    HOST_CHECK_MSG(FbShadowCheckScreen(&newRect, 0x30),
                   "screen waits for outer shadow batch to finish");
    FbShadowDirectSync(&surf.SurfObj, NULL, DSS_RESERVED | DSS_FLUSH_EVENT);
    HOST_CHECK_MSG(FbShadowIsBatchActive() == FALSE, "outer shadow batch closes on its own flush");
    HOST_CHECK_MSG(FbShadowCheckScreen(&outerRect, 0x44) && FbShadowCheckScreen(&newRect, 0x55),
                   "outer shadow batch flush publishes both outer and cursor rects");

    /* 6. Outer shadow batch active during MouseSafetyOnDrawEnd stays open until outer flush. */
    ResetState(&pdev, &surf, 0x30);
    FbShadowDirectSync(&surf.SurfObj, &outerRect, DSS_RESERVED);
    FbShadowFillShadow(&outerRect, 0x66);
    g_EngMoveRect = drawRect;
    g_EngMovePixel = 0x88;
    g_EngMoveWriteShadow = TRUE;
    pdev.SafetyRemoveCount = 1;
    pdev.SafetyRemoveLevel = 1;
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    MouseSafetyOnDrawEnd(&pdev, TRUE);
    HOST_CHECK_MSG(FbShadowIsBatchActive() == TRUE,
                   "draw-end does not close an active outer shadow batch");
    FbShadowDirectSync(&surf.SurfObj, NULL, DSS_RESERVED | DSS_FLUSH_EVENT);
    HOST_CHECK_MSG(FbShadowIsBatchActive() == FALSE, "outer shadow batch closes after draw-end");
    HOST_CHECK_MSG(FbShadowCheckScreen(&drawRect, 0x88),
                   "outer shadow batch flush publishes draw-end cursor rect");

    /* 7. Cursor batch inside safety batch defers flushing to MouseSafetyOnDrawEnd. */
    ResetState(&pdev, &surf, 0x10);
    pdev.Pointer.psoSafetyBatch = &surf.SurfObj;
    IntBeginMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    IntEndMousePointerBatch(&pdev, &surf.SurfObj, &oldRect, TRUE, &newRect, TRUE);
    HOST_CHECK_MSG(pdev.Pointer.psoCursorBatch == NULL, "nested cursor batch clears psoCursorBatch");
    HOST_CHECK_MSG(FbShadowGetSyncCalls() == 0, "nested cursor batch defers SynchronizeSurface to safety batch");

    return HOST_CHECK_DONE();
}
