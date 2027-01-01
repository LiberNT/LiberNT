/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The processors and the priority a job leaves to its processes, their threads and the jobs in it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define AFFINITY JOB_OBJECT_LIMIT_AFFINITY
#define SUBSET (JOB_OBJECT_LIMIT_AFFINITY | JOB_OBJECT_LIMIT_SUBSET_AFFINITY)
#define PRIORITY JOB_OBJECT_LIMIT_PRIORITY_CLASS
#define NO_SUCH_PROCESSOR ((KAFFINITY)1 << (sizeof(KAFFINITY) * 8 - 1))

static HANDLE Child, ChildThread;

static BOOL StartChild(void)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH];

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return FALSE;
    }
    Child = Info.hProcess;
    ChildThread = Info.hThread;
    return TRUE;
}

static void EndChild(void)
{
    NtTerminateProcess(Child, 0);
    NtClose(ChildThread);
    NtClose(Child);
}

static HANDLE CreateJob(void)
{
    HANDLE Job = NULL;

    ok_hex(NtCreateJobObject(&Job, JOB_OBJECT_ALL_ACCESS, NULL), STATUS_SUCCESS);
    return Job;
}

static NTSTATUS Limit(HANDLE Job, ULONG Flags, KAFFINITY Affinity, ULONG PriorityClass)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;

    RtlZeroMemory(&Limits, sizeof(Limits));
    Limits.BasicLimitInformation.LimitFlags = Flags;
    Limits.BasicLimitInformation.Affinity = Affinity;
    Limits.BasicLimitInformation.PriorityClass = PriorityClass;
    return NtSetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits));
}

