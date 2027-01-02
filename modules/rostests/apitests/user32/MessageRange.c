/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test message numbers above WM_MAXIMUM
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"MessageRange"

static ULONG s_Seen, s_Callbacks;

static LRESULT CALLBACK RangeProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg > WM_USER && Msg != WM_TIMER)
        s_Seen++;
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static VOID CALLBACK RangeCallback(HWND hWnd, UINT Msg, ULONG_PTR Data, LRESULT Result)
{
    s_Callbacks++;
}

static VOID Pump(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        if (Msg.hwnd)
            DispatchMessageW(&Msg);
        else if (Msg.message > WM_USER)
            s_Seen++;
    }
}

static VOID TestMessage(HWND hWnd, UINT Msg, WPARAM wParam, BOOL Valid)
{
    DWORD_PTR Reply;
    LRESULT Result;
    ULONG Api;

    for (Api = 0; Api < 5; Api++)
    {
        s_Seen = s_Callbacks = 0;
        SetLastError(0xdeadbeef);
        switch (Api)
        {
            case 0: Result = SendMessageCallbackW(hWnd, Msg, wParam, 0, RangeCallback, 0); break;
            case 1: Result = SendNotifyMessageW(hWnd, Msg, wParam, 0); break;
            case 2: Result = PostMessageW(hWnd, Msg, wParam, 0); break;
            case 3: Result = PostThreadMessageW(GetCurrentThreadId(), Msg, wParam, 0); break;
            default: Reply = 0; Result = SendMessageTimeoutW(hWnd, Msg, wParam, 0, SMTO_NORMAL, 1000, &Reply); break;
        }
        Pump();
        if (Valid)
        {
            ok(Result != 0, "0x%x, call %lu: returned %Id, error %lu\n", Msg, Api, (ptrdiff_t)Result, GetLastError());
            ok(s_Seen == 1, "0x%x, call %lu: seen %lu times\n", Msg, Api, s_Seen);
        }
        else
        {
            ok(Result == 0, "0x%x, call %lu: returned %Id\n", Msg, Api, (ptrdiff_t)Result);
            if (Api != 4)
                ok(GetLastError() == ERROR_INVALID_PARAMETER, "0x%x, call %lu: error %lu\n", Msg, Api, GetLastError());
            ok(s_Seen == 0 && s_Callbacks == 0, "0x%x, call %lu: seen %lu times, %lu callbacks\n", Msg, Api, s_Seen, s_Callbacks);
        }
        ok(IsWindow(hWnd), "0x%x, call %lu: the window is gone\n", Msg, Api);
        ok(IsWindow(hWnd) && IsWindowVisible(hWnd), "0x%x, call %lu: the window is hidden\n", Msg, Api);
        if (IsWindow(hWnd) && !IsWindowVisible(hWnd))
            ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    }
}

static VOID TestBroadcast(UINT Msg, BOOL Valid)
{
    static const DWORD Flags[] = { BSF_POSTMESSAGE, BSF_SENDNOTIFYMESSAGE, BSF_QUERY | BSF_FORCEIFHUNG };
    DWORD Recipients;
    LONG Result;
    ULONG i;

    for (i = 0; i < _countof(Flags); i++)
    {
        Recipients = BSM_APPLICATIONS;
        s_Seen = 0;
        SetLastError(0xdeadbeef);
        Result = BroadcastSystemMessageW(Flags[i], &Recipients, Msg, 0, 0);
        Pump();
        ok(Result == (Valid ? 1 : 0), "0x%x, flags %lx: returned %ld\n", Msg, Flags[i], Result);
        ok(Valid || GetLastError() == ERROR_INVALID_PARAMETER, "0x%x, flags %lx: error %lu\n", Msg, Flags[i], GetLastError());
        ok(s_Seen == (Valid ? 1 : 0), "0x%x, flags %lx: seen %lu times\n", Msg, Flags[i], s_Seen);
    }
}

START_TEST(MessageRange)
{
    static const UINT Invalid[] = { WM_MAXIMUM + 1, 0x7fffffff, 0x80000000, 0x80000003, 0x80000005, 0xffffffff };
    WNDCLASSW Class = { 0 };
    HWND hWnd;
    ULONG i;

    Class.lpfnWndProc = RangeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    for (i = 0; i < _countof(Invalid); i++)
    {
        hWnd = CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
        ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
        Pump();
        TestMessage(hWnd, Invalid[i], SW_HIDE, FALSE);
        DestroyWindow(hWnd);
    }

    hWnd = CreateWindowExW(0, CLASSNAME, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    Pump();
    TestMessage(hWnd, WM_MAXIMUM, 0, TRUE);
    TestBroadcast(WM_MAXIMUM, TRUE);
    TestBroadcast(0xc001, TRUE);
    for (i = 0; i < _countof(Invalid); i++)
        TestBroadcast(Invalid[i], FALSE);
    DestroyWindow(hWnd);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
