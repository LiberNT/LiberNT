/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Buffer sizes of MP3 streams whose format has no usable frame or block size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>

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

static void
CheckSize(HACMSTREAM Stream, const SIZE_CASE *Case, DWORD Flags, DWORD Expected)
{
    MMRESULT Result;
    DWORD Length = 0;

    Result = acmStreamSize(Stream, Case->Length, &Length, Flags);
    ok(Result == (Expected ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "%lu bytes/s: %lu bytes, flags %lu returned %u\n",
       Case->ByteRate, Case->Length, Flags, Result);
    if (Expected)
        ok(Length == Expected, "%lu bytes/s: %lu bytes, flags %lu need %lu bytes, expected %lu\n", Case->ByteRate,
           Case->Length, Flags, Length, Expected);
}

START_TEST(Mp3Size)
{
    MPEGLAYER3WAVEFORMAT Coded =
    {
        { WAVE_FORMAT_MPEGLAYER3, 2, 44100, 16000, 1, 0, MPEGLAYER3_WFX_EXTRA_BYTES },
        MPEGLAYER3_ID_MPEG, MPEGLAYER3_FLAG_PADDING_OFF, 417, 1, 1393
    };
    WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16 };
    HACMSTREAM Stream;
    MMRESULT Result;
    ULONG i;

    Result = acmStreamOpen(NULL, NULL, &Coded.wfx, &Pcm, NULL, 0, 0, ACM_STREAMOPENF_QUERY);
    if (Result != MMSYSERR_NOERROR)
    {
        skip("The MP3 codec is not available, error %u\n", Result);
        return;
    }

    for (i = 0; i < _countof(Cases); i++)
    {
        Coded.wfx.nAvgBytesPerSec = Cases[i].ByteRate;
        Stream = NULL;
        Result = acmStreamOpen(&Stream, NULL, &Coded.wfx, &Pcm, NULL, 0, 0, 0);
        ok(Result == MMSYSERR_NOERROR, "%lu bytes/s: the stream was opened with %u\n", Cases[i].ByteRate, Result);
        if (Result != MMSYSERR_NOERROR)
            continue;
        CheckSize(Stream, &Cases[i], ACM_STREAMSIZEF_SOURCE, Cases[i].Decoded);
        CheckSize(Stream, &Cases[i], ACM_STREAMSIZEF_DESTINATION, Cases[i].Coded);
        acmStreamClose(Stream, 0);
    }

    Coded.wfx.nAvgBytesPerSec = 16000;
    for (i = 0; i <= 5; i++)
    {
        Pcm.nBlockAlign = (WORD)i;
        Result = acmStreamOpen(NULL, NULL, &Coded.wfx, &Pcm, NULL, 0, 0, ACM_STREAMOPENF_QUERY);
        ok(Result == (i == 4 ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "A decoded block size of %lu returned %u\n", i, Result);
    }
    Pcm.nBlockAlign = 4;
    Pcm.nAvgBytesPerSec = 0;
    Result = acmStreamOpen(NULL, NULL, &Coded.wfx, &Pcm, NULL, 0, 0, ACM_STREAMOPENF_QUERY);
    ok(Result == ACMERR_NOTPOSSIBLE, "A decoded byte rate of 0 returned %u\n", Result);
}
