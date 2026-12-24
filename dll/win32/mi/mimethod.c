/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Method calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <stdlib.h>
#include <wchar.h>

#include "mi_client.h"

static HRESULT MiObjectFromInstance(IWbemServices *Services, const MI_Instance *Instance, IWbemClassObject **Object);

static HRESULT
MiSetText(VARIANT *Variant, const MI_Char *Text)
{
    V_VT(Variant) = VT_BSTR;
    V_BSTR(Variant) = SysAllocString(Text ? Text : L"");
    return V_BSTR(Variant) ? S_OK : E_OUTOFMEMORY;
}

static HRESULT
MiSetDatetime(VARIANT *Variant, const MI_Datetime *Datetime)
{
    WCHAR Text[32];

    if (Datetime->isTimestamp)
    {
        const MI_Timestamp *Stamp = &Datetime->u.timestamp;

        swprintf(Text, ARRAYSIZE(Text), L"%04u%02u%02u%02u%02u%02u.%06u%c%03d", Stamp->year, Stamp->month, Stamp->day,
                 Stamp->hour, Stamp->minute, Stamp->second, Stamp->microseconds, Stamp->utc < 0 ? '-' : '+',
                 abs(Stamp->utc));
    }
    else
    {
        const MI_Interval *Interval = &Datetime->u.interval;

        swprintf(Text, ARRAYSIZE(Text), L"%08u%02u%02u%02u.%06u:000", Interval->days, Interval->hours,
                 Interval->minutes, Interval->seconds, Interval->microseconds);
    }
    return MiSetText(Variant, Text);
}

static HRESULT
MiSetScalar(IWbemServices *Services, MI_Type Type, const MI_Value *Value, VARIANT *Variant)
{
    WCHAR Text[32];

    VariantInit(Variant);
    switch (Type)
    {
        case MI_BOOLEAN:
            V_VT(Variant) = VT_BOOL;
            V_BOOL(Variant) = Value->boolean ? VARIANT_TRUE : VARIANT_FALSE;
            return S_OK;
        case MI_UINT8:
            V_VT(Variant) = VT_UI1;
            V_UI1(Variant) = Value->uint8;
            return S_OK;
        case MI_SINT8:
        case MI_SINT16:
        case MI_CHAR16:
            V_VT(Variant) = VT_I2;
            V_I2(Variant) = Type == MI_SINT8 ? Value->sint8 : Value->sint16;
            return S_OK;
        case MI_UINT16:
        case MI_SINT32:
        case MI_UINT32:
            V_VT(Variant) = VT_I4;
            V_I4(Variant) = Type == MI_UINT16 ? Value->uint16 : Value->sint32;
            return S_OK;
        case MI_UINT64:
            swprintf(Text, ARRAYSIZE(Text), L"%I64u", Value->uint64);
            return MiSetText(Variant, Text);
        case MI_SINT64:
            swprintf(Text, ARRAYSIZE(Text), L"%I64d", Value->sint64);
            return MiSetText(Variant, Text);
        case MI_REAL32:
            V_VT(Variant) = VT_R4;
            V_R4(Variant) = Value->real32;
            return S_OK;
        case MI_REAL64:
            V_VT(Variant) = VT_R8;
            V_R8(Variant) = Value->real64;
            return S_OK;
        case MI_STRING:
            return MiSetText(Variant, Value->string);
        case MI_DATETIME:
            return MiSetDatetime(Variant, &Value->datetime);
        case MI_INSTANCE:
        {
            IWbemClassObject *Object;
            HRESULT hr = MiObjectFromInstance(Services, Value->instance, &Object);

            if (FAILED(hr))
                return hr;
            V_VT(Variant) = VT_UNKNOWN;
            V_UNKNOWN(Variant) = (IUnknown *)Object;
            return S_OK;
        }
        default:
            /* TODO: references as arguments */
            return WBEM_E_NOT_SUPPORTED;
    }
}

static const void *
MiArrayItem(MI_Type Type, const MI_Value *Value, MI_Uint32 Index, MI_Value *Item)
{
    static const BYTE Sizes[] =
    {
        sizeof(MI_Boolean), 1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 2, sizeof(MI_Datetime), sizeof(void *), sizeof(void *),
        sizeof(void *)
    };
    const BYTE *Source = (const BYTE *)Value->array.data + (SIZE_T)Index * Sizes[Type];

    C_ASSERT(ARRAYSIZE(Sizes) == MI_INSTANCE + 1);
    memset(Item, 0, sizeof(*Item));
    memcpy(Item, Source, Sizes[Type]);
    return Item;
}

