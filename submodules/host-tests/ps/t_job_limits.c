/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A job takes no limit that makes no sense or that its caller may not set, keeps nothing it was not asked for,
 *              and counts a new job time from the moment it is set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ps/psjob.c"
#include <hostrt.h>

#define BAD  STATUS_INVALID_PARAMETER
#define HELD STATUS_PRIVILEGE_NOT_HELD
#define EVERY_LIMIT (JOB_OBJECT_LIMIT_WORKINGSET | JOB_OBJECT_LIMIT_PROCESS_TIME | JOB_OBJECT_LIMIT_JOB_TIME | \
                     JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_AFFINITY | JOB_OBJECT_LIMIT_PRIORITY_CLASS | \
                     JOB_OBJECT_LIMIT_SCHEDULING_CLASS | JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_JOB_MEMORY)
#define LOWEST 0x14000
#define JOB_HANDLE ((HANDLE)(ULONG_PTR)4)

static OBJECT_TYPE ProcessType;
POBJECT_TYPE PsProcessType = &ProcessType;
const LUID SeIncreaseBasePriorityPrivilege = { SE_INC_BASE_PRIORITY_PRIVILEGE, 0 };
ULONG KiProcessorSetWords = 1, KeMaximumIncrement = 1000;
extern KPROCESSOR_MODE HostPreviousMode;
static EJOB Job;
static BOOLEAN Privileged;
static ULONG PrivilegeChecks;
static LONG References, Locked;

NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Handle == JOB_HANDLE);
    *Object = &Job;
    References++;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return --References; }
BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait) { Locked++; return TRUE; }
BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { Locked++; return TRUE; }
VOID ExReleaseResourceLite(PERESOURCE Resource) { Locked--; }
VOID NTAPI PspUpdatePebAffinity(PEPROCESS Process) { HOST_CHECK(FALSE); }
KAFFINITY NTAPI KeQueryGroupAffinity(USHORT Group) { return Group == 0 ? 0xF : 0; }

BOOLEAN NTAPI
SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Privilege.LowPart == SE_INC_BASE_PRIORITY_PRIVILEGE && Mode == ExGetPreviousMode());
    PrivilegeChecks++;
    return Privileged;
}

static void
Reset(void)
{
    memset(&Job, 0, sizeof(Job));
    InitializeListHead(&Job.ProcessListHead);
    InitializeListHead(&Job.ChildJobListHead);
    Job.SchedulingClass = PSP_JOB_SCHEDULING_CLASS_DEFAULT;
    PrivilegeChecks = 0;
}

/* One value for every limit, all of them good */
static JOBOBJECT_EXTENDED_LIMIT_INFORMATION
Good(ULONG Flags)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { { { { 0 } } } };

    Limits.BasicLimitInformation.LimitFlags = Flags;
    Limits.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart = 11;
    Limits.BasicLimitInformation.PerJobUserTimeLimit.QuadPart = 12;
    Limits.BasicLimitInformation.MinimumWorkingSetSize = LOWEST;
    Limits.BasicLimitInformation.MaximumWorkingSetSize = LOWEST + 1;
    Limits.BasicLimitInformation.ActiveProcessLimit = 13;
    Limits.BasicLimitInformation.Affinity = 5;
    Limits.BasicLimitInformation.PriorityClass = PROCESS_PRIORITY_CLASS_IDLE;
    Limits.BasicLimitInformation.SchedulingClass = 2;
    Limits.ProcessMemoryLimit = 0x3FFF;
    Limits.JobMemoryLimit = 0x5001;
    return Limits;
}

static NTSTATUS
Set(const JOBOBJECT_EXTENDED_LIMIT_INFORMATION *Limits, BOOLEAN Basic)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Copy = *Limits;
    NTSTATUS Status = NtSetInformationJobObject(JOB_HANDLE, Basic ? JobObjectBasicLimitInformation : JobObjectExtendedLimitInformation,
                                                &Copy, Basic ? sizeof(Copy.BasicLimitInformation) : sizeof(Copy));

    HOST_CHECK(References == 0 && Locked == 0);
    HOST_CHECK_MSG(memcmp(&Copy, Limits, sizeof(Copy)) == 0, "the caller's own limits are written to");
    return Status;
}

