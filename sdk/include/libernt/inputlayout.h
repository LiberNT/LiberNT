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

static inline BOOL
IsLayoutShownToUser(HKEY UserRoot, PCWSTR LayoutId)
{
    HKEY List, Language;
    WCHAR Name[LOCALE_NAME_MAX_LENGTH + 1], Value[MAX_PATH];
    DWORD Index, ValueIndex, Length;
    BOOL LanguageListed = FALSE, Listed = FALSE;

    if (RegOpenKeyExW(UserRoot, L"Control Panel\\International\\User Profile", 0, KEY_READ, &List) != ERROR_SUCCESS)
        return TRUE;
    for (Index = 0; !Listed; Index++)
    {
        Length = ARRAYSIZE(Name);
        if (RegEnumKeyExW(List, Index, Name, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(List, Name, 0, KEY_QUERY_VALUE, &Language) != ERROR_SUCCESS)
            continue;
        for (ValueIndex = 0; !Listed; ValueIndex++)
        {
            Length = ARRAYSIZE(Value);
            if (RegEnumValueW(Language, ValueIndex, Value, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (_wcsnicmp(Value, LayoutId, 5) != 0)
                continue;
            LanguageListed = TRUE;
            Listed = !_wcsicmp(Value, LayoutId);
        }
        RegCloseKey(Language);
    }
    RegCloseKey(List);
    return Listed || !LanguageListed;
}
