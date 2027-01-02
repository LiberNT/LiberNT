/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The display modes of a display-only adapter are its 32 bits per pixel modes alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(LowColorModes)
{
    DEVMODEW Mode;
    HDC Screen;
    DWORD Index;
    ULONG Modes = 0;
    ULONG Others = 0;

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode), "no current mode (%lu)\n", GetLastError());
    ok_long(Mode.dmBitsPerPel, 32);

    for (Index = 0;; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(NULL, Index, &Mode))
            break;
        if (Mode.dmBitsPerPel == 32)
            Modes++;
        else
            Others++;
    }
    ok(Modes != 0, "no 32 bits per pixel mode\n");
    ok_long(Others, 0);

    Screen = GetDC(NULL);
    ok(Screen != NULL, "no screen DC\n");
    if (Screen == NULL)
        return;
    ok_int(GetDeviceCaps(Screen, BITSPIXEL), 32);
    ok_int(GetDeviceCaps(Screen, PLANES), 1);
    ok_int(GetDeviceCaps(Screen, NUMCOLORS), -1);
    ok((GetDeviceCaps(Screen, RASTERCAPS) & RC_PALETTE) == 0, "the screen has a palette\n");
    ok_int(GetDeviceCaps(Screen, SIZEPALETTE), 0);
    ReleaseDC(NULL, Screen);
}
