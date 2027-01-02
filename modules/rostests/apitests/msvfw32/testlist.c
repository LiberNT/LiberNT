/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list for msvfw32_apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_CinepakFrames(void);
extern void func_CinepakCodebooks(void);
extern void func_RleInputDepth(void);
extern void func_YuvFrames(void);

const struct test winetest_testlist[] =
{
    { "CinepakFrames", func_CinepakFrames },
    { "CinepakCodebooks", func_CinepakCodebooks },
    { "RleInputDepth", func_RleInputDepth },
    { "YuvFrames", func_YuvFrames },
    { 0, 0 }
};
