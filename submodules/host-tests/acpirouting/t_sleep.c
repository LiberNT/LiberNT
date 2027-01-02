/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the firmware hears when the system goes off, and what the HAL writes to switch it off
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

#include "aml_host.h"
#include <libernt/drivers/acpi/acpi.h>

#define EVENTS_OFF  0xE0
#define EVENTS_ON   0xE1
#define ACPI_MODE   0xE2
#define WAKE_ON     0xE3
#define WAKE_OFF    0xE4
#define CONTROL_A   0x604
#define CONTROL_B   0x644
#define STATUS_A    0x600
#define STATUS_B    0x640
#define REDUCED     0x700

typedef struct { ULONG Port, Width, Value; } PORT_WRITE;

static PORT_WRITE Writes[16];
static ULONG WriteCount, Registered, Flushes, StateRegistrations;
static USHORT Control[2];
static BOOLEAN InterruptsOff, FacsMissing;
static POWER_STATE_HANDLER Handler;
static FADT HalpFixedAcpiDescTable;
static FACS Facs;
static SYSTEM_POWER_STATE EventState;
static ULONG ModeRestored, ThermalWoken;

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
AML_NODE *LbpFirmwareRoot(VOID) { HOST_CHECK(LbpAmlOwned()); return LbpNamespace; }

/* What the kernel does stands in the same list as what the firmware does */
static VOID
Note(ULONG Code)
{
    HOST_CHECK(!LbpAmlOwned());
    Firmware("\\ORD")->Value.Number = (Firmware("\\ORD")->Value.Number << 8) | Code;
}

VOID
LbpPowerEvents(SYSTEM_POWER_STATE State)
{
    EventState = State;
    Note(State == PowerSystemWorking ? EVENTS_ON : EVENTS_OFF);
}

VOID
LbpRestoreAcpiMode(VOID)
{
    ++ModeRestored;
    Note(ACPI_MODE);
}

VOID
LbpWakeThermal(PBUS_DEVICE Device)
{
    HOST_CHECK(Device == &Bus && EventState == PowerSystemWorking);
    HOST_CHECK((Firmware("\\ORD")->Value.Number & 0xFF) == WAKE_OFF);
    ++ThermalWoken;
}

/* Before anything that the firmware hears of the sleep, and again once the system is back */
VOID
LbpArmSleep(SYSTEM_POWER_STATE State)
{
    HOST_CHECK(State > PowerSystemWorking && !LbpAmlOwned());
    Note(WAKE_ON);
}

VOID
LbpDisarmSleep(VOID)
{
    HOST_CHECK(EventState == PowerSystemWorking);
    Note(WAKE_OFF);
}

static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static LONG LbpRouteCount;
#include "sleep_power.h"

#undef HalInitPowerManagement
static pHalInitPowerManagement HalInitPowerManagement;
#include "ntos/bus/sleep.c"
#include "ntos/bus/links.c"
#include "memio.h"
#include "ntos/bus/assign.c"

BOOLEAN LbpPciRoot(PBUS_DEVICE Device) { return FALSE; }

static UCHAR AlarmCmos[128];
static USHORT AlarmEnabled;
static BOOLEAN Locked, RefuseEnable, RtcState[4];
static PVOID HalpLowStub = &Facs;
static TIME_FIELDS Today = {2026, 12, 12, 23, 59, 58, 0, 0};

#undef HalSetWakeAlarm
#undef HalSetWakeEnable
static pHalSetWakeAlarm HalSetWakeAlarm;
static pHalSetWakeEnable HalSetWakeEnable;

#define RTC_REGISTER_A 0x0A
#define RTC_REGISTER_B 0x0B
#define RTC_REGISTER_C 0x0C
#define RTC_REG_A_UIP 0x80
#define INT_BCD(v) ((((v) / 10) << 4) | ((v) % 10))

static BOOLEAN HalpIsCmosRtcPresent(VOID) { return !(HalpFixedAcpiDescTable.boot_arch & CMOS_RTC_NOT_PRESENT); }
static VOID HalpAcquireCmosSpinLock(VOID) { HOST_CHECK(!Locked); Locked = TRUE; }
static VOID HalpReleaseCmosSpinLock(VOID) { HOST_CHECK(Locked); Locked = FALSE; }
static UCHAR HalpReadCmos(UCHAR Reg) { HOST_CHECK(Locked); return AlarmCmos[Reg]; }
static VOID HalpWriteCmos(UCHAR Reg, UCHAR Value) { HOST_CHECK(Locked); AlarmCmos[Reg] = Value; }

BOOLEAN NTAPI HalQueryRealTimeClock(PTIME_FIELDS Fields)
{
    *Fields = Today;
    return TRUE;
}

BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS Fields, PLARGE_INTEGER Time)
{
    Time->QuadPart = (((Fields->Day * 24LL + Fields->Hour) * 60 + Fields->Minute) * 60 + Fields->Second) * 10000000;
    return TRUE;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS Fields)
{
    ULONGLONG Value = Time->QuadPart / 10000000;
    *Fields = Today;
    Fields->Second = Value % 60;
    Fields->Minute = Value / 60 % 60;
    Fields->Hour = Value / 3600 % 24;
    Fields->Day = Value / 86400;
}

static ULONG
ReadPort(ULONG_PTR Port, ULONG Width)
{
    if (Port == STATUS_A + 2)
        return AlarmEnabled;
    if (Port == STATUS_A)
        return 0;
    HOST_CHECK(Width == 2 && (Port == CONTROL_A || Port == CONTROL_B));
    return Control[Port == CONTROL_B];
}

