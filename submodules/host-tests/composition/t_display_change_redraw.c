/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     After a change of the displays only windows without their picture paint again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "display_change.h"

enum { KEPT, LOST, LOST_HIDDEN, UNKNOWN, UNKNOWN_HIDDEN, WINDOWS };

static WND Windows[WINDOWS];
static ULONG Redraws[WINDOWS], Pictures, Regions, Lost;
static REGION Region;
static ULONG RefuseRegion, Desktops;

PWND FASTCALL UserGetInputDesktopWindow(VOID) { return &Desktop; }
VOID APIENTRY UserRedrawDesktopPicture(VOID) { Pictures++; }
VOID APIENTRY UserRedrawDesktop(VOID) { Desktops++; }
PREGION FASTCALL IntSysCreateRectpRgn(INT Left, INT Top, INT Right, INT Bottom)
{
    if (RefuseRegion != 0 && --RefuseRegion == 0)
        return NULL;
    Regions++;
    return &Region;
}
VOID FASTCALL REGION_Delete(PREGION Rgn) { HOST_CHECK(Rgn == &Region); Regions--; }

VOID FASTCALL IntInvalidateWindows(PWND Wnd, PREGION Rgn, ULONG Flags)
{
    HOST_CHECK(Rgn == &Region && (Flags & (RDW_INVALIDATE | RDW_ALLCHILDREN)) == (RDW_INVALIDATE | RDW_ALLCHILDREN));
    if (Wnd == &Window)
        Lost++;
    else if (Wnd >= Windows && Wnd < Windows + WINDOWS)
        Redraws[Wnd - Windows]++;
    else
        HostFail("a window that isn't in the test is painted again");
}

static VOID Change(const char *Case, BOOL Device, BOOL RefuseBegin, BOOL RefuseEnd, ULONG RefusedCopy, LONG Sync, ULONG ExpectedLost,
                   ULONG ExpectedBuffers)
{
    PWND_REDIRECT r = Open(Device);

    Fill(r->psurf, 0x112233);
    r->FrontValid = TRUE;
    Desktop.spwndChild = &Window;
    Lost = 0;
    SyncResult = Sync;
    RefuseBuffers = RefuseBegin;
    RefuseCopies = RefusedCopy == 1;
    IntCompositionOnDisplayChangeBegin();
    RefuseBuffers = RefuseEnd;
    RefuseCopies = RefusedCopy == 2;
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK_MSG(UsedBuffers() == ExpectedBuffers, "%s: %u buffers in use", Case, UsedBuffers());
    HOST_CHECK_MSG(Display.cPdevRefs == 1, "%s: %d references", Case, Display.cPdevRefs);
    HOST_CHECK_MSG(r->FrontValid == !ExpectedLost, "%s: shown at once %d", Case, r->FrontValid);
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK_MSG(Lost == ExpectedLost, "%s: painted again %u times", Case, Lost);
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK_MSG(Lost == ExpectedLost, "%s: painted again %u times later", Case, Lost);
}

static VOID Place(const char *Case, BOOL Device, LONG Move, LONG Grow)
{
    PWND_REDIRECT r = Open(Device);

    Fill(r->psurf, 0x112233);
    r->FrontValid = TRUE;
    Desktop.spwndChild = &Window;
    Lost = 0;
    IntCompositionOnDisplayChangeBegin();
    Window.rcWindow.left = Window.rcClient.left += Move;
    Window.rcWindow.right = Window.rcClient.right += Move + Grow;
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK_MSG(r->cx == CX + Grow, "%s: %d wide", Case, r->cx);
    HOST_CHECK_MSG(r->FrontValid == (Grow == 0), "%s: shown at once %d", Case, r->FrontValid);
    HOST_CHECK_MSG(UsedBuffers() == 2, "%s: %u buffers in use", Case, UsedBuffers());
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK_MSG(Lost == (Grow != 0), "%s: painted again %u times", Case, Lost);
}

enum { COPIED, REFUSED_BEGIN, REFUSED_END, REFUSED_BUFFERS, DRAWN_LATE, STAGES };

static VOID Switch(ULONG Stage)
{
    RefuseCopies = Stage == REFUSED_BEGIN;
    IntCompositionOnDisplayChangeBegin();
    RefuseCopies = Stage == REFUSED_END;
    RefuseBuffers = Stage == REFUSED_BUFFERS;
    DrawBeforeReset = Stage == DRAWN_LATE && HeldSurface != NULL;
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK(DrawBeforeReset == 0);
    RefuseCopies = RefuseBuffers = FALSE;
}

