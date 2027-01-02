/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Issue GenericSerialBus I2C transactions through the Resource Hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <initguid.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <libernt/drivers/reshubio.h>
#include <libernt/drivers/inteli2c.h>
#include <spb.h>

static const GUID *const LbpSerialInterfaces[] = {
    &GUID_DEVINTERFACE_RESOURCE_HUB_CONTROLLER, &GUID_DEVINTERFACE_INTEL_I2C
};
static PVOID LbpSerialNotifications[RTL_NUMBER_OF(LbpSerialInterfaces)];

static NTSTATUS NTAPI
LbpSerialNotification(PVOID Event, PVOID Context)
{
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Context);
    LbpSerialChanged();
    return STATUS_SUCCESS;
}

NTSTATUS
LbpWatchSerial(PDRIVER_OBJECT Driver)
{
    ULONG I;
    NTSTATUS Status;

    PAGED_CODE();
    for (I = 0; I < RTL_NUMBER_OF(LbpSerialInterfaces); ++I)
    {
        ASSERT(!LbpSerialNotifications[I]);
        Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange, 0, (PVOID)LbpSerialInterfaces[I], Driver, LbpSerialNotification, NULL, &LbpSerialNotifications[I]);
        if (!NT_SUCCESS(Status))
        {
            while (I)
            {
                --I;
                IoUnregisterPlugPlayNotificationEx(LbpSerialNotifications[I]);
                LbpSerialNotifications[I] = NULL;
            }
            return Status;
        }
    }
    return STATUS_SUCCESS;
}

BOOLEAN
LbpSerialAvailable(PDEVICE_OBJECT Pdo)
{
    PWCHAR List;
    ULONG I;
    BOOLEAN Present;

    PAGED_CODE();
    ASSERT(Pdo != NULL);
    for (I = 0; I < RTL_NUMBER_OF(LbpSerialInterfaces); ++I)
    {
        if (!NT_SUCCESS(IoGetDeviceInterfaces(LbpSerialInterfaces[I], Pdo, 0, &List)))
            continue;
        Present = *List != UNICODE_NULL;
        ExFreePool(List);
        if (Present)
            return TRUE;
    }
    return FALSE;
}

NTSTATUS
LbpTransferSerial(PDEVICE_OBJECT Pdo, const uint8_t *Descriptor, unsigned Size, const uint8_t *Output, unsigned Out, uint8_t *Input, unsigned In)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);
    WCHAR Buffer[RESOURCE_HUB_CONNECTION_PATH_CHARS];
    UNICODE_STRING Path = {0, sizeof(Buffer), Buffer};
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    RH_ALLOCATE_CONNECTION_OUTPUT_BUFFER Connection;
    PRH_REGISTER_CONNECTION_INPUT Request;
    SPB_TRANSFER_LIST_AND_ENTRIES(2) Sequence;
    PSPB_TRANSFER_LIST_ENTRY Read;
    HANDLE Hub, Target;
    ULONG Length, Access = FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Pdo != NULL);
    ASSERT(Descriptor != NULL);
    ASSERT(Out || In);
    ASSERT(!Out || Output != NULL);
    ASSERT(!In || Input != NULL);
    if (KeAreAllApcsDisabled() || Size > MAXULONG - FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties))
        return STATUS_INVALID_DEVICE_STATE;
    Length = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + Size;
    Request = ExAllocatePoolWithTag(PagedPool, Length, BUS_TAG);
    if (!Request)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Request, FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties));
    Request->Version = RH_REGISTER_CONNECTION_VERSION;
    Request->Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
    Request->Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;
    Request->ControllerDevice = Pdo;
    Request->PropertiesLength = Size;
    RtlCopyMemory(Request->Properties, Descriptor, Size);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Hub, Access, &Attributes, &Io, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        goto Free;
    Status = ZwDeviceIoControlFile(Hub, NULL, NULL, NULL, &Io, IOCTL_RH_REGISTER_CONNECTION, Request, Length, &Connection, sizeof(Connection));
    ASSERT(Status != STATUS_PENDING);
    if (!NT_SUCCESS(Status))
        goto Close;
    if (Io.Information != sizeof(Connection) || Connection.Version != RH_ALLOCATE_CONNECTION_OUTPUT_VERSION || !Connection.ConnectionId.QuadPart)
    {
        Status = STATUS_DEVICE_PROTOCOL_ERROR;
        goto Close;
    }
    Status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&Path, Connection.ConnectionId.LowPart, Connection.ConnectionId.HighPart);
    if (!NT_SUCCESS(Status))
        goto Close;
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Target, Access, &Attributes, &Io, 0, FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        goto Close;
    SPB_TRANSFER_LIST_INIT(&Sequence.List, Out && In ? 2 : 1);
    if (Out)
        Sequence.List.Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionToDevice, 0, (PVOID)Output, Out);
    if (In)
    {
        Read = Out ? &Sequence.ExtraTransfers[0] : &Sequence.List.Transfers[0];
        *Read = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(SpbTransferDirectionFromDevice, 0, Input, In);
    }
    Length = Out && In ? sizeof(Sequence) : sizeof(Sequence.List);
    Status = ZwDeviceIoControlFile(Target, NULL, NULL, NULL, &Io, IOCTL_SPB_EXECUTE_SEQUENCE, &Sequence, Length, NULL, 0);
    ASSERT(Status != STATUS_PENDING);
    if (NT_SUCCESS(Status) && Io.Information != Out + In)
        Status = STATUS_DEVICE_PROTOCOL_ERROR;
    ZwClose(Target);
