/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of apps pinned in Start, shared by every Start menu design
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#pragma once

#define START_PINS_KEY L"Software\\LiberNT\\Kickoff"
#define START_PINS_VALUE L"Favorites"
#define START_PINS_NONE ((UINT)-1)

static inline SIZE_T
StartPinsLength(PCWSTR List)
{
    SIZE_T Length = 0;

    while (List[Length])
        Length += lstrlenW(List + Length) + 1;
    return Length;
}

static inline UINT
StartPinsCount(PCWSTR List)
{
    UINT Count = 0;

    for (; *List; List += lstrlenW(List) + 1)
        Count++;
    return Count;
}

static inline PCWSTR
StartPinsGet(PCWSTR List, UINT Index)
{
    for (; *List && Index; Index--)
        List += lstrlenW(List) + 1;
    return *List ? List : NULL;
}

static inline UINT
StartPinsFind(PCWSTR List, PCWSTR Path)
{
    UINT Index;

    for (Index = 0; *List; List += lstrlenW(List) + 1, Index++)
    {
        if (!lstrcmpiW(List, Path))
            return Index;
    }
    return START_PINS_NONE;
}

static inline PWSTR
StartPinsRead(VOID)
{
    DWORD Size = 0;
    PWSTR List;

    if (RegGetValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE, RRF_RT_REG_MULTI_SZ, NULL, NULL, &Size) !=
        ERROR_SUCCESS)
        return NULL;
    Size += 2 * sizeof(WCHAR);
    List = (PWSTR)LocalAlloc(LPTR, Size);
    if (List && RegGetValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE, RRF_RT_REG_MULTI_SZ, NULL, List,
                             &Size) != ERROR_SUCCESS)
    {
        LocalFree(List);
        List = NULL;
    }
    return List;
}

static inline BOOL
StartPinsWrite(PCWSTR List)
{
    return RegSetKeyValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE, REG_MULTI_SZ, List,
                           (DWORD)((StartPinsLength(List) + 1) * sizeof(WCHAR))) == ERROR_SUCCESS;
}

static inline PWSTR
StartPinsAdd(PCWSTR List, PCWSTR Path)
{
    SIZE_T Old = StartPinsLength(List), Extra = lstrlenW(Path) + 1;
    BOOL Add = *Path && StartPinsFind(List, Path) == START_PINS_NONE;
    PWSTR New = (PWSTR)LocalAlloc(LPTR, (Old + Extra + 1) * sizeof(WCHAR));

    if (!New)
        return NULL;
    CopyMemory(New, List, Old * sizeof(WCHAR));
    if (Add)
        CopyMemory(New + Old, Path, Extra * sizeof(WCHAR));
    return New;
}

static inline BOOL
StartPinsRemove(PWSTR List, PCWSTR Path)
{
    UINT Index = StartPinsFind(List, Path);
    PWSTR Entry;
    SIZE_T Size;

    if (Index == START_PINS_NONE)
        return FALSE;
    Entry = (PWSTR)StartPinsGet(List, Index);
    Size = lstrlenW(Entry) + 1;
    MoveMemory(Entry, Entry + Size, (StartPinsLength(Entry + Size) + 1) * sizeof(WCHAR));
    return TRUE;
}

static inline BOOL
StartPinsMove(PWSTR List, PCWSTR Path, INT Step)
{
    UINT Index = StartPinsFind(List, Path);
    PWSTR First, Second, Copy;
    SIZE_T FirstSize, SecondSize;

    if (Index == START_PINS_NONE || (Step != 1 && Step != -1) || (Step < 0 && !Index))
        return FALSE;
    First = (PWSTR)StartPinsGet(List, Step < 0 ? Index - 1 : Index);
    FirstSize = lstrlenW(First) + 1;
    Second = First + FirstSize;
    if (!*Second)
        return FALSE;
    SecondSize = lstrlenW(Second) + 1;
    Copy = (PWSTR)LocalAlloc(LPTR, FirstSize * sizeof(WCHAR));
    if (!Copy)
        return FALSE;
    CopyMemory(Copy, First, FirstSize * sizeof(WCHAR));
    MoveMemory(First, Second, SecondSize * sizeof(WCHAR));
    CopyMemory(First + SecondSize, Copy, FirstSize * sizeof(WCHAR));
    LocalFree(Copy);
    return TRUE;
}
