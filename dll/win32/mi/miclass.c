/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Class objects: elements, methods and qualifiers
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
#include "mi_client.h"

typedef struct _MI_QUALIFIER
{
    MI_Char *Name;
    MI_Type Type;
    MI_Uint32 Flags;
    MI_Value Value;
} MI_QUALIFIER;

typedef struct _MI_QUALIFIER_LIST
{
    MI_Uint32 Count;
    MI_QUALIFIER *Items;
} MI_QUALIFIER_LIST;

typedef struct _MI_CLASS_ELEMENT
{
    MI_Char *Name;
    MI_Type Type;
    MI_Uint32 Flags;
    MI_Boolean HasValue;
    MI_Value Value;
    MI_Char *ReferenceClass;
    MI_QUALIFIER_LIST Qualifiers;
} MI_CLASS_ELEMENT;

typedef struct _MI_ELEMENT_LIST
{
    MI_Uint32 Count;
    MI_CLASS_ELEMENT *Items;
} MI_ELEMENT_LIST;

typedef struct _MI_CLASS_METHOD
{
    MI_Char *Name;
    MI_Type ReturnType;
    MI_QUALIFIER_LIST ReturnQualifiers;
    MI_QUALIFIER_LIST Qualifiers;
    MI_ELEMENT_LIST Parameters;
} MI_CLASS_METHOD;

typedef struct _MI_CLASS_IMPL
{
    MI_Class Base;
    LONG References;
    MI_Char *Name;
    MI_Char *NameSpace;
    MI_Char *ServerName;
    MI_Char *ParentName;
    MI_Class *Parent;
    MI_QUALIFIER_LIST Qualifiers;
    MI_ELEMENT_LIST Elements;
    MI_Uint32 MethodCount;
    MI_CLASS_METHOD *Methods;
} MI_CLASS_IMPL;

static const MI_ClassFT ClassFT;
static const MI_QualifierSetFT QualifierSetFT;
static const MI_ParameterSetFT ParameterSetFT;

static const MI_CLASS_IMPL *
MiClassFromHandle(const MI_Class *Class)
{
    if (!Class || Class->ft != &ClassFT)
        return NULL;
    assert(((const MI_CLASS_IMPL *)Class)->References > 0);
    return (const MI_CLASS_IMPL *)Class;
}

static void
MiFreeQualifiers(MI_QUALIFIER_LIST *List)
{
    MI_Uint32 i;

    for (i = 0; i < List->Count; i++)
    {
        free(List->Items[i].Name);
        MiValueFree(List->Items[i].Type, &List->Items[i].Value);
    }
    free(List->Items);
    memset(List, 0, sizeof(*List));
}

static void
MiFreeElements(MI_ELEMENT_LIST *List)
{
    MI_Uint32 i;

    for (i = 0; i < List->Count; i++)
    {
        MI_CLASS_ELEMENT *Element = &List->Items[i];

        free(Element->Name);
        free(Element->ReferenceClass);
        if (Element->HasValue)
            MiValueFree(Element->Type, &Element->Value);
        MiFreeQualifiers(&Element->Qualifiers);
    }
    free(List->Items);
    memset(List, 0, sizeof(*List));
}

static void
MiFreeClass(MI_CLASS_IMPL *Class)
{
    MI_Uint32 i;

    for (i = 0; i < Class->MethodCount; i++)
    {
        MI_CLASS_METHOD *Method = &Class->Methods[i];

        free(Method->Name);
        MiFreeQualifiers(&Method->ReturnQualifiers);
        MiFreeQualifiers(&Method->Qualifiers);
        MiFreeElements(&Method->Parameters);
    }
    free(Class->Methods);
    MiFreeElements(&Class->Elements);
    MiFreeQualifiers(&Class->Qualifiers);
    if (Class->Parent)
        Class->Parent->ft->Delete(Class->Parent);
    free(Class->ParentName);
    free(Class->ServerName);
    free(Class->NameSpace);
    free(Class->Name);
    free(Class);
}

