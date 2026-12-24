/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the channels of a stream spread over the channels of the endpoint, and spatial sound for headphones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

void channel_mix_gains(WORD inputs, DWORD input_mask, WORD outputs, DWORD output_mask, float *gains);

#define HEADPHONE_DELAY 256 /* frames of history, a power of two above the longest way around the head at 192 kHz */

struct headphone_ear
{
    float b0, b1, a1;
    float input, output;
    UINT32 delay;
};

struct headphone_voice
{
    UINT32 rate;
    UINT32 position;
    float history[HEADPHONE_DELAY];
    struct headphone_ear ears[2];
    struct headphone_ear next[2];
    BOOL moved;
};

void headphone_start(struct headphone_voice *voice, UINT32 rate, float x, float y, float z);
void headphone_move(struct headphone_voice *voice, float x, float y, float z);
void headphone_play(struct headphone_voice *voice, const float *input, UINT32 stride, UINT32 frames, float volume, float *output);

#define HEADPHONE_LFE_GAIN 0.5f
BOOL headphone_speaker_position(DWORD speaker, float *x, float *y, float *z);

BOOL headphone_sound_enabled(const GUID *endpoint);

struct channel_route
{
    WORD inputs, outputs;
    float *input;
    float *gains;
    struct headphone_voice *voices;
    UINT32 bass;
};

struct channel_route *channel_route_create(const WAVEFORMATEXTENSIBLE *input, const WAVEFORMATEXTENSIBLE *output, BOOL headphones);
void channel_route_free(struct channel_route *route);
void channel_route_run(struct channel_route *route, float *output);
