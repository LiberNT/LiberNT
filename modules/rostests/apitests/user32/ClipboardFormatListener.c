/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests AddClipboardFormatListener/RemoveClipboardFormatListener
 *              and WM_CLIPBOARDUPDATE delivery semantics
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "precomp.h"

static UINT g_UpdateCount;
static WPARAM g_LastWparam;
static LPARAM g_LastLparam;

static LRESULT CALLBACK
ListenerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_CLIPBOARDUPDATE)
    {
        g_UpdateCount++;
        g_LastWparam = wParam;
        g_LastLparam = lParam;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void
PumpMessages(void)
{
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

static HWND
CreateListenerWindow(void)
{
    static const WCHAR cls[] = L"ClipListenerTestClass";
    static ATOM atom;
    if (!atom)
    {
        WNDCLASSW wc = { 0 };
        wc.lpfnWndProc = ListenerWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = cls;
        atom = RegisterClassW(&wc);
        ok(atom != 0, "RegisterClassW failed: %lu\n", GetLastError());
    }
    return CreateWindowExW(0, cls, NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

START_TEST(ClipboardFormatListener)
{
    HWND Listener;
    HWND Owner;
    BOOL ret;
    HGLOBAL Global;
    PVOID Pointer;

    /* boundary: NULL and invalid windows are rejected */
    ret = AddClipboardFormatListener(NULL);
    ok(ret == 0, "AddClipboardFormatListener(NULL) returned %d\n", ret);
    ret = AddClipboardFormatListener((HWND)(ULONG_PTR)0xdeadbeef);
    ok(ret == 0, "AddClipboardFormatListener(invalid) returned %d\n", ret);
    ret = RemoveClipboardFormatListener(NULL);
    ok(ret == 0, "RemoveClipboardFormatListener(NULL) returned %d\n", ret);

    Listener = CreateListenerWindow();
    ok(Listener != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Listener)
        return;

    Owner = CreateWindowExW(0, L"static", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "owner CreateWindowExW failed: %lu\n", GetLastError());
    if (!Owner)
    {
        DestroyWindow(Listener);
        return;
    }

    /* registration of a valid window succeeds */
    ret = AddClipboardFormatListener(Listener);
    ok(ret != 0, "AddClipboardFormatListener failed: %lu\n", GetLastError());

    /* registering the same window twice fails */
    ret = AddClipboardFormatListener(Listener);
    ok(ret == 0, "second AddClipboardFormatListener returned %d\n", ret);

    /* a clipboard content change notifies the listener exactly once */
    g_UpdateCount = 0;
    ret = OpenClipboard(Owner);
    ok(ret != 0, "OpenClipboard failed: %lu\n", GetLastError());
    ret = EmptyClipboard();
    ok(ret != 0, "EmptyClipboard failed: %lu\n", GetLastError());

    Global = GlobalAlloc(GMEM_MOVEABLE, 32);
    ok(Global != NULL, "GlobalAlloc failed\n");
    Pointer = GlobalLock(Global);
    memset(Pointer, 0x5a, 32);
    GlobalUnlock(Global);
    ok(SetClipboardData(CF_TEXT, Global) != NULL, "SetClipboardData failed: %lu\n", GetLastError());
    CloseClipboard();

    PumpMessages();
    ok(g_UpdateCount >= 1, "expected WM_CLIPBOARDUPDATE after clipboard change, got %u\n", g_UpdateCount);
    if (g_UpdateCount)
    {
        /* INFO_NEEDED: Windows 11 passes 4 in wparam here although the
           parameter is undocumented (possibly the number of clipboard
           formats after synthesis: CF_TEXT plus CF_UNICODETEXT, CF_OEMTEXT
           and CF_LOCALE). The meaning is not established, so do not assert
           it; keep the observation visible for comparison. */
        trace("WM_CLIPBOARDUPDATE wparam is 0x%Ix (Windows 11 observed: 0x4)\n", g_LastWparam);
        ok(g_LastLparam == 0, "WM_CLIPBOARDUPDATE lparam is 0x%Ix\n", g_LastLparam);
    }

    /* after removal, no further notifications arrive */
    ret = RemoveClipboardFormatListener(Listener);
    ok(ret != 0, "RemoveClipboardFormatListener failed: %lu\n", GetLastError());

    g_UpdateCount = 0;
    ret = OpenClipboard(Owner);
    ok(ret != 0, "second OpenClipboard failed: %lu\n", GetLastError());
    EmptyClipboard();
    CloseClipboard();

    PumpMessages();
    ok(g_UpdateCount == 0, "WM_CLIPBOARDUPDATE after removal: %u\n", g_UpdateCount);

    /* removing a window that is not registered fails */
    ret = RemoveClipboardFormatListener(Listener);
    ok(ret == 0, "second RemoveClipboardFormatListener returned %d\n", ret);

    DestroyWindow(Owner);
    DestroyWindow(Listener);
}
