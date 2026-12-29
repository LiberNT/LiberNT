/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Correlate IPv4 echo requests with replies, ICMP errors, cancellation and timeout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dispatch.h>
#include <checksum.h>
#include <icmp.h>
#include <psdk/ipexport.h>
#include <icmp_undoc.h>
#include "../tcpip/tcpip/echoreply.h"

typedef struct _INET_ECHO
{
    TDI_REQUEST Binding;
    PIRP Irp;
    PVOID SavedContext;
    PIO_WORKITEM Work;
    KTIMER Timer;
    KDPC Timeout;
    LONG References;
    BOOLEAN Claimed;
    ECHO_REPLY_BUFFER Output;
    ULONG Length;
    ULONG Destination;
    ULONGLONG Start;
    ICMP_HEADER Key;
    NTSTATUS Status;
} INET_ECHO, *PINET_ECHO;

static LONG EchoSequence;

static VOID NTAPI
FinishEcho(PDEVICE_OBJECT Device, PVOID Context)
{
    PINET_ECHO Echo = Context;
    PIRP Irp = Echo->Irp;
    NTSTATUS Status = Echo->Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Echo->References);
    ASSERT(Echo->Claimed);
    if (!KeCancelTimer(&Echo->Timer))
        KeFlushQueuedDpcs();
    FileCloseAddress(&Echo->Binding);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Echo->Output.Count == 1);
        Irp->IoStatus.Information = EchoReplyPack(&Echo->Output, Echo->Length);
    }
    IoFreeWorkItem(Echo->Work);
    ExFreePoolWithTag(Echo, QUERY_CONTEXT_TAG);
    IRPFinish(Irp, Status);
}

static VOID
ReleaseEcho(PINET_ECHO Echo)
{
    LONG Remaining = InterlockedDecrement(&Echo->References);

    ASSERT(Remaining == 0 || Remaining == 1);
    if (!Remaining)
        IoQueueWorkItem(Echo->Work, FinishEcho, DelayedWorkQueue, Echo);
}

static BOOLEAN
ClaimEcho(PINET_ECHO Echo)
{
    KIRQL Irql;
    BOOLEAN Won = FALSE;

    IoAcquireCancelSpinLock(&Irql);
    if (!Echo->Claimed)
    {
        PDRIVER_CANCEL Routine = IoSetCancelRoutine(Echo->Irp, NULL);

        ASSERT(Routine);
        Echo->Claimed = TRUE;
        Echo->Irp->Tail.Overlay.DriverContext[0] = Echo->SavedContext;
        Won = TRUE;
    }
    IoReleaseCancelSpinLock(Irql);
    return Won;
}

static VOID NTAPI
CancelEcho(PDEVICE_OBJECT Device, PIRP Irp)
{
    PINET_ECHO Echo = Irp->Tail.Overlay.DriverContext[0];

    ASSERT(!Echo->Claimed);
    Echo->Claimed = TRUE;
    Irp->Tail.Overlay.DriverContext[0] = Echo->SavedContext;
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    Echo->Status = STATUS_CANCELLED;
    ReleaseEcho(Echo);
}

static VOID
ReportError(PINET_ECHO Echo, ULONG Error)
{
    ICMP_ECHO_REPLY Reply = {0};

    if (!ClaimEcho(Echo))
        return;
    Reply.Status = Error;
    Echo->Status = EchoReplyStore(&Echo->Output, &Reply, &Reply, 0, NULL, 0) ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
    ReleaseEcho(Echo);
}

static VOID NTAPI
TimeoutEcho(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    ReportError(Context, IP_REQ_TIMED_OUT);
}

static ULONG
DecodeError(PICMP_HEADER Message)
{
    static const ULONG DestinationErrors[] = {
        IP_DEST_NET_UNREACHABLE, IP_DEST_HOST_UNREACHABLE, IP_DEST_PROT_UNREACHABLE,
        IP_DEST_PORT_UNREACHABLE, IP_PACKET_TOO_BIG, IP_BAD_ROUTE
    };

    switch (Message->Type)
    {
        case ICMP_TYPE_DEST_UNREACH:
            return Message->Code < RTL_NUMBER_OF(DestinationErrors) ? DestinationErrors[Message->Code] : IP_DEST_HOST_UNREACHABLE;
        case ICMP_TYPE_TIME_EXCEEDED:
            return Message->Code == ICMP_CODE_TE_REASSEMBLY ? IP_TTL_EXPIRED_REASSEM : IP_TTL_EXPIRED_TRANSIT;
        case ICMP_TYPE_PARAMETER:
            return IP_PARAM_PROBLEM;
        default:
            return IP_SUCCESS;
    }
}

