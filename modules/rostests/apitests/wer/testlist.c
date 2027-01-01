/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of wer_apitest
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_ApplicationErrorEvent(void);

const struct test winetest_testlist[] =
{
    { "ApplicationErrorEvent", func_ApplicationErrorEvent },
    { 0, 0 }
};
