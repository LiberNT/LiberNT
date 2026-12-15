/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for enumerating FolderItems and FolderItemVerbs through _NewEnum
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <shldisp.h>

#define NAME_COUNT 3

static const GUID IidNull = {0};
static const GUID IID_ManagedIEnumerable = {0x496b0abe, 0xcdee, 0x11d3, {0x88, 0xe8, 0x00, 0x90, 0x27, 0x54, 0xc4, 0x3a}};
static const WCHAR *Names[NAME_COUNT] = { L"a.bin", L"b.bin", L"c.bin" };

static HRESULT QiResult(IUnknown *pUnk, REFIID riid)
{
    IUnknown *p = NULL;
    HRESULT hr = IUnknown_QueryInterface(pUnk, riid, (void **)&p);
    if (p)
        IUnknown_Release(p);
    return hr;
}

static BSTR VariantPath(VARIANT *pv)
{
    FolderItem *pItem = NULL;
    BSTR path = NULL;

    if (V_VT(pv) != VT_DISPATCH || !V_DISPATCH(pv))
        return NULL;
    if (FAILED(IDispatch_QueryInterface(V_DISPATCH(pv), &IID_FolderItem, (void **)&pItem)))
        return NULL;
    if (FAILED(FolderItem_get_Path(pItem, &path)))
        path = NULL;
    FolderItem_Release(pItem);
    return path;
}

static void NextPath(IEnumVARIANT *pEnum, BSTR Expected, const char *What, const char *Step)
{
    VARIANT v;
    BSTR path;
    HRESULT hr;

    VariantInit(&v);
    hr = IEnumVARIANT_Next(pEnum, 1, &v, NULL);
    ok(hr == S_OK, "%s: %s: Next 0x%08lx\n", What, Step, hr);
    path = VariantPath(&v);
    ok(path && Expected && !lstrcmpiW(path, Expected), "%s: %s: got %ls, expected %ls\n", What, Step, path, Expected);
    SysFreeString(path);
    VariantClear(&v);
}

