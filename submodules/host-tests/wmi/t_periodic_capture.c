/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A periodic capture is freed only after the work it queued has let go of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ucontext.h>
#include "ntos/ex/exrundown.c"
#include "ntos/wmi/etwenable.c"
#include <hostrt.h>

#define LOGGER 5

static const GUID Provider = { 0x1c95126e, 0x7eea, 0x49a9, { 0xa3, 0xfe, 0xa3, 0x78, 0xb0, 0x3d, 0xdb, 0x4d } };
static ucontext_t Main, Worker;
static UCHAR Stack[128 * 1024] __attribute__((aligned(64)));
static PWORK_QUEUE_ITEM Queued;
static PKTIMER Timer;
static PKDPC TimerDpc;
static volatile LONG *PauseAfter;
static BOOLEAN Paused, WorkerDone;
static ULONG Waits, Captures, Cancels, Queues;

ULONG EtwpLoggerIdFromTraceHandle(ULONG64 TraceHandle) { return (ULONG)TraceHandle; }
NTSTATUS EtwpQueryLoggerById(ULONG LoggerId, struct _WMI_LOGGER_INFORMATION *Information, PULONG EventsLogged) { return STATUS_SUCCESS; }
NTSTATUS EtwpCheckControlAccess(KPROCESSOR_MODE PreviousMode, BOOLEAN KernelLogger) { return STATUS_SUCCESS; }
VOID NTAPI EtwpEnableProvider(LPCGUID ProviderId, LPCGUID SourceId, ULONG ControlCode, ULONG LoggerId, UCHAR Level,
                              ULONGLONG MatchAnyKeyword, ULONGLONG MatchAllKeyword, PEVENT_FILTER_DESCRIPTOR FilterData) { }
NTSTATUS EtwpWaitForRegistrations(LPCGUID ProviderId, ULONG Timeout, KPROCESSOR_MODE PreviousMode) { return STATUS_SUCCESS; }

VOID EtwpNotifyRegistrations(LPCGUID ProviderId, ULONG ControlCode, const ETW_SESSION_ENABLE *Session)
{
    HOST_CHECK(IsEqualGUID(ProviderId, &Provider) && Session->LoggerId == LOGGER);
    Captures += ControlCode == EVENT_CONTROL_CODE_CAPTURE_STATE;
}

BOOLEAN NTAPI KeSetTimerEx(PKTIMER NewTimer, LARGE_INTEGER DueTime, LONG Period, PKDPC Dpc)
{
    HOST_CHECK(DueTime.QuadPart < 0 && Period > 0);
    Timer = NewTimer;
    TimerDpc = Dpc;
    return FALSE;
}

BOOLEAN NTAPI KeCancelTimer(PKTIMER OldTimer)
{
    Cancels++;
    if (Timer == OldTimer)
        Timer = NULL;
    return TRUE;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    HOST_CHECK(Queued == NULL);
    Queued = WorkItem;
    Queues++;
}

/* The worker stops right after the store that says it is done, which the next timer tick may already act on */
LONG _InterlockedExchange(LONG volatile *Target, LONG Value)
{
    LONG Old = __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);

    if (Target == PauseAfter)
    {
        PauseAfter = NULL;
        Paused = TRUE;
        swapcontext(&Worker, &Main);
    }
    return Old;
}

/* Whoever stops the capture sleeps here, and the paused worker goes on */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    Waits++;
    HOST_CHECK(Paused && !WorkerDone && !KeReadStateEvent(Object));
    if (Paused && !WorkerDone)
        swapcontext(&Main, &Worker);
    HOST_CHECK(WorkerDone && KeReadStateEvent(Object));
    return STATUS_SUCCESS;
}

static VOID Work(VOID)
{
    PWORK_QUEUE_ITEM WorkItem = Queued;

    Queued = NULL;
    WorkItem->WorkerRoutine(WorkItem->Parameter);
    WorkerDone = TRUE;
}

static VOID Tick(VOID)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    TimerDpc->DeferredRoutine(TimerDpc, TimerDpc->DeferredContext, NULL, NULL);
    KeLowerIrql(OldIrql);
}

static NTSTATUS SetCapture(ULONG Seconds)
{
    UCHAR Buffer[FIELD_OFFSET(ETW_PERIODIC_CAPTURE_INFO, Providers) + sizeof(GUID)] __attribute__((aligned(8)));
    PETW_PERIODIC_CAPTURE_INFO Info = (PVOID)Buffer;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Info->TraceHandle = LOGGER;
    Info->FrequencyInSeconds = Seconds;
    Info->ProviderCount = Seconds != 0;
    RtlCopyMemory(Info->Providers, &Provider, sizeof(Provider));
    return EtwpSetPeriodicCapture(Info, FIELD_OFFSET(ETW_PERIODIC_CAPTURE_INFO, Providers) + Info->ProviderCount * sizeof(GUID),
                                  KernelMode);
}

int main(void)
{
    ETW_ENABLE_GUID_INFO Enable = { 0 };
    PETWP_PERIODIC_CAPTURE Capture;
    ULONG Freed;

    EtwpInitializeEnable();
    Enable.ProviderId = Provider;
    Enable.TraceHandle = LOGGER;
    Enable.ControlCode = EVENT_CONTROL_CODE_ENABLE_PROVIDER;
    HOST_CHECK(EtwpEnableGuid(&Enable, sizeof(Enable), KernelMode) == STATUS_SUCCESS);

    /* A tick while the work of the one before is still queued adds nothing */
    HOST_CHECK(SetCapture(ETW_PERIODIC_CAPTURE_MINIMUM_SECONDS) == STATUS_SUCCESS);
    Capture = EtwpPeriodicCaptures[LOGGER];
    HOST_CHECK(Capture != NULL && Timer == &Capture->Timer && TimerDpc == &Capture->Dpc);
    Tick();
    Tick();
    HOST_CHECK(Queued == &Capture->WorkItem && Queues == 1);
    Work();
    HOST_CHECK(Captures == 1 && Capture->WorkQueued == 0);

    /* Ended while the worker is between its last store and its return: the memory stays until it let go */
    Tick();
    HOST_CHECK(Queues == 2);
    WorkerDone = FALSE;
    PauseAfter = &Capture->WorkQueued;
    getcontext(&Worker);
    Worker.uc_stack.ss_sp = Stack;
    Worker.uc_stack.ss_size = sizeof(Stack);
    Worker.uc_link = &Main;
    makecontext(&Worker, Work, 0);
    swapcontext(&Main, &Worker);
    HOST_CHECK(Paused && !WorkerDone && Capture->WorkQueued == 0 && Captures == 2);
    Freed = HostPoolFrees;
    HOST_CHECK(SetCapture(0) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Waits == 1 && WorkerDone, "the capture was freed under its worker");
    HOST_CHECK(HostPoolFrees == Freed + 1 && Cancels == 1 && Timer == NULL && EtwpPeriodicCaptures[LOGGER] == NULL);

    /* With nothing queued the end does not wait, and a logger that stops takes its capture along */
    HOST_CHECK(SetCapture(ETW_PERIODIC_CAPTURE_MINIMUM_SECONDS) == STATUS_SUCCESS);
    EtwpLoggerStopped(LOGGER);
    HOST_CHECK(Waits == 1 && Cancels == 2 && EtwpPeriodicCaptures[LOGGER] == NULL);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
