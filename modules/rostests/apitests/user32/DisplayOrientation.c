/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a display orientation change is applied and reset
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static DWORD
CurrentOrientation(void)
{
    DEVMODEW Mode = { 0 };

    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, &Mode, EDS_ROTATEDMODE),
       "EnumDisplaySettingsExW failed\n");
    ok(Mode.dmFields & DM_DISPLAYORIENTATION, "Current mode fields 0x%lx\n", Mode.dmFields);
    return Mode.dmDisplayOrientation;
}

static void
CheckListedOrientations(DWORD Current)
{
    DEVMODEW Mode;
    DWORD Index;
    BOOL Rotated = FALSE;

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(NULL, Index, &Mode, 0))
            break;
        ok(Mode.dmDisplayOrientation == Current, "Mode %lu orientation %lu, current %lu\n",
           Index, Mode.dmDisplayOrientation, Current);
    }
    ok(Index != 0, "No mode listed\n");

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(NULL, Index, &Mode, EDS_ROTATEDMODE))
            break;
        if (Mode.dmDisplayOrientation != Current)
            Rotated = TRUE;
    }
    ok(Rotated, "No mode of another orientation listed with EDS_ROTATEDMODE\n");
}

START_TEST(DisplayOrientation)
{
    DEVMODEW Start = { 0 }, Mode = { 0 };
    DWORD Orientation;
    LONG Result;

    Start.dmSize = sizeof(Start);
    ok(EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, &Start, EDS_ROTATEDMODE),
       "EnumDisplaySettingsExW failed\n");
    ok(Start.dmDisplayOrientation == DMDO_DEFAULT, "Start orientation %lu\n", Start.dmDisplayOrientation);
    CheckListedOrientations(DMDO_DEFAULT);

    Mode = Start;
    Mode.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmDisplayOrientation = DMDO_180;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Orientation change returned %ld\n", Result);

    Orientation = CurrentOrientation();
    ok(Orientation == DMDO_180, "Orientation after the change %lu\n", Orientation);
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, &Mode, 0), "EnumDisplaySettingsExW failed\n");
    ok(Mode.dmPelsWidth == Start.dmPelsWidth && Mode.dmPelsHeight == Start.dmPelsHeight,
       "Rotated mode %lux%lu, start %lux%lu\n", Mode.dmPelsWidth, Mode.dmPelsHeight,
       Start.dmPelsWidth, Start.dmPelsHeight);
    if (Orientation == DMDO_180)
        CheckListedOrientations(DMDO_180);

    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Returning to the registry mode returned %ld\n", Result);
    Orientation = CurrentOrientation();
    ok(Orientation == DMDO_DEFAULT, "Orientation after the return %lu\n", Orientation);
}
