/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Match a tray keyboard profile to its loaded keyboard layout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline UINT
FindInputLayout(const HKL *Layouts, UINT Count, LANGID Language, DWORD Klid)
{
    WORD Device = LOWORD(Klid);
    UINT i;

    if ((Klid & 0xF0000000) == 0xE0000000)
        Device = HIWORD(Klid);
    else if (HIWORD(Klid))
    {
        WCHAR Path[96], Text[16], *End;
        DWORD Size = sizeof(Text), Id;

        StringCchPrintfW(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%08lX", Klid);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Layout Id", RRF_RT_REG_SZ, NULL, Text, &Size) != ERROR_SUCCESS)
            return Count;
        Id = wcstoul(Text, &End, 16);
        if (*End || !Id || Id > 0xFFF)
            return Count;
        Device = (WORD)(0xF000 | Id);
    }
    for (i = 0; i < Count; ++i)
    {
        if (LOWORD(Layouts[i]) == Language && (!Klid || HIWORD(Layouts[i]) == Device))
            return i;
    }
    return Count;
}
