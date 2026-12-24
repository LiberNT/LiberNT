/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Streams with many channels reach two as measured on Windows 11, with and without spatial sound
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/channelmix.c"
#include <hostcheck.h>

#define RATE 48000
#define FRAMES 48000

HRESULT endpoint_open_key(const struct endpoint *endpoint, const WCHAR *subkey, REGSAM access, HKEY *key)
{
    return E_FAIL;
}

HRESULT property_read(HKEY key, const PROPERTYKEY *property, PROPVARIANT *value)
{
    return E_FAIL;
}

static WAVEFORMATEXTENSIBLE make_format(WORD channels, DWORD mask)
{
    WAVEFORMATEXTENSIBLE format;

    ZeroMemory(&format, sizeof(format));
    format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format.Format.nChannels = channels;
    format.Format.nSamplesPerSec = RATE;
    format.dwChannelMask = mask;
    return format;
}

/* What a stream with one loud channel leaves in a loopback recording of Windows 11 */
static void test_downmix(void)
{
    static const struct
    {
        WORD channels;
        DWORD mask;
        float gains[12][2];
    } layouts[] =
    {
        { 1, 0x4, { { 1.0f, 1.0f } } },
        { 2, 0x3, { { 1.0f, 0.0f }, { 0.0f, 1.0f } } },
        { 3, 0x7, { { 0.5860f, 0.0f }, { 0.0f, 0.5860f }, { 0.4140f, 0.4140f } } },
        { 3, 0xb, { { 1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f } } },
        { 4, 0x33, { { 0.4210f, 0.0f }, { 0.0f, 0.4210f }, { 0.3590f, 0.2200f }, { 0.2200f, 0.3590f } } },
        { 4, 0x603, { { 0.4310f, 0.0f }, { 0.0f, 0.4310f }, { 0.3940f, 0.1750f }, { 0.1750f, 0.3940f } } },
        { 4, 0x107, { { 0.4140f, 0.0f }, { 0.0f, 0.4140f }, { 0.2930f, 0.2930f }, { 0.2930f, 0.2930f } } },
        { 5, 0x37, { { 0.3240f, 0.0f }, { 0.0f, 0.3240f }, { 0.2290f, 0.2290f }, { 0.2770f, 0.1700f }, { 0.1700f, 0.2770f } } },
        { 6, 0x3f, { { 0.2945f, 0.0f }, { 0.0f, 0.2945f }, { 0.2082f, 0.2082f }, { 0.0909f, 0.0909f }, { 0.2518f, 0.1545f }, { 0.1545f, 0.2518f } } },
        { 6, 0x60f, { { 0.3000f, 0.0f }, { 0.0f, 0.3000f }, { 0.2127f, 0.2127f }, { 0.0909f, 0.0909f }, { 0.2745f, 0.1218f }, { 0.1218f, 0.2745f } } },
        { 6, 0, { { 1.0f, 0.0f }, { 0.0f, 1.0f } } },
        { 7, 0x13f, { { 0.2437f, 0.0f }, { 0.0f, 0.2437f }, { 0.1726f, 0.1726f }, { 0.0769f, 0.0769f }, { 0.2077f, 0.1274f },
                      { 0.1274f, 0.2077f }, { 0.1726f, 0.1726f } } },
        { 8, 0x63f, { { 0.2119f, 0.0f }, { 0.0f, 0.2119f }, { 0.1503f, 0.1503f }, { 0.0667f, 0.0667f }, { 0.1811f, 0.1111f },
                      { 0.1111f, 0.1811f }, { 0.1941f, 0.0859f }, { 0.0859f, 0.1941f } } },
        { 8, 0xff, { { 0.2128f, 0.0f }, { 0.0f, 0.2128f }, { 0.1503f, 0.1503f }, { 0.0667f, 0.0667f }, { 0.1811f, 0.1111f },
                     { 0.1111f, 0.1811f }, { 0.1969f, 0.0812f }, { 0.0812f, 0.1969f } } },
        { 12, 0x2d63f, { { 0.2171f, 0.0f }, { 0.0f, 0.2171f }, { 0.1540f, 0.1540f }, { 0.0435f, 0.0435f }, { 0.1856f, 0.1138f },
                         { 0.1138f, 0.1856f }, { 0.1990f, 0.0880f }, { 0.0880f, 0.1990f } } },
    };
    const WAVEFORMATEXTENSIBLE stereo = make_format(2, 0x3);
    UINT i, channel, ear;

    for (i = 0; i < ARRAYSIZE(layouts); i++)
    {
        const WAVEFORMATEXTENSIBLE format = make_format(layouts[i].channels, layouts[i].mask);
        struct channel_route *route = channel_route_create(&format, &stereo, FALSE);
        float output[2];

        HOST_CHECK(route && !route->voices);
        for (channel = 0; channel < layouts[i].channels; channel++)
        {
            ZeroMemory(route->input, layouts[i].channels * sizeof(float));
            route->input[channel] = 1.0f;
            channel_route_run(route, output);
            for (ear = 0; ear < 2; ear++)
            {
                if (fabsf(output[ear] - layouts[i].gains[channel][ear]) > 0.0015f)
                    printf("mask %#x channel %u ear %u: %.4f, Windows %.4f\n", layouts[i].mask, channel, ear, output[ear], layouts[i].gains[channel][ear]);
                HOST_CHECK(fabsf(output[ear] - layouts[i].gains[channel][ear]) <= 0.0015f);
            }
        }
        for (channel = 0; channel < layouts[i].channels; channel++)
            route->input[channel] = 1.0f;
        channel_route_run(route, output);
        HOST_CHECK(output[0] <= 1.0001f && output[1] <= 1.0001f);
        channel_route_free(route);
    }
}

