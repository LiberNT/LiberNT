/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The power state of an ACPI device once it is started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/bus.h"
#include <hostrt.h>

static ULONG Powered, Registered, Order;
static NTSTATUS PowerResult;

NTSTATUS
LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold)
{
    HOST_CHECK(Device->Node && !Device->Pci && State == PowerDeviceD0);
    HOST_CHECK(!Device->Started && !Registered);
    Powered = ++Order;
    if (NT_SUCCESS(PowerResult))
        Device->PowerState = State;
    return PowerResult;
}

NTSTATUS
LbpRegister(PBUS_DEVICE Device, const GUID *Class, PUNICODE_STRING Name)
{
    HOST_CHECK(Device->PowerState <= PowerDeviceD0);
    Registered = ++Order;
    return STATUS_SUCCESS;
}

VOID LbpNameProcessor(PDEVICE_OBJECT Physical) { HOST_CHECK(!Registered); }
VOID LbpStopAml(PBUS_DEVICE Device, BOOLEAN Stopping) { HOST_CHECK(!Stopping && Device->Started); }
VOID LbpStartWake(PBUS_DEVICE Device) { HOST_CHECK(!Device->Started); }
VOID LbpStartButton(PBUS_DEVICE Device) { HOST_CHECK(Device->PowerState <= PowerDeviceD0); }
VOID LbpBindFunction(PBUS_DEVICE Device) { HOST_CHECK(0); }
VOID LbpDeleteChild(PBUS_DEVICE Child) { HOST_CHECK(0); }
NTSTATUS LbpDiscoverPci(PBUS_DEVICE Bus) { HOST_CHECK(0); return STATUS_NOT_SUPPORTED; }
NTSTATUS LbpDiscoverAcpi(PBUS_DEVICE Bus, PCM_RESOURCE_LIST Resources) { HOST_CHECK(0); return STATUS_NOT_SUPPORTED; }
NTSTATUS LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources, PCM_RESOURCE_LIST Translated) { HOST_CHECK(0); return STATUS_NOT_SUPPORTED; }
BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT Object, PIRP Irp) { HOST_CHECK(0); return FALSE; }
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout) { return STATUS_SUCCESS; }
LONG NTAPI KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait) { return 0; }

#include "acpi_start.h"

static VOID
Start(DEVICE_POWER_STATE Tracked, NTSTATUS Result, BOOLEAN Processor)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request = {0};
    AML_NODE *Node = calloc(1, sizeof(*Node));
    BUS_DEVICE Device = {0};
    BUS_NAMES Names = {0};
    BOOLEAN Wake = Tracked > PowerDeviceD0;
    NTSTATUS Status;

    HOST_CHECK(Node != NULL);
    Node->Value.Kind = Processor ? AmlProcessor : AmlDevice;
    Names.Processor = Processor;
    Device.Node = Node;
    Device.Names = &Names;
    Device.PowerState = Tracked;
    InitializeListHead(&Device.Children);
    Request.Irp.StackCount = 1;
    Request.Irp.CurrentLocation = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = Request.Stack;
    Powered = Registered = Order = 0;
    PowerResult = Result;

    Status = LbpStart(&Device, &Request.Irp);
    HOST_CHECK(!!Powered == Wake);
    HOST_CHECK(Status == (Wake ? Result : STATUS_SUCCESS));
    HOST_CHECK(Device.Started == NT_SUCCESS(Status));
    HOST_CHECK(Device.PowerState == (Wake && NT_SUCCESS(Result) ? PowerDeviceD0 : Tracked));
    HOST_CHECK(!!Registered == (Processor && NT_SUCCESS(Status)));
    free(Node);
}

int
main(void)
{
    DEVICE_POWER_STATE State;

    for (State = PowerDeviceUnspecified; State <= PowerDeviceD3; ++State)
    {
        Start(State, STATUS_SUCCESS, FALSE);
        Start(State, STATUS_SUCCESS, TRUE);
        Start(State, STATUS_ACPI_INVALID_DATA, FALSE);
        Start(State, STATUS_ACPI_INVALID_DATA, TRUE);
    }
    return HOST_CHECK_DONE();
}
