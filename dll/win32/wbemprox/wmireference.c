/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Comparison of the object paths in reference properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <wchar.h>
#include <assert.h>
#include "wbemprox_private.h"
#include "wmirepo.h"

static BOOL
WmiIsLocalServer(const WCHAR *Path)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = ARRAY_SIZE(Computer);
    SIZE_T NameLength;

    if (Path[0] != '\\' || Path[1] != '\\')
        return TRUE;
    Path += 2;
    NameLength = wcscspn(Path, L"\\/");
    if (NameLength == 1 && Path[0] == '.')
        return TRUE;
    return GetComputerNameW(Computer, &Length) && Length == NameLength && !_wcsnicmp(Path, Computer, Length);
}

static BOOL
WmiSameNamespace(const WCHAR *First, const WCHAR *Second)
{
    if (!First || !Second)
        return TRUE;
    while (*First && *Second)
    {
        const WCHAR Left = *First == '/' ? '\\' : towupper(*First);
        const WCHAR Right = *Second == '/' ? '\\' : towupper(*Second);

        if (Left != Right)
            return FALSE;
        First++;
        Second++;
    }
    return *First == *Second;
}

static BOOL
WmiSameKeyValue(const VARIANT *First, const VARIANT *Second)
{
    VARIANT Left, Right;
    BOOL Same;

    VariantInit(&Left);
    VariantInit(&Right);
    Same = SUCCEEDED(VariantChangeType(&Left, First, 0, VT_BSTR)) &&
           SUCCEEDED(VariantChangeType(&Right, Second, 0, VT_BSTR)) && !_wcsicmp(V_BSTR(&Left), V_BSTR(&Right));
    VariantClear(&Left);
    VariantClear(&Right);
    return Same;
}

static BOOL
WmiHasKey(const WMI_PATH *Path, const WCHAR *Name, const VARIANT *Value)
{
    ULONG Index;

    for (Index = 0; Index < Path->KeyCount; Index++)
    {
        if (Name && Path->KeyNames[Index] && _wcsicmp(Name, Path->KeyNames[Index]))
            continue;
        return WmiSameKeyValue(&Path->KeyValues[Index], Value);
    }
    return FALSE;
}

static BOOL
WmiSameObject(enum wbm_namespace Namespace, const WMI_PATH *Stored, const WMI_PATH *Wanted)
{
    ULONG Index;

    if (!WmiSameNamespace(Stored->Namespace, Wanted->Namespace) ||
        !WmiIsKindOf(Namespace, Stored->Class, Wanted->Class) || Stored->KeyCount != Wanted->KeyCount ||
        Stored->Singleton != Wanted->Singleton)
    {
        return FALSE;
    }
    for (Index = 0; Index < Wanted->KeyCount; Index++)
    {
        if (!WmiHasKey(Stored, Wanted->KeyNames[Index], &Wanted->KeyValues[Index]))
            return FALSE;
    }
    return TRUE;
}

HRESULT
WmiCompareReference(const WCHAR *Reference, const WCHAR *Text, BOOL *Same)
{
    WMI_PATH Stored, Wanted;

    assert(Reference);
    assert(Text);
    *Same = FALSE;
    if (WmiParsePath(Text, &Wanted) != S_OK)
        return WBEM_E_INVALID_QUERY;
    if ((!Wanted.KeyCount && !Wanted.Singleton) || (Wanted.Namespace && Text[0] != '\\'))
    {
        WmiFreePath(&Wanted);
        return WBEM_E_INVALID_QUERY;
    }
    if (WmiIsLocalServer(Text) && WmiParsePath(Reference, &Stored) == S_OK)
    {
        *Same = WmiSameObject(WBEMPROX_NAMESPACE_CIMV2, &Stored, &Wanted);
        WmiFreePath(&Stored);
    }
    WmiFreePath(&Wanted);
    return S_OK;
}