static void test_many_channels(void)
{
    const WAVEFORMATEXTENSIBLE many = make_format(65535, 0x7), stereo = make_format(2, 0x3);
    struct channel_route *route = channel_route_create(&many, &stereo, TRUE);
    float output[2];

    HOST_CHECK(route && !route->voices);
    route->input[0] = 1.0f;
    channel_route_run(route, output);
    HOST_CHECK(output[0] > 0.5f && output[0] < 0.6f && output[1] == 0.0f);
    ZeroMemory(route->input, 65535 * sizeof(float));
    route->input[65534] = 1.0f;
    channel_route_run(route, output);
    HOST_CHECK(output[0] == 0.0f && output[1] == 0.0f);
    channel_route_free(route);
}

static float noise(void)
{
    static UINT32 seed = 1;

    seed = seed * 1103515245 + 12345;
    return ((seed >> 16 & 0x7fff) / 16384.0f - 1.0f) * 0.2f;
}

static float input[FRAMES], output[2 * FRAMES];

static void measure(struct headphone_voice *voice, double levels[2])
{
    double energy = 0.0;
    UINT i;

    ZeroMemory(output, sizeof(output));
    for (i = 0; i < FRAMES; i++)
        input[i] = noise();
    headphone_play(voice, input, 1, FRAMES, 1.0f, output);
    levels[0] = levels[1] = 0.0;
    for (i = 1000; i < FRAMES; i++)
    {
        energy += input[i] * input[i];
        levels[0] += output[2 * i] * output[2 * i];
        levels[1] += output[2 * i + 1] * output[2 * i + 1];
    }
    levels[0] = sqrt(levels[0] / energy);
    levels[1] = sqrt(levels[1] / energy);
}

/* White noise from Windows Sonic for Headphones; the source has the level 0.1156 */
static void test_directions(void)
{
    static const struct
    {
        float x, y, z, left, right;
    } places[] =
    {
        { -1.0f, 0.0f, 0.0f, 0.1125f, 0.0190f }, { -100.0f, 0.0f, 0.0f, 0.1125f, 0.0189f }, { -0.5f, 0.0f, 0.0f, 0.0793f, 0.0361f },
        { 0.0f, 0.0f, 0.0f, 0.0545f, 0.0547f }, { 0.0f, 0.0f, -1.0f, 0.0818f, 0.0742f }, { 0.0f, 0.0f, 1.0f, 0.0457f, 0.0464f },
        { 0.0f, 1.0f, 0.0f, 0.0483f, 0.0461f }, { 0.0f, -1.0f, 0.0f, 0.0371f, 0.0400f }, { -0.5f, 0.0f, -0.866f, 0.1087f, 0.0362f },
        { -0.866f, 0.0f, -0.5f, 0.1221f, 0.0214f }, { -0.5f, 0.0f, 0.866f, 0.0730f, 0.0304f }, { 1.82875f, 0.0f, 0.0f, 0.0190f, 0.1204f },
        { -1.44338f, 0.0f, -2.5f, 0.1089f, 0.0361f }, { -1.524f, 0.0f, 1.524f, 0.0940f, 0.0246f },
    };
    static struct headphone_voice voice;
    double levels[2], error;
    UINT i, ear;

    for (i = 0; i < ARRAYSIZE(places); i++)
    {
        headphone_start(&voice, RATE, places[i].x, places[i].y, places[i].z);
        measure(&voice, levels);
        for (ear = 0; ear < 2; ear++)
        {
            error = 20.0 * log10(levels[ear] * 0.1156 / (ear ? places[i].right : places[i].left));
            if (fabs(error) > 2.0)
                printf("(%g %g %g) ear %u: off by %.2f dB\n", places[i].x, places[i].y, places[i].z, ear, error);
            HOST_CHECK(fabs(error) <= 2.0);
        }
    }
}

