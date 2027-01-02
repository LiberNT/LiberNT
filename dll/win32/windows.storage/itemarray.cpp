/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shell item array from full item lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

EXTERN_C HRESULT WINAPI SHCreateShellItemArrayFromIDLists(UINT Count, PCIDLIST_ABSOLUTE_ARRAY Lists, IShellItemArray **Array)
{
    static const ITEMIDLIST Desktop = {};
    CComHeapPtr<PCUIDLIST_RELATIVE> Items;
    CComPtr<IDataObject> Data;
    HRESULT hr;

    *Array = NULL;
    if (!Count || !Lists)
        return E_INVALIDARG;
    if (!Lists[0] || !Items.Allocate(Count))
        return E_OUTOFMEMORY;
    for (UINT i = 0; i < Count; i++)
        Items[i] = Lists[i] ? Lists[i] : &Desktop;
    hr = IDataObject_Constructor(NULL, &Desktop, Items, Count, FALSE, &Data);
    return SUCCEEDED(hr) ? SHCreateShellItemArrayFromDataObject(Data, IID_PPV_ARG(IShellItemArray, Array)) : hr;
}
