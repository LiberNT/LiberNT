/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MS ADPCM decoder reports no output when a block names a predictor that does not exist
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msadp32.acm/msadp32.c"
#include <hostcheck.h>

#define BLOCKS 4
#define BLOCK_SIZE 256
#define NO_BLOCK BLOCKS

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }

static void Check(WORD Channels, WORD Bits, ULONG BadBlock, WORD BadChannel, BYTE Predictor)
{
    BYTE Format[sizeof(ADPCMWAVEFORMAT) + sizeof(MSADPCM_CoeffSet)] = { 0 }, Source[BLOCKS * BLOCK_SIZE] = { 0 };
    ADPCMWAVEFORMAT *Adpcm = (ADPCMWAVEFORMAT *)Format;
    WORD Samples = (BLOCK_SIZE / Channels - 7) * 2 + 2, Align = Channels * Bits / 8;
    WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, Channels, 22050, 22050 * Align, Align, Bits };
    ACMDRVSTREAMINSTANCE Stream = { sizeof(Stream), &Adpcm->wfx, &Pcm };
    ACMDRVSTREAMHEADER Header = { sizeof(Header) };
    DWORD Expected;

    Adpcm->wfx = (WAVEFORMATEX){ WAVE_FORMAT_ADPCM, Channels, 22050, 11025, BLOCK_SIZE, 4, 32 };
    Adpcm->wSamplesPerBlock = Samples;
    Adpcm->wNumCoef = ARRAY_SIZE(MSADPCM_CoeffSet);
    memcpy(Adpcm->aCoef, MSADPCM_CoeffSet, sizeof(MSADPCM_CoeffSet));
    if (BadBlock < BLOCKS)
        Source[BadBlock * BLOCK_SIZE + BadChannel] = Predictor;

    HOST_CHECK(ADPCM_StreamOpen(&Stream) == MMSYSERR_NOERROR);
    Header.pbSrc = Source;
    Header.cbSrcLength = sizeof(Source);
    Header.cbDstLength = BLOCKS * Samples * Align;
    Header.pbDst = malloc(Header.cbDstLength);
    Header.fdwConvert = ACM_STREAMCONVERTF_BLOCKALIGN;
    HOST_CHECK(ADPCM_StreamConvert(&Stream, &Header) == MMSYSERR_NOERROR);

    Expected = Predictor > 6 && BadBlock < BLOCKS ? 0 : Header.cbDstLength;
    if (Expected && Channels == 1 && Bits == 8)
        Expected -= BLOCKS * 2;
    HOST_CHECK_MSG(Header.cbDstLengthUsed == Expected, "%u channels, %u bits, predictor %u in block %u, channel %u: "
                   "%u bytes written, expected %u", Channels, Bits, Predictor, BadBlock, BadChannel,
                   Header.cbDstLengthUsed, Expected);
    HOST_CHECK_MSG(Header.cbSrcLengthUsed == sizeof(Source), "%u channels, %u bits, predictor %u in block %u, channel %u: "
                   "%u bytes read", Channels, Bits, Predictor, BadBlock, BadChannel, Header.cbSrcLengthUsed);
    free(Header.pbDst);
    ADPCM_StreamClose(&Stream);
}

int main(void)
{
    static const BYTE Predictors[] = { 6, 7, 255 };
    WORD Channels, Bits, Channel;
    ULONG Block, Index;

    for (Channels = 1; Channels <= 2; Channels++)
    {
        for (Bits = 8; Bits <= 16; Bits += 8)
        {
            Check(Channels, Bits, NO_BLOCK, 0, 0);
            for (Index = 0; Index < ARRAY_SIZE(Predictors); Index++)
            {
                for (Block = 0; Block < BLOCKS; Block++)
                {
                    for (Channel = 0; Channel < Channels; Channel++)
                        Check(Channels, Bits, Block, Channel, Predictors[Index]);
                }
            }
        }
    }
    return HOST_CHECK_DONE();
}
