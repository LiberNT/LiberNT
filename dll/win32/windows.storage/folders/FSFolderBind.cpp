/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens the items of a file system folder: subfolders, handlers of a file type and drop targets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

HRESULT WINAPI CFSFolder::EnumObjects(HWND hwndOwner, DWORD dwFlags, LPENUMIDLIST *ppEnumIDList)
{
    if (!ppEnumIDList)
        return E_INVALIDARG;
    *ppEnumIDList = NULL;
    if (m_sPathTarget)
        return FsCreateEnumerator(m_sPathTarget, dwFlags, ppEnumIDList);
    if (m_pidlRoot)
        return E_INVALIDARG;
    return ShellObjectCreator<CEnumIDListBase>(IID_PPV_ARG(IEnumIDList, ppEnumIDList));
}

static HRESULT FileFolderClass(PCWSTR Name, CLSID *Class)
{
    HRESULT hr = FsTypeClass(Name, L"CLSID", Class);

    if (hr != S_OK || FsClassHasKey(*Class, L"ShellFolder"))
        return hr;
    if (!FsClassHasKey(*Class, L"BrowseInPlace"))
        return S_FALSE;
    *Class = CLSID_ShellDocObjView;
    return S_OK;
}

HRESULT WINAPI CFSFolder::BindToObject(PCUIDLIST_RELATIVE pidl, LPBC pbc, REFIID riid, LPVOID *ppvOut)
{
    PERSIST_FOLDER_TARGET_INFO Target = {};
    WCHAR Name[MAX_PATH];
    CLSID Class;
    HRESULT hr;

    if (!ppvOut)
        return E_INVALIDARG;
    *ppvOut = NULL;
    if (!m_pidlRoot || !FsItemName(pidl, Name))
        return E_INVALIDARG;

    Target.dwAttributes = -1;
    Target.csidl = -1;
    /* TODO: a folder whose path is longer than PERSIST_FOLDER_TARGET_INFO can hold */
    hr = FsItemPath(m_sPathTarget, pidl, Target.szTargetParsingName);
    if (FAILED(hr))
        return hr;

    if (_ILIsPidlSimple(pidl) && (IsEqualIID(riid, IID_IPropertyStoreFactory) || IsEqualIID(riid, IID_IPropertyStore)))
        return CFSPropertyStoreFactory_CreateInstance(m_pidlRoot, this, pidl, Target.szTargetParsingName, riid, ppvOut);

    if (_ILIsPidlSimple(pidl) && _ILIsFolder(pidl) &&
        (IsEqualIID(riid, IID_IPropertyBag) || IsEqualIID(riid, IID_IPropertyBag2)))
    {
        BIND_OPTS opts = { sizeof(opts) };
        WCHAR szIniFile[MAX_PATH];

        if (!pbc || FAILED(pbc->GetBindOptions(&opts)))
            opts.grfMode = STGM_READ;
        hr = FsJoinPath(Target.szTargetParsingName, L"desktop.ini", szIniFile);
        if (FAILED(hr))
            return hr;
        return SHCreatePropertyBagOnProfileSection(szIniFile, L"ViewState", opts.grfMode, riid, ppvOut);
    }

    if (!_ILIsFolder(pidl))
    {
        hr = FileFolderClass(Name, &Class);
        if (hr == S_FALSE)
            return IsEqualIID(riid, IID_IUnknown) ? E_NOTIMPL : E_FAIL;
        if (FAILED(hr))
            return hr;
        return SHELL32_BindToSF(m_pidlRoot, &Target, pidl, &Class, riid, ppvOut);
    }

    if ((_ILGetFileAttributes(pidl, NULL, 0) & FS_CUSTOMIZED) &&
        SUCCEEDED(FsDirectoryClass(Target.szTargetParsingName, L"CLSID", &Class)) &&
        SUCCEEDED(SHELL32_BindToSF(m_pidlRoot, &Target, pidl, &Class, riid, ppvOut)))
    {
        return S_OK;
    }
    return SHELL32_BindToSF(m_pidlRoot, &Target, pidl, &CLSID_ShellFSFolder, riid, ppvOut);
}

HRESULT WINAPI CFSFolder::BindToStorage(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut)
{
    /* TODO: open a file as IStream and a folder as IStorage */
    if (!ppvOut)
        return E_INVALIDARG;
    *ppvOut = NULL;
    return E_NOTIMPL;
}

