/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bass boost, virtual surround and loudness equalization of a render endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <mmreg.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "enhancements.h"

#define BASS_CENTER 1.068
#define BASS_CENTER_SHIFT 1.53
#define BASS_QUALITY 1.118
#define BASS_STEP_DB 2.5888
#define BASS_LEVEL_DEFAULT 1
#define BASS_LEVELS 8

/* FIXME: Windows adds up the loudness of several bands, so sounds with many overtones get a little less gain there */
#define LOUDNESS_MAX_GAIN 10.0f
#define LOUDNESS_CEILING 0.985f
#define LOUDNESS_SCALE 0.798f
#define LOUDNESS_POWER -0.81f
#define LOUDNESS_CENTER 1100.0
#define LOUDNESS_QUALITY 0.28
#define LOUDNESS_ONSET 1.12f
#define LOUDNESS_MEMORY 0.1f
#define LOUDNESS_LOUD 0.25f
#define LOUDNESS_RELEASE_DEFAULT 4
#define LOUDNESS_SILENCE 0.00001f

static const float loudness_release[] = { 4.5f, 5.3f, 1.76f, 0.171f, 0.054f, 0.0172f, 0.0051f, 0.0015f };

#define PI 3.14159265358979

#define USER_KEY L"FxProperties\\{b13412ee-07af-4c57-b08b-e327f8db085b}\\User"

static const PROPERTYKEY key_disabled = { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 5 };

void enhancements_configure(struct enhancements *enhancements, const struct enhancement_settings *settings,
                            const WAVEFORMATEXTENSIBLE *format)
{
    double center, warp, width, rest, scale;

    enhancements->settings = *settings;
    enhancements->rate = format->Format.nSamplesPerSec;
    enhancements->channels = format->Format.nChannels;
    enhancements->channel_mask = format->dwChannelMask;
    if (enhancements->channels > ENHANCEMENT_MAX_CHANNELS || settings->bass_frequency * 4 > enhancements->rate)
        enhancements->settings.bass = BASS_AS_IS;
    if (!settings->loudness || !(enhancements->loudness_gain > 0.0f))
    {
        enhancements->loudness_gain = LOUDNESS_MAX_GAIN;
        enhancements->loudness_level = 0.0f;
        ZeroMemory(enhancements->loudness_state, sizeof(enhancements->loudness_state));
    }
    enhancements->bass_stages = 0;
    if (enhancements->settings.bass == BASS_AS_IS)
    {
        ZeroMemory(enhancements->state, sizeof(enhancements->state));
        return;
    }

    center = settings->bass_frequency;
    if (enhancements->settings.bass == BASS_REMOVE)
    {
        enhancements->bass_stages = 2;
        warp = tan(PI * center / enhancements->rate);
        width = warp * sqrt(2.0);
        scale = 1.0 / (1.0 + width + warp * warp);
        enhancements->b[0] = scale;
        enhancements->b[1] = -2.0 * scale;
        enhancements->b[2] = scale;
    }
    else
    {
        enhancements->bass_stages = 1;
        center *= BASS_CENTER * (1.0 + BASS_CENTER_SHIFT * center / enhancements->rate);
        warp = tan(PI * center / enhancements->rate);
        width = warp / BASS_QUALITY;
        scale = 1.0 / (1.0 + width + warp * warp);
        rest = pow(10.0, -BASS_STEP_DB * (settings->bass_level + 1) / 20.0);
        enhancements->b[0] = (rest + width + warp * warp) * scale;
        enhancements->b[1] = 2.0 * (warp * warp - rest) * scale;
        enhancements->b[2] = (rest - width + warp * warp) * scale;
    }
    enhancements->a[0] = 2.0 * (warp * warp - 1.0) * scale;
    enhancements->a[1] = (1.0 - width + warp * warp) * scale;
}

static void filter_bass(struct enhancements *enhancements, UINT32 stage, float *samples, UINT32 frames)
{
    const double *a = enhancements->a, *b = enhancements->b;
    WORD channel, channels = enhancements->channels;
    UINT32 frame;

    for (channel = 0; channel < channels; channel++)
    {
        double first = enhancements->state[stage][channel][0], second = enhancements->state[stage][channel][1];

        for (frame = 0; frame < frames; frame++)
        {
            float *sample = &samples[(SIZE_T)frame * channels + channel];
            double input = *sample, output = b[0] * input + first;

            first = b[1] * input - a[0] * output + second;
            second = b[2] * input - a[1] * output;
            *sample = (float)output;
        }
        /* Denormals are slow */
        enhancements->state[stage][channel][0] = fabs(first) < 1e-20 ? 0.0 : first;
        enhancements->state[stage][channel][1] = fabs(second) < 1e-20 ? 0.0 : second;
    }
}

