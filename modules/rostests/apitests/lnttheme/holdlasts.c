/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the held composition lasts until every window heard about a theme change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>

static UINT Heard, Expired;

static LRESULT CALLBACK
HoldProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_THEMECHANGED)
    {
        ULONG Start = (ULONG)(ULONG_PTR)GetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);

        Heard++;
        /* A start can be one tick ahead of the clock */
        if (Start == 0 || GetTickCount() - Start + DWM_COMPOSITION_HOLD_MS >= 3 * DWM_COMPOSITION_HOLD_MS)
            Expired++;
        /* Stands for a window that takes longer to repaint than one hold lasts */
        SetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD,
                 (HANDLE)(ULONG_PTR)((GetTickCount() - 3600000) | 1));
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

START_TEST(lntholdlasts)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWND Windows[3];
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
    Class.lpfnWndProc = HoldProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntHoldLasts";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered, error %lu\n", GetLastError());
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    for (i = 0; i < ARRAYSIZE(Windows); i++)
    {
        Windows[i] = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 16, 16, NULL, NULL, Class.hInstance, NULL);
        ok(Windows[i] != NULL, "Window %u could not be created, error %lu\n", i, GetLastError());
    }
    Heard = Expired = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied again\n");
    ok(Heard >= ARRAYSIZE(Windows), "%u windows heard about the theme change\n", Heard);
    ok(Expired == 0, "%u of %u windows heard about the theme change after the held composition had run out\n", Expired,
       Heard);
    ok(GetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD) == NULL, "The theme change left the composition held\n");
    for (i = 0; i < ARRAYSIZE(Windows); i++)
        DestroyWindow(Windows[i]);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
