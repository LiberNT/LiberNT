/*
 * PROJECT:     LiberNT Property System
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Typed access to the values of an IPropertyBag
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "ocidl.h"
#include "propsys.h"
#include "propvarutil.h"
#include "shlwapi.h"
#include "strsafe.h"

static const LPCWSTR PointMembers[] = { L".x", L".y" };
static const LPCWSTR RectMembers[] = { L".left", L".top", L".right", L".bottom" };

HRESULT WINAPI PSPropertyBag_ReadType(IPropertyBag *propBag, LPCWSTR propName, VARIANT *var, VARTYPE type)
{
    HRESULT hr;

    ZeroMemory(var, sizeof(*var));
    V_VT(var) = type;
    hr = IPropertyBag_Read(propBag, propName, var, NULL);
    if (SUCCEEDED(hr))
    {
        hr = S_OK;
        if (type != VT_EMPTY && V_VT(var) != type)
            hr = VariantChangeType(var, var, 0, type);
        if (FAILED(hr))
            VariantClear(var);
    }
    if (FAILED(hr))
        ZeroMemory(var, sizeof(*var));
    return hr;
}

static HRESULT ReadValue(IPropertyBag *Bag, LPCWSTR Name, const void *Value, VARTYPE Type, VARIANT *Var)
{
    if (!Bag || !Name || !Value)
        return E_INVALIDARG;
    return PSPropertyBag_ReadType(Bag, Name, Var, Type);
}

static HRESULT WriteValue(IPropertyBag *Bag, LPCWSTR Name, VARIANT *Var)
{
    if (!Bag || !Name)
        return E_INVALIDARG;
    return IPropertyBag_Write(Bag, Name, Var);
}

HRESULT WINAPI PSPropertyBag_Delete(IPropertyBag *propBag, LPCWSTR propName)
{
    VARIANT var;

    VariantInit(&var);
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_ReadBOOL(IPropertyBag *propBag, LPCWSTR propName, BOOL *value)
{
    VARIANT var;
    HRESULT hr = ReadValue(propBag, propName, value, VT_BOOL, &var);

    if (SUCCEEDED(hr))
        *value = V_BOOL(&var) == VARIANT_TRUE;
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadSHORT(IPropertyBag *propBag, LPCWSTR propName, SHORT *value)
{
    VARIANT var;
    HRESULT hr = ReadValue(propBag, propName, value, VT_UI2, &var);

    if (SUCCEEDED(hr))
        *value = V_UI2(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadLONG(IPropertyBag *propBag, LPCWSTR propName, LONG *value)
{
    VARIANT var;
    HRESULT hr = ReadValue(propBag, propName, value, VT_I4, &var);

    if (SUCCEEDED(hr))
        *value = V_I4(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadInt(IPropertyBag *propBag, LPCWSTR propName, INT *value)
{
    return PSPropertyBag_ReadLONG(propBag, propName, (LONG *)value);
}

HRESULT WINAPI PSPropertyBag_ReadDWORD(IPropertyBag *propBag, LPCWSTR propName, DWORD *value)
{
    VARIANT var;
    HRESULT hr = ReadValue(propBag, propName, value, VT_UI4, &var);

    if (SUCCEEDED(hr))
        *value = V_UI4(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadULONGLONG(IPropertyBag *propBag, LPCWSTR propName, ULONGLONG *value)
{
    VARIANT var;
    HRESULT hr = ReadValue(propBag, propName, value, VT_UI8, &var);

    if (SUCCEEDED(hr))
        *value = V_UI8(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadBSTR(IPropertyBag *propBag, LPCWSTR propName, BSTR *value)
{
    VARIANT var;
    HRESULT hr;

    if (!propBag || !propName || !value)
        return E_INVALIDARG;
    hr = PSPropertyBag_ReadType(propBag, propName, &var, VT_BSTR);
    *value = V_BSTR(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadStr(IPropertyBag *propBag, LPCWSTR propName, LPWSTR value, int characterCount)
{
    VARIANT var;

    if (!propBag || !propName || !value)
        return E_INVALIDARG;
    value[0] = UNICODE_NULL;
    if (FAILED(PSPropertyBag_ReadType(propBag, propName, &var, VT_BSTR)))
        return E_FAIL;
    if (V_BSTR(&var) && characterCount > 0)
        lstrcpynW(value, V_BSTR(&var), characterCount);
    VariantClear(&var);
    return S_OK;
}

HRESULT WINAPI PSPropertyBag_ReadStrAlloc(IPropertyBag *propBag, LPCWSTR propName, PWSTR *value)
{
    VARIANT var;
    HRESULT hr;

    *value = NULL;
    hr = ReadValue(propBag, propName, value, VT_BSTR, &var);
    if (FAILED(hr))
        return hr;
    hr = V_BSTR(&var) ? SHStrDupW(V_BSTR(&var), value) : E_INVALIDARG;
    VariantClear(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadGUID(IPropertyBag *propBag, LPCWSTR propName, GUID *value)
{
    VARIANT var;
    GUID guid;
    HRESULT hr = ReadValue(propBag, propName, value, VT_EMPTY, &var);

    if (FAILED(hr))
        return hr;
    hr = VariantToGUID(&var, &guid);
    if (SUCCEEDED(hr))
        *value = guid;
    VariantClear(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadUnknown(IPropertyBag *propBag, LPCWSTR propName, REFIID riid, void **ppv)
{
    VARIANT var;
    HRESULT hr = ReadValue(propBag, propName, ppv, VT_UNKNOWN, &var);

    if (FAILED(hr))
        return hr;
    /* Windows 11 faults on a NULL object */
    hr = V_UNKNOWN(&var) ? IUnknown_QueryInterface(V_UNKNOWN(&var), riid, ppv) : E_NOINTERFACE;
    VariantClear(&var);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadStream(IPropertyBag *propBag, LPCWSTR propName, IStream **value)
{
    return PSPropertyBag_ReadUnknown(propBag, propName, &IID_IStream, (void **)value);
}

