/*
 * PROJECT:     LiberNT Property System
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     PROPVARIANT and VARIANT element, default and array helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <stdarg.h>
#include <wctype.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "oleauto.h"
#include "propvarutil.h"

static ULONG ElementSize(VARTYPE Type)
{
    switch (Type)
    {
    case VT_I1: case VT_UI1: return 1;
    case VT_I2: case VT_UI2: case VT_BOOL: return 2;
    case VT_I4: case VT_UI4: case VT_R4: case VT_INT: case VT_UINT: case VT_ERROR: return 4;
    case VT_I8: case VT_UI8: case VT_R8: case VT_CY: case VT_DATE: case VT_FILETIME: return 8;
    case VT_LPWSTR: case VT_LPSTR: case VT_BSTR: case VT_CLSID: return sizeof(void *);
    case VT_VARIANT: return sizeof(PROPVARIANT);
    default: return 0;
    }
}

static ULONG ArrayElementCount(SAFEARRAY *Array)
{
    ULONG Count = 1;
    UINT Dim;

    if (!Array || !SafeArrayGetDim(Array))
        return 0;
    for (Dim = 0; Dim < SafeArrayGetDim(Array); Dim++)
        Count *= Array->rgsabound[Dim].cElements;
    return Count;
}

static const void *ElementAddress(const PROPVARIANT *Value, VARTYPE Type, ULONG Index)
{
    ULONG Size = ElementSize(Type);

    if (!Size)
        return NULL;
    if (Value->vt == Type)
        return Index ? NULL : (const void *)&Value->cVal;
    if (Value->vt == (VT_VECTOR | Type))
        return Index < Value->cac.cElems ? (const BYTE *)Value->cac.pElems + Index * Size : NULL;
    if (Value->vt == (VT_ARRAY | Type) && Index < ArrayElementCount(Value->parray) &&
        SafeArrayGetElemsize(Value->parray) == Size)
        return (const BYTE *)Value->parray->pvData + Index * Size;
    return NULL;
}

ULONG WINAPI PropVariantGetElementCount(REFPROPVARIANT Value)
{
    if (Value->vt == VT_EMPTY || Value->vt == VT_NULL)
        return 0;
    if (Value->vt & VT_VECTOR)
        return Value->cac.cElems;
    if (Value->vt & VT_ARRAY)
        return ArrayElementCount(Value->parray);
    return 1;
}

#define ELEMENT_GETTER(Name, Type, CType)                                         \
HRESULT WINAPI PropVariantGet##Name##Elem(REFPROPVARIANT Value, ULONG Index, CType *Out) \
{                                                                                 \
    const void *Element = ElementAddress(Value, Type, Index);                    \
                                                                                  \
    if (!Element)                                                                 \
    {                                                                             \
        memset(Out, 0, sizeof(*Out));                                             \
        return E_INVALIDARG;                                                      \
    }                                                                             \
    memcpy(Out, Element, sizeof(*Out));                                           \
    return S_OK;                                                                  \
}

ELEMENT_GETTER(Int16, VT_I2, SHORT)
ELEMENT_GETTER(UInt16, VT_UI2, USHORT)
ELEMENT_GETTER(Int32, VT_I4, LONG)
ELEMENT_GETTER(UInt32, VT_UI4, ULONG)
ELEMENT_GETTER(Int64, VT_I8, LONGLONG)
ELEMENT_GETTER(UInt64, VT_UI8, ULONGLONG)
ELEMENT_GETTER(Double, VT_R8, DOUBLE)
ELEMENT_GETTER(FileTime, VT_FILETIME, FILETIME)

HRESULT WINAPI PropVariantGetBooleanElem(REFPROPVARIANT Value, ULONG Index, BOOL *Out)
{
    const VARIANT_BOOL *Element = ElementAddress(Value, VT_BOOL, Index);

    if (!Element)
        return E_INVALIDARG;
    *Out = *Element != VARIANT_FALSE;
    return S_OK;
}

static HRESULT CopyElement(VARTYPE Type, const void *Element, PROPVARIANT *Out)
{
    PROPVARIANT Scalar;

    if (Type == VT_VARIANT)
        return PropVariantCopy(Out, Element);
    PropVariantInit(&Scalar);
    Scalar.vt = Type;
    memcpy(&Scalar.cVal, Element, ElementSize(Type));
    if (Type == VT_BSTR)
        return PropVariantChangeType(Out, &Scalar, 0, VT_LPWSTR);
    return PropVariantCopy(Out, &Scalar);
}

HRESULT WINAPI InitPropVariantFromPropVariantVectorElem(REFPROPVARIANT Value, ULONG Index, PROPVARIANT *Out)
{
    VARTYPE Type = Value->vt & VT_TYPEMASK;
    const void *Element;
    HRESULT hr;

    PropVariantInit(Out);
    if (Value->vt == VT_EMPTY || Value->vt == VT_NULL || !(Element = ElementAddress(Value, Type, Index)))
        return E_INVALIDARG;
    if (FAILED(hr = CopyElement(Type, Element, Out)))
        PropVariantInit(Out);
    return hr;
}

HRESULT WINAPI InitPropVariantVectorFromPropVariant(REFPROPVARIANT Value, PROPVARIANT *Out)
{
    VARTYPE Type = Value->vt == VT_BSTR ? VT_LPWSTR : Value->vt;

    PropVariantInit(Out);
    if (Value->vt == VT_EMPTY || Value->vt == VT_NULL || (Value->vt & (VT_VECTOR | VT_ARRAY | VT_BYREF)))
        return E_FAIL;
    return PropVariantChangeType(Out, Value, 0, VT_VECTOR | Type);
}

HRESULT WINAPI InitPropVariantFromStringAsVector(PCWSTR Text, PROPVARIANT *Out)
{
    LPWSTR *Items = NULL, *Grown;
    PCWSTR Start, End, Next;
    ULONG Count = 0, Length;

    PropVariantInit(Out);
    if (!Text)
        return S_OK;
    for (Start = Text; ; Start = Next + 1)
    {
        if (!(Next = wcschr(Start, L';')))
            Next = Start + wcslen(Start);
        for (End = Next; Start < End && iswspace(*Start); Start++)
            ;
        while (End > Start && iswspace(End[-1]))
            End--;
        if (End > Start)
        {
            Length = (ULONG)(End - Start);
            if (!(Grown = CoTaskMemRealloc(Items, (Count + 1) * sizeof(*Items))) ||
                !(Grown[Count] = CoTaskMemAlloc((Length + 1) * sizeof(WCHAR))))
            {
                if (Grown)
                    Items = Grown;
                while (Count)
                    CoTaskMemFree(Items[--Count]);
                CoTaskMemFree(Items);
                return E_OUTOFMEMORY;
            }
            Items = Grown;
            memcpy(Items[Count], Start, Length * sizeof(WCHAR));
            Items[Count++][Length] = 0;
        }
        if (!*Next)
            break;
    }
    Out->vt = VT_VECTOR | VT_LPWSTR;
    Out->calpwstr.cElems = Count;
    Out->calpwstr.pElems = Items;
    return S_OK;
}

#define PROPVARIANT_DEFAULT(Name, CType)                                          \
CType WINAPI PropVariantTo##Name##WithDefault(REFPROPVARIANT Value, CType Default) \
{                                                                                 \
    CType Result;                                                                 \
                                                                                  \
    if (Value->vt == VT_EMPTY || FAILED(PropVariantTo##Name(Value, &Result)))    \
        return Default;                                                           \
    return Result;                                                                \
}

PROPVARIANT_DEFAULT(Boolean, BOOL)
PROPVARIANT_DEFAULT(Int16, SHORT)
PROPVARIANT_DEFAULT(UInt16, USHORT)
PROPVARIANT_DEFAULT(Int32, LONG)
PROPVARIANT_DEFAULT(Int64, LONGLONG)
PROPVARIANT_DEFAULT(UInt64, ULONGLONG)
PROPVARIANT_DEFAULT(Double, DOUBLE)

static HRESULT VariantAsPropVariant(const VARIANT *Variant, VARIANT *Copy, const PROPVARIANT **Value)
{
    HRESULT hr;

    VariantInit(Copy);
    if (!(V_VT(Variant) & VT_BYREF))
    {
        *Value = (const PROPVARIANT *)Variant;
        return S_OK;
    }
    if (FAILED(hr = VariantCopyInd(Copy, Variant)))
        return hr;
    *Value = (const PROPVARIANT *)Copy;
    return S_OK;
}

#define VARIANT_GETTER(Name, CType)                                               \
HRESULT WINAPI VariantTo##Name(REFVARIANT Variant, CType *Out)                    \
{                                                                                 \
    const PROPVARIANT *Value;                                                     \
    VARIANT Copy;                                                                 \
    HRESULT hr;                                                                   \
                                                                                  \
    if (FAILED(hr = VariantAsPropVariant(Variant, &Copy, &Value)))               \
    {                                                                             \
        memset(Out, 0, sizeof(*Out));                                             \
        return hr;                                                                \
    }                                                                             \
    hr = PropVariantTo##Name(Value, Out);                                         \
    VariantClear(&Copy);                                                          \
    return hr;                                                                    \
}                                                                                 \
                                                                                  \
CType WINAPI VariantTo##Name##WithDefault(REFVARIANT Variant, CType Default)      \
{                                                                                 \
    CType Result;                                                                 \
                                                                                  \
    if (V_VT(Variant) == VT_EMPTY || FAILED(VariantTo##Name(Variant, &Result)))   \
        return Default;                                                           \
    return Result;                                                                \
}

VARIANT_GETTER(Boolean, BOOL)
VARIANT_GETTER(Int16, SHORT)
VARIANT_GETTER(UInt16, USHORT)
VARIANT_GETTER(Int32, LONG)
VARIANT_GETTER(UInt32, ULONG)
VARIANT_GETTER(Int64, LONGLONG)
VARIANT_GETTER(UInt64, ULONGLONG)
VARIANT_GETTER(Double, DOUBLE)

static HRESULT CreateArray(VARTYPE Type, ULONG Count, VARIANT *Out, void **Data)
{
    SAFEARRAY *Array;

    VariantInit(Out);
    if (!(Array = SafeArrayCreateVector(Type, 0, Count)))
        return E_OUTOFMEMORY;
    if (FAILED(SafeArrayAccessData(Array, Data)))
    {
        SafeArrayDestroy(Array);
        return E_OUTOFMEMORY;
    }
    V_VT(Out) = VT_ARRAY | Type;
    V_ARRAY(Out) = Array;
    return S_OK;
}

static HRESULT InitArray(VARTYPE Type, const void *Values, ULONG Count, ULONG Size, VARIANT *Out)
{
    HRESULT hr;
    void *Data;

    if (FAILED(hr = CreateArray(Type, Count, Out, &Data)))
        return hr;
    if (Count)
        memcpy(Data, Values, Count * Size);
    SafeArrayUnaccessData(V_ARRAY(Out));
    return S_OK;
}

HRESULT WINAPI InitVariantFromInt16Array(const SHORT *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_I2, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromUInt16Array(const USHORT *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_UI2, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromInt32Array(const LONG *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_I4, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromUInt32Array(const ULONG *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_UI4, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromInt64Array(const LONGLONG *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_I8, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromUInt64Array(const ULONGLONG *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_UI8, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromDoubleArray(const DOUBLE *Values, ULONG Count, VARIANT *Out)
{
    return InitArray(VT_R8, Values, Count, sizeof(*Values), Out);
}

HRESULT WINAPI InitVariantFromBooleanArray(const BOOL *Values, ULONG Count, VARIANT *Out)
{
    VARIANT_BOOL *Data;
    HRESULT hr;
    ULONG Index;

    if (FAILED(hr = CreateArray(VT_BOOL, Count, Out, (void **)&Data)))
        return hr;
    for (Index = 0; Index < Count; Index++)
        Data[Index] = Values[Index] ? VARIANT_TRUE : VARIANT_FALSE;
    SafeArrayUnaccessData(V_ARRAY(Out));
    return S_OK;
}

HRESULT WINAPI InitVariantFromFileTimeArray(const FILETIME *Values, ULONG Count, VARIANT *Out)
{
    SYSTEMTIME Time;
    DATE *Data;
    HRESULT hr;
    ULONG Index;

    if (FAILED(hr = CreateArray(VT_DATE, Count, Out, (void **)&Data)))
        return hr;
    for (Index = 0; Index < Count && SUCCEEDED(hr); Index++)
    {
        if (!Values[Index].dwLowDateTime && !Values[Index].dwHighDateTime)
            Data[Index] = 0;
        else if (!FileTimeToSystemTime(&Values[Index], &Time) || !SystemTimeToVariantTime(&Time, &Data[Index]))
            hr = E_FAIL;
    }
    SafeArrayUnaccessData(V_ARRAY(Out));
    if (FAILED(hr))
        VariantClear(Out);
    return hr;
}

HRESULT WINAPI InitVariantFromStringArray(PCWSTR *Values, ULONG Count, VARIANT *Out)
{
    HRESULT hr;
    BSTR *Data;
    ULONG Index;

    if (FAILED(hr = CreateArray(VT_BSTR, Count, Out, (void **)&Data)))
        return hr;
    for (Index = 0; Index < Count && SUCCEEDED(hr); Index++)
    {
        if (!(Data[Index] = SysAllocString(Values[Index] ? Values[Index] : L"")))
            hr = E_OUTOFMEMORY;
    }
    SafeArrayUnaccessData(V_ARRAY(Out));
    if (FAILED(hr))
        VariantClear(Out);
    return hr;
}

HRESULT WINAPI InitVariantFromVariantArrayElem(REFVARIANT Variant, ULONG Index, VARIANT *Out)
{
    VARTYPE Type = V_VT(Variant) & VT_TYPEMASK;
    LONG Position;
    HRESULT hr;

    VariantInit(Out);
    if (V_VT(Variant) & VT_ARRAY)
    {
        if ((V_VT(Variant) & VT_BYREF) || Type == VT_VARIANT || !ElementSize(Type) ||
            SafeArrayGetDim(V_ARRAY(Variant)) != 1 || Index >= ArrayElementCount(V_ARRAY(Variant)))
            return E_INVALIDARG;
        Position = V_ARRAY(Variant)->rgsabound[0].lLbound + (LONG)Index;
        if (FAILED(hr = SafeArrayGetElement(V_ARRAY(Variant), &Position, &V_UI1(Out))))
            return hr;
        V_VT(Out) = Type;
        return S_OK;
    }
    if (Index || V_VT(Variant) == VT_EMPTY || V_VT(Variant) == VT_NULL || (V_VT(Variant) & VT_BYREF))
        return E_INVALIDARG;
    if (FAILED(hr = VariantCopy(Out, Variant)))
        VariantInit(Out);
    return hr;
}
