/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queue of stream requests that a port copies from or to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

/* Where a request is: in which header, at which byte of its frame, and in which part of the description of its memory.
   The queue of ks.sys has the place between them for its lock. */
#define PACKET_HEADER(Irp)  (*reinterpret_cast<PKSSTREAM_HEADER *>(&(Irp)->Tail.Overlay.DriverContext[0]))
#define PACKET_OFFSET(Irp)  (*reinterpret_cast<PULONG_PTR>(&(Irp)->Tail.Overlay.DriverContext[2]))
#define PACKET_MDL(Irp)     (*reinterpret_cast<PMDL *>(&(Irp)->Tail.Overlay.DriverContext[3]))

/* Where the request is done, once it is through; this takes the last two places on 32-bit systems */
#define PACKET_END(Irp)     (*reinterpret_cast<UNALIGNED ULONGLONG *>(&(Irp)->Tail.Overlay.DriverContext[2]))
C_ASSERT(sizeof(ULONGLONG) <= 2 * sizeof(PVOID));

static
PUCHAR
PacketEnd(
    _In_ PIRP Irp)
{
    return static_cast<PUCHAR>(Irp->AssociatedIrp.SystemBuffer) + PcpOutputLength(Irp);
}

static
BOOLEAN
PacketIsWrite(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode == IOCTL_KS_WRITE_STREAM;
}

static
ULONG
PacketBytes(
    _In_ PIRP Irp,
    _In_ const KSSTREAM_HEADER *Header)
{
    return PacketIsWrite(Irp) ? Header->DataUsed : Header->FrameExtent;
}

/* Every header with a frame has a description of its memory, also when there is no data in it */
static
VOID
PacketSkipEmpty(
    _In_ PIRP Irp)
{
    while (reinterpret_cast<PUCHAR>(PACKET_HEADER(Irp)) < PacketEnd(Irp) && PacketBytes(Irp, PACKET_HEADER(Irp)) == 0)
    {
        if (PACKET_HEADER(Irp)->FrameExtent != 0)
            PACKET_MDL(Irp) = PACKET_MDL(Irp)->Next;
        PACKET_HEADER(Irp) = reinterpret_cast<PKSSTREAM_HEADER>(reinterpret_cast<PUCHAR>(PACKET_HEADER(Irp)) + PACKET_HEADER(Irp)->Size);
    }
}

NTSTATUS
CPacketQueue::Add(
    _In_ PIRP Irp,
    _In_ BOOLEAN Write,
    _Out_ PULONGLONG Bytes)
{
    const ULONG Flags = KSPROBE_ALLOCATEMDL | KSPROBE_PROBEANDLOCK | KSPROBE_SYSTEMADDRESS;
    PKSSTREAM_HEADER Header;
    NTSTATUS Status;

    PAGED_CODE();
    *Bytes = 0;
    Status = KsProbeStreamIrp(Irp, Flags | (Write ? KSPROBE_STREAMWRITE : KSPROBE_STREAMREAD), sizeof(KSSTREAM_HEADER));
    if (!NT_SUCCESS(Status) || PcpOutputLength(Irp) == 0)
        return Status;

    for (Header = static_cast<PKSSTREAM_HEADER>(Irp->AssociatedIrp.SystemBuffer); reinterpret_cast<PUCHAR>(Header) < PacketEnd(Irp);
         Header = reinterpret_cast<PKSSTREAM_HEADER>(reinterpret_cast<PUCHAR>(Header) + Header->Size))
    {
        ASSERT(Header->Size >= sizeof(*Header));
        *Bytes += PacketBytes(Irp, Header);
    }
    PACKET_HEADER(Irp) = static_cast<PKSSTREAM_HEADER>(Irp->AssociatedIrp.SystemBuffer);
    PACKET_OFFSET(Irp) = 0;
    PACKET_MDL(Irp) = Irp->MdlAddress;
    PacketSkipEmpty(Irp);
    Irp->IoStatus.Information = Write ? 0 : PcpOutputLength(Irp);
    if (*Bytes == 0)
        return STATUS_SUCCESS;
    IoMarkIrpPending(Irp);
    KsAddIrpToCancelableQueue(&m_Requests, &m_Lock, Irp, KsListEntryTail, NULL);
    return STATUS_PENDING;
}