/* Several switches of one change of the displays share the redraw at its end */
static VOID SwitchThrice(BOOL Device, ULONG First, ULONG Second, ULONG Third, BOOL RefuseFirstRegion, BOOL Gl)
{
    PWND_REDIRECT r = Open(Device);
    BOOL Loses;

    Fill(r->psurf, 0x112233);
    Fill(r->psurfFront, 0x112233);
    r->FrontValid = TRUE;
    HeldDc = TRUE;
    HeldSurface = r->psurf;
    g_GlWindows[0] = Gl ? &Window : NULL;
    Desktop.spwndChild = &Window;
    Lost = 0;
    Switch(First);
    Switch(Second);
    Switch(Third);
    Loses = First == DRAWN_LATE || Second == DRAWN_LATE || Third == DRAWN_LATE ||
            (Gl && (First == REFUSED_BEGIN || Second == REFUSED_BEGIN || Third == REFUSED_BEGIN)) ||
            Different(r->psurf, 0x112233) != 0;
    HOST_CHECK_MSG(g_Redirects[0].PictureLost || !Loses, "%s memory, switches %u, %u and %u: the lost picture is forgotten",
                   Device ? "display" : "system", First, Second, Third);
    if (RefuseFirstRegion)
    {
        RefuseRegion = 1;
        HOST_CHECK(IntCompositionRedrawLostPictures() == !Loses);
        HOST_CHECK(Lost == 0 && g_Redirects[0].PictureLost == Loses);
        RefuseRegion = 0;
        Switch(COPIED);
    }
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK_MSG(Lost == Loses, "%s memory, switches %u, %u and %u: %u pixels differ, painted again %u times",
                   Device ? "display" : "system", First, Second, Third, Different(r->psurf, 0x112233), Lost);
    HOST_CHECK(!g_Redirects[0].PictureLost);
    HOST_CHECK(IntCompositionRedrawLostPictures() && Lost == Loses && Regions == 0);

    /* The window paints, and the next change keeps its new picture */
    if (r->psurf == NULL)
        return;
    Fill(r->psurf, 0x445566);
    Fill(r->psurfFront, 0x445566);
    r->FrontValid = TRUE;
    r->BackDirtyValid = FALSE;
    Switch(COPIED);
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK_MSG(Lost == Loses && r->FrontValid && Different(r->psurf, 0x445566) == 0,
                   "%s memory, switches %u, %u and %u: the change after them loses the new picture", Device ? "display" : "system", First, Second, Third);
}

enum { HIDDEN, SHOWN_AGAIN, MINIMIZED, GROWN, REPLACED, WITHOUT_DWM, FAILED_SWITCH, EVENTS };

/* The window changes between two switches, the first one loses its picture or keeps it */
static VOID Between(BOOL Device, ULONG Event, BOOL Loses)
{
    PWND_REDIRECT r = Open(Device);
    BOOL Visible = Event != HIDDEN;
    ULONG Expected = Loses;

    Fill(r->psurf, 0x112233);
    r->FrontValid = TRUE;
    Desktop.spwndChild = &Window;
    Lost = 0;
    Switch(Loses ? REFUSED_END : COPIED);
    if (Event == HIDDEN || Event == SHOWN_AGAIN)
        Window.style &= ~WS_VISIBLE;
    if (Event == MINIMIZED)
        Window.style |= WS_MINIMIZE;
    if (Event == GROWN)
        Window.rcWindow.right = Window.rcClient.right += 4;
    if (Event == REPLACED)
    {
        IntCompositionFreeEntry(&g_Redirects[0]);
        HOST_CHECK(UsedBuffers() == 0);
        HOST_CHECK(IntCompositionAlloc(&Window) == &g_Redirects[0]);
        HOST_CHECK(IntCompositionEnsureSurface(&Window, r) != NULL);
        Fill(r->psurf, 0x112233);
        r->FrontValid = TRUE;
    }
    if (Event == WITHOUT_DWM)
        g_DwmAttached = FALSE;
    if (Event == FAILED_SWITCH)
    {
        IntCompositionOnDisplayChangeBegin();
        IntCompositionOnDisplayChangeEnd(FALSE);
        HOST_CHECK_MSG(Lost == Loses, "a failed switch paints the window %u times, lost %u", Lost, Loses);
    }
    Switch(COPIED);
    if (Event == SHOWN_AGAIN || Event == GROWN)
        Expected = 1;
    if (Event == REPLACED || !Visible)
        Expected = 0;
    if (Event == SHOWN_AGAIN)
        Window.style |= WS_VISIBLE;
    if (Event == WITHOUT_DWM)
    {
        HOST_CHECK(!IntCompositionRedrawLostPictures() && Lost == 0);
        g_DwmAttached = TRUE;
    }
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK_MSG(Lost == Expected, "%s memory, event %u, lost %u: painted again %u times", Device ? "display" : "system", Event, Loses, Lost);
    HOST_CHECK(!g_Redirects[0].PictureLost && !g_LostPicturesOwed);
}

