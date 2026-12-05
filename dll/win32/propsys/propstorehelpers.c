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
    IDelayedPropertyStoreFactory *Factory;
    DWORD *StoreIds;
    GETPROPERTYSTOREFLAGS Flags;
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
        {
            if (This->Stores[Index])
                IPropertyStore_Release(This->Stores[Index]);
        }
        if (This->Factory)
            IDelayedPropertyStoreFactory_Release(This->Factory);
        free(This->StoreIds);
        free(This->Stores);
        free(This);
    }
    return Ref;
}

static HRESULT LoadStore(MULTIPLEX_STORE *This, DWORD Index)
{
    HRESULT hr;

    if (This->Stores[Index] || !This->Factory)
        return S_OK;
    hr = IDelayedPropertyStoreFactory_GetDelayedPropertyStore(This->Factory, This->Flags, This->StoreIds[Index],
                                                              &IID_IPropertyStore, (void **)&This->Stores[Index]);
    if (FAILED(hr))
        This->Stores[Index] = NULL;
    return hr;
}

static HRESULT LoadStores(MULTIPLEX_STORE *This)
{
    HRESULT hr, Result = S_OK;
    DWORD Index;

    for (Index = 0; Index < This->Count; Index++)
    {
        if (FAILED(hr = LoadStore(This, Index)) && SUCCEEDED(Result))
            Result = hr;
    }
    return Result;
}