static VOID
WritePort(ULONG_PTR Port, ULONG Width, ULONG Value)
{
    HOST_CHECK(WriteCount < RTL_NUMBER_OF(Writes));
    if (WriteCount < RTL_NUMBER_OF(Writes))
        Writes[WriteCount++] = (PORT_WRITE){(ULONG)Port, Width, Value};
    if (Port == STATUS_A + 2)
        AlarmEnabled = RefuseEnable ? (USHORT)(Value & ~0x400) : (USHORT)Value;
    if (Port == CONTROL_A || Port == CONTROL_B)
        Control[Port == CONTROL_B] = (USHORT)Value;
}

static ULONG
ReadMemory(ULONG_PTR Address)
{
    HOST_CHECK(!Address);
    return 0;
}

static VOID
WriteMemory(ULONG_PTR Address)
{
    HOST_CHECK(!Address);
}

static PVOID
MapFacs(ULONGLONG Address, SIZE_T Size)
{
    HOST_CHECK(Address == 0x1000 && Size == sizeof(Facs));
    return FacsMissing ? NULL : &Facs;
}

static NTSTATUS
RegisterHandler(PPOWER_STATE_HANDLER New)
{
    if (New->Type >= PowerStateSleeping1 && New->Type <= PowerStateSleeping4)
    {
        RtcState[New->Type - PowerStateSleeping1] = New->RtcWake;
        return STATUS_SUCCESS;
    }
    ++Registered;
    if (New->Type == PowerStateShutdownOff)
        Handler = *New;
    return STATUS_SUCCESS;
}

#undef READ_PORT_UCHAR
#undef READ_PORT_USHORT
#undef READ_PORT_ULONG
#undef WRITE_PORT_UCHAR
#undef WRITE_PORT_USHORT
#undef WRITE_PORT_ULONG
#undef READ_REGISTER_UCHAR
#undef READ_REGISTER_USHORT
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_UCHAR
#undef WRITE_REGISTER_USHORT
#undef WRITE_REGISTER_ULONG
#define READ_PORT_UCHAR(p) ReadPort((ULONG_PTR)(p), 1)
#define READ_PORT_USHORT(p) ReadPort((ULONG_PTR)(p), 2)
#define READ_PORT_ULONG(p) ReadPort((ULONG_PTR)(p), 4)
#define WRITE_PORT_UCHAR(p,v) WritePort((ULONG_PTR)(p), 1, v)
#define WRITE_PORT_USHORT(p,v) WritePort((ULONG_PTR)(p), 2, v)
#define WRITE_PORT_ULONG(p,v) WritePort((ULONG_PTR)(p), 4, v)
#define READ_REGISTER_UCHAR(p) ReadMemory((ULONG_PTR)(p))
#define READ_REGISTER_USHORT(p) ReadMemory((ULONG_PTR)(p))
#define READ_REGISTER_ULONG(p) ReadMemory((ULONG_PTR)(p))
#define WRITE_REGISTER_UCHAR(p,v) WriteMemory((ULONG_PTR)(p))
#define WRITE_REGISTER_USHORT(p,v) WriteMemory((ULONG_PTR)(p))
#define WRITE_REGISTER_ULONG(p,v) WriteMemory((ULONG_PTR)(p))
#undef __wbinvd
#undef _disable
#define __wbinvd() (++Flushes)
#define _disable() (InterruptsOff = TRUE)
#undef MmMapIoSpace
#define MmMapIoSpace(a,s,c) MapFacs((ULONGLONG)(a).QuadPart, s)
#undef ZwPowerInformation
#define ZwPowerInformation(c,i,s,o,l) RegisterHandler(i)
static VOID HalpSleepDetectProcessorFeatures(VOID) { }
static BOOLEAN HalpSleepAllocateProcessors(VOID) { return TRUE; }
static BOOLEAN HalpSleepInitialized, HalpSleepHwReduced;
static PM_DISPATCH_TABLE HalpPmDispatchTable = {ACPI_PM_DISPATCH_SIGNATURE, ACPI_PM_DISPATCH_VERSION, {NULL}};

#include "hal_sleep_types.h"

static NTSTATUS NTAPI
HalpAcpiSleepHandler(PVOID Context, PENTER_STATE_SYSTEM_HANDLER Handler, PVOID System, LONG Count, volatile LONG *Number)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
CheckedSleepType(SYSTEM_POWER_STATE State, PUCHAR A, PUCHAR B)
{
    static const UCHAR Types[4][2] = {{1, 1}, {0xCC, 0xCC}, {2, 3}, {4, 4}};
    ULONG Index = State - PowerSystemSleeping1;
    NTSTATUS Status;

    if (State == PowerSystemShutdown)
        return LbpQuerySleepType(State, A, B);
    ++StateRegistrations;
    *A = *B = 0xCC;
    Status = LbpQuerySleepType(State, A, B);
    HOST_CHECK(Status == (Index == 1 ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS));
    HOST_CHECK(Index < RTL_NUMBER_OF(Types) && *A == Types[Index][0] && *B == Types[Index][1]);
    return Status;
}

#include "hal_sleep_code.h"

static NTSTATUS NTAPI
CheckedPowerManagement(PPM_DISPATCH_TABLE Table, PPM_DISPATCH_TABLE *Hal)
{
    PM_DISPATCH_TABLE Copy = *Table;
    Copy.Function[AcpiPmGetSleepType] = (PVOID)CheckedSleepType;
    return HalpInitPowerManagement(&Copy, Hal);
}

