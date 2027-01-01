/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Damaged metadata is refused with the right result, and unusual metadata is read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.c"
#include "DamagedFiles.c"

int main(void)
{
    return RunTest(func_DamagedFiles);
}
