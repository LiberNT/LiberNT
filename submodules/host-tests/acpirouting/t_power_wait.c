/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device power transitions whose firmware methods sleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef TEST_INTELOCWDT_POWER
#include <ntddk.h>
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN Awake, Passed, FailWake, FailIssue;
static ULONG Requests, Accesses;

static ULONG PortControl, Reloads;
#undef READ_PORT_ULONG
#undef WRITE_PORT_ULONG
#define READ_PORT_ULONG(Port) (Accesses++, PortControl)
#define WRITE_PORT_ULONG(Port, Value) WritePort(Value)
static void WritePort(ULONG Value);
#include "drivers/platform/intelocwdt/intelocwdt.c"

static NTSTATUS NTAPI Remove(PDEVICE_OBJECT Object, PIRP Irp)
{
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static PIRP Packet(PDEVICE_OBJECT Object, UCHAR Major)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->DeviceObject = Object;
    Stack->MajorFunction = Major;
    if (Major == IRP_MJ_POWER)
        Stack->MinorFunction = IRP_MN_SET_POWER;
    return Irp;
}

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    KIRQL Old = HostIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(!(Object->Flags & DO_POWER_PAGABLE) || Old == PASSIVE_LEVEL);
    if (Stack->Parameters.Power.Type == SystemPowerState)
        Passed = TRUE;
    else if (FailWake && Stack->Parameters.Power.State.DeviceState == PowerDeviceD0)
        Status = STATUS_DEVICE_REMOVED;
    else
        Awake = Stack->Parameters.Power.State.DeviceState == PowerDeviceD0;
    Irp->IoStatus.Status = Status;
    HostIrql = DISPATCH_LEVEL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HostIrql = Old;
    return Status;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Type == DevicePowerState && (State.DeviceState != PowerDeviceD0 || Awake));
    HOST_CHECK(State.DeviceState == PowerDeviceD0 || HostIrql == PASSIVE_LEVEL);
    return State;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Object, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Context, PIRP *Out)
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    KIRQL Old = HostIrql;

    Requests++;
    HOST_CHECK(Passed && Minor == IRP_MN_SET_POWER && !Out);
    if (FailIssue)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp = Packet(Object, IRP_MJ_POWER);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    IntelWdtPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Irp->CurrentLocation == 3 && ((PIRP)Context)->CurrentLocation == 2);
    HostIrql = Old;
    Done(Object, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static void SystemSet(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    PIRP Irp = Packet(Object, IRP_MJ_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Requests = 0;
    Passed = FALSE;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    IntelWdtPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Passed && Requests == 1);
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Awake == (State == PowerSystemWorking && !FailIssue && !FailWake));
    Awake = State == PowerSystemWorking && !FailIssue && !FailWake;
    free(Irp);
}

static void WritePort(ULONG Value)
{
    HOST_CHECK(Awake);
    if (Value & INTELWDT_RLD)
        Reloads++;
    PortControl = Value & ~INTELWDT_RLD;
}

static void Cycle(ULONG Flags)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PINTELWDT_DEVICE_EXTENSION Device;

    Awake = TRUE;
    Accesses = 0;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Lower.Flags = Flags;
    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    HOST_CHECK(IntelWdtAddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    Object = Driver.DeviceObject;
    if (!Object)
        return;
    HOST_CHECK((Object->Flags & DO_POWER_PAGABLE) == Flags);
    Device = Object->DeviceExtension;
    Device->Started = TRUE;
    CM_RESOURCE_LIST Resources = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Port = Resources.List[0].PartialResourceList.PartialDescriptors;
    Resources.Count = Resources.List[0].PartialResourceList.Count = 1;
    Port->Type = CmResourceTypePort;
    Port->u.Port.Start.QuadPart = (ULONG_PTR)&PortControl;
    Port->u.Port.Length = sizeof(PortControl);
    PortControl = INTELWDT_EN | INTELWDT_CTL_LCK | 11;
    Reloads = 0;
    HOST_CHECK(IntelWdtStartHardware(Device, &Resources) == STATUS_SUCCESS);
    HOST_CHECK(Device->TimerArmed && Reloads == 1);
    SystemSet(Object, PowerSystemSleeping3);
    HOST_CHECK(!Device->TimerArmed && !Device->KeepaliveTimer.Header.Inserted && Reloads == 2);
    Accesses = 0;
    HostIrql = DISPATCH_LEVEL;
    IntelWdtKeepaliveDpc(&Device->KeepaliveDpc, Device, NULL, NULL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(!Accesses);
    PortControl = INTELWDT_EN | INTELWDT_CTL_LCK | 7;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Device->TimerArmed && Device->KeepaliveTimer.Header.Inserted);
    HOST_CHECK(Device->TimeoutSeconds == 8 && Device->KeepaliveTimer.Period == 4000 && Reloads == 3);
    PortControl = INTELWDT_EN | 7;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailIssue = FALSE;
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(!(PortControl & INTELWDT_EN) && !Device->TimerArmed && !Device->HardwareRunning);
    IntelWdtStopKeepalive(Device);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    PIRP Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    HOST_CHECK(IntelWdtPnp(Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Lower.AttachedDevice && !Driver.DeviceObject && Irp->CurrentLocation == 3);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    Cycle(0);
    Cycle(DO_POWER_PAGABLE);
    return HOST_CHECK_DONE();
}

#else

#include "aml_host.h"

static BUS_DEVICE DeviceA, DeviceB;
static PEER Peer;
static PBUS_DEVICE PeerDevice;
static DEVICE_POWER_STATE PeerState;

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }

