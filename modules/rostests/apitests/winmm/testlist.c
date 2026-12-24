/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     winmm API-test registration
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_defaultchange(void);
extern void func_mapper(void);
extern void func_mcidrivers(void);
extern void func_midisynth(void);
extern void func_openfirst(void);
extern void func_startupdefault(void);
extern void func_volume(void);

const struct test winetest_testlist[] =
{
    { "defaultchange", func_defaultchange },
    { "mapper", func_mapper },
    { "mcidrivers", func_mcidrivers },
    { "midisynth", func_midisynth },
    { "openfirst", func_openfirst },
    { "startupdefault", func_startupdefault },
    { "volume", func_volume },
    { 0, 0 }
};
