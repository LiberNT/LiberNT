/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the module name of NtUserSetWindowsHookEx
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

static LONG Calls;

static LRESULT CALLBACK
HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    Calls++;
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static HHOOK
SetHook(PCWSTR Name, USHORT Length, USHORT MaximumLength)
{
    UNICODE_STRING ModuleName = { Length, MaximumLength, (PWSTR)Name };

    SetLastError(0xdeadbeef);
    return NtUserSetWindowsHookEx(GetModuleHandleW(L"user32.dll"), &ModuleName, GetCurrentThreadId(), WH_KEYBOARD, HookProc, FALSE);
}

START_TEST(NtUserSetWindowsHookEx)
{
    static const struct
    {
        USHORT Length, MaximumLength;
        DWORD Error;
    } Bad[] =
    {
        { 3, 8, ERROR_INVALID_PARAMETER },
        { 8, 7, ERROR_INVALID_PARAMETER },
        { 16, 8, ERROR_INVALID_PARAMETER },
        { 1026, 1024, ERROR_INVALID_PARAMETER },
        { 1024, 1026, ERROR_MOD_NOT_FOUND },
        { 1026, 1028, ERROR_MOD_NOT_FOUND },
        { 2048, 2050, ERROR_MOD_NOT_FOUND },
        { 0xFFFE, 0xFFFE, ERROR_MOD_NOT_FOUND },
    };
    WCHAR Path[MAX_PATH];
    USHORT Length;
    PWSTR Name;
    HWND Window;
    HHOOK Hook;
    UINT i;

    Name = HeapAlloc(GetProcessHeap(), 0, 0x10000);
    for (i = 0; i < 0x8000; i++)
        Name[i] = L'a';

    for (i = 0; i < _countof(Bad); i++)
    {
        Hook = SetHook(Name, Bad[i].Length, Bad[i].MaximumLength);
        ok(Hook == NULL, "%u of %u bytes: the hook was set\n", Bad[i].Length, Bad[i].MaximumLength);
        ok(GetLastError() == Bad[i].Error, "%u of %u bytes: error %lu\n", Bad[i].Length, Bad[i].MaximumLength, GetLastError());
        if (Hook)
            UnhookWindowsHookEx(Hook);
    }
    HeapFree(GetProcessHeap(), 0, Name);

    Length = (USHORT)(GetModuleFileNameW(GetModuleHandleW(L"user32.dll"), Path, _countof(Path)) * sizeof(WCHAR));
    Hook = SetHook(Path, Length, Length + sizeof(WCHAR));
    ok(Hook != NULL, "the hook was not set, error %lu\n", GetLastError());
    ok(UnhookWindowsHookEx(Hook), "the hook was not removed, error %lu\n", GetLastError());
    Hook = SetHook(Path, Length, Length);
    ok(Hook != NULL, "the hook was not set without a terminator, error %lu\n", GetLastError());
    ok(UnhookWindowsHookEx(Hook), "the hook was not removed, error %lu\n", GetLastError());

    Hook = SetWindowsHookExW(WH_CALLWNDPROC, HookProc, GetModuleHandleW(NULL), GetCurrentThreadId());
    ok(Hook != NULL, "the hook was not set, error %lu\n", GetLastError());
    Window = CreateWindowExW(0, L"Static", L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    Calls = 0;
    SendMessageW(Window, WM_NULL, 0, 0);
    ok(Calls == 1, "the hook was called %ld times\n", Calls);
    DestroyWindow(Window);
    UnhookWindowsHookEx(Hook);
}