static VOID
Attach(PBUS_DEVICE Device, PCSTR Path)
{
    *Device = (BUS_DEVICE){.Parent = &Bus, .Node = Firmware(Path), .PowerState = PowerDeviceD3};
    Device->Node->Binding = Device;
}

static NTSTATUS
Switch(PVOID Parameter)
{
    return LbpSetPower(Parameter, PeerState, FALSE);
}

static VOID
SwitchPeer(VOID)
{
    StartPeer(&Peer, Switch, PeerDevice);
}

static VOID
StopBus(VOID)
{
    LbpStopAml(&Bus, TRUE);
}

static VOID
Reset(VOID)
{
    Firmware("\\RON")->Value.Number = Firmware("\\ROFF")->Value.Number = 0;
    Firmware("\\DON")->Value.Number = Firmware("\\DOFF")->Value.Number = 0;
    Slept = 0;
    DuringSleep = NULL;
}

static VOID
TestSleep(VOID)
{
    Reset();
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD0);
    HOST_CHECK(Read("\\RON") == 1 && Read("\\DON") == 1 && Slept == 30);
    HOST_CHECK(Firmware("\\_SB.PWRA")->PowerUsers == 1);

    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD3);
    HOST_CHECK(Read("\\ROFF") == 1 && Read("\\DOFF") == 1 && Slept == 75);
    HOST_CHECK(!Firmware("\\_SB.PWRA")->PowerUsers);
}

/* The other device needs the resource while its _ON or _OFF sleeps */
static VOID
TestShared(VOID)
{
    Reset();
    PeerDevice = &DeviceB;
    PeerState = PowerDeviceD0;
    DuringSleep = SwitchPeer;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD0 && DeviceB.PowerState == PowerDeviceD0);
    HOST_CHECK(Read("\\RON") == 1 && Firmware("\\_SB.PWRA")->PowerUsers == 2);

    HOST_CHECK(LbpSetPower(&DeviceB, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Read("\\ROFF") && Firmware("\\_SB.PWRA")->PowerUsers == 1);
    DeviceB.PowerState = PowerDeviceD3;
    DuringSleep = NULL;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Read("\\ROFF") == 1);

    HOST_CHECK(LbpSetPower(&DeviceB, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    PeerDevice = &DeviceA;
    DuringSleep = SwitchPeer;
    HOST_CHECK(LbpSetPower(&DeviceB, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD0 && DeviceB.PowerState == PowerDeviceD3);
    HOST_CHECK(Read("\\RON") == 3 && Read("\\ROFF") == 2 && Firmware("\\_SB.PWRA")->PowerUsers == 1);
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD3, FALSE) == STATUS_SUCCESS);
}

/* Two transitions of one device: the second one waits and then has the last word */
static VOID
TestSameDevice(VOID)
{
    Reset();
    PeerDevice = &DeviceA;
    PeerState = PowerDeviceD3;
    DuringSleep = SwitchPeer;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD3 && Read("\\DON") == 1 && Read("\\DOFF") == 1);
    HOST_CHECK(Read("\\RON") == 1 && Read("\\ROFF") == 1 && !Firmware("\\_SB.PWRA")->PowerUsers);
}

static VOID
TestRemoval(VOID)
{
    Reset();
    DuringSleep = StopBus;
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(DeviceA.PowerState == PowerDeviceD3 && !DeviceA.Power && !Firmware("\\_SB.PWRA")->PowerTransition);
    HOST_CHECK(!Read("\\RON") && !Firmware("\\_SB.PWRA")->PowerUsers);
    LbpStopAml(&Bus, FALSE);
    HOST_CHECK(LbpSetPower(&DeviceA, PowerDeviceD0, FALSE) == STATUS_SUCCESS);
    LbpReleasePower(&DeviceA);
    HOST_CHECK(Read("\\ROFF") == 1 && !DeviceA.Power && !Firmware("\\_SB.PWRA")->PowerUsers);
}

int
main(void)
{
    LoadFirmware(TEST_AML);
    Attach(&DeviceA, "\\_SB.DEVA");
    Attach(&DeviceB, "\\_SB.DEVB");
    TestSleep();
    TestShared();
    TestSameDevice();
    TestRemoval();
    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}

#endif