static MI_Type
MiTypeFromVariant(const VARIANT *Variant)
{
    MI_Type Type;

    switch (V_VT(Variant) & VT_TYPEMASK)
    {
        case VT_BOOL: Type = MI_BOOLEAN; break;
        case VT_I4: Type = MI_SINT32; break;
        case VT_R8: Type = MI_REAL64; break;
        default: Type = MI_STRING; break;
    }
    return (V_VT(Variant) & VT_ARRAY) ? (MI_Type)(Type | MI_ARRAY) : Type;
}

static MI_Uint32
MiQualifierFlags(LONG Flavor)
{
    MI_Uint32 Flags;

    Flags = (Flavor & WBEM_FLAVOR_NOT_OVERRIDABLE) ? MI_FLAG_DISABLEOVERRIDE : MI_FLAG_ENABLEOVERRIDE;
    Flags |= (Flavor & WBEM_FLAVOR_FLAG_PROPAGATE_TO_DERIVED_CLASS) ? MI_FLAG_TOSUBCLASS : MI_FLAG_RESTRICTED;
    return Flags;
}

static HRESULT
MiAddQualifier(MI_QUALIFIER_LIST *List, const WCHAR *Name, VARIANT *Variant, LONG Flavor)
{
    MI_QUALIFIER *Grown = realloc(List->Items, (List->Count + 1) * sizeof(*Grown));
    MI_QUALIFIER *Qualifier;

    if (!Grown)
        return WBEM_E_OUT_OF_MEMORY;
    List->Items = Grown;
    Qualifier = &Grown[List->Count];
    memset(Qualifier, 0, sizeof(*Qualifier));
    Qualifier->Type = MiTypeFromVariant(Variant);
    Qualifier->Flags = MiQualifierFlags(Flavor);
    if (!(Qualifier->Name = _wcsdup(Name)))
        return WBEM_E_OUT_OF_MEMORY;
    if (!MiValueFromVariant(Qualifier->Type, Variant, &Qualifier->Value))
    {
        free(Qualifier->Name);
        return WBEM_E_TYPE_MISMATCH;
    }
    List->Count++;
    return S_OK;
}

static HRESULT
MiReadQualifiers(IWbemQualifierSet *Set, MI_QUALIFIER_LIST *List)
{
    VARIANT Variant;
    LONG Flavor;
    BSTR Name;
    HRESULT hr;

    hr = IWbemQualifierSet_BeginEnumeration(Set, 0);
    while (SUCCEEDED(hr))
    {
        VariantInit(&Variant);
        hr = IWbemQualifierSet_Next(Set, 0, &Name, &Variant, &Flavor);
        if (hr != S_OK)
            break;
        if (_wcsicmp(Name, L"CIMTYPE"))
            hr = MiAddQualifier(List, Name, &Variant, Flavor);
        SysFreeString(Name);
        VariantClear(&Variant);
    }
    IWbemQualifierSet_EndEnumeration(Set);
    return FAILED(hr) ? hr : S_OK;
}

static const MI_QUALIFIER *
MiFindQualifier(const MI_QUALIFIER_LIST *List, const MI_Char *Name)
{
    MI_Uint32 i;

    for (i = 0; i < List->Count; i++)
    {
        if (!_wcsicmp(List->Items[i].Name, Name))
            return &List->Items[i];
    }
    return NULL;
}

static BOOL
MiHasQualifier(const MI_QUALIFIER_LIST *List, const MI_Char *Name)
{
    const MI_QUALIFIER *Qualifier = MiFindQualifier(List, Name);

    return Qualifier && Qualifier->Type == MI_BOOLEAN && Qualifier->Value.boolean;
}

