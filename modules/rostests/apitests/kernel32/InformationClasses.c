/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Values, sizes and access the priority and memory information classes accept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

#ifndef THREAD_SET_LIMITED_INFORMATION
#define THREAD_SET_LIMITED_INFORMATION 0x0400
#endif

static void
CheckPriority(const char *What, LONG Value, KPRIORITY Expected)
{
    THREAD_BASIC_INFORMATION Basic;
    LONG Base = 0;
    NTSTATUS Status;

    Status = NtQueryInformationThread(NtCurrentThread(), ThreadActualBasePriority, &Base, sizeof(Base), NULL);
    ok(Status == STATUS_SUCCESS && Base == Expected, "%s %ld: status %lx, base priority %ld, expected %ld\n",
       What, Value, Status, Base, Expected);
    Status = NtQueryInformationThread(NtCurrentThread(), ThreadBasicInformation, &Basic, sizeof(Basic), NULL);
    ok(Status == STATUS_SUCCESS, "status %lx\n", Status);
}

static void
TestActualBasePriority(void)
{
    static const struct
    {
        LONG Value;
        NTSTATUS Status;
    } Values[] =
    {
        { 4, STATUS_SUCCESS }, { 1, STATUS_SUCCESS }, { 15, STATUS_SUCCESS }, { 9, STATUS_SUCCESS },
        { 0, STATUS_INVALID_PARAMETER }, { -1, STATUS_INVALID_PARAMETER }, { 32, STATUS_INVALID_PARAMETER },
    };
    LONG Before = 0, Increment = 0;
    NTSTATUS Status;
    ULONG i;

    NtQueryInformationThread(NtCurrentThread(), ThreadActualBasePriority, &Before, sizeof(Before), NULL);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        Status = NtSetInformationThread(NtCurrentThread(), ThreadActualBasePriority, (PVOID)&Values[i].Value, sizeof(LONG));
        ok(Status == Values[i].Status, "%ld: status %lx, expected %lx\n", Values[i].Value, Status, Values[i].Status);
        CheckPriority("actual base priority", Values[i].Value, NT_SUCCESS(Values[i].Status) ? Values[i].Value : Before);
        Status = NtSetInformationThread(NtCurrentThread(), ThreadBasePriority, &Increment, sizeof(Increment));
        ok(Status == STATUS_SUCCESS, "status %lx\n", Status);
        CheckPriority("increment", 0, Before);
    }
}

static void
TestRealTimeIncrements(void)
{
    DWORD Class = GetPriorityClass(GetCurrentProcess());
    LONG Increment, Expected;
    NTSTATUS Status;

    ok(SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS), "error %lu\n", GetLastError());
    if (GetPriorityClass(GetCurrentProcess()) != REALTIME_PRIORITY_CLASS)
    {
        skip("The real-time class was not given\n");
    }
    else
    {
        for (Increment = -18; Increment <= 18; Increment++)
        {
            Status = NtSetInformationThread(NtCurrentThread(), ThreadBasePriority, &Increment, sizeof(Increment));
            ok(Status == STATUS_SUCCESS, "%ld: status %lx\n", Increment, Status);
            Expected = min(max(24 + Increment, 16), 31);
            CheckPriority("real-time increment", Increment, Expected);
        }
    }
    Increment = 0;
    NtSetInformationThread(NtCurrentThread(), ThreadBasePriority, &Increment, sizeof(Increment));
    SetPriorityClass(GetCurrentProcess(), Class);
}

