/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PnP, device power, naming and lifetime of serial ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <initguid.h>
#include "port.h"
#include <ntstrsafe.h>
#include <debug.h>

DRIVER_INITIALIZE DriverEntry;

static LONG SerialSequence;

static BOOLEAN NTAPI
SerialInterrupt(PKINTERRUPT Interrupt, PVOID Context)
{
    PSERIAL_PORT Port = Context;

    ASSERT(KeGetCurrentIrql() == Port->Irql);
    UNREFERENCED_PARAMETER(Interrupt);
    if (!SerialService(&Port->Engine))
        return FALSE;
    KeInsertQueueDpc(&Port->Work, NULL, NULL);
    return TRUE;
}

static NTSTATUS
SerialPortName(PDEVICE_OBJECT Pdo, PWCHAR Buffer, ULONG Capacity)
{
    ULONG Data[24] = {0}, Size, Length, Index;
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PVOID)Data;
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE Key;
    PWCHAR Text;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = IoOpenDeviceRegistryKey(Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, &Key);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Name, L"PortName");
    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Value, sizeof(Data) - sizeof(WCHAR), &Size);
    ZwClose(Key);
    if (!NT_SUCCESS(Status))
        return Status;
    Text = (PWCHAR)Value->Data;
    Length = Value->DataLength / sizeof(WCHAR);
    if (Value->Type != REG_SZ || Value->DataLength % sizeof(WCHAR) || Length < 4)
        return STATUS_OBJECT_NAME_INVALID;
    if (!Text[Length - 1])
        --Length;
    if (Length < 4 || Length >= Capacity || _wcsnicmp(Text, L"COM", 3) != 0 || Text[3] == L'0')
        return STATUS_OBJECT_NAME_INVALID;
    for (Index = 3; Index < Length; ++Index)
    {
        if (Text[Index] < L'0' || Text[Index] > L'9')
            return STATUS_OBJECT_NAME_INVALID;
    }
    RtlCopyMemory(Buffer, Text, Length * sizeof(WCHAR));
    Buffer[Length] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

static NTSTATUS
SerialPublish(PSERIAL_PORT Port)
{
    WCHAR Com[20];
    UNICODE_STRING Link, Device;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Port->Linked);
    ASSERT(!Port->Published);
    Status = SerialPortName(Port->Pdo, Com, RTL_NUMBER_OF(Com));
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlStringCchPrintfW(Port->LinkName, RTL_NUMBER_OF(Port->LinkName), L"\\DosDevices\\%ls", Com);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Device, Port->DeviceName);
    RtlInitUnicodeString(&Link, Port->LinkName);
    Status = IoCreateSymbolicLink(&Link, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    Port->Linked = TRUE;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", Port->DeviceName, REG_SZ,
                                   Com, (ULONG)(wcslen(Com) + 1) * sizeof(WCHAR));
    Port->Published = NT_SUCCESS(Status);
    return Status;
}

static VOID
SerialUnpublish(PSERIAL_PORT Port)
{
    UNICODE_STRING Link;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Port->Registered)
    {
        Status = IoSetDeviceInterfaceState(&Port->Interface, FALSE);
        if (!NT_SUCCESS(Status))
            WARN_(SERIAL, "Disabling %wZ returned %lx\n", &Port->Interface, Status);
        Port->Registered = FALSE;
    }
    if (Port->Published)
    {
        Status = RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", Port->DeviceName);
        if (!NT_SUCCESS(Status))
            WARN_(SERIAL, "Removing %ls from SERIALCOMM returned %lx\n", Port->DeviceName, Status);
        Port->Published = FALSE;
    }
    if (Port->Linked)
    {
        RtlInitUnicodeString(&Link, Port->LinkName);
        Status = IoDeleteSymbolicLink(&Link);
        if (!NT_SUCCESS(Status))
            WARN_(SERIAL, "Unlinking %wZ returned %lx\n", &Link, Status);
        Port->Linked = FALSE;
    }
}

static VOID
SerialAbortAll(PSERIAL_PORT Port, NTSTATUS Status)
{
    ULONG Index;

    ASSERT(!KeTestSpinLock(&Port->Lock));
    for (Index = 0; Index < PortRejected; ++Index)
        SerialAbort(Port, Index, Status);
}

