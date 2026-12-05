/*
 * PROJECT:     LiberNT Broadcom Bluetooth UART transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     H4 UART framing, receive parser and HCI command helper
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "bcmh4bt.h"

#define NDEBUG
#include <debug.h>

ULONGLONG
BcmH4NowMs(VOID)
{
    return KeQueryInterruptTime() / 10000;
}

VOID
BcmH4Sleep(
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER Interval;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Interval.QuadPart = -(LONGLONG)Milliseconds * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

static
NTSTATUS
BcmH4WriteRaw(
    _In_ PBCMH4_DEVICE Dev,
    _In_reads_bytes_(Length) PUCHAR Data,
    _In_ ULONG Length)
{
    WDF_MEMORY_DESCRIPTOR Descriptor;
    WDF_REQUEST_SEND_OPTIONS Options;
    ULONG_PTR Written = 0;
    NTSTATUS Status;

    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Data, Length);
    WDF_REQUEST_SEND_OPTIONS_INIT(&Options, 0);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&Options, WDF_REL_TIMEOUT_IN_MS(1000));
    Status = WdfIoTargetSendWriteSynchronously(Dev->Uart, NULL, &Descriptor, NULL, &Options, &Written);
    if (NT_SUCCESS(Status) && Written != Length)
        Status = STATUS_IO_TIMEOUT;
    return Status;
}

NTSTATUS
BcmH4Send(
    _In_ PBCMH4_DEVICE Dev,
    _In_ UCHAR Type,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    PUCHAR Frame;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Type == BCMH4_PKT_COMMAND || Type == BCMH4_PKT_ACL);
    if (!Dev->Uart || Length > BCMH4_MAX_FRAME)
        return STATUS_INVALID_PARAMETER;

    Frame = ExAllocatePoolWithTag(NonPagedPool, Length + 1, BCMH4_TAG);
    if (!Frame)
        return STATUS_INSUFFICIENT_RESOURCES;
    Frame[0] = Type;
    RtlCopyMemory(Frame + 1, Data, Length);

    KeWaitForSingleObject(&Dev->WriteLock, Executive, KernelMode, FALSE, NULL);
    Status = BcmH4WriteRaw(Dev, Frame, Length + 1);
    KeReleaseMutex(&Dev->WriteLock, FALSE);
    ExFreePoolWithTag(Frame, BCMH4_TAG);
    return Status;
}

static
VOID
BcmH4QueueReceived(
    _In_ PBCMH4_DEVICE Dev,
    _In_ UCHAR Type,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    PBCMH4_PACKET Packet;
    KIRQL OldIrql;

    Packet = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(BCMH4_PACKET, Data[Length]), BCMH4_TAG);
    if (!Packet)
        return;
    Packet->Type = Type;
    Packet->Length = Length;
    RtlCopyMemory(Packet->Data, Data, Length);

    KeAcquireSpinLock(&Dev->Lock, &OldIrql);
    if (Dev->RxPacketCount >= BCMH4_MAX_QUEUED_PACKETS)
    {
        PBCMH4_PACKET Oldest = CONTAINING_RECORD(RemoveHeadList(&Dev->RxPackets), BCMH4_PACKET, Link);

        Dev->RxPacketCount--;
        ExFreePoolWithTag(Oldest, BCMH4_TAG);
    }
    InsertTailList(&Dev->RxPackets, &Packet->Link);
    Dev->RxPacketCount++;
    ASSERT(Dev->RxPacketCount <= BCMH4_MAX_QUEUED_PACKETS);
    KeReleaseSpinLock(&Dev->Lock, OldIrql);
    KeSetEvent(&Dev->RxEvent, IO_NO_INCREMENT, FALSE);
}

PBCMH4_PACKET
BcmH4TakePacket(
    _In_ PBCMH4_DEVICE Dev)
{
    PBCMH4_PACKET Packet = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Dev->Lock, &OldIrql);
    if (!IsListEmpty(&Dev->RxPackets))
    {
        ASSERT(Dev->RxPacketCount != 0);
        Packet = CONTAINING_RECORD(RemoveHeadList(&Dev->RxPackets), BCMH4_PACKET, Link);
        Dev->RxPacketCount--;
    }
    else
    {
        ASSERT(Dev->RxPacketCount == 0);
    }
    KeReleaseSpinLock(&Dev->Lock, OldIrql);
    return Packet;
}

VOID
BcmH4ResetParser(
    _In_ PBCMH4_DEVICE Dev)
{
    Dev->RxType = 0;
    Dev->RxLength = 0;
    Dev->RxNeeded = 0;
    Dev->RxHeaderDone = FALSE;
}

static
ULONG
BcmH4HeaderLength(
    _In_ UCHAR Type)
{
    switch (Type)
    {
        case BCMH4_PKT_EVENT: return 2;
        case BCMH4_PKT_ACL:   return 4;
        case BCMH4_PKT_SCO:   return 3;
        default:              return 0;
    }
}

static
ULONG
BcmH4PayloadLength(
    _In_ UCHAR Type,
    _In_reads_(4) const UCHAR *Header)
{
    switch (Type)
    {
        case BCMH4_PKT_EVENT: return Header[1];
        case BCMH4_PKT_ACL:   return Header[2] | (Header[3] << 8);
        case BCMH4_PKT_SCO:   return Header[2];
        default:              return 0;
    }
}

static
VOID
BcmH4ProcessBytes(
    _In_ PBCMH4_DEVICE Dev,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
    {
        UCHAR Byte = Data[Index];

        if (!Dev->RxType)
        {
            Dev->RxNeeded = BcmH4HeaderLength(Byte);
            if (!Dev->RxNeeded)
                continue;
            Dev->RxType = Byte;
            Dev->RxLength = 0;
            Dev->RxHeaderDone = FALSE;
            continue;
        }

        ASSERT(Dev->RxLength < BCMH4_MAX_FRAME);
        Dev->RxFrame[Dev->RxLength++] = Byte;
        if (Dev->RxLength < Dev->RxNeeded)
            continue;

        if (!Dev->RxHeaderDone)
        {
            ULONG Payload = BcmH4PayloadLength(Dev->RxType, Dev->RxFrame);

            Dev->RxHeaderDone = TRUE;
            if (Dev->RxNeeded + Payload > BCMH4_MAX_FRAME)
            {
                DPRINT1("BCMH4BT: oversized packet type %u length %lu dropped\n", Dev->RxType, Payload);
                BcmH4ResetParser(Dev);
                continue;
            }
            Dev->RxNeeded += Payload;
            if (Dev->RxLength < Dev->RxNeeded)
                continue;
        }

        BcmH4QueueReceived(Dev, Dev->RxType, Dev->RxFrame, Dev->RxLength);
        BcmH4ResetParser(Dev);
    }
}

NTSTATUS
BcmH4Pump(
    _In_ PBCMH4_DEVICE Dev)
{
    WDF_MEMORY_DESCRIPTOR Descriptor;
    WDF_REQUEST_SEND_OPTIONS Options;
    UCHAR Buffer[512];
    ULONG_PTR Read = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Buffer, sizeof(Buffer));
    WDF_REQUEST_SEND_OPTIONS_INIT(&Options, 0);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&Options, WDF_REL_TIMEOUT_IN_MS(1000));
    Status = WdfIoTargetSendReadSynchronously(Dev->Uart, NULL, &Descriptor, NULL, &Options, &Read);
    if (NT_SUCCESS(Status) && Read)
        BcmH4ProcessBytes(Dev, Buffer, (ULONG)Read);
    else if (Status == STATUS_TIMEOUT || Status == STATUS_IO_TIMEOUT)
        Status = STATUS_SUCCESS;

    if (Dev->Ready)
        BcmH4DeliverPackets(Dev);
    return Status;
}

NTSTATUS
BcmH4HciCommand(
    _In_ PBCMH4_DEVICE Dev,
    _In_ USHORT Opcode,
    _In_reads_bytes_opt_(ParameterLength) const UCHAR *Parameters,
    _In_ UCHAR ParameterLength,
    _Out_writes_bytes_to_opt_(ResultSize, *ResultLength) PUCHAR Result,
    _In_ ULONG ResultSize,
    _Out_opt_ PULONG ResultLength)
{
    UCHAR Command[3 + 255];
    ULONGLONG Deadline;
    NTSTATUS Status;

    ASSERT(!Dev->Ready);
    if (ResultLength)
        *ResultLength = 0;
    Command[0] = (UCHAR)Opcode;
    Command[1] = (UCHAR)(Opcode >> 8);
    Command[2] = ParameterLength;
    if (ParameterLength)
        RtlCopyMemory(Command + 3, Parameters, ParameterLength);

    Status = BcmH4Send(Dev, BCMH4_PKT_COMMAND, Command, 3 + ParameterLength);
    if (!NT_SUCCESS(Status))
        return Status;

    Deadline = BcmH4NowMs() + BCMH4_COMMAND_TIMEOUT_MS;
    while (BcmH4NowMs() < Deadline && !Dev->StopThread)
    {
        PBCMH4_PACKET Packet;

        Status = BcmH4Pump(Dev);
        if (!NT_SUCCESS(Status))
            return Status;
        while ((Packet = BcmH4TakePacket(Dev)) != NULL)
        {
            const UCHAR *Event = Packet->Data;

            if (Packet->Type == BCMH4_PKT_EVENT && Packet->Length >= 6 && Event[0] == 0x0E &&
                (Event[3] | (Event[4] << 8)) == Opcode)
            {
                ULONG Length = min(ResultSize, Packet->Length - 5);

                if (Result && Length)
                    RtlCopyMemory(Result, Event + 5, Length);
                if (ResultLength)
                    *ResultLength = Length;
                Status = Event[5] == 0 ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
                ExFreePoolWithTag(Packet, BCMH4_TAG);
                return Status;
            }
            if (Packet->Type == BCMH4_PKT_EVENT && Packet->Length >= 6 && Event[0] == 0x0F &&
                (Event[4] | (Event[5] << 8)) == Opcode && Event[2] != 0)
            {
                ExFreePoolWithTag(Packet, BCMH4_TAG);
                return STATUS_UNSUCCESSFUL;
            }
            ExFreePoolWithTag(Packet, BCMH4_TAG);
        }
    }
    return Dev->StopThread ? STATUS_CANCELLED : STATUS_IO_TIMEOUT;
}
