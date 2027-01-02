/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video player converts frames and times of long and broken files without wrapping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <vfw.h>
#include <stdio.h>

#define FRAMES 3
#define FRAME_SIZE (8 * 8 * 3)

typedef struct _TIME_CASE
{
    DWORD MicroSecPerFrame;
    LONG Length;
    DWORD SeekTime;
    LONG SeekFrame;
} TIME_CASE;

static const TIME_CASE Cases[] =
{
    { 40000, 120, 80, 2 },
    { 33367, 101, 67, 2 },
    { 33367, 101, 66, 1 },
    { 2000000000, 6000000, 4500000, 2 },
    { 2000000000, 6000000, 1999999, 0 },
    { 0, 0, 80, -1 },
};

static DWORD
StartChunk(HMMIO File, FOURCC Id, FOURCC Type, MMCKINFO *Chunk)
{
    ZeroMemory(Chunk, sizeof(*Chunk));
    Chunk->ckid = Id;
    Chunk->fccType = Type;
    return mmioCreateChunk(File, Chunk, Id == FOURCC_RIFF ? MMIO_CREATERIFF : Id == FOURCC_LIST ? MMIO_CREATELIST : 0);
}

static void
WriteChunk(HMMIO File, FOURCC Id, const void *Data, LONG Size)
{
    MMCKINFO Chunk;

    StartChunk(File, Id, 0, &Chunk);
    mmioWrite(File, Data, Size);
    mmioAscend(File, &Chunk, 0);
}

static BOOL
CreateVideo(PWSTR Path, DWORD MicroSecPerFrame)
{
    BITMAPINFOHEADER Bitmap = { sizeof(Bitmap), 8, 8, 1, 24, BI_RGB, FRAME_SIZE };
    AVIINDEXENTRY Index[FRAMES];
    BYTE Frame[FRAME_SIZE] = { 0 };
    MainAVIHeader Header = { 0 };
    AVIStreamHeader Stream = { 0 };
    MMCKINFO Riff, List, Streams;
    HMMIO File;
    ULONG i;

    File = mmioOpenW(Path, NULL, MMIO_CREATE | MMIO_READWRITE);
    if (!File)
        return FALSE;

    Header.dwMicroSecPerFrame = MicroSecPerFrame;
    Header.dwFlags = AVIF_HASINDEX;
    Header.dwTotalFrames = FRAMES;
    Header.dwStreams = 1;
    Header.dwSuggestedBufferSize = FRAME_SIZE + 8;
    Header.dwWidth = 8;
    Header.dwHeight = 8;
    Stream.fccType = streamtypeVIDEO;
    Stream.fccHandler = mmioFOURCC('D', 'I', 'B', ' ');
    Stream.dwScale = MicroSecPerFrame;
    Stream.dwRate = 1000000;
    Stream.dwLength = FRAMES;
    Stream.dwSuggestedBufferSize = FRAME_SIZE;
    Stream.rcFrame.right = 8;
    Stream.rcFrame.bottom = 8;

    StartChunk(File, FOURCC_RIFF, formtypeAVI, &Riff);
    StartChunk(File, FOURCC_LIST, listtypeAVIHEADER, &List);
    WriteChunk(File, ckidAVIMAINHDR, &Header, sizeof(Header));
    StartChunk(File, FOURCC_LIST, listtypeSTREAMHEADER, &Streams);
    WriteChunk(File, ckidSTREAMHEADER, &Stream, sizeof(Stream));
    WriteChunk(File, ckidSTREAMFORMAT, &Bitmap, sizeof(Bitmap));
    mmioAscend(File, &Streams, 0);
    mmioAscend(File, &List, 0);
    StartChunk(File, FOURCC_LIST, listtypeAVIMOVIE, &List);
    for (i = 0; i < FRAMES; i++)
    {
        Index[i].ckid = mmioFOURCC('0', '0', 'd', 'b');
        Index[i].dwFlags = AVIIF_KEYFRAME;
        Index[i].dwChunkOffset = 4 + i * (FRAME_SIZE + 8);
        Index[i].dwChunkLength = FRAME_SIZE;
        WriteChunk(File, Index[i].ckid, Frame, sizeof(Frame));
    }
    mmioAscend(File, &List, 0);
    WriteChunk(File, ckidAVINEWINDEX, Index, sizeof(Index));
    mmioAscend(File, &Riff, 0);
    mmioClose(File, 0);
    return TRUE;
}

static MCIERROR
Send(PCWSTR Command, LONG *Value)
{
    WCHAR Text[64] = L"";
    MCIERROR Error = mciSendStringW(Command, Text, _countof(Text), NULL);

    if (Value)
        *Value = _wtol(Text);
    return Error;
}

static void
CheckVideo(const TIME_CASE *Case, PCWSTR Path)
{
    WCHAR Command[MAX_PATH + 64];
    MCIERROR Error;
    LONG Value;

    swprintf(Command, _countof(Command), L"open \"%ls\" type avivideo alias video", Path);
    Error = Send(Command, NULL);
    if (Error)
    {
        skip("The video player is not available, error %lu\n", Error);
        return;
    }

    Send(L"set video time format milliseconds", NULL);
    Error = Send(L"status video length", &Value);
    ok(Error == 0, "%lu us: the length failed with %lu\n", Case->MicroSecPerFrame, Error);
    ok(Value == Case->Length, "%lu us: the length is %ld ms, expected %ld\n", Case->MicroSecPerFrame, Value, Case->Length);

    swprintf(Command, _countof(Command), L"seek video to %lu wait", Case->SeekTime);
    Error = Send(Command, NULL);
    ok(Error == (Case->SeekFrame >= 0 ? 0 : MCIERR_OUTOFRANGE), "%lu us: the seek returned %lu\n",
       Case->MicroSecPerFrame, Error);
    Send(L"set video time format frames", NULL);
    Error = Send(L"status video position", &Value);
    ok(Error == 0, "%lu us: the position failed with %lu\n", Case->MicroSecPerFrame, Error);
    ok(Value == max(Case->SeekFrame, 0), "%lu us: %lu ms is frame %ld, expected %ld\n", Case->MicroSecPerFrame, Case->SeekTime,
       Value, max(Case->SeekFrame, 0));
    Send(L"close video", NULL);
}

START_TEST(avitime)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    ULONG i;

    GetTempPathW(_countof(Folder), Folder);
    for (i = 0; i < _countof(Cases); i++)
    {
        swprintf(Path, _countof(Path), L"%lsavitime%lu.avi", Folder, i);
        ok(CreateVideo(Path, Cases[i].MicroSecPerFrame), "The video could not be written\n");
        CheckVideo(&Cases[i], Path);
        DeleteFileW(Path);
    }
}
