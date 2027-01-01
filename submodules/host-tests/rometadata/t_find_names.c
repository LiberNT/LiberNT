/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Types, methods, fields and attributes are found by names of any length and with any dots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.c"
#include "FindNames.c"

int main(void)
{
    return RunTest(func_FindNames);
}
