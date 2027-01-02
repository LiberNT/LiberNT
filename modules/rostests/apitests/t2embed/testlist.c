/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test list of t2embed_apitest
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_DamagedFonts(void);
extern void func_EmbedFont(void);
extern void func_Exports(void);
extern void func_LoadEmbeddedFont(void);

const struct test winetest_testlist[] =
{
    { "DamagedFonts", func_DamagedFonts },
    { "EmbedFont", func_EmbedFont },
    { "Exports", func_Exports },
    { "LoadEmbeddedFont", func_LoadEmbeddedFont },
    { 0, 0 }
};