static VOID
Reset(VOID)
{
    RtlZeroMemory(RtcState, sizeof(RtcState));
    WriteCount = Registered = Flushes = StateRegistrations = 0;
    InterruptsOff = FacsMissing = HalpSleepInitialized = FALSE;
    RtlZeroMemory(&Handler, sizeof(Handler));
    RtlZeroMemory(&HalpFixedAcpiDescTable, sizeof(HalpFixedAcpiDescTable));
    HalpFixedAcpiDescTable.Header.Length = sizeof(FADT);
    HalpFixedAcpiDescTable.facs = 0x1000;
    HalpFixedAcpiDescTable.pm1_evt_len = 4;
    HalpFixedAcpiDescTable.pm1a_ctrl_blk_io_port = CONTROL_A;
    HalpFixedAcpiDescTable.pm1a_evt_blk_io_port = STATUS_A;
    Facs.Signature = FACS_SIGNATURE;
    Control[0] = Control[1] = 0x2003;
    HalInitPowerManagement = CheckedPowerManagement;
}

static BOOLEAN
Wrote(ULONG Index, ULONG Port, ULONG Width, ULONG Value)
{
    return Index < WriteCount && Writes[Index].Port == Port && Writes[Index].Width == Width && Writes[Index].Value == Value;
}

static VOID
SwitchOff(VOID)
{
    LONG volatile Number = 0;

    HOST_CHECK(Registered == 1 && Handler.Type == PowerStateShutdownOff && Handler.Handler != NULL && !Handler.RtcWake);
    HOST_CHECK(!WriteCount && !InterruptsOff);
    if (Handler.Handler)
        HOST_CHECK(Handler.Handler(Handler.Context, NULL, NULL, 1, &Number) == STATUS_SUCCESS);
    HOST_CHECK(InterruptsOff && Flushes == 1 && !Number);
}

/* The two registers take their own type, and the enable bit goes last */
static VOID
TestFixedHardware(BOOLEAN Second, BOOLEAN NoFacs)
{
    Reset();
    FacsMissing = NoFacs;
    if (Second)
    {
        HalpFixedAcpiDescTable.pm1b_ctrl_blk_io_port = CONTROL_B;
        HalpFixedAcpiDescTable.pm1b_evt_blk_io_port = STATUS_B;
    }
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(!LbpAmlOwned() && StateRegistrations == (NoFacs ? 0 : 4));
    SwitchOff();
    if (Second)
    {
        HOST_CHECK(WriteCount == 6);
        HOST_CHECK(Wrote(0, STATUS_A, 2, 0x8000) && Wrote(1, STATUS_B, 2, 0x8000));
        HOST_CHECK(Wrote(2, CONTROL_A, 2, 0x1403) && Wrote(3, CONTROL_B, 2, 0x1803));
        HOST_CHECK(Wrote(4, CONTROL_A, 2, 0x3403) && Wrote(5, CONTROL_B, 2, 0x3803));
    }
    else
    {
        HOST_CHECK(WriteCount == 3);
        HOST_CHECK(Wrote(0, STATUS_A, 2, 0x8000) && Wrote(1, CONTROL_A, 2, 0x1403) && Wrote(2, CONTROL_A, 2, 0x3403));
    }
}

static VOID
TestReducedHardware(VOID)
{
    Reset();
    HalpFixedAcpiDescTable.flags = 1u << 20;
    HalpFixedAcpiDescTable.sleep_control.AddressSpaceID = 1;
    HalpFixedAcpiDescTable.sleep_control.Address.QuadPart = REDUCED;
    HalpFixedAcpiDescTable.sleep_status.AddressSpaceID = 1;
    HalpFixedAcpiDescTable.sleep_status.Address.QuadPart = REDUCED + 1;
    LbpRegisterSleepStates(&Bus);
    SwitchOff();
    HOST_CHECK(WriteCount == 2 && Wrote(0, REDUCED + 1, 1, 0x80) && Wrote(1, REDUCED, 1, 0x34));
}

/* No register, or no usable \_S5: nothing may claim that it can switch the machine off */
static VOID
TestRefused(VOID)
{
    AML_NODE *Node = Firmware("\\_S5_");

    Reset();
    HalpFixedAcpiDescTable.pm1a_ctrl_blk_io_port = 0;
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(!Registered && !StateRegistrations);

    Reset();
    memcpy(Node->Name, "HIDE", 4);
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(!Registered && !WriteCount && StateRegistrations == 4);
    memcpy(Node->Name, "_S5_", 4);
}

static VOID
TestTypes(VOID)
{
    static const struct { PCSTR Name; BOOLEAN Valid; UCHAR A, B; } Cases[] =
    {
        {"_S5_", TRUE, 5, 6}, {"SONE", TRUE, 3, 2}, {"SBIG"}, {"SBIB"}, {"STXT"}, {"SNIL"}, {"SINT"}, {"NONE"}
    };
    UCHAR A, B;
    ULONG I;

    LbpAcquireAml();
    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        A = B = 0xCC;
        HOST_CHECK(LbpReadSleepType(LbpNamespace, Cases[I].Name, &A, &B) == Cases[I].Valid);
        HOST_CHECK(A == (Cases[I].Valid ? Cases[I].A : 0xCC) && B == (Cases[I].Valid ? Cases[I].B : 0xCC));
    }
    LbpReleaseAml();
}

static ULONGLONG
Order(VOID)
{
    ULONGLONG Seen = Firmware("\\ORD")->Value.Number;

    Firmware("\\ORD")->Value.Number = 0;
    return Seen;
}

