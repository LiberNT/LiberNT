/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Convert IMA ADPCM blocks whose size does or does not fit their samples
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
} BLOCK_CASE;

static const BLOCK_CASE Cases[] =
{
    { 1, 256, 505, TRUE }, { 1, 512, 1017, TRUE }, { 1, 1024, 2041, TRUE }, { 1, 36, 65, TRUE },
    { 2, 512, 505, TRUE }, { 2, 1024, 1017, TRUE }, { 2, 2048, 2041, TRUE }, { 2, 72, 65, TRUE },
    { 1, 256, 497, FALSE }, { 1, 256, 1, FALSE }, { 2, 512, 497, FALSE }, { 2, 512, 1, FALSE },
    { 1, 128, 505, FALSE }, { 1, 255, 505, FALSE }, { 1, 4, 505, FALSE }, { 1, 0, 505, FALSE }, { 1, 0, 1, FALSE },
    { 1, 3, 1, FALSE }, { 1, 256, 503, FALSE }, { 1, 256, 0, FALSE }, { 1, 256, 501, FALSE }, { 1, 1, 65533, FALSE },
    { 2, 256, 505, FALSE }, { 2, 511, 505, FALSE }, { 2, 8, 505, FALSE }, { 2, 0, 505, FALSE }, { 2, 0, 1, FALSE },
    { 2, 512, 501, FALSE }, { 2, 508, 501, FALSE }, { 2, 512, 503, FALSE }, { 2, 12, 5, FALSE }, { 2, 16, 5, FALSE },
    { 2, 1, 65529, FALSE }, { 1, 4, 1, FALSE }, { 2, 8, 1, FALSE }, { 1, 6, 5, FALSE }, { 1, 254, 501, FALSE },
    { 1, 8, 9, TRUE }, { 2, 16, 9, TRUE }, { 1, 257, 505, FALSE }, { 2, 513, 505, FALSE },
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
RunCase(const BLOCK_CASE *Case, BOOL Encode)
{
    PCSTR Name = Encode ? "encode" : "decode";
    IMAADPCMWAVEFORMAT Adpcm = { { WAVE_FORMAT_IMA_ADPCM } };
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
    Adpcm.wfx.nChannels = Case->Channels;
    Adpcm.wfx.nSamplesPerSec = 22050;
    Adpcm.wfx.wBitsPerSample = 4;
    Adpcm.wfx.nBlockAlign = Case->BlockAlign;
    Adpcm.wfx.nAvgBytesPerSec = 11025 * Case->Channels;
    Adpcm.wfx.cbSize = 2;
    Adpcm.wSamplesPerBlock = Case->SamplesPerBlock;

    Result = acmStreamOpen(&Stream, NULL, Encode ? &Pcm : &Adpcm.wfx, Encode ? &Adpcm.wfx : &Pcm, NULL, 0, 0,
                           ACM_STREAMOPENF_NONREALTIME);
    trace("%s %u channels, %u bytes, %u samples: acmStreamOpen returned %u\n", Name, Case->Channels, Case->BlockAlign,
          Case->SamplesPerBlock, Result);
    ok((Result == MMSYSERR_NOERROR) == Case->Accepted, "%s %u channels, %u bytes, %u samples: acmStreamOpen returned %u\n",
       Name, Case->Channels, Case->BlockAlign, Case->SamplesPerBlock, Result);
    if (Result != MMSYSERR_NOERROR)
        return;

    SourceSize = BLOCKS * (Encode ? Case->SamplesPerBlock * 2 * Case->Channels : Case->BlockAlign);
    Result = acmStreamSize(Stream, SourceSize, &TargetSize, ACM_STREAMSIZEF_SOURCE);
    trace("%s: acmStreamSize returned %u, %lu -> %lu\n", Name, Result, SourceSize, TargetSize);
    if (Result == MMSYSERR_NOERROR)
    {
        Header.pbSrc = AllocateGuarded(SourceSize);
        Header.cbSrcLength = SourceSize;
        Header.pbDst = AllocateGuarded(TargetSize);
        Header.cbDstLength = TargetSize;
        Result = acmStreamPrepareHeader(Stream, &Header, 0);
        ok(Result == MMSYSERR_NOERROR, "acmStreamPrepareHeader returned %u\n", Result);
        Result = acmStreamConvert(Stream, &Header, ACM_STREAMCONVERTF_BLOCKALIGN);
        trace("%s: acmStreamConvert returned %u, %lu -> %lu\n", Name, Result, Header.cbSrcLengthUsed, Header.cbDstLengthUsed);
        ok(Result == MMSYSERR_NOERROR, "%s: acmStreamConvert returned %u\n", Name, Result);
        ok(Header.cbSrcLengthUsed == SourceSize && Header.cbDstLengthUsed <= TargetSize, "%s: converted %lu of %lu to %lu of %lu\n",
           Name, Header.cbSrcLengthUsed, SourceSize, Header.cbDstLengthUsed, TargetSize);
        acmStreamUnprepareHeader(Stream, &Header, 0);
    }
    acmStreamClose(Stream, 0);
}

START_TEST(ImaAdpcm)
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
        RunCase(&Cases[Index / 2], Index % 2);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < 2 * _countof(Cases); Index++)
    {
        sprintf(CommandLine, "\"%s\" ImaAdpcm %lu", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %lu: CreateProcessA failed with %lu\n", Index, GetLastError());
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == 0, "%s %u channels, %u bytes, %u samples: ended with 0x%08lx\n", Index % 2 ? "encode" : "decode",
           Cases[Index / 2].Channels, Cases[Index / 2].BlockAlign, Cases[Index / 2].SamplesPerBlock, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
