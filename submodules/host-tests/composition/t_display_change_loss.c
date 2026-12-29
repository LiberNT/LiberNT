/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a window can't keep through a change of the displays is painted again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "display_change.h"

#define OLD_COLOR 0x112233
#define NEW_COLOR 0x778899

static KEVENT FrameEvent;
static WND Child;
static ULONG Invalidated;

VOID FASTCALL IntInvalidateWindows(PWND Wnd, PREGION Rgn, ULONG Flags) { Invalidated += Wnd == &Window; }
PREGION FASTCALL IntSysCreateRectpRgn(INT Left, INT Top, INT Right, INT Bottom) { return (PREGION)&Window; }
VOID FASTCALL REGION_Delete(PREGION Region) { }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
VOID UserRedrawDesktopPicture(VOID) { }

static PWND_REDIRECT Begin(BOOL Device)
{
    PWND_REDIRECT r = Open(Device);

    Fill(r->psurf, OLD_COLOR);
    Fill(r->psurfFront, OLD_COLOR);
    r->FrontValid = TRUE;
    r->BackDirtyValid = FALSE;
    g_Redirects[0].PictureLost = FALSE;
    Desktop.spwndChild = &Window;
    Invalidated = 0;
    HeldDc = TRUE;
    HeldSurface = r->psurf;
    return r;
}

static VOID CheckKept(const char *Case, BOOL Device, PWND_REDIRECT r, ULONG Color)
{
    HOST_CHECK_MSG(g_Redirects[0].PictureLost || Different(r->psurf, Color) == 0,
                   "%s, %s memory: %u pixels are lost and nobody paints them", Case, Device ? "display" : "system",
                   Different(r->psurf, Color));
    HOST_CHECK_MSG(HeldSurface == r->psurf && r->psurf != NULL, "%s: the DC draws somewhere else", Case);
    HOST_CHECK_MSG(UsedBuffers() == 2, "%s: %u buffers in use", Case, UsedBuffers());
    HOST_CHECK_MSG((r->BackGlobalShare == SHARE) == Device && (r->FrontGlobalShare == SHARE) == Device,
                   "%s: the new buffers have the wrong kind", Case);
}

static VOID CheckDrawing(BOOL Device)
{
    PWND_REDIRECT r;
    ULONG Unlock;
    CHAR Case[64];

    for (Unlock = 1; Unlock <= 2; Unlock++)
    {
        r = Begin(Device);
        DrawAfterUnlock = Unlock;
        IntCompositionOnDisplayChangeBegin();
        IntCompositionOnDisplayChangeEnd(TRUE);
        sprintf(Case, "a draw after unlock %u", Unlock);
        CheckKept(Case, Device, r, NEW_COLOR);
        HOST_CHECK_MSG(DrawAfterUnlock == 0, "%s: no draw", Case);
    }

    for (Unlock = 1; Unlock <= 2; Unlock++)
    {
        r = Begin(Device);
        DrawBeforeReset = Unlock;
        IntCompositionOnDisplayChangeBegin();
        IntCompositionOnDisplayChangeEnd(TRUE);
        sprintf(Case, "a draw before reset %u", Unlock);
        CheckKept(Case, Device, r, NEW_COLOR);
        HOST_CHECK_MSG(DrawBeforeReset == 0, "%s: no draw", Case);
    }

    r = Begin(Device);
    IntCompositionOnDisplayChangeBegin();
    Draw(NEW_COLOR);
    IntCompositionOnDisplayChangeEnd(TRUE);
    CheckKept("a draw during the switch", Device, r, NEW_COLOR);

    r = Begin(Device);
    IntCompositionOnDisplayChangeBegin();
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK(!g_Redirects[0].PictureLost);
    CheckKept("no draw", Device, r, OLD_COLOR);
    Draw(NEW_COLOR);
    HOST_CHECK(!g_Redirects[0].PictureLost);
}

