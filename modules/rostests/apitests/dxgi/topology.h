/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the arrangement of the displays across a test
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

struct TOPOLOGY
{
    DISPLAYCONFIG_PATH_INFO Paths[16];
    DISPLAYCONFIG_MODE_INFO Modes[32];
    UINT32 PathCount, ModeCount;
    RECT Desktop;
    int Monitors;
};

static RECT GetDesktopRect()
{
    RECT Desktop;

    SetRect(&Desktop, 0, 0, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    OffsetRect(&Desktop, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));
    return Desktop;
}

static BOOL SaveTopology(TOPOLOGY *Topology)
{
    Topology->Desktop = GetDesktopRect();
    Topology->Monitors = GetSystemMetrics(SM_CMONITORS);
    Topology->PathCount = _countof(Topology->Paths);
    Topology->ModeCount = _countof(Topology->Modes);
    return QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &Topology->PathCount, Topology->Paths, &Topology->ModeCount,
                              Topology->Modes, NULL) == ERROR_SUCCESS;
}

static void RestoreTopology(TOPOLOGY *Topology)
{
    LONG Result = SetDisplayConfig(Topology->PathCount, Topology->Paths, Topology->ModeCount, Topology->Modes,
                                   SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE | SDC_ALLOW_CHANGES);
    RECT Desktop = GetDesktopRect();

    ok(Result == ERROR_SUCCESS, "restoring the displays returned %ld\n", Result);
    ok(GetSystemMetrics(SM_CMONITORS) == Topology->Monitors, "%d monitors are left, there were %d\n",
       GetSystemMetrics(SM_CMONITORS), Topology->Monitors);
    ok(EqualRect(&Desktop, &Topology->Desktop), "the desktop is %ld,%ld-%ld,%ld, it was %ld,%ld-%ld,%ld\n", Desktop.left,
       Desktop.top, Desktop.right, Desktop.bottom, Topology->Desktop.left, Topology->Desktop.top, Topology->Desktop.right,
       Topology->Desktop.bottom);
}
