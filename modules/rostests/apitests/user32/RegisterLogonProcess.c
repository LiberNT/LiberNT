/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which callers RegisterLogonProcess accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>

typedef BOOL (WINAPI *REGISTER_LOGON_PROCESS)(DWORD, BOOL);

static DWORD FindWinlogon(DWORD Session)
{
    static const UNICODE_STRING Name = RTL_CONSTANT_STRING(L"winlogon.exe");
    PSYSTEM_PROCESS_INFORMATION Process;
    PVOID Buffer = NULL;
    ULONG Size = 0x40000;
    DWORD Found = 0;
    NTSTATUS Status;

    do
    {
        if (Buffer)
            HeapFree(GetProcessHeap(), 0, Buffer);
        Size *= 2;
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer)
            return 0;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
    } while (Status == STATUS_INFO_LENGTH_MISMATCH);
    if (NT_SUCCESS(Status))
    {
        Process = Buffer;
        for (;;)
        {
            if (Process->SessionId == Session && RtlEqualUnicodeString(&Process->ImageName, &Name, TRUE))
            {
                Found = HandleToUlong(Process->UniqueProcessId);
                break;
            }
            if (!Process->NextEntryOffset)
                break;
            Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
        }
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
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