static HRESULT
MiReadReferenceClass(IWbemQualifierSet *Set, MI_CLASS_ELEMENT *Element)
{
    VARIANT Variant;
    HRESULT hr;

    VariantInit(&Variant);
    hr = IWbemQualifierSet_Get(Set, L"CIMTYPE", 0, &Variant, NULL);
    if (SUCCEEDED(hr) && V_VT(&Variant) == VT_BSTR && !_wcsnicmp(V_BSTR(&Variant), L"ref:", 4) &&
        !(Element->ReferenceClass = _wcsdup(V_BSTR(&Variant) + 4)))
        hr = WBEM_E_OUT_OF_MEMORY;
    VariantClear(&Variant);
    return hr == WBEM_E_NOT_FOUND ? S_OK : hr;
}

static HRESULT
MiAddElement(MI_ELEMENT_LIST *List, IWbemClassObject *Object, const WCHAR *Name, CIMTYPE Type, VARIANT *Variant)
{
    MI_CLASS_ELEMENT *Grown = realloc(List->Items, (List->Count + 1) * sizeof(*Grown));
    MI_CLASS_ELEMENT *Element;
    IWbemQualifierSet *Set;
    HRESULT hr;

    if (!Grown)
        return WBEM_E_OUT_OF_MEMORY;
    List->Items = Grown;
    Element = &Grown[List->Count++];
    memset(Element, 0, sizeof(*Element));
    Element->Type = MiTypeFromCim(Type);
    Element->Flags = MI_FLAG_PROPERTY;
    if (!(Element->Name = _wcsdup(Name)))
        return WBEM_E_OUT_OF_MEMORY;
    if (V_VT(Variant) != VT_NULL && V_VT(Variant) != VT_EMPTY)
        Element->HasValue = MiValueFromVariant(Element->Type, Variant, &Element->Value) ? MI_TRUE : MI_FALSE;
    if (!Element->HasValue)
        Element->Flags |= MI_FLAG_NULL;
    hr = IWbemClassObject_GetPropertyQualifierSet(Object, Name, &Set);
    if (FAILED(hr))
        return hr;
    hr = MiReadQualifiers(Set, &Element->Qualifiers);
    if (SUCCEEDED(hr))
        hr = MiReadReferenceClass(Set, Element);
    IWbemQualifierSet_Release(Set);
    if (MiHasQualifier(&Element->Qualifiers, L"key"))
        Element->Flags |= MI_FLAG_KEY;
    if (MiHasQualifier(&Element->Qualifiers, L"read") && !MiHasQualifier(&Element->Qualifiers, L"write"))
        Element->Flags |= MI_FLAG_READONLY;
    return hr;
}

static const MI_CLASS_ELEMENT *
MiFindElement(const MI_ELEMENT_LIST *List, const MI_Char *Name)
{
    MI_Uint32 i;

    for (i = 0; i < List->Count; i++)
    {
        if (!_wcsicmp(List->Items[i].Name, Name))
            return &List->Items[i];
    }
    return NULL;
}

