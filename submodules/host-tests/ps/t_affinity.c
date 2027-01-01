/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The processors of a process, of its threads and of the jobs around it agree, also while two callers change them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

/* Going to the process for its PEB is watched here, the kernel's own way needs a scheduler */
static VOID NTAPI AttachToChild(PKPROCESS Process, PKAPC_STATE ApcState);
static VOID NTAPI DetachFromChild(PKAPC_STATE ApcState);
#define KeStackAttachProcess   AttachToChild
#define KeUnstackDetachProcess DetachFromChild
#include "ntos/ps/psaffinity.c"
#undef KeStackAttachProcess
#undef KeUnstackDetachProcess
#include "ntos/ps/psjob.c"
#include "ntos/ps/psinfoprocess.c"
#include "ntos/ps/psinfoprocessset.c"
#include "ntos/ps/psinfothreadset.c"
#include "ntos/ke/procctrl.c"
#include "ntos/ke/thrdctrl.c"
#include <hostrt.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>

#define ALL        ((KAFFINITY)0xF)
#define NO_SUCH_PROCESSOR ((KAFFINITY)1 << 63)
#define AFFINITY   JOB_OBJECT_LIMIT_AFFINITY
#define SUBSET     (JOB_OBJECT_LIMIT_AFFINITY | JOB_OBJECT_LIMIT_SUBSET_AFFINITY)
#define PRIORITY   JOB_OBJECT_LIMIT_PRIORITY_CLASS
#define SCHEDULING JOB_OBJECT_LIMIT_SCHEDULING_CLASS
#define PROCESS_HANDLE ((HANDLE)(ULONG_PTR)4)
#define THREAD_HANDLE  ((HANDLE)(ULONG_PTR)8)
#define JOBS       4
#define ROUNDS     4000

static OBJECT_TYPE ProcessType, ThreadType, JobType;
POBJECT_TYPE PsProcessType = &ProcessType, PsThreadType = &ThreadType;
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS, 0, { ALL } };
const LUID SeIncreaseBasePriorityPrivilege = { SE_INC_BASE_PRIORITY_PRIVILEGE, 0 };
ULONG KiProcessorSetWords = 1, KiMaximumGroupSize = 64, KeProcessorCount = 4;

static union { EPROCESS Process; UCHAR Bytes[sizeof(EPROCESS) + KI_PROCESS_AFFINITY_EXTENSION]; } ChildStorage;
#define Child (&ChildStorage.Process)
static union { ETHREAD Thread; UCHAR Bytes[sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION]; } ThreadStorage;
#define ChildThread (&ThreadStorage.Thread)
static EJOB Jobs[JOBS];
static ULONG JobCount;
/* Every job the process is in is held once, by the process or by the job nested in it */
static LONG References, Joined;
static PEB ChildPeb;
static PEB32 ChildPeb32;
static EWOW64PROCESS ChildWow64 = { .Peb = (struct _PEB32 *)&ChildPeb32 };
/* What the program was told last, and whether its process is being deleted */
static KAFFINITY Told;
static BOOLEAN Deleting;

/* THE REST OF THE KERNEL *****************************************************/

/* The job locks, of which several callers can hold one for reading */
static pthread_mutex_t Locks = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Released = PTHREAD_COND_INITIALIZER;

static __thread LONG Held;

static BOOLEAN IsMine(PERESOURCE Resource)
{
    return (Resource->Flag & 0x80) != 0 && Resource->OwnerEntry.OwnerThread == (ERESOURCE_THREAD)KeGetCurrentThread();
}

BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    pthread_mutex_lock(&Locks);
    while (Resource->ActiveCount != 0 && !IsMine(Resource))
        pthread_cond_wait(&Released, &Locks);
    Resource->ActiveCount++;
    Resource->Flag |= 0x80;
    Resource->OwnerEntry.OwnerThread = (ERESOURCE_THREAD)KeGetCurrentThread();
    Held++;
    pthread_mutex_unlock(&Locks);
    return TRUE;
}

BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    pthread_mutex_lock(&Locks);
    while ((Resource->Flag & 0x80) != 0 && !IsMine(Resource))
        pthread_cond_wait(&Released, &Locks);
    Resource->ActiveCount++;
    Held++;
    pthread_mutex_unlock(&Locks);
    return TRUE;
}

VOID ExReleaseResourceLite(PERESOURCE Resource)
{
    pthread_mutex_lock(&Locks);
    if (Resource->ActiveCount <= 0)
        HostFail("a lock is released that is not held");
    Held--;
    if (--Resource->ActiveCount == 0)
        Resource->Flag &= ~0x80;
    pthread_cond_broadcast(&Released);
    pthread_mutex_unlock(&Locks);
}

ULONG ExIsResourceAcquiredSharedLite(PERESOURCE Resource)
{
    ULONG Count;

    pthread_mutex_lock(&Locks);
    Count = Resource->ActiveCount;
    pthread_mutex_unlock(&Locks);
    return Count;
}

/* The process lock. Whoever waits for it says so. */
static LONG Queued;

VOID KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        HostFail("a spin lock is taken at IRQL %u", (unsigned)KeGetCurrentIrql());
    if (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE) == 0)
        return;
    __atomic_store_n(&Queued, 1, __ATOMIC_SEQ_CST);
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE) != 0)
        sched_yield();
}

VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock)
{
    if (__atomic_exchange_n(SpinLock, 0, __ATOMIC_RELEASE) == 0)
        HostFail("a spin lock is released that is not held");
}

BOOLEAN FASTCALL
ExfAcquireRundownProtection(PEX_RUNDOWN_REF Reference)
{
    ULONG_PTR Count = __atomic_load_n(&Reference->Count, __ATOMIC_SEQ_CST);

    while ((Count & EX_RUNDOWN_ACTIVE) == 0)
    {
        if (__atomic_compare_exchange_n(&Reference->Count, &Count, Count + EX_RUNDOWN_COUNT_INC, FALSE, __ATOMIC_SEQ_CST,
                                        __ATOMIC_SEQ_CST))
            return TRUE;
    }
    return FALSE;
}

VOID FASTCALL
ExfReleaseRundownProtection(PEX_RUNDOWN_REF Reference)
{
    __atomic_sub_fetch(&Reference->Count, EX_RUNDOWN_COUNT_INC, __ATOMIC_SEQ_CST);
}

NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    ULONG Job = (ULONG)(ULONG_PTR)Handle / 0x100 - 1;

    if (Handle == PROCESS_HANDLE)
        *Object = Child;
    else if (Handle == THREAD_HANDLE)
        *Object = ChildThread;
    else
        *Object = &Jobs[Job];
    if (Type != (Handle == PROCESS_HANDLE ? PsProcessType : Handle == THREAD_HANDLE ? PsThreadType : PsJobType))
        return STATUS_OBJECT_TYPE_MISMATCH;
    __atomic_add_fetch(&References, 1, __ATOMIC_SEQ_CST);
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { return __atomic_add_fetch(&References, 1, __ATOMIC_SEQ_CST); }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return __atomic_sub_fetch(&References, 1, __ATOMIC_SEQ_CST); }

BOOLEAN ObReferenceObjectSafe(PVOID Object)
{
    HOST_CHECK(Object == Child);
    if (!Deleting)
        ObfReferenceObject(Object);
    return !Deleting;
}

/* The PEB can be paged out, and nobody who waits for a page may hold a lock of a job */
static __thread PKPROCESS Attached;

static VOID NTAPI
AttachToChild(PKPROCESS Process, PKAPC_STATE ApcState)
{
    if (Held != 0 || Attached != NULL || Process != &Child->Pcb || (Child->RundownProtect.Count & EX_RUNDOWN_ACTIVE) != 0)
        HostFail("a process is attached to with %d locks", (int)Held);
    Attached = Process;
}

static VOID NTAPI
DetachFromChild(PKAPC_STATE ApcState)
{
    if (Attached != &Child->Pcb)
        HostFail("a process is left that was not attached to");
    Attached = NULL;
}

struct _PEB32 *NTAPI PsGetProcessPeb32(PEPROCESS Process) { return Process->WoW64Process != NULL ? Process->WoW64Process->Peb : NULL; }

NTSTATUS NTAPI
ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE Mode,
               PVOID Context, ULONG Size, ULONG Paged, ULONG NonPaged, PVOID *Object)
{
    HOST_CHECK(Type == PsJobType && Size == sizeof(EJOB) && JobCount < JOBS);
    *Object = &Jobs[JobCount++];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObInsertObject(PVOID Object, PACCESS_STATE State, ACCESS_MASK Access, ULONG Bias, PVOID *NewObject, PHANDLE Handle)
{
    *Handle = (HANDLE)(ULONG_PTR)(0x100 * ((PEJOB)Object - Jobs + 1));
    return STATUS_SUCCESS;
}

ULONG NTAPI MmGetSessionId(PEPROCESS Process) { return 1; }
SIZE_T NTAPI MmQueryProcessCommitCharge(PEPROCESS Process) { return 1; }
PVOID NTAPI PsGetProcessWin32Process(PEPROCESS Process) { return NULL; }
static BOOLEAN Unprivileged;

BOOLEAN NTAPI
SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Privilege.LowPart == SE_INC_BASE_PRIORITY_PRIVILEGE);
    return !Unprivileged;
}

NTSTATUS NTAPI
PspSetProcessPriorityClass(PEPROCESS Process, UCHAR PriorityClass)
{
    HOST_CHECK(Process == Child);
    Process->PriorityClass = PriorityClass;
    return STATUS_SUCCESS;
}

/* Every group has the same processors, and a word of its own in a set */
USHORT NTAPI KeQueryActiveGroupCount(VOID) { return (USHORT)KiProcessorSetWords; }
USHORT NTAPI KeQueryMaximumGroupCount(VOID) { return (USHORT)KiProcessorSetWords; }
KAFFINITY NTAPI KeQueryGroupAffinity(USHORT Group) { return Group < KiProcessorSetWords ? ALL : 0; }

KAFFINITY NTAPI
KiQueryGroupOfProcessorSet(const volatile KAFFINITY *Set, USHORT Group)
{
    return Group < KiProcessorSetWords ? Set[Group] : 0;
}

VOID NTAPI
KiAssignGroupOfProcessorSet(KAFFINITY *Set, USHORT Group, KAFFINITY Mask)
{
    if (Group >= KiProcessorSetWords)
        HostFail("group %u", Group);
    Set[Group] = Mask;
}

