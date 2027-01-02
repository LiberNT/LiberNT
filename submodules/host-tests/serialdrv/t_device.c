/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serial naming, open ownership, power transitions and pending cleanup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <ntifs.h>
#include <hostrt.h>

static unsigned Checks;

static void
Check(int Result, int Line)
{
    ++Checks;
    if (!Result)
    {
        fprintf(stderr, "device failure on line %d\n", Line);
        exit(1);
    }
}

#define CHECK(X) Check(!!(X), __LINE__)
#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#define READ_PORT_UCHAR(p) (*(p))
#define WRITE_PORT_UCHAR(p,v) (*(p) = (v))
#include "drivers/serial/serial/device.c"
#include "drivers/serial/serial/control.c"
#include "drivers/serial/serial/engine.c"
#include "drivers/serial/serial/queue.c"

static DEVICE_OBJECT Pdo;
static PCWSTR PortName;
static unsigned Links, Names, Keys;
static BOOLEAN FailWrite;

BOOLEAN FASTCALL
KeTestSpinLock(PKSPIN_LOCK Lock)
{
    return !__atomic_load_n(Lock, __ATOMIC_RELAXED);
}

NTSTATUS NTAPI
IoOpenDeviceRegistryKey(PDEVICE_OBJECT Device, ULONG Type, ACCESS_MASK Access, PHANDLE Key)
{
    CHECK(Device == &Pdo);
    CHECK(Type == PLUGPLAY_REGKEY_DEVICE);
    CHECK(Access == KEY_QUERY_VALUE);
    *Key = &Pdo;
    ++Keys;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Data, ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value = Data;

    CHECK(Key == &Pdo);
    CHECK(Class == KeyValuePartialInformation);
    CHECK(!_wcsicmp(Name->Buffer, L"PortName"));
    if (!PortName)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Value->Type = REG_SZ;
    Value->DataLength = (wcslen(PortName) + 1) * sizeof(WCHAR);
    *ResultLength = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Value->DataLength;
    CHECK(Length >= *ResultLength);
    memcpy(Value->Data, PortName, Value->DataLength);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwClose(HANDLE Key)
{
    CHECK(Key == &Pdo && Keys == 1);
    --Keys;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoCreateSymbolicLink(PUNICODE_STRING Link, PUNICODE_STRING Name)
{
    CHECK(!_wcsicmp(Link->Buffer, L"\\DosDevices\\COM2"));
    CHECK(!_wcsicmp(Name->Buffer, L"\\Device\\Serial0"));
    ++Links;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoDeleteSymbolicLink(PUNICODE_STRING Link)
{
    CHECK(Links == 1 && !_wcsicmp(Link->Buffer, L"\\DosDevices\\COM2"));
    --Links;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
RtlWriteRegistryValue(ULONG Root, PCWSTR Path, PCWSTR Name, ULONG Type, PVOID Data, ULONG Size)
{
    CHECK(Root == RTL_REGISTRY_DEVICEMAP);
    CHECK(!_wcsicmp(Path, L"SERIALCOMM"));
    CHECK(!_wcsicmp(Name, L"\\Device\\Serial0"));
    CHECK(Type == REG_SZ && Size == sizeof(L"COM2"));
    CHECK(!memcmp(Data, L"COM2", Size));
    if (FailWrite)
        return STATUS_INSUFFICIENT_RESOURCES;
    ++Names;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
RtlDeleteRegistryValue(ULONG Root, PCWSTR Path, PCWSTR Name)
{
    CHECK(Names == 1 && Root == RTL_REGISTRY_DEVICEMAP);
    CHECK(!_wcsicmp(Path, L"SERIALCOMM"));
    CHECK(!_wcsicmp(Name, L"\\Device\\Serial0"));
    --Names;
    return STATUS_SUCCESS;
}

static PSERIAL_PORT Stopping;
static unsigned Drained;

VOID NTAPI
IoDisconnectInterrupt(PKINTERRUPT Interrupt)
{
    CHECK(Interrupt == (PKINTERRUPT)Stopping);
    CHECK(!Stopping->Started && !Stopping->Interrupt && !Stopping->Engine.Enabled);
    CHECK(!Stopping->Engine.Tx && !HostTimerSet(&Stopping->Timer));
    CHECK(!Drained);
    ++Drained;
}

VOID NTAPI
KeFlushQueuedDpcs(VOID)
{
    CHECK(Drained == 1);
    if (Stopping->Work.DpcData)
        HostRunDpc(&Stopping->Work);
    CHECK(!Stopping->Work.DpcData);
    ++Drained;
}

VOID
SerialReleaseRegisters(PSERIAL_REGISTERS Registers)
{
    CHECK(Registers == &Stopping->Engine.Registers);
    CHECK(Drained == 2);
    CHECK(Stopping->Remove.Common.IoCount == 1);
    Registers->Base = NULL;
}

static VOID
CheckStop(PSERIAL_PORT Port, PIO_STACK_LOCATION Open, BOOLEAN Surprise)
{
    UCHAR Reg[8] = {0}, Snapshot[8], Byte = 'Z';
    PIO_STACK_LOCATION Stack;
    PIRP Irp = IoAllocateIrp(1, FALSE);

    CHECK(Irp);
    Stopping = Port;
    Drained = 0;
    Port->Engine.Registers.Base = Reg;
    Port->Interrupt = (PKINTERRUPT)Port;
    Port->Started = TRUE;
    Port->Timeouts.WriteTotalTimeoutConstant = 10;
    Open->MajorFunction = IRP_MJ_CREATE;
    CHECK(SerialFile(Port, Open) == STATUS_SUCCESS);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = Open->FileObject;
    Stack->MajorFunction = IRP_MJ_WRITE;
    Stack->Parameters.Write.Length = 1;
    Irp->AssociatedIrp.SystemBuffer = &Byte;
    CHECK(IoAcquireRemoveLock(&Port->Remove, Irp) == STATUS_SUCCESS);
    CHECK(SerialQueue(Port, Irp, PortWrite) == STATUS_PENDING);
    HostRunDpc(&Port->Work);
    CHECK(Port->Engine.Tx == &Byte && Reg[1] && Reg[4]);
    CHECK(HostTimerSet(&Port->Timer));
    HostExpireTimer(&Port->Timer);
    CHECK(Port->Work.DpcData);
    memcpy(Snapshot, Reg, sizeof(Reg));
    SerialStop(Port, Surprise);
    CHECK(!Port->Engine.Registers.Base);
    CHECK(Irp->IoStatus.Status == STATUS_DEVICE_REMOVED);
    CHECK(!Irp->CancelRoutine && !Irp->IoStatus.Information);
    CHECK(!SerialService(&Port->Engine));
    if (Surprise)
        CHECK(!memcmp(Reg, Snapshot, sizeof(Reg)));
    else
        CHECK(!Reg[1] && !Reg[4]);
    Open->MajorFunction = IRP_MJ_CLOSE;
    CHECK(SerialFile(Port, Open) == STATUS_SUCCESS);
    CHECK(!Port->Owner);
    IoFreeIrp(Irp);
}

static DEVICE_OBJECT PortDevice;
static PIRP Waiting;
static DEVICE_POWER_STATE Requested;
static PREQUEST_POWER_COMPLETE Done;
static PVOID SystemContext;
static NTSTATUS AskStatus;
static ULONG Attempts;
static DEVICE_POWER_STATE Reported = PowerDeviceD0;

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Device, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Device == &PortDevice && Type == DevicePowerState);
    Reported = State.DeviceState;
    return State;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Complete,
                                 PVOID Context, PIRP *Out)
{
    HOST_CHECK(Device == &PortDevice && Minor == IRP_MN_SET_POWER && !Out && Complete && !Done);
    ++Attempts;
    Requested = State.DeviceState;
    if (AskStatus == STATUS_PENDING)
    {
        Done = Complete;
        SystemContext = Context;
    }
    return AskStatus;
}

static NTSTATUS NTAPI HoldPower(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(!Waiting && Device == &Pdo);
    IoMarkIrpPending(Irp);
    Waiting = Irp;
    return STATUS_PENDING;
}

static VOID ResumePower(NTSTATUS Status)
{
    PIRP Irp = Waiting;

    Waiting = NULL;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID Transition(PSERIAL_PORT Port, SYSTEM_POWER_STATE S, NTSTATUS Ask, NTSTATUS Result)
{
    PIRP System = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(System);
    ULONG Count = HostCompletedIrps, Waits = HostWaitCalls;
    BOOLEAN Wake = S == PowerSystemWorking;

    Stack->DeviceObject = &PortDevice;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = S;
    Attempts = 0;
    AskStatus = Ask;
    Requested = PowerDeviceUnspecified;
    HOST_CHECK(SerialDispatch(&PortDevice, System) == STATUS_PENDING);
    HOST_CHECK(Waiting == System && !Done && Requested == PowerDeviceUnspecified);
    ResumePower(STATUS_SUCCESS);
    HOST_CHECK(Requested == (Wake ? PowerDeviceD0 : PowerDeviceD3));
    HOST_CHECK(!!Done == (Ask == STATUS_PENDING));
    if (Ask == STATUS_INSUFFICIENT_RESOURCES && Wake)
    {
        BOOLEAN Stop = Result == STATUS_DELETE_PENDING;
        BOOLEAN Recover = Result == STATUS_SUCCESS;

        HOST_CHECK(HostCompletedIrps == Count && Port->Remove.Common.IoCount == 2);
        HOST_CHECK(HostQueuedWorkItems() == 1);
        if (Stop)
            Port->Started = FALSE;
        if (Recover || Stop)
            AskStatus = STATUS_PENDING;
        KeLowerIrql(PASSIVE_LEVEL);
        HostRunWorkItems();
        KeRaiseIrqlToDpcLevel();
        HOST_CHECK(Attempts == (Stop ? 1 : 2) && !HostQueuedWorkItems());
        HOST_CHECK(!!Done == Recover);
        if (Stop)
            Port->Started = TRUE;
    }
    if (Done)
    {
        PIRP Device = HostAllocateIrp(2);
        PREQUEST_POWER_COMPLETE Complete = Done;
        POWER_STATE Target = {0};

        Done = NULL;
        Target.DeviceState = Requested;
        Stack = IoGetCurrentIrpStackLocation(Device);
        Stack->DeviceObject = &PortDevice;
        Stack->MajorFunction = IRP_MJ_POWER;
        Stack->MinorFunction = IRP_MN_SET_POWER;
        Stack->Parameters.Power.Type = DevicePowerState;
        Stack->Parameters.Power.State = Target;
        HOST_CHECK(HostCompletedIrps == Count && Port->Remove.Common.IoCount == 2);
        Port->Remove.Common.Removed = Result == STATUS_DELETE_PENDING;
        SerialDispatch(&PortDevice, Device);
        if (Waiting)
        {
            HOST_CHECK(Reported == PowerDeviceD3);
            HOST_CHECK(Waiting == Device && Port->Remove.Common.IoCount == 3);
            HOST_CHECK(!Port->Engine.Enabled && Port->StoppedPower);
            HOST_CHECK(!SerialService(&Port->Engine));
            HOST_CHECK(!Port->Engine.Registers.Base[1] && !Port->Engine.Registers.Base[4]);
            if (Wake)
            {
                Port->Engine.Registers.Base[1] = 0;
                Port->Engine.Registers.Base[4] = 0;
            }
            ResumePower(Result);
        }
        HOST_CHECK(HostCompletedIrps == Count + 1 && Device->IoStatus.Status == Result);
        Complete(&PortDevice, IRP_MN_SET_POWER, Target, SystemContext, &Device->IoStatus);
        ++Count;
        free(Device);
    }
    HOST_CHECK(System->IoStatus.Status == STATUS_SUCCESS && HostCompletedIrps == Count + 1);
    HOST_CHECK(Port->Remove.Common.IoCount == 1 && HostWaitCalls == Waits);
    free(System);
}

static VOID CheckBaud(PSERIAL_PORT Port)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    SERIAL_BAUD_RATE Baud = {0};

    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = &PortDevice;
    Stack->FileObject = Port->Owner;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_SERIAL_GET_BAUD_RATE;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(Baud);
    Irp->AssociatedIrp.SystemBuffer = &Baud;
    HOST_CHECK(SerialDispatch(&PortDevice, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Irp->IoStatus.Information == sizeof(Baud) && Baud.BaudRate == 9600);
    HOST_CHECK(Port->Remove.Common.IoCount == 1);
    free(Irp);
}

static VOID TestPower(PSERIAL_PORT Port)
{
    static DRIVER_OBJECT Bus;
    ULONG Before = HostCompletedIrps;
    KIRQL Old;

    Bus.MajorFunction[IRP_MJ_POWER] = HoldPower;
    Pdo.DriverObject = &Bus;
    PortDevice.DeviceExtension = Port;
    Port->Lower = &Pdo;
    Port->WakeWork = IoAllocateWorkItem(&PortDevice);
    CHECK(Port->WakeWork != NULL);
    CheckBaud(Port);
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    /* The UART can lose its register contents in S3 even without a D3 IRP. */
    for (ULONG Miss = 0; Miss < 2; ++Miss)
    {
        Transition(Port, PowerSystemSleeping3, Miss ? STATUS_INSUFFICIENT_RESOURCES : STATUS_PENDING, STATUS_SUCCESS);
        HOST_CHECK(!Port->Engine.Enabled && Port->StoppedPower && !HostQueuedWorkItems());
        Transition(Port, PowerSystemWorking, STATUS_PENDING, STATUS_SUCCESS);
        HOST_CHECK(Port->Engine.Enabled && !Port->StoppedPower && Reported == PowerDeviceD0);
        HOST_CHECK(Port->Engine.Registers.Base[1] == 13);
        HOST_CHECK(Port->Engine.Registers.Base[4] == 8);
        KeLowerIrql(Old);
        CheckBaud(Port);
        KeRaiseIrql(DISPATCH_LEVEL, &Old);
    }
    Transition(Port, PowerSystemSleeping3, STATUS_PENDING, STATUS_UNSUCCESSFUL);
    HOST_CHECK(Port->Engine.Enabled && !Port->StoppedPower);
    Transition(Port, PowerSystemSleeping3, STATUS_PENDING, STATUS_SUCCESS);
    HOST_CHECK(!Port->Engine.Enabled && Port->StoppedPower);
    Transition(Port, PowerSystemSleeping3, STATUS_PENDING, STATUS_UNSUCCESSFUL);
    HOST_CHECK(!Port->Engine.Enabled && Port->StoppedPower && Reported == PowerDeviceD3);
    Transition(Port, PowerSystemWorking, STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES);
    Transition(Port, PowerSystemWorking, STATUS_PENDING, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!Port->Engine.Enabled && Port->StoppedPower);
    Transition(Port, PowerSystemWorking, STATUS_PENDING, STATUS_SUCCESS);
    HOST_CHECK(Port->Engine.Enabled && Port->Engine.Registers.Base[1] == 13 && Port->Engine.Registers.Base[4] == 8);
    Transition(Port, PowerSystemSleeping3, STATUS_PENDING, STATUS_SUCCESS);
    Transition(Port, PowerSystemWorking, STATUS_INSUFFICIENT_RESOURCES, STATUS_SUCCESS);
    HOST_CHECK(Port->Engine.Enabled && !Port->StoppedPower && Reported == PowerDeviceD0);
    KeLowerIrql(Old);
    CheckBaud(Port);
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    Transition(Port, PowerSystemSleeping3, STATUS_PENDING, STATUS_SUCCESS);
    Transition(Port, PowerSystemWorking, STATUS_INSUFFICIENT_RESOURCES, STATUS_DELETE_PENDING);
    HOST_CHECK(!Port->Engine.Enabled && Port->StoppedPower && Reported == PowerDeviceD3);
    Transition(Port, PowerSystemWorking, STATUS_PENDING, STATUS_SUCCESS);
    Transition(Port, PowerSystemSleeping3, STATUS_PENDING, STATUS_DELETE_PENDING);
    KeLowerIrql(Old);
    Port->Remove.Common.Removed = FALSE;
    IoFreeWorkItem(Port->WakeWork);
    Port->WakeWork = NULL;
    HostCompletedIrps = Before;
}

int main(void)
{
    SERIAL_PORT Port = {0};
    UCHAR Reg[8] = {0}, Ring[8], Byte = 0;
    IO_STACK_LOCATION Open = {0};
    FILE_OBJECT Owner = {0}, Other = {0};
    PIRP Irp;

    Port.Pdo = &Pdo;
    memcpy(Port.DeviceName, L"\\Device\\Serial0", sizeof(L"\\Device\\Serial0"));
    CHECK(SerialPublish(&Port) == STATUS_SUCCESS);
    CHECK(!Links && !Names && !Keys);
    PortName = L"COM2x";
    CHECK(SerialPublish(&Port) == STATUS_OBJECT_NAME_INVALID);
    CHECK(!Links && !Names && !Keys);
    PortName = L"COM2";
    FailWrite = TRUE;
    CHECK(SerialPublish(&Port) == STATUS_INSUFFICIENT_RESOURCES);
    SerialUnpublish(&Port);
    CHECK(!Links && !Names && !Keys);
    FailWrite = FALSE;
    CHECK(SerialPublish(&Port) == STATUS_SUCCESS);
    CHECK(Links == 1 && Names == 1 && !Keys);
    SerialUnpublish(&Port);
    CHECK(!Links && !Names && !Keys);
    IoInitializeRemoveLock(&Port.Remove, 0, 0, 0);
    SerialInitQueue(&Port);
    Port.Interrupt = (PKINTERRUPT)&Port;
    Port.Irql = HIGH_LEVEL;
    Port.Engine.Registers.Base = Reg;
    Port.Engine.Rx.Data = Ring;
    Port.Engine.Rx.Size = sizeof(Ring);
    Port.Engine.Baud = 9600;
    Port.Engine.Line.WordLength = 8;
    Port.Engine.Burst = 1;
    Open.MajorFunction = IRP_MJ_CREATE;
    Open.FileObject = &Owner;
    CHECK(SerialFile(&Port, &Open) == STATUS_DEVICE_NOT_READY);
    Port.Started = TRUE;
    CHECK(SerialFile(&Port, &Open) == STATUS_SUCCESS);
    CHECK(Port.Owner == &Owner && Reg[1] == 13 && Reg[3] == 3);
    Open.FileObject = &Other;
    CHECK(SerialFile(&Port, &Open) == STATUS_ACCESS_DENIED);
    CHECK(Port.Owner == &Owner);
    SerialSetPower(&Port, TRUE);
    CHECK(!Port.Engine.Enabled && !Reg[1] && !Reg[4]);
    memset(Reg, 0, sizeof(Reg));
    SerialSetPower(&Port, FALSE);
    CHECK(Port.Engine.Enabled && Reg[0] == 12 && Reg[1] == 13 && Reg[3] == 3 && Reg[4] == 8);
    TestPower(&Port);
    Irp = IoAllocateIrp(1, FALSE);
    CHECK(Irp);
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->FileObject = &Owner;
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_READ;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length = 1;
    Irp->AssociatedIrp.SystemBuffer = &Byte;
    CHECK(IoAcquireRemoveLock(&Port.Remove, Irp) == STATUS_SUCCESS);
    CHECK(SerialQueue(&Port, Irp, PortRead) == STATUS_PENDING);
    HostRunDpc(&Port.Work);
    Open.MajorFunction = IRP_MJ_CLEANUP;
    Open.FileObject = &Owner;
    CHECK(SerialFile(&Port, &Open) == STATUS_SUCCESS);
    CHECK(HostCompletedIrps == 1 && Irp->IoStatus.Status == STATUS_CANCELLED);
    CHECK(!Port.Engine.Enabled && !Port.Engine.Tx && Port.Closing);
    HostRunDpc(&Port.Work);
    CHECK(!HostTimerSet(&Port.Timer) && Port.Remove.Common.IoCount == 1);
    Open.MajorFunction = IRP_MJ_CLOSE;
    CHECK(SerialFile(&Port, &Open) == STATUS_SUCCESS);
    CHECK(!Port.Owner);
    IoFreeIrp(Irp);
    CheckStop(&Port, &Open, TRUE);
    CheckStop(&Port, &Open, FALSE);
    CHECK(HostCompletedIrps == 3);
    HostChecks += Checks;
    return HOST_CHECK_DONE();
}