/* Walks the keys of all stores once each; stops at Wanted and returns it when found */
static HRESULT VisitKeys(MULTIPLEX_STORE *This, DWORD Wanted, DWORD *Count, PROPERTYKEY *Found)
{
    PROPERTYKEY *Seen = NULL, *Grown, Key;
    DWORD Store, Index, Keys, Unique = 0, Previous;
    HRESULT hr = S_OK;

    for (Store = 0; Store < This->Count && SUCCEEDED(hr); Store++)
    {
        if (!This->Stores[Store] || FAILED(IPropertyStore_GetCount(This->Stores[Store], &Keys)))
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
    MULTIPLEX_STORE *This = impl_from_IPropertyStore(iface);
    HRESULT hr;

    *Count = 0;
    if (FAILED(hr = LoadStores(This)))
        return hr;
    return VisitKeys(This, MAXDWORD, Count, NULL);
}

static HRESULT WINAPI Multiplex_GetAt(IPropertyStore *iface, DWORD Index, PROPERTYKEY *Key)
{
    MULTIPLEX_STORE *This = impl_from_IPropertyStore(iface);
    HRESULT hr;

    if (FAILED(hr = LoadStores(This)))
        return hr;
    if (Index == MAXDWORD)
        return E_FAIL;
    return VisitKeys(This, Index, NULL, Key);
}

static HRESULT WINAPI Multiplex_GetValue(IPropertyStore *iface, REFPROPERTYKEY Key, PROPVARIANT *Value)
{
    MULTIPLEX_STORE *This = impl_from_IPropertyStore(iface);
    DWORD Store;

    PropVariantInit(Value);
    for (Store = 0; Store < This->Count; Store++)
    {
        if (FAILED(LoadStore(This, Store)) || !This->Stores[Store])
            continue;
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

HRESULT WINAPI PSCreateDelayedMultiplexPropertyStore(GETPROPERTYSTOREFLAGS Flags, IDelayedPropertyStoreFactory *Factory,
                                                     const DWORD *StoreIds, DWORD Count, REFIID riid, void **ppv)
{
    MULTIPLEX_STORE *This;
    HRESULT hr;

    *ppv = NULL;
    if (!Factory || (Count && !StoreIds))
        return E_POINTER;
    if (!(This = calloc(1, sizeof(*This))) ||
        (Count && (!(This->Stores = calloc(Count, sizeof(*This->Stores))) ||
                   !(This->StoreIds = malloc(Count * sizeof(*This->StoreIds))))))
    {
        if (This)
        {
            free(This->Stores);
            free(This);
        }
        return E_OUTOFMEMORY;
    }
    This->IPropertyStore_iface.lpVtbl = &MultiplexVtbl;
    This->IPropertyStoreCapabilities_iface.lpVtbl = &MultiplexCapsVtbl;
    This->Ref = 1;
    This->Count = Count;
    if (Count)
        memcpy(This->StoreIds, StoreIds, Count * sizeof(*StoreIds));
    This->Flags = Flags;
    This->Factory = Factory;
    IDelayedPropertyStoreFactory_AddRef(Factory);
    hr = IPropertyStore_QueryInterface(&This->IPropertyStore_iface, riid, ppv);
    IPropertyStore_Release(&This->IPropertyStore_iface);
    return hr;
}

typedef struct _CACHED_VALUE
{
    PROPERTYKEY Key;
    PROPVARIANT Value;
    BOOL Dirty;
} CACHED_VALUE;

typedef struct _SET_STORE
{
    IPropertyStore IPropertyStore_iface;
    IPropertyStoreCapabilities IPropertyStoreCapabilities_iface;
    LONG Ref;
    IPropertySetStorage *Storage;
    DWORD Mode;
    CACHED_VALUE *Values;
    DWORD Count;
} SET_STORE;

static inline SET_STORE *set_store_from_IPropertyStore(IPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, SET_STORE, IPropertyStore_iface);
}

static inline SET_STORE *set_store_from_IPropertyStoreCapabilities(IPropertyStoreCapabilities *iface)
{
    return CONTAINING_RECORD(iface, SET_STORE, IPropertyStoreCapabilities_iface);
}

static BOOL SetStoreWritable(SET_STORE *This)
{
    return (This->Mode & (STGM_WRITE | STGM_READWRITE)) != 0;
}

static CACHED_VALUE *FindCachedValue(SET_STORE *This, REFPROPERTYKEY Key)
{
    DWORD Index;

    for (Index = 0; Index < This->Count; Index++)
    {
        if (IsEqualPropertyKey(This->Values[Index].Key, *Key))
            return &This->Values[Index];
    }
    return NULL;
}

static HRESULT AppendCachedValue(SET_STORE *This, REFPROPERTYKEY Key, REFPROPVARIANT Value, BOOL Dirty)
{
    CACHED_VALUE *Grown;
    HRESULT hr;

    if (!(Grown = realloc(This->Values, (This->Count + 1) * sizeof(*Grown))))
        return E_OUTOFMEMORY;
    This->Values = Grown;
    Grown += This->Count;
    PropVariantInit(&Grown->Value);
    if (FAILED(hr = PropVariantCopy(&Grown->Value, Value)))
        return hr;
    Grown->Key = *Key;
    Grown->Dirty = Dirty;
    This->Count++;
    return S_OK;
}

static HRESULT LoadPropertySet(SET_STORE *This, const FMTID *Fmtid)
{
    IPropertyStorage *Storage;
    IEnumSTATPROPSTG *Enum;
    STATPROPSTG Stat;
    PROPSPEC Spec;
    PROPVARIANT Value;
    PROPERTYKEY Key;
    HRESULT hr;

    if (FAILED(hr = IPropertySetStorage_Open(This->Storage, Fmtid, STGM_READ | STGM_SHARE_EXCLUSIVE, &Storage)))
        return hr;
    if (SUCCEEDED(hr = IPropertyStorage_Enum(Storage, &Enum)))
    {
        while (SUCCEEDED(hr) && IEnumSTATPROPSTG_Next(Enum, 1, &Stat, NULL) == S_OK)
        {
            CoTaskMemFree(Stat.lpwstrName);
            Spec.ulKind = PRSPEC_PROPID;
            Spec.propid = Stat.propid;
            PropVariantInit(&Value);
            if (SUCCEEDED(hr = IPropertyStorage_ReadMultiple(Storage, 1, &Spec, &Value)))
            {
                Key.fmtid = *Fmtid;
                Key.pid = Stat.propid;
                hr = AppendCachedValue(This, &Key, &Value, FALSE);
            }
            PropVariantClear(&Value);
        }
        IEnumSTATPROPSTG_Release(Enum);
    }
    IPropertyStorage_Release(Storage);
    return hr;
}

static HRESULT LoadPropertySets(SET_STORE *This)
{
    IEnumSTATPROPSETSTG *Enum;
    STATPROPSETSTG Stat;
    HRESULT hr;

    if (FAILED(hr = IPropertySetStorage_Enum(This->Storage, &Enum)))
        return hr;
    while (SUCCEEDED(hr) && IEnumSTATPROPSETSTG_Next(Enum, 1, &Stat, NULL) == S_OK)
        hr = LoadPropertySet(This, &Stat.fmtid);
    IEnumSTATPROPSETSTG_Release(Enum);
    return hr;
}

static HRESULT WINAPI SetStore_QueryInterface(IPropertyStore *iface, REFIID riid, void **ppv)
{
    SET_STORE *This = set_store_from_IPropertyStore(iface);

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

static ULONG WINAPI SetStore_AddRef(IPropertyStore *iface)
{
    return InterlockedIncrement(&set_store_from_IPropertyStore(iface)->Ref);
}

static ULONG WINAPI SetStore_Release(IPropertyStore *iface)
{
    SET_STORE *This = set_store_from_IPropertyStore(iface);
    ULONG Ref = InterlockedDecrement(&This->Ref);
    DWORD Index;

    if (!Ref)
    {
        for (Index = 0; Index < This->Count; Index++)
            PropVariantClear(&This->Values[Index].Value);
        free(This->Values);
        IPropertySetStorage_Release(This->Storage);
        free(This);
    }
    return Ref;
}

static HRESULT WINAPI SetStore_GetCount(IPropertyStore *iface, DWORD *Count)
{
    *Count = set_store_from_IPropertyStore(iface)->Count;
    return S_OK;
}

static HRESULT WINAPI SetStore_GetAt(IPropertyStore *iface, DWORD Index, PROPERTYKEY *Key)
{
    SET_STORE *This = set_store_from_IPropertyStore(iface);

    if (Index >= This->Count)
        return E_INVALIDARG;
    *Key = This->Values[Index].Key;
    return S_OK;
}

static HRESULT WINAPI SetStore_GetValue(IPropertyStore *iface, REFPROPERTYKEY Key, PROPVARIANT *Value)
{
    SET_STORE *This = set_store_from_IPropertyStore(iface);
    CACHED_VALUE *Cached = FindCachedValue(This, Key);

    PropVariantInit(Value);
    if (Cached)
        return PropVariantCopy(Value, &Cached->Value);
    AppendCachedValue(This, Key, Value, FALSE);
    return S_OK;
}

static HRESULT WINAPI SetStore_SetValue(IPropertyStore *iface, REFPROPERTYKEY Key, REFPROPVARIANT Value)
{
    SET_STORE *This = set_store_from_IPropertyStore(iface);
    CACHED_VALUE *Cached;
    PROPVARIANT Copy;
    HRESULT hr;

    if (!SetStoreWritable(This))
        return STG_E_ACCESSDENIED;
    if (!(Cached = FindCachedValue(This, Key)))
        return AppendCachedValue(This, Key, Value, TRUE);
    PropVariantInit(&Copy);
    if (FAILED(hr = PropVariantCopy(&Copy, Value)))
        return hr;
    PropVariantClear(&Cached->Value);
    Cached->Value = Copy;
    Cached->Dirty = TRUE;
    return S_OK;
}

static HRESULT CommitPropertySet(SET_STORE *This, const FMTID *Fmtid)
{
    IPropertyStorage *Storage;
    PROPSPEC Spec;
    DWORD Index;
    HRESULT hr;

    hr = IPropertySetStorage_Open(This->Storage, Fmtid, STGM_READWRITE | STGM_SHARE_EXCLUSIVE, &Storage);
    if (hr == STG_E_FILENOTFOUND)
        hr = IPropertySetStorage_Create(This->Storage, Fmtid, NULL, PROPSETFLAG_DEFAULT,
                                        STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, &Storage);
    if (FAILED(hr))
        return hr;
    for (Index = 0; Index < This->Count && SUCCEEDED(hr); Index++)
    {
        if (!This->Values[Index].Dirty || !IsEqualGUID(&This->Values[Index].Key.fmtid, Fmtid))
            continue;
        Spec.ulKind = PRSPEC_PROPID;
        Spec.propid = This->Values[Index].Key.pid;
        if (This->Values[Index].Value.vt == VT_EMPTY)
            hr = IPropertyStorage_DeleteMultiple(Storage, 1, &Spec);
        else
            hr = IPropertyStorage_WriteMultiple(Storage, 1, &Spec, &This->Values[Index].Value, PID_FIRST_USABLE);
    }
    if (SUCCEEDED(hr))
        hr = IPropertyStorage_Commit(Storage, STGC_DEFAULT);
    IPropertyStorage_Release(Storage);
    return hr;
}

static HRESULT WINAPI SetStore_Commit(IPropertyStore *iface)
{
    SET_STORE *This = set_store_from_IPropertyStore(iface);
    DWORD Index, Previous;
    HRESULT hr = S_OK;

    if (!SetStoreWritable(This))
        return STG_E_ACCESSDENIED;
    for (Index = 0; Index < This->Count && SUCCEEDED(hr); Index++)
    {
        if (!This->Values[Index].Dirty)
            continue;
        for (Previous = 0; Previous < Index; Previous++)
        {
            if (This->Values[Previous].Dirty &&
                IsEqualGUID(&This->Values[Previous].Key.fmtid, &This->Values[Index].Key.fmtid))
                break;
        }
        if (Previous == Index)
            hr = CommitPropertySet(This, &This->Values[Index].Key.fmtid);
    }
    if (SUCCEEDED(hr))
    {
        for (Index = 0; Index < This->Count; Index++)
            This->Values[Index].Dirty = FALSE;
    }
    return hr;
}

static const IPropertyStoreVtbl SetStoreVtbl =
{
    SetStore_QueryInterface,
    SetStore_AddRef,
    SetStore_Release,
    SetStore_GetCount,
    SetStore_GetAt,
    SetStore_GetValue,
    SetStore_SetValue,
    SetStore_Commit,
};

static HRESULT WINAPI SetStoreCaps_QueryInterface(IPropertyStoreCapabilities *iface, REFIID riid, void **ppv)
{
    return SetStore_QueryInterface(&set_store_from_IPropertyStoreCapabilities(iface)->IPropertyStore_iface, riid, ppv);
}

static ULONG WINAPI SetStoreCaps_AddRef(IPropertyStoreCapabilities *iface)
{
    return SetStore_AddRef(&set_store_from_IPropertyStoreCapabilities(iface)->IPropertyStore_iface);
}

static ULONG WINAPI SetStoreCaps_Release(IPropertyStoreCapabilities *iface)
{
    return SetStore_Release(&set_store_from_IPropertyStoreCapabilities(iface)->IPropertyStore_iface);
}

static HRESULT WINAPI SetStoreCaps_IsPropertyWritable(IPropertyStoreCapabilities *iface, REFPROPERTYKEY Key)
{
    return S_OK;
}

static const IPropertyStoreCapabilitiesVtbl SetStoreCapsVtbl =
{
    SetStoreCaps_QueryInterface,
    SetStoreCaps_AddRef,
    SetStoreCaps_Release,
    SetStoreCaps_IsPropertyWritable,
};

HRESULT WINAPI PSCreatePropertyStoreFromPropertySetStorage(IPropertySetStorage *Storage, DWORD Mode, REFIID riid,
                                                           void **ppv)
{
    SET_STORE *This;
    HRESULT hr;

    if (!Storage)
        return E_POINTER;
    *ppv = NULL;
    if (!(This = calloc(1, sizeof(*This))))
        return E_OUTOFMEMORY;
    This->IPropertyStore_iface.lpVtbl = &SetStoreVtbl;
    This->IPropertyStoreCapabilities_iface.lpVtbl = &SetStoreCapsVtbl;
    This->Ref = 1;
    This->Storage = Storage;
    This->Mode = Mode;
    IPropertySetStorage_AddRef(Storage);
    if (SUCCEEDED(hr = LoadPropertySets(This)))
        hr = IPropertyStore_QueryInterface(&This->IPropertyStore_iface, riid, ppv);
    IPropertyStore_Release(&This->IPropertyStore_iface);
    return hr;
}

typedef struct _STORE_ADAPTER
{
    IPropertySetStorage IPropertySetStorage_iface;
    IPropertyStore IPropertyStore_iface;
    IPropertyStoreCapabilities IPropertyStoreCapabilities_iface;
    LONG Ref;
    IPropertyStore *Store;
} STORE_ADAPTER;

typedef struct _ADAPTER_STORAGE
{
    IPropertyStorage IPropertyStorage_iface;
    LONG Ref;
    IPropertyStore *Store;
    FMTID Fmtid;
    BOOL Writable;
} ADAPTER_STORAGE;

typedef struct _ADAPTER_ENUM
{
    union
    {
        IEnumSTATPROPSETSTG Sets;
        IEnumSTATPROPSTG Props;
    } u;
    LONG Ref;
    BOOL IsSets;
    FMTID *Fmtids;
    PROPID *Ids;
    ULONG Count;
    ULONG Position;
} ADAPTER_ENUM;

static HRESULT CollectKeys(IPropertyStore *Store, const FMTID *Only, FMTID **Fmtids, PROPID **Ids, ULONG *Count)
{
    PROPERTYKEY Key;
    DWORD Keys = 0, Index;
    ULONG Found = 0, Seen;
    HRESULT hr;

    *Fmtids = NULL;
    *Ids = NULL;
    *Count = 0;
    if (FAILED(hr = IPropertyStore_GetCount(Store, &Keys)))
        return hr;
    if (!Keys)
        return S_OK;
    if (Only ? !(*Ids = calloc(Keys, sizeof(**Ids))) : !(*Fmtids = calloc(Keys, sizeof(**Fmtids))))
        return E_OUTOFMEMORY;
    for (Index = 0; Index < Keys; Index++)
    {
        if (FAILED(IPropertyStore_GetAt(Store, Index, &Key)))
            continue;
        if (Only)
        {
            if (IsEqualGUID(&Key.fmtid, Only))
                (*Ids)[Found++] = Key.pid;
            continue;
        }
        for (Seen = 0; Seen < Found && !IsEqualGUID(&(*Fmtids)[Seen], &Key.fmtid); Seen++)
            ;
        if (Seen == Found)
            (*Fmtids)[Found++] = Key.fmtid;
    }
    *Count = Found;
    return S_OK;
}

static const IEnumSTATPROPSETSTGVtbl AdapterSetEnumVtbl;
static const IEnumSTATPROPSTGVtbl AdapterPropEnumVtbl;

static HRESULT CreateAdapterEnum(BOOL IsSets, FMTID *Fmtids, PROPID *Ids, ULONG Count, ULONG Position, void **Out)
{
    ADAPTER_ENUM *This;

    if (!(This = calloc(1, sizeof(*This))))
    {
        free(Fmtids);
        free(Ids);
        return E_OUTOFMEMORY;
    }
    if (IsSets)
        This->u.Sets.lpVtbl = &AdapterSetEnumVtbl;
    else
        This->u.Props.lpVtbl = &AdapterPropEnumVtbl;
    This->Ref = 1;
    This->IsSets = IsSets;
    This->Fmtids = Fmtids;
    This->Ids = Ids;
    This->Count = Count;
    This->Position = Position;
    *Out = This;
    return S_OK;
}

static HRESULT WINAPI AdapterEnum_QueryInterface(ADAPTER_ENUM *This, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, This->IsSets ? &IID_IEnumSTATPROPSETSTG : &IID_IEnumSTATPROPSTG))
    {
        *ppv = This;
        InterlockedIncrement(&This->Ref);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI AdapterEnum_AddRef(ADAPTER_ENUM *This)
{
    return InterlockedIncrement(&This->Ref);
}

static ULONG WINAPI AdapterEnum_Release(ADAPTER_ENUM *This)
{
    ULONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
    {
        free(This->Fmtids);
        free(This->Ids);
        free(This);
    }
    return Ref;
}

static HRESULT AdapterEnum_Next(ADAPTER_ENUM *This, ULONG Wanted, void *Items, ULONG *Fetched)
{
    ULONG Done = 0;

    if (!Items || (Wanted > 1 && !Fetched))
        return E_INVALIDARG;
    for (; Done < Wanted && This->Position < This->Count; Done++, This->Position++)
    {
        if (This->IsSets)
        {
            STATPROPSETSTG *Set = (STATPROPSETSTG *)Items + Done;

            memset(Set, 0, sizeof(*Set));
            Set->fmtid = This->Fmtids[This->Position];
        }
        else
        {
            STATPROPSTG *Prop = (STATPROPSTG *)Items + Done;

            memset(Prop, 0, sizeof(*Prop));
            Prop->propid = This->Ids[This->Position];
        }
    }
    if (Fetched)
        *Fetched = Done;
    return Done == Wanted ? S_OK : S_FALSE;
}

static HRESULT AdapterEnum_Skip(ADAPTER_ENUM *This, ULONG Count)
{
    ULONG Left = This->Count - This->Position;

    This->Position += min(Count, Left);
    return Count <= Left ? S_OK : S_FALSE;
}

static HRESULT AdapterEnum_Clone(ADAPTER_ENUM *This, void **Out)
{
    FMTID *Fmtids = NULL;
    PROPID *Ids = NULL;

    *Out = NULL;
    if (This->Count && ((This->Fmtids && !(Fmtids = malloc(This->Count * sizeof(*Fmtids)))) ||
                        (This->Ids && !(Ids = malloc(This->Count * sizeof(*Ids))))))
    {
        free(Fmtids);
        return E_OUTOFMEMORY;
    }
    if (Fmtids)
        memcpy(Fmtids, This->Fmtids, This->Count * sizeof(*Fmtids));
    if (Ids)
        memcpy(Ids, This->Ids, This->Count * sizeof(*Ids));
    return CreateAdapterEnum(This->IsSets, Fmtids, Ids, This->Count, This->Position, Out);
}

static HRESULT WINAPI SetEnum_QueryInterface(IEnumSTATPROPSETSTG *iface, REFIID riid, void **ppv)
{
    return AdapterEnum_QueryInterface((ADAPTER_ENUM *)iface, riid, ppv);
}

static ULONG WINAPI SetEnum_AddRef(IEnumSTATPROPSETSTG *iface)
{
    return AdapterEnum_AddRef((ADAPTER_ENUM *)iface);
}

static ULONG WINAPI SetEnum_Release(IEnumSTATPROPSETSTG *iface)
{
    return AdapterEnum_Release((ADAPTER_ENUM *)iface);
}

static HRESULT WINAPI SetEnum_Next(IEnumSTATPROPSETSTG *iface, ULONG Wanted, STATPROPSETSTG *Items, ULONG *Fetched)
{
    return AdapterEnum_Next((ADAPTER_ENUM *)iface, Wanted, Items, Fetched);
}

static HRESULT WINAPI SetEnum_Skip(IEnumSTATPROPSETSTG *iface, ULONG Count)
{
    return AdapterEnum_Skip((ADAPTER_ENUM *)iface, Count);
}

static HRESULT WINAPI SetEnum_Reset(IEnumSTATPROPSETSTG *iface)
{
    ((ADAPTER_ENUM *)iface)->Position = 0;
    return S_OK;
}

static HRESULT WINAPI SetEnum_Clone(IEnumSTATPROPSETSTG *iface, IEnumSTATPROPSETSTG **Out)
{
    return AdapterEnum_Clone((ADAPTER_ENUM *)iface, (void **)Out);
}

static const IEnumSTATPROPSETSTGVtbl AdapterSetEnumVtbl =
{
    SetEnum_QueryInterface, SetEnum_AddRef, SetEnum_Release, SetEnum_Next, SetEnum_Skip, SetEnum_Reset, SetEnum_Clone,
};

static HRESULT WINAPI PropEnum_QueryInterface(IEnumSTATPROPSTG *iface, REFIID riid, void **ppv)
{
    return AdapterEnum_QueryInterface((ADAPTER_ENUM *)iface, riid, ppv);
}

static ULONG WINAPI PropEnum_AddRef(IEnumSTATPROPSTG *iface)
{
    return AdapterEnum_AddRef((ADAPTER_ENUM *)iface);
}

static ULONG WINAPI PropEnum_Release(IEnumSTATPROPSTG *iface)
{
    return AdapterEnum_Release((ADAPTER_ENUM *)iface);
}

static HRESULT WINAPI PropEnum_Next(IEnumSTATPROPSTG *iface, ULONG Wanted, STATPROPSTG *Items, ULONG *Fetched)
{
    return AdapterEnum_Next((ADAPTER_ENUM *)iface, Wanted, Items, Fetched);
}

static HRESULT WINAPI PropEnum_Skip(IEnumSTATPROPSTG *iface, ULONG Count)
{
    return AdapterEnum_Skip((ADAPTER_ENUM *)iface, Count);
}

static HRESULT WINAPI PropEnum_Reset(IEnumSTATPROPSTG *iface)
{
    ((ADAPTER_ENUM *)iface)->Position = 0;
    return S_OK;
}

static HRESULT WINAPI PropEnum_Clone(IEnumSTATPROPSTG *iface, IEnumSTATPROPSTG **Out)
{
    return AdapterEnum_Clone((ADAPTER_ENUM *)iface, (void **)Out);
}

static const IEnumSTATPROPSTGVtbl AdapterPropEnumVtbl =
{
    PropEnum_QueryInterface, PropEnum_AddRef, PropEnum_Release, PropEnum_Next, PropEnum_Skip, PropEnum_Reset,
    PropEnum_Clone,
};

static inline ADAPTER_STORAGE *impl_from_IPropertyStorage(IPropertyStorage *iface)
{
    return CONTAINING_RECORD(iface, ADAPTER_STORAGE, IPropertyStorage_iface);
}

static HRESULT WINAPI Storage_QueryInterface(IPropertyStorage *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPropertyStorage))
    {
        *ppv = iface;
        IPropertyStorage_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Storage_AddRef(IPropertyStorage *iface)
{
    return InterlockedIncrement(&impl_from_IPropertyStorage(iface)->Ref);
}

static ULONG WINAPI Storage_Release(IPropertyStorage *iface)
{
    ADAPTER_STORAGE *This = impl_from_IPropertyStorage(iface);
    ULONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
    {
        IPropertyStore_Release(This->Store);
        free(This);
    }
    return Ref;
}

static HRESULT WINAPI Storage_ReadMultiple(IPropertyStorage *iface, ULONG Count, const PROPSPEC *Specs,
                                           PROPVARIANT *Values)
{
    ADAPTER_STORAGE *This = impl_from_IPropertyStorage(iface);
    PROPERTYKEY Key;
    BOOL Found = FALSE;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
        PropVariantInit(&Values[Index]);
    for (Index = 0; Index < Count; Index++)
    {
        if (Specs[Index].ulKind != PRSPEC_PROPID)
            return S_FALSE;
    }
    Key.fmtid = This->Fmtid;
    for (Index = 0; Index < Count; Index++)
    {
        Key.pid = Specs[Index].propid;
        if (SUCCEEDED(IPropertyStore_GetValue(This->Store, &Key, &Values[Index])) && Values[Index].vt != VT_EMPTY)
            Found = TRUE;
        else
            PropVariantClear(&Values[Index]);
    }
    return Found ? S_OK : S_FALSE;
}

static HRESULT WINAPI Storage_WriteMultiple(IPropertyStorage *iface, ULONG Count, const PROPSPEC *Specs,
                                            const PROPVARIANT *Values, PROPID FirstId)
{
    ADAPTER_STORAGE *This = impl_from_IPropertyStorage(iface);
    PROPERTYKEY Key;
    HRESULT hr = S_OK;
    ULONG Index;

    if (!This->Writable)
        return STG_E_ACCESSDENIED;
    for (Index = 0; Index < Count; Index++)
    {
        if (Specs[Index].ulKind != PRSPEC_PROPID)
            return STG_E_INVALIDPARAMETER;
    }
    Key.fmtid = This->Fmtid;
    for (Index = 0; Index < Count && SUCCEEDED(hr); Index++)
    {
        Key.pid = Specs[Index].propid;
        hr = IPropertyStore_SetValue(This->Store, &Key, &Values[Index]);
    }
    return hr;
}

static HRESULT WINAPI Storage_DeleteMultiple(IPropertyStorage *iface, ULONG Count, const PROPSPEC *Specs)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_ReadPropertyNames(IPropertyStorage *iface, ULONG Count, const PROPID *Ids,
                                                LPOLESTR *Names)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_WritePropertyNames(IPropertyStorage *iface, ULONG Count, const PROPID *Ids,
                                                 const LPOLESTR *Names)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_DeletePropertyNames(IPropertyStorage *iface, ULONG Count, const PROPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_Commit(IPropertyStorage *iface, DWORD Flags)
{
    ADAPTER_STORAGE *This = impl_from_IPropertyStorage(iface);

    return This->Writable ? IPropertyStore_Commit(This->Store) : S_OK;
}

static HRESULT WINAPI Storage_Revert(IPropertyStorage *iface)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_Enum(IPropertyStorage *iface, IEnumSTATPROPSTG **Out)
{
    ADAPTER_STORAGE *This = impl_from_IPropertyStorage(iface);
    FMTID *Fmtids;
    PROPID *Ids;
    ULONG Count;
    HRESULT hr;

    *Out = NULL;
    if (FAILED(hr = CollectKeys(This->Store, &This->Fmtid, &Fmtids, &Ids, &Count)))
        return hr;
    return CreateAdapterEnum(FALSE, Fmtids, Ids, Count, 0, (void **)Out);
}

static HRESULT WINAPI Storage_SetTimes(IPropertyStorage *iface, const FILETIME *Created, const FILETIME *Accessed,
                                       const FILETIME *Modified)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_SetClass(IPropertyStorage *iface, REFCLSID Clsid)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Storage_Stat(IPropertyStorage *iface, STATPROPSETSTG *Stat)
{
    memset(Stat, 0, sizeof(*Stat));
    Stat->fmtid = impl_from_IPropertyStorage(iface)->Fmtid;
    return S_OK;
}

static const IPropertyStorageVtbl AdapterStorageVtbl =
{
    Storage_QueryInterface, Storage_AddRef, Storage_Release, Storage_ReadMultiple, Storage_WriteMultiple,
    Storage_DeleteMultiple, Storage_ReadPropertyNames, Storage_WritePropertyNames, Storage_DeletePropertyNames,
    Storage_Commit, Storage_Revert, Storage_Enum, Storage_SetTimes, Storage_SetClass, Storage_Stat,
};

static inline STORE_ADAPTER *impl_from_IPropertySetStorage(IPropertySetStorage *iface)
{
    return CONTAINING_RECORD(iface, STORE_ADAPTER, IPropertySetStorage_iface);
}

static inline STORE_ADAPTER *adapter_from_IPropertyStore(IPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, STORE_ADAPTER, IPropertyStore_iface);
}

static inline STORE_ADAPTER *adapter_from_IPropertyStoreCapabilities(IPropertyStoreCapabilities *iface)
{
    return CONTAINING_RECORD(iface, STORE_ADAPTER, IPropertyStoreCapabilities_iface);
}

static HRESULT Adapter_QueryInterface(STORE_ADAPTER *This, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPropertySetStorage))
        *ppv = &This->IPropertySetStorage_iface;
    else if (IsEqualIID(riid, &IID_IPropertyStore))
        *ppv = &This->IPropertyStore_iface;
    else if (IsEqualIID(riid, &IID_IPropertyStoreCapabilities))
        *ppv = &This->IPropertyStoreCapabilities_iface;
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&This->Ref);
    return S_OK;
}