static VOID
Rename(PCSTR Path, PCSTR Name)
{
    memcpy(Firmware(Path)->Name, Name, 4);
}

/* \_PTS(5), then \_SI._SST(0), and only then no more events; \_TTS is never called */
static VOID
TestOff(VOID)
{
    (void)Order();
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE35560E0 && EventState == PowerSystemShutdown);

    /* A machine that is going off goes off, whatever its firmware says */
    Firmware("\\FAIL")->Value.Number = 1;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE35560E0);
    Firmware("\\FAIL")->Value.Number = 0;

    Rename("\\_PTS", "HIDE");
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE360E0);
    Rename("\\HIDE", "_PTS");

    Bus.AmlStopping = TRUE;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE3E0);
    Bus.AmlStopping = FALSE;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemUnspecified) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemMaximum) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!Order() && !LbpAmlOwned() && !ModeRestored && !ThermalWoken);
}

static VOID
TestSleepAndWake(VOID)
{
    static const struct { SYSTEM_POWER_STATE State; ULONGLONG Down, Up; } Cases[] =
    {
        {PowerSystemSleeping1, 0xE35163E0, 0xE262E17161E4},
        {PowerSystemSleeping2, 0xE35263E0, 0xE262E17261E4},
        {PowerSystemSleeping3, 0xE35363E0, 0xE262E17361E4},
        {PowerSystemHibernate, 0xE35464E0, 0xE262E17461E4},
    };
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        HOST_CHECK(LbpSetSystemState(&Bus, Cases[I].State) == STATUS_SUCCESS);
        HOST_CHECK(Order() == Cases[I].Down && EventState == Cases[I].State && ThermalWoken == I);
        HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(Order() == Cases[I].Up && EventState == PowerSystemWorking && ThermalWoken == I + 1 && ModeRestored == I + 1);
        /* A system that did not sleep has nothing to wake from */
        HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(!Order() && ThermalWoken == I + 1 && !LbpAmlOwned());
    }

    ThermalWoken = ModeRestored = 0;
}

static ULONGLONG
Wake(VOID)
{
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemSleeping3) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE35363E0);
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
    return Order();
}

VOID LbpStartWake(PBUS_DEVICE Device) { HOST_CHECK(Device->Pci); }
NTSTATUS LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Device, POWER_STATE_TYPE Type, POWER_STATE State) { return State; }

#include "acpi_start.h"

static NTSTATUS
StartLine(ULONG Gsi, USHORT Flags)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request = {0};
    BUS_DEVICE Device = {.Pci = TRUE, .Parent = &Bus};
    NTSTATUS Status;
    CM_RESOURCE_LIST Raw = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Raw.List->PartialResourceList.PartialDescriptors;

    KeInitializeMutex(&Device.Lock, 0);
    Device.PciConfig.u.type0.InterruptPin = 1;
    Raw.Count = 1;
    Raw.List->PartialResourceList.Count = 1;
    Item->Type = CmResourceTypeInterrupt;
    Item->Flags = Flags;
    Item->u.Interrupt.Vector = Item->u.Interrupt.Level = Gsi;
    Request.Irp.StackCount = Request.Irp.CurrentLocation = 1;
    Request.Irp.Tail.Overlay.CurrentStackLocation = Request.Stack;
    Request.Stack->Parameters.StartDevice.AllocatedResources = &Raw;
    Status = LbpStart(&Device, &Request.Irp);
    HOST_CHECK(Device.Started == NT_SUCCESS(Status));
    HOST_CHECK(!Device.Lock.OwnerThread && !LbpAmlOwned());
    return Status;
}

static NTSTATUS
UseLine(PVOID Parameter)
{
    return StartLine(*(PULONG)Parameter, 0);
}

/* Every line chosen for a link moves the start of the next search by one; 420 starts bring every list tried here back to its first line */
static ULONG Chosen;

static ULONG
Choose(AML_CONTEXT *Context, AML_NODE *Link)
{
    HAL_ACPI_PCI_ROUTE_ENTRY Route = {0};

    if (!LbpLink(Context, Link, 0, &Route))
        return 0;
    ++Chosen;
    return Route.Gsi;
}

static VOID
StartAt(AML_CONTEXT *Context, AML_NODE *Link, ULONG Turn)
{
    UCHAR Bytes[] = {0x23, 0x20, 0, 0x18, 0x79, 0};
    AML_NODE *Prs = AmlChild(Link, "_PRS");
    AML_VALUE Saved = Prs->Value, Single = {.Kind = AmlBuffer, .Size = sizeof(Bytes), .Bytes = Bytes};

    Prs->Value = Single;
    while (Chosen % 420 != Turn)
    {
        HOST_CHECK(Choose(Context, Link) == 5);
        LbpDiscardLinks();
    }
    Prs->Value = Saved;
}

