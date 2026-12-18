/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shared mix is turned down above full scale at the rates measured on Windows 11
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/audioses/reactos_render_engine.c"
#include <hostcheck.h>

#define RATE 48000
#define CHUNK 480

static float mix[CHUNK * 2], gains[CHUNK], loopback[CHUNK * 2], volumes[2], gain;
static unsigned int position;
static BOOL hardware_volume;
static struct local_render_endpoint endpoint;

static void reset(void)
{
    ZeroMemory(&endpoint, sizeof(endpoint));
    endpoint.format.Format.nChannels = 2;
    endpoint.format.Format.nSamplesPerSec = RATE;
    endpoint.float_buffer = mix;
    endpoint.gain_buffer = gains;
    endpoint.loopback_buffer = loopback;
    volumes[0] = volumes[1] = gain = 1.0f;
    hardware_volume = FALSE;
    position = 0;
}

static float wave(unsigned int frame)
{
    return (float)sin(2 * 3.14159265358979 * 1000 * (frame % RATE) / RATE);
}

static float peak_of(const float *samples)
{
    float peak = 0.0f;
    unsigned int i;

    for (i = 0; i < CHUNK * 2; ++i)
        peak = max(peak, fabsf(samples[i]));
    return peak;
}

static float run(float left, float right)
{
    unsigned int i;

    for (i = 0; i < CHUNK; ++i, ++position)
    {
        mix[2 * i] = left * wave(position);
        mix[2 * i + 1] = right * wave(position);
    }
    finish_mix(&endpoint, CHUNK, volumes, hardware_volume, &gain);
    return peak_of(mix);
}

static void test_quiet(void)
{
    unsigned int i;

    reset();
    for (i = 0; i < 100; ++i)
        HOST_CHECK(run(0.97f, 0.5f) == 0.97f && gain == 1.0f);
}

static void test_loud(void)
{
    unsigned int i;

    reset();
    HOST_CHECK(run(0.5f, 0.5f) == 0.5f);
    for (i = 0; i < 100; ++i)
    {
        float peak = run(2.0f, 2.0f);

        HOST_CHECK(peak > 0.98f && peak < 0.9851f);
    }
    for (i = 0; i < CHUNK; ++i)
        HOST_CHECK(fabsf(mix[2 * i] - 0.985f * wave(i)) < 0.01f);
}

static void test_release(void)
{
    unsigned int chunks;

    reset();
    run(2.0f, 2.0f);
    for (chunks = 0; gain < 1.0f && chunks < 100; ++chunks)
        run(0.1f, 0.1f);
    HOST_CHECK(chunks >= 31 && chunks <= 34);
}

static void test_channels(void)
{
    unsigned int i;

    reset();
    run(2.0f, 0.5f);
    run(2.0f, 0.5f);
    for (i = 0; i < CHUNK; ++i)
        HOST_CHECK(fabsf(mix[2 * i] - 4.0f * mix[2 * i + 1]) < 0.001f);
}

static void test_software_volume(void)
{
    unsigned int i;

    reset();
    volumes[0] = volumes[1] = 0.25f;
    for (i = 0; i < 3; ++i)
        HOST_CHECK(fabsf(run(2.0f, 2.0f) - 0.5f) < 0.001f && gain == 1.0f && peak_of(loopback) == 2.0f);
}

static void test_hardware_volume(void)
{
    unsigned int i;

    reset();
    hardware_volume = TRUE;
    run(2.0f, 2.0f);
    for (i = 0; i < 3; ++i)
        HOST_CHECK(fabsf(run(2.0f, 2.0f) - 0.985f) < 0.001f && fabsf(peak_of(loopback) - 0.985f) < 0.001f);
    volumes[0] = volumes[1] = 0.0f;
    HOST_CHECK(run(2.0f, 2.0f) == 0.0f && peak_of(loopback) > 0.9f);
}

int main(void)
{
    test_quiet();
    test_loud();
    test_release();
    test_channels();
    test_software_volume();
    test_hardware_volume();
    return HOST_CHECK_DONE();
}
