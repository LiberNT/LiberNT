/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bass boost and loudness equalization change the mix as measured on Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/enhancements.c"
#include <hostcheck.h>

#define RATE 48000
#define CHUNK 480

static struct enhancements state;
static float mix[CHUNK * 8];

static void configure(const struct enhancement_settings *settings, WORD channels, DWORD mask)
{
    WAVEFORMATEXTENSIBLE format;

    ZeroMemory(&format, sizeof(format));
    format.Format.nChannels = channels;
    format.Format.nSamplesPerSec = RATE;
    format.dwChannelMask = mask;
    ZeroMemory(&state, sizeof(state));
    enhancements_configure(&state, settings, &format);
}

static float run(double frequency, float level, unsigned int chunks)
{
    static unsigned long position;
    unsigned int chunk, i;
    float peak = 0.0f;

    for (chunk = 0; chunk < chunks; ++chunk)
    {
        peak = chunk + 10 < chunks ? 0.0f : peak;
        for (i = 0; i < CHUNK; ++i, ++position)
            mix[2 * i] = mix[2 * i + 1] = level * (float)sin(2 * 3.14159265358979 * frequency * position / RATE);
        enhancements_process(&state, mix, CHUNK);
        for (i = 0; i < CHUNK * 2; ++i)
            peak = max(peak, fabsf(mix[i]));
    }
    return peak / level;
}

static float run_steady(double frequency)
{
    unsigned int chunk, i, position = 0;
    double sum = 0.0;

    for (chunk = 0; chunk < 100; ++chunk)
    {
        for (i = 0; i < CHUNK; ++i, ++position)
            mix[2 * i] = mix[2 * i + 1] = 0.1f * (float)sin(2 * 3.14159265358979 * frequency * position / RATE);
        enhancements_process(&state, mix, CHUNK);
        for (i = 0; chunk >= 90 && i < CHUNK; ++i)
            sum += mix[2 * i] * mix[2 * i + 1];
    }
    return (float)(sqrt(2.0 * sum / (10 * CHUNK)) / 0.1);
}

static void test_bass(void)
{
    static const float frequencies[] = { 20, 40, 60, 80, 100, 160, 250, 400, 600, 1000, 3000, 10000 };
    static const struct { int bass; float frequency; UINT32 level; float gains[12]; } windows[] =
    {
        { BASS_BOOST, 80, 0, { 1.0142f, 1.0564f, 1.1055f, 1.0725f, 0.9441f, 0.7693f, 0.7449f, 0.7422f, 0.7421f, 0.7422f, 0.7422f, 0.7423f } },
        { BASS_BOOST, 80, 1, { 1.0257f, 1.0997f, 1.1921f, 1.1644f, 0.9709f, 0.6363f, 0.5682f, 0.5550f, 0.5524f, 0.5514f, 0.5510f, 0.5510f } },
        { BASS_BOOST, 80, 2, { 1.0333f, 1.1312f, 1.2586f, 1.2477f, 1.0254f, 0.5749f, 0.4526f, 0.4218f, 0.4140f, 0.4106f, 0.4091f, 0.4090f } },
        { BASS_BOOST, 80, 3, { 1.0381f, 1.1537f, 1.3087f, 1.3169f, 1.0833f, 0.5575f, 0.3837f, 0.3299f, 0.3144f, 0.3073f, 0.3039f, 0.3036f } },
        { BASS_BOOST, 80, 4, { 1.0423f, 1.1713f, 1.3472f, 1.3710f, 1.1328f, 0.5615f, 0.3477f, 0.2697f, 0.2444f, 0.2320f, 0.2260f, 0.2254f } },
        { BASS_BOOST, 80, 5, { 1.0457f, 1.1846f, 1.3764f, 1.4137f, 1.1745f, 0.5741f, 0.3322f, 0.2329f, 0.1969f, 0.1781f, 0.1684f, 0.1673f } },
        { BASS_BOOST, 80, 7, { 1.0503f, 1.2021f, 1.4149f, 1.4699f, 1.2311f, 0.6010f, 0.3289f, 0.2024f, 0.1482f, 0.1147f, 0.0948f, 0.0923f } },
        { BASS_REMOVE, 80, 1, { 0.0039f, 0.0588f, 0.2403f, 0.5000f, 0.7095f, 0.9413f, 0.9897f, 0.9984f, 0.9997f, 1.0000f, 1.0000f, 1.0000f } },
        { BASS_BOOST, 50, 1, { 1.0637f, 1.2015f, 1.0127f, 0.7451f, 0.6362f, 0.5669f, 0.5550f, 0.5522f, 0.5514f, 0.5511f, 0.5510f, 0.5510f } },
        { BASS_BOOST, 100, 1, { 1.0154f, 1.0632f, 1.1379f, 1.2010f, 1.1640f, 0.7461f, 0.5886f, 0.5589f, 0.5535f, 0.5517f, 0.5510f, 0.5510f } },
        { BASS_BOOST, 200, 1, { 1.0039f, 1.0157f, 1.0354f, 1.0631f, 1.0980f, 1.2009f, 0.9747f, 0.6377f, 0.5710f, 0.5551f, 0.5513f, 0.5510f } },
        { BASS_BOOST, 400, 1, { 1.0009f, 1.0038f, 1.0087f, 1.0154f, 1.0242f, 1.0623f, 1.1457f, 1.1690f, 0.8027f, 0.5898f, 0.5524f, 0.5510f } },
        { BASS_BOOST, 600, 1, { 1.0004f, 1.0017f, 1.0038f, 1.0068f, 1.0106f, 1.0272f, 1.0667f, 1.1600f, 1.1720f, 0.7291f, 0.5552f, 0.5511f } },
        { BASS_BOOST, 200, 3, { 1.0060f, 1.0242f, 1.0549f, 1.0981f, 1.1529f, 1.3296f, 1.0879f, 0.5599f, 0.3931f, 0.3301f, 0.3061f, 0.3037f } },
        { BASS_BOOST, 600, 5, { 1.0008f, 1.0031f, 1.0070f, 1.0125f, 1.0196f, 1.0505f, 1.1242f, 1.3062f, 1.4206f, 0.7795f, 0.2336f, 0.1719f } },
    };
    struct enhancement_settings settings = { BASS_AS_IS };
    unsigned int i, j;

    for (i = 0; i < sizeof(windows) / sizeof(windows[0]); ++i)
    {
        settings.bass = windows[i].bass;
        settings.bass_frequency = windows[i].frequency;
        settings.bass_level = windows[i].level;
        for (j = 0; j < sizeof(frequencies) / sizeof(frequencies[0]); ++j)
        {
            configure(&settings, 2, 3);
            HOST_CHECK(fabsf(run_steady(frequencies[j]) - windows[i].gains[j]) < 0.0015f);
        }
    }
}

