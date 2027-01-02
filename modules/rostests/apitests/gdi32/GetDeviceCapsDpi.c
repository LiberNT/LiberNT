/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that screen and memory DCs report the system DPI as their logical pixels per inch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
void
TestLogicalPixels(HDC Dc, const char *Kind)
{
    int X = GetDeviceCaps(Dc, LOGPIXELSX), Y = GetDeviceCaps(Dc, LOGPIXELSY);

    ok(X == USER_DEFAULT_SCREEN_DPI, "%s: LOGPIXELSX is %d\n", Kind, X);
    ok(Y == USER_DEFAULT_SCREEN_DPI, "%s: LOGPIXELSY is %d\n", Kind, Y);
    ok(MulDiv(32, Y, USER_DEFAULT_SCREEN_DPI) == 32, "%s: a 32 point icon size scales to %d\n", Kind,
       MulDiv(32, Y, USER_DEFAULT_SCREEN_DPI));
}

static
void
TestPhysicalSize(HDC Dc, const char *Kind)
{
    int Dpi = GetDeviceCaps(Dc, LOGPIXELSX);
    int HorzRes = GetDeviceCaps(Dc, HORZRES), VertRes = GetDeviceCaps(Dc, VERTRES);
    int HorzSize = GetDeviceCaps(Dc, HORZSIZE), VertSize = GetDeviceCaps(Dc, VERTSIZE);

    ok(HorzSize == (HorzRes * 254 + Dpi * 5) / (Dpi * 10), "%s: HORZSIZE is %d for %d pixels at %d DPI\n", Kind, HorzSize, HorzRes, Dpi);
    ok(VertSize == (VertRes * 254 + Dpi * 5) / (Dpi * 10), "%s: VERTSIZE is %d for %d pixels at %d DPI\n", Kind, VertSize, VertRes, Dpi);
}

START_TEST(GetDeviceCapsDpi)
{
    HDC Screen, Memory;

    Screen = GetDC(NULL);
    ok(Screen != NULL, "GetDC(NULL) failed\n");
    TestLogicalPixels(Screen, "screen");
    TestPhysicalSize(Screen, "screen");
    Memory = CreateCompatibleDC(Screen);
    ok(Memory != NULL, "CreateCompatibleDC failed\n");
    TestLogicalPixels(Memory, "memory");
    TestPhysicalSize(Memory, "memory");
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    Memory = CreateCompatibleDC(NULL);
    TestLogicalPixels(Memory, "display memory");
    DeleteDC(Memory);
}
