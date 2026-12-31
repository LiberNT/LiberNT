/*
 * PROJECT:     LiberNT Win32k / Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel-side composition engine (DWM) — public interface.
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 *
 * The composition engine turns the classic "every window draws straight into
 * the shared primary" model into a redirected/composited one:
 *
 *   - each visible top-level window gets an off-screen backing SURFACE
 *     (redirection surface); its DCs (and its children's) draw there,
 *   - a damage-driven compose pass blits the backings into the primary in
 *     Z-order under the device lock, so the canonical display driver presents
 *     the touched region,
 *   - redirected DCs stay DCTYPE_DIRECT and keep their window binding
 *     (WindowFromDC / GetClientRect must still resolve — the software OpenGL
 *     implementation sizes and presents through them); the DC_REDIRECTION
 *     flag stops DC_vPrepareDCsForBlit from reverting the surface to the
 *     PDEV primary.
 *
 * Gated behind gbCompositionEnabled; with it off the classic direct-to-primary
 * path is used unchanged.
 */

#pragma once

#include <libernt/dwmframe.h>

extern BOOL gbCompositionEnabled;

/* Per-top-level-window composition state (kept in a side table, not in WND).
 * Double-buffered: DCs draw into psurf (the live BACK buffer); the compositor
 * presents psurfFront, which is synced from psurf only when the window is
 * quiescent (no open paint/DC bracket) — so a half-painted window can never
 * reach the screen, even when overlap forces its re-assertion. */
typedef struct _WND_REDIRECT
{
    PSURFACE  psurf;        /* live backing (BACK) — the redirection target   */
    HBITMAP   hbmp;         /* bitmap owning psurf                            */
    PSURFACE  psurfFront;   /* last-complete frame (FRONT) — what composes    */
    HBITMAP   hbmpFront;    /* bitmap owning psurfFront                       */
    BOOL      FrontValid;   /* front has been synced at least once            */
    LONG      cx;           /* buffer dimensions                              */
    LONG      cy;
    BOOL      Virtual;
    LONG      PhysCx;
    LONG      PhysCy;
    LONG      FrontCx;
    LONG      FrontCy;
    BOOL      FrontHeld;
    BOOL      FrontScaled;
    POINTL    FrontOffset;
    RECTL     rcFrontClient;
    LONG      ClientLogCx;
    LONG      ClientLogCy;
    LONG      FrontClientLogCx;
    LONG      FrontClientLogCy;
    LONGLONG  HeldTime;
    LONGLONG  AllocFailTime;/* last backing-alloc failure (backoff, 100ns)    */
    /* Full WDDM adapters provide CDD-owned shared allocations. Display-only
     * and legacy paths retain section-backed buffers. Section-backed GL
     * frames may exchange views; driver-owned surfaces retain fixed backing
     * and publish through a completed BACK-to-FRONT copy. Each section-backed
     * surface owns its kernel view until the final surface reference drops. */
    PVOID     BackSection; /* referenced section object                      */
    PVOID     BackView;    /* non-owning alias of the BACK surface's pvBits   */
    SIZE_T    BackViewSize;
    ULONG     BackGeneration;
    ULONG     BackGlobalShare;
    PVOID     FrontSection; /* referenced section object                      */
    PVOID     FrontView;    /* non-owning alias of the FRONT surface's pvBits  */
    SIZE_T    FrontViewSize;
    ULONG     Generation;   /* stable token for the current FRONT section     */
    ULONG     FrontGlobalShare;
    ULONG     BaseGeneration;
    ULONGLONG BaseUpdateId;
    ULONGLONG BasePreviousUpdateId;
    ULONGLONG BasePublishedFrame;
    RECTL     BaseDirtyRect;
    RECTL     BackDirtyRect;
    volatile LONG BackDirtyValid;
    RECTL     rcClient;     /* client rectangle in backing coordinates         */
    ULONG     DxGlobalShare;
    ULONG     DxGeneration;
    LUID      DxAdapterLuid;
    ULONGLONG DxWindow;      /* HWND whose client owns the shared allocation */
    PEPROCESS DxProcess;     /* process that presented it; compared only */
    PWND      DxTopWnd;      /* top-level window of a child frame; compared only */
    LONG      DxClientX;     /* source client origin in top-level backing    */
    LONG      DxClientY;
    ULONG     DxDrawWidth;
    ULONG     DxDrawHeight;
    ULONG     DxSourceX;
    ULONG     DxSourceY;
    ULONG     DxSourceWidth;
    ULONG     DxSourceHeight;
    ULONG     DxRotation;
    ULONG     DxColorSpace;
    LONG      DxLayerX;
    LONG      DxLayerY;
    RECTL     DxLayerClip;
    ULONG     DxFrameWidth;      /* client layer size and origin the last   */
    ULONG     DxFrameHeight;     /* frame reported to the compositor        */
    LONG      DxFrameClientX;
    LONG      DxFrameClientY;
    RECTL     DxRestoreClient;
    ULONGLONG DxShownStamp;      /* visible part the last frame reported, 0 for all of it */
    ULONG     DxPublication;     /* 1 + g_DxPublications slot of the current
                                  * publication, or 0                      */
    ULONGLONG DxIssuedUpdateId;
    ULONGLONG DxPublishedUpdateId;
    ULONGLONG DxConsumedUpdateId;
    ULONGLONG DxMergedUpdateId;  /* frame copied into psurf, below newer GDI drawing */
    ULONGLONG DxHiddenUpdateId;  /* merged frame that psurfFront holds as well */
    volatile LONG DxDirectPresents; /* presents left that go into psurf, until GDI draws again */
    LONG      DxDirectLinger;    /* what a drawing over the frame sets DxDirectPresents to */
    PETHREAD  DxDirectWriter;    /* thread whose next drawing is such a present */
    ULONGLONG DxDirtyBaseId;     /* DxDirty holds what changed after this publication; 0 if unknown */
    ULONGLONG DxFrameUpdateId;   /* publication the last frame reported; 0 if DxFrameDirty is unknown */
    DWM_DX_DIRTY DxDirty;
    DWM_DX_DIRTY DxFrameDirty;   /* what changed after DxFrameUpdateId */
    ULONGLONG GdiIssuedUpdateId;
    ULONGLONG GdiAdmittedUpdateId;
    ULONGLONG GdiPublishedUpdateId;
    ULONGLONG GdiConsumedUpdateId;
    PKEVENT   DxReadyEvent;
    DWM_DX_SHARED_SURFACE_INFO DxInfo;
    ULONG DxFlags;
} WND_REDIRECT, *PWND_REDIRECT;

