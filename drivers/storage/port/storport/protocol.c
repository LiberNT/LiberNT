/*
 * PROJECT:     LiberNT Storport Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     IOCTL_STORAGE_PROTOCOL_COMMAND pass-through handling
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#include "precomp.h"

#include <ntddstor.h>

#define TAG_PROTOCOL_REQUEST 'QPtS'

typedef struct _PORT_PROTOCOL_REQUEST
{
    SCSI_REQUEST_BLOCK Srb;
    PIRP Irp;
    KEVENT Event;
} PORT_PROTOCOL_REQUEST, *PPORT_PROTOCOL_REQUEST;

static
NTSTATUS
NTAPI
PortProtocolCompletionRoutine(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    if (Irp->PendingReturned)
        KeSetEvent(Context, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
PortProtocolFreeRequest(
    _Inout_ PPORT_PROTOCOL_REQUEST Request)
{
    PIRP Irp = Request->Irp;

    if (Irp != NULL)
    {
        if (Irp->MdlAddress != NULL)
            IoFreeMdl(Irp->MdlAddress);
        Irp->MdlAddress = NULL;
        IoFreeIrp(Irp);
    }
    ExFreePoolWithTag(Request, TAG_PROTOCOL_REQUEST);
}

static
BOOLEAN
PortProtocolRegionFits(
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Limit,
    _Inout_ PULONG SpanEnd)
{
    if (Length == 0)
        return TRUE;
    if (Offset >= Limit || Length > Limit - Offset)
        return FALSE;
    if (Offset + Length > *SpanEnd)
        *SpanEnd = Offset + Length;
    return TRUE;
}

NTSTATUS
PortHandleProtocolCommand(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PSTORAGE_PROTOCOL_COMMAND ProtocolCommand = Irp->AssociatedIrp.SystemBuffer;
    PPORT_PROTOCOL_REQUEST Request = NULL;
    PIO_STACK_LOCATION SrbStack;
    ULONG CommandEnd;
    ULONG SpanEnd;
    NTSTATUS Status;

    PAGED_CODE();

    if ((ProtocolCommand == NULL) ||
        (InputLength < sizeof(STORAGE_PROTOCOL_COMMAND)))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    if ((ProtocolCommand->Version != STORAGE_PROTOCOL_STRUCTURE_VERSION) ||
        (ProtocolCommand->Length != sizeof(STORAGE_PROTOCOL_COMMAND)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    CommandEnd = FIELD_OFFSET(STORAGE_PROTOCOL_COMMAND, Command) +
                 ProtocolCommand->CommandLength;
    if ((ProtocolCommand->CommandLength == 0) ||
        (CommandEnd < FIELD_OFFSET(STORAGE_PROTOCOL_COMMAND, Command)) ||
        (CommandEnd > InputLength))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (((ProtocolCommand->ErrorInfoOffset | ProtocolCommand->DataToDeviceBufferOffset |
          ProtocolCommand->DataFromDeviceBufferOffset) & (sizeof(PVOID) - 1)) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    SpanEnd = CommandEnd;
    if (!PortProtocolRegionFits(ProtocolCommand->DataToDeviceBufferOffset,
                                ProtocolCommand->DataToDeviceTransferLength,
                                InputLength,
                                &SpanEnd) ||
        !PortProtocolRegionFits(ProtocolCommand->DataFromDeviceBufferOffset,
                                ProtocolCommand->DataFromDeviceTransferLength,
                                OutputLength,
                                &SpanEnd) ||
        !PortProtocolRegionFits(ProtocolCommand->ErrorInfoOffset,
                                ProtocolCommand->ErrorInfoLength,
                                OutputLength,
                                &SpanEnd))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Request = ExAllocatePoolZero(NonPagedPool, sizeof(*Request), TAG_PROTOCOL_REQUEST);
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Request->Irp = IoAllocateIrp(DeviceObject->StackSize, 0);
    if (Request->Irp == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }
    Request->Irp->Tail.Overlay.Thread = PsGetCurrentThread();

    if (!IoAllocateMdl(ProtocolCommand, SpanEnd, FALSE, FALSE, Request->Irp))
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }
    ASSERT(Request->Irp->MdlAddress != NULL);
    MmBuildMdlForNonPagedPool(Request->Irp->MdlAddress);

    KeInitializeEvent(&Request->Event, NotificationEvent, FALSE);

    Request->Srb.Length = sizeof(SCSI_REQUEST_BLOCK);
    Request->Srb.Function = SRB_FUNCTION_PROTOCOL_COMMAND;
    Request->Srb.SrbFlags = SRB_FLAGS_NO_QUEUE_FREEZE | SRB_FLAGS_DISABLE_AUTOSENSE;
    if (ProtocolCommand->DataFromDeviceTransferLength != 0)
        Request->Srb.SrbFlags |= SRB_FLAGS_DATA_IN;
    if (ProtocolCommand->DataToDeviceTransferLength != 0)
        Request->Srb.SrbFlags |= SRB_FLAGS_DATA_OUT;
    Request->Srb.DataBuffer = ProtocolCommand;
    Request->Srb.DataTransferLength = SpanEnd;
    Request->Srb.TimeOutValue = ProtocolCommand->TimeOutValue;
    if (Request->Srb.TimeOutValue == 0)
        Request->Srb.TimeOutValue = 30;

    SrbStack = IoGetNextIrpStackLocation(Request->Irp);
    SrbStack->MajorFunction = IRP_MJ_SCSI;
    SrbStack->MinorFunction = IRP_MN_SCSI_CLASS;
    SrbStack->Parameters.Scsi.Srb = &Request->Srb;

    IoSetCompletionRoutine(Request->Irp,
                           PortProtocolCompletionRoutine,
                           &Request->Event,
                           TRUE,
                           TRUE,
                           TRUE);

    Status = IoCallDriver(DeviceObject, Request->Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Request->Event, Executive, KernelMode, FALSE, NULL);
        Status = Request->Irp->IoStatus.Status;
    }

    if (NT_SUCCESS(Status))
        Irp->IoStatus.Information = OutputLength;

Exit:
    PortProtocolFreeRequest(Request);
    return Status;
}
