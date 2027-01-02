/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sleep and wake states of firmware devices and the requests that wait for a wake signal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The devices come from IoAcpiWake.asl and IoPciWake.asl, on a machine whose firmware offers S3 and S4 */

#include <kmt_test.h>
#include <acpiioct.h>

#define NDEBUG
#include <debug.h>

#define DEVICE_COUNT 0x51
#define WAITER_COUNT 5
#define NOT_DONE ((NTSTATUS)0x12345678)

/*
 * The device state in S0 to S5, the states between D0 and D3 the device has, the states it can signal from,
 * the deepest device state and the deepest system state for a wake signal; '-' stands for none
 */
static const char *const Expected[DEVICE_COUNT] =
{
    "00-033 -- ---- - -", "00-233 -- ---- - -", "01-133 -- ---- - -", "00-033 -- 0--- 0 3",
    "03-333 -- ---3 3 4", "03-333 -- ---3 3 5", "00-033 -- 0--- 0 0", "00-233 -- --2- 2 3",
    "03-233 -- ---3 3 3", "00-033 -- --2- 2 3", "03-233 -- ---3 3 4", "00-033 -- 0--- 0 3",
    "00-033 12 0--- 0 3", "00-033 12 ---- - -", "03-333 -2 ---3 3 3", "03-333 -- ---3 3 3",
    "00-033 -- 0--- 0 3", "03-333 -- ---3 3 3", "00-033 -- ---- - -", "01-033 -- -1-- 1 1",
    "00-033 -- ---- - -", "00-033 -- 0--- 0 3", "00-033 -- ---- - -", "00-333 -- -1-- 1 3",
    "00-033 -- --2- 2 4", "03-133 -- ---3 3 4", "00-033 -- -1-- 1 4", "03-333 -- ---3 3 3",
    "00-033 -- 0--- 0 3", "03-333 -- ---3 3 3", "03-333 12 ---3 3 4", "00-033 -- 0--- 0 3",
    "03-333 -- ---- - -", "00-033 -- ---- - -", "03-233 -- --2- 2 3", "03-333 -- ---3 3 4",
    "03-133 -- ---3 3 4", "00-033 -- 0--- 0 3", "00-033 -- 0--- 0 3", "00-033 -- 0--- 0 3",
    "00-133 -- 0--- 0 3", "01-133 12 -1-- 1 3", "03-333 -- --2- 2 3", "03-333 -- ---3 3 4",
    "03-133 -- ---3 3 5", "01-033 -- 0--- 0 3", "00-033 -- 0--- 0 1", "00-033 -- --2- 2 4",
    "00-033 -- --2- 2 3", "00-033 -- --2- 2 3", "00-033 -- -1-- 1 4", "03-033 -- ---- - -",
    "01-133 1- ---- - -", "03-233 -2 ---- - -", "01-033 -- -1-- 1 1", "03-033 -- ---3 3 1",
    "01-333 -- ---3 3 3", "00-333 -- ---3 3 3", "03-333 -- ---3 3 4", "02-133 -- ---- - -",
    "01-333 -- ---- - -", "03-333 -- ---3 3 3", "00-033 -- ---- - -", "00-033 -- ---- - -",
    "00-033 -- 0--- 0 3", "00-233 -- ---- - -", "00-033 -- --2- 2 4", "00-033 -- -1-- 1 3",
    "00-033 -- --2- 2 3", "00-033 -- -1-- 1 4", "02-033 -- ---3 3 1", "00-333 -- ---- - -",
    "01-333 1- ---- - -", "02-033 -- ---- - -", "00-033 -- --2- 2 4", "00-033 -- --2- 2 1",
    "00-033 -- --2- 2 3", "00-033 -- -1-- 1 3", "02-233 12 --2- 2 3", "01-133 12 -1-- 1 4",
    "03-333 -- --2- 2 4",
};

static PDEVICE_OBJECT Devices[DEVICE_COUNT];
static PDEVICE_OBJECT Waiters[WAITER_COUNT];

/* The number in ACPI\\LNTWnnnn, or DEVICE_COUNT */
static ULONG
DeviceNumber(PDEVICE_OBJECT Device, PCWSTR Prefix, ULONG Limit)
{
    WCHAR Ids[256];
    PWSTR Id;
    ULONG Length, Number;
    UNICODE_STRING Text;

    RtlZeroMemory(Ids, sizeof(Ids));
    if (!NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyHardwareID, sizeof(Ids) - 2 * sizeof(WCHAR), Ids, &Length)))
        return Limit;
    for (Id = Ids; *Id; Id += wcslen(Id) + 1)
    {
        if (_wcsnicmp(Id, Prefix, 9))
            continue;
        RtlInitUnicodeString(&Text, Id + 9);
        if (NT_SUCCESS(RtlUnicodeStringToInteger(&Text, 16, &Number)) && Number < Limit)
            return Number;
    }
    return Limit;
}

