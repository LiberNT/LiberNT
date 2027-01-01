/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MS ADPCM codec opens a stream only when the block size fits its samples
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include "dll/win32/msadp32.acm/msadp32.c"
#include <hostcheck.h>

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
    { 1, 256, 500, TRUE }, { 1, 512, 1012, TRUE }, { 1, 1024, 2036, TRUE }, { 1, 70, 128, TRUE }, { 1, 255, 498, TRUE },
    { 2, 512, 500, TRUE }, { 2, 1024, 1012, TRUE }, { 2, 2048, 2036, TRUE }, { 2, 140, 128, TRUE }, { 2, 511, 499, TRUE },
    { 1, 7, 2, TRUE }, { 1, 8, 4, TRUE }, { 2, 14, 2, TRUE }, { 2, 15, 3, TRUE },
    { 1, 0, 500, FALSE }, { 1, 0, 0, FALSE }, { 1, 0, 65524, FALSE }, { 1, 6, 0, FALSE }, { 1, 6, 2, FALSE }, { 1, 1, 2, FALSE },
    { 2, 0, 500, FALSE }, { 2, 0, 0, FALSE }, { 2, 12, 0, FALSE }, { 2, 13, 1, FALSE }, { 2, 13, 2, FALSE }, { 2, 7, 2, FALSE },
    { 1, 256, 0, FALSE }, { 1, 256, 1, FALSE }, { 1, 256, 498, FALSE }, { 1, 256, 501, FALSE }, { 1, 256, 65535, FALSE },
    { 2, 512, 0, FALSE }, { 2, 512, 2, FALSE }, { 2, 512, 1012, FALSE }, { 2, 512, 65535, FALSE }, { 1, 7, 500, FALSE },
};

static sigjmp_buf Crash;

HANDLE WINAPI GetProcessHeap(VOID)
{
    return NULL;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    return calloc(1, Size);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    free(Memory);
    return TRUE;
}

static void OnCrash(int Signal)
{
    siglongjmp(Crash, Signal);
}

static void Convert(ACMDRVSTREAMINSTANCE *Instance, const BLOCK_CASE *Case)
{
    ACMDRVSTREAMSIZE Size = { sizeof(Size), ACM_STREAMSIZEF_SOURCE, BLOCKS * Case->BlockAlign };
    ACMDRVSTREAMHEADER Header = { sizeof(Header) };
    LRESULT Result;

    if (sigsetjmp(Crash, 1))
    {
        HOST_CHECK_MSG(FALSE, "%u channels, %u bytes, %u samples: the codec crashed", Case->Channels, Case->BlockAlign,
                       Case->SamplesPerBlock);
        return;
    }

    Result = ADPCM_StreamSize(Instance, &Size);
    HOST_CHECK_MSG(Result == MMSYSERR_NOERROR, "%u channels, %u bytes, %u samples: the size returned %u", Case->Channels,
                   Case->BlockAlign, Case->SamplesPerBlock, (unsigned int)Result);
    if (Result != MMSYSERR_NOERROR)
        return;

    Header.cbSrcLength = Size.cbSrcLength;
    Header.pbSrc = calloc(1, Header.cbSrcLength);
    Header.cbDstLength = Size.cbDstLength;
    Header.pbDst = calloc(1, Header.cbDstLength);
    Result = ADPCM_StreamConvert(Instance, &Header);
    HOST_CHECK_MSG(Result == MMSYSERR_NOERROR, "%u channels, %u bytes, %u samples: the conversion returned %u",
                   Case->Channels, Case->BlockAlign, Case->SamplesPerBlock, (unsigned int)Result);
    HOST_CHECK_MSG(Header.cbDstLengthUsed == BLOCKS * Case->SamplesPerBlock * 2u * Case->Channels,
                   "%u channels, %u bytes, %u samples: %u bytes were converted", Case->Channels, Case->BlockAlign,
                   Case->SamplesPerBlock, (unsigned int)Header.cbDstLengthUsed);
    free(Header.pbSrc);
    free(Header.pbDst);
}

static LRESULT Open(ACMDRVSTREAMINSTANCE *Instance, const BLOCK_CASE *Case, ADPCMWAVEFORMAT *Adpcm, WAVEFORMATEX *Pcm)
{
    *Pcm = (WAVEFORMATEX){ WAVE_FORMAT_PCM, Case->Channels, 22050, 44100 * Case->Channels, 2 * Case->Channels, 16 };
    Adpcm->wfx = (WAVEFORMATEX){ WAVE_FORMAT_ADPCM, Case->Channels, 22050, 11025, Case->BlockAlign, 4, 32 };
    Adpcm->wSamplesPerBlock = Case->SamplesPerBlock;
    *Instance = (ACMDRVSTREAMINSTANCE){ sizeof(*Instance), &Adpcm->wfx, Pcm };
    return ADPCM_StreamOpen(Instance);
}

int main(void)
{
    BYTE Buffer[sizeof(ADPCMWAVEFORMAT) + sizeof(MSADPCM_CoeffSet)] = { 0 };
    ADPCMWAVEFORMAT *Adpcm = (ADPCMWAVEFORMAT *)Buffer;
    ACMDRVSTREAMINSTANCE Instance;
    WAVEFORMATEX Pcm;
    LRESULT Result;
    ULONG Index;

    signal(SIGFPE, OnCrash);
    Adpcm->wNumCoef = ARRAYSIZE(MSADPCM_CoeffSet);
    CopyMemory(Adpcm->aCoef, MSADPCM_CoeffSet, sizeof(MSADPCM_CoeffSet));
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const BLOCK_CASE *Case = &Cases[Index];

        Result = Open(&Instance, Case, Adpcm, &Pcm);
        HOST_CHECK_MSG((Result == MMSYSERR_NOERROR) == Case->Accepted, "%u channels, %u bytes, %u samples: opened with %u",
                       Case->Channels, Case->BlockAlign, Case->SamplesPerBlock, (unsigned int)Result);
        if (Result != MMSYSERR_NOERROR)
            continue;
        Convert(&Instance, Case);
        ADPCM_StreamClose(&Instance);
    }

    Adpcm->wNumCoef = 6;
    HOST_CHECK(Open(&Instance, &Cases[0], Adpcm, &Pcm) != MMSYSERR_NOERROR);
    Adpcm->wNumCoef = 7;
    Adpcm->aCoef[6].iCoef2 += 1;
    HOST_CHECK(Open(&Instance, &Cases[0], Adpcm, &Pcm) != MMSYSERR_NOERROR);
    return HOST_CHECK_DONE();
}
