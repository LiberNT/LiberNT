/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pictures and results of the Cinepak decompressor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <vfw.h>

#define FRONT 0x1000
#define GRAY 0x60

typedef enum { Whole, LongBook, LongColourBook, LateEntries, LateColourEntries, ManyBlocks, HighStrip, ManyStrips, NoSize, Cut } KIND;

static const PCSTR Kinds[] = { "whole", "long book", "long colour book", "late entries", "late colour entries", "many blocks", "high strip",
                               "many strips", "no size", "cut" };

static const struct { LONG Width, Height; } Sizes[] = { { 4, 4 }, { 8, 8 }, { 5, 4 }, { 6, 8 }, { 7, 4 }, { 8, 5 }, { 4, 6 }, { 8, 7 }, { 5, 5 }, { 64, 48 } };

static const WORD Depths[] = { 8, 16, 24, 32 };

static BYTE Frame[0x20000];
static ULONG Size;

static void Put(ULONG Value, ULONG Bytes)
{
    while (Bytes--)
        Frame[Size++] = (BYTE)(Value >> (8 * Bytes));
}

static ULONG BeginChunk(WORD Id)
{
    Put(Id, 2);
    Put(0, 2);
    return Size - 4;
}

static void EndChunk(ULONG Start)
{
    ULONG End = Size;

    Size = Start + 2;
    Put(End - Start, 2);
    Size = End;
}

static void MakeFrame(LONG Width, LONG Height, KIND Kind)
{
    ULONG Blocks = (Width + 3) / 4 * ((Height + 3) / 4), Strips = Kind == ManyStrips ? 31 : 1, Start, i, j, k;

    Size = 0;
    Put(0, 4);
    Put(Width, 2);
    Put(Height, 2);
    Put(Strips, 2);
    for (j = 0; j < Strips; j++)
    {
        Start = Size;
        Put(0x1000, 2);
        Put(0, 2);
        Put(0, 4);
        Put(Kind == HighStrip ? 0x7000 : (Height + 3) / 4 * 4, 2);
        Put(Width, 2);
        i = BeginChunk(0x2600);
        for (k = 0; k < (Kind == LongBook ? 8000 : 1); k++)
            Put(GRAY * 0x01010101u, 4);
        EndChunk(i);
        if (Kind == LongColourBook)
        {
            i = BeginChunk(0x2000);
            for (k = 0; k < 6000; k++)
                Put(GRAY, 1), Put(GRAY, 1), Put(GRAY, 1), Put(GRAY, 1), Put(0, 2);
            EndChunk(i);
        }
        if (Kind == LateEntries || Kind == LateColourEntries)
        {
            i = BeginChunk(Kind == LateEntries ? 0x2500 : 0x2100);
            for (k = 0; k < 2000; k++)
                Put(0, 4);
            Put(0xFFFFFFFF, 4);
            for (k = 0; k < 32; k++)
                Put(0x11223344, 4), Put(0, Kind == LateEntries ? 0 : 2);
            EndChunk(i);
        }
        i = BeginChunk(0x3200);
        for (k = 0; k < (Kind == ManyBlocks || Kind == HighStrip ? 0x7000 : Blocks); k++)
            Put(0, 1);
        EndChunk(i);
        EndChunk(Start);
    }
    Frame[1] = (BYTE)(Size >> 16);
    Frame[2] = (BYTE)(Size >> 8);
    Frame[3] = (BYTE)Size;
}

