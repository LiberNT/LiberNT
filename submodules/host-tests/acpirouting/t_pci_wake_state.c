/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The deepest state in which the firmware lets a PCI device wake the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef TEST_INTELPMC_POWER
#include <ntddk.h>
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN Awake, Passed, FailWake, FailIssue;
static ULONG Requests, Accesses;

#include <intrin.h>
static ULONG Registers[0x2000 / sizeof(ULONG)];
static ULONG64 Msr;
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#undef READ_REGISTER_UCHAR
#undef KeGetCurrentProcessorIndex
#define KeGetCurrentProcessorIndex() 0
#define READ_REGISTER_ULONG(Address) (Accesses++, *(Address))
#define WRITE_REGISTER_ULONG(Address, Value) (Accesses++, *(Address) = (Value))
#define READ_REGISTER_UCHAR(Address) (Accesses++, *(Address))
#include "drivers/platform/intelpmc/intelpmc.c"

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Object, const GUID *Guid, PUNICODE_STRING Name, PUNICODE_STRING Link)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Remove(PDEVICE_OBJECT Object, PIRP Irp)
{
    UCHAR Minor = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;

    HOST_CHECK(Minor == IRP_MN_REMOVE_DEVICE || Minor == IRP_MN_SURPRISE_REMOVAL || Minor == IRP_MN_STOP_DEVICE);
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
    IntelPmcPower(Object, Irp);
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
    IntelPmcPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    return Irp;
}

static void SystemSet(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    PIRP Irp = BeginSystem(Object, State);

    HostRunWorkItems();
    HOST_CHECK(Passed && Requests == (FailIssue && State == PowerSystemWorking ? 2 : 1));
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Awake == (State == PowerSystemWorking && !FailIssue && !FailWake));
    Awake = State == PowerSystemWorking && !FailIssue && !FailWake;
    free(Irp);
}

ULONG64 __readmsr(ULONG Register)
{
    HOST_CHECK(Register == INTELPMC_MSR_PKG_CST_CONFIG);
    return Msr;
}

VOID __writemsr(ULONG Register, ULONG64 Value)
{
    HOST_CHECK(Register == INTELPMC_MSR_PKG_CST_CONFIG);
    Msr = Value;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    return Worker(Context);
}

static NTSTATUS Query(PDEVICE_OBJECT Object, PINTELPMC_INFORMATION Info)
{
    PIRP Irp = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTELPMC_QUERY_INFORMATION;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(*Info);
    Irp->AssociatedIrp.SystemBuffer = Info;
    NTSTATUS Status = IntelPmcDeviceControl(Object, Irp);
    free(Irp);
    return Status;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    return STATUS_SUCCESS;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Length)
{
    HOST_CHECK(Address != NULL && Length != 0);
}

static void MissPower(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State, BOOLEAN Stop)
{
    PINTELPMC_DEVICE_EXTENSION Device = Object->DeviceExtension;
    PIRP Irp;

    FailIssue = TRUE;
    Irp = BeginSystem(Object, State);
    FailIssue = FALSE;
    HOST_CHECK(Passed && Requests == 1 && Awake == (State != PowerSystemWorking));
    HOST_CHECK(HostQueuedWorkItems() == 1 && Irp->CurrentLocation == 2);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 2);
    if (Stop)
    {
        PIRP StopIrp = Packet(Object, IRP_MJ_PNP);

        IoGetCurrentIrpStackLocation(StopIrp)->MinorFunction = IRP_MN_STOP_DEVICE;
        HOST_CHECK(IntelPmcPnp(Object, StopIrp) == STATUS_SUCCESS && !Device->Started);
        free(StopIrp);
    }
    HOST_CHECK(HostRunWorkItems() == 1 && !HostQueuedWorkItems());
    if (State == PowerSystemWorking)
        HOST_CHECK(Requests == (Stop ? 1 : 2) && Awake == !Stop);
    else
        HOST_CHECK(Requests == 1);
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    free(Irp);
}

typedef enum { NoStop, StopAtWake, StopAtSleep } STOP_POINT;

