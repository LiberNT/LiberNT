/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for avifil32_apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_AcmStream(void);
extern void func_AviHeaders(void);
extern void func_PaletteChanges(void);
extern void func_StreamTime(void);
extern void func_WaveFormat(void);
extern void func_WaveWrite(void);

const struct test winetest_testlist[] =
{
    { "AcmStream", func_AcmStream },
    { "AviHeaders", func_AviHeaders },
    { "PaletteChanges", func_PaletteChanges },
    { "StreamTime", func_StreamTime },
    { "WaveFormat", func_WaveFormat },
    { "WaveWrite", func_WaveWrite },
    { 0, 0 }
};
