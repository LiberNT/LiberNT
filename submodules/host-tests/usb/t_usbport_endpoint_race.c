/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Two processors at one USB endpoint: deletion, reset of the controller, turned away calls, the pipe list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include <pseh/pseh2.h>

static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipes[2];
static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static PUSBPORT_ENDPOINT Endpoint, Other;

/* Which of the two processors this thread is, and how far each of them is */
static _Thread_local BOOLEAN IsSecond;
static volatile LONG FirstReady, SecondReady, FirstDone, SecondDone, Faulted;

static VOID Start(VOID)
{
    ULONG i;

    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
        InitPipe(&Pipes[i], USB_ENDPOINT_TYPE_INTERRUPT, 0x81 + i, 8, 8);
    Endpoint = OpenEndpointOf(&Device, &Pipes[0]);
    Other = OpenEndpointOf(&Device, &Pipes[1]);
    FirstReady = SecondReady = FirstDone = SecondDone = Faulted = 0;
}

static VOID Set(volatile LONG *Flag)
{
    __atomic_store_n(Flag, 1, __ATOMIC_SEQ_CST);
}

static BOOLEAN IsSet(volatile LONG *Flag)
{
    return __atomic_load_n(Flag, __ATOMIC_SEQ_CST) != 0;
}

static VOID WaitForEither(volatile LONG *Flag, volatile LONG *Alternative)
{
    while (!IsSet(Flag) && !IsSet(Alternative))
        sched_yield();
}

static pthread_t RunSecond(void *(*Routine)(void *))
{
    pthread_t Thread;

    if (pthread_create(&Thread, NULL, Routine, NULL))
        HostFail("no thread");
    return Thread;
}

/* The interrupt's call has taken a state change off the list when the worker thread closes and deletes that endpoint */
static VOID StopAtEndpointLock(PKSPIN_LOCK Lock)
{
    if (IsSecond && Lock == &Endpoint->EndpointSpinLock && !IsSet(&SecondReady))
    {
        Set(&SecondReady);
        WaitForEither(&FirstReady, &FirstDone);
    }
}

static VOID LetSecondGoOn(VOID)
{
    Set(&FirstReady);
    WaitForEither(&SecondDone, &Faulted);
}

static void *StateChangeCall(void *Argument)
{
    IsSecond = TRUE;
    _SEH2_TRY
    {
        NextFrame();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Set(&Faulted);
    }
    _SEH2_END;
    Set(&SecondDone);
    return NULL;
}

static VOID TestDeletedWhileChanging(VOID)
{
    pthread_t Second;

    Start();
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    AcquireHook = StopAtEndpointLock;
    WaitHook = LetSecondGoOn;
    Second = RunSecond(StateChangeCall);
    WaitForEither(&SecondReady, &SecondDone);

    InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_NUKE);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    USBPORT_WorkerThreadHandler(&Fdo);
    Set(&FirstDone);
    pthread_join(Second, NULL);
    HOST_CHECK_MSG(!IsSet(&Faulted), "the call used the endpoint after the worker thread had deleted it");
    AcquireHook = NULL;
    WaitHook = NULL;
    if (IsSet(&Faulted))
        return;
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(CountList(&Extension->EndpointList) == 1 && PoolBlocks == 1 && Buffers == 1, "the endpoint was never deleted");
    HOST_CHECK(Extension->IsrDpcHandlerCounter == -1 && IsListEmpty(&Extension->EndpointClosedList));
}

/* The controller's memory is cleared once all endpoints are given up; a miniport call under way has to end before */
static VOID SecondBlocks(PKSPIN_LOCK Lock)
{
    if (IsSecond && Lock == &Extension->MiniportSpinLock)
        Set(&SecondReady);
}

static void *NukeAll(void *Argument)
{
    IsSecond = TRUE;
    USBPORT_NukeAllEndpoints(&Fdo);
    Set(&SecondDone);
    return NULL;
}

static VOID TestNukedDuringCall(VOID)
{
    pthread_t Second;
    KIRQL OldIrql;

    Start();
    AcquireHook = SecondBlocks;
    KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
    Second = RunSecond(NukeAll);
    WaitForEither(&SecondReady, &SecondDone);
    HOST_CHECK_MSG(!IsSet(&SecondDone), "the controller can be reset under a miniport call");
    KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
    pthread_join(Second, NULL);
    AcquireHook = NULL;
    HOST_CHECK((Endpoint->Flags & ENDPOINT_FLAG_NUKE) && (Other->Flags & ENDPOINT_FLAG_NUKE));
}

/* A call that finds the state changes locked goes away; the endpoint it came for still has to be visited */
static BOOLEAN TurnedAway;

static VOID RunCallWhileLocked(PKSPIN_LOCK Lock)
{
    if (Lock != &Extension->EpStateChangeSpinLock || Extension->IsrDpcHandlerCounter != 0)
        return;
    AcquireHook = NULL;
    TurnedAway = TRUE;
    USBPORT_InvalidateEndpointHandler(&Fdo, Other, INVALIDATE_ENDPOINT_WORKER_DPC);
    HostRunDpc(&Extension->WorkerRequestDpc);
    Signals = 0;
    AcquireHook = NULL;
}

static VOID CheckVisited(const char *Name)
{
    AcquireHook = NULL;
    HOST_CHECK_MSG(!Other->WorkerLink.Flink || Signals, "%s: an endpoint waits on the worker's list and nobody was woken", Name);
}

