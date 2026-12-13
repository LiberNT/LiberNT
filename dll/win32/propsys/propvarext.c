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
#include "winuser.h"
#include "shlobj.h"
#include "shlwapi.h"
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

#define AS_IS(Value) (Value)
#define AS_BOOL(Value) ((Value) != VARIANT_FALSE)

#define PROPVARIANT_VECTOR(Name, Type, CType, Field, Convert)                                             \
HRESULT WINAPI PropVariantTo##Name##Vector(REFPROPVARIANT Value, CType *Buffer, ULONG Size, ULONG *Count) \
{                                                                                                \
    ULONG Index;                                                                                 \
                                                                                                 \
    *Count = 0;                                                                                  \
    if (Value->vt != (VT_VECTOR | Type))                                                         \
        return E_INVALIDARG;                                                                     \
    if (Value->Field.cElems > Size)                                                              \
        return TYPE_E_BUFFERTOOSMALL;                                                            \
    for (Index = 0; Index < Value->Field.cElems; Index++)                                        \
        Buffer[Index] = (CType)Convert(Value->Field.pElems[Index]);                                    \
    *Count = Value->Field.cElems;                                                                \
    return S_OK;                                                                                 \
}                                                                                                \
                                                                                                 \
HRESULT WINAPI PropVariantTo##Name##VectorAlloc(REFPROPVARIANT Value, CType **Buffer, ULONG *Count) \
{                                                                                                \
    ULONG Index, Elements;                                                                       \
                                                                                                 \
    *Buffer = NULL;                                                                              \
    *Count = 0;                                                                                  \
    if (Value->vt != (VT_VECTOR | Type))                                                         \
        return E_INVALIDARG;                                                                     \
    Elements = Value->Field.cElems;                                                              \
    if (!(*Buffer = CoTaskMemAlloc(max(Elements, 1) * sizeof(CType))))                           \
        return E_OUTOFMEMORY;                                                                    \
    for (Index = 0; Index < Elements; Index++)                                                   \
        (*Buffer)[Index] = (CType)Convert(Value->Field.pElems[Index]);                                    \
    *Count = Elements;                                                                           \
    return S_OK;                                                                                 \
}

PROPVARIANT_VECTOR(Int16, VT_I2, SHORT, cai, AS_IS)
PROPVARIANT_VECTOR(UInt16, VT_UI2, USHORT, caui, AS_IS)
PROPVARIANT_VECTOR(Int32, VT_I4, LONG, cal, AS_IS)
PROPVARIANT_VECTOR(Double, VT_R8, DOUBLE, cadbl, AS_IS)
PROPVARIANT_VECTOR(Boolean, VT_BOOL, BOOL, cabool, AS_BOOL)

#define PROPVARIANT_VECTOR_RAW(Name, Type, CType, Field)                                           \
HRESULT WINAPI PropVariantTo##Name##Vector(REFPROPVARIANT Value, CType *Buffer, ULONG Size, ULONG *Count) \
{                                                                                                \
    *Count = 0;                                                                                  \
    if (Value->vt != (VT_VECTOR | Type))                                                         \
        return E_INVALIDARG;                                                                     \
    if (Value->Field.cElems > Size)                                                              \
        return TYPE_E_BUFFERTOOSMALL;                                                            \
    memcpy(Buffer, Value->Field.pElems, Value->Field.cElems * sizeof(CType));                    \
    *Count = Value->Field.cElems;                                                                \
    return S_OK;                                                                                 \
}                                                                                                \
                                                                                                 \
HRESULT WINAPI PropVariantTo##Name##VectorAlloc(REFPROPVARIANT Value, CType **Buffer, ULONG *Count) \
{                                                                                                \
    *Buffer = NULL;                                                                              \
    *Count = 0;                                                                                  \
    if (Value->vt != (VT_VECTOR | Type))                                                         \
        return E_INVALIDARG;                                                                     \
    if (!(*Buffer = CoTaskMemAlloc(max(Value->Field.cElems, 1) * sizeof(CType))))                \
        return E_OUTOFMEMORY;                                                                    \
    memcpy(*Buffer, Value->Field.pElems, Value->Field.cElems * sizeof(CType));                   \
    *Count = Value->Field.cElems;                                                                \
    return S_OK;                                                                                 \
}

PROPVARIANT_VECTOR_RAW(UInt32, VT_UI4, ULONG, caul)
PROPVARIANT_VECTOR_RAW(Int64, VT_I8, LONGLONG, cah)
PROPVARIANT_VECTOR_RAW(UInt64, VT_UI8, ULONGLONG, cauh)
PROPVARIANT_VECTOR_RAW(FileTime, VT_FILETIME, FILETIME, cafiletime)

