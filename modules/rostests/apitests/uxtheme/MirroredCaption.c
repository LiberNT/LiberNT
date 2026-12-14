/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the caption buttons of a right-to-left window in every theme
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <libernt/lnttheme.h>

static const PCWSTR Themes[] = { L"org.libernt.earzu",      L"org.libernt.earzudark",     L"org.libernt.liber",
                                 L"org.libernt.liberdark",  L"org.libernt.default",       L"org.kde.breeze.desktop",
                                 L"org.kde.breezedark.desktop", L"org.kde.oxygen" };

static LONG
Contrast(const RECT *Rect)
{
    HDC Screen = GetDC(NULL);
    COLORREF First = GetPixel(Screen, Rect->left + 2, Rect->top + 2);
    LONG X, Y, Result = 0;

    for (Y = Rect->top + 2; Y < Rect->bottom - 2; Y++)
    {
        for (X = Rect->left + 2; X < Rect->right - 2; X++)
        {
            COLORREF Color = GetPixel(Screen, X, Y);
            LONG Move = abs(GetRValue(Color) - GetRValue(First)) + abs(GetGValue(Color) - GetGValue(First)) +
                        abs(GetBValue(Color) - GetBValue(First));

            Result = max(Result, Move);
        }
    }
    ReleaseDC(NULL, Screen);
    return Result;
}

START_TEST(MirroredCaption)
{
    static const struct
    {
        UINT Index;
        LRESULT Hit;
        PCSTR Name;
    } Buttons[] = { { 2, HTMINBUTTON, "minimize" }, { 3, HTMAXBUTTON, "maximize" }, { 5, HTCLOSE, "close" } };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WNDCLASSW Class = { 0 };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    UINT i, j;

    if (!IsThemeActive() || !pApply || !pClear)
    {
        skip("Visual styles or the theme engine are not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = L"LiberNTMirroredCaption";
    RegisterClassW(&Class);
    for (i = 0; i < ARRAYSIZE(Themes); i++)
    {
        TITLEBARINFOEX Info = { sizeof(Info) };
        RECT Frame;
        HWND Window;

        ok(pApply(Themes[i]) == S_OK, "The theme %S could not be applied\n", Themes[i]);
        Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYOUTRTL, Class.lpszClassName, L"Mirrored", WS_OVERLAPPEDWINDOW,
                                 100, 80, 600, 300, NULL, NULL, Class.hInstance, NULL);
        ok(Window != NULL, "The window could not be created: %lu\n", GetLastError());
        if (!Window)
            continue;
        ShowWindow(Window, SW_SHOW);
        UpdateWindow(Window);
        DwmFlush();
        DwmFlush();
        GetWindowRect(Window, &Frame);
        SendMessageW(Window, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
        for (j = 0; j < ARRAYSIZE(Buttons); j++)
        {
            const RECT *Rect = &Info.rgrect[Buttons[j].Index];
            POINT Middle = { (Rect->left + Rect->right) / 2, (Rect->top + Rect->bottom) / 2 };
            LRESULT Hit = SendMessageW(Window, WM_NCHITTEST, 0, MAKELPARAM(Middle.x, Middle.y));
            LONG Ink = Contrast(Rect);

            ok(!IsRectEmpty(Rect) && Rect->left >= Frame.left && Rect->right < (Frame.left + Frame.right) / 2,
               "%S: the %s button spans %ld to %ld in a mirrored window from %ld to %ld\n", Themes[i], Buttons[j].Name,
               Rect->left, Rect->right, Frame.left, Frame.right);
            ok(Hit == Buttons[j].Hit, "%S: the middle of the %s button hits %ld\n", Themes[i], Buttons[j].Name,
               (LONG)Hit);
            ok(Ink > 60, "%S: the %s button of a mirrored window shows no glyph, only a contrast of %ld\n", Themes[i],
               Buttons[j].Name, Ink);
        }
        ok(Info.rgrect[5].left < Info.rgrect[2].left, "%S: the close button is not at the outer end: %ld, minimize %ld\n",
           Themes[i], Info.rgrect[5].left, Info.rgrect[2].left);
        DestroyWindow(Window);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
