/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the default input language and the keyboard layouts that can be unloaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static BOOL IsLoaded(HKL hkl)
{
    HKL Layouts[64];
    int i, Count = GetKeyboardLayoutList(RTL_NUMBER_OF(Layouts), Layouts);

    for (i = 0; i < Count; i++)
    {
        if (Layouts[i] == hkl)
            return TRUE;
    }
    return FALSE;
}

static HKL GetDefault(void)
{
    HKL hkl = NULL;

    SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &hkl, 0);
    return hkl;
}

static BOOL SetDefault(HKL hkl)
{
    return SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &hkl, 0);
}

static UINT s_cLangChange;
static HKL s_hklChange;

static LRESULT CALLBACK WndProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_INPUTLANGCHANGE)
    {
        s_cLangChange++;
        s_hklChange = (HKL)lParam;
    }
    return DefWindowProcW(hwnd, Msg, wParam, lParam);
}

static void CheckUnload(int Line, HKL hkl, BOOL Unloaded, HKL Default, HKL Thread)
{
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = UnloadKeyboardLayout(hkl);
    ok_(__FILE__, Line)(Ret == Unloaded, "UnloadKeyboardLayout(%p) returned %d\n", hkl, Ret);
    if (!Unloaded)
        ok_(__FILE__, Line)(GetLastError() == 0xdeadbeef, "last error %lu\n", GetLastError());
    ok_(__FILE__, Line)(IsLoaded(hkl) == !Unloaded, "layout %p loaded: %d\n", hkl, IsLoaded(hkl));
    ok_(__FILE__, Line)(GetDefault() == Default, "default %p, expected %p\n", GetDefault(), Default);
    ok_(__FILE__, Line)(GetKeyboardLayout(0) == Thread, "thread %p, expected %p\n", GetKeyboardLayout(0), Thread);
}

static void Test_Message(HKL Other, LPCWSTR OtherKlid, HKL Default)
{
    WNDCLASSW wc = { 0 };
    HWND hwnd;

    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"DefaultInputLangTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"DefaultInputLang", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100,
                         NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    ok(GetFocus() == hwnd, "the window does not have the focus\n");

    LoadKeyboardLayoutW(OtherKlid, KLF_NOTELLSHELL);
    ActivateKeyboardLayout(Other, 0);
    s_cLangChange = 0;
    CheckUnload(__LINE__, Other, TRUE, Default, Default);
    ok(s_cLangChange == 1, "%u messages for the layout in use\n", s_cLangChange);
    ok(s_hklChange == Default, "message for %p, expected %p\n", s_hklChange, Default);

    LoadKeyboardLayoutW(OtherKlid, KLF_NOTELLSHELL);
    s_cLangChange = 0;
    CheckUnload(__LINE__, Other, TRUE, Default, Default);
    ok(s_cLangChange == 0, "%u messages for a layout that is not in use\n", s_cLangChange);
    DestroyWindow(hwnd);
}

static void Test_Unload(void)
{
    HKL Default = GetDefault(), Previous = GetKeyboardLayout(0), Other;
    WCHAR Klid[KL_NAMELENGTH];
    LPCWSTR OtherKlid = LOWORD((ULONG_PTR)Default) == 0x0407 ? L"00000409" : L"00000407";

    if (HIWORD((ULONG_PTR)Default) != LOWORD((ULONG_PTR)Default))
    {
        skip("The default layout %p has no plain layout name\n", Default);
        return;
    }
    wsprintfW(Klid, L"%08x", LOWORD((ULONG_PTR)Default));
    Other = (HKL)(ULONG_PTR)(LOWORD((ULONG_PTR)Default) == 0x0407 ? 0x04090409 : 0x04070407);
    if (IsLoaded(Other))
    {
        skip("The layout %p is in use\n", Other);
        return;
    }

    ActivateKeyboardLayout(Default, 0);
    ok(!SetDefault(Other), "a layout that is not loaded became the default\n");
    ok(GetDefault() == Default, "default %p, expected %p\n", GetDefault(), Default);

    ok(LoadKeyboardLayoutW(OtherKlid, KLF_NOTELLSHELL) == Other, "cannot load %ls\n", OtherKlid);
    CheckUnload(__LINE__, Default, FALSE, Default, Default);
    ActivateKeyboardLayout(Other, 0);
    CheckUnload(__LINE__, Default, FALSE, Default, Other);
    CheckUnload(__LINE__, Other, TRUE, Default, Default);

    ok(LoadKeyboardLayoutW(OtherKlid, KLF_NOTELLSHELL) == Other, "cannot load %ls\n", OtherKlid);
    ok(SetDefault(Other), "cannot change the default, error %lu\n", GetLastError());
    ok(GetDefault() == Other, "default %p, expected %p\n", GetDefault(), Other);
    ok(GetKeyboardLayout(0) == Default, "thread %p, expected %p\n", GetKeyboardLayout(0), Default);
    CheckUnload(__LINE__, Other, FALSE, Other, Default);
    CheckUnload(__LINE__, Default, TRUE, Other, Other);

    ok(LoadKeyboardLayoutW(Klid, KLF_NOTELLSHELL) == Default, "cannot load %ls\n", Klid);
    ok(SetDefault(Default), "cannot restore the default, error %lu\n", GetLastError());
    ActivateKeyboardLayout(Default, 0);
    CheckUnload(__LINE__, Other, TRUE, Default, Default);
    Test_Message(Other, OtherKlid, Default);
    ActivateKeyboardLayout(Previous, 0);
}

START_TEST(DefaultInputLang)
{
    struct
    {
        HKL Layout;
        ULONG_PTR After;
    } Result;
    HKL Layouts[64];
    BOOL Found = FALSE;
    int Count;
    int Index;

    Result.Layout = NULL;
    Result.After = (ULONG_PTR)0x5A5A5A5A5A5A5A5AULL;
    SetLastError(0xdeadbeef);
    ok(SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Result.Layout, 0),
       "SPI_GETDEFAULTINPUTLANG failed %lu\n", GetLastError());
    ok(Result.Layout != NULL, "no default input language\n");
    ok(Result.After == (ULONG_PTR)0x5A5A5A5A5A5A5A5AULL, "the write ran past the HKL: %Ix\n", Result.After);

    Count = GetKeyboardLayoutList(RTL_NUMBER_OF(Layouts), Layouts);
    ok(Count > 0, "GetKeyboardLayoutList returned %d\n", Count);
    for (Index = 0; Index < Count; Index++)
    {
        if (Layouts[Index] == Result.Layout)
            Found = TRUE;
    }
    ok(Found, "the default input language %p is not an installed input locale\n", Result.Layout);

    Test_Unload();
}
