/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display that changes while Explorer sets its work area keeps the room of its taskbar
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "traywndhost.h"

#define THE_MONITOR ((HMONITOR)0x10)
#define TASKBAR 48

static RECT g_Monitor, g_Work, g_Enumerated;
static unsigned g_Set;

static RECT MakeRect(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    RECT Rect = { Left, Top, Right, Bottom };
    return Rect;
}

static bool Same(const RECT &A, const RECT &B)
{
    return A.left == B.left && A.top == B.top && A.right == B.right && A.bottom == B.bottom;
}

static bool Meet(const RECT &A, const RECT &B)
{
    return max(A.left, B.left) < min(A.right, B.right) && max(A.top, B.top) < min(A.bottom, B.bottom);
}

extern "C" BOOL WINAPI EqualRect(const RECT *A, const RECT *B)
{
    return Same(*A, *B);
}

extern "C" BOOL WINAPI IsRectEmpty(const RECT *Rect)
{
    return Rect->left >= Rect->right || Rect->top >= Rect->bottom;
}

extern "C" BOOL WINAPI SubtractRect(RECT *Result, const RECT *From, const RECT *Part)
{
    RECT Left = *From;

    if (Meet(*From, *Part))
    {
        if (Part->left <= From->left && Part->right >= From->right)
        {
            if (Part->top <= From->top)
                Left.top = min(Part->bottom, From->bottom);
            else if (Part->bottom >= From->bottom)
                Left.bottom = Part->top;
        }
        else if (Part->top <= From->top && Part->bottom >= From->bottom)
        {
            if (Part->left <= From->left)
                Left.left = Part->right;
            else if (Part->right >= From->right)
                Left.right = Part->left;
        }
    }
    if (IsRectEmpty(&Left))
        Left = MakeRect(0, 0, 0, 0);
    *Result = Left;
    return !IsRectEmpty(Result);
}

extern "C" HMONITOR WINAPI MonitorFromRect(const RECT *Rect, DWORD Flags)
{
    return Meet(*Rect, g_Monitor) || Flags != MONITOR_DEFAULTTONULL ? THE_MONITOR : NULL;
}

extern "C" BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, MONITORINFO *Info)
{
    if (Monitor != THE_MONITOR)
        return FALSE;
    Info->rcMonitor = g_Monitor;
    Info->rcWork = g_Work;
    Info->dwFlags = 0;
    return TRUE;
}

/* The checks of the window manager: an empty rectangle and one that leaves the display are refused */
extern "C" BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Param, PVOID Data, UINT Flags)
{
    const RECT *Work = (const RECT *)Data;

    (void)Param;
    (void)Flags;
    if (Action != SPI_SETWORKAREA || IsRectEmpty(Work) || Work->left < g_Monitor.left || Work->top < g_Monitor.top ||
        Work->right > g_Monitor.right || Work->bottom > g_Monitor.bottom)
    {
        return FALSE;
    }
    g_Work = *Work;
    g_Set++;
    return TRUE;
}

/* The rectangles are listed first: the display can change before the callback runs */
extern "C" BOOL WINAPI EnumDisplayMonitors(HDC hdc, const RECT *Clip, MONITORENUMPROC Proc, LPARAM Param)
{
    RECT Listed = g_Enumerated;

    (void)Clip;
    return Proc(THE_MONITOR, hdc, &Listed, Param);
}

static void SetDisplay(const RECT &Monitor, LONG Reserved)
{
    g_Monitor = g_Work = g_Enumerated = Monitor;
    g_Work.bottom -= Reserved;
    g_Set = 0;
}

static const RECT Small = { 1280, 0, 2080, 600 }, Large = { 1280, 0, 2304, 768 };

static void TestSecondaryTaskbar(void)
{
    CComObject<CSecondaryTrayWindow> Tray;

    Tray.m_Edge = ABE_BOTTOM;
    Tray.m_Thickness = TASKBAR;
    Tray.m_rcMonitor = Small;

    SetDisplay(Small, 0);
    Tray.SetWorkArea(TRUE);
    CHECK(Same(g_Work, MakeRect(1280, 0, 2080, 552)));
    CHECK(g_Set == 1);
    Tray.SetWorkArea(TRUE);
    CHECK(g_Set == 1);
    Tray.SetWorkArea(FALSE);
    CHECK(Same(g_Work, Small));

    /* The display grew after the taskbar was created for it */
    SetDisplay(Large, TASKBAR);
    Tray.SetWorkArea(TRUE);
    CHECK(Same(g_Work, MakeRect(1280, 0, 2304, 720)));
    CHECK(g_Set == 0);

    /* The next update moves the taskbar and reserves its room */
    SetDisplay(Large, 0);
    Tray.m_rcMonitor = Large;
    Tray.SetWorkArea(TRUE);
    CHECK(Same(g_Work, MakeRect(1280, 0, 2304, 720)));

    /* The display shrank */
    SetDisplay(Small, TASKBAR);
    Tray.SetWorkArea(TRUE);
    CHECK(Same(g_Work, MakeRect(1280, 0, 2080, 552)));

    /* A taskbar gives back the room of its own display only, also when another display has its place now */
    Tray.m_rcMonitor = Small;
    SetDisplay(Small, TASKBAR);
    Tray.SetWorkArea(FALSE);
    CHECK(Same(g_Work, Small));
    SetDisplay(MakeRect(800, 0, 2080, 800), TASKBAR);
    Tray.SetWorkArea(FALSE);
    CHECK(Same(g_Work, MakeRect(800, 0, 2080, 752)));
    CHECK(g_Set == 0);

    /* The display of the taskbar is gone */
    SetDisplay(MakeRect(0, 0, 1280, 800), TASKBAR);
    Tray.SetWorkArea(TRUE);
    Tray.SetWorkArea(FALSE);
    CHECK(Same(g_Work, MakeRect(0, 0, 1280, 752)));
    CHECK(g_Set == 0);
}

static void TestAllWorkAreas(void)
{
    CComObject<CTrayWindow> Tray;

    g_TaskbarSettings.Placement.HidesItself = FALSE;
    SetDisplay(Large, TASKBAR);
    Tray.RecomputeAllWorkareas();
    CHECK(Same(g_Work, MakeRect(1280, 0, 2304, 720)));

    /* The display changed between the listing and the callback */
    SetDisplay(Large, TASKBAR);
    g_Enumerated = Small;
    Tray.RecomputeAllWorkareas();
    CHECK(Same(g_Work, MakeRect(1280, 0, 2304, 720)));
    SetDisplay(Small, TASKBAR);
    g_Enumerated = Large;
    Tray.RecomputeAllWorkareas();
    CHECK(Same(g_Work, MakeRect(1280, 0, 2080, 552)));

    g_TaskbarSettings.Placement.HidesItself = TRUE;
    SetDisplay(Large, TASKBAR);
    g_Enumerated = Small;
    Tray.RecomputeAllWorkareas();
    CHECK(Same(g_Work, Large));
    g_TaskbarSettings.Placement.HidesItself = FALSE;
}

int main()
{
    TestSecondaryTaskbar();
    TestAllWorkAreas();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
