/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creates the folder object of an item and asks it about the items below
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HRESULT InitializeFolder(IShellFolder *Folder, PCIDLIST_ABSOLUTE List, const PERSIST_FOLDER_TARGET_INFO *Target)
{
    CComPtr<IPersistFolder3> Targeted;
    CComPtr<IPersistFolder> Plain;

    if (Target && SUCCEEDED(Folder->QueryInterface(IID_PPV_ARG(IPersistFolder3, &Targeted))))
        return Targeted->InitializeEx(NULL, List, Target);
    if (SUCCEEDED(Folder->QueryInterface(IID_PPV_ARG(IPersistFolder, &Plain))))
        return Plain->Initialize(List);
    return S_OK;
}

HRESULT SHELL32_CoCreateInitSF(LPCITEMIDLIST pidlRoot, PERSIST_FOLDER_TARGET_INFO *ppfti, LPCITEMIDLIST pidlChild,
                               const GUID *clsid, REFIID riid, LPVOID *ppvOut)
{
    CComPtr<IShellFolder> Folder;
    CComHeapPtr<ITEMIDLIST> List;
    HRESULT hr;

    *ppvOut = NULL;
    hr = SHCoCreateInstance(NULL, clsid, NULL, IID_PPV_ARG(IShellFolder, &Folder));
    if (SUCCEEDED(hr) && (pidlRoot || pidlChild))
        hr = SHILCombine(pidlRoot, pidlChild, &List);
    if (SUCCEEDED(hr))
        hr = InitializeFolder(Folder, List, ppfti);
    return SUCCEEDED(hr) ? Folder->QueryInterface(riid, ppvOut) : hr;
}

HRESULT SHELL32_CoCreateInitSF(LPCITEMIDLIST pidlRoot, const GUID *clsid, int csidl, REFIID riid, LPVOID *ppvOut)
{
    PERSIST_FOLDER_TARGET_INFO Target = {};

    Target.dwAttributes = -1;
    Target.csidl = csidl;
    return SHELL32_CoCreateInitSF(pidlRoot, &Target, NULL, clsid, riid, ppvOut);
}

HRESULT SHELL32_BindToSF(LPCITEMIDLIST pidlRoot, PERSIST_FOLDER_TARGET_INFO *ppfti, LPCITEMIDLIST pidl, const GUID *clsid,
                         REFIID riid, LPVOID *ppvOut)
{
    CComPtr<IShellFolder> Folder;
    CComHeapPtr<ITEMIDLIST> First;
    HRESULT hr;

    *ppvOut = NULL;
    First.Attach(ILCloneFirst(pidl));
    if (!First)
        return E_OUTOFMEMORY;
    hr = SHELL32_CoCreateInitSF(pidlRoot, ppfti, First, clsid, IID_PPV_ARG(IShellFolder, &Folder));
    if (FAILED(hr))
        return hr;
    if (_ILIsPidlSimple(pidl))
        return Folder->QueryInterface(riid, ppvOut);
    return Folder->BindToObject(ILGetNext(pidl), NULL, riid, ppvOut);
}

static HRESULT BindToFirst(IShellFolder2 *Folder, PCUIDLIST_RELATIVE List, IShellFolder **Child)
{
    CComHeapPtr<ITEMIDLIST> First;

    First.Attach(ILCloneFirst(List));
    return First ? Folder->BindToObject(First, NULL, IID_PPV_ARG(IShellFolder, Child)) : E_OUTOFMEMORY;
}

/* A single item is asked for the name of an empty list, which is its own */
HRESULT SHELL32_GetDisplayNameOfChild(IShellFolder2 *psf, LPCITEMIDLIST pidl, DWORD dwFlags, LPSTRRET strRet)
{
    CComPtr<IShellFolder> Child;
    HRESULT hr = BindToFirst(psf, pidl, &Child);

    return SUCCEEDED(hr) ? Child->GetDisplayNameOf(ILGetNext(pidl), dwFlags, strRet) : hr;
}

HRESULT SHELL32_ParseNextElement(IShellFolder2 *psf, HWND hwndOwner, LPBC pbc, LPITEMIDLIST *pidlInOut, LPOLESTR szNext,
                                 DWORD *pEaten, DWORD *pdwAttributes)
{
    CComPtr<IShellFolder> Child;
    CComHeapPtr<ITEMIDLIST> Below;
    LPITEMIDLIST Whole;
    HRESULT hr = psf->BindToObject(*pidlInOut, pbc, IID_PPV_ARG(IShellFolder, &Child));

    if (SUCCEEDED(hr))
        hr = Child->ParseDisplayName(hwndOwner, pbc, szNext, pEaten, &Below, pdwAttributes);
    if (SUCCEEDED(hr))
        hr = SHILCombine(*pidlInOut, Below, &Whole);
    if (FAILED(hr))
        return hr;
    ILFree(*pidlInOut);
    *pidlInOut = Whole;
    return S_OK;
}

HRESULT SHELL_CreateAbsolutePidl(IShellFolder *pSF, PCUIDLIST_RELATIVE pidlChild, PIDLIST_ABSOLUTE *ppPidl)
{
    CComHeapPtr<ITEMIDLIST> Folder;
    HRESULT hr = SHGetIDListFromObject(pSF, &Folder);

    return SUCCEEDED(hr) ? SHILCombine(Folder, pidlChild, ppPidl) : hr;
}

HRESULT SHELL32_CompareChildren(IShellFolder2 *psf, LPARAM lParam, LPCITEMIDLIST pidl1, LPCITEMIDLIST pidl2)
{
    PCUIDLIST_RELATIVE Below1 = ILGetNext(pidl1), Below2 = ILGetNext(pidl2);
    const int End1 = _ILIsEmpty(Below1), End2 = _ILIsEmpty(Below2);
    CComPtr<IShellFolder> Child;
    HRESULT hr;

    if (End1 || End2)
        return MAKE_COMPARE_HRESULT(End2 - End1);
    hr = BindToFirst(psf, pidl1, &Child);
    if (hr == E_OUTOFMEMORY)
        return hr;
    return SUCCEEDED(hr) ? Child->CompareIDs(lParam, Below1, Below2) : MAKE_COMPARE_HRESULT(0);
}
