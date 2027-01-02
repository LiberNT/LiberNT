/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One-time initialization flags, session paths and memory notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(InitOnceFlags)
{
    ULONG Flags, Async;
    INIT_ONCE Once;
    BOOL Pending, Result, Expected;

    for (Flags = 0; Flags < 16; ++Flags)
    {
        InitOnceInitialize(&Once);
        Pending = 9;
        SetLastError(0xdeadbeef);
        Result = InitOnceBeginInitialize(&Once, Flags, &Pending, NULL);
        Expected = Flags == 0 || Flags == INIT_ONCE_ASYNC;
        ok(Result == Expected, "Begin with flags %lu returned %d\n", Flags, Result);
        if (Flags >= 4)
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "Begin with flags %lu set error %lu\n", Flags, GetLastError());
    }

    for (Async = 0; Async < 2; ++Async)
    {
        for (Flags = 0; Flags < 16; ++Flags)
        {
            InitOnceInitialize(&Once);
            InitOnceBeginInitialize(&Once, Async ? INIT_ONCE_ASYNC : 0, &Pending, NULL);
            SetLastError(0xdeadbeef);
            Result = InitOnceComplete(&Once, Flags, NULL);
            Expected = Async ? Flags == INIT_ONCE_ASYNC : (Flags == 0 || Flags == INIT_ONCE_INIT_FAILED);
            ok(Result == Expected, "Complete (async %lu) with flags %lu returned %d\n", Async, Flags, Result);
            if (!Expected)
                ok(GetLastError() == ERROR_INVALID_PARAMETER, "Complete (async %lu) with flags %lu set error %lu\n", Async, Flags, GetLastError());
        }
    }
}

START_TEST(DosPathToSessionPath)
{
    static const WCHAR *Paths[] = { L"C:\\x", L"x", L"", L"\\\\?\\C:\\x", L"\\\\.\\COM1" };
    BOOL (WINAPI *PathW)(DWORD, LPCWSTR, LPWSTR *);
    BOOL (WINAPI *PathA)(DWORD, LPCSTR, LPSTR *);
    HMODULE Module = GetModuleHandleW(L"kernel32.dll");
    LPWSTR Wide;
    LPSTR Ansi;
    ULONG Index;
    BOOL Result;

    PathW = (PVOID)GetProcAddress(Module, "DosPathToSessionPathW");
    PathA = (PVOID)GetProcAddress(Module, "DosPathToSessionPathA");
    ok(PathW && PathA, "The functions are not exported\n");
    if (!PathW || !PathA)
        return;

    for (Index = 0; Index < ARRAYSIZE(Paths); ++Index)
    {
        Wide = NULL;
        Result = PathW(1, Paths[Index], &Wide);
        ok(Result && Wide && !wcscmp(Wide, Paths[Index]), "Path %lu returned %d\n", Index, Result);
        LocalFree(Wide);
    }

    Ansi = NULL;
    Result = PathA(0, "C:\\x", &Ansi);
    ok(Result && Ansi && !strcmp(Ansi, "C:\\x"), "The ANSI path returned %d\n", Result);
    LocalFree(Ansi);

    SetLastError(0xdeadbeef);
    ok(!PathW(1, NULL, &Wide) && GetLastError() == ERROR_INVALID_PARAMETER, "NULL input: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!PathW(1, L"C:\\x", NULL) && GetLastError() == ERROR_INVALID_PARAMETER, "NULL output: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!PathA(1, NULL, &Ansi) && GetLastError() == ERROR_INVALID_PARAMETER, "NULL ANSI input: error %lu\n", GetLastError());
}

START_TEST(MemoryResourceNotification)
{
    BOOL State = 9;
    HANDLE Event;
    LONG Type;

    for (Type = -1; Type < 4; ++Type)
    {
        SetLastError(0xdeadbeef);
        Event = CreateMemoryResourceNotification(Type);
        ok((Event != NULL) == (Type == 0 || Type == 1), "Type %ld returned %p\n", Type, Event);
        if (!Event)
        {
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "Type %ld set error %lu\n", Type, GetLastError());
            continue;
        }

        ok(QueryMemoryResourceNotification(Event, &State), "Type %ld: query failed with %lu\n", Type, GetLastError());
        ok(State == TRUE || State == FALSE, "Type %ld: state %d\n", Type, State);
        SetLastError(0xdeadbeef);
        ok(!QueryMemoryResourceNotification(Event, NULL) && GetLastError() == ERROR_INVALID_PARAMETER, "NULL output: error %lu\n", GetLastError());
        CloseHandle(Event);
    }

    SetLastError(0xdeadbeef);
    ok(!QueryMemoryResourceNotification(NULL, &State) && GetLastError() == ERROR_INVALID_PARAMETER, "NULL handle: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!QueryMemoryResourceNotification(INVALID_HANDLE_VALUE, &State) && GetLastError() == ERROR_INVALID_PARAMETER, "Invalid handle: error %lu\n", GetLastError());
}
