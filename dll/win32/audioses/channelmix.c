/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the channels of a stream spread over the channels of the endpoint, and spatial sound for headphones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <propsys.h>

#include "endpoint.h"
#include "channelmix.h"

#define STEREO (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT)
#define CENTER_GAIN 0.70710678f

/* The parts of a speaker in the two channels of a stereo endpoint, measured on Windows 11: a pan of constant power */
static const struct
{
    DWORD speaker;
    float left, right;
} stereo_parts[] =
{
    { SPEAKER_FRONT_LEFT, 1.0f, 0.0f },
    { SPEAKER_FRONT_RIGHT, 0.0f, 1.0f },
    { SPEAKER_FRONT_CENTER, CENTER_GAIN, CENTER_GAIN },
    { SPEAKER_BACK_LEFT, 0.8526f, 0.5225f },
    { SPEAKER_BACK_RIGHT, 0.5225f, 0.8526f },
    { SPEAKER_FRONT_LEFT_OF_CENTER, 0.9252f, 0.3795f },
    { SPEAKER_FRONT_RIGHT_OF_CENTER, 0.3795f, 0.9252f },
    { SPEAKER_BACK_CENTER, CENTER_GAIN, CENTER_GAIN },
    { SPEAKER_SIDE_LEFT, 0.9140f, 0.4058f },
    { SPEAKER_SIDE_RIGHT, 0.4058f, 0.9140f },
};

static void mix_to_stereo(WORD inputs, DWORD mask, float *gains)
{
    float sum = 0.0f, bass = 0.0f;
    DWORD speaker;
    UINT32 channel;
    UINT i;

    if ((mask & SPEAKER_LOW_FREQUENCY) && (mask & ~(STEREO | SPEAKER_LOW_FREQUENCY)))
        bass = 1.0f / (2 * inputs - 1);
    for (speaker = 1, channel = 0; speaker && channel < inputs; speaker <<= 1)
    {
        if (!(mask & speaker))
            continue;
        for (i = 0; i < ARRAYSIZE(stereo_parts); i++)
        {
            if (stereo_parts[i].speaker != speaker)
                continue;
            gains[channel] = stereo_parts[i].left;
            gains[inputs + channel] = stereo_parts[i].right;
            sum += stereo_parts[i].left;
        }
        channel++;
    }
    if (sum == 0.0f)
        return;
    for (channel = 0; channel < 2u * inputs; channel++)
        gains[channel] *= (1.0f - bass) / sum;
    for (speaker = 1, channel = 0; speaker && channel < inputs; speaker <<= 1)
    {
        if (!(mask & speaker))
            continue;
        if (speaker == SPEAKER_LOW_FREQUENCY)
            gains[channel] = gains[inputs + channel] = bass;
        channel++;
    }
}

void channel_mix_gains(WORD inputs, DWORD input_mask, WORD outputs, DWORD output_mask, float *gains)
{
    UINT32 channel;

    assert(inputs && outputs);
    ZeroMemory(gains, (SIZE_T)inputs * outputs * sizeof(*gains));
    if (inputs > 2 && outputs == 2 && input_mask && (!output_mask || output_mask == STEREO))
        mix_to_stereo(inputs, input_mask, gains);
    else if (inputs == 1)
    {
        for (channel = 0; channel < min(outputs, 2); channel++)
            gains[channel] = 1.0f;
    }
    /* TODO: more than two channels on an endpoint with one */
    else if (outputs == 1)
        gains[0] = gains[1] = 0.5f;
    /* TODO: speaker masks that differ from the one of an endpoint with more than two channels */
    else
    {
        for (channel = 0; channel < min(inputs, outputs); channel++)
            gains[channel * inputs + channel] = 1.0f;
    }
}

/* The levels follow measurements of Windows Sonic for Headphones */
#define HEAD_RADIUS 0.0875f
#define SOUND_SPEED 343.0f
#define SHADOW_FREQUENCY 700.0f
#define CENTER_LEVEL 0.4715f
#define PI 3.14159265f

static float ear_level(float toward, float front, float up)
{
    return expf(-0.980f + 1.115f * toward + 0.082f * toward * toward + 0.165f * front + 0.309f * front * front +
                0.038f * up + 0.073f * toward * front - 0.202f * toward * toward * toward);
}

