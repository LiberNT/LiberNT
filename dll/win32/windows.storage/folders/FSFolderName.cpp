/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Turns names into items and items into names, and renames them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

static HRESULT NextElement(PCWSTR *Rest, WCHAR (&Element)[MAX_PATH])
{
    PCWSTR Start = *Rest, End = wcschr(Start, L'\\');
    const SIZE_T Length = End ? End - Start : wcslen(Start);

    *Rest = End && End[1] ? End + 1 : NULL;
    if (!Length)
        return E_INVALIDARG;
    return StringCchCopyNW(Element, _countof(Element), Start, Length);
}

HRESULT CFSFolder::_ParseSimple(_In_ LPOLESTR lpszDisplayName, _Inout_ WIN32_FIND_DATAW *pFind, _Out_ LPITEMIDLIST *ppidl)
{
    WIN32_FIND_DATAW Parent = {};
    CComHeapPtr<ITEMIDLIST> List;
    PCWSTR Rest = lpszDisplayName;
    HRESULT hr;

    *ppidl = NULL;
    Parent.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    do
    {
        LPITEMIDLIST Item;

        hr = NextElement(&Rest, pFind->cFileName);
        if (FAILED(hr))
            return hr;
        if (Rest)
            wcscpy(Parent.cFileName, pFind->cFileName);
        Item = _ILCreateFromFindDataW(Rest ? &Parent : pFind);
        hr = Item ? SHILAppend(Item, &List.m_pData) : E_OUTOFMEMORY;
        if (FAILED(hr))
            return hr;
    } while (Rest);

    *ppidl = List.Detach();
    return S_OK;
}