VOID FASTCALL
KiSetAffinityThread(PKTHREAD Thread, const KAFFINITY *Affinity)
{
    if (Thread != &ChildThread->Tcb || Thread->ThreadLock == 0 || KiIsProcessorSetEmpty(Affinity))
        HostFail("a thread is placed on %#zx, its lock is %#zx", (size_t)Affinity[0], (size_t)Thread->ThreadLock);
    KiCopyProcessorSet(KiThreadAffinity(Thread), Affinity);
}

VOID FASTCALL KiExitDispatcher(KIRQL OldIrql) { HostIrql = OldIrql; }

/* The kernel looks at the count before it exchanges it, and two callers may write the PEB at once */
const char *__tsan_default_suppressions(void) { return "race:_ExAcquireRundownProtection\nrace:_ExReleaseRundownProtection\nrace:PspUpdatePebAffinity\n"; }
/* A guarded block leaves the handler of a fault with a jump, and the sanitizer takes all that follows for a part of the handler */
const char *__tsan_default_options(void) { return "report_signal_unsafe=0"; }

/* THE CALLS ******************************************************************/

static void
Reset(void)
{
    ULONG_PTR Tables[2] = { 0 };
    PKTHREAD Thread = &ChildThread->Tcb;

    memset(&ChildStorage, 0, sizeof(ChildStorage));
    memset(Jobs, 0, sizeof(Jobs));
    memset(&ThreadStorage, 0, sizeof(ThreadStorage));
    JobCount = 0;
    References = Joined = 0;
    InitializeListHead(&PspJobList);
    InitializeListHead(&KiProcessListHead);
    KiAttachProcessAffinity(&Child->Pcb, (PVOID)(Child + 1));
    KeInitializeProcess(&Child->Pcb, 8, KeActiveProcessors.Bitmap, Tables, FALSE);
    Child->PriorityClass = PROCESS_PRIORITY_CLASS_NORMAL;

    Thread->Header.Type = ThreadObject;
    Thread->State = Waiting;
    Thread->Process = Thread->ApcState.Process = &Child->Pcb;
    KiAttachThreadAffinity(Thread, (PVOID)(ChildThread + 1));
    KiCopyProcessorSet(KiThreadAffinity(Thread), KeActiveProcessors.Bitmap);
    KiCopyProcessorSet(KiThreadUserAffinity(Thread), KeActiveProcessors.Bitmap);
    InsertTailList(&Child->Pcb.ThreadListHead, &Thread->ThreadListEntry);

    memset(&ChildPeb, 0, sizeof(ChildPeb));
    memset(&ChildPeb32, 0, sizeof(ChildPeb32));
    Child->Peb = &ChildPeb;
    Child->WoW64Process = &ChildWow64;
    PspUpdatePebAffinity(Child);
    Told = ALL;
}

static HANDLE
CreateJob(void)
{
    HANDLE Job = NULL;

    HOST_CHECK(NtCreateJobObject(&Job, JOB_OBJECT_ALL_ACCESS, NULL) == STATUS_SUCCESS);
    return Job;
}

static NTSTATUS
LimitAll(HANDLE Job, ULONG Flags, KAFFINITY Affinity, ULONG PriorityClass, ULONG SchedulingClass)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { 0 };

    Limits.BasicLimitInformation.LimitFlags = Flags;
    Limits.BasicLimitInformation.Affinity = Affinity;
    Limits.BasicLimitInformation.PriorityClass = PriorityClass;
    Limits.BasicLimitInformation.SchedulingClass = SchedulingClass;
    return NtSetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits));
}

static NTSTATUS Limit(HANDLE Job, ULONG Flags, KAFFINITY Affinity) { return LimitAll(Job, Flags, Affinity, 0, 0); }

static NTSTATUS
Assign(HANDLE Job)
{
    NTSTATUS Status = NtAssignProcessToJobObject(Job, PROCESS_HANDLE);

    Joined += NT_SUCCESS(Status);
    return Status;
}

static NTSTATUS
SetProcessMask(KAFFINITY Mask)
{
    return NtSetInformationProcess(PROCESS_HANDLE, ProcessAffinityMask, &Mask, sizeof(Mask));
}

static NTSTATUS
SetProcessGroupMask(KAFFINITY Mask)
{
    GROUP_AFFINITY Affinity = { Mask };

    return NtSetInformationProcess(PROCESS_HANDLE, ProcessAffinityMask, &Affinity, sizeof(Affinity));
}

static NTSTATUS
SetThreadMask(KAFFINITY Mask)
{
    return NtSetInformationThread(THREAD_HANDLE, ThreadAffinityMask, &Mask, sizeof(Mask));
}

static NTSTATUS
SetThreadGroupMask(KAFFINITY Mask)
{
    GROUP_AFFINITY Affinity = { Mask };

    return NtSetInformationThread(THREAD_HANDLE, ThreadGroupInformation, &Affinity, sizeof(Affinity));
}

static KAFFINITY ProcessMask(void) { return KiProcessAffinity(&Child->Pcb)[0]; }
static KAFFINITY ThreadMask(void) { return KiThreadAffinity(&ChildThread->Tcb)[0]; }