static void aim(struct headphone_ear ears[2], UINT32 rate, float x, float y, float z)
{
    float distance = sqrtf(x * x + y * y + z * z), inside, warp, corner, low, level, high, angle, way[2];
    UINT i;

    /* An object that is nowhere sits in the head */
    if (!(distance <= 1.0e18f))
        x = y = z = distance = 0.0f;
    inside = max(1.0f - distance, 0.0f);
    if (distance > 0.0f)
    {
        x /= distance;
        y /= distance;
        z /= distance;
    }
    warp = rate / (PI * SHADOW_FREQUENCY);
    corner = 1.0f / (1.0f + warp);
    for (i = 0; i < 2; i++)
    {
        const float toward = i ? x : -x;

        level = inside * CENTER_LEVEL + (1.0f - inside) * ear_level(toward, -z, y);
        low = inside * CENTER_LEVEL + (1.0f - inside) * (0.78f + 0.06f * toward);
        high = sqrtf(max((level * level - corner * low * low) / (1.0f - corner), 0.0f));
        ears[i].b0 = (low + high * warp) * corner;
        ears[i].b1 = (low - high * warp) * corner;
        ears[i].a1 = (1.0f - warp) * corner;
        angle = acosf(min(max(toward, -1.0f), 1.0f));
        way[i] = (1.0f - inside) * (angle < PI / 2 ? -cosf(angle) : angle - PI / 2);
    }
    for (i = 0; i < 2; i++)
    {
        ears[i].delay = (UINT32)((way[i] - min(way[0], way[1])) * HEAD_RADIUS / SOUND_SPEED * rate + 0.5f);
        ears[i].delay = min(ears[i].delay, HEADPHONE_DELAY - 1);
    }
}

void headphone_start(struct headphone_voice *voice, UINT32 rate, float x, float y, float z)
{
    assert(rate);
    ZeroMemory(voice, sizeof(*voice));
    voice->rate = rate;
    aim(voice->ears, rate, x, y, z);
}

void headphone_move(struct headphone_voice *voice, float x, float y, float z)
{
    UINT i;

    aim(voice->next, voice->rate, x, y, z);
    voice->moved = FALSE;
    for (i = 0; i < 2; i++)
    {
        voice->next[i].input = voice->ears[i].input;
        voice->next[i].output = voice->ears[i].output;
        if (voice->next[i].b0 != voice->ears[i].b0 || voice->next[i].b1 != voice->ears[i].b1 || voice->next[i].delay != voice->ears[i].delay)
            voice->moved = TRUE;
    }
}

static float hear(struct headphone_ear *ear, const struct headphone_voice *voice)
{
    const float input = voice->history[(voice->position - ear->delay) & (HEADPHONE_DELAY - 1)];
    float output = ear->b0 * input + ear->b1 * ear->input - ear->a1 * ear->output;

    if (fabsf(output) < 1.0e-15f)
        output = 0.0f;
    ear->input = input;
    ear->output = output;
    return output;
}

void headphone_play(struct headphone_voice *voice, const float *input, UINT32 stride, UINT32 frames, float volume, float *output)
{
    UINT32 frame;
    float sample, share;
    UINT i;

    assert(voice->rate);
    for (frame = 0; frame < frames; frame++)
    {
        sample = input[(SIZE_T)frame * stride] * volume;
        voice->position = (voice->position + 1) & (HEADPHONE_DELAY - 1);
        voice->history[voice->position] = fabsf(sample) <= 1.0e6f ? sample : 0.0f;
        for (i = 0; i < 2; i++)
        {
            sample = hear(&voice->ears[i], voice);
            if (voice->moved)
            {
                share = (float)(frame + 1) / frames;
                sample += (hear(&voice->next[i], voice) - sample) * share;
            }
            output[2 * (SIZE_T)frame + i] += sample;
        }
    }
    if (voice->moved && frames)
    {
        CopyMemory(voice->ears, voice->next, sizeof(voice->ears));
        voice->moved = FALSE;
    }
}

BOOL headphone_speaker_position(DWORD speaker, float *x, float *y, float *z)
{
    /* As ISpatialAudioClient::GetStaticObjectPosition of Windows 11 with Windows Sonic */
    static const struct
    {
        DWORD speaker;
        float x, y, z;
    } places[] =
    {
        { SPEAKER_FRONT_LEFT, -1.44338f, 0.0f, -2.5f },
        { SPEAKER_FRONT_RIGHT, 1.44338f, 0.0f, -2.5f },
        { SPEAKER_FRONT_CENTER, 0.0f, 0.0f, -2.5f },
        { SPEAKER_SIDE_LEFT, -1.82875f, 0.0f, 0.0f },
        { SPEAKER_SIDE_RIGHT, 1.82875f, 0.0f, 0.0f },
        { SPEAKER_BACK_LEFT, -1.524f, 0.0f, 1.524f },
        { SPEAKER_BACK_RIGHT, 1.524f, 0.0f, 1.524f },
        { SPEAKER_BACK_CENTER, 0.0f, 0.0f, 1.524f },
        { SPEAKER_TOP_FRONT_LEFT, -1.02498f, 1.2384f, -0.69501f },
        { SPEAKER_TOP_FRONT_RIGHT, 1.02498f, 1.2384f, -0.69501f },
        { SPEAKER_TOP_BACK_LEFT, -1.02498f, 1.2384f, 0.69501f },
        { SPEAKER_TOP_BACK_RIGHT, 1.02498f, 1.2384f, 0.69501f },
    };
    UINT i;

    *x = *y = *z = 0.0f;
    if (speaker == SPEAKER_LOW_FREQUENCY)
        return FALSE;
    for (i = 0; i < ARRAYSIZE(places); i++)
    {
        if (places[i].speaker != speaker)
            continue;
        *x = places[i].x;
        *y = places[i].y;
        *z = places[i].z;
        break;
    }
    return TRUE;
}

