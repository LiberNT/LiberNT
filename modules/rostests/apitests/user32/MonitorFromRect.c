/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests MonitorFromRect with rectangles at the coordinate limits and beside several monitors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static BOOL CALLBACK
CountMonitor(
    _In_ HMONITOR Monitor,
    _In_ HDC Dc,
    _In_ LPRECT Rect,
    _In_ LPARAM Param)
{
    (*(UINT *)Param)++;
    return TRUE;
}

typedef struct _MONITOR_LIST
{
    HMONITOR Handle[16];
    RECT Rect[16];
    UINT Count;
} MONITOR_LIST;

static BOOL CALLBACK
AddMonitor(
    _In_ HMONITOR Monitor,
    _In_ HDC Dc,
    _In_ LPRECT Rect,
    _In_ LPARAM Param)
{
    MONITOR_LIST *List = (MONITOR_LIST *)Param;

    if (List->Count == ARRAYSIZE(List->Handle))
        return FALSE;
    List->Handle[List->Count] = Monitor;
    List->Rect[List->Count++] = *Rect;
    return TRUE;
}

static void
CheckNearest(
    _In_ HMONITOR Expected,
    _In_ const RECT *Expect,
    _In_ LONG Left,
    _In_ LONG Top)
{
    RECT Rect = { Left, Top, Left + 40, Top + 40 };
    POINT Point = { Left, Top };
    HMONITOR Monitor;
    HWND Window;

    Monitor = MonitorFromRect(&Rect, MONITOR_DEFAULTTONULL);
    ok(Monitor == NULL, "%s lies on monitor %p\n", wine_dbgstr_rect(&Rect), Monitor);
    Monitor = MonitorFromRect(&Rect, MONITOR_DEFAULTTONEAREST);
    ok(Monitor == Expected, "%s: nearest monitor %p, not %p at %s\n", wine_dbgstr_rect(&Rect), Monitor, Expected,
       wine_dbgstr_rect(Expect));
    Monitor = MonitorFromPoint(Point, MONITOR_DEFAULTTONEAREST);
    ok(Monitor == Expected, "(%ld,%ld): nearest monitor %p, not %p at %s\n", Left, Top, Monitor, Expected,
       wine_dbgstr_rect(Expect));

    Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP, Left, Top, 40, 40, NULL, NULL,
                             NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (Window == NULL)
        return;
    Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
    ok(Monitor == Expected, "window at %s: nearest monitor %p, not %p at %s\n", wine_dbgstr_rect(&Rect), Monitor, Expected,
       wine_dbgstr_rect(Expect));
    DestroyWindow(Window);
}

/* A place that only one monitor faces is nearest to that one, wherever it lies along the monitor's edge */
static void
TestFacingMonitors(void)
{
    MONITOR_LIST List = { { NULL } };
    RECT Desktop = { 0 };
    UINT i, j, Checked = 0;
    BOOL Above, Beside;
    LONG Size;

    EnumDisplayMonitors(NULL, NULL, AddMonitor, (LPARAM)&List);
    for (i = 0; i < List.Count; i++)
        UnionRect(&Desktop, &Desktop, &List.Rect[i]);
    for (i = 0; i < List.Count; i++)
    {
        const RECT *Rect = &List.Rect[i];

        Above = Beside = FALSE;
        for (j = 0; j < List.Count; j++)
        {
            if (j == i)
                continue;
            Above |= List.Rect[j].left < Rect->right && List.Rect[j].right > Rect->left;
            Beside |= List.Rect[j].top < Rect->bottom && List.Rect[j].bottom > Rect->top;
        }
        Size = Rect->right - Rect->left;
        if (!Above && Desktop.bottom + 10 - Rect->bottom < Size / 8)
        {
            CheckNearest(List.Handle[i], Rect, Rect->left + Size / 8, Desktop.bottom + 10);
            CheckNearest(List.Handle[i], Rect, Rect->right - Size / 8 - 40, Desktop.bottom + 10);
            Checked++;
        }
        Size = Rect->bottom - Rect->top;
        if (!Beside && Desktop.right + 10 - Rect->right < Size / 8)
        {
            CheckNearest(List.Handle[i], Rect, Desktop.right + 10, Rect->top + Size / 8);
            CheckNearest(List.Handle[i], Rect, Desktop.right + 10, Rect->bottom - Size / 8 - 40);
            Checked++;
        }
    }
    if (Checked == 0)
        skip("no monitor of %u faces a place outside the desktop alone\n", List.Count);
}

START_TEST(MonitorFromRect)
{
    static const RECT Rects[] =
    {
        { MINLONG, MINLONG, MINLONG + 10, MINLONG + 10 },
        { MAXLONG - 10, MAXLONG - 10, MAXLONG, MAXLONG },
        { MINLONG, MAXLONG - 10, MINLONG + 10, MAXLONG },
        { MAXLONG - 10, MINLONG, MAXLONG, MINLONG + 10 },
    };
    static const RECT Everything = { MINLONG, MINLONG, MAXLONG, MAXLONG };
    static const POINT Points[] =
    {
        { MAXLONG, MAXLONG },
        { MAXLONG, 0 },
        { 0, MAXLONG },
        { MINLONG, MINLONG },
        { MAXLONG - 1, 0 },
    };
    POINT Origin = { 0, 0 };
    HMONITOR Primary, Monitor;
    UINT Count = 0, i;

    ok(EnumDisplayMonitors(NULL, NULL, CountMonitor, (LPARAM)&Count), "EnumDisplayMonitors failed\n");
    Primary = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    ok(Primary != NULL, "no primary monitor\n");
    if (Count != 1)
    {
        TestFacingMonitors();
        return;
    }

    for (i = 0; i < ARRAYSIZE(Rects); i++)
    {
        Monitor = MonitorFromRect(&Rects[i], MONITOR_DEFAULTTONEAREST);
        ok(Monitor == Primary, "rect %u: nearest monitor %p, primary %p\n", i, Monitor, Primary);
        Monitor = MonitorFromRect(&Rects[i], MONITOR_DEFAULTTOPRIMARY);
        ok(Monitor == Primary, "rect %u: default monitor %p, primary %p\n", i, Monitor, Primary);
        Monitor = MonitorFromRect(&Rects[i], MONITOR_DEFAULTTONULL);
        ok(Monitor == NULL, "rect %u: monitor %p without a default\n", i, Monitor);
    }
    Monitor = MonitorFromRect(&Everything, MONITOR_DEFAULTTONULL);
    ok(Monitor == Primary, "whole plane: monitor %p, primary %p\n", Monitor, Primary);

    for (i = 0; i < ARRAYSIZE(Points); i++)
    {
        Monitor = MonitorFromPoint(Points[i], MONITOR_DEFAULTTONEAREST);
        ok(Monitor == Primary, "point %u: nearest monitor %p, primary %p\n", i, Monitor, Primary);
        Monitor = MonitorFromPoint(Points[i], MONITOR_DEFAULTTOPRIMARY);
        ok(Monitor == Primary, "point %u: default monitor %p, primary %p\n", i, Monitor, Primary);
        Monitor = MonitorFromPoint(Points[i], MONITOR_DEFAULTTONULL);
        ok(Monitor == NULL, "point %u: monitor %p without a default\n", i, Monitor);
    }
}
