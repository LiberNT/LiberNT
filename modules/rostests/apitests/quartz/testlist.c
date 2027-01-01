/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the filter graph API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
extern void func_AviFrameTime(void);

extern void func_AudioStreamFormats(void);
extern void func_AudioStreamStatus(void);
extern void func_AudioStreamTimes(void);
extern void func_DecoderFrameSize(void);
extern void func_FilterGraphPosition(void);
extern void func_MpegAudioChannels(void);
extern void func_StreamMediaType(void);
extern void func_StreamSampleFormat(void);
extern void func_VideoWindowPosition(void);

const struct test winetest_testlist[] =
{
    { "AviFrameTime", func_AviFrameTime },
    { "AudioStreamFormats", func_AudioStreamFormats },
    { "AudioStreamStatus", func_AudioStreamStatus },
    { "AudioStreamTimes", func_AudioStreamTimes },
    { "DecoderFrameSize", func_DecoderFrameSize },
    { "FilterGraphPosition", func_FilterGraphPosition },
    { "MpegAudioChannels", func_MpegAudioChannels },
    { "StreamMediaType", func_StreamMediaType },
    { "StreamSampleFormat", func_StreamSampleFormat },
    { "VideoWindowPosition", func_VideoWindowPosition },
    { 0, 0 }
};
