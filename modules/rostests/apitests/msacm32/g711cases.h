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

typedef struct _G711_SUGGESTION
{
    const char *Name;
    WAVEFORMATEX Source;
    DWORD Given;
    WAVEFORMATEX Wanted;
    BOOL Possible;
    WAVEFORMATEX Suggested;
} G711_SUGGESTION;

#define GIVEN_TAG ACM_FORMATSUGGESTF_WFORMATTAG
#define GIVEN_CHANNELS ACM_FORMATSUGGESTF_NCHANNELS
#define GIVEN_RATE ACM_FORMATSUGGESTF_NSAMPLESPERSEC
#define GIVEN_BITS ACM_FORMATSUGGESTF_WBITSPERSAMPLE

#define PCM_MONO { WAVE_FORMAT_PCM, 1, 8000, 16000, 2, 16 }
#define PCM_STEREO { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16 }
#define ALAW_MONO { WAVE_FORMAT_ALAW, 1, 8000, 8000, 1, 8 }
#define ALAW_STEREO { WAVE_FORMAT_ALAW, 2, 48000, 96000, 2, 8 }
#define MULAW_MONO { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 }
#define MULAW_STEREO { WAVE_FORMAT_MULAW, 2, 48000, 96000, 2, 8 }

/* Fields of the wanted format which are not given are filled with other values */
static const G711_SUGGESTION G711Suggestions[] =
{
    { "PCM", PCM_MONO, 0, { 0 }, TRUE, ALAW_MONO },
    { "PCM stereo", PCM_STEREO, 0, { 0 }, TRUE, ALAW_STEREO },
    { "PCM to mu-law", PCM_STEREO, GIVEN_TAG, { WAVE_FORMAT_MULAW }, TRUE, MULAW_STEREO },
    { "PCM to all of A-law", PCM_STEREO, GIVEN_TAG | GIVEN_CHANNELS | GIVEN_RATE | GIVEN_BITS, ALAW_STEREO, TRUE, ALAW_STEREO },
    { "PCM to 8 bits", PCM_MONO, GIVEN_BITS, { 0, .wBitsPerSample = 8 }, TRUE, ALAW_MONO },
    { "PCM to 16 bits", PCM_MONO, GIVEN_BITS, { 0, .wBitsPerSample = 16 }, FALSE },
    { "PCM to PCM", PCM_MONO, GIVEN_TAG, { WAVE_FORMAT_PCM }, FALSE },
    { "PCM mono to stereo", PCM_MONO, GIVEN_CHANNELS, { 0, 2 }, FALSE },
    { "PCM stereo to mono", PCM_STEREO, GIVEN_CHANNELS, { 0, 1 }, FALSE },
    { "PCM to another rate", PCM_MONO, GIVEN_RATE, { 0, 0, 11025 }, FALSE },
    { "PCM with a wrong byte rate", { WAVE_FORMAT_PCM, 2, 8000, 16000, 4, 16 }, 0, { 0 }, FALSE },
    { "A-law", ALAW_STEREO, 0, { 0 }, TRUE, PCM_STEREO },
    { "A-law to PCM", ALAW_MONO, GIVEN_TAG, { WAVE_FORMAT_PCM }, TRUE, PCM_MONO },
    { "A-law to mu-law", ALAW_STEREO, GIVEN_TAG, { WAVE_FORMAT_MULAW }, TRUE, MULAW_STEREO },
    { "A-law to A-law", ALAW_STEREO, GIVEN_TAG, { WAVE_FORMAT_ALAW }, FALSE },
    { "A-law to 8 bits", ALAW_STEREO, GIVEN_BITS, { 0, .wBitsPerSample = 8 }, TRUE, MULAW_STEREO },
    { "A-law to 16 bits", ALAW_MONO, GIVEN_BITS, { 0, .wBitsPerSample = 16 }, TRUE, PCM_MONO },
    { "A-law to 12 bits", ALAW_MONO, GIVEN_BITS, { 0, .wBitsPerSample = 12 }, FALSE },
    { "A-law to PCM of 8 bits", ALAW_MONO, GIVEN_TAG | GIVEN_BITS, { WAVE_FORMAT_PCM, .wBitsPerSample = 8 }, FALSE },
    { "A-law stereo to mono", ALAW_STEREO, GIVEN_CHANNELS, { 0, 1 }, FALSE },
    { "A-law with half the byte rate", { WAVE_FORMAT_ALAW, 2, 8000, 8000, 2, 8 }, 0, { 0 }, FALSE },
    { "mu-law", MULAW_MONO, 0, { 0 }, TRUE, PCM_MONO },
    { "mu-law to 8 bits", MULAW_MONO, GIVEN_BITS, { 0, .wBitsPerSample = 8 }, TRUE, ALAW_MONO },
    { "mu-law to another rate", MULAW_MONO, GIVEN_TAG | GIVEN_RATE, { WAVE_FORMAT_PCM, 0, 16000 }, FALSE },
};

static const DWORD G711Rates[] = { 8000, 11025, 16000, 22050, 44100 };

static WAVEFORMATEX
G711Wanted(const G711_SUGGESTION *Case)
{
    WAVEFORMATEX Format;

    memset(&Format, 0x55, sizeof(Format));
    if (Case->Given & GIVEN_TAG)
        Format.wFormatTag = Case->Wanted.wFormatTag;
    if (Case->Given & GIVEN_CHANNELS)
        Format.nChannels = Case->Wanted.nChannels;
    if (Case->Given & GIVEN_RATE)
        Format.nSamplesPerSec = Case->Wanted.nSamplesPerSec;
    if (Case->Given & GIVEN_BITS)
        Format.wBitsPerSample = Case->Wanted.wBitsPerSample;
    return Format;
}

static BOOL
G711SameFormat(const WAVEFORMATEX *First, const WAVEFORMATEX *Second)
{
    return !memcmp(First, Second, First->wFormatTag == WAVE_FORMAT_PCM ? sizeof(PCMWAVEFORMAT) : sizeof(WAVEFORMATEX));
}
