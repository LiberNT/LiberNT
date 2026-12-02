/*
 * PROJECT:     LiberNT Property System
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Serialized storage lookups, value formatting and multiplexed property stores
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <stdarg.h>
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "propsys.h"
#include "propvarutil.h"

HRESULT WINAPI PSGetPropertyFromPropertyStorage(PCUSERIALIZEDPROPSTORAGE Storage, DWORD Size, REFPROPERTYKEY Key,
                                                PROPVARIANT *Value)
{
    IPersistSerializedPropStorage *Serialized;
    IPropertyStore *Store;
    HRESULT hr;

    PropVariantInit(Value);
    if (!Storage)
        return E_POINTER;
    if (Size < sizeof(DWORD))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (FAILED(hr = PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Store)))
        return hr;
    hr = IPropertyStore_QueryInterface(Store, &IID_IPersistSerializedPropStorage, (void **)&Serialized);
    if (SUCCEEDED(hr))
    {
        if (FAILED(IPersistSerializedPropStorage_SetPropertyStorage(Serialized, Storage, Size)))
            hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        IPersistSerializedPropStorage_Release(Serialized);
    }
    if (SUCCEEDED(hr))
        hr = IPropertyStore_GetValue(Store, Key, Value);
    IPropertyStore_Release(Store);
    if (FAILED(hr))
        PropVariantInit(Value);
    return hr;
}

static const FMTID FmtidNamedProperties =
    { 0xd5cdd505, 0x2e9c, 0x101b, { 0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae } };

#define STORAGE_VERSION 0x53505331
#define STORAGE_HEADER_SIZE (2 * sizeof(DWORD) + sizeof(FMTID))
#define VALUE_HEADER_SIZE (2 * sizeof(DWORD) + sizeof(BYTE))

/* Validates the storage list and returns the value stored under Name, if any */
static BOOL FindNamedValue(const BYTE *Data, DWORD Size, LPCWSTR Name, const BYTE **Found, DWORD *FoundSize)
{
    const BYTE *End = Data + Size, *Value, *StorageEnd;
    DWORD StorageSize, Version, ValueSize, NameSize;
    FMTID Fmtid;
    BOOL Named;

    *Found = NULL;
    for (;;)
    {
        if (End - Data < (LONG_PTR)sizeof(DWORD))
            return FALSE;
        memcpy(&StorageSize, Data, sizeof(StorageSize));
        if (!StorageSize)
            return TRUE;
        if (StorageSize < STORAGE_HEADER_SIZE + sizeof(DWORD) || StorageSize > (DWORD)(End - Data))
            return FALSE;
        memcpy(&Version, Data + sizeof(DWORD), sizeof(Version));
        memcpy(&Fmtid, Data + 2 * sizeof(DWORD), sizeof(Fmtid));
        if (Version != STORAGE_VERSION)
            return FALSE;
        Named = IsEqualGUID(&Fmtid, &FmtidNamedProperties);
        StorageEnd = Data + StorageSize;
        for (Value = Data + STORAGE_HEADER_SIZE;; Value += ValueSize)
        {
            if (StorageEnd - Value < (LONG_PTR)sizeof(DWORD))
                return FALSE;
            memcpy(&ValueSize, Value, sizeof(ValueSize));
            if (!ValueSize)
                break;
            if (ValueSize <= VALUE_HEADER_SIZE || ValueSize > (DWORD)(StorageEnd - Value))
                return FALSE;
            if (!Named)
                continue;
            memcpy(&NameSize, Value + sizeof(DWORD), sizeof(NameSize));
            if (NameSize < sizeof(WCHAR) || (NameSize & 1) || NameSize >= ValueSize - VALUE_HEADER_SIZE ||
                *(const WCHAR UNALIGNED *)(Value + VALUE_HEADER_SIZE + NameSize - sizeof(WCHAR)))
                return FALSE;
            if (!*Found && !lstrcmpiW((LPCWSTR)(Value + VALUE_HEADER_SIZE), Name))
            {
                *Found = Value + VALUE_HEADER_SIZE + NameSize;
                *FoundSize = ValueSize - VALUE_HEADER_SIZE - NameSize;
            }
        }
        Data = StorageEnd;
    }
}