HRESULT CFSFolder::_CreateShellExtInstance(const CLSID *pclsid, LPCITEMIDLIST pidl, REFIID riid, LPVOID *ppvOut)
{
    WCHAR wszPath[MAX_PATH];
    CComPtr<IUnknown> punk;
    CComPtr<IInitializeWithItem> pInitItem;
    CComPtr<IInitializeWithStream> pInitStream;
    CComPtr<IInitializeWithFile> pInitFile;
    CComPtr<IPersistFile> pp;
    HRESULT hr;

    hr = FsItemPath(m_sPathTarget, pidl, wszPath);
    if (SUCCEEDED(hr))
        hr = SHCoCreateInstance(NULL, pclsid, NULL, IID_PPV_ARG(IUnknown, &punk));
    if (FAILED(hr))
        return hr;

    if (SUCCEEDED(punk->QueryInterface(IID_PPV_ARG(IInitializeWithItem, &pInitItem))))
    {
        CComPtr<IShellItem> psi;
        hr = SHCreateItemFromParsingName(wszPath, NULL, IID_PPV_ARG(IShellItem, &psi));
        if (SUCCEEDED(hr))
            hr = pInitItem->Initialize(psi, STGM_READ);
    }
    else if (SUCCEEDED(punk->QueryInterface(IID_PPV_ARG(IInitializeWithStream, &pInitStream))))
    {
        CComPtr<IStream> pStream;
        hr = SHCreateStreamOnFileEx(wszPath, STGM_READ | STGM_SHARE_DENY_NONE, FILE_ATTRIBUTE_NORMAL, FALSE, NULL, &pStream);
        if (SUCCEEDED(hr))
            hr = pInitStream->Initialize(pStream, STGM_READ);
    }
    else if (SUCCEEDED(punk->QueryInterface(IID_PPV_ARG(IInitializeWithFile, &pInitFile))))
    {
        hr = pInitFile->Initialize(wszPath, STGM_READ);
    }
    else if (SUCCEEDED(punk->QueryInterface(IID_PPV_ARG(IPersistFile, &pp))))
    {
        hr = pp->Load(wszPath, STGM_READ);
    }
    else
    {
        hr = E_NOINTERFACE;
    }
    return SUCCEEDED(hr) ? punk->QueryInterface(riid, ppvOut) : hr;
}

/* S_FALSE for a type without a handler for this interface */
HRESULT CFSFolder::_CreateExtensionUIObject(LPCITEMIDLIST pidl, REFIID riid, LPVOID *ppvOut)
{
    WCHAR Key[_countof(L"ShellEx\\") + CHARS_IN_GUID] = L"ShellEx\\", Name[MAX_PATH];
    CLSID Class;
    HRESULT hr;

    if (!FsItemName(pidl, Name) || !StringFromGUID2(riid, Key + _countof(L"ShellEx\\") - 1, CHARS_IN_GUID))
        return E_INVALIDARG;
    hr = FsTypeClass(Name, Key, &Class);
    return hr == S_OK ? _CreateShellExtInstance(&Class, pidl, riid, ppvOut) : hr;
}

HRESULT CFSFolder::_GetDropTarget(LPCITEMIDLIST pidl, LPVOID *ppvOut)
{
    CComPtr<IShellFolder> Child;
    WCHAR Name[MAX_PATH];
    CLSID Class;
    HRESULT hr;

    if (!FsItemName(pidl, Name))
        return E_INVALIDARG;
    if (_ILIsFolder(pidl))
    {
        hr = BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &Child));
        return SUCCEEDED(hr) ? Child->CreateViewObject(NULL, IID_IDropTarget, ppvOut) : hr;
    }
    hr = FsTypeClass(Name, L"shellex\\DropHandler", &Class);
    if (hr != S_OK)
        return FAILED(hr) ? hr : E_NOTIMPL;
    return _CreateShellExtInstance(&Class, pidl, IID_IDropTarget, ppvOut);
}

HRESULT CFSFolder::_GetIconHandler(LPCITEMIDLIST pidl, REFIID riid, LPVOID *ppvOut)
{
    WCHAR Name[MAX_PATH];
    CLSID Class;

    if (_ILIsValue(pidl) && FsItemName(pidl, Name) && FsTypeClass(Name, L"shellex\\IconHandler", &Class) == S_OK &&
        SUCCEEDED(_CreateShellExtInstance(&Class, pidl, riid, ppvOut)))
    {
        return S_OK;
    }
    return S_FALSE;
}

HRESULT WINAPI CFSFolder::GetUIObjectOf(HWND hwndOwner, UINT cidl, PCUITEMID_CHILD_ARRAY apidl, REFIID riid,
                                        UINT *prgfInOut, LPVOID *ppvOut)
{
    HRESULT hr = S_FALSE;

    if (!ppvOut)
        return E_INVALIDARG;
    *ppvOut = NULL;
    if (cidl && !apidl)
        return E_INVALIDARG;

    /* An extension may answer for a single file */
    if (cidl == 1 && _ILIsValue(*apidl))
        hr = _CreateExtensionUIObject(*apidl, riid, ppvOut);
    if (hr != S_FALSE)
        return hr;

    if (IsEqualIID(riid, IID_IDataObject))
    {
        if (!cidl)
            return E_INVALIDARG;
        return IDataObject_Constructor(hwndOwner, m_pidlRoot, apidl, cidl, TRUE, reinterpret_cast<IDataObject **>(ppvOut));
    }
    if (IsEqualIID(riid, IID_IContextMenu) && cidl)
    {
        CRegKeyHandleArray Classes;
        DEFCONTEXTMENU Menu = { hwndOwner, this, m_pidlRoot, this, cidl, apidl };

        AddFSClassKeysToArray(cidl, apidl, Classes, Classes);
        Menu.cKeys = Classes.cKeys;
        Menu.aKeys = Classes.hKeys;
        return SHCreateDefaultContextMenu(&Menu, riid, ppvOut);
    }
    if ((IsEqualIID(riid, IID_IExtractIconA) || IsEqualIID(riid, IID_IExtractIconW)) && cidl == 1)
    {
        hr = _GetIconHandler(apidl[0], riid, ppvOut);
        return hr == S_OK ? hr : FsCreateIcon(this, apidl[0], riid, ppvOut);
    }
    if (IsEqualIID(riid, IID_IDropTarget))
        return cidl == 1 ? _GetDropTarget(apidl[0], ppvOut) : CFSDropTarget_CreateInstance(m_sPathTarget, riid, ppvOut);
    return E_NOINTERFACE;
}