static ULONG Adapter_Release(STORE_ADAPTER *This)
{
    ULONG Ref = InterlockedDecrement(&This->Ref);

    if (!Ref)
    {
        IPropertyStore_Release(This->Store);
        free(This);
    }
    return Ref;
}

static HRESULT WINAPI SetStorage_QueryInterface(IPropertySetStorage *iface, REFIID riid, void **ppv)
{
    return Adapter_QueryInterface(impl_from_IPropertySetStorage(iface), riid, ppv);
}

static ULONG WINAPI SetStorage_AddRef(IPropertySetStorage *iface)
{
    return InterlockedIncrement(&impl_from_IPropertySetStorage(iface)->Ref);
}

static ULONG WINAPI SetStorage_Release(IPropertySetStorage *iface)
{
    return Adapter_Release(impl_from_IPropertySetStorage(iface));
}

static HRESULT WINAPI SetStorage_Create(IPropertySetStorage *iface, REFFMTID Fmtid, const CLSID *Clsid, DWORD Flags,
                                        DWORD Mode, IPropertyStorage **Out)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI SetStorage_Open(IPropertySetStorage *iface, REFFMTID Fmtid, DWORD Mode, IPropertyStorage **Out)
{
    STORE_ADAPTER *This = impl_from_IPropertySetStorage(iface);
    ADAPTER_STORAGE *Storage;

    *Out = NULL;
    if (!(Storage = calloc(1, sizeof(*Storage))))
        return E_OUTOFMEMORY;
    Storage->IPropertyStorage_iface.lpVtbl = &AdapterStorageVtbl;
    Storage->Ref = 1;
    Storage->Store = This->Store;
    IPropertyStore_AddRef(Storage->Store);
    Storage->Fmtid = *Fmtid;
    Storage->Writable = (Mode & 3) != STGM_READ;
    *Out = &Storage->IPropertyStorage_iface;
    return S_OK;
}

