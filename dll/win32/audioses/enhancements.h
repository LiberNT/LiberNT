/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The enhancements that the Sound control panel offers for a render endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define ENHANCEMENT_MAX_CHANNELS 16

struct enhancement_settings
{
    enum { BASS_AS_IS, BASS_REMOVE, BASS_BOOST } bass;
    float bass_frequency; /* Hz */
    UINT32 bass_level; /* 0 for 3 dB to 7 for 24 dB */
    BOOL virtual_surround;
    BOOL loudness;
    UINT32 loudness_release; /* 0 short to 7 long */
};

struct enhancements
{
    struct enhancement_settings settings;
    HKEY key;
    HANDLE changed;
    UINT32 rate;
    WORD channels;
    DWORD channel_mask;
    UINT32 bass_stages;
    double b[3], a[2];
    double state[2][ENHANCEMENT_MAX_CHANNELS][2];
    float loudness_gain;
    float loudness_level;
    double loudness_state[ENHANCEMENT_MAX_CHANNELS][2];
};

void enhancements_configure(struct enhancements *enhancements, const struct enhancement_settings *settings,
                            const WAVEFORMATEXTENSIBLE *format);
void enhancements_process(struct enhancements *enhancements, float *samples, UINT32 frames);

void enhancements_open(struct enhancements *enhancements, const GUID *endpoint, const WAVEFORMATEXTENSIBLE *format);
void enhancements_update(struct enhancements *enhancements, const WAVEFORMATEXTENSIBLE *format);
void enhancements_close(struct enhancements *enhancements);
