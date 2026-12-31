/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When and how the callbacks run that a USB miniport requests for later
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define MINIPORT ((PVOID)Controller.Miniport)
#define LONG_CONTEXT 5000

/* What a miniport hands over: a pointer needs its alignment in the copy, too */
typedef struct _CONTEXT_DATA
{
    PULONG Counter;
    UCHAR Bytes[24];
} CONTEXT_DATA, *PCONTEXT_DATA;

static PKDPC Armed[256];
static LONGLONG DueTimes[256];
static ULONG ArmedCount;
static volatile LONG Running, Together, Runs;
static ULONG PortMask, ChainLength, Flushes;
static NTSTATUS ChainStatus;
static BOOLEAN IsStopping;

BOOLEAN NTAPI KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    HOST_CHECK(ArmedCount < RTL_NUMBER_OF(Armed) && CONTAINING_RECORD(Dpc, USBPORT_ASYNC_CALLBACK_DATA, AsyncTimerDpc) ==
               CONTAINING_RECORD(Timer, USBPORT_ASYNC_CALLBACK_DATA, AsyncTimer));
    DueTimes[ArmedCount] = DueTime.QuadPart;
    Armed[ArmedCount++] = Dpc;
    return FALSE;
}

static VOID RunDpc(PKDPC Dpc)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Dpc->DeferredRoutine(Dpc, Dpc->DeferredContext, NULL, NULL);
    HOST_CHECK(!HeldCount);
    KeLowerIrql(OldIrql);
}

static VOID FireAll(VOID)
{
    while (ArmedCount)
        RunDpc(Armed[--ArmedCount]);
}

static VOID SetEvent(PRKEVENT Event)
{
    Event->Header.SignalState = 1;
}

/* The timers expire while the driver waits for the callbacks */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount && !Timeout);
    HOST_CHECK_MSG(!((PKEVENT)Object)->Header.SignalState == !!ArmedCount, "%u timers are left, the event is %d",
                   (unsigned)ArmedCount, (int)((PKEVENT)Object)->Header.SignalState);
    IsStopping = TRUE;
    FireAll();
    HOST_CHECK(((PKEVENT)Object)->Header.SignalState);
    return STATUS_SUCCESS;
}

VOID KeFlushQueuedDpcs(VOID)
{
    HOST_CHECK(!ArmedCount);
    Flushes++;
}

static VOID Start(VOID)
{
    StartController(0, 12000);
    Controller.Extension.CommonExtension.SelfDevice = &Fdo;
    EventHook = SetEvent;
    ArmedCount = Runs = Flushes = 0;
    IsStopping = FALSE;
    USBPORT_InitializeAsyncCallbacks(&Controller.Extension);
}

static VOID NTAPI CountContext(PVOID MiniPortExtension, PVOID Context)
{
    PCONTEXT_DATA Data = Context;
    ULONG i;

    HOST_CHECK(MiniPortExtension == MINIPORT && KeGetCurrentIrql() == DISPATCH_LEVEL);
    HOST_CHECK(!((ULONG_PTR)Context % sizeof(PVOID)));
    for (i = 0; i < sizeof(Data->Bytes); i++)
        HOST_CHECK(Data->Bytes[i] == (UCHAR)(i + 1));
    (*Data->Counter)++;
}

/* The copy of a long context is more than a page long */
static VOID NTAPI CheckLongContext(PVOID MiniPortExtension, PVOID Context)
{
    PUCHAR Bytes = Context;
    ULONG i;

    for (i = 0; i < LONG_CONTEXT; i++)
        HOST_CHECK(Bytes[i] == (UCHAR)(i * 7));
    Runs++;
}

static VOID NTAPI CountRefused(PVOID MiniPortExtension, PVOID Context)
{
    HOST_CHECK_MSG(FALSE, "the callback of a refused request runs");
}

static VOID TestRequests(VOID)
{
    static const ULONG Times[] = { 0, 1, 10, 50, 429497, MAXULONG };
    static UCHAR LongContext[LONG_CONTEXT];
    ULONG i, Counter = 0, Port = 1;
    CONTEXT_DATA Data;

    Start();
    HOST_CHECK_MSG(USBPORT_RequestAsyncCallback(MINIPORT, 1, &Port, sizeof(Port), CountRefused) == STATUS_UNSUCCESSFUL && !ArmedCount,
                   "a controller that is not started takes a request, or does not say that it did not");
    USBPORT_AllowAsyncCallbacks(&Controller.Extension);

    for (i = 0; i < RTL_NUMBER_OF(Times); i++)
    {
        ULONG k;

        Data.Counter = &Counter;
        for (k = 0; k < sizeof(Data.Bytes); k++)
            Data.Bytes[k] = (UCHAR)(k + 1);
        HOST_CHECK(USBPORT_RequestAsyncCallback(MINIPORT, Times[i], &Data, sizeof(Data), CountContext) == STATUS_SUCCESS);
        HOST_CHECK_MSG(ArmedCount == i + 1 && DueTimes[i] == -(Times[i] * 10000LL + KeQueryTimeIncrement() - 1),
                       "a callback after %u ms comes after %lld ms", (unsigned)Times[i], (long long)(-DueTimes[i] / 10000));
        memset(&Data, 0xEE, sizeof(Data));
    }
    HOST_CHECK(PoolBlocks == RTL_NUMBER_OF(Times) && !Counter);
    FireAll();
    HOST_CHECK(Counter == RTL_NUMBER_OF(Times) && !PoolBlocks);

    for (i = 0; i < sizeof(LongContext); i++)
        LongContext[i] = (UCHAR)(i * 7);
    HOST_CHECK(USBPORT_RequestAsyncCallback(MINIPORT, 1, LongContext, sizeof(LongContext), CheckLongContext) == STATUS_SUCCESS);
    FireAll();
    HOST_CHECK(Runs == 1 && !PoolBlocks);

    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(USBPORT_RequestAsyncCallback(MINIPORT, 1, &Port, sizeof(Port), CountRefused) == STATUS_INSUFFICIENT_RESOURCES,
                   "the miniport does not hear that there was no memory for its callback");
    HostPoolFailAfter = -1;
    HOST_CHECK(USBPORT_RequestAsyncCallback(MINIPORT, 1, &Port, 0, CountRefused) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!ArmedCount && !PoolBlocks);
    USBPORT_StopAsyncCallbacks(&Controller.Extension);
}

