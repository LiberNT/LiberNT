/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MP3 codec computes buffer sizes only for formats that have a frame and a block size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include "dll/win32/l3codeca.acm/mpegl3.c"
#include <hostcheck.h>

#define DIVIDED_BY_ZERO 0x0BADD1

typedef struct _SIZE_CASE
{
    DWORD ByteRate;
    DWORD Length;
    DWORD Decoded;
    DWORD Coded;
} SIZE_CASE;

static const SIZE_CASE Cases[] =
{
    { 0, 1000, 0, 0 }, { 1, 1000, 0, 0 }, { 38, 100000, 0, 0 },
    { 39, 1000, 4608000, 0 }, { 39, 10000, 46080000, 2 },
    { 100, 100000, 230400000, 42 }, { 4000, 10000, 446976, 208 },
    { 16000, 1, 4608, 0 }, { 16000, 1000, 13824, 0 }, { 16000, 4608, 55296, 417 }, { 16000, 100000, 1105920, 8757 },
    { 0xffffffff, 100000, 9216, 2045211 },
};

static sigjmp_buf DivideError;

mpg123_handle *mpg123_new(const char *Decoder, int *Error)
{
    return NULL;
}

int mpg123_open_feed(mpg123_handle *Handle)
{
    return MPG123_OK;
}

int mpg123_param(mpg123_handle *Handle, enum mpg123_parms Type, long Value, double Number)
{
    return MPG123_OK;
}

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
}

static LRESULT GetSize(ACMDRVSTREAMINSTANCE *Stream, ACMDRVSTREAMSIZE *Size)
{
    if (sigsetjmp(DivideError, 1))
        return DIVIDED_BY_ZERO;
    return MPEG3_StreamSize(Stream, Size);
}

static void CheckSize(ACMDRVSTREAMINSTANCE *Stream, const SIZE_CASE *Case, DWORD Flags, DWORD Expected)
{
    ACMDRVSTREAMSIZE Size = { sizeof(Size), Flags, Case->Length, Case->Length };
    BOOL ToPcm = Flags == ACM_STREAMSIZEF_SOURCE;
    DWORD Length;
    LRESULT Result;

    Result = GetSize(Stream, &Size);
    Length = ToPcm ? Size.cbDstLength : Size.cbSrcLength;
    HOST_CHECK_MSG(Result == (Expected ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "%u bytes/s: %u %s bytes returned %u",
                   (unsigned int)Case->ByteRate, (unsigned int)Case->Length, ToPcm ? "coded" : "decoded",
                   (unsigned int)Result);
    if (Result == MMSYSERR_NOERROR && Expected)
        HOST_CHECK_MSG(Length == Expected, "%u bytes/s: %u %s bytes need %u bytes, expected %u",
                       (unsigned int)Case->ByteRate, (unsigned int)Case->Length, ToPcm ? "coded" : "decoded",
                       (unsigned int)Length, (unsigned int)Expected);
}

int main(void)
{
    MPEGLAYER3WAVEFORMAT Coded =
    {
        { WAVE_FORMAT_MPEGLAYER3, 2, 44100, 16000, 1, 0, MPEGLAYER3_WFX_EXTRA_BYTES },
        MPEGLAYER3_ID_MPEG, MPEGLAYER3_FLAG_PADDING_OFF, 417, 1, 1393
    };
    WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16 };
    ACMDRVSTREAMINSTANCE Stream = { sizeof(Stream), &Coded.wfx, &Pcm };
    ULONG Index;
    LRESULT Result;

    signal(SIGFPE, OnDivideError);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Coded.wfx.nAvgBytesPerSec = Cases[Index].ByteRate;
        CheckSize(&Stream, &Cases[Index], ACM_STREAMSIZEF_SOURCE, Cases[Index].Decoded);
        CheckSize(&Stream, &Cases[Index], ACM_STREAMSIZEF_DESTINATION, Cases[Index].Coded);
    }

    for (Index = 0; Index <= 5; Index++)
    {
        Pcm.nBlockAlign = (WORD)Index;
        Result = MPEG3_StreamOpen(&Stream);
        HOST_CHECK_MSG(Result == (Index == 4 ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE),
                       "a decoded block size of %u returned %u", (unsigned int)Index, (unsigned int)Result);
    }
    Pcm.nBlockAlign = 4;
    Pcm.nAvgBytesPerSec = 0;
    HOST_CHECK(MPEG3_StreamOpen(&Stream) == ACMERR_NOTPOSSIBLE);
    return HOST_CHECK_DONE();
}
