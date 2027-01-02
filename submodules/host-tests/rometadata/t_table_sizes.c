/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Columns that index another metadata table are as wide as the number of its rows needs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.c"
#include "TableSizes.c"

int main(void)
{
    return RunTest(func_TableSizes);
}