static VOID
TestDisabledLink(PCSTR Path, ULONG Turn, ULONG Gsi, const UCHAR *Expected, ULONG Size)
{
    HAL_ACPI_PCI_ROUTE_ENTRY Route = {.Pin = 1};
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Link = Firmware(Path), *Now = AmlChild(Link, "NOW_");
    BOOLEAN Found;
    PEER First, Second;
    AML_VALUE Result;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    StartAt(&Context, Link, Turn);
    Found = LbpLink(&Context, Link, 0, &Route);
    Chosen += Found;
    HOST_CHECK(!LbpLink(&Context, Link, 1, &Route));
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    HOST_CHECK(Found && Route.Gsi == Gsi);
    HOST_CHECK(!Order());
    if (!Found || Route.Gsi != Gsi)
    {
        LbpAcquireAml();
        LbpDiscardLinks();
        LbpReleaseAml();
        return;
    }
    HOST_CHECK(Route.Polarity == HAL_ACPI_POLARITY_LOW && Route.TriggerMode == HAL_ACPI_TRIGGER_LEVEL);
    LbpRoutes = &Route;
    LbpRouteCount = 1;
    HOST_CHECK(StartLine(Gsi, CM_RESOURCE_INTERRUPT_MESSAGE) == STATUS_SUCCESS);
    HOST_CHECK(StartLine(Gsi + 1, 0) == STATUS_CONFLICTING_ADDRESSES);
    HOST_CHECK(!Order());
    HOST_CHECK(Wake() == 0xE262E17361E4);
    Firmware("\\HOLD")->Value.Number = 1;
    StartPeer(&First, UseLine, &Gsi);
    HOST_CHECK(!First.Done);
    StartPeer(&Second, UseLine, &Gsi);
    HOST_CHECK(!Second.Done);
    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(LbpValue(&Context, LbpNamespace, "NEXT", &Result));
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    HOST_CHECK(JoinPeer(&First) == STATUS_SUCCESS);
    HOST_CHECK(JoinPeer(&Second) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xD2);
    HOST_CHECK(Now->Value.Size == Size && !memcmp(Now->Value.Bytes, Expected, Size));
    HOST_CHECK(StartLine(Gsi, 0) == STATUS_SUCCESS);
    HOST_CHECK(!Order());
    memset(Now->Value.Bytes, 0, Now->Value.Size);
    HOST_CHECK(Wake() == 0xE262E173D261E4);
    HOST_CHECK(Now->Value.Size == Size && !memcmp(Now->Value.Bytes, Expected, Size));
    LbpRoutes = NULL;
    LbpRouteCount = 0;
    LbpAcquireAml();
    LbpDiscardLinks();
    LbpReleaseAml();
}

static VOID
TestLinkOrder(VOID)
{
    /* The lines two links got, one after the other, in three boots of Windows 11 */
    static const struct
    {
        ULONG Start, Count;
        struct { UCHAR Extended, Lines[7]; ULONG First, Second; } Steps[7];
    } Boots[] = {
        {4, 4, {{0, {5, 10, 11}, 10, 11}, {0, {5, 6, 10, 11}, 10, 11}, {0, {4, 5, 6, 10, 11, 14, 15}, 5, 6}, {0, {3, 5, 7, 10, 11}, 3, 5}}},
        {5, 7, {{0, {5, 10, 11}, 11, 5}, {0, {5, 6, 10, 11}, 11, 5}, {0, {4, 5, 6, 10, 11, 14, 15}, 6, 10}, {0, {3, 5, 7, 10, 11}, 5, 10},
                {0, {5, 10, 11}, 10, 11}, {0, {5, 6, 10, 11}, 11, 5}, {0, {4, 5, 6, 10, 11, 14, 15}, 10, 11}}},
        {5, 6, {{1, {5, 10, 11}, 11, 5}, {1, {5, 6, 10, 11}, 11, 5}, {1, {11, 10, 6, 5}, 10, 6}, {1, {16, 17, 18, 19, 20}, 17, 18},
                {1, {22, 18, 16, 21, 19}, 21, 19}, {1, {5, 10, 11}, 5, 10}}}
    };
    AML_NODE *A = Firmware("\\_SB.LNKC"), *B = Firmware("\\_SB.LNKD");
    AML_NODE *PrsA = AmlChild(A, "_PRS"), *PrsB = AmlChild(B, "_PRS");
    AML_VALUE SavedA = PrsA->Value, SavedB = PrsB->Value;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Boots); ++I)
    {
        StartAt(&Context, A, Boots[I].Start);
        for (ULONG J = 0; J < Boots[I].Count; ++J)
        {
            UCHAR Bytes[5 + 4 * 7 + 2] = {0x23, 0, 0, 0x18, 0x79, 0};
            AML_VALUE List = {.Kind = AmlBuffer, .Size = 6, .Bytes = Bytes};
            const UCHAR *Lines = Boots[I].Steps[J].Lines;
            ULONG Count = 0, First, Second;

            while (Count < 7 && Lines[Count])
                ++Count;
            if (Boots[I].Steps[J].Extended)
            {
                Bytes[0] = 0x89;
                Bytes[1] = (UCHAR)(2 + 4 * Count);
                Bytes[2] = 0;
                Bytes[3] = 0xd;
                Bytes[4] = (UCHAR)Count;
                for (ULONG K = 0; K < Count; ++K)
                    Bytes[5 + 4 * K] = Lines[K];
                Bytes[5 + 4 * Count] = 0x79;
                List.Size = 7 + 4 * Count;
            }
            else
            {
                for (ULONG K = 0; K < Count; ++K)
                    Bytes[1 + Lines[K] / 8] |= (UCHAR)(1u << (Lines[K] % 8));
            }
            PrsA->Value = PrsB->Value = List;
            First = Choose(&Context, A);
            Second = Choose(&Context, B);
            HOST_CHECK_MSG(First == Boots[I].Steps[J].First && Second == Boots[I].Steps[J].Second,
                           "boot %u step %u chose %u and %u", I, J, First, Second);
            LbpDiscardLinks();
        }
    }
    PrsA->Value = SavedA;
    PrsB->Value = SavedB;
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
}

