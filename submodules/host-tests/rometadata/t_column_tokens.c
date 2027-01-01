/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The columns of the metadata tables return tokens of the right table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.c"
#include "ColumnTokens.c"

int main(void)
{
    return RunTest(func_ColumnTokens);
}
