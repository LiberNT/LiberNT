/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a display orientation change is applied or refused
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

START_TEST(DisplayOrientation)
{
    DEVMODEW Start = { 0 }, Mode;
    DWORD Orientation;
    LONG Result;

    Start.dmSize = sizeof(Start);
    ok(EnumDisplaySettingsExW(NULL, ENUM_CURRENT_SETTINGS, &Start, EDS_ROTATEDMODE),
       "EnumDisplaySettingsExW failed\n");
    ok(Start.dmDisplayOrientation == DMDO_DEFAULT, "Start orientation %lu\n", Start.dmDisplayOrientation);

    Mode = Start;
    Mode.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmDisplayOrientation = DMDO_180;
    Result = ChangeDisplaySettingsExW(NULL, &Mode, NULL, 0, NULL);
    trace("Orientation change returned %ld\n", Result);
    ok(Result == DISP_CHANGE_SUCCESSFUL || Result == DISP_CHANGE_BADMODE,
       "Orientation change returned %ld\n", Result);

    Orientation = CurrentOrientation();
    if (Result == DISP_CHANGE_SUCCESSFUL)
        ok(Orientation == DMDO_180, "Successful change left orientation %lu\n", Orientation);
    else
        ok(Orientation == DMDO_DEFAULT, "Refused change left orientation %lu\n", Orientation);

    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Returning to the registry mode returned %ld\n", Result);
    Orientation = CurrentOrientation();
    ok(Orientation == DMDO_DEFAULT, "Orientation after the return %lu\n", Orientation);
}
