/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread told to end is not left suspended, and one that lives on keeps every suspension
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static void *TestAllocate(int Type, unsigned long long Bytes, unsigned Tag);

#include "ntos/ps/psthread.c"
#include "ntos/ps/psstate.c"
#undef ExAllocatePoolWithTag
#define ExAllocatePoolWithTag(Type, Bytes, Tag) TestAllocate(Type, Bytes, Tag)
#include "ntos/ps/psexit.c"
#undef ExAllocatePoolWithTag
#include "ntos/ke/thrdctrl.c"
#include "ntos/ex/exprobe.c"
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>
#include <setjmp.h>

POBJECT_TYPE PsThreadType;
ULONG MmReadClusterSize;
ULONG PspProcessNotifyRoutineCount;
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = 1;
ULONG KiCyclesPerClockQuantum;
PKNODE KeNodeBlock[KI_MAX_NUMA_NODES];
UCHAR KeNumberNodes = 1;

typedef VOID (*HOOK)(VOID);

VOID NTAPI KiEmptyApcState(PKAPC_STATE ApcState, PKPROCESS Process)
{
    memset(ApcState, 0, sizeof(*ApcState));
    InitializeListHead(&ApcState->ApcListHead[KernelMode]);
    InitializeListHead(&ApcState->ApcListHead[UserMode]);
    ApcState->Process = Process;
}

typedef union
{
    ETHREAD Thread;
    UCHAR Space[sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION];
} THREAD_SPACE;

static THREAD_SPACE New, Caller, OtherCaller;
static EPROCESS Process;
static KI_PROCESS_AFFINITY Affinity;
static ULONG64 Pcr[0x2000], OtherPcr[0x2000];
static HOOK BeforeSuspend, AfterSuspend, DuringAllocation, BeforeQueue;
static BOOLEAN NoMemory, NoHandle, FlagSeenByAllocation;
static ULONG Readied, Queued, Allocated, Freed;
static NTSTATUS KillStatus;
static jmp_buf Exiting;

static VOID Run(HOOK *Hook)
{
    HOOK Routine = *Hook;

    *Hook = NULL;
    if (Routine != NULL) Routine();
}

