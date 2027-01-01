/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A conversion of MS ADPCM data reports no output when a block names a predictor that does not exist
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>

#define BLOCKS 4
#define BLOCK_SIZE 256
#define NO_BLOCK BLOCKS

static void
Check(WORD Channels, WORD Bits, ULONG BadBlock, WORD BadChannel, BYTE Predictor)
{
    static const ADPCMCOEFSET Coefficients[7] =
    {
        { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 }, { 240, 0 }, { 460, -208 }, { 392, -232 }
    };
    static BYTE Source[BLOCKS * BLOCK_SIZE], Target[BLOCKS * BLOCK_SIZE * 4];
    BYTE Buffer[sizeof(ADPCMWAVEFORMAT) + sizeof(Coefficients)] = { 0 };
    ADPCMWAVEFORMAT *Adpcm = (ADPCMWAVEFORMAT *)Buffer;
    WORD Samples = (BLOCK_SIZE / Channels - 7) * 2 + 2;
    WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, Channels, 22050 };
    ACMSTREAMHEADER Header = { sizeof(Header) };
    HACMSTREAM Stream = NULL;
    MMRESULT Result;
    DWORD Expected;

    Pcm.wBitsPerSample = Bits;
    Pcm.nBlockAlign = Channels * Bits / 8;
    Pcm.nAvgBytesPerSec = Pcm.nSamplesPerSec * Pcm.nBlockAlign;
    Adpcm->wfx.wFormatTag = WAVE_FORMAT_ADPCM;
    Adpcm->wfx.nChannels = Channels;
    Adpcm->wfx.nSamplesPerSec = 22050;
    Adpcm->wfx.nAvgBytesPerSec = 11025 * Channels;
    Adpcm->wfx.nBlockAlign = BLOCK_SIZE;
    Adpcm->wfx.wBitsPerSample = 4;
    Adpcm->wfx.cbSize = 32;
    Adpcm->wSamplesPerBlock = Samples;
    Adpcm->wNumCoef = _countof(Coefficients);
    CopyMemory(Adpcm->aCoef, Coefficients, sizeof(Coefficients));

    Result = acmStreamOpen(&Stream, NULL, &Adpcm->wfx, &Pcm, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME);
    ok(Result == MMSYSERR_NOERROR, "%u channels, %u bits: acmStreamOpen returned %u\n", Channels, Bits, Result);
    if (Result != MMSYSERR_NOERROR)
        return;

    ZeroMemory(Source, sizeof(Source));
    if (BadBlock < BLOCKS)
        Source[BadBlock * BLOCK_SIZE + BadChannel] = Predictor;
    Header.pbSrc = Source;
    Header.cbSrcLength = sizeof(Source);
    Header.pbDst = Target;
    Header.cbDstLength = BLOCKS * Samples * Pcm.nBlockAlign;
    Expected = Predictor > 6 && BadBlock < BLOCKS ? 0 : Header.cbDstLength;
    if (Expected && Channels == 1 && Bits == 8)
        Expected -= BLOCKS * 2;
    Result = acmStreamPrepareHeader(Stream, &Header, 0);
    ok(Result == MMSYSERR_NOERROR, "%u channels, %u bits: acmStreamPrepareHeader returned %u\n", Channels, Bits, Result);
    if (Result == MMSYSERR_NOERROR)
    {
        Result = acmStreamConvert(Stream, &Header, ACM_STREAMCONVERTF_BLOCKALIGN);
        ok(Result == MMSYSERR_NOERROR, "%u channels, %u bits, predictor %u in block %lu, channel %u: returned %u\n",
           Channels, Bits, Predictor, BadBlock, BadChannel, Result);
        ok(Header.cbDstLengthUsed == Expected, "%u channels, %u bits, predictor %u in block %lu, channel %u: %lu bytes "
           "written, expected %lu\n", Channels, Bits, Predictor, BadBlock, BadChannel, Header.cbDstLengthUsed, Expected);
        ok(Header.cbSrcLengthUsed == sizeof(Source), "%u channels, %u bits, predictor %u in block %lu, channel %u: %lu "
           "bytes read\n", Channels, Bits, Predictor, BadBlock, BadChannel, Header.cbSrcLengthUsed);
        acmStreamUnprepareHeader(Stream, &Header, 0);
    }
    acmStreamClose(Stream, 0);
}

START_TEST(MsAdpcmBadBlock)
{
    static const BYTE Predictors[] = { 6, 7, 255 };
    WORD Channels, Bits, Channel;
    ULONG Block, Index;

    for (Channels = 1; Channels <= 2; Channels++)
    {
        for (Bits = 8; Bits <= 16; Bits += 8)
        {
            Check(Channels, Bits, NO_BLOCK, 0, 0);
            for (Index = 0; Index < _countof(Predictors); Index++)
            {
                for (Block = 0; Block < BLOCKS; Block++)
                {
                    for (Channel = 0; Channel < Channels; Channel++)
                        Check(Channels, Bits, Block, Channel, Predictors[Index]);
                }
            }
        }
    }
}