static KAFFINITY ProcessMask(void)
{
    PROCESS_BASIC_INFORMATION Basic = { 0 };

    ok_hex(NtQueryInformationProcess(Child, ProcessBasicInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
    return Basic.AffinityMask;
}

static KAFFINITY ThreadMask(void)
{
    THREAD_BASIC_INFORMATION Basic = { 0 };

    ok_hex(NtQueryInformationThread(ChildThread, ThreadBasicInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
    return Basic.AffinityMask;
}

static ULONG ProcessClass(void)
{
    PROCESS_PRIORITY_CLASS Class = { 0 };

    ok_hex(NtQueryInformationProcess(Child, ProcessPriorityClass, &Class, sizeof(Class), NULL), STATUS_SUCCESS);
    return Class.PriorityClass;
}

static NTSTATUS SetProcessMask(KAFFINITY Mask)
{
    return NtSetInformationProcess(Child, ProcessAffinityMask, &Mask, sizeof(Mask));
}

static NTSTATUS SetProcessGroupMask(KAFFINITY Mask)
{
    GROUP_AFFINITY Affinity = { Mask };

    return NtSetInformationProcess(Child, ProcessAffinityMask, &Affinity, sizeof(Affinity));
}

static NTSTATUS SetThreadMask(KAFFINITY Mask)
{
    return NtSetInformationThread(ChildThread, ThreadAffinityMask, &Mask, sizeof(Mask));
}

static NTSTATUS SetThreadGroupMask(KAFFINITY Mask)
{
    GROUP_AFFINITY Affinity = { Mask };

    return NtSetInformationThread(ChildThread, ThreadGroupInformation, &Affinity, sizeof(Affinity));
}

/* The status of a change, and the processors the process and its thread have after it */
#define CHECK(Change, Status, Process, Thread) do { \
    ok_hex(Change, Status); \
    ok_size_t(ProcessMask(), Process); \
    ok_size_t(ThreadMask(), Thread); } while (0)

/* The job decides alone unless it lets its processes take a part */
static void TestProcess(void)
{
    HANDLE Job = CreateJob();
    KAFFINITY All;

    if (!StartChild())
        return;
    All = ProcessMask();
    CHECK(SetProcessMask(0), STATUS_INVALID_PARAMETER, All, All);
    CHECK(SetProcessMask(NO_SUCH_PROCESSOR | 1), STATUS_INVALID_PARAMETER, All, All);
    CHECK(NtAssignProcessToJobObject(Job, Child), STATUS_SUCCESS, All, All);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 2, 2);
    CHECK(SetProcessMask(All), STATUS_SUCCESS, All, All);

    CHECK(Limit(Job, AFFINITY, 1, 0), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(3), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessGroupMask(2), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(0), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetProcessMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, 1, 1);

    CHECK(Limit(Job, JOB_OBJECT_LIMIT_SUBSET_AFFINITY, 3, 0), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(Limit(Job, SUBSET, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 2, 2);
    CHECK(SetProcessMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, 2, 2);
    CHECK(Limit(Job, SUBSET, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Job, SUBSET, 1, 0), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(3), STATUS_SUCCESS, 1, 1);

    /* The process keeps what it has when the limit goes */
    CHECK(Limit(Job, 0, 0, 0), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(All), STATUS_SUCCESS, All, All);
    EndChild();
    NtClose(Job);
}

/* The mask in the process environment block follows the processors of the process from its creation on */
static KAFFINITY PebMask(void)
{
    PROCESS_BASIC_INFORMATION Basic = { 0 };
    KAFFINITY Mask = 0;

    ok_hex(NtQueryInformationProcess(Child, ProcessBasicInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
    ok_hex(NtReadVirtualMemory(Child, (PUCHAR)Basic.PebBaseAddress + FIELD_OFFSET(PEB, ActiveProcessAffinityMask),
                               &Mask, sizeof(Mask), NULL), STATUS_SUCCESS);
    return Mask;
}

static void TestPeb(void)
{
    HANDLE Job = CreateJob();
    KAFFINITY All;

    if (!StartChild())
        return;
    All = ProcessMask();
    ok_size_t(NtCurrentTeb()->ProcessEnvironmentBlock->ActiveProcessAffinityMask, All);
    ok_size_t(PebMask(), All);
    ok_hex(SetProcessMask(2), STATUS_SUCCESS);
    ok_size_t(PebMask(), 2);
    ok_hex(SetProcessGroupMask(3), STATUS_SUCCESS);
    ok_size_t(PebMask(), 3);
    ok_hex(SetThreadMask(1), STATUS_SUCCESS);
    ok_size_t(PebMask(), 3);
    ok_hex(NtAssignProcessToJobObject(Job, Child), STATUS_SUCCESS);
    ok_size_t(PebMask(), 3);
    ok_hex(Limit(Job, AFFINITY, 1, 0), STATUS_SUCCESS);
    ok_size_t(PebMask(), 1);
    ok_hex(SetProcessMask(2), STATUS_SUCCESS);
    ok_size_t(PebMask(), 1);
    ok_hex(Limit(Job, SUBSET, 3, 0), STATUS_SUCCESS);
    ok_size_t(PebMask(), 3);
    EndChild();
    NtClose(Job);
}

static void TestThread(void)
{
    HANDLE Job = CreateJob();
    LARGE_INTEGER Timeout;
    KAFFINITY All;

    if (!StartChild())
        return;
    All = ProcessMask();
    CHECK(SetThreadMask(0), STATUS_INVALID_PARAMETER, All, All);
    CHECK(SetThreadMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, All, All);
    CHECK(SetThreadMask(NO_SUCH_PROCESSOR | 2), STATUS_SUCCESS, All, 2);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadMask(2), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadMask(3), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroupMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroupMask(NO_SUCH_PROCESSOR | 1), STATUS_INVALID_PARAMETER, 1, 1);

    /* A group affinity outside the process's opens all processors to the process, an empty one takes the process's */
    CHECK(SetThreadGroupMask(2), STATUS_SUCCESS, All, 2);
    CHECK(SetThreadGroupMask(1), STATUS_SUCCESS, All, 1);
    CHECK(SetThreadGroupMask(0), STATUS_SUCCESS, All, All);

    CHECK(NtAssignProcessToJobObject(Job, Child), STATUS_SUCCESS, All, All);
    CHECK(Limit(Job, AFFINITY, 1, 0), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadMask(2), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroupMask(2), STATUS_UNSUCCESSFUL, 1, 1);
    CHECK(SetThreadGroupMask(3), STATUS_UNSUCCESSFUL, 1, 1);
    CHECK(SetThreadGroupMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroupMask(0), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Job, SUBSET, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroupMask(2), STATUS_SUCCESS, All, 2);

    /* A process that has ended is not changed any more */
    NtTerminateProcess(Child, 0);
    Timeout.QuadPart = -100000000;
    ok_hex(NtWaitForSingleObject(Child, FALSE, &Timeout), STATUS_SUCCESS);
    ok_hex(SetProcessMask(1), STATUS_PROCESS_IS_TERMINATING);
    ok_hex(SetProcessMask(0), STATUS_INVALID_PARAMETER);
    ok_hex(SetThreadMask(1), STATUS_PROCESS_IS_TERMINATING);
    ok_hex(SetThreadMask(0), STATUS_INVALID_PARAMETER);
    EndChild();
    NtClose(Job);
}

#define NONE -1

/* A thread made with a group affinity, an ideal processor or both: its status, its processors and the process's after it */
static void CheckNewThread(int Line, LONG_PTR Mask, int Ideal, NTSTATUS Expected, KAFFINITY Thread, KAFFINITY Process)
{
    ULONG_PTR Buffer[(FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes) + 2 * sizeof(PS_ATTRIBUTE)) / sizeof(ULONG_PTR)];
    PPS_ATTRIBUTE_LIST List = (PPS_ATTRIBUTE_LIST)Buffer;
    GROUP_AFFINITY Affinity = { (KAFFINITY)Mask };
    PROCESSOR_NUMBER Number = { 0, (UCHAR)Ideal, 0 };
    THREAD_BASIC_INFORMATION Basic = { 0 };
    HANDLE Handle = NULL;
    ULONG Count = 0;
    NTSTATUS Status;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    if (Mask != NONE)
    {
        List->Attributes[Count].Attribute = PS_ATTRIBUTE_GROUP_AFFINITY;
        List->Attributes[Count].Size = sizeof(Affinity);
        List->Attributes[Count++].ValuePtr = &Affinity;
    }
    if (Ideal != NONE)
    {
        List->Attributes[Count].Attribute = PS_ATTRIBUTE_IDEAL_PROCESSOR;
        List->Attributes[Count].Size = sizeof(Number);
        List->Attributes[Count++].ValuePtr = &Number;
    }
    List->TotalLength = FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes) + Count * sizeof(PS_ATTRIBUTE);
    Status = NtCreateThreadEx(&Handle, THREAD_ALL_ACCESS, NULL, Child, RtlExitUserThread, NULL,
                              THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0, 0, 0, List);
    ok_(__FILE__, Line)(Status == Expected, "0x%lx, expected 0x%lx\n", Status, Expected);
    if (NT_SUCCESS(Status))
    {
        NtQueryInformationThread(Handle, ThreadBasicInformation, &Basic, sizeof(Basic), NULL);
        NtTerminateThread(Handle, 0);
        NtClose(Handle);
    }
    ok_(__FILE__, Line)(Basic.AffinityMask == Thread, "thread %Ix, expected %Ix\n", (size_t)Basic.AffinityMask,
                        (size_t)Thread);
    ok_(__FILE__, Line)(ProcessMask() == Process, "process %Ix, expected %Ix\n", (size_t)ProcessMask(),
                        (size_t)Process);
}

#define NEW_THREAD(Start, ...) do { \
    ok_hex(SetProcessMask(Start), STATUS_SUCCESS); \
    CheckNewThread(__LINE__, __VA_ARGS__); } while (0)

/* An ideal processor alone asks for the whole group, an empty affinity for what the process has */
static void TestNewThread(void)
{
    HANDLE Job = CreateJob();
    KAFFINITY All;

    if (!StartChild())
        return;
    All = ProcessMask();
    NEW_THREAD(1, 0, NONE, STATUS_SUCCESS, 1, 1);
    NEW_THREAD(1, 1, NONE, STATUS_SUCCESS, 1, 1);
    NEW_THREAD(1, 2, NONE, STATUS_SUCCESS, 2, All);
    NEW_THREAD(1, 0, 1, STATUS_SUCCESS, 1, 1);
    NEW_THREAD(1, NONE, 0, STATUS_SUCCESS, All, All);
    NEW_THREAD(1, NONE, 1, STATUS_SUCCESS, All, All);

    ok_hex(NtAssignProcessToJobObject(Job, Child), STATUS_SUCCESS);
    ok_hex(Limit(Job, SUBSET, 3, 0), STATUS_SUCCESS);
    NEW_THREAD(1, 0, NONE, STATUS_SUCCESS, 1, 1);
    NEW_THREAD(1, 2, NONE, STATUS_SUCCESS, 2, All);
    if (All != 3)
    {
        NEW_THREAD(1, 4, NONE, STATUS_UNSUCCESSFUL, 0, 1);
        NEW_THREAD(1, NONE, 1, STATUS_UNSUCCESSFUL, 0, 1);
    }
    EndChild();
    NtClose(Job);
}

/* The process stands in the inner job. The inner mask counts while it lies within the outer one. */
static void TestNested(void)
{
    HANDLE Outer = CreateJob(), Inner = CreateJob();
    KAFFINITY All;

    if (!StartChild())
        return;
    All = ProcessMask();
    CHECK(NtAssignProcessToJobObject(Outer, Child), STATUS_SUCCESS, All, All);
    CHECK(NtAssignProcessToJobObject(Inner, Child), STATUS_SUCCESS, All, All);

    CHECK(Limit(Outer, AFFINITY, 1, 0), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroupMask(2), STATUS_UNSUCCESSFUL, 1, 1);
    CHECK(Limit(Outer, AFFINITY, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Inner, AFFINITY, 2, 0), STATUS_SUCCESS, 2, 2);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 2, 2);
    CHECK(Limit(Outer, AFFINITY, 1, 0), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Outer, AFFINITY, 3, 0), STATUS_SUCCESS, 2, 2);
    CHECK(Limit(Inner, 0, 0, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Outer, AFFINITY, 1, 0), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Inner, AFFINITY, 3, 0), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Outer, 0, 0, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Inner, 0, 0, 0), STATUS_SUCCESS, 3, 3);

    /* The outer job lets its processes choose, and so does the one in it */
    CHECK(Limit(Outer, SUBSET, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Inner, AFFINITY, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);

    /* Only a limit that the call names is applied again */
    CHECK(Limit(Inner, SUBSET, 3, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Outer, 0, 0, 0), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Outer, PRIORITY, 0, PROCESS_PRIORITY_CLASS_IDLE), STATUS_SUCCESS, 1, 1);
    ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_IDLE);

    /* The lower priority class of the two counts */
    ok_hex(Limit(Inner, PRIORITY, 0, PROCESS_PRIORITY_CLASS_HIGH), STATUS_SUCCESS);
    ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_IDLE);
    ok_hex(Limit(Outer, PRIORITY, 0, PROCESS_PRIORITY_CLASS_NORMAL), STATUS_SUCCESS);
    ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_NORMAL);
    ok_hex(Limit(Inner, PRIORITY, 0, PROCESS_PRIORITY_CLASS_BELOW_NORMAL), STATUS_SUCCESS);
    ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_BELOW_NORMAL);
    EndChild();
    NtClose(Inner);
    NtClose(Outer);
}

