/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sending datagrams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include <tdikrnl.h>
#include "endpoint.h"
#include "send.h"

static VOID
AfdReportDatagramRoom(PAFD_FCB FCB)
{
    FCB->PollState |= AFD_EVENT_SEND;
    FCB->PollStatus[FD_WRITE_BIT] = STATUS_SUCCESS;
    PollReeval(FCB->DeviceExt, FCB->FileObject);
}

/* The context is the request of the program */
static IO_COMPLETION_ROUTINE AfdDatagramSent;
static NTSTATUS NTAPI
AfdDatagramSent(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    PIRP Request = Context;
    PAFD_FCB FCB = IoGetCurrentIrpStackLocation(Request)->FileObject->FsContext;
    IO_STATUS_BLOCK Result = Irp->IoStatus;

    UNREFERENCED_PARAMETER(DeviceObject);

    /* The buffer belongs to the request */
    Irp->MdlAddress = NULL;
    AfdLock(FCB);
    ASSERT(FCB->SendIrp.InFlightRequest == Irp);
    FCB->SendIrp.InFlightRequest = NULL;
    IoFreeIrp(Irp);

    AfdApplySendWindow(FCB);
    AfdReportDatagramRoom(FCB);
    AfdTransportAnswered(FCB);
    AfdUnlock(FCB);

    /* The socket may be gone with the request */
    AfdFinishSend(Request, Result.Status, Result.Information);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* If the transport gets the datagram, it completes the request, which cannot be cancelled meanwhile */
static NTSTATUS
AfdSubmitDatagram(PAFD_FCB FCB, PIRP Request, PTDI_CONNECTION_INFORMATION Receiver)
{
    PFILE_OBJECT Transport = FCB->AddressFile.Object;
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(Transport);
    PAFD_OUTGOING Send = AfdSendOf(Request);
    PIRP Irp;

    /* The transport gives every datagram back before its call returns */
    ASSERT(!FCB->SendIrp.InFlightRequest);
    if (Send->Data && Send->Data->Next && Send->Length > MAXUSHORT)
        return STATUS_BUFFER_OVERFLOW;
    if (!AfdGatherSend(Send))
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    IoMarkIrpPending(Request);
    TdiBuildSendDatagram(Irp, DeviceObject, Transport, AfdDatagramSent, Request, Send->Data, Send->Length, Receiver);
    FCB->PollState &= ~AFD_EVENT_SEND;
    FCB->SendIrp.InFlightRequest = Irp;
    (void)IoCallDriver(DeviceObject, Irp);
    return STATUS_PENDING;
}

/* Finishes the request, or leaves it to the transport */
static NTSTATUS
AfdSendDatagram(PAFD_FCB FCB, PIRP Irp, PTRANSPORT_ADDRESS Address, PVOID Control, ULONG ControlLength)
{
    PTDI_CONNECTION_INFORMATION Receiver;
    NTSTATUS Status = TdiBuildConnectionInfo(&Receiver, Address);

    if (NT_SUCCESS(Status))
    {
        Receiver->Options = Control;
        Receiver->OptionsLength = (LONG)ControlLength;
        Status = AfdSubmitDatagram(FCB, Irp, Receiver);
        ExFreePoolWithTag(Receiver, TAG_AFD_TDI_CONNECTION_INFORMATION);
    }
    if (Status != STATUS_PENDING)
        AfdFinishSend(Irp, Status, 0);
    return Status;
}

NTSTATUS
AfdSendToPeer(PAFD_FCB FCB, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    AFD_SEND_PARAMETERS Parameters;
    PAFD_OUTGOING Send;
    NTSTATUS Status;

    FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;
    if (FCB->SendClosed)
        return AfdUnlockAndComplete(FCB, Irp, STATUS_END_OF_FILE, 0);
    if (!FCB->RemoteAddress)
        return AfdUnlockAndComplete(FCB, Irp, STATUS_INVALID_CONNECTION, 0);
    if (FCB->SharedData.State != SOCKET_STATE_BOUND)
        return AfdUnlockAndComplete(FCB, Irp, STATUS_INVALID_PARAMETER, 0);

    Status = AfdReadSendParameters(Irp, IrpSp, &Parameters);
    if (NT_SUCCESS(Status))
        Status = AfdCaptureSend(Irp, &Parameters, &Send);
    if (!NT_SUCCESS(Status))
        return AfdUnlockAndComplete(FCB, Irp, Status, 0);

    Status = AfdSendDatagram(FCB, Irp, FCB->RemoteAddress, NULL, 0);
    AfdUnlock(FCB);
    return Status;
}

/* Everything is captured already; the request is finished on return, or the transport has it */
static NTSTATUS
AfdSendTo(PAFD_FCB FCB, PIRP Irp, const AFD_SEND_PARAMETERS *Parameters, PTRANSPORT_ADDRESS Receiver)
{
    PTRANSPORT_ADDRESS Address = Receiver ? Receiver : FCB->RemoteAddress;
    NTSTATUS Status, FormatStatus = STATUS_SUCCESS;
    ULONG ControlLength = 0;
    PVOID Control = NULL;

    Status = AfdCaptureSendControl(Irp, Parameters, Receiver ? NULL : Address, &Control, &ControlLength, &FormatStatus);
    if (NT_SUCCESS(Status) && !Address)
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status) && FCB->SharedData.State == SOCKET_STATE_CREATED)
        Status = AfdBindToAny(FCB, Address->Address[0].AddressType);

    if (!NT_SUCCESS(Status))
    {
        AfdFinishSend(Irp, Status, 0);
    }
    else if (!NT_SUCCESS(FormatStatus))
    {
        /* The transport refuses such data, so an overlapped send learns of it when it completes */
        IoMarkIrpPending(Irp);
        AfdFinishSend(Irp, FormatStatus, 0);
        Status = STATUS_PENDING;
    }
    else
    {
        Status = AfdSendDatagram(FCB, Irp, Address, Control, ControlLength);
    }
    if (Control)
        ExFreePoolWithTag(Control, TAG_AFD_DATA_BUFFER);
    return Status;
}

NTSTATUS NTAPI
AfdPacketSocketWriteData(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PTRANSPORT_ADDRESS Receiver = NULL;
    AFD_SEND_PARAMETERS Parameters;
    PAFD_OUTGOING Send;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    AfdLock(FCB);
    FCB->EventSelectDisabled &= ~AFD_EVENT_SEND;
    if (FCB->SharedData.State != SOCKET_STATE_BOUND && FCB->SharedData.State != SOCKET_STATE_CREATED)
        return AfdUnlockAndComplete(FCB, Irp, STATUS_INVALID_PARAMETER, 0);
    if (FCB->SendClosed)
        return AfdUnlockAndComplete(FCB, Irp, STATUS_END_OF_FILE, 0);

    Status = AfdReadSendParameters(Irp, IrpSp, &Parameters);
    if (NT_SUCCESS(Status))
        Status = AfdCaptureReceiver(Parameters.Receiver, Irp->RequestorMode, &Receiver);
    if (NT_SUCCESS(Status))
        Status = AfdCaptureSend(Irp, &Parameters, &Send);
    if (NT_SUCCESS(Status))
        Status = AfdSendTo(FCB, Irp, &Parameters, Receiver);
    else
        (void)AfdComplete(Irp, Status, 0);
    AfdUnlock(FCB);
    if (Receiver)
        ExFreePoolWithTag(Receiver, TAG_AFD_TRANSPORT_ADDRESS);
    return Status;
}