static void CheckItemsEnumerator(IUnknown *pUnk, const WCHAR *Dir, const char *What)
{
    IEnumVARIANT *pEnum = NULL, *pClone = NULL;
    BSTR order[NAME_COUNT] = { NULL };
    VARIANT v[5];
    ULONG fetched, i, j, seen = 0;
    HRESULT hr;

    hr = IUnknown_QueryInterface(pUnk, &IID_IEnumVARIANT, (void **)&pEnum);
    ok(hr == S_OK, "%s: QI IEnumVARIANT 0x%08lx\n", What, hr);
    if (!pEnum)
        return;
    hr = QiResult(pUnk, &IID_IDispatch);
    ok(hr == E_NOINTERFACE, "%s: QI IDispatch 0x%08lx\n", What, hr);
    hr = QiResult(pUnk, &IID_FolderItems);
    ok(hr == E_NOINTERFACE, "%s: QI FolderItems 0x%08lx\n", What, hr);

    for (i = 0; i < NAME_COUNT; i++)
    {
        VariantInit(&v[0]);
        fetched = 0xdead;
        hr = IEnumVARIANT_Next(pEnum, 1, &v[0], &fetched);
        ok(hr == S_OK, "%s: Next %lu 0x%08lx\n", What, i, hr);
        ok(fetched == 1, "%s: Next %lu fetched %lu\n", What, i, fetched);
        ok(V_VT(&v[0]) == VT_DISPATCH, "%s: Next %lu vt %u\n", What, i, V_VT(&v[0]));
        order[i] = VariantPath(&v[0]);
        ok(order[i] != NULL, "%s: Next %lu has no FolderItem path\n", What, i);
        for (j = 0; order[i] && j < NAME_COUNT; j++)
        {
            WCHAR full[MAX_PATH];
            wsprintfW(full, L"%s\\%s", Dir, Names[j]);
            if (!lstrcmpiW(full, order[i]))
                seen |= 1u << j;
        }
        VariantClear(&v[0]);
    }
    ok(seen == (1u << NAME_COUNT) - 1, "%s: items seen mask %lu\n", What, seen);

    VariantInit(&v[0]);
    fetched = 0xdead;
    hr = IEnumVARIANT_Next(pEnum, 1, &v[0], &fetched);
    ok(hr == S_FALSE, "%s: Next past end 0x%08lx\n", What, hr);
    ok(fetched == 0, "%s: Next past end fetched %lu\n", What, fetched);
    ok(V_VT(&v[0]) == VT_EMPTY, "%s: Next past end vt %u\n", What, V_VT(&v[0]));

    hr = IEnumVARIANT_Reset(pEnum);
    ok(hr == S_OK, "%s: Reset 0x%08lx\n", What, hr);
    hr = IEnumVARIANT_Skip(pEnum, 0);
    ok(hr == S_OK, "%s: Skip 0 0x%08lx\n", What, hr);
    NextPath(pEnum, order[0], What, "after Reset");

    hr = IEnumVARIANT_Reset(pEnum);
    ok(hr == S_OK, "%s: Reset 0x%08lx\n", What, hr);
    hr = IEnumVARIANT_Skip(pEnum, 2);
    ok(hr == S_OK, "%s: Skip 2 0x%08lx\n", What, hr);
    NextPath(pEnum, order[2], What, "after Skip 2");

    hr = IEnumVARIANT_Reset(pEnum);
    ok(hr == S_OK, "%s: Reset 0x%08lx\n", What, hr);
    hr = IEnumVARIANT_Skip(pEnum, 1);
    ok(hr == S_OK, "%s: Skip 1 0x%08lx\n", What, hr);
    hr = IEnumVARIANT_Clone(pEnum, &pClone);
    ok(hr == S_OK, "%s: Clone 0x%08lx\n", What, hr);
    ok(pClone != NULL, "%s: Clone is NULL\n", What);
    if (pClone)
    {
        BSTR path;

        VariantInit(&v[0]);
        fetched = 0xdead;
        hr = IEnumVARIANT_Next(pClone, 1, &v[0], &fetched);
        ok(hr == S_OK && fetched == 1, "%s: Next from clone 0x%08lx fetched %lu\n", What, hr, fetched);
        path = VariantPath(&v[0]);
        for (j = 0; path && j < NAME_COUNT && (!order[j] || lstrcmpiW(path, order[j])); j++)
            ;
        ok(path && j < NAME_COUNT, "%s: item from clone '%ls' is not one of the folder items\n", What, path);
        SysFreeString(path);
        VariantClear(&v[0]);
        IEnumVARIANT_Release(pClone);
    }
    NextPath(pEnum, order[1], What, "after Skip 1 and Clone");

    hr = IEnumVARIANT_Reset(pEnum);
    ok(hr == S_OK, "%s: Reset 0x%08lx\n", What, hr);
    for (i = 0; i < 5; i++)
        VariantInit(&v[i]);
    hr = IEnumVARIANT_Next(pEnum, NAME_COUNT, v, NULL);
    ok(hr == E_POINTER, "%s: Next %u without count 0x%08lx\n", What, NAME_COUNT, hr);
    for (i = 0; i < NAME_COUNT; i++)
        ok(V_VT(&v[i]) == VT_EMPTY, "%s: Next without count vt[%lu] %u\n", What, i, V_VT(&v[i]));

    fetched = 0xdead;
    hr = IEnumVARIANT_Next(pEnum, NAME_COUNT, v, &fetched);
    ok(hr == S_OK, "%s: Next %u 0x%08lx\n", What, NAME_COUNT, hr);
    ok(fetched == NAME_COUNT, "%s: Next %u fetched %lu\n", What, NAME_COUNT, fetched);
    for (i = 0; i < NAME_COUNT; i++)
        ok(V_VT(&v[i]) == VT_DISPATCH, "%s: Next %u vt[%lu] %u\n", What, NAME_COUNT, i, V_VT(&v[i]));
    for (i = 0; i < 5; i++)
        VariantClear(&v[i]);
    fetched = 0xdead;
    hr = IEnumVARIANT_Next(pEnum, 1, &v[0], &fetched);
    ok(hr == S_FALSE, "%s: Next after Next %u 0x%08lx\n", What, NAME_COUNT, hr);
    ok(fetched == 0, "%s: Next after Next %u fetched %lu\n", What, NAME_COUNT, fetched);
    VariantClear(&v[0]);

    hr = IEnumVARIANT_Reset(pEnum);
    ok(hr == S_OK, "%s: Reset 0x%08lx\n", What, hr);
    for (i = 0; i < 5; i++)
        VariantInit(&v[i]);
    fetched = 0xdead;
    hr = IEnumVARIANT_Next(pEnum, 5, v, &fetched);
    ok(hr == S_FALSE, "%s: Next 5 0x%08lx\n", What, hr);
    ok(fetched <= NAME_COUNT, "%s: Next 5 fetched %lu\n", What, fetched);
    for (i = 0; i < 5; i++)
    {
        ok(V_VT(&v[i]) == (i < fetched ? VT_DISPATCH : VT_EMPTY), "%s: Next 5 fetched %lu, vt[%lu] %u\n", What, fetched, i,
           V_VT(&v[i]));
        VariantClear(&v[i]);
    }

    for (i = 0; i < NAME_COUNT; i++)
        SysFreeString(order[i]);
    IEnumVARIANT_Release(pEnum);
}

