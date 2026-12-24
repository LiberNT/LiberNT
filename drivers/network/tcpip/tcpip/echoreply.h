/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Store echo replies the way the calling process lays them out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _ECHO_REPLY_BUFFER
{
    PUCHAR System;
    PUCHAR User;
    ULONG Free;
    ULONG Count;
    BOOLEAN Is32Bit;
} ECHO_REPLY_BUFFER, *PECHO_REPLY_BUFFER;

BOOLEAN
EchoReplyIs32Bit(
    _In_ PIRP Irp);

ULONG
EchoReplyHeaderSize(
    _In_ BOOLEAN Is32Bit);

BOOLEAN
EchoReplyStore(
    _Inout_ PECHO_REPLY_BUFFER Buffer,
    _In_ PICMP_ECHO_REPLY Reply,
    _In_reads_bytes_(DataSize) const VOID *Data,
    _In_ ULONG DataSize,
    _In_reads_bytes_opt_(OptionsSize) const VOID *Options,
    _In_ ULONG OptionsSize);

ULONG
EchoReplyPack(
    _In_ const ECHO_REPLY_BUFFER *Buffer,
    _In_ ULONG Length);
