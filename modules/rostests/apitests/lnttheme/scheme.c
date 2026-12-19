/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that running programs are told when a theme changes the light or dark mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>
#include <libernt/colorscheme.h>

static UINT Told;
static DWORD Mode;

static LRESULT CALLBACK
SchemeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_SETTINGCHANGE && lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet"))
    {
        Told++;
        Mode = DwmSettingsReadColorScheme();
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(lntscheme)
{
    static const struct
    {
        PCWSTR Theme;
        DWORD Mode;
    } Steps[] =
    {
        { L"org.libernt.earzudark", DWM_COLOR_SCHEME_DARK },
        { L"org.libernt.earzu", DWM_COLOR_SCHEME_LIGHT },
        { L"org.kde.breezedark.desktop", DWM_COLOR_SCHEME_DARK },
        { L"org.kde.breeze.desktop", DWM_COLOR_SCHEME_LIGHT },
    };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HRESULT Result;
    HWND Window;
    UINT i;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    Class.lpfnWndProc = SchemeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntScheme";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Window != NULL, "The window could not be created, error %lu\n", GetLastError());

    for (i = 0; Window && i < ARRAYSIZE(Steps); i++)
    {
        Told = 0;
        Mode = ~0u;
        Result = pApply(Steps[i].Theme);
        ok(Result == S_OK, "%ls could not be applied: 0x%08lx\n", Steps[i].Theme, Result);
        ok(DwmSettingsReadColorScheme() == Steps[i].Mode, "%ls did not set mode %lu\n", Steps[i].Theme, Steps[i].Mode);
        ok(Told != 0, "%ls: the window was not told about the mode\n", Steps[i].Theme);
        ok(Mode == Steps[i].Mode, "%ls: the window last read mode %ld instead of %lu\n", Steps[i].Theme, (LONG)Mode,
           Steps[i].Mode);
    }

    if (Window)
        DestroyWindow(Window);
    Result = Previous[0] ? pApply(Previous) : pClear();
    ok(Result == S_OK, "The previous theme could not be restored: 0x%08lx\n", Result);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