static void InvokeNewEnum(IDispatch *pDisp, WORD Flags, HRESULT Expected, VARIANT *pResult, const char *What)
{
    DISPPARAMS dp = { NULL, NULL, 0, 0 };
    HRESULT hr;

    VariantInit(pResult);
    hr = IDispatch_Invoke(pDisp, DISPID_NEWENUM, &IidNull, LOCALE_USER_DEFAULT, Flags, &dp, pResult, NULL, NULL);
    ok(hr == Expected, "%s: Invoke 0x%08lx\n", What, hr);
    ok(V_VT(pResult) == (Expected == S_OK ? VT_UNKNOWN : VT_EMPTY), "%s: vt %u\n", What, V_VT(pResult));
}

static void TestItemsNewEnum(FolderItems *pItems, const WCHAR *Dir)
{
    IUnknown *pUnk = NULL;
    VARIANT res;
    HRESULT hr;

    hr = QiResult((IUnknown *)pItems, &IID_IDispatch);
    ok(hr == S_OK, "FolderItems QI IDispatch 0x%08lx\n", hr);
    hr = QiResult((IUnknown *)pItems, &IID_IEnumVARIANT);
    ok(hr == E_NOINTERFACE, "FolderItems QI IEnumVARIANT 0x%08lx\n", hr);
    hr = QiResult((IUnknown *)pItems, &IID_ManagedIEnumerable);
    ok(hr == E_NOINTERFACE, "FolderItems QI managed IEnumerable 0x%08lx\n", hr);

    hr = FolderItems__NewEnum(pItems, &pUnk);
    ok(hr == S_OK, "_NewEnum 0x%08lx\n", hr);
    if (pUnk)
    {
        CheckItemsEnumerator(pUnk, Dir, "_NewEnum");
        IUnknown_Release(pUnk);
    }

    InvokeNewEnum((IDispatch *)pItems, DISPATCH_METHOD | DISPATCH_PROPERTYGET, S_OK, &res, "method|propget");
    if (V_VT(&res) == VT_UNKNOWN && V_UNKNOWN(&res))
        CheckItemsEnumerator(V_UNKNOWN(&res), Dir, "method|propget");
    VariantClear(&res);
    InvokeNewEnum((IDispatch *)pItems, DISPATCH_METHOD, S_OK, &res, "method");
    if (V_VT(&res) == VT_UNKNOWN && V_UNKNOWN(&res))
        CheckItemsEnumerator(V_UNKNOWN(&res), Dir, "method");
    VariantClear(&res);
    InvokeNewEnum((IDispatch *)pItems, DISPATCH_PROPERTYGET, DISP_E_MEMBERNOTFOUND, &res, "propget");
    VariantClear(&res);
}