static JOBOBJECT_EXTENDED_LIMIT_INFORMATION
Get(void)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;

    memset(&Limits, 0x55, sizeof(Limits));
    HOST_CHECK(NtQueryInformationJobObject(JOB_HANDLE, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits), NULL) ==
               STATUS_SUCCESS);
    return Limits;
}

/* The job has the limits of these flags with the values of Good, and no trace of the others */
static void
CheckKept(ULONG Flags, const char *What, ULONG Case)
{
    const JOBOBJECT_EXTENDED_LIMIT_INFORMATION Kept = Get(), Given = Good(Flags);

    HOST_CHECK_MSG(Kept.BasicLimitInformation.LimitFlags == Flags, "%s %#x: flags %#x", What, (unsigned)Case,
                   (unsigned)Kept.BasicLimitInformation.LimitFlags);
#define CHECK_FIELD(Field, Flag, Without) \
    HOST_CHECK_MSG(Kept.Field == ((Flags & (Flag)) ? Given.Field : (Without)), "%s %#x: " #Field " is %#llx", What, (unsigned)Case, \
                   (unsigned long long)Kept.Field)
#define CHECK_PAGES(Field, Flag) \
    HOST_CHECK_MSG(Kept.Field == ((Flags & (Flag)) ? Given.Field & ~0xFFFULL : 0), "%s %#x: " #Field " is %#llx", What, (unsigned)Case, \
                   (unsigned long long)Kept.Field)
    CHECK_FIELD(BasicLimitInformation.PerProcessUserTimeLimit.QuadPart, JOB_OBJECT_LIMIT_PROCESS_TIME, 0);
    CHECK_FIELD(BasicLimitInformation.PerJobUserTimeLimit.QuadPart, JOB_OBJECT_LIMIT_JOB_TIME, 0);
    CHECK_FIELD(BasicLimitInformation.MinimumWorkingSetSize, JOB_OBJECT_LIMIT_WORKINGSET, 0);
    CHECK_FIELD(BasicLimitInformation.MaximumWorkingSetSize, JOB_OBJECT_LIMIT_WORKINGSET, 0);
    CHECK_FIELD(BasicLimitInformation.ActiveProcessLimit, JOB_OBJECT_LIMIT_ACTIVE_PROCESS, 0);
    CHECK_FIELD(BasicLimitInformation.Affinity, JOB_OBJECT_LIMIT_AFFINITY, 0);
    CHECK_FIELD(BasicLimitInformation.PriorityClass, JOB_OBJECT_LIMIT_PRIORITY_CLASS, 0);
    CHECK_FIELD(BasicLimitInformation.SchedulingClass, JOB_OBJECT_LIMIT_SCHEDULING_CLASS, PSP_JOB_SCHEDULING_CLASS_DEFAULT);
    CHECK_PAGES(ProcessMemoryLimit, JOB_OBJECT_LIMIT_PROCESS_MEMORY);
    CHECK_PAGES(JobMemoryLimit, JOB_OBJECT_LIMIT_JOB_MEMORY);
}

/* Every set of limits, over a job that had none and over one that had all */
static void
TestEverySet(void)
{
    ULONG Flags, Before;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;

    Privileged = TRUE;
    for (Before = 0; Before < 2; Before++)
    {
        for (Flags = 0; Flags <= EVERY_LIMIT; Flags++)
        {
            if (Flags & ~EVERY_LIMIT) continue;

            Reset();
            Limits = Good(EVERY_LIMIT);
            if (Before) HOST_CHECK(Set(&Limits, FALSE) == STATUS_SUCCESS);
            Limits.BasicLimitInformation.LimitFlags = Flags;
            HOST_CHECK(Set(&Limits, FALSE) == STATUS_SUCCESS);
            CheckKept(Flags, Before ? "after all" : "alone", Flags);

            /* The basic class says nothing about memory */
            if (Flags & (JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_JOB_MEMORY)) continue;
            Limits.BasicLimitInformation.LimitFlags = EVERY_LIMIT;
            HOST_CHECK(Set(&Limits, FALSE) == STATUS_SUCCESS);
            Limits.BasicLimitInformation.LimitFlags = Flags;
            HOST_CHECK(Set(&Limits, TRUE) == STATUS_SUCCESS);
            CheckKept(Flags | JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_JOB_MEMORY, "basic", Flags);
        }
    }
}

