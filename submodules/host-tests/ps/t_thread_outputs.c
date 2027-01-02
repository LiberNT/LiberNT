/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread is placed and its creator told about it before it runs, and one whose creation fails never reaches
 *              user mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "threadhost.h"
#include <setjmp.h>
#include <sys/mman.h>

#define JOB_HANDLE ((HANDLE)(ULONG_PTR)0x48)
#define PROCESS_PROCESSORS 0x7

static OBJECT_TYPE JobType;
static EJOB Job, ParentJob;
static PEJOB JoinedJob, JobMeanwhile;
static KAFFINITY ConfineTo, NewLimit;
static BOOLEAN Limiting, Limited;
static jmp_buf Waits;
static HANDLE Written;
static CLIENT_ID ClientId;
static PVOID TebAddress, Page;
static struct { SIZE_T TotalLength; PS_ATTRIBUTE Attributes[4]; } Wanted;
static GROUP_AFFINITY WantedAffinity;
static PROCESSOR_NUMBER WantedProcessor;
static struct { KAFFINITY Affinity; ULONG Ideal; PVOID TebAddress; HANDLE Thread; } AtStart;

/* The caller takes a page away after it was probed, and the process is confined after the attributes were checked */
static void
ChangeProcess(void)
{
    if (mprotect(Page, PAGE_SIZE, PROT_NONE) != 0)
        HostFail("mprotect");
    if (ConfineTo != 0)
        ProcessAffinity = ConfineTo;
    if (JobMeanwhile != NULL)
        First.Job = JobMeanwhile;
}

/* Whoever waits for a lock begins again once it is free */
BOOLEAN
ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Resource->ActiveCount != 0 && Limiting)
        longjmp(Waits, 1);
    HOST_CHECK(Resource->ActiveCount == 0);
    Resource->ActiveCount = 1;
    Resource->Flag |= 0x80;
    Resource->OwnerEntry.OwnerThread = (ERESOURCE_THREAD)KeGetCurrentThread();
    return TRUE;
}

VOID NTAPI PspUpdatePebAffinity(PEPROCESS Process) { HOST_CHECK(Process == &First); }

static NTSTATUS
SetJobLimit(PEJOB Object, KAFFINITY Limit)
{
    JOBOBJECT_BASIC_LIMIT_INFORMATION Limits =
    {
        .LimitFlags = Limit != 0 ? JOB_OBJECT_LIMIT_AFFINITY : JOB_OBJECT_LIMIT_ACTIVE_PROCESS,
        .Affinity = Limit
    };
    CHAR Mode = Creator.Tcb.PreviousMode;
    NTSTATUS Status;

    Creator.Tcb.PreviousMode = KernelMode;
    Handles[3] = (TEST_HANDLE){ JOB_HANDLE, Object, PsJobType, JOB_OBJECT_ALL_ACCESS, FALSE };
    Status = NtSetInformationJobObject(JOB_HANDLE, JobObjectBasicLimitInformation, &Limits, sizeof(Limits));
    Creator.Tcb.PreviousMode = Mode;
    return Status;
}

/* Another thread limits the job to some processors, as soon as it gets the locks */
static void
LimitJob(void)
{
    CHAR Mode = Creator.Tcb.PreviousMode;

    InitializeListHead(&Job.ProcessListHead);
    InsertTailList(&Job.ProcessListHead, &First.JobLinks);
    Limiting = TRUE;
    if (setjmp(Waits) == 0)
    {
        HOST_CHECK(SetJobLimit(&Job, NewLimit) == STATUS_SUCCESS);
        Limited = TRUE;
    }
    Limiting = FALSE;
    Creator.Tcb.PreviousMode = Mode;
}

static void
RememberStart(void)
{
    AtStart.Affinity = Affinity;
    AtStart.Ideal = Ideal;
    AtStart.TebAddress = TebAddress;
    AtStart.Thread = Written;
}