static HRESULT WINAPI SetStorage_Delete(IPropertySetStorage *iface, REFFMTID Fmtid)
{
    return STG_E_ACCESSDENIED;
}

static HRESULT WINAPI SetStorage_Enum(IPropertySetStorage *iface, IEnumSTATPROPSETSTG **Out)
{
    STORE_ADAPTER *This = impl_from_IPropertySetStorage(iface);
    FMTID *Fmtids;
    PROPID *Ids;
    ULONG Count;
    HRESULT hr;

    *Out = NULL;
    if (FAILED(hr = CollectKeys(This->Store, NULL, &Fmtids, &Ids, &Count)))
        return hr;
    return CreateAdapterEnum(TRUE, Fmtids, Ids, Count, 0, (void **)Out);
}

static const IPropertySetStorageVtbl AdapterSetStorageVtbl =
{
    SetStorage_QueryInterface, SetStorage_AddRef, SetStorage_Release, SetStorage_Create, SetStorage_Open,
    SetStorage_Delete, SetStorage_Enum,
};

static HRESULT WINAPI AdapterStore_QueryInterface(IPropertyStore *iface, REFIID riid, void **ppv)
{
    return Adapter_QueryInterface(adapter_from_IPropertyStore(iface), riid, ppv);
}

static ULONG WINAPI AdapterStore_AddRef(IPropertyStore *iface)
{
    return InterlockedIncrement(&adapter_from_IPropertyStore(iface)->Ref);
}

