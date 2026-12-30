/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests high-resolution waitable timers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include "precomp.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#ifndef EX_TIMER_HIGH_RESOLUTION
#define EX_TIMER_HIGH_RESOLUTION 0x4
#endif
#ifndef EX_TIMER_NOTIFICATION
#define EX_TIMER_NOTIFICATION (1UL << 31)
#endif

#define SAMPLES 41

typedef HANDLE (WINAPI *PFN_CREATE_EX)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);

typedef VOID (WINAPI *PFN_QUERY_INTERRUPT_TIME)(PULONGLONG);

/* The timer signals, and not before the system clock has reached its due time */
static VOID
WaitForDue(HANDLE Timer, LONGLONG Due100ns)
{
    HMODULE Module = GetModuleHandleW(L"kernelbase.dll");
    PFN_QUERY_INTERRUPT_TIME QueryTick, QueryPrecise;
    LARGE_INTEGER Due;
    ULONGLONG Set = 0, Fired = 0;
    ULONG Index;

    if (!Module)
        Module = GetModuleHandleW(L"kernel32.dll");
    QueryTick = (PFN_QUERY_INTERRUPT_TIME)GetProcAddress(Module, "QueryInterruptTime");
    QueryPrecise = (PFN_QUERY_INTERRUPT_TIME)GetProcAddress(Module, "QueryInterruptTimePrecise");
    ok(QueryTick && QueryPrecise, "QueryInterruptTime or QueryInterruptTimePrecise is not exported\n");

    for (Index = 0; Index < SAMPLES; ++Index)
    {
        Due.QuadPart = Due100ns;
        if (QueryTick) QueryTick(&Set);
        ok(SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE), "SetWaitableTimer: %lu\n", GetLastError());
        ok(WaitForSingleObject(Timer, 5000) == WAIT_OBJECT_0, "the timer did not fire\n");
        if (QueryPrecise) QueryPrecise(&Fired);
        if (QueryTick && QueryPrecise)
            ok(Fired >= Set + (ULONGLONG)(-Due100ns), "the timer fired %I64u before its due time\n", Set + (ULONGLONG)(-Due100ns) - Fired);
    }
}

typedef NTSTATUS (NTAPI *PFN_NT_CREATE_TIMER2)(PHANDLE, PVOID, POBJECT_ATTRIBUTES, ULONG, ACCESS_MASK);

/* A timer made by NtCreateTimer2 has no name and takes no object attributes at all */
static VOID
TestNtCreateTimer2(VOID)
{
    PFN_NT_CREATE_TIMER2 pNtCreateTimer2;
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    HANDLE Timer;
    BOOL Wow64 = FALSE;

    pNtCreateTimer2 = (PFN_NT_CREATE_TIMER2)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateTimer2");
    ok(pNtCreateTimer2 != NULL, "NtCreateTimer2 is not exported\n");
    if (!pNtCreateTimer2)
        return;

    RtlInitUnicodeString(&Name, L"\\BaseNamedObjects\\LiberNTTimer2Name");
    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    Timer = NULL;
    Status = pNtCreateTimer2(&Timer, NULL, &Attributes, EX_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER_3);
    ok(Timer == NULL, "a named timer handle %p was returned\n", Timer);
    if (NT_SUCCESS(Status)) CloseHandle(Timer);

    Timer = NULL;
    Status = pNtCreateTimer2(&Timer, NULL, &Attributes, EX_TIMER_NOTIFICATION, TIMER_ALL_ACCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER_3);
    if (NT_SUCCESS(Status)) CloseHandle(Timer);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_INHERIT, NULL, NULL);
    Timer = NULL;
    Status = pNtCreateTimer2(&Timer, NULL, &Attributes, EX_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER_3);
    if (NT_SUCCESS(Status)) CloseHandle(Timer);

    if (!IsWow64Process(GetCurrentProcess(), &Wow64) || !Wow64)
    {
        Timer = NULL;
        Status = pNtCreateTimer2(&Timer, NULL, (POBJECT_ATTRIBUTES)1, EX_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER_3);
        if (NT_SUCCESS(Status)) CloseHandle(Timer);
    }

    Timer = NULL;
    Status = pNtCreateTimer2(&Timer, NULL, &Attributes, 0x10, TIMER_ALL_ACCESS);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER_4);
    if (NT_SUCCESS(Status)) CloseHandle(Timer);

    Timer = NULL;
    Status = pNtCreateTimer2(&Timer, NULL, NULL, EX_TIMER_HIGH_RESOLUTION | EX_TIMER_NOTIFICATION, TIMER_ALL_ACCESS);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Timer != NULL, "no unnamed timer handle\n");
    if (NT_SUCCESS(Status)) CloseHandle(Timer);
}