static VOID
SerialStop(PSERIAL_PORT Port, BOOLEAN Surprise)
{
    KIRQL Old, Sync;
    PKINTERRUPT Interrupt;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeAcquireSpinLock(&Port->Lock, &Old);
    Interrupt = Port->Interrupt;
    if (Interrupt)
    {
        Sync = KeAcquireInterruptSpinLock(Interrupt);
        if (Port->Engine.Enabled && !Surprise)
            SerialDisable(&Port->Engine);
        Port->Engine.Enabled = FALSE;
        SerialAbortAll(Port, STATUS_DEVICE_REMOVED);
        Port->Started = FALSE;
        Port->Interrupt = NULL;
        KeReleaseInterruptSpinLock(Interrupt, Sync);
    }
    Port->PendingStop = FALSE;
    KeCancelTimer(&Port->Timer);
    KeReleaseSpinLock(&Port->Lock, Old);
    if (Interrupt)
        IoDisconnectInterrupt(Interrupt);
    SerialDrain(Port);
    KeFlushQueuedDpcs();
    SerialUnpublish(Port);
    SerialReleaseRegisters(&Port->Engine.Registers);
}

static NTSTATUS
SerialStart(PSERIAL_PORT Port, PIO_STACK_LOCATION Stack)
{
    PCM_RESOURCE_LIST Raw = Stack->Parameters.StartDevice.AllocatedResources;
    PCM_RESOURCE_LIST List = Stack->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Irq;
    PKINTERRUPT Interrupt;
    NTSTATUS Status;
    KIRQL Old, Sync;
    POWER_STATE Power;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Port->Started);
    ASSERT(!Port->Interrupt);
    if (!Raw || !List || Raw->Count != 1 || List->Count != 1)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Status = SerialPrepareRegisters(&Port->Engine.Registers, &Raw->List->PartialResourceList,
                                    &List->List->PartialResourceList, &Irq);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!SerialProbe(&Port->Engine))
        return STATUS_NO_SUCH_DEVICE;
    Port->Irql = (KIRQL)Irq->u.Interrupt.Level;
    if (Port->Irql <= DISPATCH_LEVEL)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (Port->Engine.FifoCapable)
    {
        Port->Engine.Fifo |= SERIAL_IOC_FCR_RCVR_TRIGGER_MSB;
        Port->Engine.Burst = 14;
    }
    Status = IoConnectInterrupt(&Interrupt, SerialInterrupt, Port, NULL, Irq->u.Interrupt.Vector,
                                Port->Irql, Port->Irql, (Irq->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive,
                                Irq->ShareDisposition == CmResourceShareShared, Irq->u.Interrupt.Affinity, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    KeAcquireSpinLock(&Port->Lock, &Old);
    Port->Interrupt = Interrupt;
    Sync = KeAcquireInterruptSpinLock(Interrupt);
    Port->Started = TRUE;
    Port->StoppedPower = FALSE;
    if (Port->Owner && !Port->Closing)
        SerialRestore(&Port->Engine);
    KeReleaseInterruptSpinLock(Interrupt, Sync);
    KeReleaseSpinLock(&Port->Lock, Old);
    Power.DeviceState = PowerDeviceD0;
    PoSetPowerState(Stack->DeviceObject, DevicePowerState, Power);
    Status = SerialPublish(Port);
    if (NT_SUCCESS(Status))
    {
        Status = IoSetDeviceInterfaceState(&Port->Interface, TRUE);
        Port->Registered = NT_SUCCESS(Status);
    }
    return Status;
}

static NTSTATUS NTAPI
SerialForwarded(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    PSERIAL_PORT Port = Context;

    UNREFERENCED_PARAMETER(Device);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    IoReleaseRemoveLock(&Port->Remove, Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static NTSTATUS
SerialForward(PSERIAL_PORT Port, PIRP Irp)
{
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, SerialForwarded, Port, TRUE, TRUE, TRUE);
    return IoCallDriver(Port->Lower, Irp);
}

static NTSTATUS
SerialPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    PSERIAL_PORT Port = Device->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;
    KIRQL Old;
    LONG Count;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            if (!IoForwardIrpSynchronously(Port->Lower, Irp))
                return SerialComplete(Port, Irp, STATUS_UNSUCCESSFUL, 0);
            Status = Irp->IoStatus.Status;
            if (NT_SUCCESS(Status))
            {
                if (Port->Started)
                    SerialStop(Port, FALSE);
                Status = SerialStart(Port, Stack);
                if (!NT_SUCCESS(Status))
                {
                    WARN_(SERIAL, "Starting %ls returned %lx\n", Port->DeviceName, Status);
                    SerialStop(Port, FALSE);
                }
            }
            return SerialComplete(Port, Irp, Status, 0);
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
            KeAcquireSpinLock(&Port->Lock, &Old);
            Status = Port->Owner ? STATUS_DEVICE_BUSY : STATUS_SUCCESS;
            Port->PendingStop = NT_SUCCESS(Status);
            KeReleaseSpinLock(&Port->Lock, Old);
            if (!NT_SUCCESS(Status))
                return SerialComplete(Port, Irp, Status, 0);
            break;
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            KeAcquireSpinLock(&Port->Lock, &Old);
            Port->PendingStop = FALSE;
            KeReleaseSpinLock(&Port->Lock, Old);
            break;
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            SerialStop(Port, Stack->MinorFunction == IRP_MN_SURPRISE_REMOVAL);
            break;
        case IRP_MN_REMOVE_DEVICE:
            SerialStop(Port, FALSE);
            IoReleaseRemoveLockAndWait(&Port->Remove, Irp);
            KeFlushQueuedDpcs();
            ASSERT(!Port->Interrupt);
            ASSERT(!Port->Engine.Tx);
            ASSERT(IsListEmpty(&Port->Cancelled));
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Port->Lower, Irp);
            IoDetachDevice(Port->Lower);
            RtlFreeUnicodeString(&Port->Interface);
            ExFreePoolWithTag(Port->Engine.Rx.Data, PORT_TAG);
            IoFreeWorkItem(Port->WakeWork);
            Count = InterlockedDecrement((PLONG)&IoGetConfigurationInformation()->SerialCount);
            ASSERT(Count >= 0);
            UNREFERENCED_PARAMETER(Count);
            IoDeleteDevice(Device);
            return Status;
        default:
            return SerialForward(Port, Irp);
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return SerialForward(Port, Irp);
}

