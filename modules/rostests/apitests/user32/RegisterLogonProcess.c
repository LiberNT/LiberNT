/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which callers RegisterLogonProcess accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>

typedef BOOL (WINAPI *REGISTER_LOGON_PROCESS)(DWORD, BOOL);

static DWORD FindWinlogon(DWORD Session)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Found = 0, ProcessSession;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!_wcsicmp(Entry.szExeFile, L"winlogon.exe") &&
                ProcessIdToSessionId(Entry.th32ProcessID, &ProcessSession) && ProcessSession == Session)
                Found = Entry.th32ProcessID;
        } while (!Found && Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Found;
}

static void Try(REGISTER_LOGON_PROCESS Register, PCSTR What, DWORD ProcessId, BOOL On)
{
    BOOL Result;

    Result = Register(ProcessId, On);
    ok(!Result, "%s (%lu, %d) succeeded\n", What, ProcessId, On);
}

START_TEST(RegisterLogonProcess)
{
    REGISTER_LOGON_PROCESS Register;
    DWORD Session = 0, Winlogon;

    Register = (REGISTER_LOGON_PROCESS)GetProcAddress(GetModuleHandleW(L"user32.dll"), "RegisterLogonProcess");
    if (!Register)
    {
        skip("user32 does not export RegisterLogonProcess\n");
        return;
    }
    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    Winlogon = FindWinlogon(Session);
    if (!Winlogon)
        Winlogon = FindWinlogon(WTSGetActiveConsoleSessionId());
    ok(Winlogon != 0, "no winlogon found\n");
    Try(Register, "register self", GetCurrentProcessId(), TRUE);
    Try(Register, "register winlogon", Winlogon, TRUE);
    Try(Register, "deregister self", GetCurrentProcessId(), FALSE);
    Try(Register, "register bogus", 4, TRUE);
    Try(Register, "deregister winlogon", Winlogon, FALSE);
    Try(Register, "register self after", GetCurrentProcessId(), TRUE);
    Try(Register, "deregister self after", GetCurrentProcessId(), FALSE);
    Try(Register, "register winlogon again", Winlogon, TRUE);
}
