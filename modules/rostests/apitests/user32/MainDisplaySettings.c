/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display settings asked without a device name are those of the main display
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static BOOL
FindMainDisplay(DISPLAY_DEVICEW *Main, ULONG *Attached)
{
    DISPLAY_DEVICEW Device;
    BOOL Found = FALSE;
    DWORD Index;

    *Attached = 0;
    for (Index = 0;; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return Found;
        *Attached += (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0;
        if (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        {
            *Main = Device;
            Found = TRUE;
        }
    }
}

static VOID
CompareMode(PCWSTR Name, DWORD Number)
{
    DEVMODEW Named, Unnamed;
    BOOL NamedFound, UnnamedFound;

    ZeroMemory(&Named, sizeof(Named));
    ZeroMemory(&Unnamed, sizeof(Unnamed));
    Named.dmSize = sizeof(Named);
    Unnamed.dmSize = sizeof(Unnamed);
    NamedFound = EnumDisplaySettingsW(Name, Number, &Named);
    UnnamedFound = EnumDisplaySettingsW(NULL, Number, &Unnamed);
    ok(NamedFound, "mode %#lx of %ls is missing\n", Number, Name);
    ok(UnnamedFound, "mode %#lx of the main display is missing\n", Number);
    ok(Named.dmPelsWidth == Unnamed.dmPelsWidth && Named.dmPelsHeight == Unnamed.dmPelsHeight &&
       Named.dmBitsPerPel == Unnamed.dmBitsPerPel && Named.dmDisplayFrequency == Unnamed.dmDisplayFrequency,
       "mode %#lx is %lux%lux%lu for %ls and %lux%lux%lu without a name\n", Number, Named.dmPelsWidth, Named.dmPelsHeight,
       Named.dmBitsPerPel, Name, Unnamed.dmPelsWidth, Unnamed.dmPelsHeight, Unnamed.dmBitsPerPel);
}

START_TEST(MainDisplaySettings)
{
    DISPLAY_DEVICEW Main;
    ULONG Attached;

    if (!FindMainDisplay(&Main, &Attached))
    {
        skip("no main display\n");
        return;
    }
    trace("%lu displays on the desktop\n", Attached);
    CompareMode(Main.DeviceName, 0);
    CompareMode(Main.DeviceName, ENUM_CURRENT_SETTINGS);
    if (Attached < 2)
        skip("one display on the desktop\n");
}