static void encode_surround(const struct enhancements *enhancements, float *samples, UINT32 frames)
{
    static const float side = 0.70710678f;
    WORD channel, channels = enhancements->channels;
    UINT32 frame;

    for (frame = 0; frame < frames; frame++, samples += channels)
    {
        float left = 0.0f, right = 0.0f;
        DWORD mask = enhancements->channel_mask, speaker;

        for (channel = 0; channel < channels; channel++)
        {
            speaker = mask & (0 - mask);
            mask &= mask - 1;
            switch (speaker)
            {
                case SPEAKER_FRONT_LEFT:
                    left += samples[channel];
                    break;
                case SPEAKER_FRONT_RIGHT:
                    right += samples[channel];
                    break;
                case SPEAKER_FRONT_CENTER:
                case SPEAKER_LOW_FREQUENCY:
                    left += side * samples[channel];
                    right += side * samples[channel];
                    break;
                case SPEAKER_BACK_LEFT:
                case SPEAKER_BACK_RIGHT:
                case SPEAKER_BACK_CENTER:
                case SPEAKER_SIDE_LEFT:
                case SPEAKER_SIDE_RIGHT:
                    left -= side * samples[channel];
                    right += side * samples[channel];
                    break;
            }
            samples[channel] = 0.0f;
        }
        samples[0] = left;
        samples[1] = right;
    }
}

static float weighted_level(struct enhancements *enhancements, const float *samples, UINT32 frames)
{
    double warp = tan(PI * LOUDNESS_CENTER / enhancements->rate), width = warp / LOUDNESS_QUALITY;
    double scale = 1.0 / (1.0 + width + warp * warp), a0 = 2.0 * (warp * warp - 1.0) * scale, a1 = (1.0 - width + warp * warp) * scale;
    WORD channel, channels = min(enhancements->channels, ENHANCEMENT_MAX_CHANNELS);
    float level = 0.0f;
    UINT32 frame;

    for (channel = 0; channel < channels; channel++)
    {
        double first = enhancements->loudness_state[channel][0], second = enhancements->loudness_state[channel][1];

        for (frame = 0; frame < frames; frame++)
        {
            double input = samples[(SIZE_T)frame * enhancements->channels + channel] * width * scale, output = input + first;

            first = second - a0 * output;
            second = -input - a1 * output;
            level = max(level, (float)fabs(output));
        }
        enhancements->loudness_state[channel][0] = fabs(first) < 1e-20 ? 0.0 : first;
        enhancements->loudness_state[channel][1] = fabs(second) < 1e-20 ? 0.0 : second;
    }
    return level;
}

static void equalize_loudness(struct enhancements *enhancements, float *samples, UINT32 frames)
{
    float gain = enhancements->loudness_gain, peak = 0.0f, level = weighted_level(enhancements, samples, frames), step;
    SIZE_T count = (SIZE_T)frames * enhancements->channels, i;
    WORD channel, channels = enhancements->channels;
    UINT32 frame;

    for (i = 0; i < count; i++)
        peak = max(peak, fabsf(samples[i]));
    if (level > enhancements->loudness_level * LOUDNESS_ONSET)
        gain = min(gain, LOUDNESS_SCALE * powf(level, LOUDNESS_POWER));
    enhancements->loudness_level = max(level, enhancements->loudness_level * expf(-(float)frames / (LOUDNESS_MEMORY * enhancements->rate)));
    step = peak > LOUDNESS_SILENCE ? loudness_release[enhancements->settings.loudness_release] / enhancements->rate : 0.0f;
    if (level > LOUDNESS_LOUD)
        step *= LOUDNESS_LOUD / level;
    if (peak * gain > LOUDNESS_CEILING)
        gain = LOUDNESS_CEILING / peak;
    for (frame = 0; frame < frames; frame++, samples += channels)
    {
        gain += (LOUDNESS_MAX_GAIN - gain) * step;
        if (peak * gain > LOUDNESS_CEILING)
            gain = LOUDNESS_CEILING / peak;
        for (channel = 0; channel < channels; channel++)
            samples[channel] *= gain;
    }
    enhancements->loudness_gain = gain;
}

void enhancements_process(struct enhancements *enhancements, float *samples, UINT32 frames)
{
    UINT32 stage;

    for (stage = 0; stage < enhancements->bass_stages; stage++)
        filter_bass(enhancements, stage, samples, frames);
    if (enhancements->settings.virtual_surround && enhancements->channels > 2)
        encode_surround(enhancements, samples, frames);
    if (enhancements->settings.loudness)
        equalize_loudness(enhancements, samples, frames);
}

