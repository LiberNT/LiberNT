/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which error modes keep a hard error from being shown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#ifndef HARDERROR_OVERRIDE_ERRORMODE
#define HARDERROR_OVERRIDE_ERRORMODE 0x10000000
#endif

#define NATIVE_TEB_HARD_ERROR_MODE 0x16B0
#define TEB32_HARD_ERROR_MODE      0xF28

static
ULONG
RaiseNotification(
    _In_ BOOL Override)
{
    UNICODE_STRING Text = RTL_CONSTANT_STRING(L"This box closes by itself");
    UNICODE_STRING Caption = RTL_CONSTANT_STRING(L"LiberNT hard error test");
    ULONG_PTR Parameters[4] = { (ULONG_PTR)&Text, (ULONG_PTR)&Caption, 0, 1 };
    ULONG Response = 0xdeadbeef;
    NTSTATUS Status;

    Status = NtRaiseHardError(Override ? STATUS_SERVICE_NOTIFICATION | HARDERROR_OVERRIDE_ERRORMODE : STATUS_SERVICE_NOTIFICATION,
                              ARRAYSIZE(Parameters), 3, Parameters, OptionOk, &Response);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return Response;
}

static
DWORD
WINAPI
OtherThread(
    _In_ PVOID Parameter)
{
    *(PULONG)Parameter = RaiseNotification(FALSE);
    return 0;
}

static
VOID
TestStoredMode(VOID)
{
    PUCHAR Teb = (PUCHAR)NtCurrentTeb();
    BOOL Wow64 = FALSE;
    ULONG OldMode;

    IsWow64Process(GetCurrentProcess(), &Wow64);
    if (sizeof(PVOID) == sizeof(ULONG) && !Wow64)
    {
        skip("There is no native TEB next to this one\n");
        return;
    }

    ok_ntstatus(RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS, &OldMode), STATUS_SUCCESS);
    if (Wow64)
    {
        ok_hex(*(PULONG)(Teb + TEB32_HARD_ERROR_MODE), 0);
        Teb += NtCurrentTeb()->WowTebOffset;
    }
    ok_hex(*(PULONG)(Teb + NATIVE_TEB_HARD_ERROR_MODE), RTL_SEM_FAILCRITICALERRORS);
    ok_hex(RtlGetThreadErrorMode(), RTL_SEM_FAILCRITICALERRORS);

    *(PULONG)(Teb + NATIVE_TEB_HARD_ERROR_MODE) = RTL_SEM_NOGPFAULTERRORBOX;
    ok_hex(RtlGetThreadErrorMode(), RTL_SEM_NOGPFAULTERRORBOX);
    ok_ntstatus(RtlSetThreadErrorMode(OldMode, NULL), STATUS_SUCCESS);
}

START_TEST(NtRaiseHardErrorMode)
{
    static const ULONG ThreadModes[] =
    {
        0,
        RTL_SEM_FAILCRITICALERRORS,
        RTL_SEM_NOGPFAULTERRORBOX,
        RTL_SEM_FAILCRITICALERRORS | RTL_SEM_NOGPFAULTERRORBOX,
    };
    UINT OldProcessMode = SetErrorMode(0);
    ULONG OldThreadMode, Process, Override, Response, Expected;
    HANDLE Thread;
    UINT i;

    TestStoredMode();

    ok_ntstatus(RtlSetThreadErrorMode(0, &OldThreadMode), STATUS_SUCCESS);
    for (Override = 0; Override < 2; Override++)
    {
        for (Process = 0; Process < 2; Process++)
        {
            SetErrorMode(Process ? SEM_FAILCRITICALERRORS : 0);
            for (i = 0; i < ARRAYSIZE(ThreadModes); i++)
            {
                RtlSetThreadErrorMode(ThreadModes[i], NULL);
                Expected = (ThreadModes[i] & RTL_SEM_FAILCRITICALERRORS) || (Process && !Override) ? ResponseReturnToCaller : ResponseOk;
                Response = RaiseNotification(Override);
                ok(Response == Expected, "override %lu, process mode %lu, thread mode 0x%lx: response %lu, expected %lu\n",
                   Override, Process, ThreadModes[i], Response, Expected);
            }
        }
    }

    SetErrorMode(0);
    RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS, NULL);
    Response = 0xdeadbeef;
    Thread = CreateThread(NULL, 0, OtherThread, &Response, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok(Response == ResponseOk, "another thread: response %lu\n", Response);
    }

    RtlSetThreadErrorMode(OldThreadMode, NULL);
    SetErrorMode(OldProcessMode);
}