/* The status of a change, and the processors the process and its thread have after it */
static void
Check(int Line, const char *Change, NTSTATUS Status, NTSTATUS Expected, KAFFINITY Process, KAFFINITY Thread)
{
    /* The process learns of every change but the one a thread makes that goes to other processors */
    if (NT_SUCCESS(Status) && strncmp(Change, "SetThread", 9) != 0)
        Told = Process;
    HOST_CHECK_MSG(ChildPeb.ActiveProcessAffinityMask == Told && ChildPeb32.ActiveProcessAffinityMask == Told,
                   "line %d: the PEB has %#zx, the 32-bit one %#x, not %#zx", Line, (size_t)ChildPeb.ActiveProcessAffinityMask,
                   (unsigned)ChildPeb32.ActiveProcessAffinityMask, (size_t)Told);
    HOST_CHECK_MSG(Status == Expected, "line %d: %#x, not %#x", Line, (unsigned)Status, (unsigned)Expected);
    HOST_CHECK_MSG(ProcessMask() == Process && ThreadMask() == Thread, "line %d: process %#zx, thread %#zx, not %#zx and %#zx",
                   Line, (size_t)ProcessMask(), (size_t)ThreadMask(), (size_t)Process, (size_t)Thread);
    HOST_CHECK_MSG(References == Joined && PspJobListLock.ActiveCount == 0 && Child->Pcb.ProcessLock == 0 &&
                   ChildThread->Tcb.ThreadLock == 0 && KeGetCurrentIrql() == PASSIVE_LEVEL,
                   "line %d: a lock or a reference stays", Line);
}
#define CHECK(Change, Status, Process, Thread) Check(__LINE__, #Change, Change, Status, Process, Thread)

/* The job decides alone unless it lets its processes take a part */
static void
CheckProcess(void)
{
    HANDLE Job;

    Reset();
    Job = CreateJob();
    CHECK(SetProcessMask(0), STATUS_INVALID_PARAMETER, ALL, ALL);
    CHECK(SetProcessMask(NO_SUCH_PROCESSOR | 1), STATUS_INVALID_PARAMETER, ALL, ALL);
    CHECK(Assign(Job), STATUS_SUCCESS, ALL, ALL);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 2, 2);
    CHECK(SetProcessMask(ALL), STATUS_SUCCESS, ALL, ALL);

    CHECK(Limit(Job, AFFINITY, 1), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(3), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessGroupMask(2), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(0), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetProcessMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, 1, 1);

    CHECK(Limit(Job, JOB_OBJECT_LIMIT_SUBSET_AFFINITY, 3), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(Limit(Job, SUBSET, 3), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 2, 2);
    CHECK(SetProcessMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, 2, 2);
    CHECK(Limit(Job, SUBSET, 3), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Job, SUBSET, 1), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(3), STATUS_SUCCESS, 1, 1);

    /* The process keeps what it has when the limit goes */
    CHECK(Limit(Job, 0, 0), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(ALL), STATUS_SUCCESS, ALL, ALL);
}

static void
CheckThread(void)
{
    HANDLE Job;

    Reset();
    Job = CreateJob();
    CHECK(SetThreadMask(0), STATUS_INVALID_PARAMETER, ALL, ALL);
    CHECK(SetThreadMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, ALL, ALL);
    CHECK(SetThreadMask(NO_SUCH_PROCESSOR | 2), STATUS_SUCCESS, ALL, 2);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadMask(2), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadMask(3), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroupMask(NO_SUCH_PROCESSOR), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroupMask(NO_SUCH_PROCESSOR | 1), STATUS_INVALID_PARAMETER, 1, 1);

    /* A group affinity outside the process's opens all processors to the process, an empty one takes the process's */
    CHECK(SetThreadGroupMask(2), STATUS_SUCCESS, ALL, 2);
    CHECK(SetThreadGroupMask(1), STATUS_SUCCESS, ALL, 1);
    CHECK(SetThreadGroupMask(0), STATUS_SUCCESS, ALL, ALL);

    CHECK(Assign(Job), STATUS_SUCCESS, ALL, ALL);
    CHECK(Limit(Job, AFFINITY, 1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadMask(2), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroupMask(2), STATUS_UNSUCCESSFUL, 1, 1);
    CHECK(SetThreadGroupMask(3), STATUS_UNSUCCESSFUL, 1, 1);
    CHECK(SetThreadGroupMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroupMask(0), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Job, SUBSET, 3), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroupMask(2), STATUS_SUCCESS, ALL, 2);

    /* A process that has ended is not changed any more */
    Child->RundownProtect.Count = EX_RUNDOWN_ACTIVE;
    CHECK(SetProcessMask(1), STATUS_PROCESS_IS_TERMINATING, ALL, 2);
    CHECK(SetProcessMask(0), STATUS_INVALID_PARAMETER, ALL, 2);
    CHECK(SetThreadMask(1), STATUS_PROCESS_IS_TERMINATING, ALL, 2);
    CHECK(SetThreadMask(0), STATUS_INVALID_PARAMETER, ALL, 2);
}

static NTSTATUS
SetThreadGroup(USHORT Group, KAFFINITY Mask)
{
    GROUP_AFFINITY Affinity = { Mask, Group };

    return NtSetInformationThread(THREAD_HANDLE, ThreadGroupInformation, &Affinity, sizeof(Affinity));
}