static ULONG WINAPI AdapterStore_Release(IPropertyStore *iface)
{
    return Adapter_Release(adapter_from_IPropertyStore(iface));
}

static HRESULT WINAPI AdapterStore_GetCount(IPropertyStore *iface, DWORD *Count)
{
    return IPropertyStore_GetCount(adapter_from_IPropertyStore(iface)->Store, Count);
}

static HRESULT WINAPI AdapterStore_GetAt(IPropertyStore *iface, DWORD Index, PROPERTYKEY *Key)
{
    return IPropertyStore_GetAt(adapter_from_IPropertyStore(iface)->Store, Index, Key);
}

static HRESULT WINAPI AdapterStore_GetValue(IPropertyStore *iface, REFPROPERTYKEY Key, PROPVARIANT *Value)
{
    return IPropertyStore_GetValue(adapter_from_IPropertyStore(iface)->Store, Key, Value);
}

static HRESULT WINAPI AdapterStore_SetValue(IPropertyStore *iface, REFPROPERTYKEY Key, REFPROPVARIANT Value)
{
    return IPropertyStore_SetValue(adapter_from_IPropertyStore(iface)->Store, Key, Value);
}

static HRESULT WINAPI AdapterStore_Commit(IPropertyStore *iface)
{
    return IPropertyStore_Commit(adapter_from_IPropertyStore(iface)->Store);
}