/* Windows stores a PROPVARIANT: the type, a word that is always 1, and the value */
static DWORD read_user_number(HKEY key, const WCHAR *name, DWORD fallback)
{
    struct
    {
        VARTYPE type;
        WORD reserved;
        DWORD one;
        DWORD value;
    } stored;
    DWORD size = sizeof(stored);

    if (RegGetValueW(key, USER_KEY, name, RRF_RT_REG_BINARY, NULL, &stored, &size) || size != sizeof(stored))
        return fallback;
    if (stored.type == VT_BOOL)
        return LOWORD(stored.value) != 0;
    return stored.type == VT_I4 || stored.type == VT_UI4 ? stored.value : fallback;
}

static void read_settings(HKEY key, struct enhancement_settings *settings)
{
    PROPVARIANT value;
    BOOL disabled = FALSE;
    HKEY effects;

    ZeroMemory(settings, sizeof(*settings));
    if (!RegOpenKeyExW(key, L"FxProperties", 0, KEY_QUERY_VALUE, &effects))
    {
        PropVariantInit(&value);
        if (SUCCEEDED(property_read(effects, &key_disabled, &value)))
        {
            disabled = value.vt == VT_UI4 && value.ulVal;
            PropVariantClear(&value);
        }
        RegCloseKey(effects);
    }
    if (disabled)
        return;
    switch (read_user_number(key, L"{1864a4e0-efc1-45e6-a675-5786cbf3b9f0},4", 0))
    {
        case 1:
            settings->bass = BASS_REMOVE;
            break;
        case 2:
            settings->bass = BASS_BOOST;
            break;
        default:
            settings->bass = BASS_AS_IS;
            break;
    }
    settings->bass_frequency = (float)min(max(read_user_number(key, L"{61e8acb9-f04f-4f40-a65f-8f49fab3ba10},4", 80), 50), 600);
    settings->bass_level = read_user_number(key, L"{ae7f0b2a-96fc-493a-9247-a019f1f701e1},3", BASS_LEVEL_DEFAULT);
    if (settings->bass_level >= BASS_LEVELS)
        settings->bass_level = BASS_LEVEL_DEFAULT;
    settings->virtual_surround = read_user_number(key, L"{1b5c2483-0839-4523-ba87-95f89d27bd8c},3", 0) != 0;
    settings->loudness = read_user_number(key, L"{fc52a749-4be9-4510-896e-966ba6525980},3", 0) != 0;
    settings->loudness_release = read_user_number(key, L"{9c00eeed-edce-4cd8-ae08-cb05e8ef57a0},3", LOUDNESS_RELEASE_DEFAULT);
    if (settings->loudness_release >= ARRAYSIZE(loudness_release))
        settings->loudness_release = LOUDNESS_RELEASE_DEFAULT;
}

static void load_settings(struct enhancements *enhancements, const WAVEFORMATEXTENSIBLE *format)
{
    struct enhancement_settings settings;

    /* First the notification, so that a change during the read is not lost */
    RegNotifyChangeKeyValue(enhancements->key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, enhancements->changed, TRUE);
    read_settings(enhancements->key, &settings);
    enhancements_configure(enhancements, &settings, format);
}

void enhancements_open(struct enhancements *enhancements, const GUID *endpoint, const WAVEFORMATEXTENSIBLE *format)
{
    struct endpoint render = { *endpoint, eRender };

    ZeroMemory(enhancements, sizeof(*enhancements));
    if (FAILED(endpoint_open_key(&render, NULL, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS | KEY_NOTIFY, &enhancements->key)))
    {
        enhancements->key = NULL;
        return;
    }
    if (!(enhancements->changed = CreateEventW(NULL, FALSE, FALSE, NULL)))
    {
        RegCloseKey(enhancements->key);
        enhancements->key = NULL;
        return;
    }
    load_settings(enhancements, format);
}

void enhancements_update(struct enhancements *enhancements, const WAVEFORMATEXTENSIBLE *format)
{
    if (enhancements->key && WaitForSingleObject(enhancements->changed, 0) == WAIT_OBJECT_0)
        load_settings(enhancements, format);
}

void enhancements_close(struct enhancements *enhancements)
{
    if (enhancements->key)
        RegCloseKey(enhancements->key);
    if (enhancements->changed)
        CloseHandle(enhancements->changed);
    ZeroMemory(enhancements, sizeof(*enhancements));
}