static NTSTATUS
Create(PHANDLE Handle, BOOLEAN Suspended, NTSTATUS Insert)
{
    ResetHost(PROCESS_CREATE_THREAD);
    memset(&AtStart, 0, sizeof(AtStart));
    if (mprotect(Page, PAGE_SIZE, PROT_READ | PROT_WRITE) != 0)
        HostFail("mprotect");
    First.Job = JoinedJob;
    InsertStatus = Insert;
    Written = TebAddress = ClientId.UniqueProcess = ClientId.UniqueThread = NULL;
    return NtCreateThreadEx(Handle, THREAD_ALL_ACCESS, NULL, USER_HANDLE, (PVOID)(ULONG_PTR)0x401000, NULL,
                            Suspended ? THREAD_CREATE_FLAGS_CREATE_SUSPENDED : 0, 0, 0, 0,
                            Wanted.TotalLength != 0 ? (PPS_ATTRIBUTE_LIST)&Wanted : NULL);
}

static void
AddAttribute(ULONG_PTR Attribute, PVOID Value, SIZE_T Size)
{
    ULONG Index = Wanted.TotalLength != 0 ? (ULONG)((Wanted.TotalLength - sizeof(SIZE_T)) / sizeof(PS_ATTRIBUTE)) : 0;

    Wanted.Attributes[Index].Attribute = Attribute;
    Wanted.Attributes[Index].Size = Size;
    Wanted.Attributes[Index].ValuePtr = Value;
    Wanted.TotalLength = sizeof(SIZE_T) + (Index + 1) * sizeof(PS_ATTRIBUTE);
}

static void
Want(PCLIENT_ID Client, PVOID *Block)
{
    memset(&Wanted, 0, sizeof(Wanted));
    if (Client != NULL)
        AddAttribute(PS_ATTRIBUTE_CLIENT_ID, Client, sizeof(*Client));
    if (Block != NULL)
        AddAttribute(PS_ATTRIBUTE_TEB_ADDRESS, Block, sizeof(*Block));
}

static void
AddIdeal(USHORT Group, UCHAR Number)
{
    memset(&WantedProcessor, 0, sizeof(WantedProcessor));
    WantedProcessor.Group = Group;
    WantedProcessor.Number = Number;
    AddAttribute(PS_ATTRIBUTE_IDEAL_PROCESSOR, &WantedProcessor, sizeof(WantedProcessor));
}

static void
WantAffinity(USHORT Group, KAFFINITY Mask)
{
    Want(&ClientId, &TebAddress);
    memset(&WantedAffinity, 0, sizeof(WantedAffinity));
    WantedAffinity.Group = Group;
    WantedAffinity.Mask = Mask;
    AddAttribute(PS_ATTRIBUTE_GROUP_AFFINITY, &WantedAffinity, sizeof(WantedAffinity));
}

static void
WantIdeal(USHORT Group, UCHAR Number)
{
    Want(&ClientId, &TebAddress);
    AddIdeal(Group, Number);
}

static void
WantBoth(KAFFINITY Mask, USHORT Group, UCHAR Number)
{
    WantAffinity(0, Mask);
    AddIdeal(Group, Number);
}

/* The process's job, in another one. Each has a limit or none. */
static void
WantJobs(KAFFINITY Limit, KAFFINITY ParentLimit)
{
    PEJOB Jobs[] = { &ParentJob, &Job };
    ULONG i;

    memset(&Job, 0, sizeof(Job));
    memset(&ParentJob, 0, sizeof(ParentJob));
    for (i = 0; i < RTL_NUMBER_OF(Jobs); i++)
    {
        InitializeListHead(&Jobs[i]->ProcessListHead);
        InitializeListHead(&Jobs[i]->ChildJobListHead);
    }
    Job.ParentJob = &ParentJob;
    InsertTailList(&ParentJob.ChildJobListHead, &Job.SiblingJobLinks);
    HOST_CHECK(SetJobLimit(&Job, Limit) == STATUS_SUCCESS);
    HOST_CHECK(SetJobLimit(&ParentJob, ParentLimit) == STATUS_SUCCESS);
}

