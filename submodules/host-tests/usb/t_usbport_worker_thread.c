/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The worker thread of a USB controller from its start to its end, with the requests of other processors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define THREAD_HANDLE ((HANDLE)(ULONG_PTR)0x80000124)
#define SPINS 3000000

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static NTSTATUS CreateStatus;
static ULONG Creates, Closes, Joins, Checks;
static volatile ULONG SeenSignals;
static PKSTART_ROUTINE StartRoutine;
static PVOID StartContext;
static pthread_t Thread;
static _Thread_local BOOLEAN IsWorker;

/* The thread stops at one of the places where another processor can come in between, until that one is through */
static volatile LONG Place, StopPlace, IsStopped, IsIdle, IsRequested, IsLost, IsEnded;

static VOID Pass(VOID)
{
    ULONG Spins = 0;

    if (!IsWorker || Place++ != StopPlace)
        return;
    IsStopped = TRUE;
    __sync_synchronize();
    while (!IsRequested)
    {
        sched_yield();
        if (++Spins == 20000000)
            HostFail("nobody asks for anything");
    }
}

static VOID PassLock(PKSPIN_LOCK Lock)
{
    Pass();
}

static void *RunThread(void *Unused)
{
    IsWorker = TRUE;
    StartRoutine(StartContext);
    return NULL;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !ProcessHandle && !ClientId && (DesiredAccess & SYNCHRONIZE));
    HOST_CHECK_MSG(ObjectAttributes && (ObjectAttributes->Attributes & OBJ_KERNEL_HANDLE),
                   "the handle belongs to the process that starts the controller");
    Creates++;
    if (!NT_SUCCESS(CreateStatus))
        return CreateStatus;
    StartRoutine = Routine;
    StartContext = Context;
    *ThreadHandle = THREAD_HANDLE;
    if (pthread_create(&Thread, NULL, RunThread, NULL))
        HostFail("no thread");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS ExitStatus)
{
    HOST_CHECK(IsWorker && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount && ExitStatus == STATUS_SUCCESS);
    IsEnded = TRUE;
    pthread_exit(NULL);
}

NTSTATUS NTAPI ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Handle == THREAD_HANDLE && !Alertable && !Timeout && !Closes);
    IsRequested = TRUE;
    pthread_join(Thread, NULL);
    Joins++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == THREAD_HANDLE && Joins);
    Closes++;
    return STATUS_SUCCESS;
}

VOID NTAPI KeClearEvent(PRKEVENT Event)
{
    HOST_CHECK(Event == &Extension->WorkerThreadEvent);
    /* With the lock of the event held no other processor comes in between */
    if (!HeldCount)
        Pass();
    SeenSignals = Signals;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;
    ULONG Spins = 0;

    HOST_CHECK(Event == &Extension->WorkerThreadEvent && IsWorker && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount && !Timeout);
    HOST_CHECK(WaitMode == KernelMode && !Alertable);
    Pass();
    while (__atomic_load_n(&Signals, __ATOMIC_ACQUIRE) == SeenSignals)
    {
        IsIdle = TRUE;
        sched_yield();
        if (Extension->Flags & USBPORT_FLAG_WORKER_THREAD_EXIT && ++Spins == SPINS)
        {
            IsLost = TRUE;
            pthread_exit(NULL);
        }
    }
    IsIdle = FALSE;
    if (Event->Header.Type == SynchronizationEvent)
        SeenSignals = Signals;
    Pass();
    return STATUS_SUCCESS;
}

static VOID NTAPI CountCheck(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("CheckController");
    Checks++;
}

static VOID Start(VOID)
{
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    Interface.Packet.CheckController = CountCheck;
    CreateStatus = STATUS_SUCCESS;
    Creates = Closes = Joins = Checks = SeenSignals = 0;
    Place = 0;
    StopPlace = -1;
    IsStopped = IsIdle = IsRequested = IsLost = IsEnded = FALSE;
}

/* The thread leaves IsIdle before it takes the signal, so the signal is looked at first */
static BOOLEAN IsAsleep(VOID)
{
    return SeenSignals == __atomic_load_n(&Signals, __ATOMIC_ACQUIRE) && IsIdle;
}

/* The thread has come to the place where it stops, or it sleeps and will not come there */
static VOID WaitForPlace(VOID)
{
    ULONG Spins = 0;

    while (!IsStopped && !IsAsleep())
    {
        sched_yield();
        if (++Spins == 20000000)
            HostFail("the thread neither runs nor sleeps");
    }
}