static void CheckVerbsEnumerator(IUnknown *pUnk, FolderItemVerbs *pVerbs, long Count, const char *What)
{
    IEnumVARIANT *pEnum = NULL;
    VARIANT v;
    ULONG fetched;
    long i;
    HRESULT hr;

    hr = IUnknown_QueryInterface(pUnk, &IID_IEnumVARIANT, (void **)&pEnum);
    ok(hr == S_OK, "%s: QI IEnumVARIANT 0x%08lx\n", What, hr);
    if (!pEnum)
        return;
    hr = QiResult(pUnk, &IID_IDispatch);
    ok(hr == E_NOINTERFACE, "%s: QI IDispatch 0x%08lx\n", What, hr);

    for (i = 0; i < Count; i++)
    {
        FolderItemVerb *pVerb = NULL, *pIndexed = NULL;
        BSTR name = NULL, indexedName = NULL;
        VARIANT index;

        VariantInit(&v);
        fetched = 0xdead;
        hr = IEnumVARIANT_Next(pEnum, 1, &v, &fetched);
        ok(hr == S_OK && fetched == 1, "%s: Next %ld 0x%08lx fetched %lu\n", What, i, hr, fetched);
        ok(V_VT(&v) == VT_DISPATCH, "%s: Next %ld vt %u\n", What, i, V_VT(&v));
        if (hr != S_OK || V_VT(&v) != VT_DISPATCH || !V_DISPATCH(&v))
        {
            VariantClear(&v);
            break;
        }
        hr = IDispatch_QueryInterface(V_DISPATCH(&v), &IID_FolderItemVerb, (void **)&pVerb);
        ok(hr == S_OK, "%s: Next %ld QI FolderItemVerb 0x%08lx\n", What, i, hr);
        V_VT(&index) = VT_I4;
        V_I4(&index) = i;
        hr = FolderItemVerbs_Item(pVerbs, index, &pIndexed);
        ok(hr == S_OK && pIndexed, "%s: Item %ld 0x%08lx\n", What, i, hr);
        if (pVerb && pIndexed)
        {
            FolderItemVerb_get_Name(pVerb, &name);
            FolderItemVerb_get_Name(pIndexed, &indexedName);
            ok(name && indexedName && !lstrcmpW(name, indexedName), "%s: Next %ld name '%ls', Item gives '%ls'\n", What, i, name, indexedName);
        }
        SysFreeString(name);
        SysFreeString(indexedName);
        if (pIndexed)
            FolderItemVerb_Release(pIndexed);
        if (pVerb)
            FolderItemVerb_Release(pVerb);
        VariantClear(&v);
    }

    VariantInit(&v);
    fetched = 0xdead;
    hr = IEnumVARIANT_Next(pEnum, 1, &v, &fetched);
    ok(hr == S_FALSE, "%s: Next past end 0x%08lx\n", What, hr);
    ok(fetched == 0, "%s: Next past end fetched %lu\n", What, fetched);
    VariantClear(&v);
    IEnumVARIANT_Release(pEnum);
}