static VOID
FindDevices(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index, Number;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(*List), 'kWmK');
    if (List && NT_SUCCESS(IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(*List), &Count)))
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (!(List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE))
            {
                ObDereferenceObject(List[Index]);
                continue;
            }
            Number = DeviceNumber(List[Index], L"ACPI\\LNTW", DEVICE_COUNT);
            if (Number < DEVICE_COUNT && !Devices[Number])
            {
                Devices[Number] = List[Index];
                continue;
            }
            Number = DeviceNumber(List[Index], L"ACPI\\LNTQ", WAITER_COUNT);
            if (Number < WAITER_COUNT && !Waiters[Number])
                Waiters[Number] = List[Index];
            else
                ObDereferenceObject(List[Index]);
        }
    }
    if (List)
        ExFreePoolWithTag(List, 'kWmK');
    ObDereferenceObject(Driver);
}

static NTSTATUS
QueryCapabilities(PDEVICE_OBJECT Device, PDEVICE_CAPABILITIES Capabilities)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Capabilities, sizeof(*Capabilities));
    Capabilities->Size = sizeof(*Capabilities);
    Capabilities->Version = 1;
    Capabilities->Address = Capabilities->UINumber = MAXULONG;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_CAPABILITIES;
    Stack->Parameters.DeviceCapabilities.Capabilities = Capabilities;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static CHAR
DeviceDigit(DEVICE_POWER_STATE State)
{
    return (CHAR)(State == PowerDeviceUnspecified ? '-' : '0' + State - PowerDeviceD0);
}

static VOID
TestCapabilities(PCSTR Name, ULONG Number, PDEVICE_OBJECT Device, PCSTR States)
{
    DEVICE_CAPABILITIES Capabilities;
    CHAR Text[] = "...... .. .... . .";
    NTSTATUS Status;
    ULONG I;

    Status = QueryCapabilities(Device, &Capabilities);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    for (I = 0; I < 6; I++)
        Text[I] = DeviceDigit(Capabilities.DeviceState[PowerSystemWorking + I]);
    Text[7] = Capabilities.DeviceD1 ? '1' : '-';
    Text[8] = Capabilities.DeviceD2 ? '2' : '-';
    Text[10] = Capabilities.WakeFromD0 ? '0' : '-';
    Text[11] = Capabilities.WakeFromD1 ? '1' : '-';
    Text[12] = Capabilities.WakeFromD2 ? '2' : '-';
    Text[13] = Capabilities.WakeFromD3 ? '3' : '-';
    Text[15] = DeviceDigit(Capabilities.DeviceWake);
    Text[17] = (CHAR)(Capabilities.SystemWake == PowerSystemUnspecified ? '-' : '0' + Capabilities.SystemWake - PowerSystemWorking);
    ok(!strcmp(Text, States), "%s%02lX: %s, expected %s\n", Name, Number, Text, States);
    ok(Capabilities.DeviceState[PowerSystemUnspecified] == PowerDeviceUnspecified, "%s%02lX: state %d for no system state\n",
       Name, Number, Capabilities.DeviceState[PowerSystemUnspecified]);
    ok(!Capabilities.D1Latency && !Capabilities.D2Latency && !Capabilities.D3Latency, "%s%02lX: latencies %lu %lu %lu\n",
       Name, Number, Capabilities.D1Latency, Capabilities.D2Latency, Capabilities.D3Latency);
}

typedef struct _WAITER
{
    KEVENT Event;
    volatile NTSTATUS Status;
    PIRP Irp;
} WAITER;

static NTSTATUS
EvaluateOn(PDEVICE_OBJECT Device, PCSTR Method, PULONG Result)
{
    ACPI_EVAL_INPUT_BUFFER Input;
    UCHAR Buffer[64];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(Input.MethodName, Method, 4);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Device, &Input, sizeof(Input), Buffer, sizeof(Buffer), FALSE, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status) && Result)
        *Result = Output->Argument[0].Argument;
    return Status;
}

