/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decompress planar YUV frames of all sizes into buffers of the reported size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <vfw.h>

typedef struct _FRAME_CASE
{
    LONG Width;
    LONG Height;
    WORD Depth;
    LONG Missing;
    BOOL Accepted;
    LONG Short;
} FRAME_CASE;

static const FRAME_CASE Cases[] =
{
    { 1, 1, 24, 0, TRUE }, { 2, 1, 24, 0, TRUE }, { 3, 1, 24, 0, TRUE }, { 4, 1, 24, 0, TRUE },
    { 1, 2, 24, 0, TRUE }, { 2, 2, 24, 0, TRUE }, { 3, 2, 24, 0, TRUE }, { 4, 2, 24, 0, TRUE },
    { 5, 4, 24, 0, TRUE }, { 6, 4, 24, 0, TRUE }, { 7, 4, 24, 0, TRUE }, { 8, 4, 24, 0, TRUE },
    { 5, 3, 24, 0, TRUE }, { 6, 3, 24, 0, TRUE }, { 7, 3, 24, 0, TRUE }, { 8, 3, 24, 0, TRUE },
    { 18, 16, 24, 0, TRUE }, { 32, 16, 24, 0, TRUE }, { 32, 16, 16, 0, TRUE }, { 32, 16, 8, 0, TRUE },
    { 18, 16, 16, 0, TRUE }, { 18, 16, 8, 0, TRUE },
    { 32, 16, 24, 0, FALSE, 4 }, { 32, 16, 16, 0, FALSE, 64 }, { 18, 16, 24, 0, FALSE, 32 },
    { 32, 16, 24, 1, FALSE }, { 32, 16, 24, 128, FALSE }, { 32, 16, 24, 256, FALSE }, { 32, 16, 24, 768, FALSE },
    { 0x10000, 0x10000, 24, -1, FALSE }, { 0x10000, 0x5556, 24, -1, FALSE }, { 0x4000, 0x10000, 24, -1, FALSE },
    { -32, 16, 24, -1, FALSE }, { 32, MINLONG, 24, -1, FALSE }, { MINLONG, 16, 24, -1, FALSE },
};

