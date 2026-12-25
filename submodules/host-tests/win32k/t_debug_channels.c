/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32k debug channels in a process environment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>

static TEB Teb;
static PTEB CurrentTeb;
#undef NtCurrentTeb
#define NtCurrentTeb() CurrentTeb
#include "subsystems/win/win32k/gdi/ntgdi/gdidbg.c"
#include <hostrt.h>

static PROCESSINFO Process;
static RTL_USER_PROCESS_PARAMETERS Parameters;
static PEB Peb;

PPEB NTAPI PsGetProcessPeb(PEPROCESS ProcessObject)
{
    return &Peb;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    return &Process;
}

int main(void)
{
    static WCHAR TooLong[sizeof(L"DEBUGCHANNEL=") / sizeof(WCHAR) + UNICODE_STRING_MAX_CHARS + 2] = L"DEBUGCHANNEL=";
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"DEBUGCHANNEL");
    WCHAR Buffer[RTL_NUMBER_OF(L"trace+UserWnd")];
    UNICODE_STRING Value = { 0, sizeof(Buffer) - sizeof(WCHAR), Buffer };
    SIZE_T Index;
    WCHAR Missing[] = L"Other=value\0";
    WCHAR Single[] = L"DEBUGCHANNEL=trace+UserWnd\0";
    WCHAR Mixed[] = L"Other=value\0DEBUGCHANNEL=trace+ole,trace+typelib,trace+file,trace+shell,"
                    L"trace+process,warn+ole,trace+UserWnd,trace-UserWnd,warn+UserMsgQ\0";

    CurrentTeb = &Teb;
    Peb.ProcessParameters = &Parameters;
    Parameters.Environment = Missing;
    HOST_CHECK(DbgInitDebugChannels());
    HOST_CHECK(Process.DbgChannelLevel[DbgChUserWnd] == ERR_LEVEL);

    Parameters.Environment = Single;
    HOST_CHECK(QueryEnvironmentVariable(&Name, &Value) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Value.Length == sizeof(Buffer) - sizeof(WCHAR));
    Value.MaximumLength = sizeof(Buffer);
    HOST_CHECK(QueryEnvironmentVariable(&Name, &Value) == STATUS_SUCCESS);
    HOST_CHECK(!wcscmp(Buffer, L"trace+UserWnd"));
    HOST_CHECK(DbgInitDebugChannels());
    HOST_CHECK(Process.DbgChannelLevel[DbgChUserWnd] == (ERR_LEVEL | TRACE_LEVEL));
    HOST_CHECK(!HostPoolAllocations);

    Parameters.Environment = Mixed;
    HostPoolFailAfter = 0;
    HOST_CHECK(!DbgInitDebugChannels());
    HOST_CHECK(Process.DbgChannelLevel[DbgChUserWnd] == ERR_LEVEL);
    HOST_CHECK(DbgInitDebugChannels());
    HOST_CHECK(Process.DbgChannelLevel[DbgChUserWnd] == ERR_LEVEL);
    HOST_CHECK(Process.DbgChannelLevel[DbgChUserMsgQ] == (ERR_LEVEL | WARN_LEVEL));
    HOST_CHECK(HostPoolAllocations == 1 && HostPoolFrees == 1);

    for (Index = wcslen(TooLong); Index < RTL_NUMBER_OF(TooLong) - 2; Index++)
        TooLong[Index] = L'x';
    Parameters.Environment = TooLong;
    HOST_CHECK(!DbgInitDebugChannels());
    HOST_CHECK(Process.DbgChannelLevel[DbgChUserMsgQ] == ERR_LEVEL);
    HOST_CHECK(HostPoolAllocations == 1 && HostPoolFrees == 1);
    return HOST_CHECK_DONE();
}
