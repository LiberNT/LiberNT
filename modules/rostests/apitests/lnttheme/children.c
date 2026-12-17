/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the windows inside a window hear about a theme change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>

static HWND Windows[3];
static UINT Order[3], Heard;

static LRESULT CALLBACK
ChildProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    UINT i;

    if (Message == WM_THEMECHANGED)
    {
        for (i = 0; i < ARRAYSIZE(Windows); i++)
        {
            if (Windows[i] == Window && !Order[i])
                Order[i] = ++Heard;
        }
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(lntchildwindow)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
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
    Class.lpfnWndProc = ChildProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntChildWindow";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered, error %lu\n", GetLastError());
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    for (i = 0; i < ARRAYSIZE(Windows); i++)
    {
        Windows[i] = CreateWindowExW(0, Class.lpszClassName, L"", i ? WS_CHILD | WS_VISIBLE : WS_POPUP, 0, 0, 64, 64,
                                     i ? Windows[i - 1] : NULL, NULL, Class.hInstance, NULL);
        ok(Windows[i] != NULL, "Window %u could not be created, error %lu\n", i, GetLastError());
    }
    ZeroMemory(Order, sizeof(Order));
    Heard = 0;
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme could not be applied\n");
    ok(Order[0] == 1, "The window heard about the theme change as number %u\n", Order[0]);
    ok(Order[1] > Order[0], "The child window heard about the theme change as number %u\n", Order[1]);
    ok(Order[2] > Order[0], "The child of the child window heard about the theme change as number %u\n", Order[2]);
    DestroyWindow(Windows[0]);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