/* A process that joins takes the limits of every job above it */
static void TestJoin(void)
{
    HANDLE Outer = CreateJob(), Inner = CreateJob();

    if (!StartChild())
        return;
    ok_hex(Limit(Outer, AFFINITY | PRIORITY, 1, PROCESS_PRIORITY_CLASS_IDLE), STATUS_SUCCESS);
    ok_hex(Limit(Inner, PRIORITY, 0, PROCESS_PRIORITY_CLASS_HIGH), STATUS_SUCCESS);
    CHECK(NtAssignProcessToJobObject(Outer, Child), STATUS_SUCCESS, 1, 1);
    ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_IDLE);
    CHECK(NtAssignProcessToJobObject(Inner, Child), STATUS_SUCCESS, 1, 1);
    ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_IDLE);
    EndChild();
    if (StartChild())
    {
        CHECK(NtAssignProcessToJobObject(Inner, Child), STATUS_SUCCESS, 1, 1);
        ok_long(ProcessClass(), PROCESS_PRIORITY_CLASS_IDLE);
        EndChild();
    }
    NtClose(Inner);
    NtClose(Outer);
}

/* The basic class leaves alone what only the extended class can set */
static void TestBasicClass(void)
{
    HANDLE Job = CreateJob();
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
    JOBOBJECT_BASIC_LIMIT_INFORMATION Basic;

    RtlZeroMemory(&Limits, sizeof(Limits));
    RtlZeroMemory(&Basic, sizeof(Basic));
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY | PRIORITY;
    Limits.BasicLimitInformation.PriorityClass = PROCESS_PRIORITY_CLASS_IDLE;
    Limits.JobMemoryLimit = 0x1000000;
    ok_hex(NtSetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)), STATUS_SUCCESS);
    Basic.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    Basic.ActiveProcessLimit = 3;
    ok_hex(NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic)), STATUS_SUCCESS);
    ok_hex(NtQueryInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits), NULL), STATUS_SUCCESS);
    ok_hex(Limits.BasicLimitInformation.LimitFlags,
           JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_ACTIVE_PROCESS);
    ok_size_t(Limits.JobMemoryLimit, 0x1000000);
    Basic.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    ok_hex(NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic)), STATUS_INVALID_PARAMETER);
    NtClose(Job);
}

