/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Formats for the G.711 codec tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _G711_CASE
{
    const char *Name;
    WAVEFORMATEX Format;
    BOOL Accepted;
} G711_CASE;

/* Each format is opened against the matching format of the other kind with the same channels and rate */
static const G711_CASE G711Cases[] =
{
    { "A-law", { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 0 }, TRUE },
    { "A-law stereo", { WAVE_FORMAT_ALAW, 2, 44100, 88200, 2, 8, 0 }, TRUE },
    { "mu-law stereo, another rate", { WAVE_FORMAT_MULAW, 2, 48000, 96000, 2, 8, 0 }, TRUE },
    { "mu-law, no byte rate", { WAVE_FORMAT_MULAW, 1, 8000, 0, 1, 8, 0 }, FALSE },
    { "A-law, half the byte rate", { WAVE_FORMAT_ALAW, 2, 8000, 8000, 2, 8, 0 }, FALSE },
    { "mu-law, one byte per second too many", { WAVE_FORMAT_MULAW, 1, 8000, 8001, 1, 8, 0 }, FALSE },
    { "A-law, 16 bits", { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 16, 0 }, FALSE },
    { "A-law, no bits", { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 0, 0 }, FALSE },
    { "mu-law, no channels", { WAVE_FORMAT_MULAW, 0, 8000, 0, 0, 8, 0 }, FALSE },
    { "mu-law, three channels", { WAVE_FORMAT_MULAW, 3, 8000, 24000, 3, 8, 0 }, FALSE },
    { "A-law stereo, one byte per block", { WAVE_FORMAT_ALAW, 2, 8000, 16000, 1, 8, 0 }, FALSE },
    { "mu-law stereo, three bytes per block", { WAVE_FORMAT_MULAW, 2, 8000, 16000, 3, 8, 0 }, FALSE },
    { "A-law stereo, two samples per block", { WAVE_FORMAT_ALAW, 2, 8000, 16000, 4, 8, 0 }, TRUE },
    { "mu-law, no block size", { WAVE_FORMAT_MULAW, 1, 8000, 8000, 0, 8, 0 }, TRUE },
    { "A-law, more data behind the format", { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8, 2 }, FALSE },
    { "A-law, no rate", { WAVE_FORMAT_ALAW, 1, 0, 0, 1, 8, 0 }, TRUE },
    { "PCM", { WAVE_FORMAT_PCM, 1, 8000, 16000, 2, 16, 0 }, TRUE },
    { "PCM stereo, another rate", { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0 }, TRUE },
    { "PCM, no byte rate", { WAVE_FORMAT_PCM, 1, 8000, 0, 2, 16, 0 }, FALSE },
    { "PCM, wrong byte rate", { WAVE_FORMAT_PCM, 2, 8000, 16000, 4, 16, 0 }, FALSE },
    { "PCM, no block size", { WAVE_FORMAT_PCM, 1, 8000, 16000, 0, 16, 0 }, FALSE },
    { "PCM, two samples per block", { WAVE_FORMAT_PCM, 1, 8000, 32000, 4, 16, 0 }, FALSE },
    { "PCM, 8 bits", { WAVE_FORMAT_PCM, 1, 8000, 8000, 1, 8, 0 }, FALSE },
    { "PCM, three channels", { WAVE_FORMAT_PCM, 3, 8000, 48000, 6, 16, 0 }, FALSE },
};

static WAVEFORMATEX
G711Partner(const WAVEFORMATEX *Format, BOOL Other)
{
    WAVEFORMATEX Partner = { WAVE_FORMAT_PCM, Format->nChannels, Format->nSamplesPerSec, 0, 0, 16, 0 };

    if (Format->wFormatTag == WAVE_FORMAT_PCM || Other)
    {
        Partner.wFormatTag = Format->wFormatTag == WAVE_FORMAT_ALAW ? WAVE_FORMAT_MULAW : WAVE_FORMAT_ALAW;
        Partner.wBitsPerSample = 8;
    }
    Partner.nBlockAlign = Partner.nChannels * Partner.wBitsPerSample / 8;
    Partner.nAvgBytesPerSec = Partner.nSamplesPerSec * Partner.nBlockAlign;
    return Partner;
}
