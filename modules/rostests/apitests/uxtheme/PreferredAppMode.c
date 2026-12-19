/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the dark mode opt-in of an application and of its windows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

typedef int (WINAPI *PFN_SET_PREFERRED_APP_MODE)(int);
typedef BOOLEAN (WINAPI *PFN_ALLOW_DARK_MODE_FOR_WINDOW)(HWND, BOOLEAN);
typedef BOOLEAN (WINAPI *PFN_IS_DARK_MODE_ALLOWED_FOR_WINDOW)(HWND);

enum { AppModeDefault, AppModeAllowDark, AppModeForceDark, AppModeForceLight };

static COLORREF
ItemsViewColor(HWND hWnd, int Property)
{
    COLORREF Color = CLR_INVALID;
    HTHEME hTheme = OpenThemeData(hWnd, L"ItemsView");

    if (!hTheme)
        return CLR_INVALID;
    if (FAILED(GetThemeColor(hTheme, 0, 0, Property, &Color)))
        Color = CLR_INVALID;
    CloseThemeData(hTheme);
    return Color;
}

typedef BOOLEAN (WINAPI *PFN_SHOULD_APPS_USE_DARK_MODE)(void);

START_TEST(PreferredAppMode)
{
    HMODULE hUxTheme = GetModuleHandleW(L"uxtheme.dll");
    PFN_SET_PREFERRED_APP_MODE pSetPreferredAppMode;
    PFN_ALLOW_DARK_MODE_FOR_WINDOW pAllowDarkModeForWindow;
    PFN_IS_DARK_MODE_ALLOWED_FOR_WINDOW pIsDarkModeAllowedForWindow;
    PFN_SHOULD_APPS_USE_DARK_MODE pShouldAppsUseDarkMode;
    COLORREF DarkText, LightText, DarkFill, LightFill;
    HWND hWnd;
    int OriginalMode, Previous;
    BOOLEAN WasAllowed;
    DWORD Error;

    pSetPreferredAppMode = (PFN_SET_PREFERRED_APP_MODE)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135));
    pAllowDarkModeForWindow = (PFN_ALLOW_DARK_MODE_FOR_WINDOW)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
    pIsDarkModeAllowedForWindow = (PFN_IS_DARK_MODE_ALLOWED_FOR_WINDOW)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(137));
    if (!pSetPreferredAppMode || !pAllowDarkModeForWindow || !pIsDarkModeAllowedForWindow)
    {
        skip("Dark mode ordinals are not exported\n");
        return;
    }

    OriginalMode = pSetPreferredAppMode(AppModeAllowDark);
    ok(OriginalMode == AppModeDefault, "first SetPreferredAppMode returned %d\n", OriginalMode);
    Previous = pSetPreferredAppMode(AppModeForceDark);
    ok(Previous == AppModeAllowDark, "SetPreferredAppMode returned %d, expected the previous mode\n", Previous);

    hWnd = CreateWindowExW(0, L"STATIC", L"PreferredAppMode", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
                           NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!hWnd)
    {
        pSetPreferredAppMode(OriginalMode);
        return;
    }

    ok(!pIsDarkModeAllowedForWindow(hWnd), "a new window allows dark mode\n");
    SetLastError(0xdeadbeef);
    WasAllowed = pAllowDarkModeForWindow(hWnd, TRUE);
    Error = GetLastError();
    ok(!WasAllowed, "First opt-in reported an existing opt-in\n");
    ok(Error == 0xdeadbeef, "Opt-in set last error to %#lx\n", Error);
    ok(pIsDarkModeAllowedForWindow(hWnd), "IsDarkModeAllowedForWindow is FALSE after allowing\n");
    ok(pAllowDarkModeForWindow(hWnd, TRUE), "Repeated opt-in did not report the previous opt-in\n");
    ok(pAllowDarkModeForWindow(hWnd, FALSE), "Opt-out did not report the previous opt-in\n");
    ok(!pIsDarkModeAllowedForWindow(hWnd), "IsDarkModeAllowedForWindow is TRUE after disallowing\n");
    SetLastError(0xdeadbeef);
    WasAllowed = pAllowDarkModeForWindow(hWnd, FALSE);
    Error = GetLastError();
    ok(!WasAllowed, "Repeated opt-out reported a previous opt-in\n");
    ok(Error == 0xdeadbeef, "Repeated opt-out set last error to %#lx\n", Error);

    pSetPreferredAppMode(AppModeForceLight);
    ok(!pAllowDarkModeForWindow(hWnd, TRUE), "ForceLight opt-in reported an existing opt-in\n");
    ok(!pIsDarkModeAllowedForWindow(hWnd), "ForceLight allowed the opted-in window\n");
    ok(pAllowDarkModeForWindow(hWnd, TRUE), "Repeated ForceLight opt-in lost the earlier request\n");
    pSetPreferredAppMode(AppModeDefault);
    ok(!pIsDarkModeAllowedForWindow(hWnd), "Default allowed the opted-in window\n");
    pSetPreferredAppMode(AppModeAllowDark);
    ok(pIsDarkModeAllowedForWindow(hWnd), "AllowDark did not expose the earlier opt-in\n");
    pSetPreferredAppMode(AppModeForceDark);
    ok(pIsDarkModeAllowedForWindow(hWnd), "ForceDark did not expose the earlier opt-in\n");
    ok(pAllowDarkModeForWindow(hWnd, FALSE), "Opt-out did not report the retained opt-in\n");

    if (IsThemeActive())
    {
        DarkText = ItemsViewColor(NULL, TMT_TEXTCOLOR);
        DarkFill = ItemsViewColor(NULL, TMT_FILLCOLOR);
        pSetPreferredAppMode(AppModeForceLight);
        LightText = ItemsViewColor(NULL, TMT_TEXTCOLOR);
        LightFill = ItemsViewColor(NULL, TMT_FILLCOLOR);
        trace("ItemsView dark text %06lx fill %06lx, light text %06lx fill %06lx\n",
              DarkText, DarkFill, LightText, LightFill);
        ok(DarkText != CLR_INVALID && LightText != CLR_INVALID, "ItemsView has no text color\n");
        ok(DarkText != LightText, "ForceDark and ForceLight give the same ItemsView text color\n");
        ok(DarkFill != LightFill, "ForceDark and ForceLight give the same ItemsView fill color\n");
    }
    else
    {
        skip("Theme not active\n");
    }

    pShouldAppsUseDarkMode = (PFN_SHOULD_APPS_USE_DARK_MODE)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(132));
    if (pShouldAppsUseDarkMode)
    {
        pSetPreferredAppMode(AppModeForceDark);
        ok(pShouldAppsUseDarkMode(), "ForceDark did not request dark app colors\n");
        pSetPreferredAppMode(AppModeForceLight);
        ok(!pShouldAppsUseDarkMode(), "ForceLight requested dark app colors\n");
    }
    else
    {
        win_skip("ShouldAppsUseDarkMode is not exported\n");
    }

    pSetPreferredAppMode(OriginalMode);
    DestroyWindow(hWnd);
}