/* Engine lifecycle. */
BOOL  IntCompositionIsEnabled(VOID);
BOOL IntCompositionTakeDesktopErase(_In_ HDC hDC);
NTSTATUS IntCompositionSetEnabled(BOOL bEnable);

/* dwm.exe attach/detach (ONEPARAM_ROUTINE_DWMATTACH): DWM_ATTACH exchange —
 * returns the damage wake + vblank pacing event handles in dwm's process. */
NTSTATUS IntCompositionDwmAttach(_In_ PVOID pUser);

/* Called under USER before the exiting process loses its GDI state. */
VOID IntCompositionCleanupProcess(_In_ PEPROCESS Process);
VOID IntCompositionUnload(VOID);

/* User-mode dwm.exe frame pull (ONEPARAM_ROUTINE_DWMGETFRAME): fills the
 * dwm-provided buffer with the Z-ordered compositable windows + their backing
 * pixels. See sdk/include/libernt/dwmframe.h for the layout. */
NTSTATUS IntCompositionDwmGetFrame(_In_ PVOID pUser);
NTSTATUS IntCompositionDwmFlush(VOID);
NTSTATUS IntCompositionDwmChrome(_In_ PVOID Buffer);
VOID IntCompositionDropChrome(_In_ PWND Wnd);
typedef struct _DWM_SHOWN_FRAMES
{
    ULONGLONG UpdateId;    /* frame of the window itself, 0 when the picture does not show it */
    ULONGLONG ChildStamp;  /* frames of its child windows, 0 when the picture shows none */
} DWM_SHOWN_FRAMES, *PDWM_SHOWN_FRAMES;

PSURFACE IntCompositionReadChrome(_In_ HDC Source, _In_opt_ const POINTL *Pixel, _In_opt_ const RECTL *Area,
                                  _In_ BOOL FullContent, _Out_ PSURFACE *Backing,
                                  _Out_opt_ PDWM_SHOWN_FRAMES Frames);
BOOL IntCompositionHasNoRedirectionBitmap(_In_ PWND TopWnd);
VOID IntCompositionMergeFrameEx(_In_ HDC Dest, _In_opt_ const RECTL *Bounds, _In_ BOOLEAN NewClip);
VOID IntCompositionMergeFrame(_In_ HDC Dest);
VOID IntCompositionMergeRect(_In_ HDC Dest, _In_ LONG x, _In_ LONG y, _In_ LONG cx, _In_ LONG cy);
VOID IntCompositionMergeWindowFrame(_In_ HWND hWnd);
VOID IntGdiCompositeChrome(_Inout_ PSURFACE Chrome, _In_ PSURFACE Backing, _In_ const POINTL *Origin);
NTSTATUS IntCompositionDwmPresented(_In_ DWORD_PTR Param);