static HRESULT
MiSetArray(IWbemServices *Services, MI_Type Type, const MI_Value *Value, VARIANT *Variant)
{
    MI_Type ItemType = (MI_Type)(Type & ~MI_ARRAY);
    SAFEARRAY *Array = NULL;
    HRESULT hr = S_OK;
    LONG i;

    VariantInit(Variant);
    for (i = 0; SUCCEEDED(hr) && i < (LONG)Value->array.size; i++)
    {
        MI_Value Item;
        VARIANT Scalar;

        hr = MiSetScalar(Services, ItemType, MiArrayItem(ItemType, Value, i, &Item), &Scalar);
        if (SUCCEEDED(hr) && !Array && !(Array = SafeArrayCreateVector(V_VT(&Scalar), 0, Value->array.size)))
            hr = E_OUTOFMEMORY;
        if (SUCCEEDED(hr))
        {
            void *Data = V_VT(&Scalar) == VT_BSTR ? (void *)V_BSTR(&Scalar) :
                         V_VT(&Scalar) == VT_UNKNOWN ? (void *)V_UNKNOWN(&Scalar) : (void *)&V_I8(&Scalar);

            hr = SafeArrayPutElement(Array, &i, Data);
        }
        VariantClear(&Scalar);
    }
    if (SUCCEEDED(hr) && !Array)
    {
        V_VT(Variant) = VT_NULL;
        return S_OK;
    }
    if (FAILED(hr))
    {
        if (Array)
            SafeArrayDestroy(Array);
        return hr;
    }
    if (FAILED(hr = SafeArrayGetVartype(Array, &V_VT(Variant))))
    {
        SafeArrayDestroy(Array);
        return hr;
    }
    V_VT(Variant) |= VT_ARRAY;
    V_ARRAY(Variant) = Array;
    return S_OK;
}

static HRESULT
MiPutElement(IWbemServices *Services, IWbemClassObject *Object, const MI_Char *Name, MI_Type Type,
             const MI_Value *Value)
{
    VARIANT Variant;
    HRESULT hr;

    hr = (Type & MI_ARRAY) ? MiSetArray(Services, Type, Value, &Variant) : MiSetScalar(Services, Type, Value, &Variant);
    if (SUCCEEDED(hr))
        hr = IWbemClassObject_Put(Object, Name, 0, &Variant, 0);
    VariantClear(&Variant);
    return hr;
}

static HRESULT
MiPutElements(IWbemServices *Services, IWbemClassObject *Object, const MI_Instance *Source, const MI_Char **Failed)
{
    MI_Uint32 Count = 0, i;
    HRESULT hr = S_OK;

    *Failed = NULL;
    if (Source->ft->GetElementCount(Source, &Count) != MI_RESULT_OK)
        return WBEM_E_INVALID_PARAMETER;
    for (i = 0; SUCCEEDED(hr) && i < Count; i++)
    {
        const MI_Char *Name;
        MI_Value Value;
        MI_Uint32 Flags;
        CIMTYPE Declared;
        MI_Type Type;

        if (Source->ft->GetElementAt(Source, i, &Name, &Value, &Type, &Flags) != MI_RESULT_OK)
            return WBEM_E_INVALID_PARAMETER;
        hr = IWbemClassObject_Get(Object, Name, 0, NULL, &Declared, NULL);
        if (SUCCEEDED(hr) && !(Flags & MI_FLAG_NULL) && Type != MiTypeFromCim(Declared))
            hr = WBEM_E_TYPE_MISMATCH;
        if (SUCCEEDED(hr) && !(Flags & MI_FLAG_NULL))
            hr = MiPutElement(Services, Object, Name, Type, &Value);
        if (FAILED(hr))
            *Failed = Name;
    }
    return hr;
}

static HRESULT
MiGetClassObject(IWbemServices *Services, const MI_Char *Name, IWbemClassObject **Class)
{
    BSTR Path = SysAllocString(Name);
    HRESULT hr;

    *Class = NULL;
    hr = Path ? IWbemServices_GetObject(Services, Path, 0, NULL, Class, NULL) : E_OUTOFMEMORY;
    SysFreeString(Path);
    return hr;
}

