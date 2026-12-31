/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which limits a job takes, in which order they are looked at, what is read back and when a job time starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TIME 0x2
#define JOB_TIME 0x4
#define WORKING_SET 0x1
#define ACTIVE 0x8
#define AFFINITY 0x10
#define CLASS 0x20
#define PRESERVE 0x40
#define SCHEDULING 0x80
#define PROCESS_MEMORY 0x100
#define JOB_MEMORY 0x200
#define SUBSET 0x4000

#define BAD STATUS_INVALID_PARAMETER
#define HELD STATUS_PRIVILEGE_NOT_HELD
#define LOWEST 0x14000

/* The limits that are asked for, what comes of it without and with the privilege, and what is kept of them */
static const struct
{
    ULONG Flags;
    LONGLONG ProcessTime, JobTime;
    SIZE_T Minimum, Maximum;
    ULONG_PTR Affinity;
    ULONG Active, Class, Scheduling;
    SIZE_T ProcessMemory, JobMemory;
    NTSTATUS Without, With;
} Limits[] =
{
    { TIME, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { TIME, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { TIME, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { JOB_TIME, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { JOB_TIME, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { JOB_TIME, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { WORKING_SET, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { WORKING_SET, 0, 0, -1, -1, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { WORKING_SET, 0, 0, LOWEST, LOWEST - 1, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { WORKING_SET, 0, 0, LOWEST - 1, 0x100000, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { WORKING_SET, 0, 0, 0, 0x100000, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { WORKING_SET, 0, 0, LOWEST, LOWEST, 0, 0, 0, 0, 0, 0, HELD, 0 },
    { WORKING_SET, 0, 0, LOWEST, 0x100000, 0, 0, 0, 0, 0, 0, HELD, 0 },
    { WORKING_SET, 0, 0, 0x32001, 0x159000, 0, 0, 0, 0, 0, 0, HELD, 0 },
    { WORKING_SET, 0, 0, 0x1000000, 0x2000000, 0, 0, 0, 0, 0, 0, HELD, 0 },
    { WORKING_SET, 0, 0, LOWEST, -1, 0, 0, 0, 0, 0, 0, HELD, 0 },
    { ACTIVE, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { ACTIVE, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0 },
    { PROCESS_MEMORY, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { PROCESS_MEMORY, 0, 0, 0, 0, 0, 0, 0, 0, 0xFFF, 0, BAD, BAD },
    { PROCESS_MEMORY, 0, 0, 0, 0, 0, 0, 0, 0, 0x1FFF, 0, 0, 0 },
    { JOB_MEMORY, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { JOB_MEMORY, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFFF, BAD, BAD },
    { JOB_MEMORY, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x1FFF, 0, 0 },
    { AFFINITY, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { AFFINITY, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 },
    { SUBSET, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, BAD, BAD },
    { CLASS, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { CLASS, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0 },
    { CLASS, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, BAD, BAD },
    { CLASS, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, HELD, 0 },
    { SCHEDULING, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { SCHEDULING, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, HELD, 0 },
    { SCHEDULING, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, BAD, BAD },

    /* What is not asked for is neither looked at nor kept */
    { 0, 11, 12, 0x15000, 0x16000, 1, 3, 2, 7, 0x3000, 0x4000, 0, 0 },
    { 0, 0, 0, 5, 4, 0, 0, 9, 99, 1, 1, 0, 0 },
    { PRESERVE, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },

    /* The first limit that cannot be taken decides: class, scheduling, times, working set, memory, processors */
    { CLASS | SCHEDULING, 0, 0, 0, 0, 0, 0, 3, 10, 0, 0, HELD, BAD },
    { SCHEDULING | TIME, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, HELD, BAD },
    { CLASS | TIME, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, HELD, BAD },
    { WORKING_SET | JOB_TIME, 0, 0, 0x1000000, 0x2000000, 0, 0, 0, 0, 0, 0, BAD, BAD },
    { WORKING_SET | PROCESS_MEMORY, 0, 0, 0x1000000, 0x2000000, 0, 0, 0, 0, 0, 0, HELD, BAD },
    { WORKING_SET | JOB_MEMORY, 0, 0, 0x1000000, 0x2000000, 0, 0, 0, 0, 0, 0, HELD, BAD },
    { WORKING_SET | AFFINITY, 0, 0, 0x1000000, 0x2000000, 0, 0, 0, 0, 0, 0, HELD, BAD },
    { WORKING_SET | SUBSET, 0, 0, 0x1000000, 0x2000000, 1, 0, 0, 0, 0, 0, HELD, BAD },
    { CLASS | AFFINITY, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, HELD, BAD },
};

static void EnablePrivilege(BOOL Enable)
{
    TOKEN_PRIVILEGES Privilege = { 1, { { { SE_INC_BASE_PRIORITY_PRIVILEGE, 0 }, Enable ? SE_PRIVILEGE_ENABLED : 0 } } };
    HANDLE Token;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token);
    ok_hex(Status, STATUS_SUCCESS);
    Status = NtAdjustPrivilegesToken(Token, FALSE, &Privilege, 0, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    NtClose(Token);
}

static NTSTATUS SetLimits(HANDLE Job, ULONG i)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Asked;

    RtlZeroMemory(&Asked, sizeof(Asked));
    Asked.BasicLimitInformation.LimitFlags = Limits[i].Flags;
    Asked.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart = Limits[i].ProcessTime;
    Asked.BasicLimitInformation.PerJobUserTimeLimit.QuadPart = Limits[i].JobTime;
    Asked.BasicLimitInformation.MinimumWorkingSetSize = Limits[i].Minimum;
    Asked.BasicLimitInformation.MaximumWorkingSetSize = Limits[i].Maximum;
    Asked.BasicLimitInformation.Affinity = Limits[i].Affinity;
    Asked.BasicLimitInformation.ActiveProcessLimit = Limits[i].Active;
    Asked.BasicLimitInformation.PriorityClass = Limits[i].Class;
    Asked.BasicLimitInformation.SchedulingClass = Limits[i].Scheduling;
    Asked.ProcessMemoryLimit = Limits[i].ProcessMemory;
    Asked.JobMemoryLimit = Limits[i].JobMemory;
    return NtSetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Asked, sizeof(Asked));
}

static void QueryLimits(HANDLE Job, JOBOBJECT_EXTENDED_LIMIT_INFORMATION *Kept)
{
    NTSTATUS Status;

    RtlFillMemory(Kept, sizeof(*Kept), 0x55);
    Status = NtQueryInformationJobObject(Job, JobObjectExtendedLimitInformation, Kept, sizeof(*Kept), NULL);
    ok_hex(Status, STATUS_SUCCESS);
}

static void TestLimits(void)
{
    ULONG i, Has;

    for (Has = 0; Has < 2; Has++)
    {
        EnablePrivilege(Has);
        for (i = 0; i < RTL_NUMBER_OF(Limits); i++)
        {
            const NTSTATUS Expected = Has ? Limits[i].With : Limits[i].Without;
            const ULONG Flags = NT_SUCCESS(Expected) ? Limits[i].Flags & ~PRESERVE : 0;
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION Kept;
            NTSTATUS Status;
            HANDLE Job;

            Status = NtCreateJobObject(&Job, JOB_OBJECT_ALL_ACCESS, NULL);
            ok_hex(Status, STATUS_SUCCESS);
            Status = SetLimits(Job, i);
            ok(Status == Expected, "%lu, privilege %lu: 0x%lx, not 0x%lx\n", i, Has, Status, Expected);

            QueryLimits(Job, &Kept);
#define CHECK_KEPT(Field, Flag, Value) \
            ok((ULONGLONG)(Kept.Field) == (ULONGLONG)((Flags & (Flag)) ? (Value) : 0), "%lu, privilege %lu: " #Field " is 0x%I64x\n", \
               i, Has, (ULONGLONG)(Kept.Field))
            ok(Kept.BasicLimitInformation.LimitFlags == Flags, "%lu, privilege %lu: flags 0x%lx\n", i, Has,
               Kept.BasicLimitInformation.LimitFlags);
            CHECK_KEPT(BasicLimitInformation.PerProcessUserTimeLimit.QuadPart, TIME, Limits[i].ProcessTime);
            CHECK_KEPT(BasicLimitInformation.PerJobUserTimeLimit.QuadPart, JOB_TIME, Limits[i].JobTime);
            CHECK_KEPT(BasicLimitInformation.MinimumWorkingSetSize, WORKING_SET, Limits[i].Minimum);
            CHECK_KEPT(BasicLimitInformation.MaximumWorkingSetSize, WORKING_SET, Limits[i].Maximum);
            CHECK_KEPT(BasicLimitInformation.Affinity, AFFINITY, Limits[i].Affinity);
            CHECK_KEPT(BasicLimitInformation.ActiveProcessLimit, ACTIVE, Limits[i].Active);
            CHECK_KEPT(BasicLimitInformation.PriorityClass, CLASS, Limits[i].Class);
            CHECK_KEPT(ProcessMemoryLimit, PROCESS_MEMORY, Limits[i].ProcessMemory & ~(SIZE_T)0xFFF);
            CHECK_KEPT(JobMemoryLimit, JOB_MEMORY, Limits[i].JobMemory & ~(SIZE_T)0xFFF);
#undef CHECK_KEPT
            ok(Kept.BasicLimitInformation.SchedulingClass == ((Flags & SCHEDULING) ? Limits[i].Scheduling : 5),
               "%lu, privilege %lu: scheduling class %lu\n", i, Has, Kept.BasicLimitInformation.SchedulingClass);
            NtClose(Job);
        }
    }
    EnablePrivilege(FALSE);
}

/* A new set of limits replaces the one before, except for a job time that is to be preserved and what the class cannot name */
static void TestReplacing(void)
{
    static const struct { ULONG Flags; LONGLONG Time; ULONG KeptFlags; LONGLONG KeptTime; } Steps[] =
    {
        { PRESERVE, 5, 0, 0 },
        { JOB_TIME, 100, JOB_TIME, 100 },
        { PRESERVE, 5, JOB_TIME, 100 },
        { PRESERVE | JOB_TIME, 6, JOB_TIME, 6 },
        { JOB_TIME, 0, JOB_TIME, 6 },
        { PRESERVE | ACTIVE, 0, JOB_TIME | ACTIVE, 6 },
        { 0, 7, 0, 0 },
        { PRESERVE, 8, 0, 0 },
    };
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Asked, Kept;
    NTSTATUS Status;
    HANDLE Job;
    ULONG i;

    Status = NtCreateJobObject(&Job, JOB_OBJECT_ALL_ACCESS, NULL);
    ok_hex(Status, STATUS_SUCCESS);

    RtlZeroMemory(&Asked, sizeof(Asked));
    Asked.BasicLimitInformation.LimitFlags = PROCESS_MEMORY | JOB_MEMORY;
    Asked.ProcessMemoryLimit = 0x12345678;
    Asked.JobMemoryLimit = 0x23456789;
    Status = NtSetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Asked, sizeof(Asked));
    ok_hex(Status, STATUS_SUCCESS);

    for (i = 0; i < RTL_NUMBER_OF(Steps); i++)
    {
        RtlZeroMemory(&Asked, sizeof(Asked));
        Asked.BasicLimitInformation.LimitFlags = Steps[i].Flags;
        Asked.BasicLimitInformation.PerJobUserTimeLimit.QuadPart = Steps[i].Time;
        Status = NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Asked.BasicLimitInformation,
                                           sizeof(Asked.BasicLimitInformation));
        ok(Status == ((Steps[i].Flags == JOB_TIME && !Steps[i].Time) ? BAD : STATUS_SUCCESS), "step %lu: 0x%lx\n", i, Status);

        QueryLimits(Job, &Kept);
        ok(Kept.BasicLimitInformation.LimitFlags == (Steps[i].KeptFlags | PROCESS_MEMORY | JOB_MEMORY), "step %lu: flags 0x%lx\n",
           i, Kept.BasicLimitInformation.LimitFlags);
        ok(Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart == Steps[i].KeptTime, "step %lu: job time %I64d\n", i,
           Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart);
        ok(Kept.ProcessMemoryLimit == 0x12345000 && Kept.JobMemoryLimit == 0x23456000, "step %lu: memory 0x%Ix 0x%Ix\n", i,
           (size_t)Kept.ProcessMemoryLimit, (size_t)Kept.JobMemoryLimit);
    }
    NtClose(Job);
}

#define HOUR (3600LL * 10000000)

static LONGLONG QueryTimes(HANDLE Job, JOBOBJECT_BASIC_ACCOUNTING_INFORMATION *Times)
{
    NTSTATUS Status;

    RtlZeroMemory(Times, sizeof(*Times));
    Status = NtQueryInformationJobObject(Job, JobObjectBasicAccountingInformation, Times, sizeof(*Times), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    return Times->TotalUserTime.QuadPart;
}

static void SetTime(HANDLE Job, ULONG Flags, LONGLONG Time)
{
    JOBOBJECT_BASIC_LIMIT_INFORMATION Asked;
    NTSTATUS Status;

    RtlZeroMemory(&Asked, sizeof(Asked));
    Asked.LimitFlags = Flags;
    Asked.PerJobUserTimeLimit.QuadPart = Time;
    Status = NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Asked, sizeof(Asked));
    ok_hex(Status, Flags == JOB_TIME && !Time ? BAD : STATUS_SUCCESS);
}

/* A job time counts from when it is set, on top of what the running processes of the job and of the jobs in it have used */
static void TestNewTime(void)
{
    static const struct { ULONG Flags; LONGLONG Time; } Others[] = { { PRESERVE, 5 }, { JOB_TIME, 0 }, { ACTIVE, 0 }, { 0, HOUR }, { PRESERVE, HOUR } };
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION Before, After;
    STARTUPINFOW Startup = { sizeof(Startup) };
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Kept;
    WCHAR Self[MAX_PATH], Command[MAX_PATH + 40];
    PROCESS_INFORMATION Child;
    HANDLE Outer, Inner;
    LONGLONG Left;
    NTSTATUS Status;
    ULONG i;

    Status = NtCreateJobObject(&Outer, JOB_OBJECT_ALL_ACCESS, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    Status = NtCreateJobObject(&Inner, JOB_OBJECT_ALL_ACCESS, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    GetModuleFileNameW(NULL, Self, RTL_NUMBER_OF(Self));
    _snwprintf(Command, RTL_NUMBER_OF(Command), L"\"%ls\" JobLimits spin", Self);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Child))
    {
        skip("no process: %lu\n", GetLastError());
        return;
    }
    Status = NtAssignProcessToJobObject(Outer, Child.hProcess);
    ok_hex(Status, STATUS_SUCCESS);
    Status = NtAssignProcessToJobObject(Inner, Child.hProcess);
    ok_hex(Status, STATUS_SUCCESS);
    ResumeThread(Child.hThread);
    for (i = 0; i < 200 && QueryTimes(Outer, &Before) < 2000000; i++) Sleep(50);
    ok(Before.TotalUserTime.QuadPart > 0, "the process uses no time\n");

    QueryTimes(Outer, &Before);
    SetTime(Outer, JOB_TIME, HOUR);
    QueryLimits(Outer, &Kept);
    QueryTimes(Outer, &After);
    Left = Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart - HOUR;
    ok(Left >= Before.TotalUserTime.QuadPart && Left <= After.TotalUserTime.QuadPart, "%I64d on top, used %I64d to %I64d\n", Left,
       Before.TotalUserTime.QuadPart, After.TotalUserTime.QuadPart);
    QueryLimits(Inner, &Kept);
    ok(Kept.BasicLimitInformation.LimitFlags == 0 && Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart == 0, "nested job: %I64d\n",
       Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart);

    Status = NtTerminateJobObject(Outer, STATUS_SUCCESS);
    ok_hex(Status, STATUS_SUCCESS);
    WaitForSingleObject(Child.hProcess, 10000);
    for (i = 0; i < 100; i++)
    {
        QueryTimes(Outer, &Before);
        if (!Before.ActiveProcesses) break;
        Sleep(50);
    }
    ok(Before.ThisPeriodTotalUserTime.QuadPart > 0 && Before.ThisPeriodTotalUserTime.QuadPart == Before.TotalUserTime.QuadPart &&
       Before.ThisPeriodTotalKernelTime.QuadPart == Before.TotalKernelTime.QuadPart, "period of %I64d, used %I64d\n",
       Before.ThisPeriodTotalUserTime.QuadPart, Before.TotalUserTime.QuadPart);
    ok_int(WaitForSingleObject(Outer, 0), WAIT_OBJECT_0);

    /* Nothing but a new job time ends the period */
    for (i = 0; i < RTL_NUMBER_OF(Others); i++)
    {
        SetTime(Outer, Others[i].Flags, Others[i].Time);
        QueryTimes(Outer, &After);
        ok(RtlEqualMemory(&Before, &After, sizeof(After)), "step %lu: period of %I64d, not %I64d\n", i,
           After.ThisPeriodTotalUserTime.QuadPart, Before.ThisPeriodTotalUserTime.QuadPart);
        ok_int(WaitForSingleObject(Outer, 0), WAIT_OBJECT_0);
    }
    SetTime(Outer, JOB_TIME | PRESERVE, HOUR);
    QueryTimes(Outer, &After);
    ok(After.ThisPeriodTotalUserTime.QuadPart == 0 && After.ThisPeriodTotalKernelTime.QuadPart == 0, "new period of %I64d and %I64d\n",
       After.ThisPeriodTotalUserTime.QuadPart, After.ThisPeriodTotalKernelTime.QuadPart);
    ok(After.TotalUserTime.QuadPart == Before.TotalUserTime.QuadPart && After.TotalKernelTime.QuadPart == Before.TotalKernelTime.QuadPart,
       "used %I64d, not %I64d\n", After.TotalUserTime.QuadPart, Before.TotalUserTime.QuadPart);
    ok_int(WaitForSingleObject(Outer, 0), WAIT_TIMEOUT);
    QueryLimits(Outer, &Kept);
    ok(Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart == HOUR, "job time %I64d\n",
       Kept.BasicLimitInformation.PerJobUserTimeLimit.QuadPart);

    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
    NtClose(Inner);
    NtClose(Outer);
}

START_TEST(JobLimits)
{
    ULONG Start = GetTickCount();
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) > 2)
    {
        while (GetTickCount() - Start < 30000) YieldProcessor();
        return;
    }
    TestLimits();
    TestReplacing();
    TestNewTime();
}
