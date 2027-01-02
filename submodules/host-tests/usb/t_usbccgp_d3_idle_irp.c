/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A composite function PDO completes a pending idle IRP with STATUS_POWER_STATE_INVALID on D3
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/usb/usbccgp/pdo.c"
#include <hostrt.h>

typedef struct _IDLE_CALLBACK_TEST_CTX
{
    PDEVICE_OBJECT Device;
    PPDO_DEVICE_EXTENSION Ext;
    PIRP IdleIrp;
    DEVICE_POWER_STATE FirstState;
    DEVICE_POWER_STATE SecondState;
    BOOLEAN SendSecond;
    BOOLEAN ExpectDeferred;
    NTSTATUS ExpectedDeferredStatus;
    ULONG Invocations;
} IDLE_CALLBACK_TEST_CTX;

static VOID InitPdo(PDEVICE_OBJECT Device, PPDO_DEVICE_EXTENSION Ext)
{
    RtlZeroMemory(Device, sizeof(*Device));
    RtlZeroMemory(Ext, sizeof(*Ext));
    KeInitializeSpinLock(&Ext->PowerLock);
    Device->DeviceExtension = Ext;
}

static PIRP QueueIdleIrp(PPDO_DEVICE_EXTENSION Ext, BOOLEAN WithCancelRoutine)
{
    PIRP IdleIrp = HostAllocateIrp(2);
    IoSetNextIrpStackLocation(IdleIrp);
    IdleIrp->IoStatus.Status = STATUS_PENDING;
    if (WithCancelRoutine)
        IoSetCancelRoutine(IdleIrp, USBCCGP_PdoCancelIdleIrp);
    Ext->IdleIrp = IdleIrp;
    return IdleIrp;
}

static NTSTATUS SendSetPower(PDEVICE_OBJECT Device, POWER_STATE_TYPE Type, POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = Type;
    Stack->Parameters.Power.State = State;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Status = PDO_HandlePower(Device, Irp);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS);
    return Status;
}

