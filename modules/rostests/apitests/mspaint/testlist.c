/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_editing(void);
extern void func_effects(void);
extern void func_engine(void);
extern void func_launch(void);
extern void func_pictures(void);
extern void func_recovery(void);
extern void func_studio(void);

const struct test winetest_testlist[] =
{
    { "editing", func_editing },
    { "effects", func_effects },
    { "engine", func_engine },
    { "launch", func_launch },
    { "pictures", func_pictures },
    { "recovery", func_recovery },
    { "studio", func_studio },
    { 0, 0 }
};
