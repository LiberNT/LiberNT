/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the root of the boot volume in the target of the \SystemRoot link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The target is \ArcName\<boot device>\<system root>, and the system root can have several components */
static inline
USHORT
BootVolumeRootLength(
    _In_ PCUNICODE_STRING Target)
{
    USHORT Index, Separators = 0;

    for (Index = 0; Index < Target->Length / sizeof(WCHAR); Index++)
    {
        if (Target->Buffer[Index] == L'\\' && ++Separators == 3)
            return (Index + 1) * sizeof(WCHAR);
    }

    return 0;
}
