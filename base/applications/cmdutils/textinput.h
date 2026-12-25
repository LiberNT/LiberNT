/*
 * PROJECT:     LiberNT Command Utilities
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Detect unmarked Unicode input for FIND and MORE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <string.h>
#include <windef.h>
#include <winbase.h>

static BOOL
IsUnmarkedUnicode(const BYTE *Data, DWORD Size, BOOL Pipe, INT *Tests)
{
    if (Pipe)
    {
        const BYTE *Zero = memchr(Data, 0, Size);

        /* A NUL inside a pipe sample separates byte records, except for a final zero byte or pair. */
        if (Zero && (Data[Size - 1] != 0 || Data + Size - Zero > 2))
            return FALSE;
    }
    return IsTextUnicode(Data, (int)Size, Tests);
}
