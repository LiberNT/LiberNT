/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The properties of a link and the block they are kept in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

static const PROPERTYKEY First = { { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } }, 5 };
static const PROPERTYKEY Second = { { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } }, 9 };
static const PROPERTYKEY Other = { { 0x12345678, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } }, 2 };
static const FMTID Hidden = { 0x46588ae2, 0x4cbc, 0x4338, { 0xbb, 0xfc, 0x13, 0x93, 0x26, 0x98, 0x6d, 0xce } };

struct PROPERTIES : HOST_LINK
{
    CComPtr<IPropertyStore> Store;

    PROPERTIES() { HOST_CHECK(Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store)) == S_OK); }

    HRESULT Set(REFPROPERTYKEY Key, PCWSTR Text)
    {
        PROPVARIANT Value;

        PropVariantInit(&Value);
        Value.vt = VT_LPWSTR;
        Value.pwszVal = const_cast<PWSTR>(Text);
        return Store->SetValue(Key, Value);
    }

    BOOL Has(REFPROPERTYKEY Key, PCWSTR Expected)
    {
        PROPVARIANT Value;
        BOOL Result;

        if (Store->GetValue(Key, &Value) != S_OK)
            return FALSE;
        Result = Expected ? Value.vt == VT_LPWSTR && !wcscmp(Value.pwszVal, Expected) : Value.vt == VT_EMPTY;
        PropVariantClear(&Value);
        return Result;
    }

    DWORD Count()
    {
        DWORD Number = ~0U;

        HOST_CHECK(Store->GetCount(&Number) == S_OK);
        return Number;
    }
};

static HRESULT Copy(IPersistStream *From, IPersistStream *To, HostStream **Saved = NULL)
{
    HostStream *Stream = new HostStream;
    HRESULT hr;

    HOST_CHECK(From->Save(Stream, TRUE) == S_OK);
    Stream->Position = 0;
    hr = To->Load(Stream);
    if (Saved)
        *Saved = Stream;
    else
        Stream->Release();
    return hr;
}

static void TestValues()
{
    PROPERTYKEY Key;
    PROPERTIES Link, Loaded;

    HOST_CHECK(!Link.Count() && Link.Has(First, NULL) && Link.Has(PKEY_Link_Arguments, NULL));
    HOST_CHECK(Link.Set(First, L"one") == S_OK && Link.File->IsDirty() == S_OK);
    HOST_CHECK(Link.Set(Other, L"two") == S_OK && Link.Set(Second, L"three") == S_OK);
    HOST_CHECK(Link.Store->Commit() == S_OK);
    HOST_CHECK(Copy(Link.Stream, Loaded.Stream) == S_OK);
    HOST_CHECK(Loaded.Count() == 3 && Loaded.Has(First, L"one") && Loaded.Has(Other, L"two") && Loaded.Has(Second, L"three"));

    /* The description is the last property when there is one, the arguments are not counted */
    HOST_CHECK(Loaded.Link->SetDescription(L"text") == S_OK && Loaded.Link->SetArguments(L"-a") == S_OK);
    HOST_CHECK(Loaded.Count() == 4 && Loaded.Has(PKEY_Comment, L"text") && Loaded.Has(PKEY_Link_Arguments, L"-a"));
    HOST_CHECK(Loaded.Store->GetAt(3, &Key) == S_OK && IsEqualPropertyKey(Key, PKEY_Comment));
    HOST_CHECK(FAILED(Loaded.Store->GetAt(4, &Key)));
    HOST_CHECK(Loaded.Store->GetCount(NULL) == E_POINTER && Loaded.Store->GetAt(0, NULL) == E_POINTER);
}

/* Without a commit the values are in the file as well, a link that was opened for reading takes none */
static void TestAccess()
{
    PROPERTIES Link, Reader, Writer;

    HOST_CHECK(Link.Set(First, L"one") == S_OK);
    HOST_CHECK(Link.Set(PKEY_Comment, L"two") == STG_E_ACCESSDENIED);
    HOST_CHECK(Link.File->Save(L"C:\\links\\properties.lnk", TRUE) == S_OK);
    HOST_CHECK(Reader.File->Load(L"C:\\links\\properties.lnk", STGM_READ) == S_OK && Reader.Has(First, L"one"));
    HOST_CHECK(Reader.Set(First, L"two") == STG_E_ACCESSDENIED && Reader.Store->Commit() == STG_E_ACCESSDENIED);
    HOST_CHECK(Reader.Has(First, L"one") && Reader.File->IsDirty() == S_FALSE);
    HOST_CHECK(Writer.File->Load(L"C:\\links\\properties.lnk", STGM_READWRITE) == S_OK);
    HOST_CHECK(Writer.Set(First, L"two") == S_OK && Writer.Store->Commit() == S_OK && Writer.Has(First, L"two"));
}

