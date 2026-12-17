/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A HID report request is resubmitted, cancelled and restarted without being lost or run twice, whatever a stop races with
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <wdm.h>
#include "drivers/hid/hidread.h"
#include <hostrt.h>
#include <pthread.h>

static volatile LONG BeforeLower, AfterQueue, InParser, Gate, Cancellations, Waits, Queued, StopDone;
static int Submissions, Delivered, ExpectCancelBeforeDispatch, Buffered, InlineReads, Depth, MaxDepth;
static FILE_OBJECT TestFile, OtherFile;
static MDL TestMdl;
static HID_READ_STATE Read;
static PIRP Irp;

/* Real spin locks and events: the stop and the read run on two threads */
KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        ;
    return PASSIVE_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    (void)NewIrql;
    if (!__atomic_exchange_n(SpinLock, 0, __ATOMIC_RELEASE))
        HostFail("spin lock released while free");
}

VOID KeClearEvent(PRKEVENT Event)
{
    __atomic_store_n(&Event->Header.SignalState, 0, __ATOMIC_RELEASE);
}

LONG KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    (void)Increment;
    (void)Wait;
    return __atomic_exchange_n(&Event->Header.SignalState, 1, __ATOMIC_RELEASE);
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;
    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    (void)Timeout;
    __atomic_add_fetch(&Waits, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&Event->Header.SignalState, __ATOMIC_ACQUIRE))
        ;
    return STATUS_SUCCESS;
}

VOID IoReuseIrp(PIRP Request, NTSTATUS Status)
{
    if (__atomic_load_n(&Queued, __ATOMIC_ACQUIRE))
        HostFail("a queued request is reused");
    IoInitializeIrp(Request, Request->Size, Request->StackCount);
    Request->IoStatus.Status = Status;
}

static void Complete(PIRP Request, NTSTATUS Status)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Request);
    Request->IoStatus.Status = Status;
    if (Stack->CompletionRoutine(NULL, Request, Stack->Context) != STATUS_MORE_PROCESSING_REQUIRED)
        HostFail("the completion routine gave the request back");
}

static NTSTATUS NTAPI ReportCompletion(PDEVICE_OBJECT DeviceObject, PIRP Request, PVOID Context)
{
    BOOLEAN Deliver = HidReadBeginCompletion(Context, Request->IoStatus.Status);
    (void)DeviceObject;
    if (Deliver)
    {
        if (InParser)
        {
            __atomic_store_n(&InParser, 2, __ATOMIC_RELEASE);
            while (!__atomic_load_n(&Gate, __ATOMIC_ACQUIRE))
                ;
        }
        ++Delivered;
    }
    return HidReadEndCompletion(Context, Deliver);
}

BOOLEAN IoCancelIrp(PIRP Request)
{
    __atomic_add_fetch(&Cancellations, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&Request->Cancel, 1, __ATOMIC_RELEASE);
    if (__atomic_exchange_n(&Queued, 0, __ATOMIC_ACQ_REL))
    {
        Complete(Request, STATUS_CANCELLED);
        return TRUE;
    }
    return FALSE;
}

/* The lower driver completes inline when asked to, otherwise queues the request until it is completed or cancelled */
NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Request)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status = STATUS_PENDING;

    IoSetNextIrpStackLocation(Request);
    Stack = IoGetCurrentIrpStackLocation(Request);
    HOST_CHECK(DeviceObject == (PDEVICE_OBJECT)&Read && Request == Irp && Stack->MajorFunction == IRP_MJ_READ);
    HOST_CHECK(Stack->FileObject == &TestFile || Stack->FileObject == &OtherFile);
    HOST_CHECK(Stack->Parameters.Read.Length == 8 && Request->MdlAddress == &TestMdl);
    ++Submissions;
    if (++Depth > MaxDepth)
        MaxDepth = Depth;

    if (BeforeLower)
    {
        __atomic_store_n(&BeforeLower, 2, __ATOMIC_RELEASE);
        while (!__atomic_load_n(&Gate, __ATOMIC_ACQUIRE))
            ;
    }

    if (InlineReads || Buffered)
    {
        if (InlineReads)
            --InlineReads;
        Status = STATUS_SUCCESS;
        Complete(Request, Status);
    }
    else
    {
        if (__atomic_exchange_n(&Queued, 1, __ATOMIC_ACQ_REL))
            HostFail("the request is queued twice");
        if (__atomic_load_n(&Request->Cancel, __ATOMIC_ACQUIRE) && __atomic_exchange_n(&Queued, 0, __ATOMIC_ACQ_REL))
        {
            Status = STATUS_CANCELLED;
            Complete(Request, Status);
        }
        else if (ExpectCancelBeforeDispatch)
        {
            HostFail("the stop did not cancel the request before it reached the lower driver");
        }
        if (AfterQueue)
        {
            __atomic_store_n(&AfterQueue, 2, __ATOMIC_RELEASE);
            while (!__atomic_load_n(&Gate, __ATOMIC_ACQUIRE))
                ;
        }
    }
    --Depth;
    return Status;
}

static void Setup(int Started)
{
    memset(&Read, 0, sizeof(Read));
    Gate = BeforeLower = AfterQueue = InParser = StopDone = 0;
    Cancellations = Submissions = Delivered = Waits = 0;
    ExpectCancelBeforeDispatch = Buffered = InlineReads = 0;
    Depth = MaxDepth = Queued = 0;
    HidReadInitialize(&Read, (PDEVICE_OBJECT)&Read, ReportCompletion, &Read, 0);
    Read.Irp = Irp;
    if (Started)
        HOST_CHECK(!HidReadStart(&Read, &TestMdl, 8));
}