static void TestVerbsNewEnum(FolderItems *pItems)
{
    FolderItem *pItem = NULL;
    FolderItemVerbs *pVerbs = NULL;
    IUnknown *pUnk = NULL;
    VARIANT index, res;
    long count = -1;
    HRESULT hr;

    V_VT(&index) = VT_I4;
    V_I4(&index) = 0;
    hr = FolderItems_Item(pItems, index, &pItem);
    ok(hr == S_OK && pItem, "Item 0 0x%08lx\n", hr);
    if (!pItem)
        return;
    hr = FolderItem_Verbs(pItem, &pVerbs);
    ok(hr == S_OK && pVerbs, "Verbs 0x%08lx\n", hr);
    FolderItem_Release(pItem);
    if (!pVerbs)
        return;
    hr = FolderItemVerbs_get_Count(pVerbs, &count);
    ok(hr == S_OK && count > 0, "Verbs count 0x%08lx %ld\n", hr, count);
    hr = QiResult((IUnknown *)pVerbs, &IID_IEnumVARIANT);
    ok(hr == E_NOINTERFACE, "FolderItemVerbs QI IEnumVARIANT 0x%08lx\n", hr);

    hr = FolderItemVerbs__NewEnum(pVerbs, &pUnk);
    ok(hr == S_OK, "Verbs _NewEnum 0x%08lx\n", hr);
    if (pUnk)
    {
        CheckVerbsEnumerator(pUnk, pVerbs, count, "Verbs _NewEnum");
        IUnknown_Release(pUnk);
    }

    InvokeNewEnum((IDispatch *)pVerbs, DISPATCH_METHOD | DISPATCH_PROPERTYGET, S_OK, &res, "Verbs method|propget");
    if (V_VT(&res) == VT_UNKNOWN && V_UNKNOWN(&res))
        CheckVerbsEnumerator(V_UNKNOWN(&res), pVerbs, count, "Verbs method|propget");
    VariantClear(&res);
    FolderItemVerbs_Release(pVerbs);
}

START_TEST(FolderItemsEnum)
{
    WCHAR tempDir[MAX_PATH], dir[MAX_PATH], file[MAX_PATH];
    IShellDispatch *pShell = NULL;
    Folder *pFolder = NULL;
    FolderItems *pItems = NULL;
    VARIANT vDir;
    long count = -1;
    HRESULT hr;
    ULONG i;

    GetTempPathW(MAX_PATH, tempDir);
    lstrcatW(tempDir, L"FolderItemsEnum");
    CreateDirectoryW(tempDir, NULL);
    ok(GetLongPathNameW(tempDir, dir, MAX_PATH) != 0, "GetLongPathName error %lu\n", GetLastError());
    for (i = 0; i < NAME_COUNT; i++)
    {
        HANDLE hFile;
        wsprintfW(file, L"%s\\%s", dir, Names[i]);
        hFile = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        ok(hFile != INVALID_HANDLE_VALUE, "CreateFile %lu error %lu\n", i, GetLastError());
        CloseHandle(hFile);
    }

    hr = CoInitialize(NULL);
    ok(hr == S_OK, "CoInitialize 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_Shell, NULL, CLSCTX_INPROC_SERVER, &IID_IShellDispatch, (void **)&pShell);
    ok(hr == S_OK, "CoCreateInstance Shell 0x%08lx\n", hr);
    if (pShell)
    {
        V_VT(&vDir) = VT_BSTR;
        V_BSTR(&vDir) = SysAllocString(dir);
        hr = IShellDispatch_NameSpace(pShell, vDir, &pFolder);
        ok(hr == S_OK, "NameSpace 0x%08lx\n", hr);
        VariantClear(&vDir);
    }
    if (pFolder)
    {
        hr = Folder_Items(pFolder, &pItems);
        ok(hr == S_OK, "Items 0x%08lx\n", hr);
    }
    if (pItems)
    {
        hr = FolderItems_get_Count(pItems, &count);
        ok(hr == S_OK && count == NAME_COUNT, "get_Count 0x%08lx %ld\n", hr, count);
        TestItemsNewEnum(pItems, dir);
        TestVerbsNewEnum(pItems);
        FolderItems_Release(pItems);
    }
    if (pFolder)
        Folder_Release(pFolder);
    if (pShell)
        IShellDispatch_Release(pShell);
    CoUninitialize();

    for (i = 0; i < NAME_COUNT; i++)
    {
        wsprintfW(file, L"%s\\%s", dir, Names[i]);
        DeleteFileW(file);
    }
    RemoveDirectoryW(dir);
}
