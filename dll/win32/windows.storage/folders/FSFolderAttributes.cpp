/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shell attributes of files and folders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

static const DWORD FS_CHEAP_ATTRIBUTES = SFGAO_CANCOPY | SFGAO_CANLINK | SFGAO_STORAGE | SFGAO_DROPTARGET |
                                         SFGAO_STORAGEANCESTOR | SFGAO_FILESYSANCESTOR | SFGAO_FOLDER |
                                         SFGAO_FILESYSTEM;
static const DWORD FS_TRIGGER_ATTRIBUTES = FS_CHEAP_ATTRIBUTES | SFGAO_CANMOVE | SFGAO_CANRENAME | SFGAO_CANDELETE |
                                           SFGAO_HASPROPSHEET | SFGAO_LINK | SFGAO_READONLY | SFGAO_STREAM |
                                           SFGAO_HASSUBFOLDER;
static const DWORD FS_MULTI_ATTRIBUTES = SFGAO_CANCOPY | SFGAO_CANLINK | SFGAO_HASPROPSHEET | SFGAO_DROPTARGET |
                                         SFGAO_FILESYSTEM;
static const DWORD FS_MULTI_EDIT_ATTRIBUTES = SFGAO_CANMOVE | SFGAO_CANRENAME | SFGAO_CANDELETE;

static DWORD
SHELL32_MaskFSItemAttributes(DWORD dwRequested, DWORD dwAttributes)
{
    DWORD dwResult = dwRequested & dwAttributes;

    if ((dwRequested & FS_TRIGGER_ATTRIBUTES) ||
        (dwRequested & dwAttributes & (SFGAO_HIDDEN | SFGAO_NONENUMERATED)))
    {
        dwResult |= dwAttributes & FS_CHEAP_ATTRIBUTES;
    }
    if (dwRequested & (SFGAO_CANMOVE | SFGAO_CANDELETE))
        dwResult |= dwAttributes & (SFGAO_CANMOVE | SFGAO_CANDELETE);
    if (dwRequested & SFGAO_CANRENAME)
        dwResult |= dwAttributes & SFGAO_HASPROPSHEET;
    return dwResult;
}

static BOOL ItemExists(IShellFolder *Folder, PCUITEMID_CHILD Item)
{
    CComHeapPtr<WCHAR> Path;
    STRRET Name;

    return SUCCEEDED(Folder->GetDisplayNameOf(Item, SHGDN_FORPARSING, &Name)) &&
           SUCCEEDED(StrRetToStrW(&Name, Item, &Path)) && PathFileExistsW(Path);
}

static BOOL HasSubFolder(IShellFolder *Folder, PCUITEMID_CHILD Item)
{
    CComPtr<IShellFolder> Child;
    CComPtr<IEnumIDList> Items;

    return SUCCEEDED(Folder->BindToObject(Item, NULL, IID_PPV_ARG(IShellFolder, &Child))) &&
           SUCCEEDED(Child->EnumObjects(NULL, SHCONTF_FOLDERS, &Items)) && Items->Skip(1) == S_OK;
}

static SFGAOF AttributesOfFile(DWORD File)
{
    static const struct
    {
        DWORD File;
        SFGAOF Shell;
    } Map[] =
    {
        { FILE_ATTRIBUTE_DIRECTORY,  SFGAO_FOLDER | SFGAO_STORAGE | SFGAO_FILESYSANCESTOR | SFGAO_STORAGEANCESTOR },
        { FILE_ATTRIBUTE_HIDDEN,     SFGAO_HIDDEN | SFGAO_GHOSTED },
        { FILE_ATTRIBUTE_READONLY,   SFGAO_READONLY },
        { FILE_ATTRIBUTE_SYSTEM,     SFGAO_SYSTEM },
        { FILE_ATTRIBUTE_COMPRESSED, SFGAO_COMPRESSED },
        { FILE_ATTRIBUTE_ENCRYPTED,  SFGAO_ENCRYPTED },
    };
    SFGAOF Attributes = SFGAO_CANCOPY | SFGAO_CANMOVE | SFGAO_CANLINK | SFGAO_CANRENAME | SFGAO_CANDELETE |
                        SFGAO_HASPROPSHEET | SFGAO_DROPTARGET | SFGAO_FILESYSTEM;

    for (UINT i = 0; i < _countof(Map); i++)
    {
        if (File & Map[i].File)
            Attributes |= Map[i].Shell;
    }
    return Attributes;
}

static BOOL IsLeftOut(DWORD File)
{
    const SHCONTF Shown = SHELL_GetDefaultFolderEnumSHCONTF();

    return (File & FILE_ATTRIBUTE_HIDDEN) &&
           (!(Shown & SHCONTF_INCLUDEHIDDEN) ||
            ((File & FILE_ATTRIBUTE_SYSTEM) && !(Shown & SHCONTF_INCLUDESUPERHIDDEN)));
}

HRESULT SHELL32_GetFSItemAttributes(IShellFolder * psf, LPCITEMIDLIST pidl, LPDWORD pdwAttributes)
{
    const DWORD Requested = *pdwAttributes, File = _ILGetFileAttributes(pidl, NULL, 0);
    SFGAOF Attributes = AttributesOfFile(File), OfType;
    WCHAR Name[MAX_PATH];

    if (!FsItemName(pidl, Name))
        return E_INVALIDARG;
    if ((Requested & SFGAO_VALIDATE) && !ItemExists(psf, pidl))
        return E_FAIL;

    if (!(File & FILE_ATTRIBUTE_DIRECTORY))
    {
        Attributes |= SFGAO_STREAM;
        if (Name[0] == L'~' && (File & FILE_ATTRIBUTE_HIDDEN))
            Attributes |= SFGAO_SYSTEM;
        if (FsTypeIsFolder(Name, &OfType))
            Attributes |= SFGAO_FOLDER | SFGAO_STORAGE;
        Attributes |= OfType;
        if (!lstrcmpiW(PathFindExtensionW(Name), L".lnk"))
            Attributes |= SFGAO_LINK;
    }
    if ((Requested & SFGAO_NONENUMERATED) && IsLeftOut(File))
        Attributes |= SFGAO_NONENUMERATED;
    if ((Requested & SFGAO_HASSUBFOLDER) && HasSubFolder(psf, pidl))
        Attributes |= SFGAO_HASSUBFOLDER;

    *pdwAttributes = Attributes;
    return S_OK;
}

HRESULT WINAPI CFSFolder::GetAttributesOf(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, DWORD *rgfInOut)
{
    DWORD Requested, Attributes;
    HRESULT hr;

    if (!rgfInOut || (cidl && !apidl))
        return E_INVALIDARG;

    Requested = Attributes = *rgfInOut;
    if (cidl != 1 || !_ILIsFolderOrFile(apidl[0]))
    {
        /* TODO: a volume that is read-only allows no FS_MULTI_EDIT_ATTRIBUTES */
        *rgfInOut = FS_MULTI_ATTRIBUTES;
        if (Requested & FS_MULTI_EDIT_ATTRIBUTES)
            *rgfInOut |= FS_MULTI_EDIT_ATTRIBUTES;
        return S_OK;
    }

    if (Requested)
    {
        hr = SHELL32_GetFSItemAttributes(this, apidl[0], &Attributes);
        if (FAILED(hr))
            return hr;
        *rgfInOut = SHELL32_MaskFSItemAttributes(Requested, Attributes) & ~SFGAO_VALIDATE;
    }
    return S_OK;
}