static void test_delay(void)
{
    static const UINT32 rates[] = { 44100, 48000, 96000, 192000 };
    static struct headphone_voice voice;
    UINT i, ear, frame, first[2];

    for (i = 0; i < ARRAYSIZE(rates); i++)
    {
        headphone_start(&voice, rates[i], -1.0f, 0.0f, 0.0f);
        ZeroMemory(input, sizeof(input));
        ZeroMemory(output, sizeof(output));
        input[10] = 1.0f;
        headphone_play(&voice, input, 1, 4096, 1.0f, output);
        for (ear = 0; ear < 2; ear++)
        {
            for (frame = 0; frame < 4096 && fabsf(output[2 * frame + ear]) < 1.0e-6f; frame++)
                ;
            first[ear] = frame;
        }
        HOST_CHECK(first[0] == 10);
        HOST_CHECK(first[1] - first[0] == (UINT)((1.0f + PI / 2) * HEAD_RADIUS / SOUND_SPEED * rates[i] + 0.5f));
    }
    headphone_start(&voice, RATE, 0.0f, 0.0f, -1.0f);
    HOST_CHECK(!voice.ears[0].delay && !voice.ears[1].delay);
}

static void test_moves(void)
{
    static struct headphone_voice voice;
    float last[2] = { 0.0f, 0.0f }, step = 0.0f;
    UINT block, i, ear;
    double levels[2];

    headphone_start(&voice, RATE, -1.0f, 0.0f, 0.0f);
    for (block = 0; block < 60; block++)
    {
        headphone_move(&voice, block & 1 ? -1.0f : 1.0f, 0.0f, 0.0f);
        HOST_CHECK(voice.moved);
        for (i = 0; i < 480; i++)
            input[i] = 0.5f * sinf(2 * PI * 100 * (block * 480 + i) / RATE);
        ZeroMemory(output, 960 * sizeof(float));
        headphone_play(&voice, input, 1, 480, 1.0f, output);
        HOST_CHECK(!voice.moved);
        for (i = 0; i < 480; i++)
        {
            for (ear = 0; ear < 2; ear++)
            {
                step = max(step, fabsf(output[2 * i + ear] - last[ear]));
                last[ear] = output[2 * i + ear];
            }
        }
    }
    HOST_CHECK(step < 0.02f);
    headphone_move(&voice, -1.0f, 0.0f, 0.0f);
    HOST_CHECK(!voice.moved);

    headphone_move(&voice, NAN, 0.0f, INFINITY);
    input[0] = NAN;
    input[1] = INFINITY;
    headphone_play(&voice, input, 1, 480, 1.0f, output);
    input[0] = input[1] = 0.0f;
    headphone_move(&voice, 1.0e9f, 0.0f, 0.0f);
    headphone_play(&voice, input, 1, 480, 1.0f, output);
    measure(&voice, levels);
    HOST_CHECK(levels[1] > 0.9 && levels[1] < 1.2 && levels[0] > 0.1 && levels[0] < 0.25);

    ZeroMemory(input, sizeof(input));
    headphone_play(&voice, input, 1, FRAMES, 1.0f, output);
    ZeroMemory(output, sizeof(output));
    headphone_play(&voice, input, 1, 16, 1.0f, output);
    for (i = 0; i < 32; i++)
        HOST_CHECK(output[i] == 0.0f);
}

static void test_surround(void)
{
    const WAVEFORMATEXTENSIBLE stereo = make_format(2, 0x3), surround = make_format(6, 0x3f), plain = make_format(6, 0);
    static const float windows[6][2] = { { 0.1089f, 0.0361f }, { 0.0373f, 0.1033f }, { 0.0818f, 0.0741f }, { 0.0578f, 0.0578f },
                                         { 0.0940f, 0.0246f }, { 0.0246f, 0.1017f } };
    struct channel_route *route;
    double energy, levels[2];
    float pair[2];
    UINT channel, i, ear;

    for (channel = 0; channel < 6; channel++)
    {
        route = channel_route_create(&surround, &stereo, TRUE);
        HOST_CHECK(route && route->voices && route->bass == 1u << 3);
        energy = levels[0] = levels[1] = 0.0;
        for (i = 0; i < FRAMES; i++)
        {
            route->input[channel] = noise();
            energy += route->input[channel] * route->input[channel];
            channel_route_run(route, pair);
            levels[0] += pair[0] * pair[0];
            levels[1] += pair[1] * pair[1];
        }
        for (ear = 0; ear < 2; ear++)
            HOST_CHECK(fabs(20.0 * log10(sqrt(levels[ear] / energy) * 0.1156 / windows[channel][ear])) <= 2.0);
        channel_route_free(route);
    }
    route = channel_route_create(&stereo, &stereo, TRUE);
    HOST_CHECK(route && !route->voices);
    channel_route_free(route);
    route = channel_route_create(&plain, &stereo, TRUE);
    HOST_CHECK(route && !route->voices);
    channel_route_free(route);
    channel_route_free(NULL);
}

int main(void)
{
    test_downmix();
    test_many_channels();
    test_directions();
    test_delay();
    test_moves();
    test_surround();
    return HOST_CHECK_DONE();
}