static const IPropertyStoreVtbl AdapterStoreVtbl =
{
    AdapterStore_QueryInterface, AdapterStore_AddRef, AdapterStore_Release, AdapterStore_GetCount, AdapterStore_GetAt,
    AdapterStore_GetValue, AdapterStore_SetValue, AdapterStore_Commit,
};

static HRESULT WINAPI AdapterCaps_QueryInterface(IPropertyStoreCapabilities *iface, REFIID riid, void **ppv)
{
    return Adapter_QueryInterface(adapter_from_IPropertyStoreCapabilities(iface), riid, ppv);
}

static ULONG WINAPI AdapterCaps_AddRef(IPropertyStoreCapabilities *iface)
{
    return InterlockedIncrement(&adapter_from_IPropertyStoreCapabilities(iface)->Ref);
}

static ULONG WINAPI AdapterCaps_Release(IPropertyStoreCapabilities *iface)
{
    return Adapter_Release(adapter_from_IPropertyStoreCapabilities(iface));
}

static HRESULT WINAPI AdapterCaps_IsPropertyWritable(IPropertyStoreCapabilities *iface, REFPROPERTYKEY Key)
{
    IPropertyStoreCapabilities *Inner;
    HRESULT hr;

    if (FAILED(IPropertyStore_QueryInterface(adapter_from_IPropertyStoreCapabilities(iface)->Store,
                                             &IID_IPropertyStoreCapabilities, (void **)&Inner)))
        return S_OK;
    hr = IPropertyStoreCapabilities_IsPropertyWritable(Inner, Key);
    IPropertyStoreCapabilities_Release(Inner);
    return hr;
}