#define INIT_VECTOR(Name, Type, CType, Field, ElemType)                                            \
HRESULT WINAPI InitPropVariantFrom##Name##Vector(const CType *Values, ULONG Count, PROPVARIANT *Out) \
{                                                                                                \
    ULONG Index;                                                                                 \
                                                                                                 \
    PropVariantInit(Out);                                                                        \
    if (Count && !(Out->Field.pElems = CoTaskMemAlloc(Count * sizeof(ElemType))))                \
        return E_OUTOFMEMORY;                                                                    \
    for (Index = 0; Index < Count; Index++)                                                      \
        memcpy(&Out->Field.pElems[Index], &Values[Index], sizeof(ElemType));                     \
    Out->Field.cElems = Count;                                                                   \
    Out->vt = VT_VECTOR | Type;                                                                  \
    return S_OK;                                                                                 \
}

INIT_VECTOR(Int16, VT_I2, SHORT, cai, SHORT)
INIT_VECTOR(UInt16, VT_UI2, USHORT, caui, USHORT)
INIT_VECTOR(Int32, VT_I4, LONG, cal, LONG)
INIT_VECTOR(UInt32, VT_UI4, ULONG, caul, ULONG)
INIT_VECTOR(Int64, VT_I8, LONGLONG, cah, LARGE_INTEGER)
INIT_VECTOR(UInt64, VT_UI8, ULONGLONG, cauh, ULARGE_INTEGER)
INIT_VECTOR(Double, VT_R8, DOUBLE, cadbl, DOUBLE)
INIT_VECTOR(FileTime, VT_FILETIME, FILETIME, cafiletime, FILETIME)

HRESULT WINAPI InitPropVariantFromBooleanVector(const BOOL *Values, ULONG Count, PROPVARIANT *Out)
{
    ULONG Index;

    PropVariantInit(Out);
    if (Count && !(Out->cabool.pElems = CoTaskMemAlloc(Count * sizeof(VARIANT_BOOL))))
        return E_OUTOFMEMORY;
    for (Index = 0; Index < Count; Index++)
        Out->cabool.pElems[Index] = Values[Index] ? VARIANT_TRUE : VARIANT_FALSE;
    Out->cabool.cElems = Count;
    Out->vt = VT_VECTOR | VT_BOOL;
    return S_OK;
}

static HRESULT ArrayData(REFVARIANT Variant, VARTYPE Type, void **Data, ULONG *Elements)
{
    if (V_VT(Variant) != (VT_ARRAY | Type) || !V_ARRAY(Variant) || SafeArrayGetDim(V_ARRAY(Variant)) != 1)
        return E_INVALIDARG;
    *Elements = ArrayElementCount(V_ARRAY(Variant));
    *Data = V_ARRAY(Variant)->pvData;
    return S_OK;
}

#define VARIANT_ARRAY(Name, Type, CType, ElemType, Convert)                                               \
HRESULT WINAPI VariantTo##Name##Array(REFVARIANT Variant, CType *Buffer, ULONG Size, ULONG *Count) \
{                                                                                                \
    const ElemType *Data;                                                                        \
    ULONG Index, Elements;                                                                       \
                                                                                                 \
    *Count = 0;                                                                                  \
    if (FAILED(ArrayData(Variant, Type, (void **)&Data, &Elements)))                             \
        return E_INVALIDARG;                                                                     \
    if (Elements > Size)                                                                         \
        return TYPE_E_BUFFERTOOSMALL;                                                            \
    for (Index = 0; Index < Elements; Index++)                                                   \
        Buffer[Index] = (CType)Convert(Data[Index]);                                                   \
    *Count = Elements;                                                                           \
    return S_OK;                                                                                 \
}                                                                                                \
                                                                                                 \
HRESULT WINAPI VariantTo##Name##ArrayAlloc(REFVARIANT Variant, CType **Buffer, ULONG *Count)       \
{                                                                                                \
    const ElemType *Data;                                                                        \
    ULONG Index, Elements;                                                                       \
                                                                                                 \
    *Buffer = NULL;                                                                              \
    *Count = 0;                                                                                  \
    if (FAILED(ArrayData(Variant, Type, (void **)&Data, &Elements)))                             \
        return E_INVALIDARG;                                                                     \
    if (!(*Buffer = CoTaskMemAlloc(max(Elements, 1) * sizeof(CType))))                           \
        return E_OUTOFMEMORY;                                                                    \
    for (Index = 0; Index < Elements; Index++)                                                   \
        (*Buffer)[Index] = (CType)Convert(Data[Index]);                                                   \
    *Count = Elements;                                                                           \
    return S_OK;                                                                                 \
}