START_TEST(WaitableTimerHighResolution)
{
    PFN_CREATE_EX Create;
    HANDLE Timer;
    LARGE_INTEGER Due;
    DWORD Index;

    Create = (PFN_CREATE_EX)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW");
    if (!Create)
    {
        skip("No CreateWaitableTimerExW\n");
        return;
    }

    SetLastError(0xdeadbeef);
    Timer = Create(NULL, NULL, 0x80000000u, TIMER_ALL_ACCESS);
    ok(Timer == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "unknown flag: %p, %lu\n", Timer, GetLastError());
    if (Timer) CloseHandle(Timer);

    Timer = Create(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ok(Timer != NULL, "high resolution timer: %lu\n", GetLastError());
    if (!Timer) return;
    WaitForDue(Timer, -20000);
    /* TODO: how soon a high-resolution timer fires after its due time needs a non-timing check */

    /* An auto-reset timer signals one waiter and clears. */
    ok(WaitForSingleObject(Timer, 0) == WAIT_TIMEOUT, "the fired timer stayed signaled\n");

    Due.QuadPart = -2000000;
    ok(SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE), "SetWaitableTimer: %lu\n", GetLastError());
    ok(CancelWaitableTimer(Timer), "CancelWaitableTimer: %lu\n", GetLastError());
    ok(WaitForSingleObject(Timer, 300) == WAIT_TIMEOUT, "a cancelled timer fired\n");

    Due.QuadPart = -10000;
    ok(SetWaitableTimer(Timer, &Due, 5, NULL, NULL, FALSE), "periodic SetWaitableTimer: %lu\n", GetLastError());
    for (Index = 0; Index < 5; ++Index)
        ok(WaitForSingleObject(Timer, 5000) == WAIT_OBJECT_0, "periodic fire %lu did not arrive\n", Index);
    ok(CancelWaitableTimer(Timer), "CancelWaitableTimer: %lu\n", GetLastError());
    CloseHandle(Timer);

    Timer = Create(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION | CREATE_WAITABLE_TIMER_MANUAL_RESET, TIMER_ALL_ACCESS);
    ok(Timer != NULL, "manual-reset high resolution timer: %lu\n", GetLastError());
    if (!Timer) return;
    WaitForDue(Timer, -20000);
    /* TODO: how soon a manual-reset high-resolution timer fires after its due time needs a non-timing check */
    ok(WaitForSingleObject(Timer, 0) == WAIT_OBJECT_0, "a manual-reset timer did not stay signaled\n");
    CloseHandle(Timer);

    SetLastError(0xdeadbeef);
    Timer = Create(NULL, L"LiberNTHighResolutionTimerName", CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    ok(Timer == NULL, "a named high resolution timer was created\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "named high resolution timer: error %lu\n", GetLastError());
    if (Timer) CloseHandle(Timer);

    {
        SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };

        SetLastError(0xdeadbeef);
        Timer = Create(&Security, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        ok(Timer == NULL, "a high resolution timer with security attributes was created\n");
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "high resolution timer with security attributes: error %lu\n", GetLastError());
        if (Timer) CloseHandle(Timer);
    }

    SetLastError(0xdeadbeef);
    Timer = Create(NULL, L"LiberNTHighResolutionTimerName", 0, TIMER_ALL_ACCESS);
    ok(Timer != NULL, "a named timer was not created: %lu\n", GetLastError());
    if (Timer) CloseHandle(Timer);

    TestNtCreateTimer2();
}
