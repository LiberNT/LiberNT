/*
 * PROJECT:     LiberNT Extended Linguistic Services
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Script detection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "elscore_private.h"
#include "scripttable.h"

LPCWSTR ElsGetScript(LPCWSTR Text, DWORD Length, DWORD *Used)
{
    UINT32 Character = Text[0];
    SIZE_T Low = 0, High = ARRAYSIZE(ScriptRanges), Middle;

    *Used = 1;
    if (Length > 1 && IS_SURROGATE_PAIR(Text[0], Text[1]))
    {
        Character = 0x10000 + ((Text[0] - 0xD800) << 10) + (Text[1] - 0xDC00);
        *Used = 2;
    }

    while (High - Low > 1)
    {
        Middle = (Low + High) / 2;
        if (ScriptRanges[Middle].First <= Character)
            Low = Middle;
        else
            High = Middle;
    }
    return ScriptNames[ScriptRanges[Low].Script];
}

/* Characters common to several scripts belong to the run before them, or to the first run of the text */
static DWORD NextRun(LPCWSTR Text, DWORD Length, DWORD Start, LPCWSTR *Script)
{
    LPCWSTR Found;
    DWORD Used;

    *Script = L"";
    while (Start < Length)
    {
        Found = ElsGetScript(Text + Start, Length - Start, &Used);
        if (*Found)
        {
            if (**Script && *Script != Found)
                break;
            *Script = Found;
        }
        Start += Used;
    }
    return Start;
}

HRESULT ElsDetectScripts(LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag)
{
    PMAPPING_DATA_RANGE Ranges;
    LPCWSTR Script;
    WCHAR *Names;
    DWORD Count = 0, Position, End, i;

    for (Position = Index; Position < Length; Position = NextRun(Text, Length, Position, &Script))
        Count++;

    Ranges = ElsAllocate(Count * (sizeof(*Ranges) + 6 * sizeof(WCHAR)));
    if (!Ranges)
        return E_OUTOFMEMORY;

    Names = (WCHAR *)(Ranges + Count);
    Position = Index;
    for (i = 0; i < Count; i++)
    {
        End = NextRun(Text, Length, Position, &Script);
        lstrcpyW(Names, Script);
        Ranges[i].dwStartIndex = Position;
        Ranges[i].dwEndIndex = End - 1;
        Ranges[i].pData = Names;
        Ranges[i].dwDataSize = (lstrlenW(Script) + 1) * sizeof(WCHAR);
        Ranges[i].pszContentType = (LPWSTR)L"text/plain";
        Ranges[i].pszDescription = (LPWSTR)L"";
        Names += 6;
        Position = End;
    }

    Bag->prgResultRanges = Ranges;
    Bag->dwRangesCount = Count;
    return S_OK;
}