static void *TestAllocate(int Type, unsigned long long Bytes, unsigned Tag)
{
    (void)Type; (void)Tag;
    if (New.Thread.Terminated) FlagSeenByAllocation = TRUE;
    Run(&DuringAllocation);
    if (NoMemory) return NULL;
    Allocated++;
    return calloc(1, Bytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID Pool, ULONG Tag) { (void)Tag; Freed++; free(Pool); }

/* The way into and out of KeSuspendThread: before the count changes and after its lock is free again */
VOID KeAcquireInStackQueuedSpinLockRaiseToSynch(PKSPIN_LOCK SpinLock, PKLOCK_QUEUE_HANDLE LockHandle)
{
    Run(&BeforeSuspend);
    LockHandle->LockQueue.Lock = SpinLock;
    LockHandle->OldIrql = HostIrql;
    HostIrql = SYNCH_LEVEL;
    KeAcquireSpinLockAtDpcLevel(SpinLock);
}

VOID FASTCALL KiExitDispatcher(KIRQL OldIrql)
{
    HostIrql = OldIrql;
    Run(&AfterSuspend);
}

VOID FASTCALL KiInsertQueueApc(PKAPC Apc, KPRIORITY Increment) { (void)Increment; Apc->Inserted = TRUE; }

BOOLEAN NTAPI KeInsertQueueApc(PKAPC Apc, PVOID Argument1, PVOID Argument2, KPRIORITY Increment)
{
    (void)Argument1; (void)Argument2; (void)Increment;
    Run(&BeforeQueue);
    if (!Apc->Thread->ApcQueueable) return FALSE;
    Queued++;
    return TRUE;
}

VOID NTAPI KeInitializeApc(PKAPC Apc, PKTHREAD Thread, KAPC_ENVIRONMENT Environment, PKKERNEL_ROUTINE Kernel,
                           PKRUNDOWN_ROUTINE Rundown, PKNORMAL_ROUTINE Normal, KPROCESSOR_MODE Mode, PVOID Context)
{
    (void)Environment; (void)Kernel; (void)Rundown; (void)Normal; (void)Mode; (void)Context;
    Apc->Thread = Thread;
}

NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes,
                              KPROCESSOR_MODE OwnershipMode, PVOID ParseContext, ULONG BodySize,
                              ULONG PagedCharge, ULONG NonPagedCharge, PVOID *Object)
{
    (void)ProbeMode; (void)Type; (void)Attributes; (void)OwnershipMode; (void)ParseContext;
    (void)PagedCharge; (void)NonPagedCharge;
    HOST_CHECK(BodySize <= sizeof(New));
    *Object = &New;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PspInsertNewObject(PVOID Object, POBJECT_TYPE Type, ACCESS_MASK Access, KPROCESSOR_MODE Mode,
                                  PPSP_CREATOR_ACCESS Creator)
{
    (void)Object; (void)Type; (void)Access; (void)Mode; (void)Creator;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PspOpenNewObject(PVOID Object, POBJECT_TYPE Type, PPSP_CREATOR_ACCESS Creator, PHANDLE Handle)
{
    (void)Object; (void)Type; (void)Creator;
    if (NoHandle) return STATUS_INSUFFICIENT_RESOURCES;
    *Handle = (HANDLE)(ULONG_PTR)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PspInsertCid(PVOID Object, PHANDLE Id) { (void)Object; *Id = (HANDLE)(ULONG_PTR)8; return STATUS_SUCCESS; }
PVOID NTAPI MmCreateKernelStack(BOOLEAN Gui, UCHAR Node) { (void)Gui; (void)Node; return &Process; }
VOID NTAPI PspLabelWithPrimaryToken(PVOID Thread, PEPROCESS Owner) { (void)Thread; (void)Owner; }
VOID NTAPI PspRunCreateThreadNotifyRoutines(PETHREAD Thread, BOOLEAN Create) { (void)Thread; (void)Create; }
VOID NTAPI KiInitializeContextThread(PKTHREAD Thread, PKSYSTEM_ROUTINE System, PKSTART_ROUTINE Start, PVOID StartContext, PCONTEXT Context)
{
    (void)Thread; (void)System; (void)Start; (void)StartContext; (void)Context;
}
VOID NTAPI IoCancelThreadOpens(PETHREAD Thread) { HOST_CHECK(Thread->Terminated); }
BOOLEAN FASTCALL ExfAcquireRundownProtection(PEX_RUNDOWN_REF Rundown) { HOST_CHECK(Rundown->Count & EX_RUNDOWN_ACTIVE); return FALSE; }
VOID FASTCALL KiReadyThread(PKTHREAD Thread) { (void)Thread; Readied++; }

/* The first thing a thread on its way out does once nobody can look it up any more */
VOID NTAPI IoCancelThreadIo(PETHREAD Thread) { HOST_CHECK(Thread == &New.Thread); longjmp(Exiting, 1); }

static VOID Kill(VOID) { KillStatus = PspTerminateThreadByPointer(&New.Thread, STATUS_UNSUCCESSFUL, FALSE); }

/* A caller held itself in the middle would hold the ended thread as well */
static VOID CheckCallerCannotBeHeld(VOID) { HOST_CHECK_MSG(Caller.Thread.Tcb.KernelApcDisable != 0, "the caller could be suspended here"); }

static VOID Forget(VOID)
{
    memset(&New, 0, sizeof(New));
    BeforeSuspend = AfterSuspend = DuringAllocation = BeforeQueue = NULL;
    NoMemory = NoHandle = FlagSeenByAllocation = FALSE;
    Readied = Queued = Allocated = Freed = 0;
    KillStatus = STATUS_PENDING;
}

static VOID RunBy(THREAD_SPACE *Thread) { ((PKIPCR)Pcr)->Prcb.CurrentThread = &Thread->Thread.Tcb; }

/* A living thread that others already hold */
static VOID Prepare(ULONG Suspensions, ULONG Freezes)
{
    Forget();
    New.Thread.Tcb.Header.Type = ThreadObject;
    New.Thread.Tcb.State = Waiting;
    New.Thread.Tcb.ApcQueueable = TRUE;
    New.Thread.Tcb.ApcState.Process = &Process.Pcb;
    New.Thread.ExitStatus = STATUS_PENDING;
    KeInitializeEvent(&New.Thread.Tcb.SuspendEvent, NotificationEvent, FALSE);
    ExInitializeRundownProtection(&New.Thread.RundownProtect);
    New.Thread.Tcb.SuspendCount = (CCHAR)Suspensions;
    New.Thread.Tcb.FreezeCount = (CCHAR)Freezes;
}

#define CHECK_HELD(Suspensions, Freezes, What) \
    HOST_CHECK_MSG(New.Thread.Tcb.SuspendCount == (Suspensions) && New.Thread.Tcb.FreezeCount == (Freezes) && \
                   New.Thread.Tcb.SuspendEvent.Header.SignalState == 0, "%s: suspensions %d, freezes %d, let go %d", What, \
                   New.Thread.Tcb.SuspendCount, New.Thread.Tcb.FreezeCount, (int)New.Thread.Tcb.SuspendEvent.Header.SignalState)
#define CHECK_LET_GO(What) \
    HOST_CHECK_MSG(New.Thread.Tcb.SuspendCount == 0 && New.Thread.Tcb.FreezeCount == 0 && \
                   New.Thread.Tcb.SuspendEvent.Header.SignalState != 0, "%s: suspensions %d, freezes %d, let go %d", What, \
                   New.Thread.Tcb.SuspendCount, New.Thread.Tcb.FreezeCount, (int)New.Thread.Tcb.SuspendEvent.Header.SignalState)

static NTSTATUS Create(ULONG Flags)
{
    static CONTEXT Context;
    HANDLE Handle = NULL;

    memset(&Process, 0, sizeof(Process));
    memset(&Affinity, 0, sizeof(Affinity));
    KiAttachProcessAffinity(&Process.Pcb, &Affinity);
    InitializeListHead(&Process.ThreadListHead);
    InitializeListHead(&Process.Pcb.ThreadListHead);
    Process.PicoCreated = TRUE;
    return PspCreateThread(&Handle, THREAD_ALL_ACCESS, NULL, NULL, &Process, NULL, &Context, NULL, NULL,
                           Flags, NULL, NULL, NULL, NULL, NULL);
}

static VOID TestCreate(VOID)
{
    /* The kill finds the new thread on the list of its process before the creator has suspended it */
    Forget();
    BeforeSuspend = Kill;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 1 && New.Thread.Terminated && Readied == 1);
    CHECK_LET_GO("created after the kill");

    Forget();
    AfterSuspend = Kill;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(KillStatus == STATUS_SUCCESS && New.Thread.Terminated);
    CHECK_LET_GO("killed after the suspension");

    /* A kill that fails changes nothing for the creator */
    Forget();
    NoMemory = TRUE;
    AfterSuspend = Kill;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(KillStatus == STATUS_INSUFFICIENT_RESOURCES && !New.Thread.Terminated);
    CHECK_HELD(1, 0, "created, the kill failed");

    Forget();
    AfterSuspend = CheckCallerCannotBeHeld;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(!New.Thread.Terminated);
    CHECK_HELD(1, 0, "created suspended");
    HOST_CHECK(Caller.Thread.Tcb.CombinedApcDisable == 0);

    Forget();
    HOST_CHECK(Create(0) == STATUS_SUCCESS);
    HOST_CHECK(New.Thread.Tcb.SuspendCount == 0);

    /* Without a handle the thread is started only to end itself, and nobody is left to resume it */
    Forget();
    NoHandle = TRUE;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(New.Thread.Terminated && Readied == 1);
    CHECK_LET_GO("no handle for the new thread");
}

static VOID TestSuspend(VOID)
{
    ULONG Previous = 77;

    Prepare(0, 0);
    AfterSuspend = CheckCallerCannotBeHeld;
    HOST_CHECK(PsSuspendThread(&New.Thread, &Previous) == STATUS_SUCCESS && Previous == 0);
    CHECK_HELD(1, 0, "suspended");
    HOST_CHECK(New.Thread.RundownProtect.Count == 0 && Caller.Thread.Tcb.CombinedApcDisable == 0);

    /* The kill comes after PsSuspendThread saw a living thread */
    Prepare(2, 1);
    Previous = 77;
    BeforeSuspend = Kill;
    HOST_CHECK(PsSuspendThread(&New.Thread, &Previous) == STATUS_THREAD_IS_TERMINATING && Previous == 77);
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 1 && New.Thread.RundownProtect.Count == 0);
    CHECK_LET_GO("suspended after the kill");

    Prepare(2, 1);
    AfterSuspend = Kill;
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_THREAD_IS_TERMINATING);
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 1);
    CHECK_LET_GO("killed after the suspension");

    Prepare(0, 0);
    Kill();
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_THREAD_IS_TERMINATING);
    CHECK_LET_GO("suspended long after the kill");

    /* A suspension that was refused is not taken back */
    Prepare(MAXIMUM_SUSPEND_COUNT, 0);
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_SUSPEND_COUNT_EXCEEDED);
    CHECK_HELD(MAXIMUM_SUSPEND_COUNT, 0, "suspended too often");
    HOST_CHECK(New.Thread.RundownProtect.Count == 0 && Caller.Thread.Tcb.CombinedApcDisable == 0);
}