/* A thread that goes to another group takes its process along. The masks of the first group are checked as everywhere. */
static void
CheckGroups(void)
{
    const KAFFINITY *Process, *Thread;
    HANDLE Job;

    KiProcessorSetWords = 2;
    KeActiveProcessors.Bitmap[1] = ALL;
    Reset();
    KiProcessAffinity(&Child->Pcb)[1] = KiThreadAffinity(&ChildThread->Tcb)[1] = 0;
    KiSetProcessPrimaryGroup(&Child->Pcb, 0);
    Process = KiProcessAffinity(&Child->Pcb);
    Thread = KiThreadAffinity(&ChildThread->Tcb);
    Job = CreateJob();
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroup(2, 1), STATUS_INVALID_PARAMETER, 1, 1);
    CHECK(SetThreadGroup(1, ALL + 1), STATUS_INVALID_PARAMETER, 1, 1);
    HOST_CHECK(Process[1] == 0 && Thread[1] == 0);
    CHECK(SetThreadGroup(1, 2), STATUS_SUCCESS, 1, 0);
    HOST_CHECK_MSG(Process[1] == ALL && Thread[1] == 2 && KeQueryPrimaryGroupThread(&ChildThread->Tcb) == 1,
                   "second group: process %#zx, thread %#zx", (size_t)Process[1], (size_t)Thread[1]);
    CHECK(SetThreadMask(4), STATUS_SUCCESS, 1, 0);
    HOST_CHECK(Process[1] == ALL && Thread[1] == 4);
    CHECK(SetThreadGroup(1, 0), STATUS_SUCCESS, 1, 1);
    HOST_CHECK(Process[1] == ALL && Thread[1] == ALL && KeQueryPrimaryGroupThread(&ChildThread->Tcb) == 0);
    CHECK(SetProcessMask(3), STATUS_SUCCESS, 3, 3);
    HOST_CHECK(Process[1] == 0 && Thread[1] == 0);
    CHECK(Assign(Job), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Job, AFFINITY, 3), STATUS_SUCCESS, 3, 3);
    CHECK(SetThreadGroup(1, 1), STATUS_UNSUCCESSFUL, 3, 3);
    KeActiveProcessors.Bitmap[1] = 0;
    KiProcessorSetWords = 1;
}

/* The process stands in the inner job. The inner mask counts while it lies within the outer one. */
static void
CheckNested(void)
{
    HANDLE Outer, Inner;

    Reset();
    Outer = CreateJob();
    Inner = CreateJob();
    CHECK(Assign(Outer), STATUS_SUCCESS, ALL, ALL);
    CHECK(Assign(Inner), STATUS_SUCCESS, ALL, ALL);

    CHECK(Limit(Outer, AFFINITY, 1), STATUS_SUCCESS, 1, 1);
    CHECK(SetProcessMask(2), STATUS_SUCCESS, 1, 1);
    CHECK(SetThreadGroupMask(2), STATUS_UNSUCCESSFUL, 1, 1);
    CHECK(Limit(Outer, AFFINITY, 3), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Inner, AFFINITY, 2), STATUS_SUCCESS, 2, 2);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 2, 2);
    CHECK(Limit(Outer, AFFINITY, 1), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Outer, AFFINITY, 3), STATUS_SUCCESS, 2, 2);
    CHECK(Limit(Outer, AFFINITY, 0xC), STATUS_SUCCESS, 0xC, 0xC);
    CHECK(Limit(Outer, AFFINITY, 0x5), STATUS_SUCCESS, 0x5, 0x5);
    CHECK(Limit(Outer, AFFINITY, 3), STATUS_SUCCESS, 2, 2);
    CHECK(Limit(Inner, 0, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Outer, AFFINITY, 1), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Inner, AFFINITY, 3), STATUS_SUCCESS, 1, 1);
    CHECK(Limit(Outer, 0, 0), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Inner, 0, 0), STATUS_SUCCESS, 3, 3);

    /* The outer job lets its processes choose, and so does the one in it */
    CHECK(Limit(Outer, SUBSET, 3), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Inner, AFFINITY, 3), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);

    /* Only a limit that the call names is applied again */
    CHECK(Limit(Inner, SUBSET, 3), STATUS_SUCCESS, 3, 3);
    CHECK(Limit(Outer, 0, 0), STATUS_SUCCESS, 3, 3);
    CHECK(SetProcessMask(1), STATUS_SUCCESS, 1, 1);
    CHECK(LimitAll(Outer, PRIORITY, 0, PROCESS_PRIORITY_CLASS_IDLE, 0), STATUS_SUCCESS, 1, 1);
}

