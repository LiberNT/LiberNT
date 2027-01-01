/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of a paint publishes the picture of a window, but not before dwm has finished with the last one
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include <ntifs.h>
#include <win32k.h>

static ULONGLONG Clock100ns;

#undef KeQueryInterruptTime
#define KeQueryInterruptTime() Clock100ns

#include "display_change.h"

#define FIRST 0x112233
#define SECOND 0x445566
#define THIRD 0x778899
#define START 1000000000ULL

static union { DWM_FRAME_HEADER Header; UCHAR Space[DWM_FRAME_BYTES]; } Frame;
static const DWM_WIN *const Shown = (const DWM_WIN *)(Frame.Space + DWM_WINARRAY_BASE);
static SERVERINFO ServerInfo;
static SYSTEM_CURSORINFO Cursor;
static UCHAR Dwm, Region;
static WND Child;
static REDIRECT_ENTRY *const Entry = &g_Redirects[0];
static PWND_REDIRECT const Redirect = &g_Redirects[0].Redirect;
static const RECTL Whole = {0, 0, CX, CY}, Left = {1, 1, 3, 3}, Right = {9, 4, 12, 7}, Both = {1, 1, 12, 7};

PSERVERINFO gpsi = &ServerInfo;
SPIVALUES gspv;
PUSER_MESSAGE_QUEUE gpqForeground;
ATOM AtomDwmAnimationScale, AtomDwmBackdropColor, AtomDwmBackdropColorization, AtomDwmBackdropGlass,
    AtomDwmBackdropNcExtend, AtomDwmBackdropNcExtendBottom, AtomDwmBackdropNcExtendLeft, AtomDwmBackdropNcExtendRight,
    AtomDwmBackdropOpacity, AtomDwmBackdropRegion, AtomDwmBackgroundEffect, AtomDwmBorderColor, AtomDwmCaptionClose,
    AtomDwmCaptionColor, AtomDwmCaptionMaximize, AtomDwmCaptionMinimize, AtomDwmCaptionRow, AtomDwmCaptionState,
    AtomDwmCloseTransition, AtomDwmCloseTransitionCurve, AtomDwmCloseTransitionProgress, AtomDwmCompositionHold,
    AtomDwmContentBackdrop, AtomDwmCornerPreference, AtomDwmCornerRadius, AtomDwmDarkMode, AtomDwmDirectPresent,
    AtomDwmFrameAlpha, AtomDwmGlassClip, AtomDwmMicaEffect, AtomDwmNcRenderingPolicy, AtomDwmNcRtlLayout,
    AtomDwmOpaqueFramePaint, AtomDwmOpenTransition, AtomDwmOpenTransitionCurve, AtomDwmResizeOnlyFrame,
    AtomDwmSheetOfGlass, AtomDwmShellHold, AtomDwmSystemBackdropType, AtomDwmTextColor, AtomDwmThemedFrame,
    AtomDwmTransition, AtomDwmTransitionCurve, AtomDwmTransitionFromLT, AtomDwmTransitionFromRB,
    AtomDwmTransitionProgress, AtomDwmUxthemeBackdropType, AtomDwmWallpaperDim;

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
PWND FASTCALL UserGetDesktopWindow(VOID) { return &Desktop; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
PSYSTEM_CURSORINFO IntGetSysCursorInfo(VOID) { return &Cursor; }
ULONGLONG NTAPI EngGetTickCount(VOID) { return 0; }
BOOLEAN IntDCompositionHasPending(VOID) { return FALSE; }
ULONG IntDCompositionQueryWindowTargets(PWND Wnd) { return 0; }
BOOL FASTCALL IntIsWindowCloaked(PWND Wnd) { return FALSE; }
UINT FASTCALL IntGetWindowSnapEdge(PWND Wnd) { return HTNOWHERE; }
BOOL UserHasWindowEdge(DWORD Style, DWORD ExStyle) { return FALSE; }
BOOL FASTCALL IntCompositionGetLayered(PWND Wnd, BYTE *Alpha, COLORREF *Key, DWORD *Flags) { return FALSE; }
VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ pobj) { }
HANDLE FASTCALL UserGetProp(PWND Wnd, ATOM Atom, BOOLEAN SystemProp) { return NULL; }
PSIZEL FASTCALL PDEVOBJ_sizl(PPDEVOBJ ppdev, PSIZEL psizl) { psizl->cx = CX; psizl->cy = CY; return psizl; }