static VOID KillAgain(VOID)
{
    BOOLEAN Failing = NoMemory;

    NoMemory = FALSE;
    HOST_CHECK(PspTerminateThreadByPointer(&New.Thread, STATUS_UNSUCCESSFUL, FALSE) == STATUS_SUCCESS);
    NoMemory = Failing;
}

static VOID TestKill(VOID)
{
    /* A kill that runs out of memory never tells the thread to end, and the next one still can */
    Prepare(2, 1);
    NoMemory = TRUE;
    Kill();
    HOST_CHECK(KillStatus == STATUS_INSUFFICIENT_RESOURCES && !New.Thread.Terminated && Queued == 0);
    HOST_CHECK_MSG(!FlagSeenByAllocation, "the thread was told to end before the kill was certain");
    CHECK_HELD(2, 1, "the kill failed");
    NoMemory = FALSE;
    Kill();
    HOST_CHECK(KillStatus == STATUS_SUCCESS && New.Thread.Terminated && Queued == 1);
    CHECK_LET_GO("the next kill");
    Kill();
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 1);

    /* Another kill succeeds while the first one fails */
    Prepare(2, 1);
    NoMemory = TRUE;
    DuringAllocation = KillAgain;
    Kill();
    HOST_CHECK_MSG(New.Thread.Terminated && Queued == 1, "the kill that succeeded was lost, queued %u", Queued);
    CHECK_LET_GO("the other kill");

    /* Both have memory: the thread is told once and the other block is given back */
    Prepare(1, 0);
    DuringAllocation = KillAgain;
    Kill();
    HOST_CHECK(KillStatus == STATUS_SUCCESS && New.Thread.Terminated && Queued == 1);
    HOST_CHECK_MSG(Allocated == Freed + 1, "allocated %u, freed %u", Allocated, Freed);
    HOST_CHECK(Caller.Thread.Tcb.CombinedApcDisable == 0);
    CHECK_LET_GO("two kills");

    /* A killer stopped between the flag and the release would leave a held thread that nobody else can end */
    Prepare(1, 0);
    BeforeQueue = CheckCallerCannotBeHeld;
    AfterSuspend = CheckCallerCannotBeHeld;
    Kill();
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 1 && Caller.Thread.Tcb.CombinedApcDisable == 0);
    CHECK_LET_GO("killed without a stop");

    /* A thread past its last APC ends by itself */
    Prepare(0, 0);
    New.Thread.Tcb.ApcQueueable = FALSE;
    Kill();
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 0 && Allocated == Freed);
    HOST_CHECK(Caller.Thread.Tcb.CombinedApcDisable == 0);
}

