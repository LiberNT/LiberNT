/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DirectWrite custom collection enumeration errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <initguid.h>
#include <dwrite.h>
#include <strsafe.h>

static const struct
{
    const char *entries;
    HRESULT end;
} cases[] =
{
    { "", S_OK },
    { "", E_ABORT },
    { "T", E_ABORT },
    { "TL", E_ACCESSDENIED },
    { "-", S_OK },
    { "-T", S_OK },
    { "T-", S_OK },
    { "T-L", S_OK },
    { "T--L", S_OK },
    { "T-L", E_ABORT },
    { "TTLL", S_OK },
    { "TL", S_OK },
};

static IDWriteFontFile *tahoma, *lucida;
static LONG loader_refs = 1, enumerator_refs;
static UINT32 scenario, moves, files;

static HRESULT WINAPI EnumeratorQuery(IDWriteFontFileEnumerator *iface, REFIID iid, void **object)
{
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDWriteFontFileEnumerator))
        return E_NOINTERFACE;
    *object = iface;
    IDWriteFontFileEnumerator_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI EnumeratorAddRef(IDWriteFontFileEnumerator *iface)
{
    return InterlockedIncrement(&enumerator_refs);
}

static ULONG WINAPI EnumeratorRelease(IDWriteFontFileEnumerator *iface)
{
    return InterlockedDecrement(&enumerator_refs);
}

static HRESULT WINAPI MoveNext(IDWriteFontFileEnumerator *iface, BOOL *current)
{
    *current = moves++ < strlen(cases[scenario].entries);
    return *current ? S_OK : cases[scenario].end;
}

static HRESULT WINAPI GetCurrentFontFile(IDWriteFontFileEnumerator *iface, IDWriteFontFile **file)
{
    const char *entries = cases[scenario].entries;

    files++;
    *file = NULL;
    if (!moves || moves > strlen(entries) || entries[moves - 1] == '-')
        return E_FAIL;
    *file = entries[moves - 1] == 'T' ? tahoma : lucida;
    IDWriteFontFile_AddRef(*file);
    return S_OK;
}

static HRESULT WINAPI LoaderQuery(IDWriteFontCollectionLoader *iface, REFIID iid, void **object)
{
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDWriteFontCollectionLoader))
        return E_NOINTERFACE;
    *object = iface;
    IDWriteFontCollectionLoader_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI LoaderAddRef(IDWriteFontCollectionLoader *iface)
{
    return InterlockedIncrement(&loader_refs);
}

static ULONG WINAPI LoaderRelease(IDWriteFontCollectionLoader *iface)
{
    return InterlockedDecrement(&loader_refs);
}

static HRESULT WINAPI CreateEnumerator(IDWriteFontCollectionLoader *iface, IDWriteFactory *factory,
                                       const void *key, UINT32 size, IDWriteFontFileEnumerator **result)
{
    static const IDWriteFontFileEnumeratorVtbl vtable =
    {
        EnumeratorQuery, EnumeratorAddRef, EnumeratorRelease, MoveNext, GetCurrentFontFile
    };
    static IDWriteFontFileEnumerator enumerator = {&vtable};

    *result = NULL;
    if (size != sizeof(scenario) || !key)
        return E_INVALIDARG;
    memcpy(&scenario, key, size);
    if (scenario >= ARRAYSIZE(cases))
        return E_INVALIDARG;
    moves = files = 0;
    IDWriteFontFileEnumerator_AddRef(&enumerator);
    *result = &enumerator;
    return S_OK;
}

static BOOL HasFamily(IDWriteFontCollection *collection, const WCHAR *name)
{
    BOOL exists = FALSE;
    UINT32 index;

    return collection && SUCCEEDED(IDWriteFontCollection_FindFamilyName(collection, name, &index, &exists)) && exists;
}

static void CheckCollection(IDWriteFactory *factory, IDWriteFontCollectionLoader *loader, UINT32 i)
{
    IDWriteFontCollection *collection = (void *)0xdeadbeef;
    const char *entries = cases[i].entries;
    BOOL success = SUCCEEDED(cases[i].end);
    BOOL has_tahoma = success && strchr(entries, 'T');
    BOOL has_lucida = success && strchr(entries, 'L');
    UINT32 length = strlen(entries);
    HRESULT hr;

    hr = IDWriteFactory_CreateCustomFontCollection(factory, loader, &i, sizeof(i), &collection);
    ok(hr == cases[i].end, "Case %u returned %#lx, expected %#lx\n", i, hr, cases[i].end);
    ok(success ? collection != NULL && collection != (void *)0xdeadbeef : !collection, "Case %u collection %p\n", i, collection);
    if (collection == (void *)0xdeadbeef)
        collection = NULL;
    ok(moves == length + 1, "Case %u made %u MoveNext calls\n", i, moves);
    ok(files == length, "Case %u made %u GetCurrentFontFile calls\n", i, files);
    ok(HasFamily(collection, L"Tahoma") == has_tahoma, "Case %u wrong Tahoma membership\n", i);
    ok(HasFamily(collection, L"Lucida Console") == has_lucida, "Case %u wrong Lucida Console membership\n", i);
    if (collection)
        IDWriteFontCollection_Release(collection);
    ok(!enumerator_refs, "Case %u retained %ld enumerator references\n", i, enumerator_refs);
}

START_TEST(CustomFontCollection)
{
    static const IDWriteFontCollectionLoaderVtbl vtable =
    {
        LoaderQuery, LoaderAddRef, LoaderRelease, CreateEnumerator
    };
    static IDWriteFontCollectionLoader loader = {&vtable};
    IDWriteFactory *factory = NULL;
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    UINT32 i;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory);
    ok_hex(hr, S_OK);
    if (!factory)
        return;

    GetWindowsDirectoryW(directory, ARRAYSIZE(directory));
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\Fonts\\tahoma.ttf", directory);
    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &tahoma);
    ok_hex(hr, S_OK);
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\Fonts\\lucon.ttf", directory);
    hr = IDWriteFactory_CreateFontFileReference(factory, path, NULL, &lucida);
    ok_hex(hr, S_OK);
    if (tahoma && lucida)
    {
        hr = IDWriteFactory_RegisterFontCollectionLoader(factory, &loader);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            for (i = 0; i < ARRAYSIZE(cases); i++)
                CheckCollection(factory, &loader, i);
            hr = IDWriteFactory_UnregisterFontCollectionLoader(factory, &loader);
            ok_hex(hr, S_OK);
        }
    }
    if (lucida)
        IDWriteFontFile_Release(lucida);
    if (tahoma)
        IDWriteFontFile_Release(tahoma);
    IDWriteFactory_Release(factory);
    ok_long(loader_refs, 1);
}
