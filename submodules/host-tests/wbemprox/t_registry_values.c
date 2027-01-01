/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WMI registry provider lists the values of a key, also when there are none or the list ends early
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdlib.h>
#include <string.h>
#include "dll/win32/wbemprox/reg.c"
#include <hostcheck.h>

static DWORD Values, Announced, FailAt, FailWith;
static LONG Strings, Arrays;

int ros_dbg_log(enum __wine_debug_class c, struct __wine_debug_channel *h, const char *f, const char *u, const int l,
                const char *t, ...) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *s, int n) { return ""; }

LSTATUS WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Key)
{
    *Key = (HKEY)(ULONG_PTR)0x40;
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegQueryInfoKeyW(HKEY Key, LPWSTR Class, LPDWORD ClassLength, LPDWORD Reserved, LPDWORD Keys, LPDWORD KeyLength,
                                LPDWORD LongestClass, LPDWORD Count, LPDWORD NameLength, LPDWORD DataLength, LPDWORD Security, PFILETIME Time)
{
    *Count = Announced;
    *NameLength = Announced ? 1 : 0;
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegEnumValueW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Length, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    if (Index == FailAt)
        return FailWith;
    if (Index >= Values)
        return ERROR_NO_MORE_ITEMS;
    HOST_CHECK(*Length >= 2);
    Name[0] = 'a' + Index;
    Name[1] = 0;
    *Length = 1;
    *Type = Index + 1;
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

BSTR WINAPI SysAllocString(const OLECHAR *Text)
{
    BSTR String = calloc(wcslen(Text) + 1, sizeof(*Text));

    memcpy(String, Text, wcslen(Text) * sizeof(*Text));
    Strings++;
    return String;
}
void WINAPI SysFreeString(BSTR String)
{
    Strings--;
    free(String);
}

/* An array keeps only the number of its elements and their sum */
SAFEARRAY *WINAPI SafeArrayCreateVector(VARTYPE Type, LONG Low, ULONG Count)
{
    SAFEARRAY *Array = calloc(1, sizeof(*Array));

    Array->fFeatures = Type;
    Array->rgsabound[0].cElements = Count;
    Arrays++;
    return Array;
}
HRESULT WINAPI SafeArrayPutElement(SAFEARRAY *Array, LONG *Index, void *Element)
{
    Array->cLocks += Array->fFeatures == VT_BSTR ? (*(WCHAR *)Element - 'a' + 1) : *(LONG *)Element;
    return S_OK;
}
HRESULT WINAPI SafeArrayDestroy(SAFEARRAY *Array)
{
    Arrays--;
    free(Array);
    return S_OK;
}

void set_variant(VARTYPE Type, LONGLONG Number, void *Pointer, VARIANT *Result)
{
    V_VT(Result) = Type;
    if (Type & VT_ARRAY)
        V_ARRAY(Result) = Pointer;
    else
        V_UI4(Result) = (DWORD)Number;
}

static VOID CheckList(const char *Kind, const VARIANT *List, VARTYPE Type, DWORD Count)
{
    if (Count == 0)
    {
        HOST_CHECK_MSG(V_VT(List) == VT_EMPTY, "%s: a list without values", Kind);
        return;
    }
    HOST_CHECK_MSG(V_VT(List) == (Type | VT_ARRAY), "%s: type %#x", Kind, V_VT(List));
    if (V_VT(List) != (Type | VT_ARRAY))
        return;
    HOST_CHECK(V_ARRAY(List)->rgsabound[0].cElements == Count && V_ARRAY(List)->cLocks == Count * (Count + 1) / 2);
    SafeArrayDestroy(V_ARRAY(List));
}

static VOID Enumerate(DWORD Count, DWORD Known, DWORD ErrorAt, DWORD Error)
{
    VARIANT Names, Types, Returned;
    HRESULT Result;

    Values = Count;
    Announced = Known;
    FailAt = ErrorAt;
    FailWith = Error;
    memset(&Names, 0, sizeof(Names));
    memset(&Types, 0, sizeof(Types));
    memset(&Returned, 0, sizeof(Returned));
    Result = enum_values(HKEY_LOCAL_MACHINE, L"key", &Names, &Types, NULL, &Returned);
    HOST_CHECK_MSG(Result == S_OK, "%u values, %u announced: %#x", (unsigned)Count, (unsigned)Known, (unsigned)Result);
    HOST_CHECK(V_VT(&Returned) == VT_UI4 && V_UI4(&Returned) == Error);
    CheckList("names", &Names, VT_BSTR, Error ? 0 : Count);
    CheckList("types", &Types, VT_I4, Error ? 0 : Count);
    HOST_CHECK_MSG(Strings == 0, "%u values, error at %u: %d names are left", (unsigned)Count, (unsigned)ErrorAt, (int)Strings);
    HOST_CHECK(Arrays == 0);
    Strings = Arrays = 0;
}

int main(void)
{
    DWORD Count, Index;

    for (Count = 0; Count <= 5; Count++)
    {
        Enumerate(Count, Count, MAXDWORD, ERROR_SUCCESS);
        for (Index = 0; Index <= Count; Index++)
            Enumerate(Count, Count, Index, ERROR_MORE_DATA);
    }
    /* Values that came after the key was asked */
    Enumerate(3, 1, MAXDWORD, ERROR_SUCCESS);
    return HOST_CHECK_DONE();
}