static BOOL Same(const RECTL *First, const RECTL *Second)
{
    return RtlCompareMemory(First, Second, sizeof(*First)) == sizeof(*First);
}

static VOID Pull(VOID)
{
    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Header.Magic = DWM_FRAME_MAGIC;
    Frame.Header.BufBytes = sizeof(Frame);
    g_DwmProcess = PsGetCurrentProcess();
    HOST_CHECK(IntCompositionDwmGetFrame(&Frame) == STATUS_SUCCESS);
    g_DwmProcess = (PEPROCESS)&Dwm;
}

static NTSTATUS Report(DWORD_PTR What)
{
    NTSTATUS Status;

    g_DwmProcess = PsGetCurrentProcess();
    Status = IntCompositionDwmPresented(What);
    g_DwmProcess = (PEPROCESS)&Dwm;
    return Status;
}

static VOID Begin(VOID)
{
    Window.hrgnUpdate = NULL;
    IntCompositionPaintBegin(&Window);
}

static VOID Paint(ULONG Color, const RECTL *Area)
{
    PULONG Pixels = Redirect->psurf->SurfObj.pvScan0;
    LONG x, y;

    for (y = Area->top; y < Area->bottom; y++)
        for (x = Area->left; x < Area->right; x++)
            Pixels[y * CX + x] = Color;
    IntCompositionDamageBacking(Redirect->psurf, Area);
}

static VOID End(BOOL AskAgain)
{
    Window.hrgnUpdate = AskAgain ? (HRGN)&Region : NULL;
    Thread.cPaintsReady = AskAgain;
    IntCompositionPaintEnd(&Window);
    HOST_CHECK(Entry->PaintCount == 0);
}