Close:
    ZwClose(Hub);
Free:
    ExFreePoolWithTag(Request, BUS_TAG);
    return Status;
}

static NTSTATUS
LbpSecondaryVector(PDEVICE_OBJECT Pdo, const BUS_CONNECTION *Entry, PULONG Vector)
{
    struct
    {
        OBJECT_NAME_INFORMATION Info;
        WCHAR Buffer[64];
    } Name;
    CHAR Bytes[64];
    ANSI_STRING Owner = {0, sizeof(Bytes), Bytes};
    ULONG Needed;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!*Vector);
    if (!HalAllocateGsivForSecondaryInterrupt)
        return STATUS_NOT_SUPPORTED;
    if (!Pdo)
    {
        ASSERT(Entry->SourceLength >= 2);
        ASSERT(Entry->SourceLength - 1 <= MAXUSHORT);
        return HalAllocateGsivForSecondaryInterrupt((PCCHAR)(Entry->Bytes + Entry->Source), (USHORT)(Entry->SourceLength - 1), Vector);
    }
    Status = ObQueryNameString(Pdo, &Name.Info, sizeof(Name), &Needed);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Name.Info.Name.Length)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Status = RtlUnicodeStringToAnsiString(&Owner, &Name.Info.Name, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    return HalAllocateGsivForSecondaryInterrupt(Owner.Buffer, Owner.Length, Vector);
}

static NTSTATUS
LbpConnectionController(PBUS_DEVICE Device, const BUS_CONNECTION *Entry, PDEVICE_OBJECT *Pdo, PBOOLEAN Absent)
{
    AML_NODE *Node;
    PBUS_DEVICE Controller;

    ASSERT(LbpAmlOwned());
    ASSERT(Entry->Source < Entry->Size);
    ASSERT(Entry->SourceLength <= Entry->Size - Entry->Source);
    *Pdo = NULL;
    if (!Device->Node || AmlNodeRetired(Device->Node))
        return STATUS_NO_SUCH_DEVICE;
    Node = AmlResourceSource(Device->Node, Entry->Bytes + Entry->Source, Entry->SourceLength);
    if (!Node)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Absent)
        *Absent = Node->Absent;
    Controller = LbpController(Node);
    if (!Node->Absent && Controller && !Controller->AmlStopping)
        *Pdo = Controller->Self;
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpRegisterConnection(PBUS_DEVICE Device, BUS_CONNECTION *Entry, PDEVICE_OBJECT Pdo, HANDLE Hub)
{
    PCM_PARTIAL_RESOURCE_LIST Boot = &Device->Resources->List->PartialResourceList;
    PIO_RESOURCE_LIST Requests = Device->FirmwareRequirements->List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item;
    PIO_RESOURCE_DESCRIPTOR Request;
    PRH_REGISTER_CONNECTION_INPUT Input;
    ULONG Length, Vector = 0;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->FirmwareRequirements->AlternativeLists == 1);
    ASSERT(Entry->Index < Requests->Count);
    ASSERT(Entry->Index < Boot->Count);
    ASSERT(Entry->Size <= MAXUSHORT + 3u);
    Item = &Boot->PartialDescriptors[Entry->Index];
    Request = &Requests->Descriptors[Entry->Index];
    ASSERT(Request->Type == Item->Type);
    if (!Entry->Id.QuadPart)
    {
        LbpIdentifyConnection(Entry, Request);
        if (Item->Type == CmResourceTypeConnection)
            RtlCopyMemory(&Item->u.Connection, &Request->u.Connection, sizeof(Item->u.Connection));
    }
    if (Item->Type == CmResourceTypeInterrupt)
    {
        ASSERT(Item->Flags & CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT);
        ASSERT(Request->Type == CmResourceTypeInterrupt);
        if (Entry->Unbound == !Pdo)
            Vector = Item->u.Interrupt.Vector;
        if (!Vector)
        {
            Status = LbpSecondaryVector(Pdo, Entry, &Vector);
            if (!NT_SUCCESS(Status))
                return Status;
            ASSERT(Vector != 0);
            Item->u.Interrupt.Level = Item->u.Interrupt.Vector = Vector;
            Request->u.Interrupt.MinimumVector = Request->u.Interrupt.MaximumVector = Vector;
        }
    }
    Entry->Unbound = !Pdo;
    Length = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties) + Entry->Size;
    Input = ExAllocatePoolWithTag(PagedPool, Length, BUS_TAG);
    if (!Input)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Input, FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties));
    Input->Version = RH_REGISTER_FIRMWARE_VERSION;
    Input->ConnectionId = Entry->Id;
    Input->ControllerDevice = Pdo;
    Input->Class = Vector ? CM_RESOURCE_CONNECTION_CLASS_GPIO : Item->u.Connection.Class;
    Input->Type = Vector ? 0 : Item->u.Connection.Type;
    Input->Firmware.InterruptVector = Vector;
    Input->PropertiesLength = Entry->Size;
    RtlCopyMemory(Input->Firmware.Properties, Entry->Bytes, Entry->Size);
    Status = ZwDeviceIoControlFile(Hub, NULL, NULL, NULL, &Io, IOCTL_RH_REGISTER_CONNECTION, Input, Length, NULL, 0);
    ASSERT(Status != STATUS_PENDING);
    ExFreePoolWithTag(Input, BUS_TAG);
    return Status;
}

