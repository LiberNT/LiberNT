/*
 * PROJECT:     LiberNT Multiple Provider Router
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The folder that the user typed for a network drive
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* "server\share", "/server/share/" and " \\server\share " all mean \\server\share. The characters, or 0. */
static inline ULONG
NetDrivePath(const WCHAR *Typed, WCHAR *Path, ULONG Chars)
{
    ULONG Start = 0, End = 0, Length = 2, i;

    while (Typed[Start] == L' ' || Typed[Start] == L'\t' || Typed[Start] == L'\\' || Typed[Start] == L'/')
        Start++;
    for (i = Start; Typed[i] != 0; i++)
        if (Typed[i] != L' ' && Typed[i] != L'\t' && Typed[i] != L'\\' && Typed[i] != L'/')
            End = i + 1;
    if (End <= Start || End - Start + 3 > Chars)
        return 0;
    Path[0] = Path[1] = L'\\';
    for (i = Start; i < End; i++)
        Path[Length++] = Typed[i] == L'/' ? L'\\' : Typed[i];
    Path[Length] = 0;
    return Length;
}