/* A process that joins takes the limits of every job above it */
static void
CheckJoin(void)
{
    static const UCHAR Classes[] =
    {
        PROCESS_PRIORITY_CLASS_IDLE, PROCESS_PRIORITY_CLASS_BELOW_NORMAL, PROCESS_PRIORITY_CLASS_NORMAL,
        PROCESS_PRIORITY_CLASS_ABOVE_NORMAL, PROCESS_PRIORITY_CLASS_HIGH, PROCESS_PRIORITY_CLASS_REALTIME
    };
    ULONG First, Second, Order;

    /* The lower class of the two counts, whichever limit comes first */
    for (First = 0; First < RTL_NUMBER_OF(Classes); First++)
    {
        for (Second = 0; Second < RTL_NUMBER_OF(Classes); Second++)
        {
            for (Order = 0; Order < 3; Order++)
            {
                UCHAR Expected = Classes[min(First, Second)];
                HANDLE Outer, Inner;

                Reset();
                Outer = CreateJob();
                Inner = CreateJob();
                if (Order == 0)
                {
                    HOST_CHECK(LimitAll(Outer, AFFINITY | PRIORITY, 1, Classes[First], 0) == STATUS_SUCCESS);
                    HOST_CHECK(LimitAll(Inner, PRIORITY, 0, Classes[Second], 0) == STATUS_SUCCESS);
                }
                HOST_CHECK(Assign(Outer) == STATUS_SUCCESS && Assign(Inner) == STATUS_SUCCESS);
                if (Order == 1)
                    HOST_CHECK(LimitAll(Outer, AFFINITY | PRIORITY, 1, Classes[First], 0) == STATUS_SUCCESS);
                if (Order != 0)
                    HOST_CHECK(LimitAll(Inner, PRIORITY, 0, Classes[Second], 0) == STATUS_SUCCESS);
                if (Order == 2)
                    HOST_CHECK(LimitAll(Outer, AFFINITY | PRIORITY, 1, Classes[First], 0) == STATUS_SUCCESS);
                HOST_CHECK_MSG(Child->PriorityClass == Expected, "outer class %u, inner class %u, order %u: the process has %u",
                               Classes[First], Classes[Second], (unsigned)Order, Child->PriorityClass);
                HOST_CHECK_MSG(ProcessMask() == 1 && ThreadMask() == 1, "order %u: process %#zx, thread %#zx", (unsigned)Order,
                               (size_t)ProcessMask(), (size_t)ThreadMask());

                /* What the outer job limited is the inner job's again */
                HOST_CHECK(LimitAll(Outer, 0, 0, 0, 0) == STATUS_SUCCESS);
                HOST_CHECK_MSG(Child->PriorityClass == Classes[Second], "without the outer class %u the process has %u, not %u",
                               Classes[First], Child->PriorityClass, Classes[Second]);
                HOST_CHECK(LimitAll(Outer, PRIORITY, 0, PROCESS_PRIORITY_CLASS_ABOVE_NORMAL + 1, 0) == STATUS_INVALID_PARAMETER);
            }
        }
    }
}

static void
CheckSchedulingClass(void)
{
    ULONG First, Second;

    PspUseJobSchedulingClasses = TRUE;
    for (First = 0; First < PSP_JOB_SCHEDULING_CLASSES; First++)
    {
        for (Second = 0; Second < PSP_JOB_SCHEDULING_CLASSES; Second++)
        {
            HANDLE Outer, Inner;

            Reset();
            Outer = CreateJob();
            Inner = CreateJob();
            HOST_CHECK(Assign(Outer) == STATUS_SUCCESS && Assign(Inner) == STATUS_SUCCESS);
            HOST_CHECK(LimitAll(Inner, SCHEDULING, 0, 0, Second) == STATUS_SUCCESS);
            HOST_CHECK(LimitAll(Outer, SCHEDULING, 0, 0, First) == STATUS_SUCCESS);
            HOST_CHECK_MSG(Child->Pcb.QuantumReset == PspJobSchedulingClasses[min(First, Second)],
                           "outer class %u, inner class %u: quantum %d", (unsigned)First, (unsigned)Second,
                           Child->Pcb.QuantumReset);
        }
    }
    PspUseJobSchedulingClasses = FALSE;
}

/* A set nests jobs that have limits already */
static void
CheckSet(void)
{
    JOB_SET_ARRAY Set[4] = { { NULL, 1 } };
    ULONG i;

    Reset();
    for (i = 1; i < RTL_NUMBER_OF(Set); i++)
    {
        Set[i].JobHandle = CreateJob();
        Set[i].MemberLevel = i + 1;
    }
    HOST_CHECK(Limit(Set[1].JobHandle, AFFINITY, 6) == STATUS_SUCCESS);
    HOST_CHECK(Limit(Set[3].JobHandle, AFFINITY, 0xC) == STATUS_SUCCESS);
    HOST_CHECK(NtCreateJobSet(RTL_NUMBER_OF(Set), Set, 0) == STATUS_SUCCESS);
    HOST_CHECK(Assign(Set[3].JobHandle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ProcessMask() == 6 && ThreadMask() == 6, "in a set: process %#zx, thread %#zx", (size_t)ProcessMask(),
                   (size_t)ThreadMask());
    HOST_CHECK(Limit(Set[1].JobHandle, AFFINITY, 0xE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ProcessMask() == 0xC, "in a set with a wider limit: process %#zx", (size_t)ProcessMask());
    HOST_CHECK(Limit(Set[2].JobHandle, AFFINITY, 4) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ProcessMask() == 4, "in a set with a limit between: process %#zx", (size_t)ProcessMask());
}

/* The basic class leaves alone what only the extended class can set */
static void
CheckBasicClass(void)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { 0 };
    JOBOBJECT_BASIC_LIMIT_INFORMATION Basic = { 0 };
    HANDLE Job;

    Reset();
    Job = CreateJob();
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY | PRIORITY;
    Limits.BasicLimitInformation.PriorityClass = PROCESS_PRIORITY_CLASS_IDLE;
    Limits.JobMemoryLimit = 0x1000000;
    HOST_CHECK(NtSetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) == STATUS_SUCCESS);
    Basic.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    Basic.ActiveProcessLimit = 3;
    HOST_CHECK(NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic)) == STATUS_SUCCESS);
    HOST_CHECK(NtQueryInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits), NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Limits.BasicLimitInformation.LimitFlags == (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY |
                                                               JOB_OBJECT_LIMIT_ACTIVE_PROCESS),
                   "the basic class leaves the limits %#x", (unsigned)Limits.BasicLimitInformation.LimitFlags);
    HOST_CHECK(Limits.JobMemoryLimit == 0x1000000);
    Basic.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    HOST_CHECK(NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic)) == STATUS_INVALID_PARAMETER);
}