struct channel_route *channel_route_create(const WAVEFORMATEXTENSIBLE *input, const WAVEFORMATEXTENSIBLE *output, BOOL headphones)
{
    const WORD inputs = input->Format.nChannels, outputs = output->Format.nChannels;
    const DWORD mask = input->Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE ? input->dwChannelMask : 0;
    struct channel_route *route;
    DWORD speaker;
    WORD channel;
    float x, y, z;

    if (!(route = calloc(1, sizeof(*route) + ((SIZE_T)inputs + (SIZE_T)inputs * outputs) * sizeof(float))))
        return NULL;
    route->inputs = inputs;
    route->outputs = outputs;
    route->input = (float *)(route + 1);
    route->gains = route->input + inputs;
    channel_mix_gains(inputs, mask, outputs, output->dwChannelMask, route->gains);
    if (!headphones || !mask || inputs <= 2 || inputs > 32 || outputs != 2)
        return route;
    if (!(route->voices = calloc(inputs, sizeof(*route->voices))))
    {
        free(route);
        return NULL;
    }
    for (speaker = 1, channel = 0; speaker && channel < inputs; speaker <<= 1)
    {
        if (!(mask & speaker))
            continue;
        if (!headphone_speaker_position(speaker, &x, &y, &z))
            route->bass |= 1u << channel;
        headphone_start(&route->voices[channel++], output->Format.nSamplesPerSec, x, y, z);
    }
    /* Channels without a speaker sound from inside the head */
    while (channel < inputs)
        headphone_start(&route->voices[channel++], output->Format.nSamplesPerSec, 0.0f, 0.0f, 0.0f);
    return route;
}

void channel_route_free(struct channel_route *route)
{
    if (!route)
        return;
    free(route->voices);
    free(route);
}

void channel_route_run(struct channel_route *route, float *output)
{
    const float *gains = route->gains;
    WORD in, out;

    for (out = 0; out < route->outputs; out++)
        output[out] = 0.0f;
    if (route->voices)
    {
        for (in = 0; in < route->inputs; in++)
        {
            if (route->bass & (1u << in))
            {
                output[0] += route->input[in] * HEADPHONE_LFE_GAIN;
                output[1] += route->input[in] * HEADPHONE_LFE_GAIN;
            }
            else
                headphone_play(&route->voices[in], &route->input[in], 1, 1, 1.0f, output);
        }
        return;
    }
    for (out = 0; out < route->outputs; out++)
    {
        for (in = 0; in < route->inputs; in++)
            output[out] += route->input[in] * *gains++;
    }
}

BOOL headphone_sound_enabled(const GUID *guid)
{
    static const PROPERTYKEY key_format = { { 0x8a845654, 0xd6c3, 0x4cd7, { 0xb4, 0xeb, 0x24, 0x3d, 0x4b, 0xd9, 0x90, 0x32 } }, 2 };
    static const GUID headphones = { 0xb53d940c, 0xb846, 0x4831, { 0x9f, 0x76, 0xd1, 0x02, 0xb9, 0xb7, 0x25, 0xa0 } };
    struct endpoint endpoint = { *guid, eRender };
    PROPVARIANT value;
    BOOL enabled = FALSE;
    HKEY key;

    if (FAILED(endpoint_open_key(&endpoint, L"Properties", KEY_QUERY_VALUE, &key)))
        return FALSE;
    PropVariantInit(&value);
    if (SUCCEEDED(property_read(key, &key_format, &value)))
    {
        /* Eight bytes of zero stand before the format */
        enabled = value.vt == VT_BLOB && value.blob.cbSize == 8 + sizeof(GUID) &&
                  !memcmp(value.blob.pBlobData + 8, &headphones, sizeof(headphones));
        PropVariantClear(&value);
    }
    RegCloseKey(key);
    return enabled;
}