/* Every way a limit can be refused, in the order they are looked at. The first one of a call is the answer, and nothing changes. */
static void
TestRefusals(void)
{
    static const struct { ULONG Flag; ULONG Field; ULONGLONG Value; NTSTATUS Without, With; } Refused[] =
    {
#define BASIC(Name) FIELD_OFFSET(JOBOBJECT_EXTENDED_LIMIT_INFORMATION, BasicLimitInformation.Name)
#define MEMORY(Name) FIELD_OFFSET(JOBOBJECT_EXTENDED_LIMIT_INFORMATION, Name)
        { JOB_OBJECT_LIMIT_PRIORITY_CLASS, BASIC(PriorityClass), PROCESS_PRIORITY_CLASS_ABOVE_NORMAL + 1, BAD, BAD },
        { JOB_OBJECT_LIMIT_PRIORITY_CLASS, BASIC(PriorityClass), PROCESS_PRIORITY_CLASS_HIGH, HELD, STATUS_SUCCESS },
        { JOB_OBJECT_LIMIT_PRIORITY_CLASS, BASIC(PriorityClass), PROCESS_PRIORITY_CLASS_REALTIME, HELD, STATUS_SUCCESS },
        { JOB_OBJECT_LIMIT_SCHEDULING_CLASS, BASIC(SchedulingClass), PSP_JOB_SCHEDULING_CLASSES, BAD, BAD },
        { JOB_OBJECT_LIMIT_SCHEDULING_CLASS, BASIC(SchedulingClass), PSP_JOB_SCHEDULING_CLASS_DEFAULT + 1, HELD, STATUS_SUCCESS },
        { JOB_OBJECT_LIMIT_PROCESS_TIME, BASIC(PerProcessUserTimeLimit), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_JOB_TIME, BASIC(PerJobUserTimeLimit), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MinimumWorkingSetSize), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MinimumWorkingSetSize), LOWEST - 1, BAD, BAD },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MinimumWorkingSetSize), LOWEST + 2, BAD, BAD },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MaximumWorkingSetSize), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MaximumWorkingSetSize), LOWEST - 1, BAD, BAD },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MaximumWorkingSetSize), LOWEST, HELD, STATUS_SUCCESS },
        { JOB_OBJECT_LIMIT_WORKINGSET, BASIC(MaximumWorkingSetSize), ~0ULL, HELD, STATUS_SUCCESS },
        { JOB_OBJECT_LIMIT_PROCESS_MEMORY, MEMORY(ProcessMemoryLimit), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_PROCESS_MEMORY, MEMORY(ProcessMemoryLimit), 0xFFF, BAD, BAD },
        { JOB_OBJECT_LIMIT_JOB_MEMORY, MEMORY(JobMemoryLimit), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_JOB_MEMORY, MEMORY(JobMemoryLimit), 0xFFF, BAD, BAD },
        { JOB_OBJECT_LIMIT_AFFINITY, BASIC(Affinity), 0, BAD, BAD },
        { JOB_OBJECT_LIMIT_AFFINITY, BASIC(Affinity), 0x10, BAD, BAD },
#undef BASIC
#undef MEMORY
    };
    const JOBOBJECT_EXTENDED_LIMIT_INFORMATION All = Good(EVERY_LIMIT);
    ULONG First, Second, Has;

    for (Has = 0; Has < 2; Has++)
    {
        for (First = 0; First < RTL_NUMBER_OF(Refused); First++)
        {
            for (Second = First; Second < RTL_NUMBER_OF(Refused); Second++)
            {
                const NTSTATUS One = Has ? Refused[First].With : Refused[First].Without;
                const NTSTATUS Other = Has ? Refused[Second].With : Refused[Second].Without;
                const NTSTATUS Expected = One != STATUS_SUCCESS ? One : Other;
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = Good(Refused[First].Flag | Refused[Second].Flag);
                NTSTATUS Status;

                if (First != Second && Refused[First].Flag == Refused[Second].Flag) continue;

                Reset();
                Privileged = TRUE;
                HOST_CHECK(Set(&All, FALSE) == STATUS_SUCCESS);
                Privileged = Has;
#define PUT(Case) memcpy((PUCHAR)&Limits + Refused[Case].Field, &Refused[Case].Value, \
                         (Refused[Case].Flag & (JOB_OBJECT_LIMIT_PRIORITY_CLASS | JOB_OBJECT_LIMIT_SCHEDULING_CLASS)) ? 4 : 8)
                PUT(First);
                PUT(Second);
#undef PUT
                Status = Set(&Limits, FALSE);
                HOST_CHECK_MSG(Status == Expected, "refusals %u and %u, privilege %u: %#x, not %#x", (unsigned)First, (unsigned)Second,
                               (unsigned)Has, (unsigned)Status, (unsigned)Expected);
                if (Expected != STATUS_SUCCESS) CheckKept(EVERY_LIMIT, "refused", First << 8 | Second);

                /* What is wrong with a limit that is not asked for does not matter */
                Limits.BasicLimitInformation.LimitFlags = 0;
                PrivilegeChecks = 0;
                HOST_CHECK(Set(&Limits, FALSE) == STATUS_SUCCESS && PrivilegeChecks == 0);
                CheckKept(0, "not asked", First << 8 | Second);
            }
        }
    }

    /* A part of the processors is only taken by a job that names them, which is looked at last */
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = Good(JOB_OBJECT_LIMIT_SUBSET_AFFINITY);

        Reset();
        HOST_CHECK(Set(&Limits, FALSE) == BAD);
        Limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_WORKINGSET;
        Privileged = FALSE;
        HOST_CHECK(Set(&Limits, FALSE) == HELD);
    }
}

