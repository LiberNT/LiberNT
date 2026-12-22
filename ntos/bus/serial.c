/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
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