/* A driver of the device may keep the request to itself, so the bus is asked as well */
static NTSTATUS
Evaluate(PDEVICE_OBJECT Device, PCSTR Method, PULONG Result)
{
    NTSTATUS Status = EvaluateOn(Device, Method, Result);
    PDEVICE_OBJECT Base;

    if (NT_SUCCESS(Status))
        return Status;
    Base = IoGetDeviceAttachmentBaseRef(Device);
    Status = EvaluateOn(Base, Method, Result);
    ObDereferenceObject(Base);
    return Status;
}

static VOID NTAPI
WaiterDone(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PVOID Context, PIO_STATUS_BLOCK IoStatus)
{
    WAITER *Waiter = Context;

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(State);

    Waiter->Status = IoStatus->Status;
    KeSetEvent(&Waiter->Event, IO_NO_INCREMENT, FALSE);
}

static VOID
Send(WAITER *Waiter, PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State)
{
    NTSTATUS Status;

    KeInitializeEvent(&Waiter->Event, NotificationEvent, FALSE);
    Waiter->Status = NOT_DONE;
    Waiter->Irp = NULL;
    Status = PoRequestPowerIrp(Device, Minor, State, WaiterDone, Waiter, Minor == IRP_MN_WAIT_WAKE ? &Waiter->Irp : NULL);
    ok_eq_hex(Status, STATUS_PENDING);
}

/* Requests to one device arrive one after the other: this one has once the next is answered */
static VOID
SendWait(WAITER *Waiter, PDEVICE_OBJECT Device, POWER_STATE State)
{
    POWER_STATE Power = {.DeviceState = PowerDeviceD0};
    WAITER Query;

    Send(Waiter, Device, IRP_MN_WAIT_WAKE, State);
    Send(&Query, Device, IRP_MN_QUERY_POWER, Power);
    KeWaitForSingleObject(&Query.Event, Executive, KernelMode, FALSE, NULL);
}

static VOID
Ask(WAITER *Waiter, ULONG Number, SYSTEM_POWER_STATE State)
{
    POWER_STATE Power = {.SystemState = State};

    SendWait(Waiter, Waiters[Number], Power);
}

static VOID
SetDevice(ULONG Number, DEVICE_POWER_STATE State)
{
    POWER_STATE Power = {.DeviceState = State};
    WAITER Waiter;

    Send(&Waiter, Waiters[Number], IRP_MN_SET_POWER, Power);
    KeWaitForSingleObject(&Waiter.Event, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Waiter.Status, STATUS_SUCCESS);
}

/* What the firmware was last told, the state of the power resource of LQ00 in the upper half */
static VOID
CheckTold(ULONG Number, ULONG Told, INT Line)
{
    ULONG Result = 0;
    NTSTATUS Status = Evaluate(Waiters[Number], "WHAT", &Result);

    ok(Status == STATUS_SUCCESS && Result == Told, "line %d, device %lu: told 0x%lx (0x%08lx), expected 0x%lx\n", Line, Number, Result, Status, Told);
}
#define TOLD(Number, Told) CheckTold(Number, Told, __LINE__)

/* A request that should have ended is not left behind */
static VOID
CheckEnd(WAITER *Waiter, NTSTATUS Status, INT Line)
{
    ok(Waiter->Status == Status, "line %d: status 0x%08lx, expected 0x%08lx\n", Line, Waiter->Status, Status);
    if (Waiter->Status == NOT_DONE && Status != NOT_DONE)
    {
        IoCancelIrp(Waiter->Irp);
        KeWaitForSingleObject(&Waiter->Event, Executive, KernelMode, FALSE, NULL);
    }
}
#define STATE(Waiter, Status) CheckEnd(Waiter, Status, __LINE__)

static VOID
Cancel(WAITER *Waiter)
{
    if (Waiter->Status != NOT_DONE)
        return;
    IoCancelIrp(Waiter->Irp);
    KeWaitForSingleObject(&Waiter->Event, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Waiter->Status, STATUS_CANCELLED);
}