/* The display could not switch, and there is no memory for the region of the window that lost its picture */
static VOID FailedSwitch(ULONG Refused, ULONG ExpectedLost, ULONG ExpectedDesktops)
{
    Fill(Open(FALSE)->psurf, 0x112233);
    Desktop.spwndChild = &Window;
    Lost = Desktops = 0;
    IntCompositionOnDisplayChangeBegin();
    RefuseCopies = TRUE;
    RefuseRegion = Refused;
    IntCompositionOnDisplayChangeEnd(FALSE);
    HOST_CHECK_MSG(Lost == ExpectedLost && Desktops == ExpectedDesktops, "region %u refused: the window was painted %u times, the desktop %u",
                   Refused, Lost, Desktops);
    HOST_CHECK(RefuseRegion == 0 && Regions == 0);
}

int main(void)
{
    ULONG Index, Round, Second, Third;

    Change("system memory", FALSE, FALSE, FALSE, 0, 0, 0, 2);
    Change("system memory, none left for the copy", FALSE, TRUE, FALSE, 0, 0, 0, 2);
    Change("system memory, none left for the new buffers", FALSE, FALSE, TRUE, 0, 0, 1, 0);
    Change("display memory", TRUE, FALSE, FALSE, 0, 0, 0, 2);
    Change("display memory, none left for the copy", TRUE, TRUE, FALSE, 0, 0, 1, 2);
    Change("display memory, none left for the new buffers", TRUE, FALSE, TRUE, 0, 0, 1, 0);
    Change("display memory, the GPU is not done", TRUE, FALSE, FALSE, 0, -1, 1, 2);
    Change("system memory, the copy to the new buffer fails", FALSE, FALSE, FALSE, 2, 0, 1, 2);
    Change("display memory, the copy of the old buffer fails", TRUE, FALSE, FALSE, 1, 0, 1, 2);
    Change("display memory, the copy to the new buffer fails", TRUE, FALSE, FALSE, 2, 0, 1, 2);
    for (Index = 0; Index < 2; Index++)
    {
        Place("moved", Index, 30, 0);
        Place("wider", Index, 0, 4);
        Place("narrower", Index, 0, -4);
    }
    for (Index = 0; Index < STAGES; Index++)
    {
        for (Second = 0; Second < STAGES; Second++)
        {
            for (Third = 0; Third < STAGES; Third++)
            {
                for (Round = 0; Round < 8; Round++)
                    SwitchThrice(Round & 1, Index, Second, Third, (Round & 2) != 0, (Round & 4) != 0);
            }
        }
    }
    g_GlWindows[0] = NULL;
    for (Index = 0; Index < EVENTS; Index++)
    {
        for (Round = 0; Round < 2; Round++)
        {
            Between(Round, Index, FALSE);
            Between(Round, Index, TRUE);
        }
    }
    FailedSwitch(0, 1, 0);
    FailedSwitch(1, 0, 1);
    gbCompositionEnabled = g_DwmAttached = FALSE;
    Pictures = 0;

    Desktop.spwndChild = &Windows[0];
    for (Index = 0; Index < WINDOWS; Index++)
    {
        Windows[Index].spwndNext = Index + 1 < WINDOWS ? &Windows[Index + 1] : NULL;
        Windows[Index].style = Index == LOST_HIDDEN || Index == UNKNOWN_HIDDEN ? 0 : WS_VISIBLE;
        if (Index < UNKNOWN)
        {
            g_Redirects[Index].Wnd = g_RedirectWnds[Index] = &Windows[Index];
            g_Redirects[Index].PictureLost = Index != KEPT;
        }
    }
    g_RedirectHighWater = UNKNOWN;

    HOST_CHECK(!IntCompositionRedrawLostPictures());
    gbCompositionEnabled = TRUE;
    HOST_CHECK(!IntCompositionRedrawLostPictures());
    HOST_CHECK(Pictures == 0 && g_Redirects[LOST].PictureLost);
    g_DwmAttached = TRUE;
    for (Round = 1; Round <= 2; Round++)
    {
        HOST_CHECK(IntCompositionRedrawLostPictures());
        HOST_CHECK(Pictures == Round);
        HOST_CHECK(Redraws[KEPT] == 0);
        HOST_CHECK(Redraws[LOST] == 1);
        HOST_CHECK(Redraws[LOST_HIDDEN] == 0);
        HOST_CHECK(Redraws[UNKNOWN] == Round);
        HOST_CHECK(Redraws[UNKNOWN_HIDDEN] == 0);
        HOST_CHECK(Regions == 0);
        for (Index = 0; Index < UNKNOWN; Index++)
            HOST_CHECK(!g_Redirects[Index].PictureLost);
    }

    /* Without memory for a region the caller has to paint the whole desktop, and the other windows are painted still */
    g_Redirects[LOST].PictureLost = TRUE;
    RefuseRegion = 1;
    HOST_CHECK(!IntCompositionRedrawLostPictures());
    HOST_CHECK(RefuseRegion == 0 && Redraws[LOST] == 1 && Redraws[UNKNOWN] == 3);
    HOST_CHECK(g_Redirects[LOST].PictureLost);
    HOST_CHECK(IntCompositionRedrawLostPictures());
    HOST_CHECK(Redraws[LOST] == 2 && !g_Redirects[LOST].PictureLost);
    return HOST_CHECK_DONE();
}
