/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video port passes power requests down and does not fail set-power requests, a monitor's included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/dispatch.c"
#include <hostrt.h>

static NTSTATUS MiniportStatus;
static int MiniportCalls, Forwarded, Completed, PowerStateSet;
static NTSTATUS CompletedStatus;

static VP_STATUS NTAPI Miniport(PVOID HwDeviceExtension, ULONG HwId, PVIDEO_POWER_MANAGEMENT VideoPowerControl)
{
    MiniportCalls++;
    return (VP_STATUS)MiniportStatus;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State)
{
    PowerStateSet++;
    return State;
}

VOID NTAPI PoStartNextPowerIrp(PIRP Irp)
{
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completed++;
    CompletedStatus = Irp->IoStatus.Status;
}

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Forwarded++;
    return STATUS_SUCCESS;
}

static VIDEO_PORT_DRIVER_EXTENSION Driver;
static DEVICE_OBJECT Lower;
static VIDEO_PORT_DEVICE_EXTENSION Adapter;
static DEVICE_OBJECT AdapterDevice = { .DeviceExtension = &Adapter };
static VIDEO_PORT_CHILD_EXTENSION Child;
static DEVICE_OBJECT MonitorDevice = { .DeviceExtension = &Child };

static NTSTATUS Send(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE_TYPE Type, int State, NTSTATUS Miniport)
{
    static IO_STACK_LOCATION Stack[2];
    IRP Irp;

    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp.CurrentLocation = 2;
    Irp.StackCount = 2;
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack[1].MajorFunction = IRP_MJ_POWER;
    Stack[1].MinorFunction = Minor;
    Stack[1].Parameters.Power.Type = Type;
    if (Type == DevicePowerState)
        Stack[1].Parameters.Power.State.DeviceState = (DEVICE_POWER_STATE)State;
    else
        Stack[1].Parameters.Power.State.SystemState = (SYSTEM_POWER_STATE)State;
    MiniportStatus = Miniport;
    MiniportCalls = Forwarded = Completed = PowerStateSet = 0;
    CompletedStatus = 0;
    return IntVideoPortDispatchPower(Device, &Irp);
}

int main(void)
{
    Driver.CallbackSnapshot.HwGetPowerState = Miniport;
    Driver.CallbackSnapshot.HwSetPowerState = Miniport;
    Adapter.Common.Fdo = TRUE;
    Adapter.DriverExtension = &Driver;
    Adapter.NextDeviceObject = &Lower;
    Adapter.CurrentPowerState = VideoPowerOn;
    Child.Common.Fdo = FALSE;
    Child.ParentDeviceExtension = &Adapter;
    Child.CurrentPowerState = VideoPowerOn;

    Send(&AdapterDevice, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(MiniportCalls == 1, "the miniport was not asked to set D3");
    HOST_CHECK_MSG(Forwarded == 1 && Completed == 0, "a D3 the miniport failed was not passed down");
    HOST_CHECK_MSG(PowerStateSet == 1, "a D3 the miniport failed was not recorded");
    Send(&AdapterDevice, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceMaximum, STATUS_SUCCESS);
    HOST_CHECK_MSG(MiniportCalls == 0, "the miniport was asked for a device state with no video power state");
    HOST_CHECK_MSG(Forwarded == 1 && Completed == 0, "a device state with no video power state was not passed down");
    Send(&AdapterDevice, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, STATUS_SUCCESS);
    HOST_CHECK_MSG(Forwarded == 1 && Completed == 0 && PowerStateSet == 1 && Adapter.CurrentPowerState == VideoPowerOff,
                   "a D3 the miniport set was not passed down and recorded");
    Send(&AdapterDevice, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, STATUS_SUCCESS);
    HOST_CHECK_MSG(Forwarded == 1 && Completed == 0, "a system sleep was not passed down");
    Send(&AdapterDevice, IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3, STATUS_SUCCESS);
    HOST_CHECK_MSG(Forwarded == 1 && Completed == 0, "a system sleep query was not passed down");
    HOST_CHECK(Send(&AdapterDevice, IRP_MN_QUERY_POWER, DevicePowerState, PowerDeviceD3, STATUS_UNSUCCESSFUL) ==
               STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(Forwarded == 0 && Completed == 1 && CompletedStatus == STATUS_UNSUCCESSFUL,
                   "a D3 query the miniport refused was not failed");
    HOST_CHECK(Send(&MonitorDevice, IRP_MN_SET_POWER, SystemPowerState, PowerSystemSleeping3, STATUS_SUCCESS) ==
               STATUS_SUCCESS);
    HOST_CHECK_MSG(Completed == 1 && CompletedStatus == STATUS_SUCCESS, "a monitor told the system sleeps did not succeed");

    HOST_CHECK(Send(&MonitorDevice, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, STATUS_UNSUCCESSFUL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(MiniportCalls == 1 && Completed == 1 && CompletedStatus == STATUS_SUCCESS,
                   "a monitor D3 the miniport failed was not completed with success");
    HOST_CHECK_MSG(Child.CurrentPowerState == VideoPowerOn, "a monitor D3 the miniport failed was recorded");
    HOST_CHECK(Send(&MonitorDevice, IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Completed == 1 && CompletedStatus == STATUS_SUCCESS && Child.CurrentPowerState == VideoPowerOff,
                   "a monitor D3 the miniport set was not completed and recorded");
    return HOST_CHECK_DONE();
}
