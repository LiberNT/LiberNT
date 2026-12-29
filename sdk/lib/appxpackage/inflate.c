/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decompression of the files in a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"
#include <zlib.h>

/* Every block starts afresh, so one block decompresses without those before it */
HRESULT
AppxInflate(
    _In_reads_bytes_(InputSize) const VOID *Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_(OutputSize) PVOID Output,
    _In_ ULONG OutputSize,
    _In_ BOOL Last)
{
    z_stream Stream;
    BYTE Extra;
    int Result;

    ZeroMemory(&Stream, sizeof(Stream));
    Result = inflateInit2(&Stream, -MAX_WBITS);
    if (Result != Z_OK)
        return Result == Z_MEM_ERROR ? E_OUTOFMEMORY : E_FAIL;
    Stream.next_in = (Bytef *)Input;
    Stream.avail_in = InputSize;
    Stream.next_out = Output;
    Stream.avail_out = OutputSize;
    Result = OutputSize ? inflate(&Stream, Z_SYNC_FLUSH) : Z_OK;
    if ((Result == Z_OK || Result == Z_BUF_ERROR) && !Stream.avail_out)
    {
        Stream.next_out = &Extra;
        Stream.avail_out = 1;
        Result = inflate(&Stream, Z_SYNC_FLUSH);
        if (!Stream.avail_out)
            Result = Z_DATA_ERROR;
        else if (Result == Z_BUF_ERROR)
            Result = Z_OK;
        Stream.avail_out = 0;
    }
    inflateEnd(&Stream);
    if (Result == Z_MEM_ERROR)
        return E_OUTOFMEMORY;
    if (Stream.avail_out || Stream.avail_in || Result != (Last ? Z_STREAM_END : Z_OK))
        return APPX_E_CORRUPT_CONTENT;
    return S_OK;
}

ULONG
AppxCrc(
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    return crc32(0, Data, Size);
}