static BOOLEAN
SerialSetPower(PSERIAL_PORT Port, BOOLEAN Down)
{
    KIRQL Old, Sync;
    BOOLEAN Changed = FALSE;

    KeAcquireSpinLock(&Port->Lock, &Old);
    if (Port->Started && Down != Port->StoppedPower)
    {
        Sync = KeAcquireInterruptSpinLock(Port->Interrupt);
        Port->StoppedPower = Down;
        Changed = TRUE;
        if (Port->Owner && !Port->Closing)
        {
            if (Down)
                SerialDisable(&Port->Engine);
            else
                SerialRestore(&Port->Engine);
        }
        KeReleaseInterruptSpinLock(Port->Interrupt, Sync);
        if (Down)
            KeCancelTimer(&Port->Timer);
        else
            KeInsertQueueDpc(&Port->Work, NULL, NULL);
    }
    KeReleaseSpinLock(&Port->Lock, Old);
    return Changed;
}

static NTSTATUS NTAPI
SerialPowerDone(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    PSERIAL_PORT Port = Device->DeviceExtension;
    POWER_STATE Power = IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State;
    BOOLEAN Up = Power.DeviceState == PowerDeviceD0;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if ((Up && NT_SUCCESS(Irp->IoStatus.Status)) || (Context && !NT_SUCCESS(Irp->IoStatus.Status)))
    {
        SerialSetPower(Port, FALSE);
        Power.DeviceState = PowerDeviceD0;
        PoSetPowerState(Device, DevicePowerState, Power);
    }
    return SerialForwarded(Device, Irp, Port);
}

