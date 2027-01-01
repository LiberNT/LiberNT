/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Chooses the icons of files and folders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

typedef struct
{
    WCHAR File[MAX_PATH];
    int Index;
} FS_ICON;

static HRESULT
getKnownFolderIconLocation(LPCWSTR path, LPWSTR iconFile, UINT cchMax, int *iconIndex)
{
    static const struct
    {
        const KNOWNFOLDERID *id;
        int icon;
    } folders[] =
    {
        { &FOLDERID_Desktop,   IDI_SHELL_DESKTOP },
        { &FOLDERID_Documents, IDI_SHELL_MY_DOCUMENTS },
        { &FOLDERID_Downloads, IDI_SHELL_DOWNLOADS },
        { &FOLDERID_Music,     IDI_SHELL_MY_MUSIC },
        { &FOLDERID_Pictures,  IDI_SHELL_MY_PICTURES },
        { &FOLDERID_Videos,    IDI_SHELL_MY_MOVIES },
    };

    for (UINT i = 0; i < _countof(folders); ++i)
    {
        CComHeapPtr<WCHAR> folderPath;
        if (FAILED(SHGetKnownFolderPath(*folders[i].id, KF_FLAG_DONT_VERIFY, NULL, &folderPath)))
            continue;

        PathRemoveBackslashW(folderPath);
        if (lstrcmpiW(path, folderPath) != 0)
            continue;

        HRESULT hr = StringCchCopyW(iconFile, cchMax, swShell32Name);
        if (FAILED(hr))
            return hr;
        *iconIndex = -folders[i].icon;
        return S_OK;
    }

    return S_FALSE;
}

static BOOL IniIconFile(PCWSTR Folder, PCWSTR IniFile, PCWSTR Entry, FS_ICON *Icon)
{
    WCHAR Value[MAX_PATH], File[MAX_PATH];
    DWORD Length;

    if (!GetPrivateProfileStringW(L".ShellClassInfo", Entry, L"", Value, _countof(Value), IniFile))
        return FALSE;
    Length = ExpandEnvironmentStringsW(Value, File, _countof(File));
    if (!Length || Length > _countof(File))
        return FALSE;
    Icon->Index = PathParseIconLocationW(File);
    return PathCombineW(Icon->File, Folder, File) != NULL;
}

/* HCR_GetIconW opens DefaultIcon below the name it gets */
static BOOL IniClassIcon(PCWSTR Folder, PCWSTR Entry, FS_ICON *Icon)
{
    WCHAR Key[_countof(L"CLSID\\") + CHARS_IN_GUID] = L"CLSID\\";
    CLSID Class;

    return SUCCEEDED(FsDirectoryClass(Folder, Entry, &Class)) &&
           StringFromGUID2(Class, Key + _countof(L"CLSID\\") - 1, CHARS_IN_GUID) &&
           HCR_GetIconW(Key, Icon->File, NULL, _countof(Icon->File), &Icon->Index);
}

static BOOL OwnFolderIcon(IShellFolder *Folder, PCUITEMID_CHILD Item, FS_ICON *Icon)
{
    WCHAR Path[MAX_PATH], IniFile[MAX_PATH];

    if (!ILGetDisplayNameExW(Folder, Item, Path, ILGDN_FORPARSING) || !PathIsDirectoryW(Path))
        return FALSE;
    if ((_ILGetFileAttributes(Item, NULL, 0) & FS_CUSTOMIZED) && PathCombineW(IniFile, Path, L"desktop.ini"))
    {
        if (IniIconFile(Path, IniFile, L"IconResource", Icon))
            return TRUE;
        if (IniIconFile(Path, IniFile, L"IconFile", Icon))
        {
            Icon->Index = GetPrivateProfileIntW(L".ShellClassInfo", L"IconIndex", 0, IniFile);
            return TRUE;
        }
        if (IniClassIcon(Path, L"CLSID", Icon) || IniClassIcon(Path, L"CLSID2", Icon))
            return TRUE;
    }
    PathRemoveBackslashW(Path);
    return getKnownFolderIconLocation(Path, Icon->File, _countof(Icon->File), &Icon->Index) == S_OK;
}

