/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program's GPU call made while an engine is being reset waits for the reset instead of failing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

typedef enum _RESET_END
{
    ResetReopens,
    ResetLeavesClosed,
    ResetFailsAdapter
} RESET_END;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE Device;
static RESET_END Ends[4];
static ULONG ResetCount, ResetIndex, Begins, MutexWaits, Delays;
static BOOLEAN ResetOwnsMutex, CallbackHeld, RemoveWhileWaiting, Terminating, EndResetOnRefusal;

PETHREAD NTAPI
PsGetCurrentThread(VOID)
{
    return (PETHREAD)(ULONG_PTR)0x1000;
}

BOOLEAN NTAPI
PsIsThreadTerminating(PETHREAD Thread)
{
    HOST_CHECK(Thread == PsGetCurrentThread());
    return Terminating;
}

static VOID
StartNextReset(VOID)
{
    HOST_CHECK(!ResetOwnsMutex);
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);
    if (ResetIndex >= ResetCount)
        return;
    Adapter.KmdExclusiveMutex.Header.SignalState = 0;
    Adapter.KmdCallsBlocked = 1;
    ResetOwnsMutex = TRUE;
}

static VOID
FinishReset(VOID)
{
    HOST_CHECK(ResetOwnsMutex);
    HOST_CHECK(ResetIndex < ResetCount);
    switch (Ends[ResetIndex++])
    {
        case ResetReopens:
            Adapter.KmdCallsBlocked = 0;
            break;
        case ResetLeavesClosed:
            break;
        case ResetFailsAdapter:
            Adapter.DeviceFailed = 1;
            break;
    }
    ResetOwnsMutex = FALSE;
    Adapter.KmdExclusiveMutex.Header.SignalState = 1;
}

BOOLEAN
DxgkBeginKmdTransactionPastMonitorPower(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(a == &Adapter);
    HOST_CHECK(a->KmdTransactionOwnerThread == NULL);
    Begins++;
    if (a->KmdCallsBlocked != 0)
    {
        if (EndResetOnRefusal && ResetOwnsMutex)
            FinishReset();
        return FALSE;
    }
    a->KmdTransactionOwnerThread = PsGetCurrentThread();
    a->KmdTransactionDepth = 1;
    return TRUE;
}

BOOLEAN
DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(a == &Adapter);
    HOST_CHECK(!CallbackHeld);
    Begins++;
    if (a->KmdCallsBlocked != 0 || a->MiniportCallbacksValid == 0)
    {
        if (EndResetOnRefusal && ResetOwnsMutex)
            FinishReset();
        return FALSE;
    }
    CallbackHeld = TRUE;
    return TRUE;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Adapter.KmdExclusiveMutex);
    HOST_CHECK_MSG(Timeout != NULL && Timeout->QuadPart < 0, "the wait for a reset can block adapter removal forever");
    HOST_CHECK(Adapter.KmdTransactionOwnerThread == NULL);
    HOST_CHECK(!CallbackHeld);
    MutexWaits++;
    if (ResetOwnsMutex && RemoveWhileWaiting)
    {
        Adapter.RundownStarted = 1;
        return STATUS_TIMEOUT;
    }
    if (ResetOwnsMutex)
        FinishReset();
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);
    Adapter.KmdExclusiveMutex.Header.SignalState = 0;
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Adapter.KmdExclusiveMutex);
    HOST_CHECK(Mutex->Header.SignalState == 0);
    HOST_CHECK(!ResetOwnsMutex);
    Mutex->Header.SignalState = 1;
    if (Adapter.KmdCallsBlocked == 0)
        StartNextReset();
    return 0;
}

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Interval != NULL && Interval->QuadPart < 0);
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);
    Delays++;
    StartNextReset();
    return STATUS_SUCCESS;
}

static VOID
Setup(ULONG Count, RESET_END First, RESET_END Second)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Device, sizeof(Device));
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.KmdExclusiveMutex.Header.SignalState = 1;
    Device.Adapter = &Adapter;
    Ends[0] = First;
    Ends[1] = Second;
    ResetCount = Count;
    ResetIndex = 0;
    Begins = 0;
    MutexWaits = 0;
    Delays = 0;
    ResetOwnsMutex = FALSE;
    CallbackHeld = FALSE;
    RemoveWhileWaiting = FALSE;
    Terminating = FALSE;
    EndResetOnRefusal = FALSE;
    StartNextReset();
}

typedef BOOLEAN (*ADMIT)(PDXGKRNL_ADAPTER, PDXGKRNL_DEVICE);

static BOOLEAN
Held(VOID)
{
    return Adapter.KmdTransactionOwnerThread == PsGetCurrentThread() || CallbackHeld;
}

static VOID
TestGate(ADMIT Admit, PCSTR Name)
{
    Setup(0, ResetReopens, ResetReopens);
    HOST_CHECK(Admit(&Adapter, &Device));
    HOST_CHECK(Begins == 1);
    HOST_CHECK(MutexWaits == 0);
    HOST_CHECK(Held());

    Setup(1, ResetReopens, ResetReopens);
    HOST_CHECK_MSG(Admit(&Adapter, &Device), "%s made during an engine reset is refused instead of waiting for it", Name);
    HOST_CHECK(Held());
    HOST_CHECK(MutexWaits == 1);
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);

    Setup(2, ResetReopens, ResetReopens);
    HOST_CHECK_MSG(Admit(&Adapter, &Device), "%s made during back-to-back engine resets is refused", Name);
    HOST_CHECK(Held());
    HOST_CHECK(MutexWaits == 2);
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);

    Setup(2, ResetLeavesClosed, ResetReopens);
    HOST_CHECK_MSG(Admit(&Adapter, &Device), "%s is refused when a failed engine reset is followed by an adapter reset", Name);
    HOST_CHECK(Held());
    HOST_CHECK(Delays == 1);
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);

    Setup(1, ResetReopens, ResetReopens);
    EndResetOnRefusal = TRUE;
    HOST_CHECK_MSG(Admit(&Adapter, &Device), "%s is refused when the reset ends right after refusing it", Name);
    HOST_CHECK(Held());
    HOST_CHECK(Begins == 2);
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);

    Setup(1, ResetFailsAdapter, ResetReopens);
    HOST_CHECK(!Admit(&Adapter, &Device));
    HOST_CHECK(!Held());
    HOST_CHECK(Adapter.KmdExclusiveMutex.Header.SignalState == 1);

    Setup(1, ResetReopens, ResetReopens);
    RemoveWhileWaiting = TRUE;
    HOST_CHECK_MSG(!Admit(&Adapter, &Device), "%s keeps waiting while the adapter is being removed", Name);
    HOST_CHECK(!Held());
    HOST_CHECK(MutexWaits == 1);

    Setup(1, ResetReopens, ResetReopens);
    Device.Destroying = 1;
    HOST_CHECK(!Admit(&Adapter, &Device));
    HOST_CHECK(MutexWaits == 0);

    Setup(1, ResetReopens, ResetReopens);
    Terminating = TRUE;
    HOST_CHECK(!Admit(&Adapter, NULL));
    HOST_CHECK(MutexWaits == 0);

    Setup(1, ResetReopens, ResetReopens);
    Adapter.State = DxgkAdapterStateStopped;
    HOST_CHECK(!Admit(&Adapter, &Device));
    HOST_CHECK(MutexWaits == 0);
}

int
main(void)
{
    TestGate(DxgkBeginKmdTransactionAcrossReset, "a submission");
    TestGate(DxgkAcquireMiniportCallbackAcrossReset, "an escape");
    return HOST_CHECK_DONE();
}