static VOID BindProcessor(ULONG64 *Block, THREAD_SPACE *Thread)
{
    ((PKIPCR)Block)->Self = (PVOID)Block;
    ((PKIPCR)Block)->CurrentPrcb = &((PKIPCR)Block)->Prcb;
    ((PKIPCR)Block)->Prcb.CurrentThread = &Thread->Thread.Tcb;
    Thread->Thread.Tcb.Header.Type = ThreadObject;
    Thread->Thread.Tcb.State = Running;
    Thread->Thread.Tcb.ApcState.Process = &Process.Pcb;
    HostUseProcessorBlock(Block);
}

static sem_t KillerStart, KillerStopped, KillerGo;
static pthread_t KillerThread;
static BOOLEAN KillerDone;

static VOID StopKiller(VOID)
{
    sem_post(&KillerStopped);
    sem_wait(&KillerGo);
}

static void *Killer(void *Unused)
{
    (void)Unused;
    BindProcessor(OtherPcr, &OtherCaller);
    sem_wait(&KillerStart);
    Kill();
    return NULL;
}

/* The killer runs up to its stop between the suspension and the check that follows it */
static VOID LetKillerStart(VOID)
{
    sem_post(&KillerStart);
    sem_wait(&KillerStopped);
}

static VOID FinishKiller(VOID)
{
    if (KillerDone) return;
    sem_post(&KillerGo);
    HOST_CHECK(pthread_join(KillerThread, NULL) == 0);
    KillerDone = TRUE;
}