static VOID NTAPI
SerialDevicePowerDone(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PVOID Context, PIO_STATUS_BLOCK Result)
{
    PSERIAL_PORT Port = Device->DeviceExtension;
    PIRP Irp = Context;

    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(State);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.Type == SystemPowerState);
    PoStartNextPowerIrp(Irp);
    UNREFERENCED_PARAMETER(Result);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoReleaseRemoveLock(&Port->Remove, Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static IO_WORKITEM_ROUTINE SerialRetryWake;

static VOID NTAPI
SerialRetryWake(PDEVICE_OBJECT Device, PVOID Context)
{
    PSERIAL_PORT Port = Device->DeviceExtension;
    PIRP Irp = Context;
    POWER_STATE Target;
    KIRQL Old;
    BOOLEAN Retry;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.SystemState == PowerSystemWorking);
    KeAcquireSpinLock(&Port->Lock, &Old);
    Retry = Port->Started && Port->StoppedPower && !Port->PendingStop;
    KeReleaseSpinLock(&Port->Lock, Old);
    Target.DeviceState = PowerDeviceD0;
    if (Retry && PoRequestPowerIrp(Device, IRP_MN_SET_POWER, Target, SerialDevicePowerDone, Irp, NULL) == STATUS_PENDING)
        return;

    SerialDevicePowerDone(Device, IRP_MN_SET_POWER, Target, Irp, &Irp->IoStatus);
}

static NTSTATUS NTAPI
SerialSystemPowerDone(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    PSERIAL_PORT Port = Context;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE Target;
    NTSTATUS Status;
    KIRQL Old;
    BOOLEAN Started;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Stack->Parameters.Power.Type == SystemPowerState);
    KeAcquireSpinLock(&Port->Lock, &Old);
    Started = Port->Started;
    KeReleaseSpinLock(&Port->Lock, Old);
    if (Started && NT_SUCCESS(Irp->IoStatus.Status))
    {
        Target.DeviceState = Stack->Parameters.Power.State.SystemState == PowerSystemWorking ? PowerDeviceD0 : PowerDeviceD3;
        Status = PoRequestPowerIrp(Device, IRP_MN_SET_POWER, Target, SerialDevicePowerDone, Irp, NULL);
        if (Status == STATUS_PENDING)
            return STATUS_MORE_PROCESSING_REQUIRED;
        /* S3 can erase the UART registers even without a device IRP. */
        if (Status == STATUS_INSUFFICIENT_RESOURCES && Target.DeviceState == PowerDeviceD3)
        {
            if (SerialSetPower(Port, TRUE))
                PoSetPowerState(Device, DevicePowerState, Target);
        }
        if (Status == STATUS_INSUFFICIENT_RESOURCES && Target.DeviceState == PowerDeviceD0)
        {
            IoQueueWorkItem(Port->WakeWork, SerialRetryWake, DelayedWorkQueue, Irp);
            return STATUS_MORE_PROCESSING_REQUIRED;
        }
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    PoStartNextPowerIrp(Irp);
    return SerialForwarded(Device, Irp, Port);
}

static NTSTATUS
SerialPower(PSERIAL_PORT Port, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == SystemPowerState)
    {
        IoMarkIrpPending(Irp);
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, SerialSystemPowerDone, Port, TRUE, TRUE, TRUE);
        PoCallDriver(Port->Lower, Irp);
        return STATUS_PENDING;
    }

    PoStartNextPowerIrp(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == DevicePowerState)
    {
        BOOLEAN Stopped = FALSE;

        if (Stack->Parameters.Power.State.DeviceState != PowerDeviceD0)
        {
            Stopped = SerialSetPower(Port, TRUE);
            PoSetPowerState(Stack->DeviceObject, DevicePowerState, Stack->Parameters.Power.State);
        }
        IoSetCompletionRoutine(Irp, SerialPowerDone, Stopped ? Port : NULL, TRUE, TRUE, TRUE);
    }
    else
        IoSetCompletionRoutine(Irp, SerialForwarded, Port, TRUE, TRUE, TRUE);
    return PoCallDriver(Port->Lower, Irp);
}

