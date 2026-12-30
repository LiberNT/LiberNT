/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the property set storage and delayed multiplex property stores
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <propsys.h>
#include <propvarutil.h>

#define NO_SET ((ULONG)~0u)

static const FMTID FmtX = { 0x11111111, 0x2222, 0x3333, { 1, 2, 3, 4, 5, 6, 7, 8 } };
static const FMTID FmtY = { 0x99999999, 0x2222, 0x3333, { 1, 2, 3, 4, 5, 6, 7, 8 } };

static void SetI4(PROPVARIANT *Value, LONG Number)
{
    PropVariantInit(Value);
    Value->vt = VT_I4;
    Value->lVal = Number;
}

static IPropertySetStorage *CreateSetStorage(IStorage **Storage)
{
    IPropertySetStorage *Sets = NULL;
    ILockBytes *Bytes;

    CreateILockBytesOnHGlobal(NULL, TRUE, &Bytes);
    StgCreateDocfileOnILockBytes(Bytes, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, Storage);
    ILockBytes_Release(Bytes);
    IStorage_QueryInterface(*Storage, &IID_IPropertySetStorage, (void **)&Sets);
    return Sets;
}

static VOID CheckSet(PCSTR What, IPropertySetStorage *Sets, const FMTID *Fmtid, ULONG Count, const PROPID *Ids,
                     const LONG *Values)
{
    IPropertyStorage *Storage;
    PROPSPEC Spec;
    PROPVARIANT Value;
    STATPROPSTG Stat;
    IEnumSTATPROPSTG *Enum;
    ULONG Found = 0, i;
    HRESULT hr;

    hr = IPropertySetStorage_Open(Sets, Fmtid, STGM_READ | STGM_SHARE_EXCLUSIVE, &Storage);
    if (Count == NO_SET)
    {
        ok(hr == STG_E_FILENOTFOUND, "%s: open %lx\n", What, hr);
        if (SUCCEEDED(hr))
            IPropertyStorage_Release(Storage);
        return;
    }
    ok(hr == S_OK, "%s: open %lx\n", What, hr);
    if (FAILED(hr))
        return;
    IPropertyStorage_Enum(Storage, &Enum);
    while (IEnumSTATPROPSTG_Next(Enum, 1, &Stat, NULL) == S_OK)
    {
        Found++;
        CoTaskMemFree(Stat.lpwstrName);
    }
    IEnumSTATPROPSTG_Release(Enum);
    ok(Found == Count, "%s: %lu properties\n", What, Found);
    for (i = 0; i < Count; i++)
    {
        Spec.ulKind = PRSPEC_PROPID;
        Spec.propid = Ids[i];
        PropVariantInit(&Value);
        hr = IPropertyStorage_ReadMultiple(Storage, 1, &Spec, &Value);
        ok(hr == S_OK && (Value.vt == VT_I4 || Value.vt == VT_UI4) && Value.lVal == Values[i], "%s: pid %lu vt %u\n",
           What, Ids[i], Value.vt);
        PropVariantClear(&Value);
    }
    IPropertyStorage_Release(Storage);
}

static BOOL HasKey(IPropertyStore *Store, const PROPERTYKEY *Key)
{
    PROPERTYKEY Found;
    DWORD Count = 0, i;

    IPropertyStore_GetCount(Store, &Count);
    for (i = 0; i < Count; i++)
    {
        if (SUCCEEDED(IPropertyStore_GetAt(Store, i, &Found)) && IsEqualPropertyKey(Found, *Key))
            return TRUE;
    }
    return FALSE;
}

