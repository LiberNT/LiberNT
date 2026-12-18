/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A KMD transaction waits out an engine reset, and only an engine reset
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/dxgkrnl.c"
#include <hostrt.h>

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static PCSTR Case;
static ULONG Slices, SlicesLeft, Refusals;
static BOOLEAN MutexHeld;
static VOID (*AtSlice)(VOID);
static VOID (*AtRefusal)(VOID);

BOOLEAN
DxgkAcquireKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
    if (InterlockedCompareExchange(&Adapter.KmdCallsBlocked, 0, 0) != 0)
    {
        VOID (*Hook)(VOID) = AtRefusal;

        Refusals++;
        AtRefusal = NULL;
        if (Hook != NULL)
            Hook();
        return FALSE;
    }
    InterlockedIncrement(&Adapter.KmdActiveCalls);
    return TRUE;
}

VOID
DxgkReleaseKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
    HOST_CHECK(Adapter.KmdActiveCalls > 0);
    InterlockedDecrement(&Adapter.KmdActiveCalls);
}

/* The exclusive owner holds the mutex; each slice of the wait times out until it lets go */
NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKMUTEX Mutex = Object;

    if (Object == &Adapter.KmdExclusiveMutex)
    {
        HOST_CHECK_MSG(Timeout != NULL && Timeout->QuadPart < 0, "%s: the wait for the reset has no bound", Case);
        HOST_CHECK_MSG(Adapter.KmdTransactionOwnerThread == NULL, "%s: the wait holds the transaction", Case);
        HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: the wait holds a driver call", Case);
        Slices++;
        if (SlicesLeft != 0 && --SlicesLeft == 0 && AtSlice != NULL)
            AtSlice();
        if (MutexHeld)
            return STATUS_TIMEOUT;
        Mutex->OwnerThread = (PKTHREAD)PsGetCurrentThread();
        return STATUS_SUCCESS;
    }
    HOST_CHECK_MSG(Mutex->Header.SignalState > 0, "%s: a wait on a held mutex would block", Case);
    Mutex->Header.SignalState--;
    Mutex->OwnerThread = (PKTHREAD)PsGetCurrentThread();
    return STATUS_SUCCESS;
}

static VOID
EngineResetEnds(VOID)
{
    InterlockedExchange(&Adapter.EngineResetActive, 0);
    InterlockedExchange(&Adapter.KmdCallsBlocked, 0);
    MutexHeld = FALSE;
}

static VOID
AdmissionReopens(VOID)
{
    InterlockedExchange(&Adapter.KmdCallsBlocked, 0);
    MutexHeld = FALSE;
}

static VOID
EngineResetFails(VOID)
{
    InterlockedExchange(&Adapter.EngineResetActive, 0);
    MutexHeld = FALSE;
}

static VOID
AdapterFails(VOID)
{
    InterlockedExchange(&Adapter.DeviceFailed, 1);
}

static VOID
Start(PCSTR Name, BOOLEAN EngineReset, BOOLEAN Blocked)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.KmdCallsBlocked = Blocked;
    Adapter.EngineResetActive = EngineReset;
    KeInitializeMutex(&Adapter.KmdTransactionMutex, 0);
    KeInitializeMutex(&Adapter.KmdExclusiveMutex, 0);
    Slices = SlicesLeft = Refusals = 0;
    MutexHeld = Blocked;
    AtSlice = AtRefusal = NULL;
}

static VOID
Taken(ULONG ExpectedSlices)
{
    HOST_CHECK_MSG(Adapter.KmdTransactionOwnerThread == PsGetCurrentThread(), "%s: the transaction is not held", Case);
    HOST_CHECK_MSG(Slices == ExpectedSlices, "%s: the wait takes %lu slices", Case, Slices);
    DxgkEndKmdTransaction(&Adapter);
    HOST_CHECK_MSG(Adapter.KmdTransactionOwnerThread == NULL && Adapter.KmdActiveCalls == 0, "%s: the transaction is not released", Case);
}

static VOID
Refused(ULONG ExpectedSlices)
{
    HOST_CHECK_MSG(Adapter.KmdTransactionOwnerThread == NULL, "%s: the transaction is held", Case);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: a driver call is held", Case);
    HOST_CHECK_MSG(Adapter.KmdTransactionMutex.Header.SignalState == 1, "%s: the transaction mutex is held", Case);
    HOST_CHECK_MSG(Slices == ExpectedSlices, "%s: the wait takes %lu slices", Case, Slices);
}

int
main(void)
{
    Start("no reset", FALSE, FALSE);
    HOST_CHECK(DxgkBeginKmdTransactionAcrossEngineReset(&Adapter));
    Taken(0);

    Start("an engine reset that ends after one slice", TRUE, TRUE);
    SlicesLeft = 1;
    AtSlice = EngineResetEnds;
    HOST_CHECK_MSG(DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is refused", Case);
    Taken(1);

    Start("an engine reset that outlasts three slices", TRUE, TRUE);
    SlicesLeft = 3;
    AtSlice = EngineResetEnds;
    HOST_CHECK_MSG(DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is refused", Case);
    Taken(3);

    Start("an engine reset that ends as the call is refused", TRUE, TRUE);
    AtRefusal = EngineResetEnds;
    HOST_CHECK_MSG(DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is refused", Case);
    Taken(0);

    Start("admission left closed by a power-down, not by an engine reset", FALSE, TRUE);
    MutexHeld = FALSE;
    HOST_CHECK_MSG(!DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is taken", Case);
    Refused(1);

    Start("admission closed by an exclusive that is not an engine reset", FALSE, TRUE);
    HOST_CHECK_MSG(!DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is taken", Case);
    Refused(1);

    Start("an engine reset seen between clearing its mark and reopening admission", FALSE, TRUE);
    SlicesLeft = 1;
    AtSlice = AdmissionReopens;
    HOST_CHECK_MSG(DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is refused", Case);
    Taken(1);

    Start("an engine reset during which the adapter fails", TRUE, TRUE);
    SlicesLeft = 1;
    AtSlice = AdapterFails;
    HOST_CHECK_MSG(!DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is taken", Case);
    Refused(1);

    Start("an engine reset that fails and leaves admission closed", TRUE, TRUE);
    SlicesLeft = 1;
    AtSlice = EngineResetFails;
    HOST_CHECK_MSG(!DxgkBeginKmdTransactionAcrossEngineReset(&Adapter), "%s: the transaction is taken", Case);
    Refused(1);
    return HOST_CHECK_DONE();
}