static void
Works(const char *What, BOOLEAN Suspended, KAFFINITY Mask, ULONG Number)
{
    NTSTATUS Status = Create(&Written, Suspended, STATUS_SUCCESS);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: %#x", What, (unsigned)Status);
    HOST_CHECK(Written == THREAD_HANDLE && ThreadHandle() && LiveRegions(&First) == 1 && Made == 1);
    HOST_CHECK(MadeHandles[0][ThreadKind].Access == THREAD_ALL_ACCESS && AccessStates == 0 && ThreadNotices == 1);
    HOST_CHECK(Wanted.TotalLength == 0 || (ClientId.UniqueProcess == PROCESS_ID && ClientId.UniqueThread == THREAD_ID));
    HOST_CHECK(Wanted.TotalLength == 0 || TebAddress == &Teb);
    HOST_CHECK(Readied == 1 && Held == Suspended && UserModeEntries == !Suspended && Terminations == 0);
    HOST_CHECK(ProcessReferences == 1 && ThreadReferences == 2);
    HOST_CHECK_MSG(Teb.ReservedPad1 == 1, "%s: the thread does not free the stack made for it", What);
    HOST_CHECK_MSG(AtStart.Affinity == Mask && AtStart.Ideal == Number, "%s: readied with affinity %#zx and processor %d",
                   What, (size_t)AtStart.Affinity, (int)AtStart.Ideal);
    HOST_CHECK_MSG(AtStart.Thread == Written && AtStart.TebAddress == TebAddress,
                   "%s: readied when its creator has handle %p and block %p", What, AtStart.Thread, AtStart.TebAddress);
}

/* Attributes that make no sense are found before there is a thread; an address that fails ends the thread made for it */
static void
Fails(const char *What, PHANDLE Handle, BOOLEAN Suspended, NTSTATUS Insert, NTSTATUS Expected, BOOLEAN Thread)
{
    NTSTATUS Status = Create(Handle, Suspended, Insert);
    const char *State = Suspended ? ", suspended" : "";
    BOOLEAN Opened = Handle == Page && Wanted.Attributes[0].ValuePtr != Page;

    HOST_CHECK_MSG(Written == NULL, "%s%s: handle %p is returned", What, State, Written);
    HOST_CHECK_MSG(Status == Expected, "%s%s: %#x, not %#x", What, State, (unsigned)Status, (unsigned)Expected);
    HOST_CHECK_MSG(OpenHandles(FALSE) + OpenHandles(TRUE) == 0, "%s%s: a handle stays open", What, State);
    HOST_CHECK_MSG(HandlesMade[0][ThreadKind] == Opened, "%s%s: %u handles are made", What, State,
                   (unsigned)HandlesMade[0][ThreadKind]);
    HOST_CHECK(AccessStates == 0);
    HOST_CHECK_MSG(UserModeEntries == 0, "%s%s: the thread runs in user mode", What, State);
    HOST_CHECK_MSG(Made == Thread && Readied == Thread && Held == 0 && Terminations == Thread,
                   "%s%s: made %u, readied %u, held %u, ended %u", What, State, (unsigned)Made, (unsigned)Readied,
                   (unsigned)Held, (unsigned)Terminations);
    HOST_CHECK_MSG(LiveRegions(&First) == 0, "%s%s: the user stack stays", What, State);
    HOST_CHECK_MSG(!Thread || Teb.ReservedPad1 == 0, "%s%s: the thread frees the stack too", What, State);
    HOST_CHECK_MSG(ProcessReferences == Thread && ThreadReferences == Thread, "%s%s: %d process and %d thread references", What,
                   State, (int)ProcessReferences, (int)ThreadReferences);
}