VARIANT_ARRAY(Int16, VT_I2, SHORT, SHORT, AS_IS)
VARIANT_ARRAY(UInt16, VT_UI2, USHORT, USHORT, AS_IS)
VARIANT_ARRAY(Int32, VT_I4, LONG, LONG, AS_IS)
VARIANT_ARRAY(UInt32, VT_UI4, ULONG, ULONG, AS_IS)
VARIANT_ARRAY(Int64, VT_I8, LONGLONG, LONGLONG, AS_IS)
VARIANT_ARRAY(UInt64, VT_UI8, ULONGLONG, ULONGLONG, AS_IS)
VARIANT_ARRAY(Double, VT_R8, DOUBLE, DOUBLE, AS_IS)
VARIANT_ARRAY(Boolean, VT_BOOL, BOOL, VARIANT_BOOL, AS_BOOL)

static void FreeStrings(PWSTR *Strings, ULONG Count)
{
    while (Count--)
    {
        CoTaskMemFree(Strings[Count]);
        Strings[Count] = NULL;
    }
}

static HRESULT CopyBstrs(const BSTR *Data, ULONG Elements, PWSTR *Buffer)
{
    ULONG Index;
    SIZE_T Size;

    for (Index = 0; Index < Elements; Index++)
    {
        Size = (SysStringLen(Data[Index]) + 1) * sizeof(WCHAR);
        if (!(Buffer[Index] = CoTaskMemAlloc(Size)))
        {
            FreeStrings(Buffer, Index);
            return E_OUTOFMEMORY;
        }
        memcpy(Buffer[Index], Data[Index] ? Data[Index] : L"", Size - sizeof(WCHAR));
        Buffer[Index][Size / sizeof(WCHAR) - 1] = 0;
    }
    return S_OK;
}

HRESULT WINAPI VariantToStringArray(REFVARIANT Variant, PWSTR *Buffer, ULONG Size, ULONG *Count)
{
    const BSTR *Data;
    ULONG Elements;
    HRESULT hr;

    *Count = 0;
    if (FAILED(ArrayData(Variant, VT_BSTR, (void **)&Data, &Elements)))
        return E_INVALIDARG;
    if (Elements > Size)
        return TYPE_E_BUFFERTOOSMALL;
    if (SUCCEEDED(hr = CopyBstrs(Data, Elements, Buffer)))
        *Count = Elements;
    return hr;
}

HRESULT WINAPI VariantToStringArrayAlloc(REFVARIANT Variant, PWSTR **Buffer, ULONG *Count)
{
    const BSTR *Data;
    ULONG Elements;
    HRESULT hr;

    *Buffer = NULL;
    *Count = 0;
    if (FAILED(ArrayData(Variant, VT_BSTR, (void **)&Data, &Elements)))
        return E_INVALIDARG;
    if (!(*Buffer = CoTaskMemAlloc(max(Elements, 1) * sizeof(PWSTR))))
        return E_OUTOFMEMORY;
    if (FAILED(hr = CopyBstrs(Data, Elements, *Buffer)))
    {
        CoTaskMemFree(*Buffer);
        *Buffer = NULL;
        return hr;
    }
    *Count = Elements;
    return S_OK;
}

ULONG WINAPI VariantGetElementCount(REFVARIANT Variant)
{
    if (V_VT(Variant) & VT_BYREF)
        return 0;
    return PropVariantGetElementCount((const PROPVARIANT *)Variant);
}

#define VARIANT_ELEMENT(Name, CType)                                                               \
HRESULT WINAPI VariantGet##Name##Elem(REFVARIANT Variant, ULONG Index, CType *Out)                 \
{                                                                                                \
    return PropVariantGet##Name##Elem((const PROPVARIANT *)Variant, Index, Out);                  \
}

VARIANT_ELEMENT(Int16, SHORT)
VARIANT_ELEMENT(UInt16, USHORT)
VARIANT_ELEMENT(Int32, LONG)
VARIANT_ELEMENT(UInt32, ULONG)
VARIANT_ELEMENT(Int64, LONGLONG)
VARIANT_ELEMENT(UInt64, ULONGLONG)
VARIANT_ELEMENT(Double, DOUBLE)
VARIANT_ELEMENT(Boolean, BOOL)

