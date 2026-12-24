/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Value methods of the registry class StdRegProv
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <wchar.h>
#include <assert.h>
#include "wbemprox_private.h"
#include "wmirepo.h"

#define WMI_REGISTRY_NO_VALUE 1

typedef struct _WMI_REGISTRY_TARGET
{
    HKEY Root;
    REGSAM View;
    VARIANT SubKey;
    VARIANT Name;
} WMI_REGISTRY_TARGET;

typedef HRESULT (*WMI_REGISTRY_DECODE)(DWORD Type, const BYTE *Data, DWORD Size, VARIANT *Value);
typedef HRESULT (*WMI_REGISTRY_ENCODE)(VARIANT *Value, BYTE **Data, DWORD *Size);

static const WCHAR *
WmiVariantText(const VARIANT *Value)
{
    return V_VT(Value) == VT_BSTR ? V_BSTR(Value) : NULL;
}

static void
WmiRegistryTargetFree(WMI_REGISTRY_TARGET *Target)
{
    VariantClear(&Target->SubKey);
    VariantClear(&Target->Name);
}

static HRESULT
WmiRegistryTarget(IWbemClassObject *In, IWbemContext *Context, BOOL Named, WMI_REGISTRY_TARGET *Target)
{
    VARIANT Root;
    HRESULT hr;

    memset(Target, 0, sizeof(*Target));
    VariantInit(&Target->SubKey);
    VariantInit(&Target->Name);
    if (!In)
        return WBEM_E_INVALID_METHOD_PARAMETERS;
    VariantInit(&Root);
    hr = IWbemClassObject_Get(In, L"hDefKey", 0, &Root, NULL, NULL);
    if (SUCCEEDED(hr))
        hr = IWbemClassObject_Get(In, L"sSubKeyName", 0, &Target->SubKey, NULL, NULL);
    if (SUCCEEDED(hr) && Named)
        hr = IWbemClassObject_Get(In, L"sValueName", 0, &Target->Name, NULL, NULL);
    if (SUCCEEDED(hr) && (V_VT(&Root) != VT_I4 || !WmiVariantText(&Target->SubKey)))
        hr = WBEM_E_INVALID_PARAMETER;
    if (SUCCEEDED(hr))
    {
        Target->Root = (HKEY)(LONG_PTR)V_I4(&Root);
        Target->View = get_access_mask(Context);
    }
    else
    {
        WmiRegistryTargetFree(Target);
    }
    VariantClear(&Root);
    return hr;
}

static HRESULT
WmiRegistryResult(const WCHAR *Method, LONG Status, const WCHAR *Name, VARIANT *Value, IWbemClassObject **Out)
{
    IWbemClassObject *Result;
    VARIANT Return;
    HRESULT hr;

    if (!Out)
        return S_OK;
    hr = WmiCreateMethodResult(WBEMPROX_NAMESPACE_CIMV2, L"StdRegProv", Method, &Result);
    if (FAILED(hr))
        return hr;
    V_VT(&Return) = VT_I4;
    V_I4(&Return) = Status;
    hr = IWbemClassObject_Put(Result, L"ReturnValue", 0, &Return, 0);
    if (SUCCEEDED(hr) && Name && V_VT(Value) != VT_EMPTY)
        hr = IWbemClassObject_Put(Result, Name, 0, Value, 0);
    if (FAILED(hr))
    {
        IWbemClassObject_Release(Result);
        return hr;
    }
    *Out = Result;
    return S_OK;
}