static PUCHAR AllocateGuarded(SIZE_T Bytes)
{
    SIZE_T Rounded = (Bytes + 0xfff) & ~(SIZE_T)0xfff;
    PUCHAR Pages = VirtualAlloc(NULL, Rounded + 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD Old;

    if (!Pages)
        return NULL;
    if (!VirtualProtect(Pages + Rounded, 0x1000, PAGE_NOACCESS, &Old))
    {
        Old = GetLastError();
        VirtualFree(Pages, 0, MEM_RELEASE);
        SetLastError(Old);
        return NULL;
    }
    return Pages + Rounded - Bytes;
}

static void FreeGuarded(PUCHAR Buffer, SIZE_T Bytes)
{
    SIZE_T Rounded = (Bytes + 0xfff) & ~(SIZE_T)0xfff;

    if (Buffer)
        VirtualFree(Buffer + Bytes - Rounded, 0, MEM_RELEASE);
}

static void Decompress(HIC Codec, LONG Width, LONG Height, WORD Depth, BOOL TopDown, KIND Kind, ULONG Length)
{
    struct { BITMAPINFOHEADER Header; RGBQUAD Colours[256]; } Output = { { sizeof(BITMAPINFOHEADER) } };
    BITMAPINFOHEADER Input = { sizeof(Input) };
    ULONG Stride = ((Width * Depth + 31) >> 3) & ~3, Bytes = Stride * Height, i, Wrong = 0;
    PUCHAR Source, Target;
    LONG Result;

    MakeFrame(Width, Height, Kind);
    if (Kind == Cut)
        Size = Length;
    Input.biWidth = Width;
    Input.biHeight = Height;
    Input.biPlanes = 1;
    Input.biBitCount = 24;
    Input.biCompression = mmioFOURCC('c', 'v', 'i', 'd');
    Input.biSizeImage = Kind == NoSize ? 0 : Size;
    Output.Header.biWidth = Width;
    Output.Header.biHeight = TopDown ? -Height : Height;
    Output.Header.biPlanes = 1;
    Output.Header.biBitCount = Depth;
    Output.Header.biSizeImage = Bytes;

    winetest_push_context("%ldx%ld, %u bits%s, %s %lu", Width, Height, Depth, TopDown ? " down" : "", Kinds[Kind], Length);
    Result = (LONG)ICDecompressBegin(Codec, &Input, &Output);
    ok(Result == ICERR_OK, "ICDecompressBegin returned %ld\n", Result);
    if (Result == ICERR_OK)
    {
        Source = AllocateGuarded(Size);
        Target = AllocateGuarded(FRONT + Bytes);
        ok(Source && Target, "No guarded buffers, error %lu\n", GetLastError());
        if (!Source || !Target)
            goto Done;
        memcpy(Source, Frame, Size);
        memset(Target, 0xCC, FRONT + Bytes);
        Result = (LONG)ICDecompress(Codec, 0, &Input, Source, &Output.Header, Target + FRONT);
        for (i = 0; i < FRONT; i++)
            Wrong += Target[i] != 0xCC;
        ok(!Wrong, "%lu bytes in front of the picture were changed\n", Wrong);
        if (Kind == Whole && Depth >= 24)
        {
            for (i = 0; i < Bytes; i++)
                Wrong += i % Stride < (ULONG)Width * Depth / 8 && (Depth == 24 || i % 4 != 3) && Target[FRONT + i] != GRAY;
            ok(Result == ICERR_OK && !Wrong, "The result is %ld, %lu bytes are wrong\n", Result, Wrong);
        }
        if (Kind == NoSize)
            ok(Result == ICERR_ERROR, "The result is %ld\n", Result);
        if (Kind != Whole && (Kind != Cut || (Depth == 24 && !TopDown && Width == 8 && Height == 8)))
            trace("ICDecompress returned %ld, first byte %02x\n", Result, Target[FRONT]);
Done:
        FreeGuarded(Source, Size);
        FreeGuarded(Target, FRONT + Bytes);
        ICDecompressEnd(Codec);
    }
    winetest_pop_context();
}

static void MakePattern(LONG Width, LONG Height)
{
    ULONG Blocks = (Width + 3) / 4 * ((Height + 3) / 4), Start, i, j, k;

    Size = 0;
    Put(0, 4);
    Put(Width, 2);
    Put(Height, 2);
    Put(1, 2);
    Start = Size;
    Put(0x1000, 2);
    Put(0, 2);
    Put(0, 4);
    Put((Height + 3) / 4 * 4, 2);
    Put(Width, 2);
    for (j = 0; j < 2; j++)
    {
        i = BeginChunk(j ? 0x2600 : 0x2400);
        for (k = 0; k < 16; k++)
            Put(16 + 12 * ((k + 5 * j) % 16), 1);
        EndChunk(i);
    }
    i = BeginChunk(0x3000);
    for (k = 0; k < Blocks; k++)
    {
        if (k % 32 == 0)
            Put(0xAAAAAAAA, 4);
        if (k % 2)
            Put(k % 4, 1);
        else
            Put(k % 4 ? 0x03020100 : 0x00010203, 4);
    }
    EndChunk(i);
    EndChunk(Start);
    Frame[1] = (BYTE)(Size >> 16);
    Frame[2] = (BYTE)(Size >> 8);
    Frame[3] = (BYTE)Size;
}

static BOOL DecodePattern(HIC Codec, LONG Width, LONG Height, WORD Depth, BOOL TopDown, PUCHAR Target)
{
    struct { BITMAPINFOHEADER Header; RGBQUAD Colours[256]; } Output = { { sizeof(BITMAPINFOHEADER) } };
    BITMAPINFOHEADER Input = { sizeof(Input) };
    LONG Result;

    MakePattern(Width, Height);
    Input.biWidth = Width;
    Input.biHeight = Height;
    Input.biPlanes = 1;
    Input.biBitCount = 24;
    Input.biCompression = mmioFOURCC('c', 'v', 'i', 'd');
    Input.biSizeImage = Size;
    Output.Header.biWidth = Width;
    Output.Header.biHeight = TopDown ? -Height : Height;
    Output.Header.biPlanes = 1;
    Output.Header.biBitCount = Depth;
    Output.Header.biSizeImage = (((Width * Depth + 31) >> 3) & ~3) * Height;

    Result = (LONG)ICDecompressBegin(Codec, &Input, &Output);
    ok(Result == ICERR_OK, "ICDecompressBegin returned %ld\n", Result);
    if (Result != ICERR_OK)
        return FALSE;
    Result = (LONG)ICDecompress(Codec, 0, &Input, Frame, &Output.Header, Target);
    ok(Result == ICERR_OK, "ICDecompress returned %ld\n", Result);
    ICDecompressEnd(Codec);
    return Result == ICERR_OK;
}

static void ComparePattern(HIC Codec, LONG Width, LONG Height, WORD Depth)
{
    static BYTE Reference[64 * 48 * 4], Picture[64 * 48 * 4];
    LONG FullWidth = (Width + 3) & ~3, FullHeight = (Height + 3) & ~3, TopDown, x, y;
    ULONG FullStride = ((FullWidth * Depth + 31) >> 3) & ~3, Stride = ((Width * Depth + 31) >> 3) & ~3, Wrong;

    winetest_push_context("%ldx%ld, %u bits, pattern", Width, Height, Depth);
    if (DecodePattern(Codec, FullWidth, FullHeight, Depth, TRUE, Reference))
    {
        if (Depth == 24)
            ok(Reference[0] == 16 && Reference[FullStride] == 40, "The first rows start with %u and %u\n", Reference[0], Reference[FullStride]);
        for (TopDown = 0; TopDown < 2; TopDown++)
        {
            if (!DecodePattern(Codec, Width, Height, Depth, TopDown, Picture))
                continue;
            for (y = 0, Wrong = 0; y < Height; y++)
            {
                PUCHAR Row = Picture + (TopDown ? y : Height - 1 - y) * Stride;

                for (x = 0; x < Width * Depth / 8; x++)
                    Wrong += (Depth != 32 || x % 4 != 3) && Row[x] != Reference[y * FullStride + x];
            }
            ok(!Wrong, "%lu bytes are wrong%s\n", Wrong, TopDown ? " from the top" : "");
        }
    }
    winetest_pop_context();
}

static void MakeStrips(ULONG Strips, const BYTE *Grays)
{
    ULONG Start, i, j;

    Size = 0;
    Put(0x01000000, 4);
    Put(8, 2);
    Put(8, 2);
    Put(Strips, 2);
    for (j = 0; j < Strips; j++)
    {
        Start = Size;
        Put(Grays ? 0x1000 : 0x1100, 2);
        Put(0, 2);
        Put(0, 4);
        Put(4, 2);
        Put(8, 2);
        if (Grays)
        {
            i = BeginChunk(0x2600);
            Put(Grays[j] * 0x01010101u, 4);
            EndChunk(i);
        }
        i = BeginChunk(0x3200);
        Put(0, 2);
        EndChunk(i);
        EndChunk(Start);
    }
    Frame[1] = (BYTE)(Size >> 16);
    Frame[2] = (BYTE)(Size >> 8);
    Frame[3] = (BYTE)Size;
}

static void KeptCodebooks(HIC Codec)
{
    static const BYTE First[] = { 0x30, 0x90 }, Second[] = { 0x60 };
    static const struct { ULONG Strips; const BYTE *Grays; BYTE Top, Bottom; } Frames[] =
    {
        { 2, First, 0x30, 0x90 }, { 1, Second, 0x60, 0x90 }, { 2, NULL, 0x60, 0x90 }
    };
    BITMAPINFOHEADER Input = { sizeof(Input), 8, 8, 1, 24 }, Output = { sizeof(Output), 8, -8, 1, 24 };
    BYTE Picture[8 * 8 * 3];
    ULONG i;
    LONG Result;

    Input.biCompression = mmioFOURCC('c', 'v', 'i', 'd');
    Output.biSizeImage = sizeof(Picture);
    memset(Picture, 0xCC, sizeof(Picture));
    Result = (LONG)ICDecompressBegin(Codec, &Input, &Output);
    ok(Result == ICERR_OK, "ICDecompressBegin returned %ld\n", Result);
    if (Result != ICERR_OK)
        return;
    for (i = 0; i < ARRAYSIZE(Frames); i++)
    {
        MakeStrips(Frames[i].Strips, Frames[i].Grays);
        Input.biSizeImage = Size;
        Result = (LONG)ICDecompress(Codec, i ? ICDECOMPRESS_NOTKEYFRAME : 0, &Input, Frame, &Output, Picture);
        ok(Result == ICERR_OK && Picture[0] == Frames[i].Top && Picture[sizeof(Picture) - 1] == Frames[i].Bottom,
           "Frame %lu: the result is %ld, the corners are %02x and %02x\n", i, Result, Picture[0], Picture[sizeof(Picture) - 1]);
    }
    ICDecompressEnd(Codec);
}

static const KIND FrameKinds[] = { Whole, HighStrip, ManyStrips, ManyBlocks, NoSize, Cut };
static const KIND BookKinds[] = { LongBook, LongColourBook, LateEntries, LateColourEntries };

static void RunCase(ULONG Case, const KIND *Tried, ULONG Count)
{
    HIC Codec = ICOpen(ICTYPE_VIDEO, mmioFOURCC('c', 'v', 'i', 'd'), ICMODE_DECOMPRESS);
    KIND Kind = Tried[Case % Count];
    ULONG Index = Case / Count, i, j;

    ok(Codec != NULL, "The codec does not open\n");
    if (Index == ARRAYSIZE(Sizes))
    {
        KeptCodebooks(Codec);
        ICClose(Codec);
        return;
    }
    if (Kind == Whole)
    {
        for (i = 0; i < ARRAYSIZE(Depths); i++)
            ComparePattern(Codec, Sizes[Index].Width, Sizes[Index].Height, Depths[i]);
    }
    for (i = 0; i < 2 * ARRAYSIZE(Depths); i++)
    {
        if (Kind != Cut)
        {
            Decompress(Codec, Sizes[Index].Width, Sizes[Index].Height, Depths[i / 2], i % 2, Kind, 0);
            continue;
        }
        for (j = 1; j < 48; j++)
            Decompress(Codec, Sizes[Index].Width, Sizes[Index].Height, Depths[i / 2], i % 2, Kind, j);
    }
    ICClose(Codec);
}

static void RunTest(const char *Test, const KIND *Tried, ULONG Count, BOOL KeptBooks)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char **Arguments;
    DWORD ExitCode;
    ULONG Case, Index, Kind;
    BOOL Success;
    HIC Codec;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        winetest_mute_threshold = 1000;
        RunCase(atoi(Arguments[2]), Tried, Count);
        return;
    }
    Codec = ICOpen(ICTYPE_VIDEO, mmioFOURCC('c', 'v', 'i', 'd'), ICMODE_DECOMPRESS);
    if (!Codec)
    {
        skip("There is no Cinepak codec for this architecture\n");
        return;
    }
    if (GetModuleHandleA("iccvid.dll") && GetModuleFileNameA(GetModuleHandleA("iccvid.dll"), Path, _countof(Path)))
        trace("The codec is %s\n", Path);
    ICClose(Codec);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Case = 0; Case < ARRAYSIZE(Sizes) * Count + (KeptBooks ? 1 : 0); Case++)
    {
        sprintf(CommandLine, "\"%s\" %s %lu", Path, Test, Case);
        ExitCode = ~0u;
        Success = CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
        ok(Success, "CreateProcessA failed with %lu\n", GetLastError());
        if (!Success)
            continue;
        if (WaitForSingleObject(Process.hProcess, 60000) == WAIT_TIMEOUT)
        {
            TerminateProcess(Process.hProcess, 0xC0000102);
            WaitForSingleObject(Process.hProcess, 10000);
        }
        Success = WaitForSingleObject(Process.hProcess, 0) == WAIT_OBJECT_0 && GetExitCodeProcess(Process.hProcess, &ExitCode);
        Index = Case / Count;
        Kind = Tried[Case % Count];
        if (Index < ARRAYSIZE(Sizes))
        {
            ok(Success && ExitCode == 0, "%ldx%ld, %s: ended with 0x%08lx\n", Sizes[Index].Width, Sizes[Index].Height, Kinds[Kind], ExitCode);
        }
        else
        {
            ok(Success && ExitCode == 0, "kept codebooks: ended with 0x%08lx\n", ExitCode);
        }
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}

START_TEST(CinepakFrames)
{
    RunTest("CinepakFrames", FrameKinds, ARRAYSIZE(FrameKinds), FALSE);
}

START_TEST(CinepakCodebooks)
{
    RunTest("CinepakCodebooks", BookKinds, ARRAYSIZE(BookKinds), TRUE);
}