static VOID NTAPI TestIdleCallback(PVOID Context)
{
    IDLE_CALLBACK_TEST_CTX *Ctx = Context;
    POWER_STATE State;
    ULONG CompletedBefore = HostCompletedIrps;

    Ctx->Invocations++;
    HOST_CHECK(Ctx->Ext->IdleCallbackActive);

    State.DeviceState = Ctx->FirstState;
    HOST_CHECK(SendSetPower(Ctx->Device, DevicePowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == CompletedBefore + 1);
    HOST_CHECK(Ctx->IdleIrp->IoStatus.Status == STATUS_PENDING);
    HOST_CHECK(Ctx->Ext->IdleIrp == Ctx->IdleIrp);

    if (Ctx->SendSecond)
    {
        State.DeviceState = Ctx->SecondState;
        HOST_CHECK(SendSetPower(Ctx->Device, DevicePowerState, State) == STATUS_SUCCESS);
        HOST_CHECK(HostCompletedIrps == CompletedBefore + 2);
        HOST_CHECK(Ctx->IdleIrp->IoStatus.Status == STATUS_PENDING);
        HOST_CHECK(Ctx->Ext->IdleIrp == Ctx->IdleIrp);
    }

    HOST_CHECK(Ctx->Ext->IdleCompletionDeferred == Ctx->ExpectDeferred);
    if (Ctx->ExpectDeferred)
        HOST_CHECK(Ctx->Ext->IdleCompletionStatus == Ctx->ExpectedDeferredStatus);
    else
        HOST_CHECK(Ctx->IdleIrp->CancelRoutine == USBCCGP_PdoCancelIdleIrp);
}

static VOID RunWorkerScenario(
    PDEVICE_OBJECT Device,
    PPDO_DEVICE_EXTENSION Ext,
    PIRP IdleIrp,
    IDLE_CALLBACK_TEST_CTX *Ctx)
{
    USB_IDLE_CALLBACK_INFO CallbackInfo;
    PIO_WORKITEM WorkItem;

    CallbackInfo.IdleCallback = TestIdleCallback;
    CallbackInfo.IdleContext = Ctx;
    WorkItem = IoAllocateWorkItem(Device);
    HOST_CHECK(WorkItem != NULL);
    Ext->IdleCallbackInfo = &CallbackInfo;
    Ext->IdleWorkItem = WorkItem;
    USBCCGP_PdoIdleWorker(Device, WorkItem);
}

int main(void)
{
    DEVICE_OBJECT Device;
    PDO_DEVICE_EXTENSION Ext;
    PIRP IdleIrp;
    POWER_STATE State;
    ULONG Completed;
    IDLE_CALLBACK_TEST_CTX Ctx;

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    State.DeviceState = PowerDeviceD3;
    HOST_CHECK(SendSetPower(&Device, DevicePowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_POWER_STATE_INVALID);
    HOST_CHECK(Ext.IdleIrp == NULL);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    RtlZeroMemory(&Ctx, sizeof(Ctx));
    Ctx.Device = &Device;
    Ctx.Ext = &Ext;
    Ctx.IdleIrp = IdleIrp;
    Ctx.FirstState = PowerDeviceD3;
    Ctx.ExpectDeferred = TRUE;
    Ctx.ExpectedDeferredStatus = STATUS_POWER_STATE_INVALID;
    RunWorkerScenario(&Device, &Ext, IdleIrp, &Ctx);
    HOST_CHECK(Ctx.Invocations == 1);
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_POWER_STATE_INVALID);
    HOST_CHECK(Ext.IdleIrp == NULL);
    HOST_CHECK(!Ext.IdleCallbackActive);
    HOST_CHECK(!Ext.IdleCompletionDeferred);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    RtlZeroMemory(&Ctx, sizeof(Ctx));
    Ctx.Device = &Device;
    Ctx.Ext = &Ext;
    Ctx.IdleIrp = IdleIrp;
    Ctx.FirstState = PowerDeviceD2;
    Ctx.ExpectDeferred = FALSE;
    RunWorkerScenario(&Device, &Ext, IdleIrp, &Ctx);
    HOST_CHECK(Ctx.Invocations == 1);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_PENDING);
    HOST_CHECK(Ext.IdleIrp == IdleIrp);
    HOST_CHECK(!Ext.IdleCallbackActive);
    HOST_CHECK(!Ext.IdleCompletionDeferred);
    HOST_CHECK(IdleIrp->CancelRoutine == USBCCGP_PdoCancelIdleIrp);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    RtlZeroMemory(&Ctx, sizeof(Ctx));
    Ctx.Device = &Device;
    Ctx.Ext = &Ext;
    Ctx.IdleIrp = IdleIrp;
    Ctx.FirstState = PowerDeviceD0;
    Ctx.SecondState = PowerDeviceD3;
    Ctx.SendSecond = TRUE;
    Ctx.ExpectDeferred = TRUE;
    Ctx.ExpectedDeferredStatus = STATUS_SUCCESS;
    RunWorkerScenario(&Device, &Ext, IdleIrp, &Ctx);
    HOST_CHECK(Ctx.Invocations == 1);
    HOST_CHECK(HostCompletedIrps == Completed + 3);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Ext.IdleIrp == NULL);
    HOST_CHECK(!Ext.IdleCallbackActive);
    HOST_CHECK(!Ext.IdleCompletionDeferred);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, FALSE);
    Completed = HostCompletedIrps;
    State.DeviceState = PowerDeviceD3;
    HOST_CHECK(SendSetPower(&Device, DevicePowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_PENDING);
    HOST_CHECK(Ext.IdleIrp == IdleIrp);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    State.DeviceState = PowerDeviceD0;
    HOST_CHECK(SendSetPower(&Device, DevicePowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Ext.IdleIrp == NULL);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    State.DeviceState = PowerDeviceD2;
    HOST_CHECK(SendSetPower(&Device, DevicePowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_PENDING);
    HOST_CHECK(Ext.IdleIrp == IdleIrp);
    HOST_CHECK(!Ext.IdleCompletionDeferred);
    HOST_CHECK(IdleIrp->CancelRoutine == USBCCGP_PdoCancelIdleIrp);

    InitPdo(&Device, &Ext);
    IdleIrp = QueueIdleIrp(&Ext, TRUE);
    Completed = HostCompletedIrps;
    State.SystemState = PowerSystemSleeping3;
    HOST_CHECK(SendSetPower(&Device, SystemPowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(IdleIrp->IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(Ext.IdleIrp == NULL);

    InitPdo(&Device, &Ext);
    Completed = HostCompletedIrps;
    State.DeviceState = PowerDeviceD3;
    HOST_CHECK(SendSetPower(&Device, DevicePowerState, State) == STATUS_SUCCESS);
    HOST_CHECK(HostCompletedIrps == Completed + 1);

    return HOST_CHECK_DONE();
}