static LONG
WmiRegistryRead(HKEY Key, const WCHAR *Name, DWORD *Type, BYTE **Data, DWORD *Size)
{
    LONG Status;

    *Data = NULL;
    *Size = 0;
    Status = RegQueryValueExW(Key, Name, NULL, Type, NULL, Size);
    while (Status == ERROR_SUCCESS)
    {
        BYTE *Grown = realloc(*Data, *Size + 1);

        if (!Grown)
        {
            Status = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        *Data = Grown;
        Status = RegQueryValueExW(Key, Name, NULL, Type, *Data, Size);
        if (Status == ERROR_SUCCESS)
            return ERROR_SUCCESS;
        if (Status == ERROR_MORE_DATA)
            Status = ERROR_SUCCESS;
    }
    free(*Data);
    *Data = NULL;
    return Status;
}

static HRESULT
WmiRegistryGet(IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out, const WCHAR *Method,
               const WCHAR *Output, LONG Missing, WMI_REGISTRY_DECODE Decode)
{
    WMI_REGISTRY_TARGET Target;
    DWORD Type = REG_NONE, Size;
    VARIANT Value;
    LONG Status;
    HRESULT hr;
    BYTE *Data;
    HKEY Key;

    hr = WmiRegistryTarget(In, Context, TRUE, &Target);
    if (FAILED(hr))
        return hr;
    VariantInit(&Value);
    Status = RegOpenKeyExW(Target.Root, V_BSTR(&Target.SubKey), 0, KEY_QUERY_VALUE | Target.View, &Key);
    if (Status == ERROR_SUCCESS)
    {
        Status = WmiRegistryRead(Key, WmiVariantText(&Target.Name), &Type, &Data, &Size);
        if (Status == ERROR_SUCCESS)
        {
            hr = Decode(Type, Data, Size, &Value);
            free(Data);
        }
        else if (Status == ERROR_FILE_NOT_FOUND)
        {
            Status = Missing;
        }
        RegCloseKey(Key);
    }
    if (hr == WBEM_E_TYPE_MISMATCH)
    {
        Status = hr;
        hr = S_OK;
    }
    if (SUCCEEDED(hr))
        hr = WmiRegistryResult(Method, Status, Output, &Value, Out);
    VariantClear(&Value);
    WmiRegistryTargetFree(&Target);
    return hr;
}

static HRESULT
WmiRegistrySet(IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out, const WCHAR *Method,
               const WCHAR *Input, DWORD Type, WMI_REGISTRY_ENCODE Encode)
{
    WMI_REGISTRY_TARGET Target;
    BYTE *Data = NULL;
    DWORD Size = 0;
    VARIANT Value;
    LONG Status;
    HRESULT hr;
    HKEY Key;

    hr = WmiRegistryTarget(In, Context, TRUE, &Target);
    if (FAILED(hr))
        return hr;
    VariantInit(&Value);
    hr = IWbemClassObject_Get(In, Input, 0, &Value, NULL, NULL);
    /* TODO: a value that is not given takes the default of the method parameter */
    if (SUCCEEDED(hr))
        hr = Encode(&Value, &Data, &Size);
    if (SUCCEEDED(hr))
    {
        Status = RegOpenKeyExW(Target.Root, V_BSTR(&Target.SubKey), 0, KEY_SET_VALUE | Target.View, &Key);
        if (Status == ERROR_SUCCESS)
        {
            Status = RegSetValueExW(Key, WmiVariantText(&Target.Name), 0, Type, Data, Size);
            RegCloseKey(Key);
        }
        hr = WmiRegistryResult(Method, Status, NULL, NULL, Out);
    }
    free(Data);
    VariantClear(&Value);
    WmiRegistryTargetFree(&Target);
    return hr;
}

static HRESULT
WmiDecodeDword(DWORD Type, const BYTE *Data, DWORD Size, VARIANT *Value)
{
    if (Type != REG_DWORD)
        return WBEM_E_TYPE_MISMATCH;
    V_VT(Value) = VT_I4;
    V_I4(Value) = 0;
    memcpy(&V_I4(Value), Data, min(Size, sizeof(V_I4(Value))));
    return S_OK;
}

static HRESULT
WmiDecodeQword(DWORD Type, const BYTE *Data, DWORD Size, VARIANT *Value)
{
    ULONGLONG Number = 0;
    WCHAR Text[21];

    if (Type != REG_QWORD)
        return WBEM_E_TYPE_MISMATCH;
    memcpy(&Number, Data, min(Size, sizeof(Number)));
    _ui64tow(Number, Text, 10);
    if (!(V_BSTR(Value) = SysAllocString(Text)))
        return WBEM_E_OUT_OF_MEMORY;
    V_VT(Value) = VT_BSTR;
    return S_OK;
}

static HRESULT
WmiDecodeString(DWORD Type, const BYTE *Data, DWORD Size, VARIANT *Value)
{
    SIZE_T Length = Size / sizeof(WCHAR);
    WCHAR *Expanded;
    DWORD Needed;
    BSTR Text;

    if (Type != REG_SZ && Type != REG_EXPAND_SZ)
        return WBEM_E_TYPE_MISMATCH;
    Text = SysAllocStringLen(NULL, (UINT)Length);
    if (!Text)
        return WBEM_E_OUT_OF_MEMORY;
    memcpy(Text, Data, Length * sizeof(WCHAR));
    V_VT(Value) = VT_BSTR;
    V_BSTR(Value) = SysAllocString(Text);
    if (Type == REG_EXPAND_SZ && (Needed = ExpandEnvironmentStringsW(Text, NULL, 0)) &&
        (Expanded = malloc(Needed * sizeof(WCHAR))))
    {
        if (ExpandEnvironmentStringsW(Text, Expanded, Needed) == Needed)
        {
            SysFreeString(V_BSTR(Value));
            V_BSTR(Value) = SysAllocString(Expanded);
        }
        free(Expanded);
    }
    SysFreeString(Text);
    if (V_BSTR(Value))
        return S_OK;
    V_VT(Value) = VT_EMPTY;
    return WBEM_E_OUT_OF_MEMORY;
}

static ULONG
WmiMultiStringNext(const WCHAR *Text, ULONG Length, ULONG *Offset, ULONG *Start)
{
    ULONG Count = 0;

    *Start = *Offset;
    while (*Offset < Length && Text[*Offset])
    {
        ++*Offset;
        ++Count;
    }
    ++*Offset;
    return Count;
}

static HRESULT
WmiDecodeMultiString(DWORD Type, const BYTE *Data, DWORD Size, VARIANT *Value)
{
    const WCHAR *Text = (const WCHAR *)Data;
    ULONG Length = Size / sizeof(WCHAR), Offset = 0, Start, Count = 0;
    SAFEARRAY *Array;
    HRESULT hr = S_OK;
    LONG Index;

    if (Type != REG_MULTI_SZ)
        return WBEM_E_TYPE_MISMATCH;
    while (WmiMultiStringNext(Text, Length, &Offset, &Start))
        Count++;
    if (!Count)
        return S_OK;
    if (!(Array = SafeArrayCreateVector(VT_BSTR, 0, Count)))
        return WBEM_E_OUT_OF_MEMORY;
    Offset = 0;
    for (Index = 0; SUCCEEDED(hr) && Index < (LONG)Count; Index++)
    {
        ULONG Part = WmiMultiStringNext(Text, Length, &Offset, &Start);
        BSTR Item = SysAllocStringLen(Text + Start, Part);

        assert(Part != 0);
        assert(Start + Part <= Length);
        hr = Item ? SafeArrayPutElement(Array, &Index, Item) : WBEM_E_OUT_OF_MEMORY;
        SysFreeString(Item);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(Array);
        return hr;
    }
    V_VT(Value) = VT_ARRAY | VT_BSTR;
    V_ARRAY(Value) = Array;
    return S_OK;
}

static HRESULT
WmiDecodeBinary(DWORD Type, const BYTE *Data, DWORD Size, VARIANT *Value)
{
    SAFEARRAY *Array;
    void *Target;
    HRESULT hr;

    if (Type != REG_BINARY)
        return WBEM_E_TYPE_MISMATCH;
    if (!(Array = SafeArrayCreateVector(VT_UI1, 0, Size)))
        return WBEM_E_OUT_OF_MEMORY;
    hr = SafeArrayAccessData(Array, &Target);
    if (FAILED(hr))
    {
        SafeArrayDestroy(Array);
        return hr;
    }
    memcpy(Target, Data, Size);
    SafeArrayUnaccessData(Array);
    V_VT(Value) = VT_ARRAY | VT_UI1;
    V_ARRAY(Value) = Array;
    return S_OK;
}

static HRESULT
WmiEncodeCopy(const void *Source, SIZE_T Length, BYTE **Data, DWORD *Size)
{
    if (!(*Data = malloc(Length + 1)))
        return WBEM_E_OUT_OF_MEMORY;
    memcpy(*Data, Source, Length);
    *Size = (DWORD)Length;
    return S_OK;
}

static HRESULT
WmiEncodeDword(VARIANT *Value, BYTE **Data, DWORD *Size)
{
    if (V_VT(Value) != VT_I4)
        return WBEM_E_INVALID_PARAMETER;
    return WmiEncodeCopy(&V_I4(Value), sizeof(V_I4(Value)), Data, Size);
}

static HRESULT
WmiEncodeQword(VARIANT *Value, BYTE **Data, DWORD *Size)
{
    ULONGLONG Number;

    if (!WmiVariantText(Value))
        return WBEM_E_INVALID_PARAMETER;
    Number = _wcstoui64(V_BSTR(Value), NULL, 10);
    return WmiEncodeCopy(&Number, sizeof(Number), Data, Size);
}

static HRESULT
WmiEncodeString(VARIANT *Value, BYTE **Data, DWORD *Size)
{
    if (!WmiVariantText(Value))
        return WBEM_E_INVALID_PARAMETER;
    return WmiEncodeCopy(V_BSTR(Value), (wcslen(V_BSTR(Value)) + 1) * sizeof(WCHAR), Data, Size);
}

static HRESULT
WmiEncodeMultiString(VARIANT *Value, BYTE **Data, DWORD *Size)
{
    LONG Lower, Upper, Index;
    SIZE_T Length = 1, Offset = 0;
    BSTR *Items;
    WCHAR *Text;
    HRESULT hr;

    if (V_VT(Value) != (VT_ARRAY | VT_BSTR))
        return WBEM_E_INVALID_PARAMETER;
    hr = SafeArrayGetLBound(V_ARRAY(Value), 1, &Lower);
    if (SUCCEEDED(hr))
        hr = SafeArrayGetUBound(V_ARRAY(Value), 1, &Upper);
    if (SUCCEEDED(hr))
        hr = SafeArrayAccessData(V_ARRAY(Value), (void **)&Items);
    if (FAILED(hr))
        return hr;
    for (Index = 0; Index <= Upper - Lower; Index++)
        Length += SysStringLen(Items[Index]) + 1;
    Text = calloc(Length, sizeof(WCHAR));
    for (Index = 0; Text && Index <= Upper - Lower; Index++)
    {
        SIZE_T Part = SysStringLen(Items[Index]);

        assert(Offset + Part + 1 < Length);
        memcpy(Text + Offset, Items[Index], Part * sizeof(WCHAR));
        Offset += Part + 1;
    }
    SafeArrayUnaccessData(V_ARRAY(Value));
    if (!Text)
        return WBEM_E_OUT_OF_MEMORY;
    *Data = (BYTE *)Text;
    *Size = (DWORD)(Length * sizeof(WCHAR));
    return S_OK;
}

static HRESULT
WmiEncodeBinary(VARIANT *Value, BYTE **Data, DWORD *Size)
{
    LONG Lower, Upper;
    void *Source;
    HRESULT hr;

    if (V_VT(Value) != (VT_ARRAY | VT_UI1))
        return WBEM_E_INVALID_PARAMETER;
    hr = SafeArrayGetLBound(V_ARRAY(Value), 1, &Lower);
    if (SUCCEEDED(hr))
        hr = SafeArrayGetUBound(V_ARRAY(Value), 1, &Upper);
    if (SUCCEEDED(hr))
        hr = SafeArrayAccessData(V_ARRAY(Value), &Source);
    if (FAILED(hr))
        return hr;
    assert(Upper >= Lower - 1);
    hr = WmiEncodeCopy(Source, (SIZE_T)(Upper - Lower + 1), Data, Size);
    SafeArrayUnaccessData(V_ARRAY(Value));
    return hr;
}

HRESULT
reg_get_dwordvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistryGet(Context, In, Out, L"GetDWORDValue", L"uValue", WMI_REGISTRY_NO_VALUE, WmiDecodeDword);
}