static void
CheckPlaces(BOOLEAN Suspended)
{
    WantAffinity(0, 0x6);
    Works("affinity", Suspended, 0x6, NO_PROCESSOR);
    WantAffinity(0, 0);
    Works("empty affinity", Suspended, PROCESS_PROCESSORS, NO_PROCESSOR);
    WantAffinity(0, 0x9);
    Works("affinity outside the process", Suspended, 0x9, NO_PROCESSOR);
    WantIdeal(0, 2);
    Works("ideal processor", Suspended, ALL_PROCESSORS, 2);
    WantIdeal(0, 3);
    Works("ideal processor outside the process", Suspended, ALL_PROCESSORS, 3);
    WantBoth(0x3, 0, 1);
    Works("both", Suspended, 0x3, 1);
    WantBoth(0, 0, 3);
    Works("empty affinity, ideal processor", Suspended, PROCESS_PROCESSORS, 3);
    WantAffinity(0, 0x6);
    ConfineTo = 0x1;
    Works("affinity, process confined meanwhile", Suspended, 0x6, NO_PROCESSOR);
    ConfineTo = 0;

    WantAffinity(1, 0x1);
    Fails("affinity, no such group", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantAffinity(1, 0);
    Fails("empty affinity, no such group", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantAffinity(0, (KAFFINITY)1 << PROCESSORS);
    Fails("absent processor", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantAffinity(0, ((KAFFINITY)1 << PROCESSORS) | 1);
    Fails("present and absent processor", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantAffinity(0, 0x1);
    WantedAffinity.Reserved[2] = 1;
    Fails("reserved field", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantIdeal(0, PROCESSORS);
    Fails("no such ideal processor", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantIdeal(1, 0);
    Fails("ideal processor, no such group", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER, FALSE);
    WantBoth(0x3, 0, 2);
    Fails("ideal processor behind the affinity", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER_MIX, FALSE);
    WantBoth(0x6, 0, 0);
    Fails("ideal processor before the affinity", &Written, Suspended, STATUS_SUCCESS, STATUS_INVALID_PARAMETER_MIX, FALSE);
}

static void
CheckJobPlaces(const char *What, KAFFINITY Limit, KAFFINITY ParentLimit, BOOLEAN Suspended)
{
    /* The inner limit counts while it lies within the outer one */
    KAFFINITY Outer = ParentLimit != 0 ? ParentLimit : ALL_PROCESSORS;
    KAFFINITY Allowed = Limit != 0 && (Limit & ~Outer) == 0 ? Limit : Outer;
    KAFFINITY Mask;
    UCHAR Number;

    WantJobs(Limit, ParentLimit);
    JoinedJob = &Job;
    Want(&ClientId, &TebAddress);
    Works(What, Suspended, PROCESS_PROCESSORS, NO_PROCESSOR);
    for (Mask = 0; Mask <= ALL_PROCESSORS; Mask++)
    {
        WantAffinity(0, Mask);
        if ((Mask & ~Allowed) == 0)
            Works(What, Suspended, Mask != 0 ? Mask : PROCESS_PROCESSORS, NO_PROCESSOR);
        else
            Fails(What, &Written, Suspended, STATUS_SUCCESS, STATUS_UNSUCCESSFUL, FALSE);
    }
    for (Number = 0; Number < PROCESSORS; Number++)
    {
        WantIdeal(0, Number);
        if (Allowed == ALL_PROCESSORS)
            Works(What, Suspended, ALL_PROCESSORS, Number);
        else
            Fails(What, &Written, Suspended, STATUS_SUCCESS, STATUS_UNSUCCESSFUL, FALSE);
        WantBoth(0, 0, Number);
        Works(What, Suspended, PROCESS_PROCESSORS, Number);
    }
    JoinedJob = NULL;
    HOST_CHECK_MSG(Job.JobLock.ActiveCount == 0 && ParentJob.JobLock.ActiveCount == 0 && PspJobListLock.ActiveCount == 0,
                   "%s: a job lock is still held", What);
}

/* A job that the process joins while its thread is made keeps the thread where the job wants it */
static void
CheckJobMeanwhile(BOOLEAN Suspended)
{
    WantJobs(0x1, 0);
    JobMeanwhile = &Job;
    ConfineTo = 0x1;
    WantAffinity(0, 0x6);
    Works("affinity outside a job joined meanwhile", Suspended, 0x1, NO_PROCESSOR);
    WantAffinity(0, 0x1);
    Works("affinity inside a job joined meanwhile", Suspended, 0x1, NO_PROCESSOR);
    JobMeanwhile = NULL;
    ConfineTo = 0;
}

/* A limit that is set while a thread is being placed holds for that thread too */
static void
CheckLimitMeanwhile(BOOLEAN Suspended)
{
    KAFFINITY Mask;

    AtPlace = LimitJob;
    JoinedJob = &Job;
    for (Mask = 1; Mask <= ALL_PROCESSORS; Mask++)
    {
        WantJobs(0, 0);
        NewLimit = 0x1;
        Limited = FALSE;
        WantAffinity(0, Mask);
        HOST_CHECK(Create(&Written, Suspended, STATUS_SUCCESS) == STATUS_SUCCESS && Readied == 1);
        if (!Limited)
            LimitJob();
        HOST_CHECK(Limited && Job.Affinity.Bitmap[0] == NewLimit);
        HOST_CHECK_MSG((Affinity & ~NewLimit) == 0, "limited to %#zx while its thread is placed: the thread runs on %#zx",
                       (size_t)NewLimit, (size_t)Affinity);
        HOST_CHECK(Job.JobLock.ActiveCount == 0 && PspJobListLock.ActiveCount == 0);
    }
    JoinedJob = NULL;
    AtPlace = NULL;
}

/* The handle has the access and the attributes its creator asked for */
static void
CheckHandle(ACCESS_MASK Access, ULONG HandleAttributes, NTSTATUS Open, NTSTATUS Expected)
{
    OBJECT_ATTRIBUTES Attributes;
    BOOLEAN Kernel = (HandleAttributes & OBJ_KERNEL_HANDLE) != 0;
    BOOLEAN Works = NT_SUCCESS(Expected);
    HANDLE Handle = NULL;
    NTSTATUS Status;

    ResetHost(PROCESS_CREATE_THREAD);
    Meanwhile = NULL;
    OpenStatus = Open;
    InitializeObjectAttributes(&Attributes, NULL, HandleAttributes, NULL, NULL);
    Status = NtCreateThreadEx(&Handle, Access, &Attributes, USER_HANDLE, (PVOID)(ULONG_PTR)0x401000, NULL, 0, 0, 0, 0, NULL);
    HOST_CHECK_MSG(Status == Expected && Handle == MadeHandles[Kernel][ThreadKind].Value && (Handle != NULL) == Works,
                   "access %#x, attributes %#x: %#x, handle %p", (unsigned)Access, (unsigned)HandleAttributes,
                   (unsigned)Status, Handle);
    HOST_CHECK(!Works || MadeHandles[Kernel][ThreadKind].Access == Access);
    HOST_CHECK(OpenHandles(FALSE) + OpenHandles(TRUE) == Works && AccessStates == 0 && Readied == 1);
    HOST_CHECK(UserModeEntries == Works && Terminations == !Works && LiveRegions(&First) == Works);
    HOST_CHECK(ProcessReferences == 1 && ThreadReferences == 1 + Works);
    Meanwhile = ChangeProcess;
}

static void
CheckListLength(void)
{
    static const struct { SIZE_T Length; NTSTATUS Expected; } Cases[] =
    {
        { 0, STATUS_INVALID_PARAMETER },
        { sizeof(SIZE_T) - 1, STATUS_INVALID_PARAMETER },
        { sizeof(SIZE_T), STATUS_INVALID_PARAMETER },
        { sizeof(SIZE_T) + sizeof(PS_ATTRIBUTE) - 1, STATUS_INVALID_PARAMETER },
        { sizeof(SIZE_T) + sizeof(PS_ATTRIBUTE), STATUS_SUCCESS },
        { sizeof(SIZE_T) + (SIZE_T)(PSP_MAX_ATTRIBUTES + 1) * sizeof(PS_ATTRIBUTE), STATUS_INVALID_PARAMETER },
    };
    static PS_ATTRIBUTE_LIST List;
    PSP_CREATE_ATTRIBUTES Attributes;
    NTSTATUS Status;
    ULONG i;

    List.Attributes[0].Attribute = PS_ATTRIBUTE_PREFERRED_NODE;
    Status = PspCaptureAttributes(NULL, KernelMode, &Attributes);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "no list: %#x", (unsigned)Status);
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        List.TotalLength = Cases[i].Length;
        Status = PspCaptureAttributes(&List, KernelMode, &Attributes);
        HOST_CHECK_MSG(Status == Cases[i].Expected, "list of %zu bytes: %#x", (size_t)Cases[i].Length, (unsigned)Status);
    }
}

int
main(void)
{
    ULONG Suspended, Mode;

    Page = mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Page == MAP_FAILED)
        HostFail("mmap");
    PsJobType = &JobType;
    Meanwhile = ChangeProcess;
    AtReady = RememberStart;
    PspThreadNotifyRoutineCount = 1;

    for (Suspended = 0; Suspended < 2; Suspended++)
    {
        for (Mode = KernelMode; Mode <= UserMode; Mode++)
        {
            Creator.Tcb.PreviousMode = (CHAR)Mode;
            Want(NULL, NULL);
            Works("no attributes", (BOOLEAN)Suspended, PROCESS_PROCESSORS, NO_PROCESSOR);
            Want(&ClientId, &TebAddress);
            Works("client ID and block", (BOOLEAN)Suspended, PROCESS_PROCESSORS, NO_PROCESSOR);
            CheckPlaces((BOOLEAN)Suspended);
            CheckJobPlaces("job without a limit", 0, 0, (BOOLEAN)Suspended);
            CheckJobPlaces("job", 0x3, 0, (BOOLEAN)Suspended);
            CheckJobPlaces("job in a limited job", 0, 0x5, (BOOLEAN)Suspended);
            CheckJobPlaces("two limited jobs", 0x1, 0x3, (BOOLEAN)Suspended);
            CheckJobPlaces("two jobs with limits that overlap", 0x3, 0x6, (BOOLEAN)Suspended);
            CheckJobPlaces("two jobs with nothing in common", 0x3, 0xC, (BOOLEAN)Suspended);
            CheckJobMeanwhile((BOOLEAN)Suspended);
            CheckLimitMeanwhile((BOOLEAN)Suspended);
            Want(&ClientId, &TebAddress);
            Fails("insertion", &Written, (BOOLEAN)Suspended, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED, TRUE);
            CheckHandle(THREAD_QUERY_INFORMATION, 0, STATUS_SUCCESS, STATUS_SUCCESS);
            CheckHandle(THREAD_ALL_ACCESS, OBJ_INHERIT, STATUS_SUCCESS, STATUS_SUCCESS);
            CheckHandle(THREAD_ALL_ACCESS, 0, STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES);
            CheckHandle(0, 0, STATUS_SUCCESS, Mode == KernelMode ? STATUS_SUCCESS : STATUS_ACCESS_DENIED);
        }
        Creator.Tcb.PreviousMode = KernelMode;
        CheckHandle(THREAD_ALL_ACCESS, OBJ_KERNEL_HANDLE, STATUS_SUCCESS, STATUS_SUCCESS);
        Creator.Tcb.PreviousMode = UserMode;

        Want(Page, NULL);
        Fails("client ID", &Written, (BOOLEAN)Suspended, STATUS_SUCCESS, STATUS_ACCESS_VIOLATION, TRUE);
        Want(&ClientId, Page);
        Fails("block address", &Written, (BOOLEAN)Suspended, STATUS_SUCCESS, STATUS_ACCESS_VIOLATION, TRUE);
        Want(&ClientId, &TebAddress);
        Fails("handle", Page, (BOOLEAN)Suspended, STATUS_SUCCESS, STATUS_ACCESS_VIOLATION, TRUE);
        Want(Page, Page);
        Fails("all three", Page, (BOOLEAN)Suspended, STATUS_SUCCESS, STATUS_ACCESS_VIOLATION, TRUE);
    }
    CheckListLength();
    return HOST_CHECK_DONE();
}