static VOID TestSetStorageStore(VOID)
{
    PROPERTYKEY A = { FmtX, 2 }, B = { FmtX, 3 }, C = { FmtY, 5 }, D = { FmtY, 6 }, Missing = { FmtY, 77 }, Key;
    static const PROPID XIds[] = { 2, 3 }, YIds[] = { 5, 6 };
    static const LONG XValues[] = { 1, 8 }, YValues[] = { 99, 3 };
    IPropertySetStorage *Sets;
    IPropertyStoreCapabilities *Caps;
    IPropertyStore *Store;
    IStorage *Storage;
    IUnknown *Unknown;
    PROPVARIANT Value;
    DWORD Count;
    HRESULT hr;

    Sets = CreateSetStorage(&Storage);
    ok(Sets != NULL, "no property set storage\n");
    if (!Sets)
        return;
    hr = PSCreatePropertyStoreFromPropertySetStorage(Sets, STGM_READWRITE, &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "create: %lx\n", hr);
    if (FAILED(hr))
        return;
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 0, "empty count %lu\n", Count);
    SetI4(&Value, 1);
    ok(IPropertyStore_SetValue(Store, &A, &Value) == S_OK, "set A\n");
    SetI4(&Value, 7);
    ok(IPropertyStore_SetValue(Store, &C, &Value) == S_OK, "set C\n");
    SetI4(&Value, 8);
    ok(IPropertyStore_SetValue(Store, &B, &Value) == S_OK, "set B\n");
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 3, "count %lu\n", Count);
    ok(IPropertyStore_GetAt(Store, 0, &Key) == S_OK && IsEqualPropertyKey(Key, A), "key 0\n");
    ok(IPropertyStore_GetAt(Store, 1, &Key) == S_OK && IsEqualPropertyKey(Key, C), "key 1\n");
    ok(IPropertyStore_GetAt(Store, 2, &Key) == S_OK && IsEqualPropertyKey(Key, B), "key 2\n");
    CheckSet("before commit", Sets, &FmtX, NO_SET, NULL, NULL);
    ok(IPropertyStore_GetValue(Store, &B, &Value) == S_OK && Value.vt == VT_I4 && Value.lVal == 8, "cached value\n");
    ok(IPropertyStore_GetValue(Store, &Missing, &Value) == S_OK && Value.vt == VT_EMPTY, "missing value\n");
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 4 && IPropertyStore_GetAt(Store, 3, &Key) == S_OK &&
       IsEqualPropertyKey(Key, Missing), "missing key cached, %lu keys\n", Count);
    ok(IPropertyStore_Commit(Store) == S_OK, "commit\n");
    CheckSet("X committed", Sets, &FmtX, 2, XIds, XValues);
    ok(IPropertyStore_Commit(Store) == S_OK, "commit again\n");
    PropVariantInit(&Value);
    ok(IPropertyStore_SetValue(Store, &A, &Value) == S_OK, "set empty\n");
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 4, "count after empty %lu\n", Count);
    ok(IPropertyStore_Commit(Store) == S_OK, "commit empty\n");
    CheckSet("X after delete", Sets, &FmtX, 1, XIds + 1, XValues + 1);
    SetI4(&Value, 1);
    IPropertyStore_SetValue(Store, &D, &Value);
    ok(IPropertyStore_QueryInterface(Store, &IID_IPropertyStoreCapabilities, (void **)&Caps) == S_OK, "capabilities\n");
    if (Caps)
    {
        ok(IPropertyStoreCapabilities_IsPropertyWritable(Caps, &A) == S_OK, "A writable\n");
        ok(IPropertyStoreCapabilities_IsPropertyWritable(Caps, &Missing) == S_OK, "missing writable\n");
        IPropertyStoreCapabilities_Release(Caps);
    }
    Unknown = (IUnknown *)(ULONG_PTR)1;
    ok(IPropertyStore_QueryInterface(Store, &IID_IPropertySetStorage, (void **)&Unknown) == E_NOINTERFACE && !Unknown,
       "set storage interface\n");
    IPropertyStore_Release(Store);
    CheckSet("Y uncommitted", Sets, &FmtY, 1, YIds, (const LONG[]){ 7 });

    hr = PSCreatePropertyStoreFromPropertySetStorage(Sets, STGM_READWRITE, &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "reopen: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 2 && HasKey(Store, &B) && HasKey(Store, &C),
           "reopened keys %lu\n", Count);
        ok(IPropertyStore_GetValue(Store, &C, &Value) == S_OK && Value.vt == VT_I4 && Value.lVal == 7, "loaded value\n");
        SetI4(&Value, 99);
        IPropertyStore_SetValue(Store, &C, &Value);
        SetI4(&Value, 3);
        IPropertyStore_SetValue(Store, &D, &Value);
        ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 3 &&
           IPropertyStore_GetAt(Store, 2, &Key) == S_OK && IsEqualPropertyKey(Key, D), "new key appended\n");
        ok(IPropertyStore_Commit(Store) == S_OK, "commit reopened\n");
        IPropertyStore_Release(Store);
    }
    CheckSet("Y merged", Sets, &FmtY, 2, YIds, YValues);

    hr = PSCreatePropertyStoreFromPropertySetStorage(Sets, STGM_READ, &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "read only: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        SetI4(&Value, 4);
        ok(IPropertyStore_SetValue(Store, &B, &Value) == STG_E_ACCESSDENIED, "read only set\n");
        ok(IPropertyStore_Commit(Store) == STG_E_ACCESSDENIED, "read only commit\n");
        IPropertyStore_Release(Store);
    }
    hr = PSCreatePropertyStoreFromPropertySetStorage(Sets, STGM_READ, &IID_IPropertyStoreCapabilities, (void **)&Unknown);
    ok(hr == S_OK, "capabilities iid: %lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);
    hr = PSCreatePropertyStoreFromPropertySetStorage(Sets, STGM_READ, &IID_IPropertySetStorage, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "set storage iid: %lx\n", hr);
    Unknown = (IUnknown *)(ULONG_PTR)0x77;
    hr = PSCreatePropertyStoreFromPropertySetStorage(NULL, STGM_READ, &IID_IPropertyStore, (void **)&Unknown);
    ok(hr == E_POINTER && Unknown == (IUnknown *)(ULONG_PTR)0x77, "no storage: %lx\n", hr);
    IPropertySetStorage_Release(Sets);
    IStorage_Release(Storage);
}

