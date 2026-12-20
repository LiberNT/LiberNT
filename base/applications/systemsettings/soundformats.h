/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The formats the Sound page offers for an audio device
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <algorithm>
#include <vector>

static void
SetPcmFormat(WAVEFORMATEXTENSIBLE *Format, DWORD Rate, WORD ContainerBits, WORD ValidBits, WORD Channels)
{
    ZeroMemory(Format, sizeof(*Format));
    Format->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Format->Format.nChannels = Channels;
    Format->Format.nSamplesPerSec = Rate;
    Format->Format.wBitsPerSample = ContainerBits;
    Format->Format.nBlockAlign = Channels * ContainerBits / 8;
    Format->Format.nAvgBytesPerSec = Rate * Format->Format.nBlockAlign;
    Format->Format.cbSize = sizeof(*Format) - sizeof(Format->Format);
    Format->Samples.wValidBitsPerSample = ValidBits;
    Format->dwChannelMask = Channels == 1 ? SPEAKER_FRONT_CENTER : SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    Format->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
}

/*
 * The rates and depths the driver of the default endpoint takes at the mix channel
 * count: 16-bit first (the default), then 24-in-32 and 32-bit, as the driver answers.
 */
static std::vector<WAVEFORMATEXTENSIBLE>
AudioFormats(IAudioClient *client, const WAVEFORMATEX *mix)
{
    static const DWORD Rates[] = { 48000, 44100, 96000, 192000, 176400, 88200, 32000, 22050, 11025, 8000 };
    static const WORD Depths[][2] = { {16, 16}, {32, 24}, {32, 32} };
    std::vector<DWORD> rates(Rates, Rates + ARRAYSIZE(Rates));
    std::vector<WAVEFORMATEXTENSIBLE> formats;

    if (std::find(rates.begin(), rates.end(), mix->nSamplesPerSec) == rates.end())
        rates.push_back(mix->nSamplesPerSec);
    for (DWORD rate : rates)
    {
        for (size_t d = 0; d < ARRAYSIZE(Depths); d++)
        {
            WAVEFORMATEXTENSIBLE format;

            SetPcmFormat(&format, rate, Depths[d][0], Depths[d][1], mix->nChannels);
            if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
                format.dwChannelMask = ((const WAVEFORMATEXTENSIBLE *)mix)->dwChannelMask;
            if (client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &format.Format, NULL) == S_OK)
                formats.push_back(format);
        }
    }
    return formats;
}
