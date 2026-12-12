/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PSGetPropertyFromPropertyStorage, PSFormatPropertyValue and PSCreateMultiplexPropertyStore
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <propsys.h>
#include <propvarutil.h>
#include <propkey.h>

static VOID PutString(IPropertyStore *Store, const PROPERTYKEY *Key, PCWSTR Text)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (LPWSTR)Text;
    IPropertyStore_SetValue(Store, Key, &Value);
}

static VOID PutNumber(IPropertyStore *Store, const PROPERTYKEY *Key, VARTYPE Type, ULONGLONG Number)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    Value.vt = Type;
    Value.uhVal.QuadPart = Number;
    IPropertyStore_SetValue(Store, Key, &Value);
}

static BOOL IsString(const PROPVARIANT *Value, PCWSTR Expected)
{
    return Value->vt == VT_LPWSTR && !wcscmp(Value->pwszVal, Expected);
}

static VOID TestStorage(IPropertyStore *Store)
{
    IPersistSerializedPropStorage *Serialized;
    SERIALIZEDPROPSTORAGE *Blob = NULL;
    BYTE Terminator[4] = { 0 };
    PROPVARIANT Value;
    DWORD Size = 0;
    HRESULT hr;

    hr = IPropertyStore_QueryInterface(Store, &IID_IPersistSerializedPropStorage, (void **)&Serialized);
    ok(hr == S_OK, "serialized storage: %lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IPersistSerializedPropStorage_GetPropertyStorage(Serialized, &Blob, &Size);
    ok(hr == S_OK && Blob && Size > 8, "serialize: %lx %lu\n", hr, Size);
    IPersistSerializedPropStorage_Release(Serialized);
    if (FAILED(hr))
        return;

    hr = PSGetPropertyFromPropertyStorage(Blob, Size, &PKEY_Title, &Value);
    ok(hr == S_OK && IsString(&Value, L"alpha"), "title: %lx %x\n", hr, Value.vt);
    PropVariantClear(&Value);
    hr = PSGetPropertyFromPropertyStorage(Blob, Size, &PKEY_Size, &Value);
    ok(hr == S_OK && Value.vt == VT_UI8 && Value.uhVal.QuadPart == 12345, "size: %lx %x\n", hr, Value.vt);
    PropVariantClear(&Value);
    Value.vt = 0x77;
    hr = PSGetPropertyFromPropertyStorage(Blob, Size, &PKEY_Comment, &Value);
    ok(hr == S_OK && Value.vt == VT_EMPTY, "missing: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetPropertyFromPropertyStorage(Blob, Size - 4, &PKEY_Title, &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && Value.vt == VT_EMPTY, "short by 4: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetPropertyFromPropertyStorage(Blob, 8, &PKEY_Title, &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && Value.vt == VT_EMPTY, "8 bytes: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetPropertyFromPropertyStorage(Blob, 0, &PKEY_Title, &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && Value.vt == VT_EMPTY, "no bytes: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetPropertyFromPropertyStorage(NULL, 0, &PKEY_Title, &Value);
    ok(hr == E_POINTER && Value.vt == VT_EMPTY, "NULL: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Terminator, sizeof(Terminator), &PKEY_Title, &Value);
    ok(hr == S_OK && Value.vt == VT_EMPTY, "terminator only: %lx %x\n", hr, Value.vt);
    CoTaskMemFree(Blob);
}

static VOID TestFormat(IPropertyStore *Store)
{
    static const struct
    {
        const PROPERTYKEY *Key;
        PROPDESC_FORMAT_FLAGS Flags;
        HRESULT Result;
        PCWSTR Text;
    } Tests[] =
    {
        { &PKEY_Title, PDFF_DEFAULT, S_OK, L"alpha" }, { &PKEY_Title, PDFF_ALWAYSKB, S_OK, L"alpha" },
        { &PKEY_Size, PDFF_DEFAULT, S_OK, L"12.0 KB" }, { &PKEY_Size, PDFF_ALWAYSKB, S_OK, L"13 KB" },
        { &PKEY_Size, PDFF_NOAUTOREADINGORDER, S_OK, L"12.0 KB" }, { &PKEY_Rating, PDFF_DEFAULT, S_OK, L"3 Stars" },
        { &PKEY_Comment, PDFF_DEFAULT, S_FALSE, L"" },
    };
    IPropertyDescription *Description;
    LPWSTR Text;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        hr = PSGetPropertyDescription(Tests[i].Key, &IID_IPropertyDescription, (void **)&Description);
        ok(hr == S_OK, "description %u: %lx\n", i, hr);
        if (FAILED(hr))
            continue;
        Text = NULL;
        hr = PSFormatPropertyValue(Store, Description, Tests[i].Flags, &Text);
        ok(hr == Tests[i].Result && Text && !wcscmp(Text, Tests[i].Text), "format %u: %lx [%ls]\n", i, hr,
           Text ? Text : L"(null)");
        CoTaskMemFree(Text);
        IPropertyDescription_Release(Description);
    }
    hr = PSGetPropertyDescription(&PKEY_Comment, &IID_IPropertyDescription, (void **)&Description);
    if (SUCCEEDED(hr))
    {
        PROPVARIANT Empty;

        PropVariantInit(&Empty);
        Text = NULL;
        hr = IPropertyDescription_FormatForDisplay(Description, &Empty, PDFF_DEFAULT, &Text);
        ok(hr == S_FALSE && Text && !*Text, "empty value: %lx [%ls]\n", hr, Text ? Text : L"(null)");
        CoTaskMemFree(Text);
        IPropertyDescription_Release(Description);
    }
}

static VOID TestMultiplex(IPropertyStore *First, IPropertyStore *Second)
{
    static const PROPERTYKEY *const Union[] = { &PKEY_Title, &PKEY_Size, &PKEY_Rating, &PKEY_Comment, &PKEY_Author };
    IPropertyStoreCapabilities *Capabilities;
    IUnknown *Stores[3];
    IPropertyStore *Store, *Empty;
    PROPERTYKEY Key;
    PROPVARIANT Value;
    BOOL Seen[ARRAYSIZE(Union)] = { 0 };
    IStream *Stream;
    DWORD Count, i, j;
    HRESULT hr;

    Stores[0] = (IUnknown *)First;
    Stores[1] = (IUnknown *)Second;
    Stores[2] = NULL;
    hr = PSCreateMultiplexPropertyStore(Stores, 2, &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "create: %lx\n", hr);
    if (FAILED(hr))
        return;
    Count = 77;
    hr = IPropertyStore_GetCount(Store, &Count);
    ok(hr == S_OK && Count == ARRAYSIZE(Union), "count: %lx %lu\n", hr, Count);
    for (i = 0; i < Count && i < 8; i++)
    {
        hr = IPropertyStore_GetAt(Store, i, &Key);
        for (j = 0; j < ARRAYSIZE(Union) && !IsEqualPropertyKey(Key, *Union[j]); j++)
            ;
        ok(hr == S_OK && j < ARRAYSIZE(Union) && !Seen[j], "key %lu: %lx %lu\n", i, hr, j);
        if (j < ARRAYSIZE(Union))
            Seen[j] = TRUE;
    }
    ok(IPropertyStore_GetAt(Store, Count, &Key) == E_FAIL, "key past the end\n");
    hr = IPropertyStore_GetValue(Store, &PKEY_Title, &Value);
    ok(hr == S_OK && IsString(&Value, L"alpha"), "title from the first store: %lx\n", hr);
    PropVariantClear(&Value);
    hr = IPropertyStore_GetValue(Store, &PKEY_Comment, &Value);
    ok(hr == S_OK && IsString(&Value, L"note"), "comment from the second store: %lx\n", hr);
    PropVariantClear(&Value);
    Value.vt = 0x77;
    hr = IPropertyStore_GetValue(Store, &PKEY_Keywords, &Value);
    ok(hr == S_OK && Value.vt == VT_EMPTY, "missing: %lx %x\n", hr, Value.vt);
    PropVariantInit(&Value);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (LPWSTR)L"changed";
    ok(IPropertyStore_SetValue(Store, &PKEY_Title, &Value) == STG_E_ACCESSDENIED, "set title\n");
    ok(IPropertyStore_SetValue(Store, &PKEY_Keywords, &Value) == STG_E_ACCESSDENIED, "set new key\n");
    ok(IPropertyStore_Commit(Store) == STG_E_ACCESSDENIED, "commit\n");
    hr = IPropertyStore_GetValue(First, &PKEY_Title, &Value);
    ok(hr == S_OK && IsString(&Value, L"alpha"), "first store changed\n");
    PropVariantClear(&Value);
    hr = IPropertyStore_QueryInterface(Store, &IID_IPropertyStoreCapabilities, (void **)&Capabilities);
    ok(hr == S_OK, "capabilities: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IPropertyStoreCapabilities_IsPropertyWritable(Capabilities, &PKEY_Title) == S_OK, "title writable\n");
        ok(IPropertyStoreCapabilities_IsPropertyWritable(Capabilities, &PKEY_Comment) == S_OK, "comment writable\n");
        IPropertyStoreCapabilities_Release(Capabilities);
    }
    IPropertyStore_Release(Store);

    Store = (IPropertyStore *)(ULONG_PTR)0x77;
    ok(PSCreateMultiplexPropertyStore(Stores, 3, &IID_IPropertyStore, (void **)&Store) == E_POINTER, "NULL store\n");
    Store = (IPropertyStore *)(ULONG_PTR)0x77;
    ok(PSCreateMultiplexPropertyStore(NULL, 0, &IID_IPropertyStore, (void **)&Store) == E_POINTER && Store == NULL,
       "NULL array\n");
    Store = (IPropertyStore *)(ULONG_PTR)0x77;
    ok(PSCreateMultiplexPropertyStore(Stores, 2, &IID_IPropertyDescription, (void **)&Store) == E_NOINTERFACE &&
       Store == NULL, "wrong interface\n");
    hr = PSCreateMultiplexPropertyStore(Stores, 0, &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "no stores: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 0, "no stores: %lu keys\n", Count);
        IPropertyStore_Release(Store);
    }
    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    Stores[0] = (IUnknown *)Stream;
    Store = (IPropertyStore *)(ULONG_PTR)0x77;
    ok(PSCreateMultiplexPropertyStore(Stores, 2, &IID_IPropertyStore, (void **)&Store) == E_NOINTERFACE && Store == NULL,
       "not a property store\n");
    IStream_Release(Stream);

    PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Empty);
    PropVariantInit(&Value);
    IPropertyStore_SetValue(Empty, &PKEY_Title, &Value);
    Stores[0] = (IUnknown *)Empty;
    hr = PSCreateMultiplexPropertyStore(Stores, 2, &IID_IPropertyStore, (void **)&Store);
    ok(hr == S_OK, "empty first: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IPropertyStore_GetValue(Store, &PKEY_Title, &Value);
        ok(hr == S_OK && IsString(&Value, L"beta"), "empty value skipped: %lx\n", hr);
        PropVariantClear(&Value);
        ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 3, "empty first: %lu keys\n", Count);
        IPropertyStore_Release(Store);
    }
    IPropertyStore_Release(Empty);
}

static const GUID FmtidTest = { 0x11112222, 0x3333, 0x4444, { 1, 2, 3, 4, 5, 6, 7, 8 } };
static const GUID FmtidNamed = { 0xd5cdd505, 0x2e9c, 0x101b, { 0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae } };
static BYTE Blob[1024];
static ULONG BlobSize;

static VOID Append(const void *Data, ULONG Size)
{
    memcpy(Blob + BlobSize, Data, Size);
    BlobSize += Size;
}

static VOID AppendDword(DWORD Value)
{
    Append(&Value, sizeof(Value));
}

static ULONG BeginStorage(const GUID *Fmtid)
{
    ULONG Start = BlobSize;

    AppendDword(0);
    AppendDword(0x53505331);
    Append(Fmtid, sizeof(*Fmtid));
    return Start;
}

static VOID EndStorage(ULONG Start)
{
    AppendDword(0);
    *(DWORD UNALIGNED *)(Blob + Start) = BlobSize - Start;
}

static VOID AppendValue(const PROPVARIANT *Value, DWORD Id, PCWSTR Name)
{
    SERIALIZEDPROPERTYVALUE *Serialized;
    ULONG Size, Start = BlobSize;
    BYTE Zero = 0;

    StgSerializePropVariant(Value, &Serialized, &Size);
    AppendDword(0);
    if (Name)
    {
        AppendDword((DWORD)(wcslen(Name) + 1) * sizeof(WCHAR));
        Append(&Zero, 1);
        Append(Name, (ULONG)(wcslen(Name) + 1) * sizeof(WCHAR));
    }
    else
    {
        AppendDword(Id);
        Append(&Zero, 1);
    }
    Append(Serialized, Size);
    CoTaskMemFree(Serialized);
    *(DWORD UNALIGNED *)(Blob + Start) = BlobSize - Start;
}

static VOID TestNamedStorage(VOID)
{
    static const struct { PCWSTR Name; HRESULT Result; VARTYPE Type; } Lookups[] =
    {
        { L"Alpha", S_OK, VT_I4 }, { L"alpha", S_OK, VT_I4 }, { L"beta", S_OK, VT_LPWSTR }, { L"missing", S_OK, VT_EMPTY },
        { L"", E_INVALIDARG, VT_EMPTY },
    };
    PROPERTYKEY Key = { FmtidTest, 2 };
    IPersistSerializedPropStorage *Serialized;
    SERIALIZEDPROPSTORAGE *Copy = NULL;
    PROPVARIANT Number, Text, Value;
    IPropertyStore *Store;
    DWORD Count, Size = 0;
    ULONG Start;
    HRESULT hr;
    UINT i;

    PropVariantInit(&Number);
    Number.vt = VT_I4;
    Number.lVal = 7;
    PropVariantInit(&Text);
    Text.vt = VT_LPWSTR;
    Text.pwszVal = (LPWSTR)L"b";
    BlobSize = 0;
    Start = BeginStorage(&FmtidTest);
    AppendValue(&Text, 2, NULL);
    EndStorage(Start);
    Start = BeginStorage(&FmtidNamed);
    AppendValue(&Number, 0, L"Alpha");
    AppendValue(&Text, 0, L"beta");
    EndStorage(Start);
    AppendDword(0);

    for (i = 0; i < ARRAYSIZE(Lookups); i++)
    {
        Value.vt = 0x77;
        hr = PSGetNamedPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Blob, BlobSize, Lookups[i].Name, &Value);
        ok(hr == Lookups[i].Result && Value.vt == Lookups[i].Type, "name %u: %lx %x\n", i, hr, Value.vt);
        if (Value.vt == VT_I4)
            ok(Value.lVal == 7, "name %u: %ld\n", i, Value.lVal);
        if (Value.vt == VT_LPWSTR)
            ok(!wcscmp(Value.pwszVal, L"b"), "name %u: %ls\n", i, Value.pwszVal);
        PropVariantClear(&Value);
    }
    Value.vt = 0x77;
    hr = PSGetNamedPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Blob, BlobSize, NULL, &Value);
    ok(hr == E_POINTER && Value.vt == 0x77, "NULL name: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetNamedPropertyFromPropertyStorage(NULL, 0, L"Alpha", &Value);
    ok(hr == E_POINTER && Value.vt == VT_EMPTY, "NULL storage: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetNamedPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Blob, BlobSize - 4, L"Alpha", &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && Value.vt == VT_EMPTY, "no terminator: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetNamedPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Blob, 40, L"Alpha", &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && Value.vt == VT_EMPTY, "40 bytes: %lx %x\n", hr, Value.vt);
    Value.vt = 0x77;
    hr = PSGetNamedPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Blob, 0, L"Alpha", &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_DATA) && Value.vt == VT_EMPTY, "no bytes: %lx %x\n", hr, Value.vt);

    hr = PSGetPropertyFromPropertyStorage((PCUSERIALIZEDPROPSTORAGE)Blob, BlobSize, &Key, &Value);
    ok(hr == S_OK && IsString(&Value, L"b"), "keyed value next to named ones: %lx %x\n", hr, Value.vt);
    PropVariantClear(&Value);

    PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Store);
    IPropertyStore_QueryInterface(Store, &IID_IPersistSerializedPropStorage, (void **)&Serialized);
    hr = IPersistSerializedPropStorage_SetPropertyStorage(Serialized, (PCUSERIALIZEDPROPSTORAGE)Blob, BlobSize);
    ok(hr == S_OK, "load: %lx\n", hr);
    ok(IPropertyStore_GetCount(Store, &Count) == S_OK && Count == 1, "keys: %lu\n", Count);
    hr = IPersistSerializedPropStorage_GetPropertyStorage(Serialized, &Copy, &Size);
    ok(hr == S_OK && Size == BlobSize && Copy && !memcmp(Copy, Blob, Size), "round trip: %lx %lu of %lu\n", hr, Size,
       BlobSize);
    CoTaskMemFree(Copy);
    IPersistSerializedPropStorage_Release(Serialized);
    IPropertyStore_Release(Store);
}