static VOID NoFrame(VOID)
{
}

static VOID TestTurnedAway(VOID)
{
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus;

    Start();
    InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_NUKE);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    Work(Endpoint);
    HOST_CHECK(Extension->EndpointClosedList.Flink == &Endpoint->CloseLink);
    RemoveEntryList(&Endpoint->WorkerLink);
    Endpoint->WorkerLink.Flink = Endpoint->WorkerLink.Blink = NULL;
    AcquireHook = RunCallWhileLocked;
    USBPORT_FlushClosedEndpointList(&Fdo);
    HOST_CHECK(CountList(&Extension->EndpointList) == 1);
    CheckVisited("deleting an endpoint");

    Start();
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 8, 8);
    WaitHook = NoFrame;
    TurnedAway = FALSE;
    AcquireHook = RunCallWhileLocked;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_TIMEOUT);
    HOST_CHECK(TurnedAway);
    CheckVisited("an endpoint that could not be opened");
}

/* Two processors visit an endpoint at the same time: the one that is turned away leaves its visit to the worker thread */
#define ROUNDS 2000
static volatile LONG Round, SecondRound;

static void *VisitWithFirst(void *Argument)
{
    LONG i;

    for (i = 1; i <= ROUNDS; i++)
    {
        while (__atomic_load_n(&Round, __ATOMIC_SEQ_CST) < i)
            sched_yield();
        Work(Endpoint);
        __atomic_store_n(&SecondRound, i, __ATOMIC_SEQ_CST);
    }
    return NULL;
}

static VOID TestVisitedTogether(VOID)
{
    ULONG Lost = 0, Turned = 0;
    pthread_t Second;
    LONG i;

    Start();
    Round = SecondRound = 0;
    Second = RunSecond(VisitWithFirst);
    for (i = 1; i <= ROUNDS; i++)
    {
        Signals = 0;
        Calls[0] = 0;
        __atomic_store_n(&Round, i, __ATOMIC_SEQ_CST);
        Work(Endpoint);
        while (__atomic_load_n(&SecondRound, __ATOMIC_SEQ_CST) < i)
            sched_yield();
        if (!(Endpoint->Flags & ENDPOINT_FLAG_VISIT))
            continue;
        Turned++;
        Lost += !Signals;
        USBPORT_WorkerThreadHandler(&Fdo);
        Lost += (Endpoint->Flags & ENDPOINT_FLAG_VISIT) || !Endpoint->WorkerLink.Flink;
        USBPORT_WorkerThreadHandler(&Fdo);
        Lost += Endpoint->WorkerLink.Flink != NULL;
    }
    pthread_join(Second, NULL);
    HOST_CHECK_MSG(!Lost, "%u of %u visits were forgotten", (unsigned)Lost, (unsigned)Turned);
    HOST_CHECK(Endpoint->LockCounter == -1 && !Endpoint->TimeoutPin);
}

/* One function of a device selects an interface while another one sends a transfer: the pipe under the reader goes away */
static PUSBPORT_PIPE_HANDLE Removed;

static BOOLEAN RemoveUnderReader(PVOID Address)
{
    if ((ULONG_PTR)Address - (ULONG_PTR)Removed >= PAGE_SIZE || IsSet(&FirstReady))
        return FALSE;
    mprotect(Removed, PAGE_SIZE, PROT_READ | PROT_WRITE);
    Set(&FirstReady);
    WaitForEither(&SecondReady, &SecondDone);
    return TRUE;
}

static VOID SecondTakesLock(PKSPIN_LOCK Lock)
{
    if (IsSecond)
        Set(&SecondReady);
}

static void *RemovePipe(void *Argument)
{
    IsSecond = TRUE;
    WaitForEither(&FirstReady, &FirstDone);
    USBPORT_RemovePipeHandle(&Device, Removed);
    Set(&SecondDone);
    return NULL;
}

static VOID TestPipeRemovedUnderReader(VOID)
{
    USBPORT_PIPE_HANDLE First, Last;
    BOOLEAN Found = FALSE;
    pthread_t Second;

    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    FirstReady = SecondReady = FirstDone = SecondDone = Faulted = 0;
    Removed = mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    USBPORT_AddPipeHandle(&Device, &First);
    USBPORT_AddPipeHandle(&Device, Removed);
    USBPORT_AddPipeHandle(&Device, &Last);
    mprotect(Removed, PAGE_SIZE, PROT_NONE);
    AcquireHook = SecondTakesLock;
    HostFaultHook = RemoveUnderReader;
    Second = RunSecond(RemovePipe);
    _SEH2_TRY
    {
        Found = USBPORT_ValidatePipeHandle(&Device, &Last);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Set(&Faulted);
    }
    _SEH2_END;
    Set(&FirstDone);
    pthread_join(Second, NULL);
    HostFaultHook = NULL;
    AcquireHook = NULL;
    HOST_CHECK(IsSet(&FirstReady));
    HOST_CHECK_MSG(Found && !IsSet(&Faulted), "an open pipe was not found because another one was closed meanwhile");
    HOST_CHECK(CountList(&Device.PipeHandleList) == 2 && !USBPORT_ValidatePipeHandle(&Device, Removed));
}

int main(void)
{
    TestDeletedWhileChanging();
    TestNukedDuringCall();
    TestTurnedAway();
    TestVisitedTogether();
    TestPipeRemovedUnderReader();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
