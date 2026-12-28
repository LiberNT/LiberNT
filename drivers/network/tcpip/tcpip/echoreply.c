/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Store echo replies the way the calling process lays them out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <psdk/ipexport.h>
#include "echoreply.h"

BOOLEAN
EchoReplyIs32Bit(
    _In_ PIRP Irp)
{
#ifdef _WIN64
    return IoIs32bitProcess(Irp);
#else
    UNREFERENCED_PARAMETER(Irp);
    return FALSE;
#endif
}

ULONG
EchoReplyHeaderSize(
    _In_ BOOLEAN Is32Bit)
{
#ifdef _WIN64
    if (Is32Bit)
        return sizeof(ICMP_ECHO_REPLY32);
#else
    ASSERT(!Is32Bit);
#endif
    return sizeof(ICMP_ECHO_REPLY);
}

static
VOID
WriteHeader(
    _Out_ PUCHAR Buffer,
    _In_ BOOLEAN Is32Bit,
    _In_ const ICMP_ECHO_REPLY *Reply)
{
#ifdef _WIN64
    if (Is32Bit)
    {
        ICMP_ECHO_REPLY32 Reply32;

        RtlZeroMemory(&Reply32, sizeof(Reply32));
        Reply32.Address = Reply->Address;
        Reply32.Status = Reply->Status;
        Reply32.RoundTripTime = Reply->RoundTripTime;
        Reply32.DataSize = Reply->DataSize;
        Reply32.Reserved = Reply->Reserved;
        Reply32.Data = PtrToPtr32(Reply->Data);
        Reply32.Options.Ttl = Reply->Options.Ttl;
        Reply32.Options.Tos = Reply->Options.Tos;
        Reply32.Options.Flags = Reply->Options.Flags;
        Reply32.Options.OptionsSize = Reply->Options.OptionsSize;
        Reply32.Options.OptionsData = PtrToPtr32(Reply->Options.OptionsData);
        RtlCopyMemory(Buffer, &Reply32, sizeof(Reply32));
        return;
    }
#else
    ASSERT(!Is32Bit);
#endif
    RtlCopyMemory(Buffer, Reply, sizeof(*Reply));
}

static
VOID
ReadHeader(
    _In_ const UCHAR *Buffer,
    _In_ BOOLEAN Is32Bit,
    _Out_ PICMP_ECHO_REPLY Reply)
{
#ifdef _WIN64
    if (Is32Bit)
    {
        ICMP_ECHO_REPLY32 Reply32;

        RtlCopyMemory(&Reply32, Buffer, sizeof(Reply32));
        RtlZeroMemory(Reply, sizeof(*Reply));
        Reply->Address = Reply32.Address;
        Reply->Status = Reply32.Status;
        Reply->RoundTripTime = Reply32.RoundTripTime;
        Reply->DataSize = Reply32.DataSize;
        Reply->Reserved = Reply32.Reserved;
        Reply->Data = Ptr32ToPtr(Reply32.Data);
        Reply->Options.Ttl = Reply32.Options.Ttl;
        Reply->Options.Tos = Reply32.Options.Tos;
        Reply->Options.Flags = Reply32.Options.Flags;
        Reply->Options.OptionsSize = Reply32.Options.OptionsSize;
        Reply->Options.OptionsData = Ptr32ToPtr(Reply32.Options.OptionsData);
        return;
    }
#else
    ASSERT(!Is32Bit);
#endif
    RtlCopyMemory(Reply, Buffer, sizeof(*Reply));
}

BOOLEAN
EchoReplyStore(
    _Inout_ PECHO_REPLY_BUFFER Buffer,
    _In_ PICMP_ECHO_REPLY Reply,
    _In_reads_bytes_(DataSize) const VOID *Data,
    _In_ ULONG DataSize,
    _In_reads_bytes_opt_(OptionsSize) const VOID *Options,
    _In_ ULONG OptionsSize)
{
    const ULONG HeaderSize = EchoReplyHeaderSize(Buffer->Is32Bit);
    const ULONG Offset = Buffer->Count * HeaderSize;

    ASSERT(Buffer->System != NULL);
    ASSERT(Buffer->User != NULL);
    ASSERT(OptionsSize <= MAX_OPT_SIZE);

    if (Buffer->Free < HeaderSize)
        return FALSE;

    Buffer->Free -= HeaderSize;
    DataSize = min(DataSize, min(Buffer->Free, MAXUSHORT));
    Buffer->Free -= DataSize;
    Reply->DataSize = (USHORT)DataSize;
    Reply->Data = Buffer->User + Offset + HeaderSize + Buffer->Free;
    RtlCopyMemory(Buffer->System + Offset + HeaderSize + Buffer->Free, Data, DataSize);

    OptionsSize = min(OptionsSize, Buffer->Free);
    Buffer->Free -= OptionsSize;
    Reply->Options.OptionsSize = (UCHAR)OptionsSize;
    Reply->Options.OptionsData = Buffer->User + Offset + HeaderSize + Buffer->Free;
    if (OptionsSize != 0)
        RtlCopyMemory(Buffer->System + Offset + HeaderSize + Buffer->Free, Options, OptionsSize);

    WriteHeader(Buffer->System + Offset, Buffer->Is32Bit, Reply);
    Buffer->Count++;
    return TRUE;
}

ULONG
EchoReplyPack(
    _In_ const ECHO_REPLY_BUFFER *Buffer,
    _In_ ULONG Length)
{
    const ULONG HeaderSize = EchoReplyHeaderSize(Buffer->Is32Bit);
    ULONG Used = Buffer->Count * HeaderSize;
    ICMP_ECHO_REPLY Reply;
    PUCHAR Packed;
    ULONG i;

    ASSERT(Buffer->Count != 0);
    ASSERT(Used + Buffer->Free <= Length);

    Packed = ExAllocatePoolWithTag(NonPagedPool, Length, OUT_DATA_TAG);
    if (Packed == NULL)
        return Length;

    for (i = 0; i < Buffer->Count; i++)
    {
        ReadHeader(Buffer->System + i * HeaderSize, Buffer->Is32Bit, &Reply);

        ASSERT(Used + Reply.DataSize + Reply.Options.OptionsSize <= Length);
        RtlCopyMemory(Packed + Used, Buffer->System + ((PUCHAR)Reply.Data - Buffer->User), Reply.DataSize);
        Reply.Data = Buffer->User + Used;
        Used += Reply.DataSize;

        RtlCopyMemory(Packed + Used, Buffer->System + ((PUCHAR)Reply.Options.OptionsData - Buffer->User), Reply.Options.OptionsSize);
        Reply.Options.OptionsData = Buffer->User + Used;
        Used += Reply.Options.OptionsSize;

        WriteHeader(Packed + i * HeaderSize, Buffer->Is32Bit, &Reply);
    }

    ASSERT(Used <= Length);
    RtlCopyMemory(Buffer->System, Packed, Used);
    ExFreePoolWithTag(Packed, OUT_DATA_TAG);
    return Used;
}