HRESULT
reg_get_qwordvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistryGet(Context, In, Out, L"GetQWORDValue", L"uValue", WMI_REGISTRY_NO_VALUE, WmiDecodeQword);
}

HRESULT
reg_get_stringvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistryGet(Context, In, Out, L"GetStringValue", L"sValue", WMI_REGISTRY_NO_VALUE, WmiDecodeString);
}

HRESULT
reg_get_expandedstringvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In,
                            IWbemClassObject **Out)
{
    return WmiRegistryGet(Context, In, Out, L"GetExpandedStringValue", L"sValue", WMI_REGISTRY_NO_VALUE,
                          WmiDecodeString);
}

HRESULT
reg_get_multistringvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistryGet(Context, In, Out, L"GetMultiStringValue", L"sValue", ERROR_FILE_NOT_FOUND,
                          WmiDecodeMultiString);
}

HRESULT
reg_get_binaryvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistryGet(Context, In, Out, L"GetBinaryValue", L"uValue", WMI_REGISTRY_NO_VALUE, WmiDecodeBinary);
}

HRESULT
reg_set_dwordvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistrySet(Context, In, Out, L"SetDWORDValue", L"uValue", REG_DWORD, WmiEncodeDword);
}

HRESULT
reg_set_qwordvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistrySet(Context, In, Out, L"SetQWORDValue", L"uValue", REG_QWORD, WmiEncodeQword);
}