static HRESULT
MiReadElements(IWbemClassObject *Object, MI_ELEMENT_LIST *List, MI_CLASS_METHOD *Method)
{
    VARIANT Variant;
    CIMTYPE Type;
    BSTR Name;
    HRESULT hr;

    hr = IWbemClassObject_BeginEnumeration(Object, WBEM_FLAG_NONSYSTEM_ONLY);
    while (SUCCEEDED(hr))
    {
        VariantInit(&Variant);
        hr = IWbemClassObject_Next(Object, 0, &Name, &Variant, &Type, NULL);
        if (hr != S_OK)
            break;
        if (Method && !_wcsicmp(Name, L"ReturnValue"))
            Method->ReturnType = MiTypeFromCim(Type);
        else if (!Method || !MiFindElement(List, Name))
            hr = MiAddElement(List, Object, Name, Type, &Variant);
        SysFreeString(Name);
        VariantClear(&Variant);
    }
    IWbemClassObject_EndEnumeration(Object);
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT
MiReadMethod(MI_CLASS_IMPL *Class, IWbemClassObject *Object, const WCHAR *Name, IWbemClassObject *In,
             IWbemClassObject *Out)
{
    MI_CLASS_METHOD *Grown = realloc(Class->Methods, (Class->MethodCount + 1) * sizeof(*Grown));
    MI_CLASS_METHOD *Method;
    IWbemQualifierSet *Set;
    HRESULT hr;

    if (!Grown)
        return WBEM_E_OUT_OF_MEMORY;
    Class->Methods = Grown;
    Method = &Grown[Class->MethodCount++];
    memset(Method, 0, sizeof(*Method));
    Method->ReturnType = MI_UINT32;
    if (!(Method->Name = _wcsdup(Name)))
        return WBEM_E_OUT_OF_MEMORY;
    hr = IWbemClassObject_GetMethodQualifierSet(Object, Name, &Set);
    if (SUCCEEDED(hr))
    {
        hr = MiReadQualifiers(Set, &Method->Qualifiers);
        IWbemQualifierSet_Release(Set);
    }
    if (SUCCEEDED(hr) && In)
        hr = MiReadElements(In, &Method->Parameters, Method);
    if (SUCCEEDED(hr) && Out)
        hr = MiReadElements(Out, &Method->Parameters, Method);
    return hr;
}

static HRESULT
MiReadMethods(MI_CLASS_IMPL *Class, IWbemClassObject *Object)
{
    IWbemClassObject *In, *Out;
    BSTR Name;
    HRESULT hr;

    hr = IWbemClassObject_BeginMethodEnumeration(Object, 0);
    while (SUCCEEDED(hr))
    {
        In = NULL;
        Out = NULL;
        hr = IWbemClassObject_NextMethod(Object, 0, &Name, &In, &Out);
        if (hr != S_OK)
            break;
        hr = MiReadMethod(Class, Object, Name, In, Out);
        SysFreeString(Name);
        if (In)
            IWbemClassObject_Release(In);
        if (Out)
            IWbemClassObject_Release(Out);
    }
    IWbemClassObject_EndMethodEnumeration(Object);
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT
MiReadText(IWbemClassObject *Object, const WCHAR *Name, MI_Char **Text)
{
    VARIANT Variant;
    HRESULT hr;

    VariantInit(&Variant);
    hr = IWbemClassObject_Get(Object, Name, 0, &Variant, NULL, NULL);
    if (SUCCEEDED(hr) && V_VT(&Variant) == VT_BSTR && !(*Text = _wcsdup(V_BSTR(&Variant))))
        hr = WBEM_E_OUT_OF_MEMORY;
    VariantClear(&Variant);
    return hr == WBEM_E_NOT_FOUND ? S_OK : hr;
}

static HRESULT
MiReadParent(MI_CLASS_CACHE *Cache, MI_CLASS_IMPL *Class)
{
    MI_Class *Parent;
    HRESULT hr;

    if (!Class->ParentName)
        return S_OK;
    hr = MiFindClass(Cache, Class->ParentName, &Parent);
    if (SUCCEEDED(hr))
        Parent->ft->Clone(Parent, &Class->Parent);
    return hr;
}

HRESULT
MiFindClass(MI_CLASS_CACHE *Cache, const MI_Char *Name, MI_Class **Result)
{
    IWbemClassObject *Object = NULL;
    MI_Class *Class, **Grown;
    MI_Uint32 i;
    BSTR Path;
    HRESULT hr;

    *Result = NULL;
    for (i = 0; i < Cache->SchemaCount; i++)
    {
        if (!_wcsicmp(MiClassFromHandle(Cache->Schemas[i])->Name, Name))
        {
            *Result = Cache->Schemas[i];
            return S_OK;
        }
    }
    if (!Cache->Services)
        return WBEM_E_NOT_FOUND;
    if (!(Path = SysAllocString(Name)))
        return WBEM_E_OUT_OF_MEMORY;
    hr = IWbemServices_GetObject(Cache->Services, Path, 0, NULL, &Object, NULL);
    SysFreeString(Path);
    if (FAILED(hr))
        return hr;
    hr = MiClassFromWbem(Cache, Object, &Class);
    IWbemClassObject_Release(Object);
    if (FAILED(hr))
        return hr;
    if (!(Grown = realloc(Cache->Schemas, (Cache->SchemaCount + 1) * sizeof(*Grown))))
    {
        Class->ft->Delete(Class);
        return WBEM_E_OUT_OF_MEMORY;
    }
    Cache->Schemas = Grown;
    Cache->Schemas[Cache->SchemaCount++] = Class;
    *Result = Class;
    return S_OK;
}

HRESULT
MiClassFromWbem(MI_CLASS_CACHE *Cache, IWbemClassObject *Object, MI_Class **Result)
{
    MI_CLASS_IMPL *Class = calloc(1, sizeof(*Class));
    IWbemQualifierSet *Set;
    MI_Char *p;
    HRESULT hr;

    *Result = NULL;
    if (!Class)
        return WBEM_E_OUT_OF_MEMORY;
    Class->Base.ft = &ClassFT;
    Class->References = 1;
    hr = MiReadText(Object, L"__CLASS", &Class->Name);
    if (SUCCEEDED(hr))
        hr = MiReadText(Object, L"__NAMESPACE", &Class->NameSpace);
    if (SUCCEEDED(hr))
        hr = MiReadText(Object, L"__SERVER", &Class->ServerName);
    if (SUCCEEDED(hr))
        hr = MiReadText(Object, L"__SUPERCLASS", &Class->ParentName);
    if (SUCCEEDED(hr) && !Class->Name)
        hr = WBEM_E_INVALID_CLASS;
    for (p = Class->NameSpace; p && *p; p++)
    {
        if (*p == '\\')
            *p = '/';
    }
    Class->Base.namespaceName = Class->NameSpace;
    Class->Base.serverName = Class->ServerName;
    if (SUCCEEDED(hr))
        hr = IWbemClassObject_GetQualifierSet(Object, &Set);
    if (SUCCEEDED(hr))
    {
        hr = MiReadQualifiers(Set, &Class->Qualifiers);
        IWbemQualifierSet_Release(Set);
    }
    if (SUCCEEDED(hr))
        hr = MiReadElements(Object, &Class->Elements, NULL);
    if (SUCCEEDED(hr))
        hr = MiReadMethods(Class, Object);
    if (SUCCEEDED(hr))
        hr = MiReadParent(Cache, Class);
    if (FAILED(hr))
    {
        MiFreeClass(Class);
        return hr;
    }
    *Result = &Class->Base;
    return S_OK;
}

static void
MiSetQualifiers(MI_QualifierSet *Set, const MI_QUALIFIER_LIST *List)
{
    if (!Set)
        return;
    memset(Set, 0, sizeof(*Set));
    Set->reserved2 = (ptrdiff_t)List;
    Set->ft = &QualifierSetFT;
}

static void
MiSetParameters(MI_ParameterSet *Set, const MI_CLASS_METHOD *Method)
{
    if (!Set)
        return;
    memset(Set, 0, sizeof(*Set));
    Set->reserved2 = (ptrdiff_t)Method;
    Set->ft = &ParameterSetFT;
}

static const MI_QUALIFIER_LIST *
MiQualifiersFromHandle(const MI_QualifierSet *Set)
{
    return Set && Set->ft == &QualifierSetFT ? (const MI_QUALIFIER_LIST *)Set->reserved2 : NULL;
}

static const MI_CLASS_METHOD *
MiParametersFromHandle(const MI_ParameterSet *Set)
{
    return Set && Set->ft == &ParameterSetFT ? (const MI_CLASS_METHOD *)Set->reserved2 : NULL;
}

static MI_Result MI_CALL
MiQualifierSet_GetQualifierCount(const MI_QualifierSet *Self, MI_Uint32 *Count)
{
    const MI_QUALIFIER_LIST *List = MiQualifiersFromHandle(Self);

    if (!List || !Count)
        return MI_RESULT_INVALID_PARAMETER;
    *Count = List->Count;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiQualifierSet_GetQualifierAt(const MI_QualifierSet *Self, MI_Uint32 Index, const MI_Char **Name, MI_Type *Type,
                              MI_Uint32 *Flags, MI_Value *Value)
{
    const MI_QUALIFIER_LIST *List = MiQualifiersFromHandle(Self);

    if (!List || !Name || !Type || !Flags || !Value)
        return MI_RESULT_INVALID_PARAMETER;
    if (Index >= List->Count)
        return MI_RESULT_NOT_FOUND;
    *Name = List->Items[Index].Name;
    *Type = List->Items[Index].Type;
    *Flags = List->Items[Index].Flags;
    *Value = List->Items[Index].Value;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiQualifierSet_GetQualifier(const MI_QualifierSet *Self, const MI_Char *Name, MI_Type *Type, MI_Uint32 *Flags,
                            MI_Value *Value, MI_Uint32 *Index)
{
    const MI_QUALIFIER_LIST *List = MiQualifiersFromHandle(Self);
    const MI_QUALIFIER *Qualifier;

    if (!List || !Name || !Type || !Flags || !Value || !Index)
        return MI_RESULT_INVALID_PARAMETER;
    if (!(Qualifier = MiFindQualifier(List, Name)))
        return MI_RESULT_NOT_FOUND;
    *Type = Qualifier->Type;
    *Flags = Qualifier->Flags;
    *Value = Qualifier->Value;
    *Index = (MI_Uint32)(Qualifier - List->Items);
    return MI_RESULT_OK;
}

static const MI_QualifierSetFT QualifierSetFT =
{
    MiQualifierSet_GetQualifierCount,
    MiQualifierSet_GetQualifierAt,
    MiQualifierSet_GetQualifier
};

static MI_Result MI_CALL
MiParameterSet_GetMethodReturnType(const MI_ParameterSet *Self, MI_Type *Type, MI_QualifierSet *Qualifiers)
{
    const MI_CLASS_METHOD *Method = MiParametersFromHandle(Self);

    if (!Method || !Type || !Qualifiers)
        return MI_RESULT_INVALID_PARAMETER;
    *Type = Method->ReturnType;
    MiSetQualifiers(Qualifiers, &Method->ReturnQualifiers);
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiParameterSet_GetParameterCount(const MI_ParameterSet *Self, MI_Uint32 *Count)
{
    const MI_CLASS_METHOD *Method = MiParametersFromHandle(Self);

    if (!Method || !Count)
        return MI_RESULT_INVALID_PARAMETER;
    *Count = Method->Parameters.Count;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiParameterSet_GetParameterAt(const MI_ParameterSet *Self, MI_Uint32 Index, const MI_Char **Name, MI_Type *Type,
                              MI_Char **ReferenceClass, MI_QualifierSet *Qualifiers)
{
    const MI_CLASS_METHOD *Method = MiParametersFromHandle(Self);
    const MI_CLASS_ELEMENT *Parameter;

    if (!Method || !Name || !Type || !Qualifiers)
        return MI_RESULT_INVALID_PARAMETER;
    if (Index >= Method->Parameters.Count)
        return MI_RESULT_NOT_FOUND;
    Parameter = &Method->Parameters.Items[Index];
    *Name = Parameter->Name;
    *Type = Parameter->Type;
    if (ReferenceClass)
        *ReferenceClass = Parameter->ReferenceClass;
    MiSetQualifiers(Qualifiers, &Parameter->Qualifiers);
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiParameterSet_GetParameter(const MI_ParameterSet *Self, const MI_Char *Name, MI_Type *Type, MI_Char **ReferenceClass,
                            MI_QualifierSet *Qualifiers, MI_Uint32 *Index)
{
    const MI_CLASS_METHOD *Method = MiParametersFromHandle(Self);
    const MI_CLASS_ELEMENT *Parameter;
    const MI_Char *Found;

    if (!Method || !Name || !Type || !Qualifiers || !Index)
        return MI_RESULT_INVALID_PARAMETER;
    if (!(Parameter = MiFindElement(&Method->Parameters, Name)))
        return MI_RESULT_NOT_FOUND;
    *Index = (MI_Uint32)(Parameter - Method->Parameters.Items);
    return MiParameterSet_GetParameterAt(Self, *Index, &Found, Type, ReferenceClass, Qualifiers);
}

static const MI_ParameterSetFT ParameterSetFT =
{
    MiParameterSet_GetMethodReturnType,
    MiParameterSet_GetParameterCount,
    MiParameterSet_GetParameterAt,
    MiParameterSet_GetParameter
};

static MI_Result MI_CALL
MiClass_GetClassName(const MI_Class *Self, const MI_Char **ClassName)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !ClassName)
        return MI_RESULT_INVALID_PARAMETER;
    *ClassName = Class->Name;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetNameSpace(const MI_Class *Self, const MI_Char **NameSpace)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !NameSpace)
        return MI_RESULT_INVALID_PARAMETER;
    *NameSpace = Class->NameSpace;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetServerName(const MI_Class *Self, const MI_Char **ServerName)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !ServerName)
        return MI_RESULT_INVALID_PARAMETER;
    *ServerName = Class->ServerName;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetElementCount(const MI_Class *Self, MI_Uint32 *Count)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !Count)
        return MI_RESULT_INVALID_PARAMETER;
    *Count = Class->Elements.Count;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetElementAt(const MI_Class *Self, MI_Uint32 Index, const MI_Char **Name, MI_Value *Value,
                     MI_Boolean *ValueExists, MI_Type *Type, MI_Char **ReferenceClass, MI_QualifierSet *Qualifiers,
                     MI_Uint32 *Flags)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);
    const MI_CLASS_ELEMENT *Element;

    if (!Class)
        return MI_RESULT_INVALID_PARAMETER;
    if (Index >= Class->Elements.Count)
        return MI_RESULT_NO_SUCH_PROPERTY;
    Element = &Class->Elements.Items[Index];
    if (Name)
        *Name = Element->Name;
    if (Value)
        *Value = Element->Value;
    if (ValueExists)
        *ValueExists = Element->HasValue;
    if (Type)
        *Type = Element->Type;
    if (ReferenceClass)
        *ReferenceClass = Element->ReferenceClass;
    if (Flags)
        *Flags = Element->Flags;
    MiSetQualifiers(Qualifiers, &Element->Qualifiers);
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetElement(const MI_Class *Self, const MI_Char *Name, MI_Value *Value, MI_Boolean *ValueExists, MI_Type *Type,
                   MI_Char **ReferenceClass, MI_QualifierSet *Qualifiers, MI_Uint32 *Flags, MI_Uint32 *Index)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);
    const MI_CLASS_ELEMENT *Element;
    MI_Uint32 Position;

    if (!Class || !Name)
        return MI_RESULT_INVALID_PARAMETER;
    if (!(Element = MiFindElement(&Class->Elements, Name)))
        return MI_RESULT_NO_SUCH_PROPERTY;
    Position = (MI_Uint32)(Element - Class->Elements.Items);
    if (Index)
        *Index = Position;
    return MiClass_GetElementAt(Self, Position, NULL, Value, ValueExists, Type, ReferenceClass, Qualifiers, Flags);
}

