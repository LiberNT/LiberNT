/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the parts of the request path need from each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* ATAPORT_PORT_DATA.QueueFlags: the port thread owns the slots, no request gets one */
#define PORT_QUEUE_FLAG_STOPPED                   0x00000004

/* devqueue.c */

VOID
AtaDevCompleteIrp(
    _In_ PATAPORT_IO_CONTEXT Device,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ CCHAR PriorityBoost);

_Requires_lock_held_(Device->QueueLock)
NTSTATUS
AtaDevQueueSrb(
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

/* portqueue.c */

_Requires_lock_held_(((PATAPORT_IO_CONTEXT)Request->Device)->QueueLock)
BOOLEAN
AtaPortGetSlot(
    _In_ PATA_DEVICE_REQUEST Request);

_Requires_lock_held_(((PATAPORT_IO_CONTEXT)Request->Device)->QueueLock)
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

/* reqsend.c */

VOID
AtaReqStartOnChannel(
    _In_ PATA_DEVICE_REQUEST Request);

/* reqcomplete.c */

VOID
AtaReqCompleteRequest(
    _In_ PATA_DEVICE_REQUEST Request);