static void test_loudness(void)
{
    static const struct { double frequency; float level, first; } windows[] =
    {
        { 1000, 0.5f, 0.667f }, { 1000, 0.2f, 0.5585f }, { 1000, 0.1f, 0.489f }, { 1000, 0.06f, 0.4427f }, { 1000, 0.03f, 0.2994f },
        { 300, 0.2f, 0.743f }, { 3000, 0.2f, 0.656f }, { 100, 0.2f, 0.981f }, { 10000, 0.2f, 0.985f },
    };
    static const float released[] = { 8.54f, 8.78f, 5.88f, 2.04f };
    struct enhancement_settings settings = { BASS_AS_IS, 80.0f, 1, FALSE, TRUE, 3 };
    unsigned int i;
    float gain;

    for (i = 0; i < sizeof(windows) / sizeof(windows[0]); ++i)
    {
        configure(&settings, 2, 3);
        gain = run(windows[i].frequency, windows[i].level, 1) * windows[i].level;
        HOST_CHECK(gain > windows[i].first * 0.93f && gain < windows[i].first * 1.07f && gain <= 0.9851f);
        gain = run(windows[i].frequency, windows[i].level, 2500) * windows[i].level;
        HOST_CHECK(fabsf(gain - min(0.985f, windows[i].level * 10.0f)) < 0.05f);
    }
    configure(&settings, 2, 3);
    HOST_CHECK(fabsf(run(1000, 0.5f, 45) * 0.5f - 0.8236f) < 0.03f);
    for (i = 0; i < sizeof(released) / sizeof(released[0]); ++i)
    {
        settings.loudness_release = i;
        configure(&settings, 2, 3);
        run(1000, 0.5f, 20);
        gain = run(1000, 0.005f, 40);
        HOST_CHECK(gain > released[i] * 0.88f && gain < released[i] * 1.12f);
        gain = state.loudness_gain;
        enhancements_process(&state, memset(mix, 0, sizeof(mix)), CHUNK);
        HOST_CHECK(state.loudness_gain == gain);
    }
}

static void test_surround(void)
{
    struct enhancement_settings settings = { BASS_AS_IS, 80.0f, 1, TRUE };
    unsigned int i;

    configure(&settings, 2, 3);
    HOST_CHECK(fabsf(run(1000, 0.1f, 10) - 1.0f) < 0.0001f);
    configure(&settings, 6, 0x3f);
    ZeroMemory(mix, sizeof(mix));
    mix[2] = 0.5f; /* center */
    mix[6 + 4] = 0.5f; /* back left */
    mix[12] = 0.5f; /* left */
    enhancements_process(&state, mix, 3);
    HOST_CHECK(fabsf(mix[0] - 0.35355f) < 0.0001f && mix[0] == mix[1]);
    HOST_CHECK(fabsf(mix[6] + 0.35355f) < 0.0001f && mix[6] == -mix[7]);
    HOST_CHECK(mix[12] == 0.5f && mix[13] == 0.0f);
    for (i = 2; i < 6; ++i)
        HOST_CHECK(mix[i] == 0.0f && mix[6 + i] == 0.0f);
}

int main(void)
{
    struct enhancement_settings settings = { BASS_AS_IS };

    configure(&settings, 2, 3);
    HOST_CHECK(fabsf(run(1000, 0.1f, 10) - 1.0f) < 0.0001f);
    test_bass();
    test_loudness();
    test_surround();
    return HOST_CHECK_DONE();
}
