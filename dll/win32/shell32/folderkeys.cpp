/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The association keys of an item, in the order in which they add to its menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

void CloseRegKeyArray(HKEY *array, UINT cKeys)
{
    while (cKeys)
        RegCloseKey(array[--cKeys]);
}

static LSTATUS AddKey(HKEY Root, PCWSTR Name, HKEY *Keys, UINT *Count)
{
    LSTATUS Status;

    if (*Count >= _countof(CRegKeyHandleArray::hKeys))
        return ERROR_MORE_DATA;
    if (!*Name)
        return ERROR_FILE_NOT_FOUND;
    Status = RegOpenKeyExW(Root, Name, 0, KEY_READ, &Keys[*Count]);
    if (!Status)
        ++*Count;
    return Status;
}

LSTATUS AddClassKeyToArray(const WCHAR *szClass, HKEY *array, UINT *cKeys)
{
    return AddKey(HKEY_CLASSES_ROOT, szClass, array, cKeys);
}

LSTATUS AddClsidKeyToArray(REFCLSID clsid, HKEY *array, UINT *cKeys)
{
    WCHAR Name[_countof(L"CLSID\\") + CHARS_IN_GUID] = L"CLSID\\";

    StringFromGUID2(clsid, Name + _countof(L"CLSID\\") - 1, CHARS_IN_GUID);
    return AddClassKeyToArray(Name, array, cKeys);
}

static BOOL AddProgramKey(PCWSTR Extension, HKEY *Keys, UINT *Count)
{
    WCHAR Class[MAX_PATH];
    DWORD Size = sizeof(Class);

    if (HCR_GetUserChoiceProgIdW(Extension, Class, _countof(Class)) && !AddClassKeyToArray(Class, Keys, Count))
        return TRUE;
    return !RegGetValueW(HKEY_CLASSES_ROOT, Extension, NULL, RRF_RT_REG_SZ, NULL, Class, &Size) &&
           !AddClassKeyToArray(Class, Keys, Count);
}

static void AddSystemKeys(PCWSTR Extension, HKEY *Keys, UINT *Count)
{
    WCHAR Kind[MAX_PATH];
    DWORD Size = sizeof(Kind);
    HKEY Systems;

    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"SystemFileAssociations", 0, KEY_READ, &Systems))
        return;
    AddKey(Systems, Extension, Keys, Count);
    if (!RegGetValueW(HKEY_CLASSES_ROOT, Extension, L"PerceivedType", RRF_RT_REG_SZ, NULL, Kind, &Size))
        AddKey(Systems, Kind, Keys, Count);
    RegCloseKey(Systems);
}

/* learn.microsoft.com/windows/win32/shell/fa-associationarray has the order for files */
void AddFSClassKeysToArray(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, HKEY *array, UINT *cKeys)
{
    PCUITEMID_CHILD Item = apidl[0];
    WCHAR Name[MAX_PATH];
    PCWSTR Extension;

    if (_ILIsValue(Item))
    {
        Extension = _ILSimpleGetTextW(Item, Name, _countof(Name)) < _countof(Name) ? PathFindExtensionW(Name) : L"";
        if (!*Extension || !AddProgramKey(Extension, array, cKeys))
        {
            AddClassKeyToArray(Extension, array, cKeys);
            if (cidl == 1)
                AddClassKeyToArray(L"Unknown", array, cKeys);
        }
        if (*Extension)
            AddSystemKeys(Extension, array, cKeys);
        AddClassKeyToArray(L"*", array, cKeys);
        AddClassKeyToArray(L"AllFilesystemObjects", array, cKeys);
    }
    else if (_ILIsFolder(Item))
    {
        /* FIXME: the documented order is Directory, Folder, AllFilesystemObjects; the menu adds its entries in this one */
        AddClassKeyToArray(L"Folder", array, cKeys);
        AddClassKeyToArray(L"AllFilesystemObjects", array, cKeys);
        AddClassKeyToArray(L"Directory", array, cKeys);
    }
    else if (_ILIsDrive(Item))
    {
        AddClassKeyToArray(L"Drive", array, cKeys);
        AddClassKeyToArray(L"Folder", array, cKeys);
    }
}

void AddPidlClassKeysToArray(LPCITEMIDLIST pidl, HKEY *array, UINT *cKeys)
{
    PCUITEMID_CHILD Last = ILFindLastID(pidl);

    if (Last)
        AddFSClassKeysToArray(1, &Last, array, cKeys);
}

/* The menu wants the verbs of the keys, runs them itself and picks its own default */
HRESULT SHELL32_DefaultContextMenuCallBack(IShellFolder *psf, IDataObject *pdo, UINT msg)
{
    if (msg == DFM_MERGECONTEXTMENU)
        return S_OK;
    return msg == DFM_INVOKECOMMAND || msg == DFM_GETDEFSTATICID ? S_FALSE : E_NOTIMPL;
}