HRESULT WINAPI PSGetNamedPropertyFromPropertyStorage(PCUSERIALIZEDPROPSTORAGE Storage, DWORD Size, LPCWSTR Name,
                                                     PROPVARIANT *Value)
{
    const BYTE *Found;
    DWORD FoundSize = 0;
    HRESULT hr;

    if (!Name)
        return E_POINTER;
    PropVariantInit(Value);
    if (!Storage)
        return E_POINTER;
    if (!*Name)
        return E_INVALIDARG;
    if (!FindNamedValue((const BYTE *)Storage, Size, Name, &Found, &FoundSize))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (!Found)
        return S_OK;
    if (FAILED(hr = StgDeserializePropVariant((const SERIALIZEDPROPERTYVALUE *)Found, FoundSize, Value)))
        PropVariantInit(Value);
    return hr;
}

HRESULT WINAPI PSFormatPropertyValue(IPropertyStore *Store, IPropertyDescription *Description,
                                     PROPDESC_FORMAT_FLAGS Flags, LPWSTR *Display)
{
    PROPERTYKEY Key;
    PROPVARIANT Value;
    HRESULT hr;

    if (FAILED(hr = IPropertyDescription_GetPropertyKey(Description, &Key)))
        return hr;
    PropVariantInit(&Value);
    if (FAILED(hr = IPropertyStore_GetValue(Store, &Key, &Value)))
        return hr;
    hr = IPropertyDescription_FormatForDisplay(Description, &Value, Flags, Display);
    PropVariantClear(&Value);
    return hr;
}

typedef struct _MULTIPLEX_STORE
{
    IPropertyStore IPropertyStore_iface;
    IPropertyStoreCapabilities IPropertyStoreCapabilities_iface;
    LONG Ref;
    IPropertyStore **Stores;
    DWORD Count;
} MULTIPLEX_STORE;

static inline MULTIPLEX_STORE *impl_from_IPropertyStore(IPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, MULTIPLEX_STORE, IPropertyStore_iface);
}

static inline MULTIPLEX_STORE *impl_from_IPropertyStoreCapabilities(IPropertyStoreCapabilities *iface)
{
    return CONTAINING_RECORD(iface, MULTIPLEX_STORE, IPropertyStoreCapabilities_iface);
}

static HRESULT WINAPI Multiplex_QueryInterface(IPropertyStore *iface, REFIID riid, void **ppv)
{
    MULTIPLEX_STORE *This = impl_from_IPropertyStore(iface);

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPropertyStore))
        *ppv = &This->IPropertyStore_iface;
    else if (IsEqualIID(riid, &IID_IPropertyStoreCapabilities))
        *ppv = &This->IPropertyStoreCapabilities_iface;
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*ppv);
    return S_OK;
}

static ULONG WINAPI Multiplex_AddRef(IPropertyStore *iface)
{
    return InterlockedIncrement(&impl_from_IPropertyStore(iface)->Ref);
}

static ULONG WINAPI Multiplex_Release(IPropertyStore *iface)
{
    MULTIPLEX_STORE *This = impl_from_IPropertyStore(iface);
    ULONG Ref = InterlockedDecrement(&This->Ref);
    DWORD Index;

    if (!Ref)
    {
        for (Index = 0; Index < This->Count; Index++)
            IPropertyStore_Release(This->Stores[Index]);
        free(This->Stores);
        free(This);
    }
    return Ref;
}

/* Walks the keys of all stores once each; stops at Wanted and returns it when found */
static HRESULT VisitKeys(MULTIPLEX_STORE *This, DWORD Wanted, DWORD *Count, PROPERTYKEY *Found)
{
    PROPERTYKEY *Seen = NULL, *Grown, Key;
    DWORD Store, Index, Keys, Unique = 0, Previous;
    HRESULT hr = S_OK;

    for (Store = 0; Store < This->Count && SUCCEEDED(hr); Store++)
    {
        if (FAILED(IPropertyStore_GetCount(This->Stores[Store], &Keys)))
            continue;
        for (Index = 0; Index < Keys; Index++)
        {
            if (FAILED(IPropertyStore_GetAt(This->Stores[Store], Index, &Key)))
                continue;
            for (Previous = 0; Previous < Unique && !IsEqualPropertyKey(Seen[Previous], Key); Previous++)
                ;
            if (Previous < Unique)
                continue;
            if (Unique == Wanted)
            {
                *Found = Key;
                free(Seen);
                return S_OK;
            }
            if (!(Grown = realloc(Seen, (Unique + 1) * sizeof(*Seen))))
            {
                hr = E_OUTOFMEMORY;
                break;
            }
            Seen = Grown;
            Seen[Unique++] = Key;
        }
    }
    free(Seen);
    if (FAILED(hr))
        return hr;
    if (Count)
        *Count = Unique;
    return Wanted == MAXDWORD ? S_OK : E_FAIL;
}

