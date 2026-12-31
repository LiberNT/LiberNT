/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process whose logon session cannot be read still connects to the window system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/main.c"
#include <hostrt.h>
#include <stdio.h>

static PROCESSINFO Info;
static NTSTATUS SessionStatus;
static ULONG Asked, Started, Failures, Checks;

#define CHECK(Condition) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: %s\n", __LINE__, #Condition); } } while (0)

PVOID NTAPI PsGetProcessWin32Process(PEPROCESS Process)
{
    return &Info;
}

HANDLE NTAPI PsGetProcessId(PEPROCESS Process)
{
    return (HANDLE)0x1234;
}

PPEB NTAPI PsGetProcessPeb(PEPROCESS Process)
{
    return NULL;
}

NTSTATUS NTAPI GetProcessLuid(PETHREAD Thread, PEPROCESS Process, PLUID Luid)
{
    Asked++;
    if (NT_SUCCESS(SessionStatus))
    {
        Luid->LowPart = 0x3e7;
        Luid->HighPart = 1;
    }
    return SessionStatus;
}

VOID FASTCALL IntApplyProcessStart(PPROCESSINFO Process)
{
    Started++;
}

static void Connect(NTSTATUS Session, ULONG Low, LONG High)
{
    memset(&Info, 0, sizeof(Info));
    SessionStatus = Session;
    Asked = Started = 0;
    CHECK(UserProcessCreate((PEPROCESS)0x1000) == STATUS_SUCCESS);
    CHECK(Asked == 1);
    CHECK(Started == 1);
    CHECK(Info.W32PF_flags & W32PF_PROCESSCONNECTED);
    CHECK(Info.W32Pid == 0x1234);
    CHECK(Info.luidSession.LowPart == Low && Info.luidSession.HighPart == High);
}

int main(void)
{
    Connect(STATUS_SUCCESS, 0x3e7, 1);
    Connect(STATUS_NO_TOKEN, 0, 0);
    Connect(STATUS_INSUFFICIENT_RESOURCES, 0, 0);
    printf("%lu checks, %lu failures\n", (unsigned long)Checks, (unsigned long)Failures);
    return Failures != 0;
}
