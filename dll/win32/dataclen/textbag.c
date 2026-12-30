/*
 * PROJECT:     LiberNT Data Driven Disk Cleaner
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Property bags with the localized texts of the handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dataclen.h"

typedef struct _TEXT_BAG
{
    IPropertyBag Interface;
    LONG References;
    UINT NameId;
} TEXT_BAG, *PTEXT_BAG;

static HRESULT STDMETHODCALLTYPE
Bag_QueryInterface(IPropertyBag *This, REFIID Iid, PVOID *Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IPropertyBag))
    {
        *Object = This;
        IPropertyBag_AddRef(This);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Bag_AddRef(IPropertyBag *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, TEXT_BAG, Interface)->References);
}

static ULONG STDMETHODCALLTYPE
Bag_Release(IPropertyBag *This)
{
    PTEXT_BAG Bag = CONTAINING_RECORD(This, TEXT_BAG, Interface);
    LONG References = InterlockedDecrement(&Bag->References);

    if (!References)
    {
        HeapFree(GetProcessHeap(), 0, Bag);
        InterlockedDecrement(&ObjectCount);
    }
    return References;
}

static HRESULT STDMETHODCALLTYPE
Bag_Read(IPropertyBag *This, LPCOLESTR Name, VARIANT *Value, IErrorLog *Log)
{
    PTEXT_BAG Bag = CONTAINING_RECORD(This, TEXT_BAG, Interface);
    WCHAR Text[512];
    UINT Id;

    if (!Name || !Value)
        return E_POINTER;
    if (!_wcsicmp(Name, L"Display"))
        Id = Bag->NameId;
    else if (!_wcsicmp(Name, L"Description"))
        Id = Bag->NameId + 1;
    else
        return E_INVALIDARG;
    if (!LoadStringW(Instance, Id, Text, _countof(Text)))
        return E_INVALIDARG;
    V_BSTR(Value) = SysAllocString(Text);
    if (!V_BSTR(Value))
        return E_OUTOFMEMORY;
    V_VT(Value) = VT_BSTR;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Bag_Write(IPropertyBag *This, LPCOLESTR Name, VARIANT *Value)
{
    return E_NOTIMPL;
}

static const IPropertyBagVtbl BagVtbl =
{
    Bag_QueryInterface,
    Bag_AddRef,
    Bag_Release,
    Bag_Read,
    Bag_Write
};

HRESULT
CreateTextBag(UINT Context, REFIID Iid, PVOID *Object)
{
    PTEXT_BAG Bag = HeapAlloc(GetProcessHeap(), 0, sizeof(*Bag));
    HRESULT hr;

    if (!Bag)
        return E_OUTOFMEMORY;
    Bag->Interface.lpVtbl = (IPropertyBagVtbl *)&BagVtbl;
    Bag->References = 1;
    Bag->NameId = Context;
    InterlockedIncrement(&ObjectCount);
    hr = IPropertyBag_QueryInterface(&Bag->Interface, Iid, Object);
    IPropertyBag_Release(&Bag->Interface);
    return hr;
}