static VOID
TestLinkChoices(VOID)
{
    static const struct
    {
        USHORT Mask;
        ULONG First, Second;
    } Cases[] = {
        {0x0c00, 10, 11}, {0x0c20, 11, 5}, {0x0ca8, 10, 10}, {0xcc70, 6, 10},
        {0x0c60, 10, 11}, {0x0c68, 6, 10}, {0x4c68, 6, 10}, {0xcce8, 6, 10},
        {0x0082, 7, 7}, {0x0080, 7, 7},
        {0x2117, 4, 4}, {0x2507, 10, 10}, {0x0002, 1, 1}
    };
    AML_NODE *A = Firmware("\\_SB.LNKC"), *B = Firmware("\\_SB.LNKD"), *Owner = Firmware("\\_SB.LNKB");
    AML_NODE *PrsA = AmlChild(A, "_PRS"), *PrsB = AmlChild(B, "_PRS"), *Sta = AmlChild(A, "_STA");
    AML_VALUE SavedA = PrsA->Value, SavedB = PrsB->Value;
    UCHAR Bytes[] = {0x23, 0, 0, 0x18, 0x79, 0};
    UCHAR Extended[] = {0x89, 6, 0, 0xd, 1, 0, 0, 0, 0, 0x79, 0};
    AML_VALUE Mask = {.Kind = AmlBuffer, .Size = sizeof(Bytes), .Bytes = Bytes};
    BUS_DEVICE Device = {.Node = Owner};
    CM_RESOURCE_LIST Boot = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt = Boot.List->PartialResourceList.PartialDescriptors;
    HAL_ACPI_PCI_ROUTE_ENTRY Route = {0};
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    ULONG I;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    PrsA->Value = PrsB->Value = Mask;
    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        StartAt(&Context, A, 2);
        memcpy(Bytes + 1, &Cases[I].Mask, 2);
        Route.Gsi = Choose(&Context, A);
        HOST_CHECK_MSG(Route.Gsi == Cases[I].First, "mask %x first %u", Cases[I].Mask, Route.Gsi);
        Route.Gsi = Choose(&Context, B);
        HOST_CHECK_MSG(Route.Gsi == Cases[I].Second, "mask %x second %u", Cases[I].Mask, Route.Gsi);
        HOST_CHECK(LbpLink(&Context, A, 0, &Route) && Route.Gsi == Cases[I].First);
        LbpDiscardLinks();
    }
    Bytes[1] = 1;
    Bytes[2] = 0;
    PrsB->Value.Bytes = Extended;
    PrsB->Value.Size = sizeof(Extended);
    HOST_CHECK(!LbpLink(&Context, A, 0, &Route));
    HOST_CHECK(!LbpLink(&Context, B, 0, &Route));
    HOST_CHECK(!LbpLinks);
    LbpDiscardLinks();
    Bytes[1] |= 1u << 5;
    Extended[5] = 18;
    HOST_CHECK(Choose(&Context, A) == 5);
    HOST_CHECK(Choose(&Context, B) == 18);
    LbpDiscardLinks();
    PrsA->Value = SavedA;
    PrsB->Value = SavedB;
    Boot.Count = Boot.List->PartialResourceList.Count = 1;
    Interrupt->Type = CmResourceTypeInterrupt;
    Interrupt->u.Interrupt.Vector = 10;
    Owner->Binding = &Device;
    Device.Resources = &Boot;
    StartAt(&Context, A, 2);
    HOST_CHECK(Choose(&Context, A) == 11);
    LbpDiscardLinks();
    Device.FirmwareDisabled = TRUE;
    StartAt(&Context, A, 2);
    HOST_CHECK(Choose(&Context, A) == 10);
    LbpDiscardLinks();
    Device.FirmwareDisabled = FALSE;
    Owner->Absent = TRUE;
    StartAt(&Context, A, 2);
    HOST_CHECK(Choose(&Context, A) == 10);
    LbpDiscardLinks();
    Owner->Absent = FALSE;
    Interrupt->u.Interrupt.Vector = 18;
    StartAt(&Context, B, 2);
    HOST_CHECK(Choose(&Context, B) == 20);
    LbpDiscardLinks();
    Interrupt->u.Interrupt.Vector = 4;
    PrsA->Value = Mask;
    Bytes[1] = 0x10;
    Bytes[2] = 0x04;
    StartAt(&Context, A, 2);
    HOST_CHECK(Choose(&Context, A) == 10);
    LbpDiscardLinks();
    Bytes[2] = 0;
    StartAt(&Context, A, 2);
    HOST_CHECK(Choose(&Context, A) == 4);
    LbpDiscardLinks();
    Owner->Binding = NULL;
    PrsA->Value = SavedA;
    Sta->Value.Number = 0;
    AmlChild(A, "_CRS")->Value.Bytes[2] = 8;
    StartAt(&Context, A, 2);
    HOST_CHECK(Choose(&Context, A) == 10);
    LbpDiscardLinks();
    AmlChild(A, "_CRS")->Value.Bytes[2] = 0;
    Sta->Value.Number = 9;
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
}