/* Open a window FRONT section into dwm's process (ONEPARAM_ROUTINE_
 * DWMOPENSURFACE); see DWM_OPEN_SURFACE in dwmframe.h. */
NTSTATUS IntCompositionDwmOpenSurface(_In_ PVOID pUser);

/* Register, publish and retire a D3DKMT window redirection surface. */
NTSTATUS IntCompositionDwmDxSurface(_In_ PVOID pUser);
NTSTATUS IntCompositionDwmSetBlur(_In_ PVOID pUser);
NTSTATUS IntCompositionDwmSetGpuOutput(_In_ PVOID pUser);

/* Layered-window alpha/colorkey for the dwm frame descriptor (layered.c). */
BOOL FASTCALL IntCompositionGetLayered(PWND pWnd, BYTE *pAlpha, COLORREF *pKey, DWORD *pFlags);
BOOL IntCompositionCanHoldSize(_In_ LONG cx, _In_ LONG cy);
BOOL IntCompositionCopyLayeredBits(_In_ PWND Wnd, _In_ HDC hdcSrc, _In_ const RECTL *Dest, _In_ LONG SrcX, _In_ LONG SrcY);
BOOL IntCompositionCopySurface(_In_ PSURFACE psurfDst, _In_ PSURFACE psurfSrc, _In_ const RECTL *Rect);
BOOL FASTCALL IntIsUpdateLayeredWindow(_In_ PWND pWnd);
extern PWND g_UpdateLayeredDrawWnd;

/* Redirection surface for a window (NULL when composition is off or the window
 * is not redirected — callers then fall back to the primary). */
PSURFACE IntCompositionGetRedirectSurface(_In_ PWND Wnd);

PREGION IntCompositionComputeVisibleRegion(_In_ PWND Wnd, _In_ BOOLEAN ClientArea, _In_ BOOLEAN ClipChildren, _In_ BOOLEAN ClipSiblings);

/* Redirect a window DC into its top-level ancestor's backing surface (no-op
 * when composition is off). DcxFlags/hrgnClip are the owning DCE's — they pick
 * the window vs client origin and reproduce the DCX_INTERSECTRGN/EXCLUDERGN
 * clip inside the backing. Called from UserGetDCEx after the DC is set up, and
 * from DceResetActiveDCEs to re-derive a live redirect after a move/resize.
 * Revalidate mirrors the DCE's own bUpdateVisRgn discipline: when FALSE and the
 * DC is already redirected at the current backing/origin, the (expensive)
 * VisRgn rebuild is skipped — the existing clip is still valid. */
VOID IntCompositionRedirectDC(_In_opt_ PWND Wnd, _In_ HDC hDC, _In_ ULONG DcxFlags, _In_opt_ HRGN hrgnClip, _In_ BOOL Revalidate);
BOOL IntCompositionBeginPrintRedirect(_In_ PWND Wnd);
BOOL IntCompositionMergePrint(_In_ PWND Wnd, _In_opt_ PSURFACE psurfPicture);
VOID IntCompositionEndPrintRedirect(_In_ PWND Wnd);

/* Undo a DC redirect (release the backing ref, restore the primary). Called
 * from DceReleaseDC and DceFreeWindowDCE. Runs even when composition has been
 * disabled meanwhile, so no backing reference is ever stranded. */
VOID IntCompositionUnredirectDC(_In_ HDC hDC);

/* Mark a window's top-level ancestor as OpenGL (pixel format set). Called from
 * NtGdiSetPixelFormat. GL windows are still composited, but their persistent DC
 * is kept redirected across release (see IntCompositionIsGLWindow). */
VOID IntCompositionMarkOpenGL(_In_ PWND Wnd);

/* TRUE if the window's top-level ancestor uses OpenGL. */
BOOL IntCompositionIsGLWindow(_In_opt_ PWND Wnd);

/* Window lifetime hooks (called from co_UserCreateWindowEx / co_UserFreeWindow /
 * co_WinPosSetWindowPos). */
VOID IntCompositionOnWindowCreate(_In_ PWND Wnd);
VOID IntCompositionOnWindowDestroy(_In_ PWND Wnd);
VOID IntCompositionOnParentChange(_In_ PWND Wnd);
VOID IntCompositionOnWindowHide(_In_ PWND Wnd);
VOID IntCompositionOnWindowResize(_In_ PWND Wnd);

VOID IntCompositionQueryMinimizeRect(_In_ PWND Wnd);
VOID IntCompositionOnDisplayChangeBegin(VOID);
VOID IntCompositionOnDisplayChangeEnd(_In_ BOOL Changed);
BOOL IntCompositionRedrawLostPictures(VOID);