/* Only a suspender that waits for the stopped killer gets here */
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock)
{
    FinishKiller();
    HOST_CHECK(Lock->Value == 0);
    Lock->Value = EX_PUSH_LOCK_LOCK | EX_PUSH_LOCK_SHARE_INC;
}

static NTSTATUS SuspendWhileKilling(HOOK *Stop, PULONG Previous)
{
    NTSTATUS Status;

    HOST_CHECK(pthread_create(&KillerThread, NULL, Killer, NULL) == 0);
    KillerDone = FALSE;
    AfterSuspend = LetKillerStart;
    *Stop = StopKiller;
    *Previous = 77;
    Status = PsSuspendThread(&New.Thread, Previous);
    if (New.Thread.Terminated && Queued == 0)
        CHECK_HELD(2, 1, "the exit is not queued yet");
    FinishKiller();
    return Status;
}

static VOID TestSuspendDuringKill(VOID)
{
    ULONG Previous;

    /* The allocation fails after the suspension was made: the thread lives on with every hold */
    Prepare(2, 1);
    NoMemory = TRUE;
    HOST_CHECK(SuspendWhileKilling(&DuringAllocation, &Previous) == STATUS_SUCCESS && Previous == 2);
    HOST_CHECK(KillStatus == STATUS_INSUFFICIENT_RESOURCES && !New.Thread.Terminated && Queued == 0);
    CHECK_HELD(3, 1, "the kill failed beside the suspension");

    Prepare(2, 1);
    HOST_CHECK(SuspendWhileKilling(&DuringAllocation, &Previous) == STATUS_SUCCESS && Previous == 2);
    HOST_CHECK(KillStatus == STATUS_SUCCESS && New.Thread.Terminated && Queued == 1);
    CHECK_LET_GO("the kill went on beside the suspension");

    /* Told to end, but not let go before its exit is queued */
    Prepare(2, 1);
    HOST_CHECK(SuspendWhileKilling(&BeforeQueue, &Previous) == STATUS_THREAD_IS_TERMINATING && Previous == 77);
    HOST_CHECK(KillStatus == STATUS_SUCCESS && New.Thread.Terminated && Queued == 1);
    CHECK_LET_GO("the exit was queued");
}

static VOID ExitOwnThread(VOID)
{
    RunBy(&New);
    if (setjmp(Exiting) == 0) PspExitThread(STATUS_SUCCESS);
    RunBy(&Caller);
    HOST_CHECK(New.Thread.Terminated && New.Thread.Tcb.CombinedApcDisable == 0);
}

static VOID TestExit(VOID)
{
    /* Suspended while it is already on its way to PspExitThread; a kill of its process would not let it go any more */
    Prepare(0, 0);
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_SUCCESS);
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_SUCCESS);
    ExitOwnThread();
    CHECK_LET_GO("a thread that ends itself");
    Kill();
    HOST_CHECK(KillStatus == STATUS_SUCCESS && Queued == 0);
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_THREAD_IS_TERMINATING);
    CHECK_LET_GO("suspended after its exit began");

    /* A freeze has an owner that takes it back */
    Prepare(0, 0);
    HOST_CHECK(PsSuspendThread(&New.Thread, NULL) == STATUS_SUCCESS);
    New.Thread.Tcb.FreezeCount = 1;
    ExitOwnThread();
    CHECK_HELD(0, 1, "a frozen thread that ends itself");
}

int main(void)
{
    sem_init(&KillerStart, 0, 0);
    sem_init(&KillerStopped, 0, 0);
    sem_init(&KillerGo, 0, 0);
    BindProcessor(Pcr, &Caller);

    TestCreate();
    TestSuspend();
    TestKill();
    TestSuspendDuringKill();
    TestExit();
    return HOST_CHECK_DONE();
}