static VOID CheckFailedCopy(BOOL Device)
{
    PWND_REDIRECT r = Begin(Device);

    RefuseCopies = TRUE;
    IntCompositionOnDisplayChangeBegin();
    HOST_CHECK_MSG(r->BackGlobalShare == 0 && r->FrontGlobalShare == 0 && r->psurfFront == NULL,
                   "a failed copy left a new buffer on the old display");
    RefuseCopies = FALSE;
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK(g_Redirects[0].PictureLost == Device);
    CheckKept("a failed copy", Device, r, OLD_COLOR);
}

static VOID CheckHidden(BOOL Device)
{
    PWND_REDIRECT r = Begin(Device);

    Window.style &= ~WS_VISIBLE;
    BuffersMade = 0;
    IntCompositionOnDisplayChangeBegin();
    HOST_CHECK_MSG(BuffersMade == 0, "%u buffers for the picture of a hidden window", BuffersMade);
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK(g_Redirects[0].PictureLost);
    CheckKept("a hidden window", Device, r, OLD_COLOR);
}

static VOID CheckFailedSwitch(BOOL Device)
{
    PWND_REDIRECT r = Begin(Device);

    IntCompositionOnDisplayChangeBegin();
    IntCompositionOnDisplayChangeEnd(FALSE);
    HOST_CHECK_MSG(Invalidated == 0, "a kept picture is painted again after a failed switch");

    Begin(Device);
    IntCompositionOnDisplayChangeBegin();
    RefuseCopies = TRUE;
    IntCompositionOnDisplayChangeEnd(FALSE);
    HOST_CHECK_MSG(Invalidated == 1, "a lost picture isn't painted again after a failed switch");
    HOST_CHECK(!g_Redirects[0].PictureLost);
    HOST_CHECK(r == &g_Redirects[0].Redirect);
}

static VOID Publish(ULONG Index, ULONG Flags)
{
    PWND_REDIRECT r = &g_Redirects[Index].Redirect;
    DWM_DX_PUBLICATION *Publication = &g_DxPublications[Index];

    RtlZeroMemory(Publication, sizeof(*Publication));
    r->DxGlobalShare = 0x40 + Index;
    r->DxGeneration = 9;
    r->DxPublishedUpdateId = 5;
    r->DxConsumedUpdateId = 5;
    r->DxFlags = Flags;
    r->DxReadyEvent = &FrameEvent;
    r->DxPublication = Index + 1;
    Publication->ReadyEvent = &FrameEvent;
    Publication->SurfaceId = Index;
    Publication->Generation = 9;
    Publication->UpdateId = 5;
    Publication->Retained = Publication->Delivered = (Flags & DWM_DX_PUBLISH_RETAINED) != 0;
}

static VOID CheckFrame(const char *Case, ULONG Index)
{
    PWND_REDIRECT r = &g_Redirects[Index].Redirect;

    HOST_CHECK_MSG(r->DxGlobalShare == 0x40 + Index && r->DxGeneration == 9 && r->DxPublishedUpdateId == 5,
                   "%s: the frame is gone", Case);
    HOST_CHECK_MSG(!g_DxPublications[Index].Retired, "%s: the frame is given back to the program", Case);
}

static VOID CheckFrames(BOOL Device, ULONG Flags)
{
    ULONG Round;

    Begin(Device);
    Publish(0, Flags);
    Child.head.pti = &Thread;
    Child.spwndParent = &Window;
    Child.style = WS_CHILD | WS_VISIBLE;
    Child.rcWindow = Child.rcClient = Window.rcWindow;
    RtlZeroMemory(&g_Redirects[1], sizeof(g_Redirects[1]));
    g_Redirects[1].Wnd = g_ChildLayerWnds[1] = &Child;
    g_RedirectHighWater = 2;
    Publish(1, Flags);
    for (Round = 1; Round <= 2; Round++)
    {
        IntCompositionOnDisplayChangeBegin();
        CheckFrame("a window, old display gone", 0);
        CheckFrame("a child, old display gone", 1);
        IntCompositionOnDisplayChangeEnd(TRUE);
        CheckFrame("a window", 0);
        CheckFrame("a child", 1);
        HOST_CHECK(!g_Redirects[0].PictureLost && !g_Redirects[1].PictureLost);
        HOST_CHECK(g_Redirects[1].Redirect.psurf == NULL && UsedBuffers() == 2);
    }
    g_Redirects[1].Wnd = g_ChildLayerWnds[1] = NULL;
    RtlZeroMemory(g_DxPublications, 2 * sizeof(g_DxPublications[0]));
}

