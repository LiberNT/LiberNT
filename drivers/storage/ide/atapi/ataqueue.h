/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the parts of the request path need from each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* ATAPORT_PORT_DATA.QueueFlags: the port thread owns the slots, no request gets one */
#define PORT_QUEUE_FLAG_STOPPED                   0x00000004

FORCEINLINE
PATAPORT_IO_CONTEXT
AtaReqDevice(
    _In_ PATA_DEVICE_REQUEST Request)
{
    return (PATAPORT_IO_CONTEXT)Request->Device;
}

FORCEINLINE
PATAPORT_PORT_DATA
AtaReqPort(
    _In_ PATA_DEVICE_REQUEST Request)
{
    return AtaReqDevice(Request)->PortData;
}

/* devqueue.c */

VOID
AtaDevCompleteIrp(
    _In_ PATAPORT_IO_CONTEXT Device,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ CCHAR PriorityBoost);

_Requires_lock_held_(Device->QueueLock)
BOOLEAN
AtaDevEnqueue(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb);

_Requires_lock_held_(Device->QueueLock)
PATA_DEVICE_REQUEST
AtaDevStartNext(
    _In_ PATAPORT_IO_CONTEXT Device);

NTSTATUS
AtaDevSubmitSrb(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb);

_Requires_lock_held_(Device->QueueLock)
PSCSI_REQUEST_BLOCK
AtaDevReportStopped(
    _In_ PATAPORT_IO_CONTEXT Device);

VOID
AtaDevCompleteQuiesce(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb);

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevThaw(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ ULONG Reasons);

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevAbortWaiting(
    _In_ PATAPORT_IO_CONTEXT Device);

VOID
AtaDevQuiesce(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb);

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevDrain(
    _In_ PATAPORT_IO_CONTEXT Device);

/* portqueue.c */

IO_TIMER_ROUTINE AtaPortIoTimer;

_Requires_lock_held_(AtaReqDevice(Request)->QueueLock)
BOOLEAN
AtaPortGetSlot(
    _In_ PATA_DEVICE_REQUEST Request);

_Requires_lock_held_(AtaReqDevice(Request)->QueueLock)
_Must_inspect_result_
PATA_DEVICE_REQUEST
AtaPortReleaseSlot(
    _In_ PATA_DEVICE_REQUEST Request);

PATA_DEVICE_REQUEST
AtaPortStartWaiting(
    _In_ PATAPORT_PORT_DATA PortData);

_Requires_lock_held_(Device->QueueLock)
PATA_DEVICE_REQUEST
AtaPortTakeBack(
    _In_ PATAPORT_IO_CONTEXT Device);

VOID
AtaPortStopQueue(
    _In_ PATAPORT_PORT_DATA PortData);

VOID
AtaPortCheckIdle(
    _In_ PATAPORT_PORT_DATA PortData);

/* portstate.c */

VOID
AtaPortHandleTimeout(
    _In_ PATA_DEVICE_REQUEST Request);

/* reqsend.c */

VOID
AtaReqSend(
    _In_ PATA_DEVICE_REQUEST Request);

VOID
AtaReqStartOnChannel(
    _In_ PATA_DEVICE_REQUEST Request);

/* reqcomplete.c */

VOID
AtaReqCompleteRequest(
    _In_ PATA_DEVICE_REQUEST Request);

VOID
AtaReqQueueCompletion(
    _In_ PATA_DEVICE_REQUEST Request);

/* For a request that ends without an answer of the drive */
FORCEINLINE
VOID
AtaReqEnd(
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ UCHAR SrbStatus,
    _In_ UCHAR State)
{
    Request->InternalState = State;
    Request->SrbStatus = SrbStatus;
    AtaReqQueueCompletion(Request);
}
