/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that GetPixel on the screen returns the pixel drawn there, and CLR_INVALID when it cannot be read
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <windows.h>

static void CheckRoundTrip(HDC screen, COLORREF color)
{
    COLORREF set, get;

    set = SetPixel(screen, 1, 1, color);
    get = GetPixel(screen, 1, 1);
    ok(set == color, "SetPixel(%06lx) returned %08lx\n", color, set);
    ok(get == color, "GetPixel after SetPixel(%06lx) returned %08lx\n", color, get);
}

START_TEST(PixelReadBack)
{
    HDC screen = GetDC(NULL);

    ok(screen != NULL, "GetDC(NULL) failed: %lu\n", GetLastError());
    if (!screen)
        return;
    CheckRoundTrip(screen, RGB(1, 2, 3));
    CheckRoundTrip(screen, RGB(255, 255, 255));
    CheckRoundTrip(screen, RGB(0, 0, 0));
    ReleaseDC(NULL, screen);
}

START_TEST(PixelReadFailure)
{
    HDC screen = GetDC(NULL);
    HANDLE fail;
    COLORREF get;

    ok(screen != NULL, "GetDC(NULL) failed: %lu\n", GetLastError());
    if (!screen)
        return;
    ok(SetPixel(screen, 1, 1, RGB(1, 2, 3)) == RGB(1, 2, 3), "SetPixel failed\n");
    fail = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTGdiFailPixelCopy");
    ok(fail != NULL, "could not create the copy fault: %lu\n", GetLastError());
    if (fail)
    {
        get = GetPixel(screen, 1, 1);
        ok(get == CLR_INVALID, "GetPixel with its copy failing returned %08lx\n", get);
        CloseHandle(fail);
    }
    get = GetPixel(screen, 1, 1);
    ok(get == RGB(1, 2, 3), "GetPixel once the copy works again returned %08lx\n", get);
    ReleaseDC(NULL, screen);
}
