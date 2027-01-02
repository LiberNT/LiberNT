/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations shared by the compression formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RTLP_XPRESS_HUFFMAN_DECODER_SIZE 0x1420

ULONG
RtlpXpressWorkSpaceSize(
    _In_ BOOLEAN Best);

NTSTATUS
RtlpXpressCompress(
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Out_ PULONG FinalSize,
    _In_ BOOLEAN Best,
    _Out_ PVOID WorkSpace);

NTSTATUS
RtlpXpressDecompress(
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_ PULONG FinalSize);

ULONG
RtlpXpressHuffmanWorkSpaceSize(
    _In_ BOOLEAN Best);

NTSTATUS
RtlpXpressHuffmanCompress(
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _Out_ PULONG FinalSize,
    _In_ BOOLEAN Best,
    _Out_ PVOID WorkSpace);

NTSTATUS
RtlpXpressHuffmanDecompress(
    _Out_writes_bytes_to_(OutputSize, *FinalSize) PUCHAR Output,
    _In_ ULONG OutputSize,
    _In_reads_bytes_(InputSize) PUCHAR Input,
    _In_ ULONG InputSize,
    _Out_ PULONG FinalSize,
    _Out_ PVOID WorkSpace);
