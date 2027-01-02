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
#include <libernt/colorscheme.h>

static const WCHAR AppMode[] = L"AppsUseLightTheme";

static void CheckFrame(HWND Window, BOOL Expected, const char *Stage)
{
    BOOL Dark = FALSE;
    HRESULT hr;

    hr = DwmGetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    ok(hr == S_OK, "%s DwmGetWindowAttribute returned %#lx\n", Stage, hr);
    if (SUCCEEDED(hr))
        ok(!!Dark == Expected, "%s dark frame %d, expected %d\n", Stage, Dark, Expected);
}

static void NotifyAndCheck(HWND Window, BOOL Dark, const char *Stage)
{
    LRESULT Sent;

    Sent = SendMessageTimeoutW(Window, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                               SMTO_ABORTIFHUNG, 5000, NULL);
    ok(Sent != 0, "%s WM_SETTINGCHANGE failed, error %lu\n", Stage, GetLastError());
    if (Sent)
        CheckFrame(Window, Dark, Stage);
}

static LONG SetAppMode(HKEY Key, const DWORD *Light)
{
    LONG Error;

    if (Light)
        return RegSetValueExW(Key, AppMode, 0, REG_DWORD, (const BYTE *)Light, sizeof(*Light));

    Error = RegDeleteValueW(Key, AppMode);
    return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
}

static void CheckTransitions(HWND Window, HKEY Key, const DWORD *Original, BOOL FallbackDark)
{
    DWORD Light, Type, Size, i;
    LONG Error;

    /* Start and end opposite the fallback so removing the value must change the frame. */
    for (i = 0; i < 3; ++i)
    {
        Light = (i == 1) ? !FallbackDark : FallbackDark;
        Error = SetAppMode(Key, &Light);
        ok(!Error, "Setting app mode to %lu failed, error %ld\n", Light, Error);
        if (Error)
            goto restore;
        NotifyAndCheck(Window, !Light, Light ? "Light" : "Dark");
    }

    Error = SetAppMode(Key, NULL);
    ok(!Error, "Removing app mode failed, error %ld\n", Error);
    if (!Error)
        NotifyAndCheck(Window, FallbackDark, "Missing app mode");

restore:
    Error = SetAppMode(Key, Original);
    ok(!Error, "Restoring app mode failed, error %ld\n", Error);
    Size = sizeof(Light);
    Error = RegQueryValueExW(Key, AppMode, NULL, &Type, (BYTE *)&Light, &Size);
    if (Original)
        ok(!Error && Type == REG_DWORD && Size == sizeof(Light) && Light == *Original,
           "Original app mode %lu was not restored, error %ld\n", *Original, Error);
    else
        ok(Error == ERROR_FILE_NOT_FOUND, "Expected no app mode after restore, error %ld\n", Error);
    NotifyAndCheck(Window, Original ? !*Original : FallbackDark, "Restored");
}

START_TEST(ConsoleFrameMode)
{
    HWND Window = GetConsoleWindow();
    DWORD Light, Type, Size = sizeof(Light);
    WCHAR ClassName[64];
    HKEY Key;
    LONG Error;
    char **Args;
    BOOL Disposable, FallbackDark, Dark;
    const DWORD *Original;

    if (!Window || !GetClassNameW(Window, ClassName, ARRAYSIZE(ClassName)) ||
        (lstrcmpW(ClassName, L"ConsoleWindowClass") && lstrcmpW(ClassName, L"WineConsoleClass")))
    {
        skip("A classic console window is required\n");
        return;
    }

    /* Only opt in with "ConsoleFrameMode disposable" in a throwaway LiberNT profile. */
    Disposable = winetest_get_mainargs(&Args) == 3 && !strcmp(Args[2], "disposable");
    if (Disposable && !is_reactos())
    {
        skip("The shared color scheme fallback is specific to LiberNT\n");
        return;
    }

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, REACTOS_PERSONALIZE_KEY, 0,
                          KEY_QUERY_VALUE | (Disposable ? KEY_SET_VALUE : 0), &Key);
    if (Error)
    {
        skip("Cannot open personalization key, error %ld\n", Error);
        return;
    }

    Error = RegQueryValueExW(Key, AppMode, NULL, &Type, (BYTE *)&Light, &Size);
    if (!Error && Type == REG_DWORD && Size == sizeof(Light))
        Original = &Light;
    else if (Error == ERROR_FILE_NOT_FOUND && is_reactos())
        Original = NULL;
    else
    {
        skip("Cannot use app mode, error %ld\n", Error);
        RegCloseKey(Key);
        return;
    }

    FallbackDark = DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_DARK;
    Dark = Original ? !*Original : FallbackDark;
    CheckFrame(Window, Dark, "Initial");
    if (Disposable)
        CheckTransitions(Window, Key, Original, FallbackDark);
    else
        NotifyAndCheck(Window, Dark, "After WM_SETTINGCHANGE");
    RegCloseKey(Key);
}
