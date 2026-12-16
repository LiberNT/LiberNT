/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a process loads its widget theme once for each theme change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>

static UINT Heard;

static LRESULT CALLBACK
ReloadProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_THEMECHANGED)
        Heard++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(lntreload)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll"), Theme = LoadLibraryW(L"uxtheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    ULONG (WINAPI *pGeneration)(VOID) = Theme ? (PVOID)GetProcAddress(Theme, "ThemeDwmCaptionButtonGeneration") : NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWND Windows[4];
    ULONG Before, Loads;
    UINT i;

    if (!pApply || !pClear || !pGeneration)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    Class.lpfnWndProc = ReloadProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntReload";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered, error %lu\n", GetLastError());
    ok(pApply(L"org.kde.breeze.desktop") == S_OK, "The Breeze global theme could not be applied\n");
    for (i = 0; i < ARRAYSIZE(Windows); i++)
    {
        Windows[i] = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, NULL, NULL,
                                     Class.hInstance, NULL);
        ok(Windows[i] != NULL, "Window %u could not be created, error %lu\n", i, GetLastError());
    }

    for (i = 0; i < 2; i++)
    {
        Heard = 0;
        Before = pGeneration();
        ok(pApply(L"org.kde.breeze.desktop") == S_OK, "The Breeze global theme could not be applied again\n");
        Loads = pGeneration() - Before;
        ok(Heard >= ARRAYSIZE(Windows), "%u windows heard about the theme change\n", Heard);
        ok(Loads == 1, "%u windows made the process load its widget theme %lu times for one theme change\n", Heard, Loads);
    }

    Before = pGeneration();
    SendMessageW(Windows[0], WM_THEMECHANGED, 0, 0);
    SendMessageW(Windows[0], WM_THEMECHANGED, 0, 0);
    Loads = pGeneration() - Before;
    ok(Loads == 2, "Two theme changes that name no broadcast loaded the widget theme %lu times\n", Loads);

    for (i = 0; i < ARRAYSIZE(Windows); i++)
        DestroyWindow(Windows[i]);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
