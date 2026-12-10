/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the composition font and window an application set survive a switch of keyboard layout
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <imm.h>

static void Pump(DWORD dwMilliseconds)
{
    DWORD dwEnd = GetTickCount() + dwMilliseconds;
    MSG msg;

    while ((LONG)(dwEnd - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

static BOOL IsLoaded(HKL hkl)
{
    HKL ahkl[64];
    int c = GetKeyboardLayoutList(ARRAYSIZE(ahkl), ahkl), i;

    for (i = 0; i < c; i++)
    {
        if (ahkl[i] == hkl)
            return TRUE;
    }
    return FALSE;
}

static void Check(HWND hwndEdit, LPCSTR pszWhen)
{
    HIMC hIMC = ImmGetContext(hwndEdit);
    COMPOSITIONFORM cf = { 0 };
    LOGFONTW lf = { 0 };

    ok(hIMC != NULL, "%s: no input context\n", pszWhen);
    if (!hIMC)
        return;
    ok(ImmGetCompositionWindow(hIMC, &cf), "%s: ImmGetCompositionWindow failed\n", pszWhen);
    ok(cf.dwStyle == CFS_POINT, "%s: composition window style %lx\n", pszWhen, cf.dwStyle);
    ok(ImmGetCompositionFontW(hIMC, &lf), "%s: ImmGetCompositionFontW failed\n", pszWhen);
    ok(lf.lfHeight == -32, "%s: composition font height %ld\n", pszWhen, lf.lfHeight);
    ok(!lstrcmpW(lf.lfFaceName, L"Arial"), "%s: composition font %ls\n", pszWhen, lf.lfFaceName);
    ok(lf.lfCharSet == DEFAULT_CHARSET, "%s: composition font charset %u\n", pszWhen, lf.lfCharSet);
    ImmReleaseContext(hwndEdit, hIMC);
}

START_TEST(CompositionKeepsAcrossLayouts)
{
    HKL hklUs = (HKL)(ULONG_PTR)0x04090409, hklJa = (HKL)(ULONG_PTR)0x04110411, hklSaved = GetKeyboardLayout(0);
    BOOL fUs = IsLoaded(hklUs), fJa = IsLoaded(hklJa);
    COMPOSITIONFORM cf = { CFS_POINT, { 10, 1 } };
    HWND hwnd, hwndEdit;
    HFONT hFont;
    LOGFONTW lf;
    HIMC hIMC;

    LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);
    if (!IsLoaded(hklUs) || !IsLoaded(hklJa) || !ImmIsIME(hklJa))
    {
        skip("The US layout and a Japanese IME are not both available\n");
        return;
    }

    hwnd = CreateWindowExW(0, L"STATIC", L"CompositionKeepsAcrossLayouts", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40,
                           560, 160, NULL, NULL, NULL, NULL);
    hwndEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"ab", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 20, 20, 500,
                               50, hwnd, NULL, NULL, NULL);
    ok(hwndEdit != NULL, "CreateWindowExW failed with error %lu\n", GetLastError());
    if (hwndEdit)
    {
        hFont = CreateFontW(-32, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Arial");
        SendMessageW(hwndEdit, WM_SETFONT, (WPARAM)hFont, TRUE);
        SetForegroundWindow(hwnd);
        SetFocus(hwndEdit);
        ActivateKeyboardLayout(hklUs, 0);
        Pump(300);

        hIMC = ImmGetContext(hwndEdit);
        GetObjectW(hFont, sizeof(lf), &lf);
        ok(ImmSetCompositionFontW(hIMC, &lf), "ImmSetCompositionFontW failed\n");
        ok(ImmSetCompositionWindow(hIMC, &cf), "ImmSetCompositionWindow failed\n");
        ImmReleaseContext(hwndEdit, hIMC);
        Check(hwndEdit, "US");

        ActivateKeyboardLayout(hklJa, 0);
        Pump(500);
        ok(GetKeyboardLayout(0) == hklJa, "the layout is %p\n", GetKeyboardLayout(0));
        Check(hwndEdit, "Japanese");

        ActivateKeyboardLayout(hklUs, 0);
        Pump(500);
        Check(hwndEdit, "US again");

        ActivateKeyboardLayout(hklJa, 0);
        Pump(500);
        Check(hwndEdit, "Japanese again");

        ActivateKeyboardLayout(hklSaved, 0);
        Pump(300);
        DestroyWindow(hwnd);
        DeleteObject(hFont);
    }

    if (!fJa)
        UnloadKeyboardLayout(hklJa);
    if (!fUs)
        UnloadKeyboardLayout(hklUs);
}