static VOID
TestRequests(ULONG Number, SYSTEM_POWER_STATE Deepest, ULONG Armed, ULONG Disarmed)
{
    WAITER First, Second;
    SYSTEM_POWER_STATE State;
    NTSTATUS Status;

    /* The firmware is told at the start of the device that it is not to wake the system */
    TOLD(Number, 0);
    for (State = PowerSystemWorking; State <= PowerSystemShutdown; State++)
    {
        Ask(&First, Number, State);
        TOLD(Number, State > Deepest ? (State == PowerSystemWorking ? 0 : Disarmed) : Armed);
        STATE(&First, State > Deepest ? STATUS_INVALID_DEVICE_STATE : NOT_DONE);
        Cancel(&First);
        TOLD(Number, Disarmed);
    }

    /* Any number of requests wait, the device stays armed until the last one is gone */
    Ask(&First, Number, PowerSystemWorking);
    Ask(&Second, Number, Deepest);
    TOLD(Number, Armed);
    STATE(&First, NOT_DONE);
    STATE(&Second, NOT_DONE);
    Cancel(&First);
    TOLD(Number, Armed);
    STATE(&Second, NOT_DONE);
    Cancel(&Second);
    TOLD(Number, Disarmed);

    /* One signal ends them all; another notification ends none */
    Ask(&First, Number, PowerSystemWorking);
    Ask(&Second, Number, Deepest);
    Status = Evaluate(Waiters[Number], "CHCK", NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    TOLD(Number, Armed);
    STATE(&First, NOT_DONE);
    STATE(&Second, NOT_DONE);
    Status = Evaluate(Waiters[Number], "WAKE", NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KeWaitForSingleObject(&First.Event, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Second.Event, Executive, KernelMode, FALSE, NULL);
    STATE(&First, STATUS_SUCCESS);
    STATE(&Second, STATUS_SUCCESS);
    TOLD(Number, 0);
}

/* The power resource of _PRW is switched with the device, not with the request */
static VOID
TestWakePower(VOID)
{
    WAITER Waiter;
    NTSTATUS Status;

    SetDevice(0, PowerDeviceD3);
    TOLD(0, 0);
    /* The device can only signal from D0 */
    Ask(&Waiter, 0, PowerSystemWorking);
    TOLD(0, 0);
    STATE(&Waiter, STATUS_INVALID_DEVICE_STATE);
    SetDevice(0, PowerDeviceD0);
    TOLD(0, 0);

    Ask(&Waiter, 0, PowerSystemWorking);
    TOLD(0, 1);
    SetDevice(0, PowerDeviceD3);
    TOLD(0, 0x10001);
    SetDevice(0, PowerDeviceD0);
    TOLD(0, 0x10001);
    Status = Evaluate(Waiters[0], "WAKE", NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KeWaitForSingleObject(&Waiter.Event, Executive, KernelMode, FALSE, NULL);
    STATE(&Waiter, STATUS_SUCCESS);
    TOLD(0, 0x10000);
    SetDevice(0, PowerDeviceD3);
    TOLD(0, 0);
    SetDevice(0, PowerDeviceD0);
    TOLD(0, 0);
}

static VOID
TestNoWake(PDEVICE_OBJECT Device)
{
    POWER_STATE Power = {.SystemState = PowerSystemWorking};
    WAITER Waiter;

    SendWait(&Waiter, Device, Power);
    STATE(&Waiter, STATUS_NOT_IMPLEMENTED);
}

START_TEST(IoAcpiWake)
{
    ULONG I, Found = 0;

    FindDevices();
    for (I = 0; I < DEVICE_COUNT; I++)
        Found += Devices[I] != NULL;
    for (I = 0; I < WAITER_COUNT; I++)
        Found += Waiters[I] != NULL;
    if (!skip(Found, "The firmware has none of the devices of IoAcpiWake.asl\n"))
    {
        ok_eq_ulong(Found, (ULONG)(DEVICE_COUNT + WAITER_COUNT));
        if (Found == DEVICE_COUNT + WAITER_COUNT)
        {
            for (I = 0; I < DEVICE_COUNT; I++)
                TestCapabilities("LW", I, Devices[I], Expected[I]);
            TestRequests(0, PowerSystemSleeping3, 1, 0);
            TestRequests(1, PowerSystemSleeping3, 1, 0);
            TestRequests(3, PowerSystemHibernate, 0x301, 0x300);
            TestRequests(4, PowerSystemWorking, 1, 0);
            TestWakePower();
            TestNoWake(Devices[0]);
            TestNoWake(Waiters[2]);
        }
    }
    for (I = 0; I < DEVICE_COUNT; I++)
        if (Devices[I])
            ObDereferenceObject(Devices[I]);
    for (I = 0; I < WAITER_COUNT; I++)
        if (Waiters[I])
            ObDereferenceObject(Waiters[I]);
    RtlZeroMemory(Devices, sizeof(Devices));
    RtlZeroMemory(Waiters, sizeof(Waiters));
}

#define PCI_SLOTS 0x13
#define PCI_BEHIND PCI_SLOTS

/* The functions of IoPciWake.asl by slot, the last one is behind the root port in slot 0x11 */
static const char *const ExpectedPci[PCI_SLOTS + 1] =
{
    NULL, NULL, NULL, NULL, NULL,
    "0--033 12 ---- - -", "0--033 12 0--- 0 3", "0--233 12 ---3 3 4", "0--033 -- ---3 3 4",
    "0--033 -- ---- - -", "0--033 -- 0--- 0 3", "0--033 -- 0--- 0 3", "0--233 12 --2- 2 3",
    "0--333 -- ---- - -", "0--033 -- 0--- 0 3", "0--333 12 ---3 3 3", "0--333 -- ---3 3 4",
    NULL, "0--333 -- ---3 3 3", "0--333 -- ---- - -",
};

/* QEMU's teaching device and its Intel 82558 */
static BOOLEAN
IsTestFunction(PDEVICE_OBJECT Device)
{
    WCHAR Ids[512];
    ULONG Length;

    return NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyHardwareID, sizeof(Ids), Ids, &Length)) &&
           (!_wcsnicmp(Ids, L"PCI\\VEN_1234&DEV_11E8", 21) || !_wcsnicmp(Ids, L"PCI\\VEN_8086&DEV_1229", 21));
}

static VOID
FindFunctions(PDEVICE_OBJECT *Functions)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index, Address, Bus, Length, Slot;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(*List), 'kWmK');
    if (List && NT_SUCCESS(IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(*List), &Count)))
    {
        for (Index = 0; Index < Count; Index++)
        {
            Slot = 0;
            if ((List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) && IsTestFunction(List[Index]) &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyAddress, sizeof(Address), &Address, &Length)) &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length)))
            {
                Slot = Bus ? PCI_BEHIND : Address >> 16;
            }
            if (Slot && Slot <= PCI_SLOTS && ExpectedPci[Slot] && !Functions[Slot])
                Functions[Slot] = IoGetAttachedDeviceReference(List[Index]);
            ObDereferenceObject(List[Index]);
        }
    }
    if (List)
        ExFreePoolWithTag(List, 'kWmK');
    ObDereferenceObject(Driver);
}

