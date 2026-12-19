/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the console frame against the selected application mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <wingdi.h>
#include <winuser.h>
#include <dwmapi.h>

static void CheckFrame(HWND Window, BOOL Expected, const char *Stage)
{
    BOOL Dark = FALSE;
    HRESULT hr;

    hr = DwmGetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    ok(hr == S_OK, "%s DwmGetWindowAttribute returned %#lx\n", Stage, hr);
    if (SUCCEEDED(hr))
        ok(!!Dark == Expected, "%s dark frame %d, expected %d\n", Stage, Dark, Expected);
}

START_TEST(ConsoleFrameMode)
{
    HWND Window = GetConsoleWindow();
    DWORD Light, Size = sizeof(Light);
    LONG Error;
    WCHAR ClassName[64];
    LRESULT Sent;

    if (!Window || !GetClassNameW(Window, ClassName, ARRAYSIZE(ClassName)) ||
        (lstrcmpW(ClassName, L"ConsoleWindowClass") && lstrcmpW(ClassName, L"WineConsoleClass")))
    {
        skip("A classic console window is required\n");
        return;
    }

    Error = RegGetValueW(HKEY_CURRENT_USER,
                         L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                         L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &Size);
    if (Error != ERROR_SUCCESS)
    {
        skip("No explicit app mode, error %ld\n", Error);
        return;
    }

    CheckFrame(Window, !Light, "Initial");
    Sent = SendMessageTimeoutW(Window, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                               SMTO_ABORTIFHUNG, 5000, NULL);
    ok(Sent != 0, "Console did not process WM_SETTINGCHANGE, error %lu\n", GetLastError());
    if (Sent)
        CheckFrame(Window, !Light, "After WM_SETTINGCHANGE");
}