BOOL CFSFolder::_GetFindDataFromName(_In_ LPCWSTR pszName, _Out_ WIN32_FIND_DATAW *pFind)
{
    WCHAR Path[MAX_PATH];
    HANDLE Search;

    if (FAILED(FsJoinPath(m_sPathTarget, pszName, Path)))
    {
        SetLastError(m_sPathTarget ? ERROR_FILENAME_EXCED_RANGE : ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    Search = FindFirstFileW(Path, pFind);
    if (Search == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Search);
    return TRUE;
}

HRESULT CFSFolder::_CreateIDListFromName(LPCWSTR pszName, DWORD attrs, IBindCtx *pbc, LPITEMIDLIST *ppidl)
{
    WIN32_FIND_DATAW Data = {};
    HRESULT hr;

    UNREFERENCED_PARAMETER(pbc);
    *ppidl = NULL;
    if (PathIsDosDevice(pszName) != FALSE)
        return __HRESULT_FROM_WIN32(ERROR_BAD_DEVICE);
    if (attrs != INVALID_FILE_ATTRIBUTES)
    {
        Data.dwFileAttributes = attrs;
        hr = StringCchCopyW(Data.cFileName, _countof(Data.cFileName), pszName);
        if (FAILED(hr))
            return hr;
    }
    else if (!_GetFindDataFromName(pszName, &Data))
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    *ppidl = _ILCreateFromFindDataW(&Data);
    return *ppidl ? S_OK : E_OUTOFMEMORY;
}

/* Windows leaves pchEaten alone */
HRESULT WINAPI CFSFolder::ParseDisplayName(HWND hwndOwner, LPBC pbc, LPOLESTR lpszDisplayName, DWORD *pchEaten,
                                           PIDLIST_RELATIVE *ppidl, DWORD *pdwAttributes)
{
    WIN32_FIND_DATAW Data;
    WCHAR Element[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> Item, Below;
    CComPtr<IShellFolder> Child;
    PCWSTR Rest = lpszDisplayName;
    HRESULT hr;

    if (!ppidl)
        return E_INVALIDARG;
    *ppidl = NULL;
    if (!lpszDisplayName || !*lpszDisplayName)
        return E_INVALIDARG;

    if (SHIsFileSysBindCtx(pbc, &Data) == S_OK)
    {
        hr = _ParseSimple(lpszDisplayName, &Data, &Item);
        if (FAILED(hr))
            return hr;
    }
    else
    {
        hr = NextElement(&Rest, Element);
        if (hr == STRSAFE_E_INSUFFICIENT_BUFFER)
            return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
        if (FAILED(hr))
            return hr;
        if (!PathIsValidElement(Element))
            return E_INVALIDARG;

        hr = _CreateIDListFromName(Element, INVALID_FILE_ATTRIBUTES, pbc, &Item);
        if (!Rest && (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) &&
            (BindCtx_GetMode(pbc, 0) & STGM_CREATE))
        {
            hr = _CreateIDListFromName(Element, FILE_ATTRIBUTE_NORMAL, pbc, &Item);
        }
        if (FAILED(hr))
            return hr;

        if (Rest)
        {
            hr = BindToObject(Item, pbc, IID_PPV_ARG(IShellFolder, &Child));
            if (SUCCEEDED(hr))
                hr = Child->ParseDisplayName(hwndOwner, pbc, const_cast<LPOLESTR>(Rest), NULL, &Below, pdwAttributes);
            if (FAILED(hr))
                return hr;
            return SHILCombine(Item, Below, ppidl);
        }
    }

    if (pdwAttributes && *pdwAttributes)
    {
        LPCITEMIDLIST Last = ILFindLastID(Item);
        GetAttributesOf(1, &Last, pdwAttributes);
    }
    *ppidl = Item.Detach();
    return S_OK;
}

static BOOL LocalizedName(PCWSTR Folder, PCUITEMID_CHILD Item, PWSTR Localized, UINT Count)
{
    WCHAR Path[MAX_PATH], File[MAX_PATH], Value[MAX_PATH + 32];

    return SUCCEEDED(FsItemPath(Folder, Item, Path)) && SUCCEEDED(FsJoinPath(Path, L"desktop.ini", File)) &&
           GetPrivateProfileStringW(L".ShellClassInfo", L"LocalizedResourceName", L"", Value, _countof(Value), File) &&
           Value[0] == L'@' && SUCCEEDED(SHLoadIndirectString(Value, Localized, Count, NULL));
}

static BOOL LocalizedFileName(PCWSTR Folder, PCWSTR Name, PWSTR Localized, UINT Count)
{
    WCHAR File[MAX_PATH], Value[MAX_PATH + 32];

    return Folder && PathIsSystemFolderW(Folder, 0) && SUCCEEDED(FsJoinPath(Folder, L"desktop.ini", File)) &&
           GetPrivateProfileStringW(L"LocalizedFileNames", Name, L"", Value, _countof(Value), File) &&
           SUCCEEDED(SHLoadIndirectString(Value, Localized, Count, NULL)) && Localized[0];
}

/* A path that is longer than MAX_PATH says so with its prefix */
static HRESULT SetLongName(PCWSTR Folder, PCWSTR Name, LPSTRRET Result)
{
    const SIZE_T Count = wcslen(Folder) + wcslen(Name) + _countof(L"\\\\?\\UNC\\");
    const BOOL Prefixed = !wcsncmp(Folder, L"\\\\?\\", 4), Share = !Prefixed && Folder[0] == L'\\' && Folder[1] == L'\\';
    PCWSTR Prefix = Prefixed ? L"" : Share ? L"\\\\?\\UNC" : L"\\\\?\\";
    CComHeapPtr<WCHAR> Path;

    if (!Path.Allocate(Count))
        return E_OUTOFMEMORY;
    StringCchPrintfW(Path, Count, L"%s%s\\%s", Prefix, Share ? Folder + 1 : Folder, Name);
    Result->uType = STRRET_WSTR;
    Result->pOleStr = Path.Detach();
    return S_OK;
}

HRESULT WINAPI CFSFolder::GetDisplayNameOf(PCUITEMID_CHILD pidl, DWORD dwFlags, LPSTRRET strRet)
{
    const BOOL Parsing = (GET_SHGDN_FOR(dwFlags) & SHGDN_FORPARSING) != 0;
    const BOOL Full = Parsing && GET_SHGDN_RELATION(dwFlags) != SHGDN_INFOLDER;
    WCHAR Name[MAX_PATH], Path[MAX_PATH], Localized[MAX_PATH];

    if (!strRet)
        return E_INVALIDARG;

    if (!pidl || !pidl->mkid.cb)
    {
        if (!Full)
            return E_INVALIDARG;
        if (m_sPathTarget)
            return SHSetStrRet(strRet, m_sPathTarget);
        if (!m_pidlRoot && SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, Name)))
            return SHSetStrRet(strRet, Name);
        return E_FAIL;
    }

    if (!FsItemName(pidl, Name))
        return E_INVALIDARG;
    if (!_ILIsPidlSimple(pidl))
        return SHELL32_GetDisplayNameOfChild(this, pidl, dwFlags, strRet);
    if (Full && m_sPathTarget)
    {
        if (SUCCEEDED(FsItemPath(m_sPathTarget, pidl, Path)))
            return SHSetStrRet(strRet, Path);
        return SetLongName(m_sPathTarget, Name, strRet);
    }

    if (!Parsing && _ILIsFolder(pidl) && (_ILGetFileAttributes(pidl, NULL, 0) & FS_CUSTOMIZED) &&
        LocalizedName(m_sPathTarget, pidl, Localized, _countof(Localized)))
    {
        return SHSetStrRet(strRet, Localized);
    }
    if (!Parsing && LocalizedFileName(m_sPathTarget, Name, Localized, _countof(Localized)))
        return SHSetStrRet(strRet, Localized);
    if (!_ILIsFolder(pidl))
        SHELL_FS_ProcessDisplayFilename(Name, dwFlags);
    return SHSetStrRet(strRet, Name);
}

static HRESULT NewPath(PCWSTR Folder, PCWSTR Name, PWSTR Path)
{
    WCHAR Parent[MAX_PATH];
    HRESULT hr;

    if (PathIsFileSpecW(Name))
        return FsJoinPath(Folder, Name, Path);
    hr = StringCchCopyW(Parent, _countof(Parent), Name);
    if (FAILED(hr))
        return hr;
    PathRemoveFileSpecW(Parent);
    if (lstrcmpiW(Parent, Folder))
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    return StringCchCopyW(Path, MAX_PATH, Name);
}

HRESULT WINAPI CFSFolder::SetNameOf(HWND hwndOwner, PCUITEMID_CHILD pidl, LPCOLESTR lpName, DWORD dwFlags,
                                    PITEMID_CHILD *pPidlOut)
{
    WCHAR Name[MAX_PATH], Entered[MAX_PATH], Source[MAX_PATH], Target[MAX_PATH];
    HRESULT hr;

    if (pPidlOut)
        *pPidlOut = NULL;
    if (!lpName || !FsItemName(pidl, Name))
        return E_INVALIDARG;
    hr = StringCchCopyW(Entered, _countof(Entered), lpName);
    if (FAILED(hr))
        return hr;
    PathRemoveBlanksW(Entered);
    if (!Entered[0])
        return E_INVALIDARG;

    hr = FsItemPath(m_sPathTarget, pidl, Source);
    if (SUCCEEDED(hr))
        hr = NewPath(m_sPathTarget, Entered, Target);
    if (SUCCEEDED(hr) && !(dwFlags & SHGDN_FORPARSING) && !_ILIsFolder(pidl) && SHELL_FS_HideExtension(Name))
        hr = StringCchCatW(Target, _countof(Target), PathFindExtensionW(Name));
    if (FAILED(hr))
        return hr;

    if (!wcscmp(Source, Target))
        return pPidlOut ? SHILClone(pidl, pPidlOut) : S_OK;
    hr = SHELL_SingleFileOperation(hwndOwner, FO_RENAME, Source, Target, FOF_SILENT | FOF_ALLOWUNDO, NULL);
    if (SUCCEEDED(hr) && pPidlOut)
        hr = ParseDisplayName(hwndOwner, NULL, PathFindFileNameW(Target), NULL, pPidlOut, NULL);
    return hr;
}