static void Cycle(ULONG Flags, BOOLEAN Surprise, NTSTATUS WakeStatus, STOP_POINT Stop)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PINTELPMC_DEVICE_EXTENSION Device;

    Awake = TRUE;
    Accesses = 0;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Lower.Flags = Flags;
    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    HOST_CHECK(IntelPmcAddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    Object = Driver.DeviceObject;
    if (!Object)
        return;
    HOST_CHECK((Object->Flags & DO_POWER_PAGABLE) == Flags);
    Device = Object->DeviceExtension;
    Device->Started = TRUE;
    INTELPMC_INFORMATION Info;
    PULONG Ignore = &Registers[INTELPMC_LTR_IGNORE_OFFSET / sizeof(ULONG)];
    Device->RegisterBase = (PUCHAR)Registers;
    *Ignore = 0x10;
    Msr = INTELPMC_C1_AUTO_DEMOTE | 1;
    SystemSet(Object, PowerSystemSleeping3);
    HOST_CHECK(*Ignore == (0x10 | INTELPMC_LTR_IGNORE_GBE) && Msr == 1);
    *Ignore = 0;
    Accesses = 0;
    HOST_CHECK(Query(Object, &Info) == STATUS_DEVICE_NOT_READY && !Accesses);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(!Device->SleepPrepared && *Ignore == 0x10 && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    HOST_CHECK(Query(Object, &Info) == STATUS_SUCCESS && Info.LtrIgnore == 0x10);
    MissPower(Object, PowerSystemSleeping3, FALSE);
    HOST_CHECK(Device->SleepPrepared && Msr == 1);
    Awake = FALSE;
    *Ignore = 0;
    Accesses = 0;
    HOST_CHECK(Query(Object, &Info) == STATUS_DEVICE_NOT_READY && !Accesses);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Query(Object, &Info) == STATUS_SUCCESS && Info.LtrIgnore == 0x10);
    HOST_CHECK(!Device->SleepPrepared && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    *Ignore = 0x10;
    SystemSet(Object, PowerSystemSleeping3);
    *Ignore = 0;
    MissPower(Object, PowerSystemWorking, FALSE);
    HOST_CHECK(Query(Object, &Info) == STATUS_SUCCESS && Info.LtrIgnore == 0x10);
    HOST_CHECK(!Device->SleepPrepared && *Ignore == 0x10 && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailIssue = FALSE;
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(!Device->SleepPrepared && *Ignore == 0x10 && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    if (!NT_SUCCESS(WakeStatus))
    {
        SystemSet(Object, PowerSystemSleeping3);
        FailIssue = WakeStatus == STATUS_INSUFFICIENT_RESOURCES;
        FailWake = WakeStatus == STATUS_DEVICE_REMOVED;
        SystemSet(Object, PowerSystemWorking);
        FailIssue = FailWake = FALSE;
        HOST_CHECK(!Awake && Device->SleepPrepared && Msr == 1);
    }
    Accesses = 0;
    if (!Awake)
        HOST_CHECK(Query(Object, &Info) == STATUS_DEVICE_NOT_READY && !Accesses);
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    if (Stop == StopAtSleep)
    {
        MissPower(Object, PowerSystemSleeping3, TRUE);
        HOST_CHECK(!Accesses && !Device->SleepPrepared && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    }
    if (Stop == StopAtWake)
    {
        SystemSet(Object, PowerSystemSleeping3);
        Accesses = 0;
        MissPower(Object, PowerSystemWorking, TRUE);
        HOST_CHECK(!Accesses && !Device->SleepPrepared && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    }
    if (Surprise)
    {
        PIRP SurpriseIrp = Packet(Object, IRP_MJ_PNP);
        IoGetCurrentIrpStackLocation(SurpriseIrp)->MinorFunction = IRP_MN_SURPRISE_REMOVAL;
        HOST_CHECK(IntelPmcPnp(Object, SurpriseIrp) == STATUS_SUCCESS);
        HOST_CHECK(!Accesses && !Device->SleepPrepared && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
        free(SurpriseIrp);
    }
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    PIRP Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    HOST_CHECK(IntelPmcPnp(Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Accesses && Msr == (INTELPMC_C1_AUTO_DEMOTE | 1));
    HOST_CHECK(!Lower.AttachedDevice && !Driver.DeviceObject && Irp->CurrentLocation == 3);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    for (ULONG Flags = 0; Flags <= DO_POWER_PAGABLE; Flags += DO_POWER_PAGABLE)
    {
        Cycle(Flags, FALSE, STATUS_SUCCESS, NoStop);
        Cycle(Flags, FALSE, STATUS_SUCCESS, StopAtWake);
        Cycle(Flags, FALSE, STATUS_SUCCESS, StopAtSleep);
        Cycle(Flags, FALSE, STATUS_DEVICE_REMOVED, NoStop);
        Cycle(Flags, TRUE, STATUS_DEVICE_REMOVED, NoStop);
        Cycle(Flags, FALSE, STATUS_INSUFFICIENT_RESOURCES, NoStop);
        Cycle(Flags, TRUE, STATUS_INSUFFICIENT_RESOURCES, NoStop);
    }
    return HOST_CHECK_DONE();
}

#else
#include "drivers/bus/acpi/wake.c"
#include <hostrt.h>

#define NONE (-1)

static struct acpi_device Function;
static int S3D, S3W;

ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE Handle, ACPI_STRING Name, struct acpi_object_list *Arguments, unsigned long long *Data)
{
    int Value = !strcmp(Name, "_S3D") ? S3D : !strcmp(Name, "_S3W") ? S3W : NONE;

    (void)Handle; (void)Arguments;
    if (Value == NONE)
        return AE_NOT_FOUND;
    *Data = Value;
    return AE_OK;
}

BOOLEAN AcpiFindPciDeviceInNamespace(ULONG Segment, ULONG Bus, ULONG Device, ULONG Number, ACPI_HANDLE *Handle)
{
    HOST_CHECK(Segment == 0 && Bus == 0 && Device == 5 && Number == 0);
    *Handle = &Function;
    return TRUE;
}

int acpi_bus_get_device(ACPI_HANDLE Handle, struct acpi_device **Device)
{
    HOST_CHECK(Handle == &Function);
    *Device = &Function;
    return 0;
}

static VOID Firmware(const char *Name, int WakeSleepState, int SleepState, int WakeState, SYSTEM_POWER_STATE SystemWake, DEVICE_POWER_STATE DeviceWake)
{
    union { ACPI_PCI_WAKE_INPUT_BUFFER Input; ACPI_PCI_WAKE_INFORMATION Output; } Buffer;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    memset(&Function, 0, sizeof(Function));
    Function.wakeup.flags.valid = WakeSleepState != NONE;
    Function.wakeup.sleep_state = WakeSleepState;
    S3D = SleepState;
    S3W = WakeState;

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Input.Signature = ACPI_PCI_WAKE_INPUT_BUFFER_SIGNATURE;
    Buffer.Input.Device = 5;
    Irp->AssociatedIrp.SystemBuffer = &Buffer;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Buffer.Input);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Buffer.Output);
    HOST_CHECK(AcpiQueryWakeForPciDeviceIoctl(Irp) == STATUS_SUCCESS && Irp->IoStatus.Information == sizeof(Buffer.Output));
    HOST_CHECK_MSG(Buffer.Output.SystemWake == (ULONG)SystemWake, "%s: wakes from S%d", Name, (int)Buffer.Output.SystemWake - PowerSystemWorking);
    HOST_CHECK_MSG(Buffer.Output.DeviceWake == (ULONG)DeviceWake, "%s: wakes in D%d", Name, (int)Buffer.Output.DeviceWake - PowerDeviceD0);
    HOST_CHECK(Buffer.Output.DeviceState[PowerSystemSleeping3] == (ULONG)(SleepState == NONE ? PowerDeviceUnspecified : PowerDeviceD0 + SleepState));
    free(Irp);
}

/* What the PCI driver of Windows 11 reports for a function that signals a wake-up from every state */
int main(void)
{
    Firmware("no _PRW", NONE, NONE, NONE, PowerSystemUnspecified, PowerDeviceUnspecified);
    Firmware("_PRW from S3", 3, NONE, NONE, PowerSystemSleeping3, PowerDeviceD3);
    Firmware("_PRW from S3 and _S3W 2", 3, NONE, 2, PowerSystemSleeping3, PowerDeviceD2);
    Firmware("_PRW from S3 and _S3W 3", 3, NONE, 3, PowerSystemSleeping3, PowerDeviceD3);
    Firmware("_PRW from S4", 4, NONE, NONE, PowerSystemHibernate, PowerDeviceD3);
    Firmware("_PRW from S1", 1, NONE, NONE, PowerSystemSleeping1, PowerDeviceD3);
    return HOST_CHECK_DONE();
}
#endif
