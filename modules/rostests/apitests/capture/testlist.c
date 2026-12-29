/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Capture test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_Drawing(void);
extern void func_Editing(void);
extern void func_Film(void);
extern void func_Launch(void);
extern void func_Panel(void);
extern void func_Recording(void);
extern void func_Shortcuts(void);

const struct test winetest_testlist[] =
{
    { "Drawing", func_Drawing },
    { "Editing", func_Editing },
    { "Film", func_Film },
    { "Launch", func_Launch },
    { "Panel", func_Panel },
    { "Recording", func_Recording },
    { "Shortcuts", func_Shortcuts },
    { 0, 0 }
};