static HRESULT SetFolderIcons(IShellFolder *Folder, PCUITEMID_CHILD Item, IDefaultExtractIconInit *Init)
{
    FS_ICON Default = {}, Own;
    HRESULT hr = S_OK;

    if (!HLM_GetIconW(IDI_SHELL_FOLDER - 1, Default.File, _countof(Default.File), &Default.Index) &&
        !HCR_GetIconW(L"Folder", Default.File, NULL, _countof(Default.File), &Default.Index))
    {
        hr = StringCchCopyW(Default.File, _countof(Default.File), swShell32Name);
        Default.Index = -IDI_SHELL_FOLDER;
    }
    if (FAILED(hr))
        return hr;

    if (!OwnFolderIcon(Folder, Item, &Own))
    {
        Own = Default;
        Init->SetOpenIcon(Default.File, Default.Index < 0 ? Default.Index - 1 : Default.Index + 1);
    }
    else
    {
        Init->SetOpenIcon(Own.File, Own.Index);
    }
    Init->SetNormalIcon(Own.File, Own.Index);
    Init->SetShortcutIcon(Own.File, Own.Index);
    return Init->SetDefaultIcon(Default.File, Default.Index);
}

static HRESULT SetFileIcon(IShellFolder *Folder, PCUITEMID_CHILD Item, IDefaultExtractIconInit *Init)
{
    WCHAR Name[MAX_PATH], File[MAX_PATH];
    DWORD Size = sizeof(File);
    HKEY Key = FsItemName(Item, Name) ? FsOpenTypeKey(Name, L"DefaultIcon") : NULL;
    LSTATUS Status = ERROR_FILE_NOT_FOUND;
    PCWSTR Source = swShell32Name;
    int Index = 0;

    if (Key)
    {
        Status = RegGetValueW(Key, NULL, NULL, RRF_RT_REG_SZ, NULL, File, &Size);
        RegCloseKey(Key);
    }
    if (!Status)
    {
        Index = PathParseIconLocationW(File);
        if (wcscmp(File, L"%1") != 0)
        {
            Source = File;
        }
        else if (ILGetDisplayNameExW(Folder, Item, File, ILGDN_FORPARSING))
        {
            Init->SetFlags(GIL_NOTFILENAME | GIL_PERINSTANCE);
            return Init->SetNormalIcon(File, 0);
        }
        else
        {
            Index = 0;
        }
    }
    Init->SetFlags(GIL_NOTFILENAME | GIL_PERCLASS);
    return Init->SetNormalIcon(L"*", SIC_GetIconIndex(Source, Index, 0));
}

HRESULT FsCreateIcon(IShellFolder *Folder, PCUITEMID_CHILD Item, REFIID Interface, void **Object)
{
    CComPtr<IDefaultExtractIconInit> Init;
    HRESULT hr = SHCreateDefaultExtractIcon(IID_PPV_ARG(IDefaultExtractIconInit, &Init));

    if (SUCCEEDED(hr))
        hr = _ILIsFolder(Item) ? SetFolderIcons(Folder, Item, Init) : SetFileIcon(Folder, Item, Init);
    return SUCCEEDED(hr) ? Init->QueryInterface(Interface, Object) : hr;
}

HRESULT WINAPI CFSFolder::GetIconOf(PCUITEMID_CHILD pidl, UINT flags, int *pIconIndex)
{
    CComPtr<IExtractIconW> pei;
    WCHAR szIconFile[MAX_PATH];
    INT iIcon = 0;
    UINT uFlags = 0;
    HRESULT hr;

    if (!pidl || !pIconIndex)
        return E_INVALIDARG;

    hr = GetUIObjectOf(NULL, 1, &pidl, IID_NULL_PPV_ARG(IExtractIconW, &pei));
    if (FAILED(hr))
        return S_FALSE;
    hr = pei->GetIconLocation(flags, szIconFile, _countof(szIconFile), &iIcon, &uFlags);
    if (hr != S_OK || (uFlags & (GIL_DONTCACHE | GIL_PERINSTANCE)) ||
        ((uFlags & GIL_NOTFILENAME) && wcscmp(szIconFile, L"*") != 0))
    {
        return S_FALSE;
    }

    *pIconIndex = SIC_GetIconIndex(szIconFile, iIcon, uFlags);
    return (*pIconIndex >= 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI CFSFolder::GetOverlayIndex(PCUITEMID_CHILD pidl, int *pIndex)
{
    return SHELL32_GetItemOverlay(static_cast<IShellFolder2 *>(this), m_pidlRoot, pidl, pIndex, FALSE);
}

HRESULT WINAPI CFSFolder::GetOverlayIconIndex(PCUITEMID_CHILD pidl, int *pIconIndex)
{
    return SHELL32_GetItemOverlay(static_cast<IShellFolder2 *>(this), m_pidlRoot, pidl, pIconIndex, TRUE);
}
