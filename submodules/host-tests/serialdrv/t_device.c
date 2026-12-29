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
    printf("serial.device %u checks, 0 failures\n", Checks);
    return 0;
}