static NTSTATUS NTAPI
IndicateEcho(PVOID Context, LONG SourceSize, PVOID Source, LONG OptionSize, PVOID Options,
             ULONG Flags, ULONG Size, ULONG Available, PULONG Taken, PVOID Packet, PIRP *Next)
{
    PINET_ECHO Echo = Context;
    PIPv4_HEADER Header = Packet;
    PICMP_HEADER Message, Match;
    ULONG Offset, Length;
    PUCHAR Payload;
    ICMP_ECHO_REPLY Reply = {0};

    *Taken = Size;
    *Next = NULL;
    if (Size < sizeof(*Header) + sizeof(*Message) || Header->VerIHL >> 4 != 4)
        return STATUS_SUCCESS;
    Offset = (Header->VerIHL & 15) * 4;
    if (Offset < sizeof(*Header) || Offset > Size - sizeof(*Message))
        return STATUS_SUCCESS;
    Message = (PICMP_HEADER)((PUCHAR)Packet + Offset);
    Payload = (PUCHAR)(Message + 1);
    Length = Size - Offset - sizeof(*Message);
    if (Message->Type == ICMP_TYPE_ECHO_REPLY && !Message->Code)
    {
        if (Header->SrcAddr != Echo->Destination)
            return STATUS_SUCCESS;
        Match = Message;
    }
    else
    {
        PIPv4_HEADER Quoted = (PIPv4_HEADER)Payload;
        ULONG Inner;

        Reply.Status = DecodeError(Message);
        if (!Reply.Status || Length < sizeof(*Quoted) + sizeof(*Match) || Quoted->VerIHL >> 4 != 4 ||
            Quoted->Protocol != IPPROTO_ICMP || Quoted->DstAddr != Echo->Destination ||
            (WN2H(Quoted->FlagsFragOfs) & IPv4_FRAGOFS_MASK))
            return STATUS_SUCCESS;
        Inner = (Quoted->VerIHL & 15) * 4;
        if (Inner < sizeof(*Quoted) || Inner > Length - sizeof(*Match))
            return STATUS_SUCCESS;
        Match = (PICMP_HEADER)(Payload + Inner);
        if (Match->Type != ICMP_TYPE_ECHO_REQUEST || Match->Code)
            return STATUS_SUCCESS;
        Length = 0;
    }
    if (Echo->Key.Identifier != Match->Identifier || Echo->Key.Seq != Match->Seq || !ClaimEcho(Echo))
        return STATUS_SUCCESS;
    Reply.Address = Header->SrcAddr;
    Reply.RoundTripTime = (ULONG)((KeQueryInterruptTime() - Echo->Start) / 10000);
    Reply.Options.Ttl = Header->Ttl;
    Reply.Options.Tos = Header->Tos;
    Reply.Options.Flags = (WN2H(Header->FlagsFragOfs) & IPv4_DF_MASK) ? IP_FLAG_DF : 0;
    Reply.Reserved = 1;
    Echo->Status = EchoReplyStore(&Echo->Output, &Reply, Payload, Length, Header + 1, Offset - sizeof(*Header)) ?
                   STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
    ReleaseEcho(Echo);
    return STATUS_SUCCESS;
}