static MI_Result MI_CALL
MiClass_GetClassQualifierSet(const MI_Class *Self, MI_QualifierSet *Qualifiers)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !Qualifiers)
        return MI_RESULT_INVALID_PARAMETER;
    MiSetQualifiers(Qualifiers, &Class->Qualifiers);
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetMethodCount(const MI_Class *Self, MI_Uint32 *Count)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !Count)
        return MI_RESULT_INVALID_PARAMETER;
    *Count = Class->MethodCount;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetMethodAt(const MI_Class *Self, MI_Uint32 Index, const MI_Char **Name, MI_QualifierSet *Qualifiers,
                    MI_ParameterSet *Parameters)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !Name)
        return MI_RESULT_INVALID_PARAMETER;
    if (Index >= Class->MethodCount)
        return MI_RESULT_METHOD_NOT_FOUND;
    *Name = Class->Methods[Index].Name;
    MiSetQualifiers(Qualifiers, &Class->Methods[Index].Qualifiers);
    MiSetParameters(Parameters, &Class->Methods[Index]);
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetMethod(const MI_Class *Self, const MI_Char *Name, MI_QualifierSet *Qualifiers, MI_ParameterSet *Parameters,
                  MI_Uint32 *Index)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);
    const MI_Char *Found;
    MI_Uint32 i;

    if (!Class || !Name)
        return MI_RESULT_INVALID_PARAMETER;
    for (i = 0; i < Class->MethodCount; i++)
    {
        if (!_wcsicmp(Class->Methods[i].Name, Name))
        {
            if (Index)
                *Index = i;
            return MiClass_GetMethodAt(Self, i, &Found, Qualifiers, Parameters);
        }
    }
    return MI_RESULT_METHOD_NOT_FOUND;
}

