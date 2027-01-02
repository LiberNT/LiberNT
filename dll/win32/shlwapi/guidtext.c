/*
 * PROJECT:     LiberNT Shell Light-Weight Utility Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reading a GUID from the start of a string
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"
#include <undocshell.h>
#include <shlwapi_undoc.h>

#define GUID_TEXT_LENGTH 38

static BOOL
GuidTextField(
    _Inout_ PCWSTR *Text,
    _In_ UINT Digits,
    _In_ WCHAR End,
    _Out_ DWORD *Field)
{
    PCWSTR Cursor = *Text;
    DWORD Value = 0;

    for (; Digits; Digits--, Cursor++)
    {
        const WCHAR Lower = *Cursor | 0x20;

        if (*Cursor >= L'0' && *Cursor <= L'9')
            Value = (Value << 4) + (*Cursor - L'0');
        else if (Lower >= L'a' && Lower <= L'f')
            Value = (Value << 4) + (Lower - L'a' + 10);
        else
            return FALSE;
    }
    if (End && *Cursor++ != End)
        return FALSE;
    *Text = Cursor;
    *Field = Value;
    return TRUE;
}

/* SHLWAPI.270: what follows the closing brace is ignored, and the fields before an error are written */
BOOL
WINAPI
GUIDFromStringW(
    _In_ LPCWSTR String,
    _Out_ LPGUID Guid)
{
    PCWSTR Cursor = String;
    DWORD Field;
    UINT i;

    if (*Cursor++ != L'{' || !GuidTextField(&Cursor, 8, L'-', &Field))
        return FALSE;
    Guid->Data1 = Field;
    if (!GuidTextField(&Cursor, 4, L'-', &Field))
        return FALSE;
    Guid->Data2 = (WORD)Field;
    if (!GuidTextField(&Cursor, 4, L'-', &Field))
        return FALSE;
    Guid->Data3 = (WORD)Field;
    for (i = 0; i < ARRAYSIZE(Guid->Data4); i++)
    {
        if (!GuidTextField(&Cursor, 2, i == 1 ? L'-' : i == 7 ? L'}' : 0, &Field))
            return FALSE;
        Guid->Data4[i] = (BYTE)Field;
    }
    return TRUE;
}

/* SHLWAPI.269 */
BOOL
WINAPI
GUIDFromStringA(
    _In_ LPCSTR String,
    _Out_ LPGUID Guid)
{
    WCHAR Wide[GUID_TEXT_LENGTH + 1];

    SHAnsiToUnicode(String, Wide, ARRAYSIZE(Wide));
    return GUIDFromStringW(Wide, Guid);
}