static NTSTATUS
SerialFile(PSERIAL_PORT Port, PIO_STACK_LOCATION Stack)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PSERIAL_ENGINE E = &Port->Engine;
    KIRQL Old, Sync;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeAcquireSpinLock(&Port->Lock, &Old);
    if (Stack->MajorFunction == IRP_MJ_CREATE)
    {
        if (Stack->Parameters.Create.Options & FILE_DIRECTORY_FILE)
            Status = STATUS_NOT_A_DIRECTORY;
        else if (!Port->Started || Port->PendingStop || Port->StoppedPower)
            Status = STATUS_DEVICE_NOT_READY;
        else if (Port->Owner)
            Status = STATUS_ACCESS_DENIED;
        else
        {
            ASSERT(Stack->FileObject);
            Port->Owner = Stack->FileObject;
            Port->Closing = FALSE;
            Sync = KeAcquireInterruptSpinLock(Port->Interrupt);
            ASSERT(!E->Enabled);
            ASSERT(!E->Tx);
            RtlZeroMemory(&E->Stats, sizeof(E->Stats));
            E->Rx.Count = 0;
            E->Rx.Head = 0;
            E->Errors = 0;
            E->Mask = 0;
            E->Events = 0;
            E->Escape = 0;
            E->Breaking = FALSE;
            E->Paused = FALSE;
            E->Throttled = FALSE;
            E->SendFlow = FALSE;
            E->Control = SERIAL_IOC_MCR_OUT2;
            if (E->Flow.ControlHandShake & SERIAL_DTR_MASK)
                E->Control |= SERIAL_IOC_MCR_DTR;
            if (E->Flow.FlowReplace & SERIAL_RTS_MASK)
                E->Control |= SERIAL_IOC_MCR_RTS;
            SerialRestore(E);
            KeReleaseInterruptSpinLock(Port->Interrupt, Sync);
        }
    }
    else if (Port->Owner == Stack->FileObject)
    {
        Port->Closing = TRUE;
        if (Port->Started)
        {
            Sync = KeAcquireInterruptSpinLock(Port->Interrupt);
            if (E->Enabled)
                SerialDisable(E);
            SerialAbortAll(Port, STATUS_CANCELLED);
            KeReleaseInterruptSpinLock(Port->Interrupt, Sync);
        }
        KeCancelTimer(&Port->Timer);
        if (Stack->MajorFunction == IRP_MJ_CLOSE)
            Port->Owner = NULL;
    }
    KeReleaseSpinLock(&Port->Lock, Old);
    if (Stack->MajorFunction != IRP_MJ_CREATE)
        SerialDrain(Port);
    return Status;
}

static NTSTATUS NTAPI
SerialDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PSERIAL_PORT Port = Device->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = IoAcquireRemoveLock(&Port->Remove, Irp);
    ULONG Size;

    if (!NT_SUCCESS(Status))
    {
        if (Stack->MajorFunction == IRP_MJ_POWER && Stack->MinorFunction == IRP_MN_SET_POWER &&
            Stack->Parameters.Power.Type == SystemPowerState)
            Status = STATUS_SUCCESS;
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_PNP:
            return SerialPnp(Device, Irp);
        case IRP_MJ_POWER:
            return SerialPower(Port, Irp);
        case IRP_MJ_CREATE:
        case IRP_MJ_CLEANUP:
        case IRP_MJ_CLOSE:
            Status = SerialFile(Port, Stack);
            return SerialComplete(Port, Irp, Status, 0);
        case IRP_MJ_READ:
        case IRP_MJ_WRITE:
            if (!Stack->Parameters.Read.Length)
                return SerialComplete(Port, Irp, STATUS_SUCCESS, 0);
            if (!Irp->AssociatedIrp.SystemBuffer)
                return SerialComplete(Port, Irp, STATUS_INVALID_PARAMETER, 0);
            return SerialQueue(Port, Irp, Stack->MajorFunction == IRP_MJ_READ ? PortRead : PortWrite);
        case IRP_MJ_FLUSH_BUFFERS:
            return SerialQueue(Port, Irp, PortWrite);
        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            return SerialControl(Port, Irp);
        case IRP_MJ_QUERY_INFORMATION:
            if (Stack->Parameters.QueryFile.FileInformationClass == FileStandardInformation)
                Size = sizeof(FILE_STANDARD_INFORMATION);
            else if (Stack->Parameters.QueryFile.FileInformationClass == FilePositionInformation)
                Size = sizeof(FILE_POSITION_INFORMATION);
            else
                return SerialForward(Port, Irp);
            if (Stack->Parameters.QueryFile.Length < Size)
                return SerialComplete(Port, Irp, STATUS_BUFFER_OVERFLOW, 0);
            RtlZeroMemory(Irp->AssociatedIrp.SystemBuffer, Size);
            return SerialComplete(Port, Irp, STATUS_SUCCESS, Size);
        default:
            return SerialForward(Port, Irp);
    }
}

