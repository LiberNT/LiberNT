/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A context or device destroyed while another device's engine is reset waits for the reset and is destroyed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif
#include "drivers/directx/dxgkrnl/context.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static PCSTR Case;
static BOOLEAN ResetRuns, AdapterGoes, TransactionHeld, CallbackHeld;
static ULONG ContextsDestroyed, DevicesDestroyed, Waits;
static HANDLE DestroyedHandle;

BOOLEAN
DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK_MSG(a == &Adapter, "%s: a transaction on another adapter", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is taken twice", Case);
    if (ResetRuns)
        return FALSE;
    TransactionHeld = TRUE;
    return TRUE;
}

/* The reset of another device's engine ends while the caller waits, unless the adapter goes away */
BOOLEAN
DxgkBeginKmdTransactionAcrossEngineReset(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK_MSG(a == &Adapter, "%s: a transaction on another adapter", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the wait runs inside a transaction", Case);
    if (ResetRuns)
    {
        Waits++;
        if (AdapterGoes)
            return FALSE;
        ResetRuns = FALSE;
    }
    return DxgkBeginKmdTransaction(a);
}

VOID
DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(TransactionHeld);
    TransactionHeld = FALSE;
}

BOOLEAN
DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK_MSG(TransactionHeld, "%s: the miniport is called outside the transaction", Case);
    HOST_CHECK(!CallbackHeld);
    CallbackHeld = TRUE;
    return TRUE;
}

VOID
DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(CallbackHeld);
    CallbackHeld = FALSE;
}

static NTSTATUS APIENTRY
DriverDestroyContext(IN_CONST_HANDLE Context)
{
    HOST_CHECK_MSG(CallbackHeld, "%s: the context is destroyed outside the miniport callback", Case);
    HOST_CHECK_MSG(!ResetRuns, "%s: the context is destroyed during the reset", Case);
    DestroyedHandle = (HANDLE)Context;
    ContextsDestroyed++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
DriverDestroyDevice(IN_CONST_HANDLE Device)
{
    HOST_CHECK_MSG(CallbackHeld, "%s: the device is destroyed outside the miniport callback", Case);
    HOST_CHECK_MSG(!ResetRuns, "%s: the device is destroyed during the reset", Case);
    DestroyedHandle = (HANDLE)Device;
    DevicesDestroyed++;
    return STATUS_SUCCESS;
}

static VOID
Start(PCSTR Name, BOOLEAN Reset, BOOLEAN Goes)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    Adapter.MiniportContext = &Miniport;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.KmdCallsBlocked = Reset;
    Miniport.InitData.s.DxgkDdiDestroyContext = DriverDestroyContext;
    Miniport.InitData.s.DxgkDdiDestroyDevice = DriverDestroyDevice;
    ResetRuns = Reset;
    AdapterGoes = Goes;
    TransactionHeld = CallbackHeld = FALSE;
    ContextsDestroyed = DevicesDestroyed = Waits = 0;
    DestroyedHandle = NULL;
}

static VOID
Finish(VOID)
{
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is still held", Case);
    HOST_CHECK_MSG(!CallbackHeld, "%s: the miniport callback is still held", Case);
}

static VOID
ContextAcrossReset(PCSTR Name, BOOLEAN Reset)
{
    NTSTATUS Status;

    Start(Name, Reset, FALSE);
    Status = DxgkpDestroyMiniportContext(&Adapter, (HANDLE)0x1234);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the destroy returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(ContextsDestroyed == 1 && DestroyedHandle == (HANDLE)0x1234, "%s: the driver destroys %lu contexts", Case, ContextsDestroyed);
    HOST_CHECK_MSG(Waits == (Reset ? 1u : 0u), "%s: the destroy waits %lu times", Case, Waits);
    Finish();
}

static VOID
DeviceAcrossReset(PCSTR Name, BOOLEAN Reset)
{
    NTSTATUS Status;

    Start(Name, Reset, FALSE);
    Status = DxgkpDestroyMiniportDevice(&Adapter, (HANDLE)0x5678);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the destroy returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(DevicesDestroyed == 1 && DestroyedHandle == (HANDLE)0x5678, "%s: the driver destroys %lu devices", Case, DevicesDestroyed);
    HOST_CHECK_MSG(Waits == (Reset ? 1u : 0u), "%s: the destroy waits %lu times", Case, Waits);
    Finish();
}

/* An adapter that goes away during the reset keeps the destroy pending, as before */
static VOID
AdapterGoesAway(VOID)
{
    NTSTATUS Status;

    Start("a context destroyed while the adapter goes away", TRUE, TRUE);
    Status = DxgkpDestroyMiniportContext(&Adapter, (HANDLE)0x1234);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "%s: the destroy returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(ContextsDestroyed == 0, "%s: the driver destroys %lu contexts", Case, ContextsDestroyed);
    Finish();
    Start("a device destroyed while the adapter goes away", TRUE, TRUE);
    Status = DxgkpDestroyMiniportDevice(&Adapter, (HANDLE)0x5678);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_READY, "%s: the destroy returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(DevicesDestroyed == 0, "%s: the driver destroys %lu devices", Case, DevicesDestroyed);
    Finish();
}

int
main(void)
{
    ContextAcrossReset("a context destroyed with no reset", FALSE);
    ContextAcrossReset("a context destroyed during another device's engine reset", TRUE);
    DeviceAcrossReset("a device destroyed with no reset", FALSE);
    DeviceAcrossReset("a device destroyed during another device's engine reset", TRUE);
    AdapterGoesAway();
    return HOST_CHECK_DONE();
}
