/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an apartment-model object collection can be used from the MTA
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <objectarray.h>
#include <wine/test.h>

START_TEST(ObjectCollectionMta)
{
    IObjectCollection *Collection = NULL;
    IObjectArray *Array = NULL;
    IUnknown *Item = NULL;
    UINT Count = 0xdead;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx failed %08lx\n", hr);

    hr = CoCreateInstance(&CLSID_EnumerableObjectCollection, NULL, CLSCTX_INPROC_SERVER, &IID_IObjectCollection,
                          (void **)&Collection);
    ok(hr == S_OK, "CoCreateInstance failed %08lx\n", hr);
    if (Collection)
    {
        hr = CoCreateInstance(&CLSID_EnumerableObjectCollection, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown,
                              (void **)&Item);
        ok(hr == S_OK, "second CoCreateInstance failed %08lx\n", hr);
        if (Item)
        {
            hr = IObjectCollection_AddObject(Collection, Item);
            ok(hr == S_OK, "AddObject failed %08lx\n", hr);
            IUnknown_Release(Item);
        }
        hr = IObjectCollection_QueryInterface(Collection, &IID_IObjectArray, (void **)&Array);
        ok(hr == S_OK, "QueryInterface(IObjectArray) failed %08lx\n", hr);
        if (Array)
        {
            hr = IObjectArray_GetCount(Array, &Count);
            ok(hr == S_OK && Count == 1, "GetCount returned %08lx, %u\n", hr, Count);
            IObjectArray_Release(Array);
        }
        IObjectCollection_Release(Collection);
    }
    CoUninitialize();
}
