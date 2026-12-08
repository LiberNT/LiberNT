/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the window outline the compositor draws around themed frames
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>
#include "../../../../base/system/dwm/framebuttons.h"

#define OUTLINE_SCREEN_WIDTH 64
#define OUTLINE_SCREEN_HEIGHT 48
#define OUTLINE_BACKGROUND 0xFF102030u
#define OUTLINE_COLOR 0x00C08040u

static VOID
TestCoverage(VOID)
{
    const LONG Width = 30, Height = 20;
    ULONG Corner = 0;

    ok(DwmFrameOutlineCoverage(15, -1, Width, Height, 0) == 255, "The top edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(-1, 10, Width, Height, 0) == 255, "The left edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(Width, 10, Width, Height, 0) == 255, "The right edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(15, Height, Width, Height, 0) == 255, "The bottom edge is not fully covered\n");
    ok(DwmFrameOutlineCoverage(-1, -1, Width, Height, 0) == 255, "A square corner is not covered\n");
    ok(DwmFrameOutlineCoverage(15, 0, Width, Height, 0) == 0, "The outline covers the window\n");
    ok(DwmFrameOutlineCoverage(15, -2, Width, Height, 0) == 0, "The outline is wider than one pixel\n");
    ok(DwmFrameOutlineCoverage(15, -1, Width, Height, 8) == 255, "The top edge of a rounded window is not covered\n");
    ok(DwmFrameOutlineCoverage(-1, -1, Width, Height, 8) == 0, "A rounded corner covers its outer corner pixel\n");
    for (LONG Y = -1; Y <= 7; Y++)
    {
        for (LONG X = -1; X <= 7; X++)
        {
            ULONG Cover = DwmFrameOutlineCoverage(X, Y, Width, Height, 8);

            Corner += Cover;
            ok(Cover == DwmFrameOutlineCoverage(Width - 1 - X, Y, Width, Height, 8) &&
                   Cover == DwmFrameOutlineCoverage(X, Height - 1 - Y, Width, Height, 8),
               "The corners of the outline are not symmetric at %ld,%ld\n", X, Y);
        }
    }
    ok(Corner > 255 * 12 && Corner < 255 * 15, "A rounded corner covers %lu instead of a quarter ring of 13.4 pixels\n",
       Corner / 255);
}

static VOID
TestBlend(VOID)
{
    static ULONG Screen[OUTLINE_SCREEN_WIDTH * OUTLINE_SCREEN_HEIGHT];
    RECT Clip = { 0, 0, OUTLINE_SCREEN_WIDTH, OUTLINE_SCREEN_HEIGHT };
    DWM_WIN Window;
    ULONG Changed = 0, Wrong = 0;

    for (UINT i = 0; i < ARRAYSIZE(Screen); i++)
        Screen[i] = OUTLINE_BACKGROUND;
    ZeroMemory(&Window, sizeof(Window));
    Window.x = 110;
    Window.y = 108;
    Window.cx = 30;
    Window.cy = 20;
    DwmFrameBlendOutline(Screen, OUTLINE_SCREEN_WIDTH, OUTLINE_SCREEN_HEIGHT, &Clip, 100, 100, &Window, OUTLINE_COLOR);
    for (LONG Y = 0; Y < OUTLINE_SCREEN_HEIGHT; Y++)
    {
        for (LONG X = 0; X < OUTLINE_SCREEN_WIDTH; X++)
        {
            BOOL Ring = (X >= 9 && X <= 40 && (Y == 7 || Y == 28)) || (Y >= 7 && Y <= 28 && (X == 9 || X == 40));
            ULONG Pixel = Screen[Y * OUTLINE_SCREEN_WIDTH + X];

            Changed += Pixel != OUTLINE_BACKGROUND;
            Wrong += Ring ? Pixel != (0xFF000000u | OUTLINE_COLOR) : Pixel != OUTLINE_BACKGROUND;
        }
    }
    ok(Changed == 2 * 32 + 2 * 20, "The outline changed %lu pixels instead of the 104 around the window\n", Changed);
    ok(Wrong == 0, "%lu pixels differ from a one pixel outline around the window\n", Wrong);

    for (UINT i = 0; i < ARRAYSIZE(Screen); i++)
        Screen[i] = OUTLINE_BACKGROUND;
    SetRect(&Clip, 0, 0, 20, OUTLINE_SCREEN_HEIGHT);
    DwmFrameBlendOutline(Screen, OUTLINE_SCREEN_WIDTH, OUTLINE_SCREEN_HEIGHT, &Clip, 100, 100, &Window, OUTLINE_COLOR);
    Changed = 0;
    for (LONG Y = 0; Y < OUTLINE_SCREEN_HEIGHT; Y++)
    {
        for (LONG X = 20; X < OUTLINE_SCREEN_WIDTH; X++)
            Changed += Screen[Y * OUTLINE_SCREEN_WIDTH + X] != OUTLINE_BACKGROUND;
    }
    ok(Changed == 0, "The outline drew %lu pixels outside the damage clip\n", Changed);
}

static VOID
TestColor(VOID)
{
    static const PCWSTR Names[2] = { LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    WCHAR Saved[2][MAX_PATH];
    DWM_WIN Window;
    BOOL Had[2];
    DWORD Size;
    ULONG Rgb;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) !=
        ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    for (UINT i = 0; i < 2; i++)
    {
        Size = sizeof(Saved[i]);
        Had[i] = RegQueryValueExW(Key, Names[i], NULL, NULL, (LPBYTE)Saved[i], &Size) == ERROR_SUCCESS;
        RegDeleteValueW(Key, Names[i]);
    }
    ZeroMemory(&Window, sizeof(Window));
    Window.cx = 30;
    Window.cy = 20;
    Window.LayerFlags = DWM_WINDOW_NC_SHADOW | DWM_WINDOW_ACTIVE;
    ok(!DwmFrameOutlineColor(&Window, &Rgb), "The default theme has a window outline\n");
    RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
    ok(DwmFrameOutlineColor(&Window, &Rgb), "Breeze windows have no outline\n");
    Window.LayerFlags = DWM_WINDOW_ACTIVE;
    ok(!DwmFrameOutlineColor(&Window, &Rgb), "A window without a frame has an outline\n");
    for (UINT i = 0; i < 2; i++)
    {
        if (Had[i])
            RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, Names[i]);
    }
    RegCloseKey(Key);
}

START_TEST(frame_outline)
{
    TestCoverage();
    TestBlend();
    TestColor();
}
