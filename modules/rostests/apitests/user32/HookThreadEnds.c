/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that ends inside a hook procedure leaves nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define END_CODE 7

static HHOOK Hooks[2];
static UINT Calls[2];
static UINT EndAtDepth, Depth;

static LRESULT CALLBACK
EndingProc(int Code, WPARAM wParam, LPARAM lParam)
{
    MSG Message = { 0 };

    if (++Depth == EndAtDepth)
        ExitThread(END_CODE);
    CallMsgFilterW(&Message, MSGF_USER);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD WINAPI
EndingThread(PVOID Parameter)
{
    MSG Message = { 0 };

    UNREFERENCED_PARAMETER(Parameter);
    ok(IsGUIThread(TRUE), "IsGUIThread failed with %lu\n", GetLastError());
    ok(SetWindowsHookExW(WH_MSGFILTER, EndingProc, NULL, GetCurrentThreadId()) != NULL,
       "SetWindowsHookExW failed with %lu\n", GetLastError());
    ok(SetWindowsHookExW(WH_MSGFILTER, EndingProc, NULL, GetCurrentThreadId()) != NULL,
       "SetWindowsHookExW failed with %lu\n", GetLastError());
    Depth = 0;
    CallMsgFilterW(&Message, MSGF_USER);
    return 0;
}

static LRESULT
CallHook(UINT Hook, int Code, WPARAM wParam, LPARAM lParam)
{
    Calls[Hook]++;
    if (Hook == 0)
        ok(UnhookWindowsHookEx(Hooks[1]), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    return CallNextHookEx(Hooks[Hook], Code, wParam, lParam);
}

static LRESULT CALLBACK First(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(0, Code, wParam, lParam); }
static LRESULT CALLBACK Second(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(1, Code, wParam, lParam); }

START_TEST(HookThreadEnds)
{
    DWORD Before, After, ExitCode;
    MSG Message = { 0 };
    HANDLE Thread;

    ok(IsGUIThread(TRUE), "IsGUIThread failed with %lu\n", GetLastError());
    for (EndAtDepth = 1; EndAtDepth <= 3; EndAtDepth++)
    {
        winetest_push_context("the thread ends in call %u", EndAtDepth);
        Before = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        Thread = CreateThread(NULL, 0, EndingThread, NULL, 0, NULL);
        ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Thread)
        {
            WaitForSingleObject(Thread, INFINITE);
            ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed with %lu\n", GetLastError());
            ok_long(ExitCode, END_CODE);
            CloseHandle(Thread);
        }
        After = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        ok(After == Before, "%lu objects before, %lu after\n", Before, After);

        /* The removal of a hook looks at every call that still runs */
        ZeroMemory(Calls, sizeof(Calls));
        Hooks[1] = SetWindowsHookExW(WH_MSGFILTER, Second, NULL, GetCurrentThreadId());
        Hooks[0] = SetWindowsHookExW(WH_MSGFILTER, First, NULL, GetCurrentThreadId());
        ok(Hooks[0] && Hooks[1], "SetWindowsHookExW failed with %lu\n", GetLastError());
        CallMsgFilterW(&Message, MSGF_USER);
        ok(Calls[0] == 1 && Calls[1] == 0, "calls %u %u, expected 1 0\n", Calls[0], Calls[1]);
        ok(UnhookWindowsHookEx(Hooks[0]), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
        winetest_pop_context();
    }
}
