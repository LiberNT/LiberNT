/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Menu titles of the verbs an IExplorerCommand handler implements
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

HRESULT
SHELL_GetExplorerCommandTitle(
    HKEY hkVerb,
    IDataObject *pDataObj,
    PCIDLIST_ABSOLUTE pidlFolder,
    PWSTR pszBuf,
    SIZE_T cchMax)
{
    CComPtr<IExplorerCommand> pCommand;
    CComPtr<IShellItemArray> pItems;
    CComHeapPtr<WCHAR> pszTitle;
    WCHAR szClsid[40];
    DWORD cbClsid = sizeof(szClsid);
    CLSID clsid;
    HRESULT hr;

    if (RegGetValueW(hkVerb, NULL, L"ExplorerCommandHandler", RRF_RT_REG_SZ, NULL, szClsid, &cbClsid) != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    hr = CLSIDFromString(szClsid, &clsid);
    if (FAILED(hr))
        return hr;
    hr = CoCreateInstance(clsid, NULL, CLSCTX_ALL, IID_PPV_ARG(IExplorerCommand, &pCommand));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    if (pDataObj)
        SHCreateShellItemArrayFromDataObject(pDataObj, IID_PPV_ARG(IShellItemArray, &pItems));
    else if (pidlFolder)
        SHCreateShellItemArrayFromIDLists(1, (PCIDLIST_ABSOLUTE_ARRAY)&pidlFolder, &pItems);
    hr = pCommand->GetTitle(pItems, &pszTitle);
    if (FAILED(hr))
        return hr;
    if (!pszTitle || !*pszTitle)
        return E_FAIL;
    return StringCchCopyW(pszBuf, cchMax, pszTitle);
}