/* Puts a storage with one value, the parts of which may lie about their sizes */
static void PutStorage(HostStream *Stream, REFFMTID Format, DWORD StorageSize, DWORD ValueSize, DWORD Characters)
{
    static const WCHAR Text[4] = L"abc";

    Stream->PutLong(StorageSize);
    Stream->PutLong(0x53505331);
    Stream->Put(&Format, sizeof(Format));
    Stream->PutLong(ValueSize);
    Stream->PutLong(5);
    Stream->Put("", 1);
    Stream->PutLong(VT_LPWSTR);
    Stream->PutLong(Characters);
    Stream->Put(Text, sizeof(Text));
    Stream->PutLong(0);
}

#define VALUE_SIZE (9 + 8 + 8)
#define STORAGE_SIZE (24 + VALUE_SIZE + 4)

static HostStream *BlockStream(HostStream *Contents)
{
    HostStream *Stream = new HostStream;

    HostPutHeader(Stream, SLDF_UNICODE);
    Stream->PutLong(Contents->Size + 8);
    Stream->PutLong(EXP_PROPERTYSTORAGE_SIG);
    Stream->Put(Contents->Data, Contents->Size);
    Stream->PutLong(0);
    Stream->Position = 0;
    Contents->Release();
    return Stream;
}

static void TestBlock()
{
    static const DWORD Sizes[] = { 0, 1, 8, 9, 10, 23, 24, 25, 0x7fffffff, 0x80000000, 0xffffffff };
    HostStream *Stream, *Contents = new HostStream;
    PROPERTIES Link, Copied;

    PutStorage(Contents, Hidden, STORAGE_SIZE, VALUE_SIZE, 4);
    PutStorage(Contents, First.fmtid, STORAGE_SIZE, VALUE_SIZE, 4);
    Contents->PutLong(0);
    Stream = BlockStream(Contents);
    HOST_CHECK(Link.Stream->Load(Stream) == S_OK);
    Stream->Release();
    HOST_CHECK(Link.Count() == 1 && Link.Has(First, L"abc"));

    /* What is not shown is kept when another value changes */
    HOST_CHECK(Link.Set(First, L"xyz") == S_OK && Copy(Link.Stream, Copied.Stream, &Stream) == S_OK);
    HOST_CHECK(Copied.Count() == 1 && Copied.Has(First, L"xyz"));
    HOST_CHECK(memmem(Stream->Data, Stream->Size, &Hidden, sizeof(Hidden)));
    Stream->Release();

    /* Wrong sizes end the list and leave nothing outside the block to be read */
    for (UINT i = 0; i < _countof(Sizes); i++)
    {
        for (UINT Part = 0; Part < 3; Part++)
        {
            PROPERTIES Damaged;

            Contents = new HostStream;
            PutStorage(Contents, First.fmtid, Part == 0 ? Sizes[i] : STORAGE_SIZE, Part == 1 ? Sizes[i] : VALUE_SIZE,
                       Part == 2 ? Sizes[i] : 4);
            Stream = BlockStream(Contents);
            HOST_CHECK(Damaged.Stream->Load(Stream) == S_OK);
            Stream->Release();
            HOST_CHECK(Damaged.Count() <= 1);
            HOST_CHECK(Damaged.Set(Second, L"new") == S_OK && Damaged.Has(Second, L"new"));
            HOST_CHECK(Copy(Damaged.Stream, Copied.Stream) == S_OK && Copied.Has(Second, L"new"));
        }
    }
}

int main()
{
    HostReset();
    TestValues();
    TestAccess();
    TestBlock();
    HOST_CHECK(!HostStreams);
    return HOST_CHECK_DONE();
}
