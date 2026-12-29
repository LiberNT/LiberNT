/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread told to end just before it is suspended is not left suspended
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ps/psthread.c"
#include "ntos/ps/psstate.c"
#include <hostrt.h>

POBJECT_TYPE PsThreadType;
ULONG MmReadClusterSize;
ULONG PspProcessNotifyRoutineCount;

static union
{
    ETHREAD Thread;
    UCHAR Space[sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION];
} New;
static EPROCESS Process;
static BOOLEAN KillBeforeSuspend, KillAfterSuspend;
static ULONG Suspends, Started, Readied;

/* What PspTerminateThreadByPointer does to a thread that has not run yet */
static VOID Kill(PETHREAD Thread)
{
    PspSetCrossThreadFlag(Thread, CT_TERMINATED_BIT);
    KeForceResumeThread(&Thread->Tcb);
}

ULONG NTAPI KeSuspendThread(PKTHREAD Thread)
{
    ULONG Previous;

    Suspends++;
    if (KillBeforeSuspend) Kill(&New.Thread);
    Previous = Thread->SuspendCount++;
    if (KillAfterSuspend) Kill(&New.Thread);
    return Previous;
}

ULONG NTAPI KeForceResumeThread(PKTHREAD Thread)
{
    ULONG Previous = Thread->SuspendCount;

    Thread->SuspendCount = 0;
    return Previous;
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

NTSTATUS NTAPI ObInsertObject(PVOID Object, PACCESS_STATE AccessState, ACCESS_MASK Access, ULONG Bias,
                              PVOID *NewObject, PHANDLE Handle)
{
    (void)Object; (void)AccessState; (void)Access; (void)Bias; (void)NewObject;
    *Handle = (HANDLE)(ULONG_PTR)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeInitThread(PKTHREAD Thread, PVOID KernelStack, PKSYSTEM_ROUTINE SystemRoutine,
                            PKSTART_ROUTINE StartRoutine, PVOID StartContext, PCONTEXT Context, PVOID Teb, PKPROCESS Owner)
{
    (void)KernelStack; (void)SystemRoutine; (void)StartRoutine; (void)StartContext; (void)Context; (void)Teb; (void)Owner;
    Thread->State = Initialized;
    return STATUS_SUCCESS;
}

VOID NTAPI KeInitializeSemaphore(PKSEMAPHORE Semaphore, LONG Count, LONG Limit) { (void)Semaphore; (void)Count; (void)Limit; }
NTSTATUS NTAPI PspInsertCid(PVOID Object, PHANDLE Id) { (void)Object; *Id = (HANDLE)(ULONG_PTR)8; return STATUS_SUCCESS; }
PVOID NTAPI MmCreateKernelStack(BOOLEAN Gui, UCHAR Node) { (void)Gui; (void)Node; return &Process; }
VOID NTAPI KiAttachThreadAffinity(PKTHREAD Thread, PKI_THREAD_AFFINITY Affinity) { (void)Thread; (void)Affinity; }
VOID NTAPI PspLabelWithPrimaryToken(PVOID Thread, PEPROCESS Owner) { (void)Thread; (void)Owner; }
VOID NTAPI PspRunCreateThreadNotifyRoutines(PETHREAD Thread, BOOLEAN Create) { (void)Thread; (void)Create; }
VOID NTAPI KeStartThread(PKTHREAD Thread) { (void)Thread; Started++; }
VOID NTAPI KeReadyThread(PKTHREAD Thread) { (void)Thread; Readied++; }

static NTSTATUS Create(ULONG Flags)
{
    static CONTEXT Context;
    HANDLE Handle = NULL;

    memset(&New, 0, sizeof(New));
    memset(&Process, 0, sizeof(Process));
    InitializeListHead(&Process.ThreadListHead);
    Process.PicoCreated = TRUE;
    Suspends = Started = Readied = 0;
    return PspCreateThread(&Handle, THREAD_ALL_ACCESS, NULL, NULL, &Process, NULL, &Context, NULL, NULL,
                           Flags, NULL, NULL, NULL, NULL);
}

static VOID TestCreate(VOID)
{
    /* The kill finds the new thread on the list of its process before the creator has suspended it */
    KillBeforeSuspend = TRUE;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(Suspends == 1 && Started == 1 && Readied == 1);
    HOST_CHECK(New.Thread.Terminated);
    HOST_CHECK_MSG(New.Thread.Tcb.SuspendCount == 0, "the ended thread was left suspended by its creator");
    KillBeforeSuspend = FALSE;

    KillAfterSuspend = TRUE;
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(New.Thread.Terminated && New.Thread.Tcb.SuspendCount == 0);
    KillAfterSuspend = FALSE;

    /* Without a kill the thread stays suspended for its creator */
    HOST_CHECK(Create(THREAD_CREATE_FLAGS_CREATE_SUSPENDED) == STATUS_SUCCESS);
    HOST_CHECK(!New.Thread.Terminated && New.Thread.Tcb.SuspendCount == 1);
    HOST_CHECK(Create(0) == STATUS_SUCCESS);
    HOST_CHECK(Suspends == 0 && New.Thread.Tcb.SuspendCount == 0);
}

static NTSTATUS Suspend(PULONG Previous)
{
    memset(&New, 0, sizeof(New));
    ExInitializeRundownProtection(&New.Thread.RundownProtect);
    *Previous = 77;
    return PsSuspendThread(&New.Thread, Previous);
}

static VOID TestSuspend(VOID)
{
    NTSTATUS Status;
    ULONG Previous;

    /* The kill comes after PsSuspendThread saw a living thread */
    KillBeforeSuspend = TRUE;
    Status = Suspend(&Previous);
    HOST_CHECK(New.Thread.Terminated);
    HOST_CHECK_MSG(New.Thread.Tcb.SuspendCount == 0, "the ended thread was left suspended by PsSuspendThread");
    HOST_CHECK_MSG(Status == STATUS_THREAD_IS_TERMINATING, "status %#x", (unsigned)Status);
    HOST_CHECK(Previous == 77);
    HOST_CHECK(New.Thread.RundownProtect.Count == 0);
    KillBeforeSuspend = FALSE;

    Status = Suspend(&Previous);
    HOST_CHECK(Status == STATUS_SUCCESS && Previous == 0);
    HOST_CHECK(New.Thread.Tcb.SuspendCount == 1);
    HOST_CHECK(New.Thread.RundownProtect.Count == 0);
}

int main(void)
{
    TestCreate();
    TestSuspend();
    return HOST_CHECK_DONE();
}