struct factory
{
    IDelayedPropertyStoreFactory IDelayedPropertyStoreFactory_iface;
    LONG Ref;
    IPropertyStore *Stores[3];
    DWORD Ids[3];
    DWORD Calls[8];
    DWORD Flags[8];
    ULONG CallCount;
};

static HRESULT WINAPI Factory_QueryInterface(IDelayedPropertyStoreFactory *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPropertyStoreFactory) ||
        IsEqualIID(riid, &IID_IDelayedPropertyStoreFactory))
    {
        *ppv = iface;
        IDelayedPropertyStoreFactory_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IDelayedPropertyStoreFactory *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, struct factory, IDelayedPropertyStoreFactory_iface)->Ref);
}

static ULONG WINAPI Factory_Release(IDelayedPropertyStoreFactory *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, struct factory, IDelayedPropertyStoreFactory_iface)->Ref);
}

static HRESULT WINAPI Factory_GetPropertyStore(IDelayedPropertyStoreFactory *iface, GETPROPERTYSTOREFLAGS Flags,
                                               IUnknown *Unknown, REFIID riid, void **ppv)
{
    ok(0, "GetPropertyStore called\n");
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_GetPropertyStoreForKeys(IDelayedPropertyStoreFactory *iface, const PROPERTYKEY *Keys,
                                                      UINT Count, GETPROPERTYSTOREFLAGS Flags, REFIID riid, void **ppv)
{
    ok(0, "GetPropertyStoreForKeys called\n");
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_GetDelayedPropertyStore(IDelayedPropertyStoreFactory *iface, GETPROPERTYSTOREFLAGS Flags,
                                                      DWORD Id, REFIID riid, void **ppv)
{
    struct factory *This = CONTAINING_RECORD(iface, struct factory, IDelayedPropertyStoreFactory_iface);
    ULONG i;

    ok(IsEqualIID(riid, &IID_IPropertyStore), "store %lu requested as another interface\n", Id);
    if (This->CallCount < ARRAYSIZE(This->Calls))
    {
        This->Calls[This->CallCount] = Id;
        This->Flags[This->CallCount] = Flags;
    }
    This->CallCount++;
    *ppv = NULL;
    for (i = 0; i < ARRAYSIZE(This->Ids); i++)
    {
        if (This->Ids[i] == Id)
            return This->Stores[i] ? IPropertyStore_QueryInterface(This->Stores[i], riid, ppv) : E_FAIL;
    }
    return E_INVALIDARG;
}

static const IDelayedPropertyStoreFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_GetPropertyStore,
    Factory_GetPropertyStoreForKeys,
    Factory_GetDelayedPropertyStore,
};

static IPropertyStore *MemoryStore(const PROPERTYKEY *Key, LONG Number, const PROPERTYKEY *Shared, LONG SharedNumber)
{
    IPropertyStore *Store = NULL;
    PROPVARIANT Value;

    PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Store);
    SetI4(&Value, Number);
    IPropertyStore_SetValue(Store, Key, &Value);
    SetI4(&Value, SharedNumber);
    IPropertyStore_SetValue(Store, Shared, &Value);
    return Store;
}