static void *OpenRead(void *Argument)
{
    (void)Argument;
    HOST_CHECK(HidReadOpen(&Read, &TestFile));
    HidReadSubmit(&Read);
    return NULL;
}

static void *CompleteRead(void *Argument)
{
    (void)Argument;
    HOST_CHECK(__atomic_exchange_n(&Queued, 0, __ATOMIC_ACQ_REL));
    Complete(Irp, STATUS_SUCCESS);
    return NULL;
}

static void *StopRead(void *Argument)
{
    (void)Argument;
    HOST_CHECK(HidReadBeginStop(&Read, NULL, FALSE));
    HOST_CHECK(!HidReadFinishStop(&Read));
    __atomic_store_n(&StopDone, 1, __ATOMIC_RELEASE);
    return NULL;
}

static int AtGate(void)
{
    return __atomic_load_n(&BeforeLower, __ATOMIC_ACQUIRE) == 2 || __atomic_load_n(&AfterQueue, __ATOMIC_ACQUIRE) == 2 ||
           __atomic_load_n(&InParser, __ATOMIC_ACQUIRE) == 2;
}

/* 1: stop before the request reaches the lower driver, 2: after it is queued, 3: while its report is parsed, 4: while it completes inline */
static void Race(int Mode)
{
    pthread_t Reader, Stopper;
    Setup(1);
    BeforeLower = Mode == 1 || Mode == 4;
    AfterQueue = Mode == 2;
    InParser = Mode == 3;
    ExpectCancelBeforeDispatch = Mode == 1;
    Buffered = Mode == 4;
    if (Mode == 3)
        OpenRead(NULL);
    pthread_create(&Reader, NULL, Mode == 3 ? CompleteRead : OpenRead, NULL);
    while (!AtGate())
        ;
    pthread_create(&Stopper, NULL, StopRead, NULL);
    while (!__atomic_load_n(&Waits, __ATOMIC_ACQUIRE))
        ;
    HOST_CHECK_MSG(!__atomic_load_n(&StopDone, __ATOMIC_ACQUIRE), "mode %d: stop returned before report processing or submission drained", Mode);
    __atomic_store_n(&Gate, 1, __ATOMIC_RELEASE);
    pthread_join(Reader, NULL);
    pthread_join(Stopper, NULL);
    HOST_CHECK(KeReadStateEvent(&Read.Idle) && !Read.Active && !Read.Submitting && !Read.InFlight && !Read.Resubmit);
    HOST_CHECK(!Read.Started && Read.File == &TestFile && !Read.Stops && !Queued);
    HOST_CHECK_MSG(Submissions == 1 && Cancellations == (Mode != 3) && Delivered == (Mode == 3),
                   "mode %d: submissions=%d cancellations=%d delivered=%d", Mode, Submissions, Cancellations, Delivered);
}

static void InlineAndReopen(void)
{
    Setup(0);
    HOST_CHECK(!HidReadOpen(&Read, &TestFile));
    HOST_CHECK(Read.File == &TestFile && !Submissions && !HidReadIsStarted(&Read));

    /* Reports completed inline are resubmitted in a loop, not by recursion */
    InlineReads = 8192;
    HOST_CHECK(HidReadStart(&Read, &TestMdl, 8));
    HidReadSubmit(&Read);
    HOST_CHECK(Delivered == 8192 && MaxDepth == 1 && Submissions == 8193 && Queued);
    HOST_CHECK(HidReadIsStarted(&Read));

    /* Only the file that opened the reads stops them; another file takes over once they are stopped */
    HOST_CHECK(!HidReadBeginStop(&Read, &OtherFile, FALSE));
    HOST_CHECK(HidReadBeginStop(&Read, &TestFile, FALSE));
    HOST_CHECK(!HidReadOpen(&Read, &OtherFile));
    HOST_CHECK(Cancellations == 1 && Submissions == 8193 && !Queued);
    HOST_CHECK(HidReadFinishStop(&Read));
    HidReadSubmit(&Read);
    HOST_CHECK(Read.File == &OtherFile && IoGetCurrentIrpStackLocation(Irp)->FileObject == &OtherFile && !Irp->Cancel && Queued);

    /* Two stops at once restart nothing until the device starts again */
    HOST_CHECK(HidReadBeginStop(&Read, NULL, FALSE));
    HOST_CHECK(HidReadBeginStop(&Read, &OtherFile, FALSE));
    HOST_CHECK(!HidReadOpen(&Read, &TestFile));
    HOST_CHECK(!HidReadFinishStop(&Read));
    HOST_CHECK(!HidReadFinishStop(&Read));
    HOST_CHECK(Read.File == &TestFile && KeReadStateEvent(&Read.Idle) && !Queued);
    HOST_CHECK(HidReadStart(&Read, &TestMdl, 8));
    HidReadSubmit(&Read);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->FileObject == &TestFile && !Irp->Cancel && Queued);

    /* A removed device opens no more */
    HOST_CHECK(HidReadBeginStop(&Read, NULL, TRUE));
    HOST_CHECK(!HidReadCanOpen(&Read) && !HidReadFinishStop(&Read));
    HOST_CHECK(!HidReadOpen(&Read, &OtherFile) && KeReadStateEvent(&Read.Idle) && !Queued);
}

int main(void)
{
    int Mode;
    Irp = HostAllocateIrp(1);
    for (Mode = 1; Mode <= 4; Mode++)
        Race(Mode);
    InlineAndReopen();
    return HOST_CHECK_DONE();
}
