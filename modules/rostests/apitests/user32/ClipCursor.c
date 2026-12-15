/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pointer is confined to the whole desktop until ClipCursor confines it further
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static void CheckClip(const RECT *Expected, const char *When)
{
    RECT Clip = { -1, -1, -1, -1 };

    ok(GetClipCursor(&Clip), "%s: GetClipCursor failed, error %lu\n", When, GetLastError());
    ok(EqualRect(&Clip, Expected), "%s: the pointer is confined to %ld,%ld-%ld,%ld, expected %ld,%ld-%ld,%ld\n", When,
       Clip.left, Clip.top, Clip.right, Clip.bottom, Expected->left, Expected->top, Expected->right, Expected->bottom);
}

static BOOL CALLBACK ClipToMonitor(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    RECT Clip = *Rect;

    UNREFERENCED_PARAMETER(Monitor);
    UNREFERENCED_PARAMETER(Dc);
    InflateRect(&Clip, -10, -10);
    ok(ClipCursor(&Clip), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Clip, "inside one monitor");
    ok(ClipCursor(NULL), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip((const RECT *)Param, "after the pointer was released");
    return TRUE;
}

static void CheckDesktop(void)
{
    RECT Desktop, Larger;

    SetRect(&Desktop, 0, 0, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    OffsetRect(&Desktop, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));

    ok(ClipCursor(NULL), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Desktop, "not confined");

    EnumDisplayMonitors(NULL, NULL, ClipToMonitor, (LPARAM)&Desktop);

    Larger = Desktop;
    InflateRect(&Larger, 50, 50);
    ok(ClipCursor(&Larger), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Desktop, "beyond the desktop");
    ok(ClipCursor(NULL), "ClipCursor failed, error %lu\n", GetLastError());
    CheckClip(&Desktop, "released again");
}

START_TEST(ClipCursor)
{
    DISPLAYCONFIG_PATH_INFO Paths[16];
    DISPLAYCONFIG_MODE_INFO Modes[32];
    UINT32 PathCount = _countof(Paths), ModeCount = _countof(Modes);
    LONG Result;

    CheckDesktop();
    if (GetSystemMetrics(SM_CMONITORS) > 1)
        return;
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL) != ERROR_SUCCESS ||
        SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND) != ERROR_SUCCESS)
    {
        skip("the displays cannot be extended\n");
        return;
    }
    if (GetSystemMetrics(SM_CMONITORS) > 1)
        CheckDesktop();
    else
        skip("one display only\n");
    Result = SetDisplayConfig(PathCount, Paths, ModeCount, Modes,
                              SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES);
    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
}