/* A miniport keeps the ports that are being reset in a mask, without interlocked operations */
static VOID NTAPI FinishPort(PVOID MiniPortExtension, PVOID Context)
{
    ULONG Mask, i;

    if (InterlockedIncrement(&Running) > 1)
        InterlockedIncrement(&Together);
    Mask = PortMask;
    for (i = 0; i < 20; i++)
        sched_yield();
    PortMask = Mask & ~(1u << *(PULONG)Context);
    InterlockedDecrement(&Running);
    InterlockedIncrement(&Runs);
}

static void *RunOnProcessor(void *Dpc)
{
    RunDpc(Dpc);
    return NULL;
}

static VOID TestTwoProcessors(VOID)
{
    pthread_t Threads[2];
    ULONG Round, Port, Lost = 0;

    Start();
    USBPORT_AllowAsyncCallbacks(&Controller.Extension);
    for (Round = 0; Round < 200; Round++)
    {
        PortMask = 3;
        for (Port = 0; Port < 2; Port++)
            USBPORT_RequestAsyncCallback(MINIPORT, 50, &Port, sizeof(Port), FinishPort);
        HOST_CHECK(ArmedCount == 2);
        ArmedCount = 0;
        for (Port = 0; Port < 2; Port++)
            pthread_create(&Threads[Port], NULL, RunOnProcessor, Armed[Port]);
        for (Port = 0; Port < 2; Port++)
            pthread_join(Threads[Port], NULL);
        if (PortMask)
            Lost++;
    }
    HOST_CHECK(Runs == 400);
    HOST_CHECK_MSG(!Together && !Lost, "%d callbacks ran at the same time as another, %u ports stay in reset for ever", (int)Together,
                   (unsigned)Lost);
    USBPORT_StopAsyncCallbacks(&Controller.Extension);
    HOST_CHECK(!PoolBlocks);
}

/* A reset that is not over yet asks for another callback from within its callback */
static VOID NTAPI AskAgain(PVOID MiniPortExtension, PVOID Context)
{
    Runs++;
    if (ChainLength)
    {
        ChainLength--;
        ChainStatus = USBPORT_RequestAsyncCallback(MiniPortExtension, 10, Context, sizeof(ULONG), AskAgain);
        HOST_CHECK_MSG(ChainStatus == (IsStopping ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS), "a request from a callback returns %08x",
                       (unsigned)ChainStatus);
    }
}

static VOID TestStop(VOID)
{
    ULONG Port = 1, i;

    Start();
    USBPORT_StopAsyncCallbacks(&Controller.Extension);
    USBPORT_AllowAsyncCallbacks(&Controller.Extension);
    IsStopping = FALSE;

    ChainLength = 5;
    HOST_CHECK(USBPORT_RequestAsyncCallback(MINIPORT, 10, &Port, sizeof(Port), AskAgain) == STATUS_SUCCESS);
    for (i = 0; i < 6; i++)
    {
        HOST_CHECK(ArmedCount == 1 && Runs == i);
        RunDpc(Armed[--ArmedCount]);
    }
    HOST_CHECK(!ArmedCount && Runs == 6 && !PoolBlocks);

    /* The stop comes back after all callbacks, although each of them asks for one more */
    for (i = 1; i <= 3; i++)
    {
        IsStopping = FALSE;
        Runs = Flushes = 0;
        ChainLength = 100;
        for (Port = 0; Port < i; Port++)
            USBPORT_RequestAsyncCallback(MINIPORT, 10, &Port, sizeof(Port), AskAgain);
        USBPORT_StopAsyncCallbacks(&Controller.Extension);
        HOST_CHECK_MSG(Runs == (LONG)i && !ArmedCount && !PoolBlocks, "%d of %u callbacks ran before the stop came back", (int)Runs, (unsigned)i);
        HOST_CHECK_MSG(Flushes == 1, "the last callback can still use the extension of a controller that is gone");
        USBPORT_RequestAsyncCallback(MINIPORT, 10, &Port, sizeof(Port), AskAgain);
        HOST_CHECK(!ArmedCount && !PoolBlocks);
        USBPORT_StopAsyncCallbacks(&Controller.Extension);
        USBPORT_AllowAsyncCallbacks(&Controller.Extension);
    }
    USBPORT_StopAsyncCallbacks(&Controller.Extension);
}

/* The length with the header in front is more than a SIZE_T holds */
static VOID TestLongestContext(VOID)
{
    ULONG Port = 1;
    NTSTATUS Status;

    Start();
    USBPORT_AllowAsyncCallbacks(&Controller.Extension);
    _SEH2_TRY
    {
        Status = USBPORT_RequestAsyncCallback(MINIPORT, 1, &Port, MAXULONG_PTR - 8, CountRefused);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK_MSG(Status == STATUS_INTEGER_OVERFLOW, "a context without an end gives %08x", (unsigned)Status);
}

int main(void)
{
    HostPoolFailAfter = -1;
    TestRequests();
    TestTwoProcessors();
    TestStop();
    CheckLockOrder();
    TestLongestContext();
    return HOST_CHECK_DONE();
}