static void
TestPreservedTime(void)
{
    static const struct { ULONG Flags; LONGLONG Time; NTSTATUS Status; ULONG KeptFlags; LONGLONG KeptTime; } Steps[] =
    {
        { JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME, 5, STATUS_SUCCESS, 0, 0 },
        { JOB_OBJECT_LIMIT_JOB_TIME, 100, STATUS_SUCCESS, JOB_OBJECT_LIMIT_JOB_TIME, 100 },
        { JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME, 5, STATUS_SUCCESS, JOB_OBJECT_LIMIT_JOB_TIME, 100 },
        { JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME | JOB_OBJECT_LIMIT_JOB_TIME, -6, STATUS_SUCCESS, JOB_OBJECT_LIMIT_JOB_TIME, -6 },
        { JOB_OBJECT_LIMIT_JOB_TIME, 0, STATUS_INVALID_PARAMETER, JOB_OBJECT_LIMIT_JOB_TIME, -6 },
        { JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME | JOB_OBJECT_LIMIT_ACTIVE_PROCESS, 0, STATUS_SUCCESS,
          JOB_OBJECT_LIMIT_JOB_TIME | JOB_OBJECT_LIMIT_ACTIVE_PROCESS, -6 },
        { 0, 7, STATUS_SUCCESS, 0, 0 },
        { JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME, 8, STATUS_SUCCESS, 0, 0 },
    };
    ULONG Basic, i;

    for (Basic = 0; Basic < 2; Basic++)
    {
        Reset();
        for (i = 0; i < RTL_NUMBER_OF(Steps); i++)
        {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = Good(Steps[i].Flags);

            Limits.BasicLimitInformation.PerJobUserTimeLimit.QuadPart = Steps[i].Time;
            HOST_CHECK(Set(&Limits, Basic) == Steps[i].Status);
            Limits = Get();
            HOST_CHECK_MSG(Limits.BasicLimitInformation.LimitFlags == Steps[i].KeptFlags &&
                               Limits.BasicLimitInformation.PerJobUserTimeLimit.QuadPart == Steps[i].KeptTime,
                           "step %u: flags %#x, job time %lld", (unsigned)i, (unsigned)Limits.BasicLimitInformation.LimitFlags,
                           (long long)Limits.BasicLimitInformation.PerJobUserTimeLimit.QuadPart);
        }
    }
}

