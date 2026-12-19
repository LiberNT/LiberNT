/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shared device stream applies the volume and mute its endpoint has no hardware for
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dll/win32/audioses/ksbackend.c"
#include <hostcheck.h>

static struct
{
    LONG generation;
    float levels[REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS];
    BOOL mute;
    unsigned int reads;
} volume;
static struct audio_stream stream;

LONG reactos_software_volume_generation(const struct reactos_software_volume *software)
{
    return volume.generation;
}

HRESULT reactos_software_volume_get(const struct reactos_software_volume *software, float *levels, UINT count, BOOL *mute)
{
    volume.reads++;
    memcpy(levels, volume.levels, count * sizeof(*levels));
    *mute = volume.mute;
    return S_OK;
}

static void run(float left, float right, BOOL mute, BOOL hardware, SHORT *pcm)
{
    static const SHORT samples[4] = { 10000, 10000, -20000, -20000 };

    ZeroMemory(&volume, sizeof(volume));
    ZeroMemory(&stream, sizeof(stream));
    volume.generation = 1;
    volume.levels[0] = left;
    volume.levels[1] = right;
    volume.mute = mute;
    stream.format.Format.nChannels = 2;
    stream.format.Format.wBitsPerSample = stream.format.Samples.wValidBitsPerSample = 16;
    stream.frame_size = 4;
    stream.volume_passthrough = TRUE;
    stream.channel_volumes = stream.endpoint_gains;
    stream.endpoint_volume.software = (struct reactos_software_volume *)&volume;
    stream.endpoint_volume.volume_supported = stream.endpoint_volume.mute_supported = hardware;

    memcpy(pcm, samples, sizeof(samples));
    update_endpoint_gain(&stream);
    update_endpoint_gain(&stream);
    HOST_CHECK(volume.reads == 1);
    apply_render_volume(&stream, (BYTE *)pcm, 2);
}

static void check_render_peak(void)
{
    static float samples[4800][2];
    static SHORT pcm[4800][2];
    static BYTE packed[4800][2][3];

    ZeroMemory(&stream, sizeof(stream));
    stream.buffer_alloc_frames = sizeof(samples) / sizeof(samples[0]);
    stream.format.Format.nChannels = 2;
    stream.format.Format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    stream.format.Format.wBitsPerSample = 32;
    stream.buffer = (BYTE *)samples;
    samples[0][0] = 0.125f;
    samples[4799][1] = -0.75f;
    HOST_CHECK(reactos_render_peak(&stream, 0) == 0.0f);
    HOST_CHECK(reactos_render_peak(&stream, 4799) == 0.125f);
    HOST_CHECK(reactos_render_peak(&stream, 4800) == 0.75f);
    samples[4799][0] = 1.25f;
    HOST_CHECK(reactos_render_peak(&stream, 4800) == 1.0f);

    stream.format.Format.wFormatTag = WAVE_FORMAT_PCM;
    stream.format.Format.wBitsPerSample = 16;
    stream.buffer = (BYTE *)pcm;
    pcm[4799][0] = -16384;
    HOST_CHECK(reactos_render_peak(&stream, 4799) == 0.0f);
    HOST_CHECK(reactos_render_peak(&stream, 4800) == 0.5f);

    stream.format.Format.wBitsPerSample = 24;
    stream.buffer = (BYTE *)packed;
    packed[0][0][2] = 0xc0;
    packed[4799][1][2] = 0x80;
    HOST_CHECK(reactos_render_peak(&stream, 4799) == 0.5f);
    HOST_CHECK(reactos_render_peak(&stream, 4800) == 1.0f);
}

int main(void)
{
    SHORT pcm[4];

    check_render_peak();
    run(-6.0206f, -96.0f, FALSE, FALSE, pcm);
    HOST_CHECK(pcm[0] >= 4999 && pcm[0] <= 5001 && pcm[2] >= -10001 && pcm[2] <= -9999);
    HOST_CHECK(abs(pcm[1]) <= 1 && abs(pcm[3]) <= 1);
    volume.levels[0] = volume.levels[1] = 0.0f;
    volume.generation++;
    pcm[0] = pcm[1] = 1234;
    update_endpoint_gain(&stream);
    apply_render_volume(&stream, (BYTE *)pcm, 1);
    HOST_CHECK(stream.volume_passthrough && pcm[0] == 1234 && pcm[1] == 1234);

    run(0.0f, 0.0f, TRUE, FALSE, pcm);
    HOST_CHECK(!pcm[0] && !pcm[1] && !pcm[2] && !pcm[3]);

    run(-6.0206f, -96.0f, TRUE, TRUE, pcm);
    HOST_CHECK(stream.volume_passthrough && pcm[0] == 10000 && pcm[1] == 10000 && pcm[2] == -20000 && pcm[3] == -20000);

    run(0.0f, 0.0f, FALSE, FALSE, pcm);
    HOST_CHECK(stream.volume_passthrough && pcm[0] == 10000 && pcm[1] == 10000 && pcm[2] == -20000 && pcm[3] == -20000);
    return HOST_CHECK_DONE();
}
