/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decode MS ADPCM blocks whose size does or does not fit their samples
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>

#define BLOCKS 4

typedef struct _BLOCK_CASE
{
    WORD Channels;
    WORD BlockAlign;
    WORD SamplesPerBlock;
    BOOL Accepted;
    WORD Coefficients;
    SHORT LastCoefficient;
} BLOCK_CASE;

static const BLOCK_CASE Cases[] =
{
    { 1, 256, 500, TRUE }, { 1, 512, 1012, TRUE }, { 1, 1024, 2036, TRUE }, { 1, 70, 128, TRUE }, { 1, 255, 498, TRUE },
    { 2, 512, 500, TRUE }, { 2, 1024, 1012, TRUE }, { 2, 2048, 2036, TRUE }, { 2, 140, 128, TRUE }, { 2, 511, 499, TRUE },
    { 1, 7, 2, TRUE }, { 1, 8, 4, TRUE }, { 2, 14, 2, TRUE }, { 2, 15, 3, TRUE },
    { 1, 0, 500, FALSE }, { 1, 0, 0, FALSE }, { 1, 0, 65524, FALSE }, { 1, 6, 0, FALSE }, { 1, 6, 2, FALSE }, { 1, 1, 2, FALSE },
    { 2, 0, 500, FALSE }, { 2, 0, 0, FALSE }, { 2, 12, 0, FALSE }, { 2, 13, 1, FALSE }, { 2, 13, 2, FALSE }, { 2, 7, 2, FALSE },
    { 1, 256, 0, FALSE }, { 1, 256, 1, FALSE }, { 1, 256, 498, FALSE }, { 1, 256, 501, FALSE }, { 1, 256, 65535, FALSE },
    { 2, 512, 0, FALSE }, { 2, 512, 2, FALSE }, { 2, 512, 1012, FALSE }, { 2, 512, 65535, FALSE }, { 1, 7, 500, FALSE },
    { 1, 256, 500, TRUE, 7, -232 }, { 1, 256, 500, FALSE, 6, -232 }, { 1, 256, 500, FALSE, 8, -232 }, { 1, 256, 500, FALSE, 7, -231 },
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
RunCase(const BLOCK_CASE *Case)
{
    static const ADPCMCOEFSET Coefficients[7] =
    {
        { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 }, { 240, 0 }, { 460, -208 }, { 392, -232 }
    };
    BYTE Buffer[sizeof(ADPCMWAVEFORMAT) + sizeof(Coefficients)] = { 0 };
    ADPCMWAVEFORMAT *Adpcm = (ADPCMWAVEFORMAT *)Buffer;
    WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM };
    ACMSTREAMHEADER Header = { sizeof(Header) };
    DWORD SourceSize, TargetSize = 0;
    HACMSTREAM Stream = NULL;
    MMRESULT Result;

    Pcm.nChannels = Case->Channels;
    Pcm.nSamplesPerSec = 22050;
    Pcm.wBitsPerSample = 16;
    Pcm.nBlockAlign = 2 * Case->Channels;
    Pcm.nAvgBytesPerSec = Pcm.nSamplesPerSec * Pcm.nBlockAlign;
    Adpcm->wfx.wFormatTag = WAVE_FORMAT_ADPCM;
    Adpcm->wfx.nChannels = Case->Channels;
    Adpcm->wfx.nSamplesPerSec = 22050;
    Adpcm->wfx.wBitsPerSample = 4;
    Adpcm->wfx.nBlockAlign = Case->BlockAlign;
    Adpcm->wfx.nAvgBytesPerSec = 11025 * Case->Channels;
    Adpcm->wfx.cbSize = 32;
    Adpcm->wSamplesPerBlock = Case->SamplesPerBlock;
    Adpcm->wNumCoef = RTL_NUMBER_OF(Coefficients);
    CopyMemory(Adpcm->aCoef, Coefficients, sizeof(Coefficients));
    if (Case->Coefficients)
    {
        Adpcm->wNumCoef = Case->Coefficients;
        Adpcm->aCoef[6].iCoef2 = Case->LastCoefficient;
    }

    Result = acmStreamOpen(&Stream, NULL, &Adpcm->wfx, &Pcm, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME);
    trace("%u channels, %u bytes, %u samples: acmStreamOpen returned %u\n", Case->Channels, Case->BlockAlign,
          Case->SamplesPerBlock, Result);
    ok((Result == MMSYSERR_NOERROR) == Case->Accepted, "%u channels, %u bytes, %u samples: acmStreamOpen returned %u\n",
       Case->Channels, Case->BlockAlign, Case->SamplesPerBlock, Result);
    if (Result != MMSYSERR_NOERROR)
        return;

    SourceSize = BLOCKS * Case->BlockAlign;
    Result = acmStreamSize(Stream, SourceSize, &TargetSize, ACM_STREAMSIZEF_SOURCE);
    trace("acmStreamSize returned %u, %lu -> %lu\n", Result, SourceSize, TargetSize);
    if (Result == MMSYSERR_NOERROR)
    {
        Header.pbSrc = AllocateGuarded(SourceSize);
        Header.cbSrcLength = SourceSize;
        Header.pbDst = AllocateGuarded(TargetSize);
        Header.cbDstLength = TargetSize;
        Result = acmStreamPrepareHeader(Stream, &Header, 0);
        ok(Result == MMSYSERR_NOERROR, "acmStreamPrepareHeader returned %u\n", Result);
        Result = acmStreamConvert(Stream, &Header, ACM_STREAMCONVERTF_BLOCKALIGN);
        trace("acmStreamConvert returned %u, %lu -> %lu\n", Result, Header.cbSrcLengthUsed, Header.cbDstLengthUsed);
        ok(Result == MMSYSERR_NOERROR, "acmStreamConvert returned %u\n", Result);
        ok(Header.cbSrcLengthUsed == SourceSize, "%lu of %lu bytes were converted\n", Header.cbSrcLengthUsed, SourceSize);
        ok(Header.cbDstLengthUsed <= TargetSize, "%lu bytes were written to %lu\n", Header.cbDstLengthUsed, TargetSize);
        acmStreamUnprepareHeader(Stream, &Header, 0);
    }
    acmStreamClose(Stream, 0);
}

START_TEST(MsAdpcm)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char **Arguments;
    DWORD ExitCode;
    ULONG Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Index = atoi(Arguments[2]);
        RunCase(&Cases[Index]);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        sprintf(CommandLine, "\"%s\" MsAdpcm %lu", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %lu: CreateProcessA failed with %lu\n", Index, GetLastError());
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 0, "%u channels, %u bytes, %u samples: ended with 0x%08lx\n", Cases[Index].Channels,
           Cases[Index].BlockAlign, Cases[Index].SamplesPerBlock, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