static const IPropertyStoreCapabilitiesVtbl AdapterCapsVtbl =
{
    AdapterCaps_QueryInterface, AdapterCaps_AddRef, AdapterCaps_Release, AdapterCaps_IsPropertyWritable,
};

HRESULT WINAPI PSCreateAdapterFromPropertyStore(IPropertyStore *Store, REFIID riid, void **ppv)
{
    STORE_ADAPTER *This;
    HRESULT hr;

    if (!Store)
        return E_POINTER;
    *ppv = NULL;
    if (!(This = calloc(1, sizeof(*This))))
        return E_OUTOFMEMORY;
    This->IPropertySetStorage_iface.lpVtbl = &AdapterSetStorageVtbl;
    This->IPropertyStore_iface.lpVtbl = &AdapterStoreVtbl;
    This->IPropertyStoreCapabilities_iface.lpVtbl = &AdapterCapsVtbl;
    This->Ref = 1;
    This->Store = Store;
    IPropertyStore_AddRef(Store);
    hr = Adapter_QueryInterface(This, riid, ppv);
    Adapter_Release(This);
    return hr;
}

HRESULT WINAPI PSGetPropertyValue(IPropertyStore *Store, IPropertyDescription *Description, PROPVARIANT *Value)
{
    PROPERTYKEY Key;
    HRESULT hr;

    PropVariantInit(Value);
    if (FAILED(hr = IPropertyDescription_GetPropertyKey(Description, &Key)))
        return hr;
    return IPropertyStore_GetValue(Store, &Key, Value);
}

HRESULT WINAPI PSSetPropertyValue(IPropertyStore *Store, IPropertyDescription *Description, REFPROPVARIANT Value)
{
    PROPERTYKEY Key;
    HRESULT hr;

    if (FAILED(hr = IPropertyDescription_GetPropertyKey(Description, &Key)))
        return hr;
    return IPropertyStore_SetValue(Store, &Key, Value);
}
