/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A multimedia file held in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TEST_FILE ((HMMIO)(ULONG_PTR)0x6000)

static BYTE FileData[32768];
static LONG FileSize, Position;

LONG WINAPI mmioSeek(HMMIO Handle, LONG Offset, INT Origin)
{
    HOST_CHECK(Handle == TEST_FILE);
    Position = Offset + (Origin == SEEK_CUR ? Position : Origin == SEEK_END ? FileSize : 0);
    return Position;
}

LONG WINAPI mmioRead(HMMIO Handle, HPSTR Buffer, LONG Bytes)
{
    HOST_CHECK(Handle == TEST_FILE);
    Bytes = Position < FileSize ? min(Bytes, FileSize - Position) : 0;
    memcpy(Buffer, FileData + Position, Bytes);
    Position += Bytes;
    return Bytes;
}

LONG WINAPI mmioWrite(HMMIO Handle, const char *Buffer, LONG Bytes)
{
    HOST_CHECK(Handle == TEST_FILE);
    HOST_CHECK(Position >= 0 && Bytes >= 0 && Position + Bytes <= (LONG)sizeof(FileData));
    memcpy(FileData + Position, Buffer, Bytes);
    Position += Bytes;
    FileSize = max(FileSize, Position);
    return Bytes;
}

MMRESULT WINAPI mmioCreateChunk(HMMIO Handle, LPMMCKINFO Chunk, UINT Flags)
{
    if (Flags & (MMIO_CREATERIFF | MMIO_CREATELIST))
        Chunk->ckid = Flags & MMIO_CREATERIFF ? FOURCC_RIFF : FOURCC_LIST;
    mmioWrite(Handle, (const char *)Chunk, 8);
    Chunk->dwDataOffset = Position;
    Chunk->dwFlags = MMIO_DIRTY;
    if (Flags & (MMIO_CREATERIFF | MMIO_CREATELIST))
        mmioWrite(Handle, (const char *)&Chunk->fccType, 4);
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI mmioAscend(HMMIO Handle, LPMMCKINFO Chunk, UINT Flags)
{
    const LONG End = Position;

    (void)Flags;
    if (!(Chunk->dwFlags & MMIO_DIRTY))
    {
        mmioSeek(Handle, Chunk->dwDataOffset + ((Chunk->cksize + 1) & ~1), SEEK_SET);
        return MMSYSERR_NOERROR;
    }
    Chunk->cksize = End - Chunk->dwDataOffset;
    Chunk->dwFlags = 0;
    mmioSeek(Handle, Chunk->dwDataOffset - 4, SEEK_SET);
    mmioWrite(Handle, (const char *)&Chunk->cksize, 4);
    mmioSeek(Handle, End, SEEK_SET);
    if (Chunk->cksize & 1)
        mmioWrite(Handle, "", 1);
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI mmioDescend(HMMIO Handle, LPMMCKINFO Chunk, const MMCKINFO *Parent, UINT Flags)
{
    const MMCKINFO Wanted = *Chunk;

    for (;;)
    {
        if (Parent && Position >= (LONG)(Parent->dwDataOffset + Parent->cksize))
            return MMIOERR_CHUNKNOTFOUND;
        if (mmioRead(Handle, (HPSTR)Chunk, 8) != 8)
            return MMIOERR_CHUNKNOTFOUND;
        Chunk->dwDataOffset = Position;
        Chunk->dwFlags = 0;
        Chunk->fccType = 0;
        if (Chunk->ckid == FOURCC_RIFF || Chunk->ckid == FOURCC_LIST)
            mmioRead(Handle, (HPSTR)&Chunk->fccType, 4);
        if (Flags != MMIO_FINDRIFF || (Chunk->ckid == FOURCC_RIFF && Chunk->fccType == Wanted.fccType))
            return MMSYSERR_NOERROR;
        mmioAscend(Handle, Chunk, 0);
    }
}

MMRESULT WINAPI mmioFlush(HMMIO Handle, UINT Flags)
{
    (void)Flags;
    HOST_CHECK(Handle == TEST_FILE);
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI mmioClose(HMMIO Handle, UINT Flags)
{
    (void)Flags;
    HOST_CHECK(Handle == TEST_FILE);
    return MMSYSERR_NOERROR;
}