/* A class above the normal ones is for whoever may raise priorities, and a refused change leaves the job alone */
static void TestPriorityPrivilege(void)
{
    HANDLE Job = CreateJob();
    JOBOBJECT_BASIC_LIMIT_INFORMATION Basic;
    BOOLEAN Enabled, Ignored, Raised;
    NTSTATUS Expected;
    ULONG Class, Set;

    for (Enabled = FALSE; Enabled <= TRUE; Enabled++)
    {
        ok_hex(RtlAdjustPrivilege(SE_INC_BASE_PRIORITY_PRIVILEGE, Enabled, FALSE, &Ignored), STATUS_SUCCESS);
        for (Class = PROCESS_PRIORITY_CLASS_IDLE; Class <= PROCESS_PRIORITY_CLASS_ABOVE_NORMAL + 1; Class++)
        {
            Raised = Class == PROCESS_PRIORITY_CLASS_HIGH || Class == PROCESS_PRIORITY_CLASS_REALTIME;
            Expected = Class > PROCESS_PRIORITY_CLASS_ABOVE_NORMAL ? STATUS_INVALID_PARAMETER :
                       Raised && !Enabled ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;

            winetest_push_context("privilege %d class %lu", Enabled, Class);
            for (Set = 0; Set < 2; Set++)
            {
                RtlZeroMemory(&Basic, sizeof(Basic));
                Basic.LimitFlags = PRIORITY;
                Basic.PriorityClass = Class;
                ok_hex(Limit(Job, 0, 0, 0), STATUS_SUCCESS);
                if (Set == 0)
                    ok_hex(Limit(Job, PRIORITY, 0, Class), Expected);
                else
                    ok_hex(NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic)), Expected);
                ok_hex(NtQueryInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
                ok_hex(Basic.LimitFlags, NT_SUCCESS(Expected) ? PRIORITY : 0);
                ok_long(Basic.PriorityClass, NT_SUCCESS(Expected) ? Class : 0);
            }
            /* The class is only looked at when its limit is asked for */
            ok_hex(Limit(Job, 0, 0, Class), STATUS_SUCCESS);
            winetest_pop_context();
        }
    }
    NtClose(Job);
}

START_TEST(JobAffinity)
{
    BOOLEAN Enabled;

    TestBasicClass();
    if (RtlAdjustPrivilege(SE_INC_BASE_PRIORITY_PRIVILEGE, TRUE, FALSE, &Enabled) != STATUS_SUCCESS)
    {
        skip("The process may not raise priorities\n");
        return;
    }
    TestPriorityPrivilege();
    if (NtCurrentTeb()->ProcessEnvironmentBlock->NumberOfProcessors < 2)
    {
        skip("One processor only\n");
        return;
    }
    TestProcess();
    TestPeb();
    TestThread();
    TestNewThread();
    TestNested();
    TestJoin();
}