BOOLEAN
CPacketQueue::Peek(
    _Outptr_ PIRP *Irp,
    _Outptr_ PUCHAR *Data,
    _Out_ PULONG Length)
{
    PIRP First;

    *Irp = NULL;
    *Data = NULL;
    *Length = 0;
    First = KsRemoveIrpFromCancelableQueue(&m_Requests, &m_Lock, KsListEntryHead, KsAcquireOnlySingleItem);
    if (First == NULL)
        return FALSE;
    ASSERT(reinterpret_cast<PUCHAR>(PACKET_HEADER(First)) < PacketEnd(First));
    ASSERT(PACKET_MDL(First) != NULL);
    ASSERT(PACKET_OFFSET(First) < PacketBytes(First, PACKET_HEADER(First)));
    *Irp = First;
    *Data = static_cast<PUCHAR>(MmGetSystemAddressForMdlSafe(PACKET_MDL(First), NormalPagePriority | MdlMappingNoExecute)) + PACKET_OFFSET(First);
    *Length = PacketBytes(First, PACKET_HEADER(First)) - static_cast<ULONG>(PACKET_OFFSET(First));
    return TRUE;
}

LONGLONG
CPacketQueue::GetTime(
    _In_ PIRP Irp)
{
    const KSTIME *Time = &PACKET_HEADER(Irp)->PresentationTime;

    if (Time->Numerator == 0 || Time->Denominator == 0)
        return Time->Time;
    return Time->Time * Time->Numerator / Time->Denominator;
}

VOID
CPacketQueue::SetTime(
    _In_ PIRP Irp,
    _In_ LONGLONG Time)
{
    PKSSTREAM_HEADER Header = PACKET_HEADER(Irp);

    Header->PresentationTime.Time = Time;
    Header->PresentationTime.Numerator = Header->PresentationTime.Denominator = 1;
    Header->OptionsFlags |= KSSTREAM_HEADER_OPTIONSF_TIMEVALID;
}

VOID
CPacketQueue::Finish(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    if (!NT_SUCCESS(Status))
        Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_SOUND_INCREMENT);
}

VOID
CPacketQueue::Advance(
    _In_ PIRP Irp,
    _In_ ULONG Length,
    _In_ BOOLEAN EndFrame,
    _Inout_opt_ CPacketQueue *Next,
    _In_ ULONGLONG End)
{
    PKSSTREAM_HEADER Header = PACKET_HEADER(Irp);

    ASSERT(Length <= PacketBytes(Irp, Header) - PACKET_OFFSET(Irp));
    PACKET_OFFSET(Irp) += Length;
    if (!PacketIsWrite(Irp))
        Header->DataUsed = static_cast<ULONG>(PACKET_OFFSET(Irp));
    if (PACKET_OFFSET(Irp) == PacketBytes(Irp, Header) || EndFrame)
    {
        PACKET_OFFSET(Irp) = 0;
        PACKET_MDL(Irp) = PACKET_MDL(Irp)->Next;
        PACKET_HEADER(Irp) = reinterpret_cast<PKSSTREAM_HEADER>(reinterpret_cast<PUCHAR>(Header) + Header->Size);
        PacketSkipEmpty(Irp);
    }
    if (reinterpret_cast<PUCHAR>(PACKET_HEADER(Irp)) < PacketEnd(Irp))
    {
        KsReleaseIrpOnCancelableQueue(Irp, NULL);
        return;
    }
    KsRemoveSpecificIrpFromCancelableQueue(Irp);
    if (Next == NULL)
    {
        Finish(Irp, STATUS_SUCCESS);
        return;
    }
    PACKET_END(Irp) = End;
    KsAddIrpToCancelableQueue(&Next->m_Requests, &Next->m_Lock, Irp, KsListEntryTail, NULL);
}

VOID
CPacketQueue::Reach(
    _In_ ULONGLONG Place)
{
    PIRP Irp;

    while ((Irp = KsRemoveIrpFromCancelableQueue(&m_Requests, &m_Lock, KsListEntryHead, KsAcquireOnlySingleItem)) != NULL)
    {
        if (PACKET_END(Irp) > Place)
        {
            KsReleaseIrpOnCancelableQueue(Irp, NULL);
            return;
        }
        KsRemoveSpecificIrpFromCancelableQueue(Irp);
        Finish(Irp, STATUS_SUCCESS);
    }
}

VOID
CPacketQueue::Flush()
{
    PIRP Irp;

    while ((Irp = KsRemoveIrpFromCancelableQueue(&m_Requests, &m_Lock, KsListEntryHead, KsAcquireAndRemove)) != NULL)
        Finish(Irp, STATUS_CANCELLED);
}