/* A class above the normal ones is for whoever may raise priorities, and a refused change leaves the job alone */
static void
CheckPriorityPrivilege(void)
{
    static const BOOLEAN Raised[] = { FALSE, FALSE, FALSE, TRUE, TRUE, FALSE, FALSE };
    JOBOBJECT_BASIC_LIMIT_INFORMATION Basic;
    NTSTATUS Status, Expected;
    ULONG Class, Flags, Set;
    HANDLE Job;

    for (Set = 0; Set < 8; Set++)
    {
        for (Class = 0; Class <= RTL_NUMBER_OF(Raised); Class++)
        {
            Reset();
            Job = CreateJob();
            Unprivileged = (Set & 1) != 0;
            Flags = (Set & 2) ? PRIORITY : 0;
            Expected = Flags == 0 ? STATUS_SUCCESS :
                       Class == RTL_NUMBER_OF(Raised) ? STATUS_INVALID_PARAMETER :
                       Unprivileged && Raised[Class] ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;
            RtlZeroMemory(&Basic, sizeof(Basic));
            Basic.LimitFlags = Flags;
            Basic.PriorityClass = Class;
            Status = (Set & 4) ? NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic)) :
                                 LimitAll(Job, Flags, 0, Class, 0);
            HOST_CHECK_MSG(Status == Expected, "class %u in set %u: %#x and not %#x", (unsigned)Class, (unsigned)Set,
                           (unsigned)Status, (unsigned)Expected);
            HOST_CHECK(NtQueryInformationJobObject(Job, JobObjectBasicLimitInformation, &Basic, sizeof(Basic), NULL) ==
                       STATUS_SUCCESS);
            HOST_CHECK(Basic.LimitFlags == (NT_SUCCESS(Expected) ? Flags : 0));
            Unprivileged = FALSE;
        }
    }
}

/* A process that has no PEB, one whose PEB cannot be written, one that is being deleted, and a machine with many processors */
static void
CheckPeb(void)
{
    const KAFFINITY Active = KeActiveProcessors.Bitmap[0], Many = 0x8000000300000000;
    sigset_t Faults;
    HANDLE Job;

    Reset();
    Child->Peb = NULL;
    HOST_CHECK(SetProcessMask(2) == STATUS_SUCCESS && ProcessMask() == 2);
    HOST_CHECK(ChildPeb.ActiveProcessAffinityMask == ALL);
    Child->Peb = (PPEB)(ULONG_PTR)0x10000;
    HOST_CHECK(SetProcessMask(1) == STATUS_SUCCESS && ProcessMask() == 1 && Attached == NULL);

    /* The sanitizer takes a fault with every signal blocked, and a guarded block does not give them back */
    sigemptyset(&Faults);
    sigaddset(&Faults, SIGSEGV);
    pthread_sigmask(SIG_UNBLOCK, &Faults, NULL);

    Reset();
    Job = CreateJob();
    HOST_CHECK(Assign(Job) == STATUS_SUCCESS);
    Deleting = TRUE;
    HOST_CHECK(Limit(Job, AFFINITY, 1) == STATUS_SUCCESS && ChildPeb.ActiveProcessAffinityMask == ALL);
    Deleting = FALSE;
    HOST_CHECK(Limit(Job, AFFINITY, 2) == STATUS_SUCCESS && ChildPeb.ActiveProcessAffinityMask == 2);

    /* Without memory the job keeps the limits it has */
    HostPoolFailAfter = 0;
    HOST_CHECK(Limit(Job, AFFINITY, 1) == STATUS_INSUFFICIENT_RESOURCES && ProcessMask() == 2);
    HOST_CHECK(Limit(Job, AFFINITY, 1) == STATUS_SUCCESS && ProcessMask() == 1);
    HostPoolFailAfter = 0;
    HOST_CHECK(Limit(Job, 0, 0) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Limit(Job, 0, 0) == STATUS_SUCCESS);
    HostPoolFailAfter = 0;
    HOST_CHECK(LimitAll(Job, PRIORITY, 0, PROCESS_PRIORITY_CLASS_IDLE, 0) == STATUS_SUCCESS);
    HOST_CHECK(Child->PriorityClass == PROCESS_PRIORITY_CLASS_IDLE);
    HostPoolFailAfter = -1;
    HOST_CHECK(References == Joined && Held == 0);

    Reset();
    KeActiveProcessors.Bitmap[0] = MAXULONG_PTR;
    KiProcessAffinity(&Child->Pcb)[0] = Many;
    PspUpdatePebAffinity(Child);
    HOST_CHECK(ChildPeb.ActiveProcessAffinityMask == Many && ChildPeb32.ActiveProcessAffinityMask == 0x80000003);
    KeActiveProcessors.Bitmap[0] = Active;
}