static PUCHAR
AllocateGuarded(SIZE_T Size)
{
    SIZE_T Rounded = (Size + 0xfff) & ~(SIZE_T)0xfff;
    PUCHAR Pages = VirtualAlloc(NULL, Rounded + 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD Old;

    VirtualProtect(Pages + Rounded, 0x1000, PAGE_NOACCESS, &Old);
    return Pages + Rounded - Size;
}

static void
RunCase(const FRAME_CASE *Case)
{
    BITMAPINFOHEADER Input = { sizeof(Input) }, Output;
    ULONG InputSize, Stride, Row, i;
    PUCHAR Source, Target;
    BOOL Aligned;
    LONG Result;
    HIC Codec;

    Codec = ICOpen(ICTYPE_VIDEO, mmioFOURCC('I', 'Y', 'U', 'V'), ICMODE_DECOMPRESS);
    ok(Codec != NULL, "The codec does not open\n");
    if (!Codec)
        return;

    Input.biWidth = Case->Width;
    Input.biHeight = Case->Height;
    Input.biPlanes = 1;
    Input.biBitCount = 12;
    Input.biCompression = mmioFOURCC('I', 'Y', 'U', 'V');

    if (Case->Missing < 0)
    {
        Result = (LONG)ICDecompressQuery(Codec, &Input, NULL);
        trace("%ld x %ld: query %ld\n", Case->Width, Case->Height, Result);
        ZeroMemory(&Output, sizeof(Output));
        Result = (LONG)ICDecompressGetFormat(Codec, &Input, &Output);
        trace("%ld x %ld: format %ld, %ld x %ld, size %lu\n", Case->Width, Case->Height, Result, Output.biWidth,
              Output.biHeight, Output.biSizeImage);
        ok(Result == ICERR_BADFORMAT, "%ld x %ld: ICDecompressGetFormat returned %ld and size %lu\n", Case->Width,
           Case->Height, Result, Output.biSizeImage);
        ICClose(Codec);
        return;
    }

    InputSize = Case->Width * Case->Height + 2 * (((Case->Width + 1) / 2) * ((Case->Height + 1) / 2));
    Input.biSizeImage = InputSize - Case->Missing;
    ZeroMemory(&Output, sizeof(Output));
    Result = (LONG)ICDecompressGetFormat(Codec, &Input, &Output);
    ok(Result == ICERR_OK || broken(Result == ICERR_BADFORMAT && Case->Height < 16),
       "%ld x %ld: ICDecompressGetFormat returned %ld\n", Case->Width, Case->Height, Result);
    if (Result != ICERR_OK)
    {
        ICClose(Codec);
        return;
    }
    Stride = (Case->Width * 3 + 3) & ~3;
    trace("%ld x %ld: size %lu\n", Case->Width, Case->Height, Output.biSizeImage);
    Aligned = Output.biSizeImage == Stride * Case->Height;
    ok(Aligned || broken(Output.biSizeImage == Case->Width * 3 * Case->Height), "%ld x %ld: size %lu instead of %lu\n",
       Case->Width, Case->Height, Output.biSizeImage, Stride * Case->Height);
    if (Case->Depth != 24)
    {
        Output.biBitCount = Case->Depth;
        Stride = (Case->Width * Case->Depth / 8 + 3) & ~3;
        Output.biSizeImage = Stride * Case->Height;
        Aligned = TRUE;
    }
    Output.biSizeImage -= Case->Short;

    Result = (LONG)ICDecompressBegin(Codec, &Input, &Output);
    trace("%ld x %ld: ICDecompressBegin returned %ld\n", Case->Width, Case->Height, Result);
    if (Result == ICERR_OK)
    {
        Source = AllocateGuarded(Input.biSizeImage);
        Target = AllocateGuarded(Output.biSizeImage);
        FillMemory(Source, Input.biSizeImage, 128);
        FillMemory(Target, Output.biSizeImage, 0x55);
        Result = (LONG)ICDecompress(Codec, 0, &Input, Source, &Output, Target);
        trace("%ld x %ld: ICDecompress returned %ld\n", Case->Width, Case->Height, Result);
        if (Case->Accepted && Aligned)
            ok(Result == ICERR_OK, "%ld x %ld: ICDecompress returned %ld\n", Case->Width, Case->Height, Result);
        else
            ok(Result == ICERR_BADIMAGESIZE, "%ld x %ld, %ld and %ld missing: ICDecompress returned %ld\n", Case->Width,
               Case->Height, Case->Missing, Case->Short, Result);
        if (Result == ICERR_OK && Case->Depth == 24)
        {
            for (Row = 0; Row < (ULONG)Case->Height; Row++)
            {
                for (i = 0; i < (ULONG)Case->Width * 3; i++)
                {
                    if (Target[Row * Stride + i] < 126 || Target[Row * Stride + i] > 134)
                        break;
                }
                ok(i == (ULONG)Case->Width * 3, "%ld x %ld: row %lu has %02x at %lu\n", Case->Width, Case->Height, Row,
                   Target[Row * Stride + i], i);
            }
        }
        ICDecompressEnd(Codec);
    }
    ICClose(Codec);
}

START_TEST(YuvFrames)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char **Arguments;
    DWORD ExitCode;
    ULONG Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunCase(&Cases[atoi(Arguments[2])]);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        sprintf(CommandLine, "\"%s\" YuvFrames %lu", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %lu: CreateProcessA failed with %lu\n", Index, GetLastError());
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 0, "%ld x %ld, %u bits, %ld missing: ended with 0x%08lx\n", Cases[Index].Width, Cases[Index].Height,
           Cases[Index].Depth, Cases[Index].Missing, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