static VOID
TestUnrepresentable(VOID)
{
    AML_NODE *Node = Firmware("\\_SB.LNKC");
    AML_NODE *Sta = AmlChild(Node, "_STA");
    BUS_DEVICE Device = {.Parent = &Bus, .Node = Node};
    CM_RESOURCE_LIST Raw = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Raw.List->PartialResourceList.PartialDescriptors;

    Raw.Count = Raw.List->PartialResourceList.Count = 1;
    Item->Type = CmResourceTypeInterrupt;
    Item->u.Interrupt.Vector = 16;
    Node->Binding = &Device;
    KeInitializeMutex(&Device.Lock, 0);
    KeWaitForSingleObject(&Device.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpAssignResources(&Device, &Raw) == STATUS_UNSUCCESSFUL);
    Sta->Value.Number = 15;
    HOST_CHECK(LbpAssignResources(&Device, &Raw) == STATUS_SUCCESS);
    HOST_CHECK(!Order());
    Device.FirmwareDisabled = TRUE;
    Item->u.Interrupt.Vector = 10;
    Sta->Value.Number = 9;
    HOST_CHECK(LbpAssignResources(&Device, &Raw) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Order() == 0xD2);
    HOST_CHECK(Device.FirmwareDisabled);
    Sta->Value.Number = 15;
    HOST_CHECK(LbpAssignResources(&Device, &Raw) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xD2);
    HOST_CHECK(!Device.FirmwareDisabled && !Device.Resources);
    HOST_CHECK(!LbpAmlOwned());
    Sta->Value.Number = 9;
    KeReleaseMutex(&Device.Lock, FALSE);
    Node->Binding = NULL;
}

static VOID
TestFailedPts(AML_NODE *Now, const UCHAR *Changed, const UCHAR *Before, ULONG Size)
{
    static const struct { SYSTEM_POWER_STATE State; ULONGLONG Down, Up; } Cases[] =
    {
        {PowerSystemSleeping1, 0xE35163E0, 0xE262E171D1A161E4},
        {PowerSystemSleeping3, 0xE35363E0, 0xE262E173D1A161E4},
        {PowerSystemHibernate, 0xE35464E0, 0xE262E174D1A161E4},
    };
    AML_NODE *Power = Firmware("\\_SB.PWRA");
    ULONG I;

    Firmware("\\FAIL")->Value.Number = 1;
    Power->PowerUsers = 1;
    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        ULONG Wakes = ThermalWoken, Restores = ModeRestored;

        HOST_CHECK(LbpSetSystemState(&Bus, Cases[I].State) == STATUS_SUCCESS);
        HOST_CHECK(Order() == Cases[I].Down && EventState == Cases[I].State);
        HOST_CHECK(LbpSleepState == Cases[I].State && !LbpAmlOwned());
        memcpy(Now->Value.Bytes, Changed, Size);
        Firmware("\\STAA")->Value.Number = 0;
        HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(Order() == Cases[I].Up && EventState == PowerSystemWorking);
        HOST_CHECK(LbpSleepState == PowerSystemWorking && !LbpAmlOwned());
        HOST_CHECK(Now->Value.Size == Size && !memcmp(Now->Value.Bytes, Before, Size));
        HOST_CHECK(Read("\\STAA") == 1 && Power->PowerUsers == 1 && !Power->PowerTransition);
        HOST_CHECK(ThermalWoken == Wakes + 1 && ModeRestored == Restores + 1);
        HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(!Order() && ThermalWoken == Wakes + 1 && ModeRestored == Restores + 1);
    }
    Power->PowerUsers = 0;
    Firmware("\\STAA")->Value.Number = 1;
    Firmware("\\FAIL")->Value.Number = 0;
}

/* A link gets back what its routes were read from, once, after \_WAK */
static VOID
TestLinks(VOID)
{
    static const UCHAR Changed[] = {0x23, 0x00, 0x08, 0x18, 0x79, 0x00};
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Settings;
    AML_NODE *Link = Firmware("\\_SB.LNKA"), *Now = Firmware("\\_SB.LNKA.NOW_");
    ULONG Pins = Link->Pins;
    UCHAR Before[32];

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(LbpValue(&Context, Link, "_CRS", &Settings) && Settings.Kind == AmlBuffer && Settings.Size == sizeof(Changed));
    memcpy(Before, Settings.Bytes, Settings.Size);
    LbpRememberLink(Link, &Settings);
    LbpRememberLink(Link, &Settings);
    /* This one cannot be set */
    LbpRememberLink(Firmware("\\_SB.LNKB"), &Settings);
    memset(Settings.Bytes, 0, Settings.Size);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    HOST_CHECK(LbpLinks && !LbpLinks->Next && LbpLinks->Node == Link);
    HOST_CHECK(Link->Pins == Pins + (Link->Table != NULL));

    HOST_CHECK(Now->Value.Kind == AmlBuffer && Now->Value.Size == sizeof(Changed));
    memcpy(Now->Value.Bytes, Changed, sizeof(Changed));
    HOST_CHECK(Wake() == 0xE262E173D161E4);
    HOST_CHECK(Now->Value.Size == sizeof(Changed) && !memcmp(Now->Value.Bytes, Before, sizeof(Changed)));
    TestFailedPts(Now, Changed, Before, sizeof(Changed));
    LbpAcquireAml();
    LbpDiscardLinks();
    LbpReleaseAml();
    HOST_CHECK(Link->Pins == Pins);
}

/* Only a resource that is off and still used is switched on, in resource order */
static VOID
TestPowerResources(VOID)
{
    AML_NODE *A = Firmware("\\_SB.PWRA"), *B = Firmware("\\_SB.PWRB"), *C = Firmware("\\_SB.PWRC");

    A->PowerUsers = 2;
    B->PowerUsers = 1;
    HOST_CHECK(Wake() == 0xE262E17361E4);

    Firmware("\\STAA")->Value.Number = Firmware("\\STAB")->Value.Number = Firmware("\\STAC")->Value.Number = 0;
    HOST_CHECK(Wake() == 0xE262E173A1B161E4);
    HOST_CHECK(Read("\\STAA") == 1 && Read("\\STAB") == 1 && !Read("\\STAC"));
    HOST_CHECK(A->PowerUsers == 2 && B->PowerUsers == 1 && !C->PowerUsers);

    Firmware("\\STAB")->Value.Number = 0;
    HOST_CHECK(Wake() == 0xE262E173B161E4);
    HOST_CHECK(!A->PowerTransition && !B->PowerTransition && !C->PowerTransition);
    A->PowerUsers = B->PowerUsers = 0;
}

