/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a second desktop compositor in a session ends and leaves the first one alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <tlhelp32.h>

/* Only a compositor that never ends takes this long */
#define SECOND_EXIT_LIMIT_MS 15000

static HANDLE
OpenSessionCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), Process = NULL;
    DWORD Own, Session;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE || !ProcessIdToSessionId(GetCurrentProcessId(), &Own))
        return NULL;
    for (More = Process32FirstW(Snapshot, &Entry); More && !Process; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, L"dwm.exe") && ProcessIdToSessionId(Entry.th32ProcessID, &Session) && Session == Own)
            Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, Entry.th32ProcessID);
    }
    CloseHandle(Snapshot);
    return Process;
}

static HANDLE
StartCompositor(VOID)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Information = { 0 };
    WCHAR Path[MAX_PATH];

    GetSystemDirectoryW(Path, _countof(Path) - 10);
    lstrcatW(Path, L"\\dwm.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Information))
        return NULL;
    CloseHandle(Information.hThread);
    return Information.hProcess;
}

START_TEST(dwm_second)
{
    HANDLE First = OpenSessionCompositor(), Second;
    DWORD Code = 0, Started, Wait;

    if (!First)
    {
        skip("The session has no desktop compositor\n");
        return;
    }
    Started = GetTickCount();
    Second = StartCompositor();
    ok(Second != NULL, "A second dwm.exe could not be started, error %lu\n", GetLastError());
    if (Second)
    {
        Wait = WaitForSingleObject(Second, SECOND_EXIT_LIMIT_MS);
        ok(Wait == WAIT_OBJECT_0, "The second dwm.exe did not end, wait %#lx\n", Wait);
        if (Wait != WAIT_OBJECT_0)
            TerminateProcess(Second, ERROR_CANCELLED);
        else
            ok(GetExitCodeProcess(Second, &Code), "No exit code, error %lu\n", GetLastError());
        ok(FAILED((HRESULT)Code), "The second dwm.exe ended with %#lx\n", Code);
        trace("The second dwm.exe ended with %#lx after %lu ms\n", Code, GetTickCount() - Started);
        CloseHandle(Second);
    }
    Wait = WaitForSingleObject(First, 0);
    ok(Wait == WAIT_TIMEOUT, "The session's compositor is gone, wait %#lx\n", Wait);
    CloseHandle(First);
}
