/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Sudoku test list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>

extern void func_launch(void);
extern void func_playing(void);
extern void func_puzzles(void);
extern void func_space(void);

const struct test winetest_testlist[] =
{
    { "launch", func_launch },
    { "playing", func_playing },
    { "puzzles", func_puzzles },
    { "space", func_space },
    { 0, 0 }
};