static VOID NTAPI
SerialUnload(PDRIVER_OBJECT Driver)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Driver->DeviceObject);
    UNREFERENCED_PARAMETER(Driver);
}

static NTSTATUS NTAPI
SerialAdd(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    WCHAR Buffer[40];
    UNICODE_STRING Name;
    PDEVICE_OBJECT Device;
    PSERIAL_PORT Port;
    NTSTATUS Status;
    LONG Index, Count;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Pdo)
        return STATUS_SUCCESS;
    Index = InterlockedIncrement(&SerialSequence);
    ASSERT(Index > 0);
    Status = RtlStringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"\\Device\\Serial%lu", (ULONG)Index - 1);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Name, Buffer);
    Status = IoCreateDevice(Driver, sizeof(*Port), &Name, FILE_DEVICE_SERIAL_PORT, FILE_DEVICE_SECURE_OPEN, FALSE, &Device);
    if (!NT_SUCCESS(Status))
    {
        WARN_(SERIAL, "Creating %wZ returned %lx\n", &Name, Status);
        return Status;
    }
    Port = Device->DeviceExtension;
    Port->Pdo = Pdo;
    RtlCopyMemory(Port->DeviceName, Name.Buffer, Name.Length + sizeof(WCHAR));
    IoInitializeRemoveLock(&Port->Remove, PORT_TAG, 0, 0);
    SerialInitQueue(Port);
    Port->Engine.Baud = 1200;
    Port->Engine.Line.WordLength = 7;
    Port->Engine.Flow.ControlHandShake = SERIAL_DTR_CONTROL;
    Port->Engine.Flow.FlowReplace = SERIAL_RTS_CONTROL;
    Port->Engine.Flow.XonLimit = PORT_BUFFER_SIZE / 2;
    Port->Engine.Flow.XoffLimit = PORT_BUFFER_SIZE / 8;
    Port->Engine.Chars.XonChar = 17;
    Port->Engine.Chars.XoffChar = 19;
    Port->Engine.Rx.Size = PORT_BUFFER_SIZE;
    Port->Engine.Rx.Data = ExAllocatePoolWithTag(NonPagedPoolNx, PORT_BUFFER_SIZE, PORT_TAG);
    Port->WakeWork = IoAllocateWorkItem(Device);
    Status = STATUS_INSUFFICIENT_RESOURCES;
    if (Port->Engine.Rx.Data && Port->WakeWork)
        Status = IoRegisterDeviceInterface(Pdo, &GUID_DEVINTERFACE_COMPORT, NULL, &Port->Interface);
    if (NT_SUCCESS(Status))
        Status = IoAttachDeviceToDeviceStackSafe(Device, Pdo, &Port->Lower);
    if (!NT_SUCCESS(Status))
    {
        WARN_(SERIAL, "Adding %wZ returned %lx\n", &Name, Status);
        if (Port->WakeWork)
            IoFreeWorkItem(Port->WakeWork);
        if (Port->Engine.Rx.Data)
            ExFreePoolWithTag(Port->Engine.Rx.Data, PORT_TAG);
        RtlFreeUnicodeString(&Port->Interface);
        IoDeleteDevice(Device);
        return Status;
    }
    Count = InterlockedIncrement((PLONG)&IoGetConfigurationInformation()->SerialCount);
    ASSERT(Count > 0);
    UNREFERENCED_PARAMETER(Count);
    Device->Flags |= DO_BUFFERED_IO | (Port->Lower->Flags & DO_POWER_PAGABLE);
    Device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    UNREFERENCED_PARAMETER(Path);
    Driver->DriverExtension->AddDevice = SerialAdd;
    Driver->DriverUnload = SerialUnload;
    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; ++Index)
        Driver->MajorFunction[Index] = SerialDispatch;
    return STATUS_SUCCESS;
}
