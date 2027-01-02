/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which items a folder lists, what their tips say, and the items of a data object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

SHCONTF SHELL_GetDefaultFolderEnumSHCONTF()
{
    SHCONTF Flags = SHCONTF_FOLDERS | SHCONTF_NONFOLDERS;
    SHELLSTATE State;

    SHGetSetSettings(&State, SSF_SHOWALLOBJECTS | SSF_SHOWSUPERHIDDEN, FALSE);
    if (State.fShowAllObjects)
        Flags |= SHCONTF_INCLUDEHIDDEN;
    if (State.fShowSuperHidden)
        Flags |= SHCONTF_INCLUDESUPERHIDDEN;
    return Flags;
}

/* An item whose attributes cannot be read is listed */
BOOL SHELL_IncludeItemInFolderEnum(IShellFolder *pSF, PCUITEMID_CHILD pidl, SFGAOF Query, SHCONTF Flags)
{
    const SFGAOF SuperHidden = SFGAO_HIDDEN | SFGAO_SYSTEM;
    const SHCONTF Both = SHCONTF_FOLDERS | SHCONTF_NONFOLDERS;

    if (FAILED(pSF->GetAttributesOf(1, &pidl, &Query)))
        return TRUE;
    if ((Query & SFGAO_NONENUMERATED) || ((Query & SFGAO_HIDDEN) && !(Flags & SHCONTF_INCLUDEHIDDEN)) ||
        ((Query & SuperHidden) == SuperHidden && !(Flags & SHCONTF_INCLUDESUPERHIDDEN)))
    {
        return FALSE;
    }
    return (Flags & Both) == Both || !(Flags & SHCONTF_FOLDERS) == !(Query & SFGAO_FOLDER);
}

/* S_FALSE for an item without a tip */
HRESULT SHELL_QueryInfoTipAlloc(_In_ IShellFolder *pSF, _In_ DWORD dwFlags, _In_ LPCITEMIDLIST pidl, _Out_ PWSTR *ppTip)
{
    CComPtr<IQueryInfo> Info;
    HRESULT hr;

    if (!pidl)
        return E_INVALIDARG;
    hr = pSF->GetUIObjectOf(NULL, 1, &pidl, IID_NULL_PPV_ARG(IQueryInfo, &Info));
    if (SUCCEEDED(hr))
        hr = Info->GetInfoTip(dwFlags, ppTip);
    return SUCCEEDED(hr) && !*ppTip ? S_FALSE : hr;
}

HRESULT SH_GetApidlFromDataObject(IDataObject *pDataObject, PIDLIST_ABSOLUTE *ppidlfolder, PUITEMID_CHILD **apidlItems,
                                  UINT *pcidl)
{
    CDataObjectHIDA Items(pDataObject);
    LPITEMIDLIST Folder, *List;

    if (FAILED(Items.hr()))
        return Items.hr();
    List = _ILCopyCidaToaPidl(&Folder, Items);
    if (!List)
        return E_OUTOFMEMORY;
    *ppidlfolder = Folder;
    *apidlItems = List;
    *pcidl = Items->cidl;
    return S_OK;
}