HRESULT
reg_set_stringvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistrySet(Context, In, Out, L"SetStringValue", L"sValue", REG_SZ, WmiEncodeString);
}

HRESULT
reg_set_expandedstringvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In,
                            IWbemClassObject **Out)
{
    return WmiRegistrySet(Context, In, Out, L"SetExpandedStringValue", L"sValue", REG_EXPAND_SZ, WmiEncodeString);
}

HRESULT
reg_set_multistringvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistrySet(Context, In, Out, L"SetMultiStringValue", L"sValue", REG_MULTI_SZ, WmiEncodeMultiString);
}

HRESULT
reg_set_binaryvalue(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    return WmiRegistrySet(Context, In, Out, L"SetBinaryValue", L"uValue", REG_BINARY, WmiEncodeBinary);
}

HRESULT
reg_delete_value(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    WMI_REGISTRY_TARGET Target;
    LONG Status;
    HRESULT hr;
    HKEY Key;

    hr = WmiRegistryTarget(In, Context, TRUE, &Target);
    if (FAILED(hr))
        return hr;
    Status = RegOpenKeyExW(Target.Root, V_BSTR(&Target.SubKey), 0, KEY_SET_VALUE | Target.View, &Key);
    if (Status == ERROR_SUCCESS)
    {
        Status = RegDeleteValueW(Key, WmiVariantText(&Target.Name));
        RegCloseKey(Key);
    }
    WmiRegistryTargetFree(&Target);
    return WmiRegistryResult(L"DeleteValue", Status, NULL, NULL, Out);
}