static VOID
TestRtc(VOID)
{
    HALP_SLEEP_STATE State = {.SystemState = PowerSystemSleeping3, .SleepTypeA = 2};
    ULONG I;

    for (I = 0; I < 4; ++I)
    {
        Reset();
        HalpFixedAcpiDescTable.flags = I == 1 ? 1u << 7 : I == 2 ? 1u << 6 : 0;
        if (I == 3)
            HalpFixedAcpiDescTable.boot_arch = CMOS_RTC_NOT_PRESENT;
        LbpRegisterSleepStates(&Bus);
        HOST_CHECK(RtcState[0] == (I < 2) && RtcState[2] == (I < 2));
        HOST_CHECK(RtcState[3] == (I == 1));
    }

    Reset();
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(HalSetWakeAlarm && HalSetWakeEnable);
    if (!HalSetWakeAlarm || !HalSetWakeEnable)
        return;

    HostSetInterruptTime(10000000);
    AlarmCmos[RTC_REGISTER_B] = 0x52;
    AlarmEnabled = 0x120;
    HalSetWakeAlarm(39000000, 39000000);
    HalSetWakeEnable(TRUE);
    HalpSleepEnterState(&State);
    HOST_CHECK(AlarmCmos[1] == 1 && AlarmCmos[3] == 0 && AlarmCmos[5] == 0 && AlarmCmos[RTC_REGISTER_B] == 0x22);
    HOST_CHECK(AlarmEnabled == 0x520 && (Control[0] & 0x2000));
    HalSetWakeEnable(FALSE);
    HOST_CHECK(AlarmEnabled == 0x120 && AlarmCmos[RTC_REGISTER_B] == 0x52 && !Locked);

    WriteCount = Flushes = 0;
    HalSetWakeAlarm(900000000000ULL, 900000000000ULL);
    HalSetWakeEnable(TRUE);
    HalpSleepEnterState(&State);
    HOST_CHECK(!Flushes && AlarmEnabled == 0x120);
    HalSetWakeEnable(FALSE);

    HalSetWakeAlarm(39000000, 39000000);
    HalSetWakeEnable(TRUE);
    RefuseEnable = TRUE;
    HalpSleepEnterState(&State);
    HOST_CHECK(!Flushes && AlarmEnabled == 0x120);
    HalSetWakeEnable(FALSE);
    RefuseEnable = FALSE;
    HOST_CHECK(AlarmCmos[RTC_REGISTER_B] == 0x52 && !Locked);

    WriteCount = 0;
    HalSetWakeAlarm(39000000, 39000000);
    HalSetWakeEnable(TRUE);
    ++Today.Day;
    HalpSleepEnterState(&State);
    HOST_CHECK(!WriteCount && !Flushes && AlarmEnabled == 0x120);
    HalSetWakeEnable(FALSE);
    --Today.Day;

    HalpFixedAcpiDescTable.day_alarm_index = 0x0D;
    AlarmCmos[0x0D] = 0xC0;
    HalSetWakeAlarm(864040000000ULL, 864040000000ULL);
    HalSetWakeEnable(TRUE);
    HalpSleepEnterState(&State);
    HOST_CHECK(Flushes == 1 && AlarmCmos[0x0D] == 0xD4 && AlarmCmos[1] == 1);
    HalSetWakeEnable(FALSE);
    HOST_CHECK(AlarmEnabled == 0x120 && AlarmCmos[RTC_REGISTER_B] == 0x52 && AlarmCmos[0x0D] == 0xC0);

    WriteCount = Flushes = 0;
    HalSetWakeAlarm(29ULL * 864000000000, 29ULL * 864000000000);
    HalSetWakeEnable(TRUE);
    HalpSleepEnterState(&State);
    HOST_CHECK(!Flushes && !WriteCount);
    HalSetWakeEnable(FALSE);

    HalpFixedAcpiDescTable.month_alarm_index = 0x0E;
    HalSetWakeAlarm(39000000, 39000000);
    HalSetWakeEnable(TRUE);
    HalpSleepEnterState(&State);
    HOST_CHECK(Flushes == 1 && AlarmCmos[0x0E] == 0x12);
    HalSetWakeEnable(FALSE);
    HOST_CHECK(!AlarmCmos[0x0E] && !Locked && AlarmEnabled == 0x120);
}

int
main(void)
{
    LoadFirmware(TEST_AML);
    TestTypes();
    TestOff();
    TestSleepAndWake();
    TestLinkOrder();
    TestLinkChoices();
    TestDisabledLink("\\_SB.LNKC", 0, 10, (UCHAR[]){0x23, 0, 4, 0x18, 0x79, 0xe8, 0}, 7);
    TestDisabledLink("\\_SB.LNKD", 2, 18, (UCHAR[]){0x89, 6, 0, 0xd, 1, 18, 0, 0, 0, 0x79, 0, 0}, 12);
    TestLinks();
    TestUnrepresentable();
    TestPowerResources();
    TestFixedHardware(FALSE, FALSE);
    TestFixedHardware(TRUE, FALSE);
    TestFixedHardware(FALSE, TRUE);
    TestReducedHardware();
    TestRefused();
    TestRtc();
    return HOST_CHECK_DONE();
}

#endif