static VOID TestAdapter(VOID)
{
    IPropertySetStorage *Sets;
    IPropertyStorage *Storage;
    IEnumSTATPROPSETSTG *SetEnum;
    IEnumSTATPROPSTG *PropEnum;
    IPropertyStore *Store, *Inner;
    STATPROPSETSTG SetStat;
    STATPROPSTG PropStat;
    PROPVARIANT Value, Values[2];
    PROPSPEC Specs[2];
    PROPID Id = 2;
    LPOLESTR Name = NULL;
    FILETIME Time = { 0 };
    BOOL SawSummary = FALSE, SawStorage = FALSE, SawTitle = FALSE, SawAuthor = FALSE;
    IUnknown *Unknown;
    ULONG Fetched, Count;
    DWORD Keys;
    HRESULT hr;

    PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Store);
    PutString(Store, &PKEY_Title, L"t");
    PutString(Store, &PKEY_Author, L"a");
    PutNumber(Store, &PKEY_Size, VT_UI8, 5);

    Unknown = (IUnknown *)(ULONG_PTR)0x77;
    ok(PSCreateAdapterFromPropertyStore(NULL, &IID_IPropertySetStorage, (void **)&Unknown) == E_POINTER &&
       Unknown == (IUnknown *)(ULONG_PTR)0x77, "NULL store\n");
    ok(PSCreateAdapterFromPropertyStore(Store, &IID_IPropertyDescription, (void **)&Unknown) == E_NOINTERFACE &&
       Unknown == NULL, "wrong interface\n");
    hr = PSCreateAdapterFromPropertyStore(Store, &IID_IPropertySetStorage, (void **)&Sets);
    ok(hr == S_OK, "create: %lx\n", hr);
    if (FAILED(hr))
    {
        IPropertyStore_Release(Store);
        return;
    }
    hr = IPropertySetStorage_QueryInterface(Sets, &IID_IPropertyStore, (void **)&Inner);
    ok(hr == S_OK && Inner != Store, "property store: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IPropertyStore_GetCount(Inner, &Keys) == S_OK && Keys == 3, "keys: %lu\n", Keys);
        IPropertyStore_Release(Inner);
    }
    hr = IPropertySetStorage_QueryInterface(Sets, &IID_IPropertyStoreCapabilities, (void **)&Unknown);
    ok(hr == S_OK, "capabilities: %lx\n", hr);
    if (SUCCEEDED(hr))
        IUnknown_Release(Unknown);
    ok(IPropertySetStorage_QueryInterface(Sets, &IID_IPropertyStorage, (void **)&Unknown) == E_NOINTERFACE,
       "property storage interface\n");

    hr = IPropertySetStorage_Enum(Sets, &SetEnum);
    ok(hr == S_OK, "enum sets: %lx\n", hr);
    for (Count = 0; SUCCEEDED(hr) && IEnumSTATPROPSETSTG_Next(SetEnum, 1, &SetStat, &Fetched) == S_OK; Count++)
    {
        SawSummary |= IsEqualGUID(&SetStat.fmtid, &PKEY_Title.fmtid);
        SawStorage |= IsEqualGUID(&SetStat.fmtid, &PKEY_Size.fmtid);
        ok(SetStat.grfFlags == 0, "set flags %lx\n", SetStat.grfFlags);
    }
    if (SUCCEEDED(hr))
        IEnumSTATPROPSETSTG_Release(SetEnum);
    ok(Count == 2 && SawSummary && SawStorage, "sets: %lu\n", Count);

    hr = IPropertySetStorage_Open(Sets, &PKEY_Title.fmtid, STGM_READ | STGM_SHARE_EXCLUSIVE, &Storage);
    ok(hr == S_OK, "open read only: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Specs[0].ulKind = PRSPEC_PROPID;
        Specs[0].propid = PKEY_Title.pid;
        Specs[1].ulKind = PRSPEC_PROPID;
        Specs[1].propid = 99;
        hr = IPropertyStorage_ReadMultiple(Storage, 1, Specs, Values);
        ok(hr == S_OK && IsString(&Values[0], L"t"), "read title: %lx %x\n", hr, Values[0].vt);
        PropVariantClear(&Values[0]);
        hr = IPropertyStorage_ReadMultiple(Storage, 2, Specs, Values);
        ok(hr == S_OK && IsString(&Values[0], L"t") && Values[1].vt == VT_EMPTY, "read title and missing: %lx\n", hr);
        FreePropVariantArray(2, Values);
        hr = IPropertyStorage_ReadMultiple(Storage, 1, &Specs[1], Values);
        ok(hr == S_FALSE && Values[0].vt == VT_EMPTY, "read missing: %lx\n", hr);
        Specs[1].ulKind = PRSPEC_LPWSTR;
        Specs[1].lpwstr = (LPOLESTR)L"x";
        hr = IPropertyStorage_ReadMultiple(Storage, 2, Specs, Values);
        ok(hr == S_FALSE && Values[0].vt == VT_EMPTY && Values[1].vt == VT_EMPTY, "read with a name: %lx %x\n", hr,
           Values[0].vt);
        ok(IPropertyStorage_ReadMultiple(Storage, 0, Specs, Values) == S_FALSE, "read nothing\n");
        PropVariantInit(&Value);
        Value.vt = VT_LPWSTR;
        Value.pwszVal = (LPWSTR)L"new";
        ok(IPropertyStorage_WriteMultiple(Storage, 1, Specs, &Value, 2) == STG_E_ACCESSDENIED, "write read only\n");
        ok(IPropertyStorage_Commit(Storage, 0) == S_OK, "commit read only\n");
        memset(&SetStat, 0x55, sizeof(SetStat));
        ok(IPropertyStorage_Stat(Storage, &SetStat) == S_OK && IsEqualGUID(&SetStat.fmtid, &PKEY_Title.fmtid) &&
           IsEqualGUID(&SetStat.clsid, &GUID_NULL) && !SetStat.grfFlags && !SetStat.mtime.dwLowDateTime &&
           !SetStat.dwOSVersion, "stat\n");
        hr = IPropertyStorage_Enum(Storage, &PropEnum);
        ok(hr == S_OK, "enum properties: %lx\n", hr);
        for (Count = 0; SUCCEEDED(hr) && IEnumSTATPROPSTG_Next(PropEnum, 1, &PropStat, &Fetched) == S_OK; Count++)
        {
            SawTitle |= PropStat.propid == PKEY_Title.pid;
            SawAuthor |= PropStat.propid == PKEY_Author.pid;
            ok(PropStat.vt == VT_EMPTY && !PropStat.lpwstrName, "property %lu: %x\n", PropStat.propid, PropStat.vt);
            CoTaskMemFree(PropStat.lpwstrName);
        }
        if (SUCCEEDED(hr))
        {
            ok(IEnumSTATPROPSTG_Reset(PropEnum) == S_OK, "reset\n");
            IEnumSTATPROPSTG_Release(PropEnum);
        }
        ok(Count == 2 && SawTitle && SawAuthor, "properties: %lu\n", Count);
        ok(IPropertyStorage_ReadPropertyNames(Storage, 1, &Id, &Name) == E_NOTIMPL, "read names\n");
        ok(IPropertyStorage_WritePropertyNames(Storage, 1, &Id, &Name) == E_NOTIMPL, "write names\n");
        ok(IPropertyStorage_DeletePropertyNames(Storage, 1, &Id) == E_NOTIMPL, "delete names\n");
        ok(IPropertyStorage_Revert(Storage) == E_NOTIMPL, "revert\n");
        ok(IPropertyStorage_SetTimes(Storage, &Time, &Time, &Time) == E_NOTIMPL, "set times\n");
        ok(IPropertyStorage_SetClass(Storage, &PKEY_Title.fmtid) == E_NOTIMPL, "set class\n");
        ok(IPropertyStorage_DeleteMultiple(Storage, 1, Specs) == E_NOTIMPL, "delete\n");
        IPropertyStorage_Release(Storage);
    }

    hr = IPropertySetStorage_Open(Sets, &PKEY_Size.fmtid, STGM_READWRITE | STGM_SHARE_EXCLUSIVE, &Storage);
    ok(hr == S_OK, "open read write: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Specs[0].ulKind = PRSPEC_PROPID;
        Specs[0].propid = PKEY_Size.pid;
        PropVariantInit(&Value);
        Value.vt = VT_I4;
        Value.lVal = 9;
        ok(IPropertyStorage_WriteMultiple(Storage, 1, Specs, &Value, 2) == S_OK, "write\n");
        hr = IPropertyStore_GetValue(Store, &PKEY_Size, &Value);
        ok(hr == S_OK && Value.vt == VT_I4 && Value.lVal == 9, "written value: %x\n", Value.vt);
        Specs[0].ulKind = PRSPEC_LPWSTR;
        Specs[0].lpwstr = (LPOLESTR)L"nm";
        ok(IPropertyStorage_WriteMultiple(Storage, 1, Specs, &Value, 2) == STG_E_INVALIDPARAMETER, "write a name\n");
        IPropertyStorage_Release(Storage);
    }
    hr = IPropertySetStorage_Open(Sets, &PKEY_Keywords.fmtid, STGM_READ | STGM_SHARE_EXCLUSIVE, &Storage);
    ok(hr == S_OK, "open a missing set: %lx\n", hr);
    if (SUCCEEDED(hr))
        IPropertyStorage_Release(Storage);
    Storage = NULL;
    ok(IPropertySetStorage_Create(Sets, &PKEY_Keywords.fmtid, NULL, PROPSETFLAG_DEFAULT,
                                  STGM_READWRITE | STGM_SHARE_EXCLUSIVE | STGM_CREATE, &Storage) == E_NOTIMPL, "create\n");
    ok(IPropertySetStorage_Delete(Sets, &PKEY_Title.fmtid) == STG_E_ACCESSDENIED, "delete set\n");
    IPropertySetStorage_Release(Sets);
    IPropertyStore_Release(Store);
}

START_TEST(StoreHelpers)
{
    IPropertyStore *First, *Second;

    CoInitialize(NULL);
    if (FAILED(PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&First)) ||
        FAILED(PSCreateMemoryPropertyStore(&IID_IPropertyStore, (void **)&Second)))
    {
        ok(0, "no memory property store\n");
        return;
    }
    PutString(First, &PKEY_Title, L"alpha");
    PutNumber(First, &PKEY_Size, VT_UI8, 12345);
    PutNumber(First, &PKEY_Rating, VT_UI4, 50);
    PutString(Second, &PKEY_Title, L"beta");
    PutString(Second, &PKEY_Comment, L"note");
    PutString(Second, &PKEY_Author, L"me");
    TestStorage(First);
    TestFormat(First);
    TestMultiplex(First, Second);
    TestNamedStorage();
    TestAdapter();
    IPropertyStore_Release(First);
    IPropertyStore_Release(Second);
    CoUninitialize();
}
