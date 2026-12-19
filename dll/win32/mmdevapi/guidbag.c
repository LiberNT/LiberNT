/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Property bag that tells a DirectShow filter its DirectSound device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <ocidl.h>

struct guid_bag
{
    IPropertyBag IPropertyBag_iface;
    LONG references;
    const WCHAR *name;
    WCHAR text[39];
};

static struct guid_bag *bag_from_interface(IPropertyBag *iface)
{
    return CONTAINING_RECORD(iface, struct guid_bag, IPropertyBag_iface);
}

static HRESULT WINAPI bag_QueryInterface(IPropertyBag *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IPropertyBag))
        return E_NOINTERFACE;
    IPropertyBag_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI bag_AddRef(IPropertyBag *iface)
{
    return InterlockedIncrement(&bag_from_interface(iface)->references);
}

static ULONG WINAPI bag_Release(IPropertyBag *iface)
{
    struct guid_bag *bag = bag_from_interface(iface);
    ULONG references = InterlockedDecrement(&bag->references);

    if (!references)
        free(bag);
    return references;
}

static HRESULT WINAPI bag_Read(IPropertyBag *iface, LPCOLESTR name, VARIANT *value, IErrorLog *log)
{
    struct guid_bag *bag = bag_from_interface(iface);

    if (!name || !value)
        return E_POINTER;
    if (_wcsicmp(name, bag->name))
        return E_INVALIDARG;
    if (V_VT(value) != VT_EMPTY && V_VT(value) != VT_BSTR)
        return E_FAIL;
    if (!(V_BSTR(value) = SysAllocString(bag->text)))
        return E_OUTOFMEMORY;
    V_VT(value) = VT_BSTR;
    return S_OK;
}

static HRESULT WINAPI bag_Write(IPropertyBag *iface, LPCOLESTR name, VARIANT *value)
{
    return E_NOTIMPL;
}

static const IPropertyBagVtbl bag_vtbl = { bag_QueryInterface, bag_AddRef, bag_Release, bag_Read, bag_Write };

HRESULT guid_bag_create(const WCHAR *name, const GUID *guid, IPropertyBag **result)
{
    struct guid_bag *bag;

    *result = NULL;
    if (!(bag = calloc(1, sizeof(*bag))))
        return E_OUTOFMEMORY;
    bag->IPropertyBag_iface.lpVtbl = &bag_vtbl;
    bag->references = 1;
    bag->name = name;
    StringFromGUID2(guid, bag->text, ARRAYSIZE(bag->text));
    *result = &bag->IPropertyBag_iface;
    return S_OK;
}