static VOID Start(BOOL Device)
{
    ULONG Index;

    RtlZeroMemory(&Window, sizeof(Window));
    RtlZeroMemory(&Child, sizeof(Child));
    Open(Device);
    Desktop.spwndChild = &Window;
    g_DwmProcess = (PEPROCESS)&Dwm;
    Clock100ns = START;
    Thread.cPaintsReady = 0;
    g_CompositionDamaged = g_CompositionFullDamage = FALSE;
    g_DwmOutputOccluded = FALSE;
    for (Index = 0; Index < 2; Index++)
    {
        Pull();
        HOST_CHECK(Report(DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    }
    HOST_CHECK(!Redirect->FrontValid && Redirect->BaseUpdateId == 0 && Frame.Header.Count == 0);
}

static VOID Unchanged(const char *When, ULONGLONG Id, ULONG Color)
{
    HOST_CHECK_MSG(Redirect->BaseUpdateId == Id, "%s: update %llu, not %llu", When, Redirect->BaseUpdateId, Id);
    HOST_CHECK_MSG(Different(Redirect->psurfFront, Color) == 0, "%s: %u pixels of dwm's picture changed", When,
                   Different(Redirect->psurfFront, Color));
    HOST_CHECK_MSG(Redirect->BackDirtyValid, "%s: the new picture is forgotten", When);
}

static VOID Published(const char *When, ULONGLONG Previous, ULONGLONG Before, const RECTL *Bounds)
{
    HOST_CHECK_MSG(Redirect->FrontValid && Redirect->BaseUpdateId == Before + 1, "%s: update %llu, not %llu", When,
                   Redirect->BaseUpdateId, Before + 1);
    HOST_CHECK_MSG(Redirect->BasePreviousUpdateId == Previous, "%s: follows update %llu, not %llu", When,
                   Redirect->BasePreviousUpdateId, Previous);
    HOST_CHECK_MSG(Same(&Redirect->BaseDirtyRect, Bounds), "%s: the area is %d,%d-%d,%d", When, Redirect->BaseDirtyRect.left,
                   Redirect->BaseDirtyRect.top, Redirect->BaseDirtyRect.right, Redirect->BaseDirtyRect.bottom);
    HOST_CHECK_MSG(!Redirect->BackDirtyValid && !Entry->PaintDeferred, "%s: still waits", When);
    HOST_CHECK_MSG(RtlCompareMemory(Redirect->psurfFront->SurfObj.pvScan0, Redirect->psurf->SurfObj.pvScan0,
                                    PIXELS * sizeof(ULONG)) == PIXELS * sizeof(ULONG), "%s: another picture", When);
}

static VOID Fetched(const char *When, ULONGLONG Previous, const RECTL *Bounds)
{
    HOST_CHECK_MSG(Frame.Header.Count == 1 && Frame.Header.Dirty == 1, "%s: %u windows, dirty %u", When, Frame.Header.Count,
                   Frame.Header.Dirty);
    HOST_CHECK_MSG(Shown->BaseUpdateId == Redirect->BaseUpdateId && Shown->BasePreviousUpdateId == Previous,
                   "%s: dwm gets update %llu after %llu", When, Shown->BaseUpdateId, Shown->BasePreviousUpdateId);
    HOST_CHECK_MSG(Same(&Shown->BaseDirtyRect, Bounds), "%s: dwm gets the area %d,%d-%d,%d", When, Shown->BaseDirtyRect.left,
                   Shown->BaseDirtyRect.top, Shown->BaseDirtyRect.right, Shown->BaseDirtyRect.bottom);
}

static ULONGLONG ShowFirst(BOOL Device)
{
    Start(Device);
    Begin();
    Paint(FIRST, &Whole);
    End(FALSE);
    Pull();
    HOST_CHECK(Report(DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    HOST_CHECK(Redirect->FrontValid && Different(Redirect->psurfFront, FIRST) == 0);
    return Redirect->BaseUpdateId;
}

static VOID Defer(VOID)
{
    Begin();
    Paint(SECOND, &Left);
    Pull();
    HOST_CHECK(Entry->PaintDeferred && Frame.Header.Count == 1);
    HOST_CHECK(Frame.Header.Dirty == 0 && Frame.Header.IdleRetryMs != 0);
}

static VOID FirstPicture(BOOL Device)
{
    ULONGLONG Before;

    Start(Device);
    Before = g_BaseUpdateSequence;
    Begin();
    Paint(FIRST, &Whole);
    Pull();
    HOST_CHECK(Frame.Header.Count == 0 && !Redirect->FrontValid);
    End(TRUE);
    Published("first picture", 0, Before, &Whole);
    HOST_CHECK(Redirect->BasePublishedFrame == g_DwmFrameIssued + 1);
    Begin();
    Pull();
    Fetched("first picture", 0, &Whole);
}

static VOID FirstPictureWaitsForChild(BOOL Device)
{
    ULONGLONG Before;

    Start(Device);
    Before = g_BaseUpdateSequence;
    Child.style = WS_VISIBLE;
    Child.hrgnUpdate = (HRGN)&Region;
    Window.spwndChild = &Child;
    Window.hrgnUpdate = (HRGN)&Region;
    Pull();
    HOST_CHECK(Entry->TreePendingStart == START);
    Clock100ns = START + COMPOSITION_FRAME_HOLD_100NS - 1;
    Begin();
    Paint(FIRST, &Whole);
    End(TRUE);
    HOST_CHECK(!Redirect->FrontValid && g_BaseUpdateSequence == Before);
    Clock100ns++;
    Begin();
    Paint(SECOND, &Whole);
    End(TRUE);
    Published("child still waits", 0, Before, &Whole);
}

static VOID BackingReplaced(BOOL Device)
{
    const RECTL Smaller = {0, 0, CX - 4, CY};
    ULONG Generation;
    ULONGLONG Before;

    Start(Device);
    Before = g_BaseUpdateSequence;
    Begin();
    Paint(FIRST, &Whole);
    Generation = Redirect->BackGeneration;
    Window.rcWindow.right -= 4;
    Window.rcClient.right -= 4;
    IntCompositionEnsureSurface(&Window, Redirect);
    HOST_CHECK(Redirect->BackGeneration != Generation && Redirect->cx == Smaller.right);
    End(TRUE);
    HOST_CHECK(!Redirect->FrontValid && Redirect->BaseUpdateId == 0 && g_BaseUpdateSequence == Before);
    Begin();
    Paint(SECOND, &Smaller);
    End(TRUE);
    HOST_CHECK(Redirect->FrontValid && Redirect->BaseUpdateId == Before + 1);
    HOST_CHECK(Same(&Redirect->BaseDirtyRect, &Smaller));
}

static VOID NothingDeferred(BOOL Device)
{
    ULONGLONG Id = ShowFirst(Device);

    Begin();
    Paint(SECOND, &Left);
    End(TRUE);
    Unchanged("dwm did not skip the window", Id, FIRST);
    Pull();
    Fetched("dwm did not skip the window", Id, &Left);
}

static VOID ReaderAcrossPaintEnd(BOOL Device, const char *When, DWORD_PTR Finish)
{
    ULONGLONG Id = ShowFirst(Device);

    Defer();
    HOST_CHECK(g_DwmFramePresented == g_DwmFrameIssued);
    End(TRUE);
    Unchanged(When, Id, FIRST);
    HOST_CHECK(IntCompositionDwmPresented(Finish) == STATUS_ACCESS_DENIED);
    HOST_CHECK(Report(DWM_PRESENTED_IDLE + 1) == STATUS_INVALID_PARAMETER);
    Begin();
    End(TRUE);
    Unchanged(When, Id, FIRST);
    HOST_CHECK(Report(Finish) == STATUS_SUCCESS);
    Begin();
    Paint(SECOND, &Right);
    End(TRUE);
    Published(When, Id, Id, &Both);
}

static VOID DirtyFrameReader(BOOL Device)
{
    ULONGLONG Id = ShowFirst(Device);

    Begin();
    Paint(SECOND, &Left);
    IntCompositionMarkDamage(TRUE);
    Pull();
    HOST_CHECK(Entry->PaintDeferred && Frame.Header.Dirty == 1 && g_DwmFramePresented < g_DwmFrameIssued);
    End(TRUE);
    Unchanged("dwm draws", Id, FIRST);
    HOST_CHECK(Report(DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    Begin();
    End(TRUE);
    Published("dwm has drawn", Id, Id, &Left);
}

static VOID TwoBeforeIssue(BOOL Device)
{
    ULONGLONG Id = ShowFirst(Device);

    Defer();
    HOST_CHECK(Report(DWM_PRESENTED_IDLE) == STATUS_SUCCESS);
    End(TRUE);
    Published("first of two", Id, Id, &Left);
    Begin();
    Paint(THIRD, &Right);
    End(FALSE);
    HOST_CHECK(Redirect->BaseUpdateId == Id + 1);
    Pull();
    Published("second of two", Id, Id + 1, &Both);
    Fetched("second of two", Id, &Both);
    HOST_CHECK(Report(DWM_PRESENTED_FRAME) == STATUS_SUCCESS);
    Begin();
    Paint(FIRST, &Left);
    End(FALSE);
    Pull();
    Published("after both", Id + 2, Id + 2, &Left);
    Fetched("after both", Id + 2, &Left);
}

static VOID CopyFails(BOOL Device)
{
    ULONGLONG Id = ShowFirst(Device);

    Defer();
    HOST_CHECK(Report(DWM_PRESENTED_IDLE) == STATUS_SUCCESS);
    RefuseCopies = TRUE;
    End(TRUE);
    RefuseCopies = FALSE;
    Unchanged("no copy", Id, FIRST);
    Begin();
    SyncResult = STATUS_GRAPHICS_ALLOCATION_BUSY;
    End(TRUE);
    SyncResult = 0;
    Unchanged("backing busy", Id, FIRST);
    Begin();
    End(TRUE);
    Published("after the failures", Id, Id, &Left);
}

int main(void)
{
    BOOL Device;

    for (Device = FALSE; Device <= TRUE; Device++)
    {
        FirstPicture(Device);
        FirstPictureWaitsForChild(Device);
        BackingReplaced(Device);
        NothingDeferred(Device);
        ReaderAcrossPaintEnd(Device, "dwm draws only the pointer", DWM_PRESENTED_FRAME);
        ReaderAcrossPaintEnd(Device, "dwm finds the output covered", DWM_PRESENTED_OCCLUDED);
        ReaderAcrossPaintEnd(Device, "dwm has nothing to draw", DWM_PRESENTED_IDLE);
        DirtyFrameReader(Device);
        TwoBeforeIssue(Device);
        CopyFails(Device);
    }
    return HOST_CHECK_DONE();
}