/* A function that can signal PME is armed by the PCI bus: one request at a time, and only for a sleep */
static VOID
TestSignal(PDEVICE_OBJECT Device, BOOLEAN Firmware)
{
    WAITER First, Second;
    POWER_STATE Power;
    NTSTATUS Status;

    Waiters[0] = Device;
    Ask(&First, 0, PowerSystemWorking);
    STATE(&First, STATUS_INVALID_DEVICE_REQUEST);
    for (Power.SystemState = PowerSystemSleeping3; Power.SystemState <= PowerSystemHibernate; Power.SystemState++)
    {
        SendWait(&First, Device, Power);
        STATE(&First, NOT_DONE);
        SendWait(&Second, Device, Power);
        STATE(&Second, STATUS_DEVICE_BUSY);
        STATE(&First, NOT_DONE);
        if (Firmware)
        {
            /* The function did not signal, whatever the firmware says */
            TOLD(0, 0);
            Status = Evaluate(Device, "WAKE", NULL);
            ok_eq_hex(Status, STATUS_SUCCESS);
            TOLD(0, 0);
            STATE(&First, NOT_DONE);
        }
        Cancel(&First);
        SendWait(&First, Device, Power);
        STATE(&First, NOT_DONE);
        Cancel(&First);
    }
    Waiters[0] = NULL;
}

START_TEST(IoPciWake)
{
    PDEVICE_OBJECT Functions[PCI_SLOTS + 1] = {NULL};
    POWER_STATE Power = {.SystemState = PowerSystemWorking};
    WAITER Waiter;
    ULONG I, Found = 0, Wanted = 0;

    FindFunctions(Functions);
    for (I = 0; I <= PCI_SLOTS; I++)
    {
        Found += Functions[I] != NULL;
        Wanted += ExpectedPci[I] != NULL;
    }
    if (!skip(Found == Wanted, "%lu of the %lu functions of IoPciWake.asl found\n", Found, Wanted))
    {
        for (I = 0; I <= PCI_SLOTS; I++)
            if (ExpectedPci[I])
                TestCapabilities("slot ", I, Functions[I], ExpectedPci[I]);
        TestSignal(Functions[5], FALSE);
        TestSignal(Functions[6], TRUE);
        /* Without PME the firmware waits for the function */
        Waiters[0] = Functions[0xA];
        TestRequests(0, PowerSystemSleeping3, 1, 0);
        Waiters[0] = NULL;
        SendWait(&Waiter, Functions[9], Power);
        STATE(&Waiter, STATUS_INVALID_DEVICE_STATE);
    }
    for (I = 0; I <= PCI_SLOTS; I++)
        if (Functions[I])
            ObDereferenceObject(Functions[I]);
}