/* The thread sleeps and has seen every signal */
static VOID WaitUntilIdle(VOID)
{
    ULONG Spins = 0;

    while (!IsAsleep())
    {
        sched_yield();
        if (++Spins == 20000000)
            HostFail("the thread does not go to sleep");
    }
}

static VOID CheckEnd(const char *Name, ULONG Number)
{
    HOST_CHECK_MSG(!IsLost, "%s at place %u: the thread sleeps for good, it was asked to end", Name, (unsigned)Number);
    HOST_CHECK(Joins == 1 && Closes == 1 && !Extension->WorkerThreadHandle);
    HOST_CHECK(!(Extension->Flags & USBPORT_FLAG_WORKER_THREAD_EXIT));
}

static VOID TestLife(VOID)
{
    ULONG i;

    /* No thread */
    Start();
    USBPORT_StopWorkerThread(&Fdo);
    HOST_CHECK(!Signals && !Joins && !Closes && !(Extension->Flags & USBPORT_FLAG_WORKER_THREAD_EXIT));
    CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(USBPORT_CreateWorkerThread(&Fdo) == STATUS_INSUFFICIENT_RESOURCES && Creates == 1);
    USBPORT_StopWorkerThread(&Fdo);
    HOST_CHECK(!Joins && !Closes);

    /* The controller is stopped and started again */
    for (i = 0; i < 3; i++)
    {
        Start();
        HOST_CHECK(USBPORT_CreateWorkerThread(&Fdo) == STATUS_SUCCESS);
        HOST_CHECK(Extension->WorkerThreadHandle == THREAD_HANDLE);
        WaitUntilIdle();
        HOST_CHECK_MSG(!Checks, "the thread runs before it is asked to");
        USBPORT_SignalWorkerThread(&Fdo);
        WaitUntilIdle();
        HOST_CHECK(Checks == 1);
        USBPORT_SignalWorkerThread(&Fdo);
        WaitUntilIdle();
        HOST_CHECK(Checks == 2);
        USBPORT_StopWorkerThread(&Fdo);
        CheckEnd("a sleeping thread", 0);
        HOST_CHECK(Checks == 2);
        USBPORT_StopWorkerThread(&Fdo);
        HOST_CHECK(Joins == 1 && Closes == 1);
    }
}

/* The thread is so fast that it has run before the one that wakes it goes on */
static VOID LetThreadRun(VOID)
{
    ULONG Spins = 0;

    while (!IsWorker && !IsEnded && !IsAsleep())
    {
        sched_yield();
        if (++Spins == 20000000)
            HostFail("the thread does not go to sleep");
    }
}

static VOID TestFastThread(VOID)
{
    Start();
    HOST_CHECK(USBPORT_CreateWorkerThread(&Fdo) == STATUS_SUCCESS);
    WaitUntilIdle();
    SignalHook = LetThreadRun;
    USBPORT_StopWorkerThread(&Fdo);
    SignalHook = NULL;
    CheckEnd("a fast thread", 0);
    HOST_CHECK(!Checks);
}

/* The controller is stopped at every place of a run */
static VOID TestStop(VOID)
{
    ULONG Number;

    for (Number = 0;; Number++)
    {
        Start();
        StopPlace = Number;
        AcquireHook = PassLock;
        HOST_CHECK(USBPORT_CreateWorkerThread(&Fdo) == STATUS_SUCCESS);
        USBPORT_SignalWorkerThread(&Fdo);
        WaitForPlace();
        USBPORT_StopWorkerThread(&Fdo);
        CheckEnd("a run", Number);
        AcquireHook = NULL;
        if (!IsStopped)
            break;
    }
    HOST_CHECK_MSG(Number > 5, "a run has only %u places", (unsigned)Number);
}