/* A job with a process that runs, one that has left with its account, and one that runs in a job nested in it */
static void
TestNewJobTime(void)
{
    static const struct { ULONG Flags; NTSTATUS Status; BOOLEAN IsNew; } Cases[] =
    {
        { JOB_OBJECT_LIMIT_JOB_TIME, STATUS_SUCCESS, TRUE },
        { JOB_OBJECT_LIMIT_JOB_TIME | JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME, STATUS_SUCCESS, TRUE },
        { JOB_OBJECT_LIMIT_JOB_TIME | JOB_OBJECT_LIMIT_ACTIVE_PROCESS, STATUS_SUCCESS, TRUE },
        { JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME, STATUS_SUCCESS, FALSE },
        { JOB_OBJECT_LIMIT_ACTIVE_PROCESS, STATUS_SUCCESS, FALSE },
        { 0, STATUS_SUCCESS, FALSE },
        { JOB_OBJECT_LIMIT_JOB_TIME | JOB_OBJECT_LIMIT_WORKINGSET, STATUS_INVALID_PARAMETER, FALSE },
    };
    static EPROCESS Processes[3];
    static EJOB Nested;
    ULONG Case, Basic, Had, i;

    for (i = 0; i < RTL_NUMBER_OF(Cases) * 4; i++)
    {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION Account;
        LONGLONG Limit;
        BOOLEAN IsNew;

        Case = i >> 2;
        Basic = i & 1;
        Had = (i >> 1) & 1;
        IsNew = Cases[Case].IsNew;
        Reset();
        memset(&Nested, 0, sizeof(Nested));
        InitializeListHead(&Nested.ProcessListHead);
        InitializeListHead(&Nested.ChildJobListHead);
        Nested.ParentJob = &Job;
        Nested.ThisPeriodTotalUserTime.QuadPart = 77;
        InsertTailList(&Job.ChildJobListHead, &Nested.SiblingJobLinks);
        InsertTailList(&Job.ProcessListHead, &Processes[0].JobLinks);
        InsertTailList(&Job.ProcessListHead, &Processes[1].JobLinks);
        InsertTailList(&Nested.ProcessListHead, &Processes[2].JobLinks);
        Processes[0].Pcb.UserTime = 3;
        Processes[0].Pcb.KernelTime = 40;
        Processes[1].Pcb.UserTime = 500;
        Processes[1].Pcb.KernelTime = 600;
        Processes[1].Flags2 = PSP_JOB_ACCOUNTING_FOLDED;
        Processes[2].Pcb.UserTime = 7;
        Processes[2].Pcb.KernelTime = 80;
        Job.TotalUserTime.QuadPart = Job.ThisPeriodTotalUserTime.QuadPart = 500000;
        Job.TotalKernelTime.QuadPart = Job.ThisPeriodTotalKernelTime.QuadPart = 600000;
        KeInitializeEvent(&Job.Event, NotificationEvent, TRUE);
        if (Had)
        {
            Job.LimitFlags = JOB_OBJECT_LIMIT_JOB_TIME;
            Job.PerJobUserTimeLimit.QuadPart = 123;
        }

        Limits = Good(Cases[Case].Flags);
        if (Cases[Case].Status != STATUS_SUCCESS) Limits.BasicLimitInformation.MinimumWorkingSetSize = 0;
        HOST_CHECK(Set(&Limits, Basic) == Cases[Case].Status);

        /* Good asks for 12, and 3 and 7 ticks have been used by those who still run */
        Limit = Get().BasicLimitInformation.PerJobUserTimeLimit.QuadPart;
        HOST_CHECK_MSG(Limit == (IsNew ? 10012 : (Had && (Cases[Case].Status || Cases[Case].Flags == JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME)) ? 123 : 0),
                       "case %u, had %u: job time %lld", (unsigned)Case, (unsigned)Had, (long long)Limit);
        HOST_CHECK_MSG(Job.Event.Header.SignalState == !IsNew, "case %u: event %d", (unsigned)Case, (int)Job.Event.Header.SignalState);
        HOST_CHECK(NtQueryInformationJobObject(JOB_HANDLE, JobObjectBasicAccountingInformation, &Account, sizeof(Account), NULL) ==
                   STATUS_SUCCESS);
        HOST_CHECK_MSG(Account.ThisPeriodTotalUserTime.QuadPart == (IsNew ? 10000 : 510000) &&
                           Account.ThisPeriodTotalKernelTime.QuadPart == (IsNew ? 120000 : 720000),
                       "case %u: period of %lld and %lld", (unsigned)Case, (long long)Account.ThisPeriodTotalUserTime.QuadPart,
                       (long long)Account.ThisPeriodTotalKernelTime.QuadPart);
        HOST_CHECK(Account.TotalUserTime.QuadPart == 510000 && Account.TotalKernelTime.QuadPart == 720000);
        HOST_CHECK(Nested.ThisPeriodTotalUserTime.QuadPart == 77 && Nested.PerJobUserTimeLimit.QuadPart == 0);
    }
}

int main(void)
{
    HostPreviousMode = UserMode;
    InitializeListHead(&PspJobList);
    TestEverySet();
    TestRefusals();
    TestPreservedTime();
    TestNewJobTime();
    return HOST_CHECK_DONE();
}
