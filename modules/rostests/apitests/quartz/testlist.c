/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of the filter graph API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_AudioStreamTimes(void);
extern void func_DecoderFrameSize(void);
extern void func_FilterGraphPosition(void);
extern void func_StreamMediaType(void);

const struct test winetest_testlist[] =
{
    { "AudioStreamTimes", func_AudioStreamTimes },
    { "DecoderFrameSize", func_DecoderFrameSize },
    { "FilterGraphPosition", func_FilterGraphPosition },
    { "StreamMediaType", func_StreamMediaType },
    { 0, 0 }
};