static void
TestThreadAccess(void)
{
    static const struct
    {
        THREADINFOCLASS Class;
        ULONG Length;
        ULONG_PTR Value;
        BOOL Limited;
    } Classes[] =
    {
        { ThreadPriority, sizeof(LONG), 8, TRUE },
        { ThreadBasePriority, sizeof(LONG), 0, TRUE },
        { ThreadAffinityMask, sizeof(KAFFINITY), 1, TRUE },
        { ThreadPriorityBoost, sizeof(ULONG), 0, TRUE },
        { ThreadActualBasePriority, sizeof(LONG), 8, TRUE },
        { ThreadIdealProcessor, sizeof(ULONG), 0, FALSE },
        { ThreadIoPriority, sizeof(ULONG), 2, FALSE },
        { ThreadPagePriority, sizeof(ULONG), 5, FALSE },
        { ThreadPowerThrottlingState, 3 * sizeof(ULONG), 1, FALSE },
    };
    HANDLE Limited = OpenThread(THREAD_SET_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
    HANDLE Full = OpenThread(THREAD_SET_INFORMATION, FALSE, GetCurrentThreadId());
    DWORD_PTR Mask, System;
    ULONG_PTR Buffer[2];
    LONG Increment = 0;
    NTSTATUS Status;
    ULONG i;

    ok(Limited != NULL && Full != NULL, "error %lu\n", GetLastError());
    GetProcessAffinityMask(GetCurrentProcess(), &Mask, &System);
    for (i = 0; i < ARRAYSIZE(Classes); i++)
    {
        Buffer[0] = Classes[i].Value;
        Buffer[1] = 0;
        Status = NtSetInformationThread(Limited, Classes[i].Class, Buffer, Classes[i].Length);
        ok(Status == (Classes[i].Limited ? STATUS_SUCCESS : STATUS_ACCESS_DENIED), "class %u: status %lx\n",
           Classes[i].Class, Status);
        Status = NtSetInformationThread(Full, Classes[i].Class, Buffer, Classes[i].Length);
        ok(NT_SUCCESS(Status), "class %u: status %lx\n", Classes[i].Class, Status);
    }
    SetThreadAffinityMask(GetCurrentThread(), Mask);
    NtSetInformationThread(NtCurrentThread(), ThreadBasePriority, &Increment, sizeof(Increment));
    CloseHandle(Limited);
    CloseHandle(Full);
}

static void
TestPagePriority(void)
{
    ULONG Value;
    NTSTATUS Status, Expected;

    for (Value = 0; Value <= 6; Value++)
    {
        Expected = Value == 0 || Value == 6 ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
        Status = NtSetInformationThread(NtCurrentThread(), ThreadPagePriority, &Value, sizeof(Value));
        ok(Status == Expected, "thread %lu: status %lx, expected %lx\n", Value, Status, Expected);
        Status = NtSetInformationProcess(NtCurrentProcess(), ProcessPagePriority, &Value, sizeof(Value));
        ok(Status == Expected, "process %lu: status %lx, expected %lx\n", Value, Status, Expected);
    }
    Value = 5;
    NtSetInformationThread(NtCurrentThread(), ThreadPagePriority, &Value, sizeof(Value));
    NtSetInformationProcess(NtCurrentProcess(), ProcessPagePriority, &Value, sizeof(Value));
}

static void
TestMemoryExhaustion(void)
{
    static const struct
    {
        USHORT Version, Reserved;
        ULONG Type;
        ULONG_PTR Value;
        NTSTATUS Status;
    } Values[] =
    {
        { 1, 0, 0, 1, STATUS_SUCCESS }, { 1, 0, 0, 0, STATUS_SUCCESS }, { 1, 0, 0, 2, STATUS_SUCCESS },
        { 1, 0, 0, MAXULONG_PTR, STATUS_SUCCESS }, { 0, 0, 0, 0, STATUS_INVALID_PARAMETER },
        { 2, 0, 0, 0, STATUS_INVALID_PARAMETER }, { 1, 1, 0, 0, STATUS_SUCCESS },
        { 1, 0, 1, 0, STATUS_INVALID_PARAMETER },
    };
    PROCESS_MEMORY_EXHAUSTION_INFO Info[2];
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        memset(Info, 0, sizeof(Info));
        Info[0].Version = Values[i].Version;
        Info[0].Reserved = Values[i].Reserved;
        Info[0].Type = Values[i].Type;
        Info[0].Value = Values[i].Value;
        Status = NtSetInformationProcess(NtCurrentProcess(), ProcessMemoryExhaustion, Info, sizeof(Info[0]));
        ok(Status == Values[i].Status, "%lu: status %lx, expected %lx\n", i, Status, Values[i].Status);
    }
    memset(Info, 0, sizeof(Info));
    Info[0].Version = 1;
    for (i = 0; i <= sizeof(Info[0]) + 4; i += 4)
    {
        if (i == sizeof(Info[0]))
            continue;
        Status = NtSetInformationProcess(NtCurrentProcess(), ProcessMemoryExhaustion, Info, i);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "size %lu: status %lx\n", i, Status);
    }
}

#define TCB_PRIVILEGE 7

static void
TestInPrivate(void)
{
    static UCHAR Buffer[16];
    NTSTATUS Status;
    BOOLEAN Enabled;
    ULONG i;

    /* The buffer, its size and the privileges of the caller do not count */
    RtlAdjustPrivilege(TCB_PRIVILEGE, FALSE, FALSE, &Enabled);
    for (i = 0; i < 10; i++)
    {
        Status = NtSetInformationProcess(NtCurrentProcess(), ProcessInPrivate, Buffer + 1, i);
        ok(Status == STATUS_SUCCESS, "size %lu: status %lx\n", i, Status);
        Status = NtSetInformationProcess(NtCurrentProcess(), ProcessInPrivate, NULL, i);
        ok(Status == STATUS_SUCCESS, "size %lu: status %lx\n", i, Status);
    }
    Status = NtSetInformationProcess((HANDLE)0x1234568, ProcessInPrivate, Buffer + 1, 1);
    ok(Status == STATUS_INVALID_HANDLE, "status %lx\n", Status);
}

START_TEST(InformationClasses)
{
    TestActualBasePriority();
    TestRealTimeIncrements();
    TestThreadAccess();
    TestPagePriority();
    TestMemoryExhaustion();
    TestInPrivate();
}