HRESULT WINAPI VariantGetStringElem(REFVARIANT Variant, ULONG Index, PWSTR *Out)
{
    const BSTR *Element;
    PWSTR Copy[1];
    HRESULT hr;

    if (V_VT(Variant) == VT_BSTR && !Index)
        Element = &V_BSTR(Variant);
    else if (V_VT(Variant) == (VT_ARRAY | VT_BSTR) && V_ARRAY(Variant) && Index < ArrayElementCount(V_ARRAY(Variant)))
        Element = (const BSTR *)V_ARRAY(Variant)->pvData + Index;
    else
        return E_INVALIDARG;
    if (SUCCEEDED(hr = CopyBstrs(Element, 1, Copy)))
        *Out = Copy[0];
    return hr;
}

HRESULT WINAPI VariantToFileTime(REFVARIANT Variant, PSTIME_FLAGS Flags, FILETIME *Out)
{
    SYSTEMTIME Time;
    FILETIME Utc;

    if (V_VT(Variant) != VT_DATE || !VariantTimeToSystemTime(V_DATE(Variant), &Time) ||
        !SystemTimeToFileTime(&Time, &Utc))
        return E_INVALIDARG;
    if (Flags & PSTF_LOCAL)
        return FileTimeToLocalFileTime(&Utc, Out) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    *Out = Utc;
    return S_OK;
}

HRESULT WINAPI VariantToDosDateTime(REFVARIANT Variant, WORD *Date, WORD *Time)
{
    *Date = 0;
    *Time = 0;
    if (V_VT(Variant) != VT_DATE || !VariantTimeToDosDateTime(V_DATE(Variant), Date, Time))
    {
        *Date = 0;
        *Time = 0;
        return E_INVALIDARG;
    }
    return S_OK;
}

HRESULT WINAPI VariantToStringAlloc(REFVARIANT Variant, PWSTR *Out)
{
    const PROPVARIANT *Value;
    VARIANT Copy;
    HRESULT hr;

    *Out = NULL;
    if (FAILED(hr = VariantAsPropVariant(Variant, &Copy, &Value)))
        return hr;
    hr = PropVariantToStringAlloc(Value, Out);
    VariantClear(&Copy);
    return hr;
}

HRESULT WINAPI PropVariantToStrRet(REFPROPVARIANT Value, STRRET *Out)
{
    PWSTR Text;
    HRESULT hr;

    if (FAILED(hr = PropVariantToStringAlloc(Value, &Text)))
        return hr;
    Out->uType = STRRET_WSTR;
    Out->pOleStr = Text;
    return S_OK;
}

HRESULT WINAPI VariantToStrRet(REFVARIANT Variant, STRRET *Out)
{
    PWSTR Text;
    HRESULT hr;

    if (FAILED(hr = VariantToStringAlloc(Variant, &Text)))
        return hr;
    Out->uType = STRRET_WSTR;
    Out->pOleStr = Text;
    return S_OK;
}

HRESULT WINAPI InitPropVariantFromStrRet(STRRET *StrRet, PCUITEMID_CHILD Item, PROPVARIANT *Out)
{
    PWSTR Text;
    HRESULT hr;

    PropVariantInit(Out);
    if (FAILED(hr = StrRetToStrW(StrRet, Item, &Text)))
        return hr;
    Out->vt = VT_LPWSTR;
    Out->pwszVal = Text;
    return S_OK;
}

HRESULT WINAPI InitVariantFromStrRet(STRRET *StrRet, PCUITEMID_CHILD Item, VARIANT *Out)
{
    BSTR Text;
    HRESULT hr;

    VariantInit(Out);
    if (FAILED(hr = StrRetToBSTR(StrRet, Item, &Text)))
        return hr;
    V_VT(Out) = VT_BSTR;
    V_BSTR(Out) = Text;
    return S_OK;
}

HRESULT WINAPI InitPropVariantFromResource(HINSTANCE Instance, UINT Id, PROPVARIANT *Out)
{
    const WCHAR *Text = NULL;
    int Length;

    PropVariantInit(Out);
    Length = LoadStringW(Instance, Id, (LPWSTR)&Text, 0);
    if (Length < 0 || !Text)
        Length = 0;
    if (!(Out->pwszVal = CoTaskMemAlloc((Length + 1) * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    if (Length)
        memcpy(Out->pwszVal, Text, Length * sizeof(WCHAR));
    Out->pwszVal[Length] = 0;
    Out->vt = VT_LPWSTR;
    return S_OK;
}

void WINAPI ClearPropVariantArray(PROPVARIANT *Values, UINT Count)
{
    while (Count--)
        PropVariantClear(&Values[Count]);
}

void WINAPI ClearVariantArray(VARIANT *Values, UINT Count)
{
    while (Count--)
        VariantClear(&Values[Count]);
}
