/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a display orientation change is applied and reset
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <d3dkmthk.h>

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

static BOOL
DriverOrientation(PCWSTR DeviceName, D3DDDI_ROTATION *Rotation)
{
    NTSTATUS (APIENTRY *pOpenAdapter)(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *);
    NTSTATUS (APIENTRY *pQueryAdapterInfo)(const D3DKMT_QUERYADAPTERINFO *);
    NTSTATUS (APIENTRY *pCloseAdapter)(const D3DKMT_CLOSEADAPTER *);
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CURRENTDISPLAYMODE Current;
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_CLOSEADAPTER Close;
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll");
    NTSTATUS Status;

    pOpenAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTOpenAdapterFromGdiDisplayName");
    pQueryAdapterInfo = (void *)GetProcAddress(Gdi32, "D3DKMTQueryAdapterInfo");
    pCloseAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTCloseAdapter");
    if (!pOpenAdapter || !pQueryAdapterInfo || !pCloseAdapter)
        return FALSE;
    ZeroMemory(&Open, sizeof(Open));
    lstrcpynW(Open.DeviceName, DeviceName, ARRAYSIZE(Open.DeviceName));
    if (pOpenAdapter(&Open) < 0)
        return FALSE;
    ZeroMemory(&Current, sizeof(Current));
    Current.VidPnSourceId = Open.VidPnSourceId;
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
    Query.pPrivateDriverData = &Current;
    Query.PrivateDriverDataSize = sizeof(Current);
    Status = pQueryAdapterInfo(&Query);
    *Rotation = Current.DisplayMode.DisplayOrientation;
    Close.hAdapter = Open.hAdapter;
    pCloseAdapter(&Close);
    return Status >= 0;
}

/* The displays that show the main part of the desktop are all driven in its orientation */
static void
CheckDriverOrientation(D3DDDI_ROTATION Expected)
{
    DISPLAY_DEVICEW Device;
    D3DDDI_ROTATION Rotation;
    DEVMODEW Mode;
    DWORD Index;
    ULONG Checked = 0;

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            !EnumDisplaySettingsExW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode, EDS_ROTATEDMODE) ||
            Mode.dmPosition.x != 0 || Mode.dmPosition.y != 0)
        {
            continue;
        }
        if (!DriverOrientation(Device.DeviceName, &Rotation))
        {
            skip("%ls: no mode of the graphics driver\n", Device.DeviceName);
            continue;
        }
        ok(Rotation == Expected, "%ls is driven in rotation %d, expected %d\n", Device.DeviceName, Rotation, Expected);
        Checked++;
    }
    trace("%lu displays checked\n", Checked);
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
    CheckDriverOrientation(D3DDDI_ROTATION_IDENTITY);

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
    {
        CheckListedOrientations(DMDO_180);
        CheckDriverOrientation(D3DDDI_ROTATION_180);
    }

    Result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "Returning to the registry mode returned %ld\n", Result);
    Orientation = CurrentOrientation();
    ok(Orientation == DMDO_DEFAULT, "Orientation after the return %lu\n", Orientation);
    CheckDriverOrientation(D3DDDI_ROTATION_IDENTITY);
}