HRESULT
reg_check_access(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *In, IWbemClassObject **Out)
{
    WMI_REGISTRY_TARGET Target;
    VARIANT Required, Granted;
    LONG Status;
    HRESULT hr;
    HKEY Key;

    hr = WmiRegistryTarget(In, Context, FALSE, &Target);
    if (FAILED(hr))
        return hr;
    VariantInit(&Required);
    hr = IWbemClassObject_Get(In, L"uRequired", 0, &Required, NULL, NULL);
    if (SUCCEEDED(hr) && V_VT(&Required) != VT_I4)
        hr = WBEM_E_INVALID_PARAMETER;
    if (SUCCEEDED(hr))
    {
        Status = RegOpenKeyExW(Target.Root, V_BSTR(&Target.SubKey), 0, (REGSAM)V_I4(&Required) | Target.View, &Key);
        if (Status == ERROR_SUCCESS)
            RegCloseKey(Key);
        V_VT(&Granted) = VT_BOOL;
        V_BOOL(&Granted) = Status == ERROR_SUCCESS ? VARIANT_TRUE : VARIANT_FALSE;
        hr = WmiRegistryResult(L"CheckAccess", Status, L"bGranted", &Granted, Out);
    }
    VariantClear(&Required);
    WmiRegistryTargetFree(&Target);
    return hr;
}