static HRESULT
MiObjectFromInstance(IWbemServices *Services, const MI_Instance *Instance, IWbemClassObject **Object)
{
    const MI_Char *Name, *Failed;
    IWbemClassObject *Class;
    HRESULT hr;

    *Object = NULL;
    if (!Instance || Instance->ft->GetClassName(Instance, &Name) != MI_RESULT_OK || !Name)
        return WBEM_E_INVALID_PARAMETER;
    hr = MiGetClassObject(Services, Name, &Class);
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_SpawnInstance(Class, 0, Object);
    IWbemClassObject_Release(Class);
    if (SUCCEEDED(hr) && FAILED(hr = MiPutElements(Services, *Object, Instance, &Failed)))
    {
        IWbemClassObject_Release(*Object);
        *Object = NULL;
    }
    return hr;
}

static MI_Char *
MiFormatName(const MI_Char *Format, const MI_Char *Name)
{
    SIZE_T Length = wcslen(Format) + wcslen(Name) + 1;
    MI_Char *Text = malloc(Length * sizeof(*Text));

    if (Text)
        swprintf(Text, Length, Format, Name);
    return Text;
}

static HRESULT
MiCreateArguments(IWbemServices *Services, IWbemClassObject *Signature, const MI_Instance *Arguments,
                  MI_Char **Message, IWbemClassObject **Input)
{
    const MI_Char *Failed = NULL;
    MI_Uint32 Count = 0;
    HRESULT hr;

    *Input = NULL;
    if (Arguments && Arguments->ft->GetElementCount(Arguments, &Count) != MI_RESULT_OK)
        return WBEM_E_INVALID_PARAMETER;
    if (!Signature)
    {
        if (!Count)
            return S_OK;
        if (Arguments->ft->GetElementAt(Arguments, 0, &Failed, NULL, NULL, NULL) == MI_RESULT_OK)
            *Message = MiFormatName(L"Invalid parameter \"%ls\"", Failed);
        return WBEM_E_NOT_FOUND;
    }
    hr = IWbemClassObject_SpawnInstance(Signature, 0, Input);
    if (FAILED(hr) || !Count)
        return hr;
    hr = MiPutElements(Services, *Input, Arguments, &Failed);
    if (SUCCEEDED(hr))
        return hr;
    if (Failed && hr == WBEM_E_NOT_FOUND)
        *Message = MiFormatName(L"Invalid parameter \"%ls\"", Failed);
    else if (Failed && hr == WBEM_E_TYPE_MISMATCH)
        *Message = MiFormatName(L"Type mismatch for parameter \"%ls\"", Failed);
    IWbemClassObject_Release(*Input);
    *Input = NULL;
    return hr;
}

HRESULT
MiInvokeMethod(IWbemServices *Services, const MI_Char *Path, const MI_Char *ClassName, const MI_Char *Method,
               const MI_Instance *Arguments, MI_Char **Message, IWbemClassObject **Results)
{
    IWbemClassObject *Class, *Signature = NULL, *Input = NULL;
    BSTR Object, Name;
    HRESULT hr;

    *Results = NULL;
    *Message = NULL;
    hr = MiGetClassObject(Services, ClassName, &Class);
    if (hr == WBEM_E_NOT_FOUND)
        hr = WBEM_E_INVALID_CLASS;
    if (FAILED(hr))
    {
        *Message = MiStatusText(hr);
        return hr;
    }
    hr = IWbemClassObject_GetMethod(Class, Method, 0, &Signature, NULL);
    IWbemClassObject_Release(Class);
    if (hr == WBEM_E_NOT_FOUND)
        *Message = MiFormatName(L"Method \"%ls\" not found", Method);
    if (SUCCEEDED(hr))
        hr = MiCreateArguments(Services, Signature, Arguments, Message, &Input);
    if (Signature)
        IWbemClassObject_Release(Signature);
    if (SUCCEEDED(hr))
    {
        Object = SysAllocString(Path);
        Name = SysAllocString(Method);
        hr = Object && Name ? IWbemServices_ExecMethod(Services, Object, Name, 0, NULL, Input, Results, NULL)
                            : E_OUTOFMEMORY;
        SysFreeString(Object);
        SysFreeString(Name);
    }
    if (Input)
        IWbemClassObject_Release(Input);
    return hr;
}