static NTSTATUS
LbpPublishConnection(PBUS_DEVICE Device, BUS_CONNECTION *Entry, PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE Hub;
    PDEVICE_OBJECT Current;
    NTSTATUS Status;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Entry->Hub);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Hub, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = LbpRegisterConnection(Device, Entry, Pdo, Hub);
    LbpAcquireAml();
    if (!NT_SUCCESS(LbpConnectionController(Device, Entry, &Current, NULL)) || Current != Pdo)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &Device->Resources->List->PartialResourceList.PartialDescriptors[Entry->Index];

        if (Item->Type == CmResourceTypeInterrupt)
        {
            PIO_RESOURCE_DESCRIPTOR Request = &Device->FirmwareRequirements->List->Descriptors[Entry->Index];

            Item->u.Interrupt.Level = Item->u.Interrupt.Vector = 0;
            Request->u.Interrupt.MinimumVector = Request->u.Interrupt.MaximumVector = 0;
        }
        Status = STATUS_NO_SUCH_DEVICE;
    }
    if (NT_SUCCESS(Status))
        Entry->Hub = Hub;
    LbpReleaseAml();
    if (!NT_SUCCESS(Status))
        ZwClose(Hub);
    return Status;
}

NTSTATUS
LbpPublishConnections(PBUS_DEVICE Device)
{
    BUS_CONNECTION *Entry;
    PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Device->Pci);
    ASSERT(!Device->Fdo);
    for (Entry = Device->Connections; Entry; Entry = Entry->Next)
    {
        if (Entry->Hub && !Entry->Unbound)
            continue;
        LbpAcquireAml();
        Status = LbpConnectionController(Device, Entry, &Pdo, NULL);
        if (Pdo)
            ObReferenceObject(Pdo);
        LbpReleaseAml();
        if (!NT_SUCCESS(Status))
            return Status;
        if (Entry->Hub)
        {
            ASSERT(Entry->Unbound);
            if (!Pdo)
                continue;
            ZwClose(Entry->Hub);
            Entry->Hub = NULL;
        }
        Status = LbpPublishConnection(Device, Entry, Pdo);
        if (Pdo)
            ObDereferenceObject(Pdo);
        if (!NT_SUCCESS(Status) && !Device->ConnectionWarning)
        {
            DPRINT1("ACPI: cannot publish connection to %s (%lx), retaining other resources\n", Entry->Bytes + Entry->Source, Status);
            Device->ConnectionWarning = TRUE;
        }
    }
    return STATUS_SUCCESS;
}

static BOOLEAN
LbpControllerAbsent(PBUS_DEVICE Device)
{
    BUS_CONNECTION *Entry;
    PDEVICE_OBJECT Pdo;
    BOOLEAN Absent = FALSE;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    for (Entry = Device->Connections; Entry && !Absent; Entry = Entry->Next)
    {
        if (!Entry->Unbound || !Entry->Hub)
            continue;
        LbpAcquireAml();
        if (!NT_SUCCESS(LbpConnectionController(Device, Entry, &Pdo, &Absent)))
            Absent = FALSE;
        LbpReleaseAml();
    }
    return Absent;
}

/* Starts the devices over that were told to wait for a controller the last scan found */
VOID
LbpResumeWaiting(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Link;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        BOOLEAN Resume;

        KeWaitForSingleObject(&Child->Lock, Executive, KernelMode, FALSE, NULL);
        Resume = Child->AwaitsController && !Child->Absent && !LbpControllerAbsent(Child);
        if (Resume)
            Child->AwaitsController = FALSE;
        KeReleaseMutex(&Child->Lock, FALSE);
        if (Resume)
            PiQueueDeviceAction(Child->Self, PiActionResetDevice, NULL, NULL);
    }
}

BOOLEAN
LbpWaitingForController(PDEVICE_OBJECT Object)
{
    PBUS_DEVICE Device = LbpOurDevice(Object);
    BOOLEAN Waiting = FALSE;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Device || Device->Pci || Device->Fdo || !NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Waiting)))
        return FALSE;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    Device->AwaitsController = Waiting = LbpControllerAbsent(Device);
    KeReleaseMutex(&Device->Lock, FALSE);
    IoReleaseRemoveLock(&Device->RemoveLock, &Waiting);
    return Waiting;
}
