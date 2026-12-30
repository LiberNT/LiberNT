/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Thermal notifications wake readers without flooding the kernel log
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
    UCHAR Minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;

    HOST_CHECK(Minor == IRP_MN_REMOVE_DEVICE || Minor == IRP_MN_STOP_DEVICE);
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

    if (Requests)
        HOST_CHECK(State.DeviceState == PowerDeviceD0 && Old == PASSIVE_LEVEL);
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

static PIRP BeginSystem(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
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
    return Irp;
}

static void SystemSet(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    BOOLEAN WasAwake = Awake;
    PIRP Irp = BeginSystem(Object, State);

    HostRunWorkItems();
    HOST_CHECK(Passed && Requests == (FailIssue && State == PowerSystemWorking ? 2 : 1));
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Awake == (FailIssue || FailWake ? WasAwake : State == PowerSystemWorking));
    free(Irp);
}

static void WritePort(ULONG Value)
{
    HOST_CHECK(Awake);
    if (Value & INTELWDT_RLD)
        Reloads++;
    PortControl = Value & ~INTELWDT_RLD;
}

static void MissWake(PDEVICE_OBJECT Object, BOOLEAN Stop)
{
    PINTELWDT_DEVICE_EXTENSION Device = Object->DeviceExtension;
    PIRP Irp;

    FailIssue = TRUE;
    Irp = BeginSystem(Object, PowerSystemWorking);
    FailIssue = FALSE;
    HOST_CHECK(Passed && Requests == 1 && !Awake);
    HOST_CHECK(HostQueuedWorkItems() == 1 && Irp->CurrentLocation == 2);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 2);
    if (Stop)
    {
        PIRP StopIrp = Packet(Object, IRP_MJ_PNP);

        IoGetCurrentIrpStackLocation(StopIrp)->MinorFunction = IRP_MN_STOP_DEVICE;
        HOST_CHECK(IntelWdtPnp(Object, StopIrp) == STATUS_SUCCESS && !Device->Started);
        free(StopIrp);
    }
    HOST_CHECK(HostRunWorkItems() == 1 && !HostQueuedWorkItems());
    HOST_CHECK(Requests == (Stop ? 1 : 2) && Awake == !Stop);
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    free(Irp);
}

static void Cycle(ULONG Flags, BOOLEAN Stop)
{
    static const ULONG Timeouts[] = {0, 1, 2, 1022, 1023};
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

    SystemSet(Object, PowerSystemSleeping3);
    Accesses = Reloads = 0;
    MissWake(Object, FALSE);
    HOST_CHECK(Accesses == 2 && Reloads == 1 && Device->TimerArmed);
    HOST_CHECK(Device->KeepaliveTimer.Header.Inserted && Device->KeepaliveTimer.Period == 4000);

    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Timeouts); ++Index)
    {
        ULONG Seconds = Timeouts[Index] + 1;

        SystemSet(Object, PowerSystemSleeping3);
        HOST_CHECK(!Device->TimerArmed && !Device->KeepaliveTimer.Header.Inserted);
        PortControl = INTELWDT_EN | INTELWDT_CTL_LCK | Timeouts[Index];
        Reloads = 0;
        SystemSet(Object, PowerSystemWorking);
        HOST_CHECK(Device->Locked && Device->HardwareRunning && Device->TimeoutSeconds == Seconds);
        HOST_CHECK(Device->TimerArmed && Device->KeepaliveTimer.Header.Inserted && Reloads == 1);
        HOST_CHECK(Device->KeepaliveTimer.Period == (LONG)Seconds * 500);
        HOST_CHECK((LONGLONG)Device->KeepaliveTimer.DueTime.QuadPart == -(LONGLONG)Seconds * 5000000);
        if (Device->KeepaliveTimer.Header.Inserted)
        {
            HostExpireTimer(&Device->KeepaliveTimer);
            HostRunDpc(&Device->KeepaliveDpc);
            HOST_CHECK(Reloads == 2 && Device->KeepaliveTimer.Header.Inserted);
        }
    }

    PortControl = INTELWDT_EN | 7;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailIssue = FALSE;
    HOST_CHECK(!Device->TimerArmed && !Device->KeepaliveTimer.Header.Inserted);
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(!(PortControl & INTELWDT_EN) && !Device->TimerArmed && !Device->HardwareRunning);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = FALSE;
    PortControl = INTELWDT_EN | INTELWDT_CTL_LCK | 7;
    Accesses = Reloads = 0;
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    HOST_CHECK(!Accesses && !Reloads && !Device->TimerArmed);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Accesses == 2 && Reloads == 1 && Device->TimerArmed);
    HOST_CHECK(Device->KeepaliveTimer.Header.Inserted && Device->KeepaliveTimer.Period == 4000);
    Accesses = 0;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(!Accesses && Reloads == 1 && Device->TimerArmed);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = FALSE;
    PortControl = 0;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(!Device->TimerArmed && !Device->KeepaliveTimer.Header.Inserted && !Device->HardwareRunning);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = FALSE;
    Accesses = 0;
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    if (Stop)
    {
        SystemSet(Object, PowerSystemSleeping3);
        PortControl = INTELWDT_EN | INTELWDT_CTL_LCK | 7;
        Accesses = Reloads = 0;
        MissWake(Object, TRUE);
        HOST_CHECK(!Accesses && !Reloads && !Device->TimerArmed && !Device->KeepaliveTimer.Header.Inserted);
    }
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    PIRP Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    HOST_CHECK(IntelWdtPnp(Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Accesses);
    HOST_CHECK(!Lower.AttachedDevice && !Driver.DeviceObject && Irp->CurrentLocation == 3);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    Cycle(0, FALSE);
    Cycle(DO_POWER_PAGABLE, FALSE);
    Cycle(0, TRUE);
    Cycle(DO_POWER_PAGABLE, TRUE);
    return HOST_CHECK_DONE();
}

#else
#include <stdint.h>
#include <stdio.h>

typedef void VOID, *PVOID;
typedef uint32_t ULONG;
typedef struct
{
    volatile int32_t ThermalStamp;
    unsigned Queries;
} PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;

static unsigned Messages;

#define NTAPI
#define InterlockedIncrement(Stamp) (++*(Stamp))
#define DPRINT1(...) ((void)++Messages)

static void AcpiThermalQueueQueryWork(PPDO_DEVICE_DATA Zone)
{
    Zone->Queries++;
}

#include "thermal_notify.h"

int main(void)
{
    PDO_DEVICE_DATA Zone = { 1, 0 };
    unsigned i;

    AcpiThermalNotify(NULL, 0x80);
    AcpiThermalNotify(&Zone, 0x83);
    if (Zone.ThermalStamp != 1 || Zone.Queries)
        return 1;

    for (i = 0; i < 128; i++)
    {
        AcpiThermalNotify(&Zone, 0x80);
        if (Zone.ThermalStamp != (int32_t)i + 2 || Zone.Queries != i + 1)
            return 1;
    }
    AcpiThermalNotify(&Zone, 0x81);
    AcpiThermalNotify(&Zone, 0x82);
    printf("%u queries, %u unconditional messages\n", Zone.Queries, Messages);
    return Zone.ThermalStamp != 131 || Zone.Queries != 130 || Messages != 0;
}
#endif