static VOID TestDelayedMultiplex(VOID)
{
    PROPERTYKEY K10 = { FmtX, 10 }, K20 = { FmtX, 20 }, Shared = { FmtX, 99 };
    static const DWORD Ids[] = { 10, 20, 30 };
    struct factory Factory;
    IPropertyStore *Store;
    PROPVARIANT Value;
    DWORD Count;
    HRESULT hr;
    ULONG i;

    ZeroMemory(&Factory, sizeof(Factory));
    Factory.IDelayedPropertyStoreFactory_iface.lpVtbl = (IDelayedPropertyStoreFactoryVtbl *)&FactoryVtbl;
    Factory.Ref = 1;
    Factory.Ids[0] = 10;
    Factory.Stores[0] = MemoryStore(&K10, 100, &Shared, 1);
    Factory.Ids[1] = 20;
    Factory.Stores[1] = MemoryStore(&K20, 200, &Shared, 2);
    Factory.Ids[2] = 30;

    hr = PSCreateDelayedMultiplexPropertyStore(GPS_DEFAULT, &Factory.IDelayedPropertyStoreFactory_iface, Ids, 2,
                                               &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK && Factory.Ref == 2 && !Factory.CallCount, "create: %lx ref %ld calls %lu\n", hr, Factory.Ref,
       Factory.CallCount);
    if (FAILED(hr))
        return;
    ok(IPropertyStore_GetValue(Store, &K20, &Value) == S_OK && Value.vt == VT_I4 && Value.lVal == 200, "K20\n");
    ok(Factory.CallCount == 2 && Factory.Calls[0] == 10 && Factory.Calls[1] == 20 && !Factory.Flags[0] &&
       !Factory.Flags[1], "first access loads %lu stores\n", Factory.CallCount);
    ok(IPropertyStore_GetValue(Store, &K10, &Value) == S_OK && Value.lVal == 100, "K10\n");
    ok(IPropertyStore_GetValue(Store, &Shared, &Value) == S_OK && Value.lVal == 1, "first store wins\n");
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 3, "count %lu\n", Count);
    ok(Factory.CallCount == 2, "stores loaded again: %lu\n", Factory.CallCount);
    SetI4(&Value, 5);
    ok(IPropertyStore_SetValue(Store, &K20, &Value) == STG_E_ACCESSDENIED, "set\n");
    ok(IPropertyStore_Commit(Store) == STG_E_ACCESSDENIED, "commit\n");
    IPropertyStore_Release(Store);
    ok(Factory.Ref == 1, "factory still referenced: %ld\n", Factory.Ref);

    Factory.CallCount = 0;
    hr = PSCreateDelayedMultiplexPropertyStore(GPS_READWRITE, &Factory.IDelayedPropertyStoreFactory_iface, Ids + 1, 2,
                                               &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "create with a failing store: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Count = 77;
        ok(IPropertyStore_GetCount(Store, &Count) == E_FAIL && Count == 0, "failing count %lu\n", Count);
        ok(Factory.CallCount == 2 && Factory.Calls[0] == 20 && Factory.Calls[1] == 30 &&
           Factory.Flags[0] == GPS_READWRITE, "failing load %lu\n", Factory.CallCount);
        ok(IPropertyStore_GetValue(Store, &K10, &Value) == S_OK && Value.vt == VT_EMPTY, "missing value\n");
        ok(Factory.CallCount == 3 && Factory.Calls[2] == 30, "failed store retried: %lu\n", Factory.CallCount);
        ok(IPropertyStore_GetValue(Store, &K20, &Value) == S_OK && Value.lVal == 200, "loaded store value\n");
        ok(Factory.CallCount == 3, "store found before the failing one was loaded again: %lu\n", Factory.CallCount);
        IPropertyStore_Release(Store);
    }
    hr = PSCreateDelayedMultiplexPropertyStore(GPS_DEFAULT, &Factory.IDelayedPropertyStoreFactory_iface, Ids, 0,
                                               &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "no stores: %lx\n", hr);
    if (SUCCEEDED(hr))
        IPropertyStore_Release(Store);
    hr = PSCreateDelayedMultiplexPropertyStore(GPS_DEFAULT, &Factory.IDelayedPropertyStoreFactory_iface, Ids, 1,
                                               &IID_IPropertyStoreCapabilities, (void **)&Store);
    ok(hr == S_OK, "capabilities: %lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release((IUnknown *)Store);
    Store = (IPropertyStore *)(ULONG_PTR)0x77;
    hr = PSCreateDelayedMultiplexPropertyStore(GPS_DEFAULT, NULL, Ids, 1, &IID_IPropertyStore, (void **)&Store);
    ok(hr == E_POINTER && !Store, "no factory: %lx\n", hr);
    for (i = 0; i < 2; i++)
        IPropertyStore_Release(Factory.Stores[i]);
}

START_TEST(SetStorageStores)
{
    CoInitialize(NULL);
    TestSetStorageStore();
    TestDelayedMultiplex();
    CoUninitialize();
}