/* Another processor lists the endpoint and asks for a run at every place of a run */
static VOID TestSignal(VOID)
{
    USBPORT_DEVICE_HANDLE Device;
    USBPORT_PIPE_HANDLE Pipe;
    PUSBPORT_ENDPOINT Endpoint;
    ULONG Number;

    for (Number = 0;; Number++)
    {
        Start();
        InitDevice(&Device, UsbFullSpeed, 1);
        InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 64, 0);
        Endpoint = OpenEndpointOf(&Device, &Pipe);
        StopPlace = Number;
        AcquireHook = PassLock;
        HOST_CHECK(USBPORT_CreateWorkerThread(&Fdo) == STATUS_SUCCESS);
        USBPORT_SignalWorkerThread(&Fdo);
        WaitForPlace();
        AcquireHook = NULL;
        /* The place can be inside of the lock that the list needs */
        if (!Extension->EndpointListSpinLock)
            InsertTailList(&Extension->WorkerList, &Endpoint->WorkerLink);
        else
            Endpoint = NULL;
        USBPORT_SignalWorkerThread(&Fdo);
        IsRequested = TRUE;
        WaitUntilIdle();
        HOST_CHECK_MSG(!Endpoint || (!Endpoint->WorkerLink.Flink && !strcmp(Calls, "poll ")), "place %u: the endpoint is not visited, \"%s\"",
                       (unsigned)Number, Calls);
        HOST_CHECK_MSG(IsListEmpty(&Extension->WorkerList) && Checks, "place %u: the request is lost", (unsigned)Number);
        USBPORT_StopWorkerThread(&Fdo);
        CheckEnd("a request", Number);
        if (!IsStopped)
            break;
    }
    HOST_CHECK(Number > 5);
}

static VOID TestRun(VOID)
{
    USBPORT_DEVICE_HANDLE Device;
    USBPORT_PIPE_HANDLE Pipes[3];
    PUSBPORT_ENDPOINT Endpoints[3];
    ULONG i;

    /* A suspended controller is not asked how it is */
    Start();
    InitDevice(&Device, UsbFullSpeed, 1);
    for (i = 0; i < 3; i++)
    {
        InitPipe(&Pipes[i], USB_ENDPOINT_TYPE_BULK, 0x81 + i, 64, 0);
        Endpoints[i] = OpenEndpointOf(&Device, &Pipes[i]);
    }
    Checks = 0;
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK(Checks == 1 && !Signals);
    CHECK_CALLS("", "a run with nothing to do");
    InterlockedOr((PLONG)&Extension->Flags, USBPORT_FLAG_HC_SUSPEND);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK(Checks == 1);
    InterlockedAnd((PLONG)&Extension->Flags, ~USBPORT_FLAG_HC_SUSPEND);

    /* Every endpoint on the list is visited once, a removed one is closed and deleted in the same run */
    USBPORT_InvalidateEndpointHandler(&Fdo, NULL, INVALIDATE_ENDPOINT_WORKER_THREAD);
    USBPORT_WorkerThreadHandler(&Fdo);
    CHECK_CALLS("poll poll poll ", "three endpoints");
    HOST_CHECK(IsListEmpty(&Extension->WorkerList) && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    SetStateOf(Endpoints[1], USBPORT_ENDPOINT_REMOVE);
    NextFrame();
    Calls[0] = 0;
    USBPORT_WorkerThreadHandler(&Fdo);
    CHECK_CALLS("poll close-last ", "a removed endpoint");
    HOST_CHECK(CountList(&Extension->EndpointList) == 2 && IsListEmpty(&Extension->EndpointClosedList));
}

/* The root hub is started by the thread, and not before the controller runs */
static VOID TestRootHub(VOID)
{
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        Start();
        Extension->MiniPortFlags = (i & 1) ? USBPORT_MPFLAG_INTERRUPTS_ENABLED : 0;
        Extension->Flags |= (i & 2) ? USBPORT_FLAG_RH_INIT_CALLBACK : 0;
        Extension->RHInitCallBackLock = 1;
        HOST_CHECK(USBPORT_CreateWorkerThread(&Fdo) == STATUS_SUCCESS);
        USBPORT_SignalWorkerThread(&Fdo);
        WaitUntilIdle();
        HOST_CHECK_MSG(Extension->RHInitCallBackLock == (i != 3) && !!(Extension->Flags & USBPORT_FLAG_RH_INIT_CALLBACK) == (i == 2),
                       "case %u: the root hub lock is %u", (unsigned)i, (unsigned)Extension->RHInitCallBackLock);
        HOST_CHECK(Checks == 1);
        USBPORT_StopWorkerThread(&Fdo);
        CheckEnd("the root hub", i);
    }
}

int main(void)
{
    TestLife();
    TestFastThread();
    TestStop();
    TestSignal();
    TestRun();
    TestRootHub();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