/* TWO CALLERS ****************************************************************/

typedef NTSTATUS (*CHANGE)(KAFFINITY Mask);
typedef struct { CHANGE Change; KAFFINITY Mask; LONG Done; } CALLER;

static CALLER Second;
static LONG Go;
static ULONG Interruptions;

static void *
Call(void *Context)
{
    CALLER *Caller = Context;

    while (__atomic_load_n(&Go, __ATOMIC_SEQ_CST) == 0)
        sched_yield();
    Caller->Change(Caller->Mask);
    __atomic_store_n(&Caller->Done, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

/* The first caller is about to lock the thread: the second one gets as far as it can before it goes on */
static _Thread_local BOOLEAN Interruptible;

LONG _InterlockedExchange(LONG volatile *Target, LONG Value)
{
    if (Interruptible && Target == (LONG volatile *)&ChildThread->Tcb.ThreadLock)
    {
        Interruptible = FALSE;
        Interruptions++;
        __atomic_store_n(&Queued, 0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&Go, 1, __ATOMIC_SEQ_CST);
        while (__atomic_load_n(&Second.Done, __ATOMIC_SEQ_CST) == 0 && __atomic_load_n(&Queued, __ATOMIC_SEQ_CST) == 0)
            sched_yield();
    }
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}

static void
CheckAgreement(const char *What)
{
    HOST_CHECK_MSG((ThreadMask() & ~ProcessMask()) == 0, "%s: the thread runs on %#zx, its process has %#zx", What,
                   (size_t)ThreadMask(), (size_t)ProcessMask());
}

static void
CheckOrder(const char *What, CHANGE Change)
{
    KAFFINITY First, Mask;
    pthread_t Thread;

    for (First = 1; First <= ALL; First++)
    {
        for (Mask = 1; Mask <= ALL; Mask++)
        {
            Reset();
            Second = (CALLER){ SetProcessMask, Mask, 0 };
            Interruptions = 0;
            __atomic_store_n(&Go, 0, __ATOMIC_SEQ_CST);
            HOST_CHECK(pthread_create(&Thread, NULL, Call, &Second) == 0);
            Interruptible = TRUE;
            HOST_CHECK(Change(First) == STATUS_SUCCESS && Interruptions == 1);
            pthread_join(Thread, NULL);
            HOST_CHECK(ProcessMask() == Mask && ChildPeb.ActiveProcessAffinityMask == Mask);
            CheckAgreement(What);
        }
    }
}

/* Callers that change the process, its thread and its job at the same time, with nothing between them but the locks */
static pthread_barrier_t Start, End;
static HANDLE StressJob;

static NTSTATUS ChangeJob(KAFFINITY Mask) { return Limit(StressJob, SUBSET, Mask); }

static void *
Repeat(void *Context)
{
    CHANGE Change = (CHANGE)Context;
    ULONG Seed = (ULONG)(ULONG_PTR)Context, i;

    for (i = 0; i < ROUNDS; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        pthread_barrier_wait(&Start);
        Change(((Seed >> 16) % ALL) + 1);
        pthread_barrier_wait(&End);
    }
    return NULL;
}

static void
CheckTogether(BOOLEAN WithGroups)
{
    const CHANGE Changes[] = { SetProcessMask, SetThreadMask, WithGroups ? SetThreadGroupMask : SetProcessGroupMask, ChangeJob };
    pthread_t Threads[RTL_NUMBER_OF(Changes)];
    ULONG i;

    Reset();
    StressJob = CreateJob();
    HOST_CHECK(Assign(StressJob) == STATUS_SUCCESS);
    pthread_barrier_init(&Start, NULL, RTL_NUMBER_OF(Changes) + 1);
    pthread_barrier_init(&End, NULL, RTL_NUMBER_OF(Changes) + 1);
    for (i = 0; i < RTL_NUMBER_OF(Changes); i++)
        HOST_CHECK(pthread_create(&Threads[i], NULL, Repeat, (void *)Changes[i]) == 0);
    for (i = 0; i < ROUNDS; i++)
    {
        pthread_barrier_wait(&Start);
        pthread_barrier_wait(&End);
        CheckAgreement("four callers");
        HOST_CHECK_MSG(WithGroups || (ChildPeb.ActiveProcessAffinityMask == ProcessMask() &&
                                      ChildPeb32.ActiveProcessAffinityMask == ProcessMask()),
                       "four callers: the PEB has %#zx, the process %#zx", (size_t)ChildPeb.ActiveProcessAffinityMask,
                       (size_t)ProcessMask());
    }
    for (i = 0; i < RTL_NUMBER_OF(Changes); i++)
        pthread_join(Threads[i], NULL);
}

int
main(void)
{
    PsJobType = &JobType;

    CheckProcess();
    CheckThread();
    CheckGroups();
    CheckNested();
    CheckJoin();
    CheckSchedulingClass();
    CheckSet();
    CheckBasicClass();
    CheckPriorityPrivilege();
    CheckPeb();
    CheckOrder("mask", SetThreadMask);
    CheckOrder("group mask", SetThreadGroupMask);
    CheckTogether(FALSE);
    CheckTogether(TRUE);
    return HOST_CHECK_DONE();
}