static HRESULT ComposeNames(WCHAR (*Composed)[MAX_PATH], LPCWSTR Name, const LPCWSTR *Members, UINT Count)
{
    UINT i;

    for (i = 0; i < Count; i++)
    {
        if (FAILED(StringCchPrintfW(Composed[i], MAX_PATH, L"%s%s", Name, Members[i])))
            return E_FAIL;
    }
    return S_OK;
}

static HRESULT ReadMembers(IPropertyBag *Bag, LPCWSTR Name, const LPCWSTR *Members, UINT Count, LONG *Values)
{
    WCHAR Names[ARRAYSIZE(RectMembers)][MAX_PATH];
    HRESULT hr;
    UINT i;

    if (!Bag || !Name || !Values)
        return E_INVALIDARG;
    hr = ComposeNames(Names, Name, Members, Count);
    for (i = 0; SUCCEEDED(hr) && i < Count; i++)
        hr = PSPropertyBag_ReadLONG(Bag, Names[i], &Values[i]);
    return hr;
}

static HRESULT WriteMembers(IPropertyBag *Bag, LPCWSTR Name, const LPCWSTR *Members, UINT Count, const LONG *Values)
{
    WCHAR Names[ARRAYSIZE(RectMembers)][MAX_PATH];
    HRESULT hr;
    UINT i;

    if (!Bag || !Name)
        return E_INVALIDARG;
    hr = ComposeNames(Names, Name, Members, Count);
    if (FAILED(hr))
        return hr;
    for (i = 0; i < Count; i++)
    {
        hr = PSPropertyBag_WriteLONG(Bag, Names[i], Values[i]);
        if (FAILED(hr))
            break;
    }
    /* Windows 11 undoes backwards until one delete succeeds, and returns the status of that delete */
    while (FAILED(hr) && i-- > 0)
        hr = PSPropertyBag_Delete(Bag, Names[i]);
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadPOINTL(IPropertyBag *propBag, LPCWSTR propName, POINTL *value)
{
    return ReadMembers(propBag, propName, PointMembers, ARRAYSIZE(PointMembers), (LONG *)value);
}

HRESULT WINAPI PSPropertyBag_ReadPOINTS(IPropertyBag *propBag, LPCWSTR propName, POINTS *value)
{
    LONG Values[ARRAYSIZE(PointMembers)];
    HRESULT hr;

    if (!value)
        return E_INVALIDARG;
    hr = ReadMembers(propBag, propName, PointMembers, ARRAYSIZE(PointMembers), Values);
    if (SUCCEEDED(hr))
    {
        value->x = (SHORT)Values[0];
        value->y = (SHORT)Values[1];
    }
    return hr;
}

HRESULT WINAPI PSPropertyBag_ReadRECTL(IPropertyBag *propBag, LPCWSTR propName, RECTL *value)
{
    return ReadMembers(propBag, propName, RectMembers, ARRAYSIZE(RectMembers), (LONG *)value);
}

HRESULT WINAPI PSPropertyBag_ReadPropertyKey(IPropertyBag *propBag, LPCWSTR propName, PROPERTYKEY *value)
{
    WCHAR Name[MAX_PATH];
    PROPERTYKEY Key;
    HRESULT hr;

    ZeroMemory(value, sizeof(*value));
    hr = StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s:FMTID", propName);
    if (SUCCEEDED(hr))
        hr = PSPropertyBag_ReadGUID(propBag, Name, &Key.fmtid);
    if (SUCCEEDED(hr))
        hr = StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s:PID", propName);
    if (SUCCEEDED(hr))
        hr = PSPropertyBag_ReadDWORD(propBag, Name, &Key.pid);
    if (SUCCEEDED(hr))
        *value = Key;
    return hr;
}

HRESULT WINAPI PSPropertyBag_WriteBOOL(IPropertyBag *propBag, LPCWSTR propName, BOOL value)
{
    VARIANT var;

    V_VT(&var) = VT_BOOL;
    V_BOOL(&var) = value ? VARIANT_TRUE : VARIANT_FALSE;
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_WriteSHORT(IPropertyBag *propBag, LPCWSTR propName, SHORT value)
{
    VARIANT var;

    V_VT(&var) = VT_UI2;
    V_UI2(&var) = value;
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_WriteLONG(IPropertyBag *propBag, LPCWSTR propName, LONG value)
{
    VARIANT var;

    V_VT(&var) = VT_I4;
    V_I4(&var) = value;
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_WriteInt(IPropertyBag *propBag, LPCWSTR propName, INT value)
{
    return PSPropertyBag_WriteLONG(propBag, propName, value);
}

HRESULT WINAPI PSPropertyBag_WriteULONGLONG(IPropertyBag *propBag, LPCWSTR propName, ULONGLONG value)
{
    VARIANT var;

    V_VT(&var) = VT_UI8;
    V_UI8(&var) = value;
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_WriteBSTR(IPropertyBag *propBag, LPCWSTR propName, BSTR value)
{
    VARIANT var;

    V_VT(&var) = VT_BSTR;
    V_BSTR(&var) = value;
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_WriteStr(IPropertyBag *propBag, LPCWSTR propName, LPCWSTR value)
{
    HRESULT hr;
    BSTR str;

    if (!propBag || !propName || !value)
        return E_INVALIDARG;
    str = SysAllocString(value);
    if (!str)
        return E_OUTOFMEMORY;
    hr = PSPropertyBag_WriteBSTR(propBag, propName, str);
    SysFreeString(str);
    return hr;
}

HRESULT WINAPI PSPropertyBag_WriteGUID(IPropertyBag *propBag, LPCWSTR propName, const GUID *value)
{
    WCHAR Text[39];

    if (!value)
        return E_INVALIDARG;
    StringFromGUID2(value, Text, ARRAYSIZE(Text));
    return PSPropertyBag_WriteStr(propBag, propName, Text);
}

HRESULT WINAPI PSPropertyBag_WriteUnknown(IPropertyBag *propBag, LPCWSTR propName, IUnknown *punk)
{
    VARIANT var;

    if (!punk)
        return E_INVALIDARG;
    V_VT(&var) = VT_UNKNOWN;
    V_UNKNOWN(&var) = punk;
    return WriteValue(propBag, propName, &var);
}

HRESULT WINAPI PSPropertyBag_WriteStream(IPropertyBag *propBag, LPCWSTR propName, IStream *value)
{
    return PSPropertyBag_WriteUnknown(propBag, propName, (IUnknown *)value);
}

HRESULT WINAPI PSPropertyBag_WritePOINTL(IPropertyBag *propBag, LPCWSTR propName, const POINTL *value)
{
    if (!value)
        return E_INVALIDARG;
    return WriteMembers(propBag, propName, PointMembers, ARRAYSIZE(PointMembers), (const LONG *)value);
}

HRESULT WINAPI PSPropertyBag_WritePOINTS(IPropertyBag *propBag, LPCWSTR propName, const POINTS *value)
{
    LONG Values[ARRAYSIZE(PointMembers)];

    if (!value)
        return E_INVALIDARG;
    Values[0] = value->x;
    Values[1] = value->y;
    return WriteMembers(propBag, propName, PointMembers, ARRAYSIZE(PointMembers), Values);
}

HRESULT WINAPI PSPropertyBag_WriteRECTL(IPropertyBag *propBag, LPCWSTR propName, const RECTL *value)
{
    if (!value)
        return E_INVALIDARG;
    return WriteMembers(propBag, propName, RectMembers, ARRAYSIZE(RectMembers), (const LONG *)value);
}

HRESULT WINAPI PSPropertyBag_WritePropertyKey(IPropertyBag *propBag, LPCWSTR propName, REFPROPERTYKEY value)
{
    WCHAR Name[MAX_PATH];
    HRESULT hr;

    if (!value)
        return E_INVALIDARG;
    hr = StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s:FMTID", propName);
    if (SUCCEEDED(hr))
        hr = PSPropertyBag_WriteGUID(propBag, Name, &value->fmtid);
    if (SUCCEEDED(hr))
        hr = StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s:PID", propName);
    if (SUCCEEDED(hr))
        hr = PSPropertyBag_WriteDWORD(propBag, Name, value->pid);
    return hr;
}
