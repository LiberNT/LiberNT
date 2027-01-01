/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names in the metadata are UTF-8 text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.c"
#include "NameEncoding.c"

int main(void)
{
    return RunTest(func_NameEncoding);
}