static VOID CheckMerged(BOOL Device, BOOL Refuse, BOOL Hidden, BOOL Late)
{
    PWND_REDIRECT Top = Begin(Device), Layer = &g_Redirects[1].Redirect;
    BOOL Lost = Hidden || (Refuse && Device) || Late;

    Publish(0, 0);
    RtlZeroMemory(&g_Redirects[1], sizeof(g_Redirects[1]));
    g_Redirects[1].Wnd = g_ChildLayerWnds[1] = &Child;
    g_RedirectHighWater = 2;
    Publish(1, 0);
    Layer->DxTopWnd = &Window;
    Top->DxMergedUpdateId = Layer->DxMergedUpdateId = 5;
    Top->DxHiddenUpdateId = Layer->DxHiddenUpdateId = 3;
    if (Hidden)
        Window.style &= ~WS_VISIBLE;
    RefuseCopies = Refuse;
    IntCompositionOnDisplayChangeBegin();
    RefuseCopies = FALSE;
    if (Late)
    {
        HeldSurface = Top->psurf;
        DrawBeforeReset = 1;
    }
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK(g_Redirects[0].PictureLost == Lost && DrawBeforeReset == 0);
    HOST_CHECK_MSG(Top->DxMergedUpdateId == (Lost ? 0 : 5) && Layer->DxMergedUpdateId == (Lost ? 0 : 5),
                   "lost %u: the picture holds frames %u and %u", Lost, (ULONG)Top->DxMergedUpdateId, (ULONG)Layer->DxMergedUpdateId);
    HOST_CHECK_MSG(Top->DxHiddenUpdateId == Top->DxMergedUpdateId && Layer->DxHiddenUpdateId == Layer->DxMergedUpdateId,
                   "lost %u: frames %u and %u are hidden", Lost, (ULONG)Top->DxHiddenUpdateId, (ULONG)Layer->DxHiddenUpdateId);
    g_Redirects[1].Wnd = g_ChildLayerWnds[1] = NULL;
    RtlZeroMemory(g_DxPublications, 2 * sizeof(g_DxPublications[0]));
}

/* The window lost its picture in an earlier change and has painted since */
static VOID CheckRepainted(BOOL Device)
{
    PWND_REDIRECT r = Begin(Device);

    g_Redirects[0].PictureLost = TRUE;
    IntCompositionOnDisplayChangeBegin();
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK_MSG(!g_Redirects[0].PictureLost && r->FrontValid, "a picture lost before keeps the new one off the screen");
    CheckKept("a repainted window", Device, r, OLD_COLOR);
}

/* The newest frame of an OpenGL window can't be copied out of the buffer that is shown */
static VOID CheckOpenGl(BOOL Device)
{
    PWND_REDIRECT r = Begin(Device);

    g_GlWindows[0] = &Window;
    RefuseCopies = TRUE;
    IntCompositionOnDisplayChangeBegin();
    RefuseCopies = FALSE;
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK_MSG(g_Redirects[0].PictureLost && !r->FrontValid, "an older frame of an OpenGL window is shown");
    g_GlWindows[0] = NULL;
}

int main(void)
{
    ULONG Device;

    KeInitializeEvent(&FrameEvent, SynchronizationEvent, FALSE);
    for (Device = 0; Device < 2; Device++)
    {
        CheckFrames(Device, 0);
        CheckFrames(Device, DWM_DX_PUBLISH_RETAINED);
        CheckFrames(Device, DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP);
        CheckDrawing(Device);
        CheckHidden(Device);
        CheckFailedSwitch(Device);
        CheckFailedCopy(Device);
        CheckMerged(Device, FALSE, FALSE, FALSE);
        CheckMerged(Device, TRUE, FALSE, FALSE);
        CheckMerged(Device, FALSE, TRUE, FALSE);
        CheckMerged(Device, FALSE, FALSE, TRUE);
        CheckRepainted(Device);
        CheckOpenGl(Device);
    }
    return HOST_CHECK_DONE();
}