static MI_Result MI_CALL
MiClass_GetParentClassName(const MI_Class *Self, const MI_Char **Name)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !Name)
        return MI_RESULT_INVALID_PARAMETER;
    *Name = Class->ParentName;
    return Class->ParentName ? MI_RESULT_OK : MI_RESULT_INVALID_SUPERCLASS;
}

static MI_Result MI_CALL
MiClass_Clone(const MI_Class *Self, MI_Class **NewClass)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);
    LONG References;

    if (!Class || !NewClass)
        return MI_RESULT_INVALID_PARAMETER;
    References = InterlockedIncrement((LONG *)&Class->References);
    assert(References > 1);
    *NewClass = (MI_Class *)Self;
    return MI_RESULT_OK;
}

static MI_Result MI_CALL
MiClass_GetParentClass(const MI_Class *Self, MI_Class **ParentClass)
{
    const MI_CLASS_IMPL *Class = MiClassFromHandle(Self);

    if (!Class || !ParentClass)
        return MI_RESULT_INVALID_PARAMETER;
    *ParentClass = NULL;
    return Class->Parent ? MiClass_Clone(Class->Parent, ParentClass) : MI_RESULT_INVALID_SUPERCLASS;
}

static MI_Result MI_CALL
MiClass_Delete(MI_Class *Self)
{
    MI_CLASS_IMPL *Class = (MI_CLASS_IMPL *)MiClassFromHandle(Self);
    LONG References;

    if (!Class)
        return MI_RESULT_INVALID_PARAMETER;
    References = InterlockedDecrement(&Class->References);
    assert(References >= 0);
    if (!References)
        MiFreeClass(Class);
    return MI_RESULT_OK;
}

static const MI_ClassFT ClassFT =
{
    MiClass_GetClassName,
    MiClass_GetNameSpace,
    MiClass_GetServerName,
    MiClass_GetElementCount,
    MiClass_GetElement,
    MiClass_GetElementAt,
    MiClass_GetClassQualifierSet,
    MiClass_GetMethodCount,
    MiClass_GetMethodAt,
    MiClass_GetMethod,
    MiClass_GetParentClassName,
    MiClass_GetParentClass,
    MiClass_Delete,
    MiClass_Clone
};