static HRESULT WINAPI Multiplex_GetCount(IPropertyStore *iface, DWORD *Count)
{
    *Count = 0;
    return VisitKeys(impl_from_IPropertyStore(iface), MAXDWORD, Count, NULL);
}

static HRESULT WINAPI Multiplex_GetAt(IPropertyStore *iface, DWORD Index, PROPERTYKEY *Key)
{
    if (Index == MAXDWORD)
        return E_FAIL;
    return VisitKeys(impl_from_IPropertyStore(iface), Index, NULL, Key);
}

static HRESULT WINAPI Multiplex_GetValue(IPropertyStore *iface, REFPROPERTYKEY Key, PROPVARIANT *Value)
{
    MULTIPLEX_STORE *This = impl_from_IPropertyStore(iface);
    DWORD Store;

    PropVariantInit(Value);
    for (Store = 0; Store < This->Count; Store++)
    {
        if (SUCCEEDED(IPropertyStore_GetValue(This->Stores[Store], Key, Value)) && Value->vt != VT_EMPTY)
            return S_OK;
        PropVariantClear(Value);
    }
    return S_OK;
}

static HRESULT WINAPI Multiplex_SetValue(IPropertyStore *iface, REFPROPERTYKEY Key, REFPROPVARIANT Value)
{
    return STG_E_ACCESSDENIED;
}

static HRESULT WINAPI Multiplex_Commit(IPropertyStore *iface)
{
    return STG_E_ACCESSDENIED;
}

static const IPropertyStoreVtbl MultiplexVtbl =
{
    Multiplex_QueryInterface,
    Multiplex_AddRef,
    Multiplex_Release,
    Multiplex_GetCount,
    Multiplex_GetAt,
    Multiplex_GetValue,
    Multiplex_SetValue,
    Multiplex_Commit,
};

static HRESULT WINAPI MultiplexCaps_QueryInterface(IPropertyStoreCapabilities *iface, REFIID riid, void **ppv)
{
    return Multiplex_QueryInterface(&impl_from_IPropertyStoreCapabilities(iface)->IPropertyStore_iface, riid, ppv);
}

static ULONG WINAPI MultiplexCaps_AddRef(IPropertyStoreCapabilities *iface)
{
    return Multiplex_AddRef(&impl_from_IPropertyStoreCapabilities(iface)->IPropertyStore_iface);
}

static ULONG WINAPI MultiplexCaps_Release(IPropertyStoreCapabilities *iface)
{
    return Multiplex_Release(&impl_from_IPropertyStoreCapabilities(iface)->IPropertyStore_iface);
}

static HRESULT WINAPI MultiplexCaps_IsPropertyWritable(IPropertyStoreCapabilities *iface, REFPROPERTYKEY Key)
{
    return S_OK;
}

static const IPropertyStoreCapabilitiesVtbl MultiplexCapsVtbl =
{
    MultiplexCaps_QueryInterface,
    MultiplexCaps_AddRef,
    MultiplexCaps_Release,
    MultiplexCaps_IsPropertyWritable,
};

HRESULT WINAPI PSCreateMultiplexPropertyStore(IUnknown **Stores, DWORD Count, REFIID riid, void **ppv)
{
    MULTIPLEX_STORE *This;
    HRESULT hr = S_OK;
    DWORD Index;

    *ppv = NULL;
    if (!Stores)
        return E_POINTER;
    for (Index = 0; Index < Count; Index++)
    {
        if (!Stores[Index])
            return E_POINTER;
    }
    if (!(This = calloc(1, sizeof(*This))) || (Count && !(This->Stores = calloc(Count, sizeof(*This->Stores)))))
    {
        free(This);
        return E_OUTOFMEMORY;
    }
    This->IPropertyStore_iface.lpVtbl = &MultiplexVtbl;
    This->IPropertyStoreCapabilities_iface.lpVtbl = &MultiplexCapsVtbl;
    This->Ref = 1;
    for (Index = 0; Index < Count && SUCCEEDED(hr); Index++)
    {
        if (SUCCEEDED(hr = IUnknown_QueryInterface(Stores[Index], &IID_IPropertyStore,
                                                   (void **)&This->Stores[This->Count])))
            This->Count++;
    }
    if (SUCCEEDED(hr))
        hr = IPropertyStore_QueryInterface(&This->IPropertyStore_iface, riid, ppv);
    IPropertyStore_Release(&This->IPropertyStore_iface);
    return hr;
}