NTSTATUS
DispEchoRequest(PDEVICE_OBJECT Device, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PICMP_ECHO_REQUEST Input = Irp->AssociatedIrp.SystemBuffer;
    ULONG Length = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG Capacity = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    BOOLEAN Narrow = EchoReplyIs32Bit(Irp);
    TA_IP_ADDRESS Address = {0};
    TDI_CONNECTION_INFORMATION Info = {0};
    PINET_ECHO Echo;
    PADDRESS_FILE File;
    ULONG Sequence, Size, Source = 0, Sent = 0;
    PICMP_HEADER Message;
    NTSTATUS Status;
    LARGE_INTEGER Due;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Input || Length < sizeof(*Input) || Input->DataOffset > Length ||
        Input->DataSize > Length - Input->DataOffset || (Input->DataSize && Input->DataOffset < sizeof(*Input)) ||
        Input->OptionsSize > MAX_OPT_SIZE || (Input->OptionsSize && (!Input->HasOptions ||
        Input->OptionsOffset < sizeof(*Input) || Input->OptionsOffset > Length ||
        Input->OptionsSize > Length - Input->OptionsOffset)))
        return STATUS_INVALID_PARAMETER;
    if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_ICMP_ECHO_REQUEST_FROM)
    {
        if (Length < sizeof(ICMP_ECHO_REQUEST_FROM))
            return STATUS_INVALID_PARAMETER;
        Source = ((PICMP_ECHO_REQUEST_FROM)Input)->SourceAddress;
    }
    if (!Input->Address)
        return STATUS_INVALID_ADDRESS_WILDCARD;
    if (!Irp->UserBuffer || Capacity < EchoReplyHeaderSize(Narrow) + Input->DataSize)
        return STATUS_BUFFER_TOO_SMALL;
    Size = sizeof(*Message) + Input->DataSize;
    if (Size > MAXUSHORT - sizeof(IPv4_HEADER) - ALIGN_UP_BY(Input->OptionsSize, 4))
        return STATUS_INVALID_BUFFER_SIZE;
    Echo = ExAllocatePoolZero(NonPagedPool, sizeof(*Echo) + Size, QUERY_CONTEXT_TAG);
    if (!Echo)
        return STATUS_INSUFFICIENT_RESOURCES;
    Echo->Work = IoAllocateWorkItem(Device);
    if (!Echo->Work)
    {
        ExFreePoolWithTag(Echo, QUERY_CONTEXT_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Address.TAAddressCount = 1;
    Address.Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Address.Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    Address.Address[0].Address[0].in_addr = Source;
    Status = FileOpenAddress(&Echo->Binding, &Address, IPPROTO_ICMP, TRUE, TRUE, FALSE, NULL);
    if (!NT_SUCCESS(Status))
    {
        IoFreeWorkItem(Echo->Work);
        ExFreePoolWithTag(Echo, QUERY_CONTEXT_TAG);
        /* The source is not an address of this computer: callers expect ERROR_INVALID_NETNAME. */
        if (Source && Status == STATUS_INVALID_ADDRESS)
            return STATUS_INVALID_ADDRESS_COMPONENT;
        return Status;
    }
    File = Echo->Binding.Handle.AddressHandle;
    Echo->Irp = Irp;
    Echo->References = 2;
    Echo->Output.System = Irp->AssociatedIrp.SystemBuffer;
    Echo->Output.User = Irp->UserBuffer;
    Echo->Output.Free = Echo->Length = Capacity;
    Echo->Output.Is32Bit = Narrow;
    Echo->Destination = Input->Address;
    ASSERT(Echo->Destination);
    Address.Address[0].Address[0].in_addr = Input->Address;
    Info.RemoteAddress = &Address;
    Info.RemoteAddressLength = sizeof(Address);
    Sequence = (ULONG)InterlockedIncrement(&EchoSequence);
    Message = (PICMP_HEADER)(Echo + 1);
    Message->Type = ICMP_TYPE_ECHO_REQUEST;
    Message->Identifier = WH2N((USHORT)(Sequence >> 16));
    Message->Seq = WH2N((USHORT)Sequence);
    Echo->Key = *Message;
    RtlCopyMemory(Message + 1, (PUCHAR)Input + Input->DataOffset, Input->DataSize);
    Message->Checksum = (USHORT)IPv4Checksum(Message, Size, 0);
    Due.QuadPart = -max((LONGLONG)Input->Timeout * 10000, 1LL);
    KeInitializeTimer(&Echo->Timer);
    KeInitializeDpc(&Echo->Timeout, TimeoutEcho, Echo);
    LockObject(File);
    if (Input->HasOptions)
    {
        File->TTL = Input->Ttl;
        File->QosTos = Input->Tos;
        File->DF = (Input->Flags & IP_FLAG_DF) != 0;
        File->IpOptionsSize = (UCHAR)ALIGN_UP_BY(Input->OptionsSize, 4);
        if (Input->OptionsSize)
            RtlCopyMemory(File->IpOptions, (PUCHAR)Input + Input->OptionsOffset, Input->OptionsSize);
    }
    Echo->Start = KeQueryInterruptTime();
    IoAcquireCancelSpinLock(&Irql);
    if (Irp->Cancel)
    {
        IoReleaseCancelSpinLock(Irql);
        UnlockObject(File);
        FileCloseAddress(&Echo->Binding);
        IoFreeWorkItem(Echo->Work);
        ExFreePoolWithTag(Echo, QUERY_CONTEXT_TAG);
        return STATUS_CANCELLED;
    }
    ASSERT(!Irp->CancelRoutine);
    IoMarkIrpPending(Irp);
    Echo->SavedContext = Irp->Tail.Overlay.DriverContext[0];
    Irp->Tail.Overlay.DriverContext[0] = Echo;
    IoSetCancelRoutine(Irp, CancelEcho);
    IoReleaseCancelSpinLock(Irql);
    File->ReceiveDatagramHandler = IndicateEcho;
    File->ReceiveDatagramHandlerContext = Echo;
    File->RegisteredReceiveDatagramHandler = TRUE;
    UnlockObject(File);
    KeSetTimer(&Echo->Timer, Due, &Echo->Timeout);
    Status = ICMPSendDatagram(File, &Info, (PCHAR)Message, Size, &Sent);
    if (Status == STATUS_BUFFER_OVERFLOW || (File->DF && Status == STATUS_INVALID_BUFFER_SIZE))
        ReportError(Echo, IP_PACKET_TOO_BIG);
    else if (!NT_SUCCESS(Status) && ClaimEcho(Echo))
    {
        Echo->Status = Status;
        ReleaseEcho(Echo);
    }
    ReleaseEcho(Echo);
    return STATUS_PENDING;
}