/* Damage: a window (NULL = the whole frame) changed — schedule a recompose. */
VOID IntCompositionDamageWindow(_In_opt_ PWND Wnd);
VOID IntCompositionPointerChanged(VOID);
VOID IntCompositionPrepareScreenRead(_In_opt_ HDC hDC);
VOID IntCompositionPrepareScreenReadFromSnap(_In_opt_ HDC hDC);
VOID IntCompositionScreenReadServed(_In_ ULONG Request);
VOID IntCompositionContentTaken(VOID);
VOID IntCompositionAnimateMove(_In_opt_ PWND Wnd, _In_opt_ const RECTL *From);
VOID IntCompositionSetRemoteDragActive(_In_ PWND Wnd, _In_ BOOL Active);
VOID IntCompositionDamageWindowMetadata(_In_opt_ PWND Wnd);
VOID IntCompositionFramePropChanged(_In_ PWND Wnd, _In_ ATOM Atom);
VOID IntCompositionOnLayeredStyleChange(_In_ PWND Wnd);
BOOLEAN IntCompositionIsFrameAtom(_In_ ATOM Atom);

/* Damage from the GDI blit path (DC_vFinishBlit): a backing surface was drawn
 * into outside a paint cycle (e.g. an OpenGL present) — psurf resolves to its
 * window. Only flags the damage — the compose runs on the next tick. */
VOID IntCompositionDamageBacking(_In_opt_ PSURFACE psurf,
                                  _In_ const RECTL *Bounds);
VOID IntCompositionBatchBegin(_In_opt_ PSURFACE psurf);
VOID IntCompositionBatchEnd(_In_opt_ PSURFACE psurf);
VOID IntCompositionBatchComplete(VOID);

/* Mark a completed full-client OpenGL DIB present. The buffer exchange is
 * deferred until DWM's next frame pull, after it has finished reading the
 * previous FRONT. */
VOID IntCompositionCommitOpenGLFrame(_In_opt_ PSURFACE psurf,
                                     _In_ const RECTL *prcDest);

NTSTATUS
IntCompositionQueryRedirectedBltClient(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _Out_ RECT *ClientRect);

NTSTATUS
IntCompositionAdmitRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present);

NTSTATUS
IntCompositionIssueWindowBltTarget(
    _In_ HWND hWnd,
    _Out_ PDXGKRNL_WINDOW_BLT_TARGET Target);

NTSTATUS
IntCompositionCancelWindowBltTarget(
    _In_ HWND hWnd,
    _In_ ULONGLONG UpdateId);

NTSTATUS
IntCompositionValidateRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present);

NTSTATUS
IntCompositionCancelRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present);

NTSTATUS
IntCompositionCompleteRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_reads_(ContextCount) const HANDLE *Contexts,
    _In_ UINT ContextCount);

/* Damage from a direct write to the primary (drag/focus artists, desktop
 * paint): the whole frame is re-asserted on the next compose. */
VOID IntCompositionDamageFromGdi(VOID);
BOOL IntCompositionIsAttachedProcess(VOID);
BOOL IntCompositionOwnsWindow(_In_opt_ PWND Window);
HWND IntCompositionGetGpuOutputWindow(VOID);
NTSTATUS D3dkmtQueryDisplayDeviceSource(_In_ PCWSTR DeviceName,
                                        _Out_ LUID *AdapterLuid,
                                        _Out_ ULONG *VidPnSourceId);
BOOL IntCompositionIsGpuOutputPresent(_In_opt_ HWND Window,
                                      _In_ const RECT *SourceRect,
                                      _In_ const RECT *DestinationRect,
                                      _Out_opt_ PULONG VidPnSourceId);

/* BeginPaint/EndPaint bracket for redirected composition. */
VOID IntCompositionPaintBegin(_In_ PWND Wnd);
VOID IntCompositionEndThreadPaints(_In_ PTHREADINFO pti);
VOID IntCompositionPaintEnd(_In_ PWND Wnd);

/* Cache-DC hold bracket for redirected windows. Classic common DCs are not
 * bracketed because applications may retain them indefinitely. */
#define COMPOSITION_DC_NONE       0
#define COMPOSITION_DC_REDIRECTED 1
BOOL FASTCALL IntCompositionIsCompositorProcess(_In_opt_ PEPROCESS Process);
UCHAR IntCompositionDcAcquire(_In_opt_ PWND Wnd);
VOID IntCompositionDcRelease(_In_opt_ PWND Wnd, _In_ UCHAR State);

/* Compositor liveness watchdog, called from the message pump: a silent dwm
 * tears composition down and the desktop reverts to direct drawing. */
VOID IntCompositionWatchdog(VOID);
