/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A 32 bit program older than Windows 8 finds 16 and 8 bit modes on a 32 bit desktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <wine/test.h>

static DEVMODEW desktop;
static UINT told, told_count;

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_DISPLAYCHANGE)
    {
        told = (UINT)wparam;
        ++told_count;
        ok(LOWORD(lparam) == desktop.dmPelsWidth && HIWORD(lparam) == desktop.dmPelsHeight, "told a size of %ux%u\n",
           LOWORD(lparam), HIWORD(lparam));
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LONG change(UINT bits, DWORD fields, DWORD flags)
{
    DEVMODEW mode;

    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    mode.dmFields = fields;
    mode.dmPelsWidth = desktop.dmPelsWidth;
    mode.dmPelsHeight = desktop.dmPelsHeight;
    mode.dmBitsPerPel = bits;
    return ChangeDisplaySettingsExW(NULL, &mode, NULL, flags, NULL);
}

static void check_depth(const char *when, UINT bits)
{
    DEVMODEW mode;
    HDC screen, memory;

    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    ok(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode), "%s: no current mode\n", when);
    ok(mode.dmBitsPerPel == bits, "%s: the current mode has %lu bits, expected %u\n", when, mode.dmBitsPerPel, bits);
    ok(mode.dmPelsWidth == desktop.dmPelsWidth && mode.dmPelsHeight == desktop.dmPelsHeight, "%s: %lux%lu\n", when,
       mode.dmPelsWidth, mode.dmPelsHeight);
    ok(EnumDisplaySettingsW(NULL, ENUM_REGISTRY_SETTINGS, &mode), "%s: no stored mode\n", when);
    ok(mode.dmBitsPerPel == 32, "%s: the stored mode has %lu bits\n", when, mode.dmBitsPerPel);
    screen = GetDC(NULL);
    memory = CreateCompatibleDC(screen);
    ok(GetDeviceCaps(screen, BITSPIXEL) == (int)bits && GetDeviceCaps(memory, BITSPIXEL) == (int)bits,
       "%s: the screen has %d bits, a memory DC %d\n", when, GetDeviceCaps(screen, BITSPIXEL), GetDeviceCaps(memory, BITSPIXEL));
    ok(GetDeviceCaps(screen, PLANES) == 1 && GetDeviceCaps(screen, NUMRESERVED) == 20, "%s: %d planes, %d reserved\n", when,
       GetDeviceCaps(screen, PLANES), GetDeviceCaps(screen, NUMRESERVED));
    ok(!(GetDeviceCaps(screen, RASTERCAPS) & RC_PALETTE) == (bits != 8), "%s: raster capabilities %#x\n", when,
       GetDeviceCaps(screen, RASTERCAPS));
    ok(GetDeviceCaps(screen, SIZEPALETTE) == (bits == 8 ? 256 : 0), "%s: a palette of %d\n", when,
       GetDeviceCaps(screen, SIZEPALETTE));
    DeleteDC(memory);
    ReleaseDC(NULL, screen);
}

static void pump(void)
{
    MSG message;

    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&message);
}

static void test_list(BOOL emulated)
{
    UINT i, count[3] = { 0 };
    DEVMODEW mode;

    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    for (i = 0; EnumDisplaySettingsW(NULL, i, &mode); i++)
    {
        ok(mode.dmBitsPerPel == 32 || mode.dmBitsPerPel == 16 || mode.dmBitsPerPel == 8, "mode %u has %lu bits\n", i,
           mode.dmBitsPerPel);
        ++count[mode.dmBitsPerPel == 32 ? 0 : mode.dmBitsPerPel == 16 ? 1 : 2];
    }
    ok(count[0] != 0, "no 32 bit mode\n");
    ok(count[1] == (emulated ? count[0] : 0) && count[2] == count[1], "%u modes of 32 bits, %u of 16 and %u of 8\n", count[0],
       count[1], count[2]);
}

static void test_change(HWND window, BOOL emulated)
{
    static const UINT depths[] = { 0, 1, 4, 8, 15, 16, 24, 32, 48, 64 };
    const DWORD size = DM_PELSWIDTH | DM_PELSHEIGHT, all = size | DM_BITSPERPEL;
    const LONG low = emulated ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_BADMODE;
    DEVMODEW bad;
    MSG message;
    LONG result;
    UINT i, k;

    for (i = 0; i < ARRAYSIZE(depths); i++)
    {
        const UINT bits = depths[i];
        const LONG expected = bits == 8 || bits == 16 ? low : bits == 24 || bits == 32 ? DISP_CHANGE_SUCCESSFUL : DISP_CHANGE_BADMODE;

        result = change(bits, all, CDS_TEST);
        ok(result == expected, "a test of %u bits returned %ld, expected %ld\n", bits, result, expected);
    }
    check_depth("after the tests", 32);

    for (i = 0; i < 2; i++)
    {
        const UINT bits = i ? 8 : 16;

        for (k = 0; k < 2; k++)
        {
            pump();
            told = told_count = 0;
            result = change(bits, all, k ? 0 : CDS_FULLSCREEN);
            ok(result == low, "a change to %u bits returned %ld\n", bits, result);
            while (emulated && !told_count && GetMessageW(&message, NULL, 0, 0) > 0)
                DispatchMessageW(&message);
            if (emulated)
                ok(told_count != 0 && told == bits, "%u bits: told %u times, last %u bits\n", bits, told_count, told);
            check_depth("after a change", emulated ? bits : 32);
        }
    }
    memset(&bad, 0, sizeof(bad));
    bad.dmSize = sizeof(bad);
    bad.dmFields = all;
    bad.dmPelsWidth = 1234;
    bad.dmPelsHeight = 777;
    bad.dmBitsPerPel = 16;
    result = ChangeDisplaySettingsExW(NULL, &bad, NULL, CDS_FULLSCREEN, NULL);
    ok(result == DISP_CHANGE_BADMODE, "1234x777 returned %ld\n", result);
    check_depth("after a refused change", emulated ? 8 : 32);

    result = change(0, size, CDS_FULLSCREEN);
    ok(result == DISP_CHANGE_SUCCESSFUL, "a change without a depth returned %ld\n", result);
    pump();
    check_depth("after a change without a depth", 32);

    change(16, all, CDS_FULLSCREEN);
    result = change(24, all, CDS_FULLSCREEN);
    ok(result == DISP_CHANGE_SUCCESSFUL, "a change to 24 bits returned %ld\n", result);
    check_depth("after a change to 24 bits", 32);

    change(16, DM_BITSPERPEL, CDS_FULLSCREEN);
    check_depth("after a change of the depth alone", emulated ? 16 : 32);
    result = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    ok(result == DISP_CHANGE_SUCCESSFUL, "the way back returned %ld\n", result);
    check_depth("after the way back", 32);
}

START_TEST(LowDepthModes)
{
    const BOOL emulated = sizeof(void *) == 4;
    WNDCLASSW window_class;
    HWND window;

    memset(&desktop, 0, sizeof(desktop));
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &desktop);
    if (desktop.dmBitsPerPel != 32)
    {
        skip("the desktop has %lu bits\n", desktop.dmBitsPerPel);
        return;
    }
    memset(&window_class, 0, sizeof(window_class));
    window_class.lpfnWndProc = window_proc;
    window_class.lpszClassName = L"LowDepthModes";
    RegisterClassW(&window_class);
    window = CreateWindowW(L"LowDepthModes", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(window != NULL, "no window\n");
    test_list(emulated);
    test_change(window, emulated);
    DestroyWindow(window);
}
