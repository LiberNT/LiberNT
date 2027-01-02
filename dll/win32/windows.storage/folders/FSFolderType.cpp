/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the registry and desktop.ini say about the type of a file or folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

BOOL FsItemName(PCUIDLIST_RELATIVE Item, PWSTR Name)
{
    return _ILGetFSType(Item) && _ILSimpleGetTextW(Item, Name, MAX_PATH);
}

HRESULT FsJoinPath(PCWSTR Directory, PCWSTR Name, PWSTR Path)
{
    *Path = UNICODE_NULL;
    if (!Directory)
        return E_FAIL;
    return PathCombineW(Path, Directory, Name) ? S_OK : FS_E_PATH_TOO_LONG;
}

/* An item starts with its 8.3 name when the file has one */
static BOOL ShortName(PCUIDLIST_RELATIVE Item, WCHAR (&Name)[MAX_PATH])
{
    const SIZE_T Offset = FIELD_OFFSET(SHITEMID, abID) + FIELD_OFFSET(PIDLDATA, u.file.szNames);
    PCSTR Names = _ILGetDataPointer(Item)->u.file.szNames;
    size_t Length;

    return SUCCEEDED(StringCchLengthA(Names, min(Item->mkid.cb - Offset, (SIZE_T)14), &Length)) && Length &&
           MultiByteToWideChar(CP_ACP, 0, Names, -1, Name, _countof(Name));
}

/* Windows uses the 8.3 name where the long one does not fit */
HRESULT FsItemPath(PCWSTR Directory, PCUIDLIST_RELATIVE Item, PWSTR Path)
{
    WCHAR Name[MAX_PATH];
    HRESULT hr;

    if (!FsItemName(Item, Name))
        return E_INVALIDARG;
    hr = FsJoinPath(Directory, Name, Path);
    if (hr == FS_E_PATH_TOO_LONG && ShortName(Item, Name))
        hr = FsJoinPath(Directory, Name, Path);
    return hr;
}

static HKEY OpenBelow(HKEY Parent, PCWSTR Name, PCWSTR SubKey)
{
    HKEY Class, Key;
    LSTATUS Status;

    if (!*Name || RegOpenKeyExW(Parent, Name, 0, KEY_READ, &Class))
        return NULL;
    Status = RegOpenKeyExW(Class, SubKey, 0, KEY_READ, &Key);
    RegCloseKey(Class);
    return Status ? NULL : Key;
}

/* Each part is opened by itself: a file name, a class and a perceived type can all be as long as a key name */
HKEY FsOpenTypeKey(PCWSTR Name, PCWSTR SubKey)
{
    PCWSTR Extension = PathFindExtensionW(Name);
    WCHAR Class[MAX_PATH];
    DWORD Size = sizeof(Class);
    HKEY Systems, Key;

    if (!*Extension)
        return NULL;
    Key = OpenBelow(HKEY_CLASSES_ROOT, Extension, SubKey);
    if (!Key && !RegGetValueW(HKEY_CLASSES_ROOT, Extension, NULL, RRF_RT_REG_SZ, NULL, Class, &Size))
        Key = OpenBelow(HKEY_CLASSES_ROOT, Class, SubKey);
    if (Key || RegOpenKeyExW(HKEY_CLASSES_ROOT, L"SystemFileAssociations", 0, KEY_READ, &Systems))
        return Key;

    Key = OpenBelow(Systems, Extension, SubKey);
    Size = sizeof(Class);
    if (!Key && !RegGetValueW(HKEY_CLASSES_ROOT, Extension, L"PerceivedType", RRF_RT_REG_SZ, NULL, Class, &Size))
        Key = OpenBelow(Systems, Class, SubKey);
    RegCloseKey(Systems);
    return Key;
}

/* S_FALSE for a type that names no class */
HRESULT FsTypeClass(PCWSTR Name, PCWSTR SubKey, CLSID *Class)
{
    WCHAR Text[CHARS_IN_GUID];
    DWORD Size = sizeof(Text);
    HKEY Key = FsOpenTypeKey(Name, SubKey);
    LSTATUS Status;

    if (!Key)
        return S_FALSE;
    Status = RegGetValueW(Key, NULL, NULL, RRF_RT_REG_SZ, NULL, Text, &Size);
    RegCloseKey(Key);
    if (Status)
        return S_FALSE;
    if (!RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Blocked",
                      Text, RRF_RT_REG_SZ, NULL, NULL, NULL))
    {
        return E_ACCESSDENIED;
    }
    return SUCCEEDED(CLSIDFromString(Text, Class)) ? S_OK : S_FALSE;
}

HRESULT FsItemClass(PCUIDLIST_RELATIVE Item, CLSID *Class)
{
    WCHAR Name[MAX_PATH];
    PCWSTR Extension;

    if (!FsItemName(Item, Name))
        return E_FAIL;
    if (!_ILIsFolder(Item) && FsTypeClass(Name, L"CLSID", Class) == S_OK)
        return S_OK;
    Extension = PathFindExtensionW(Name);
    /* TODO: a folder whose desktop.ini names a class */
    return Extension[0] == L'.' && Extension[1] == L'{' ? CLSIDFromString(Extension + 1, Class) : E_FAIL;
}

BOOL FsTypeIsFolder(PCWSTR Name, SFGAOF *Attributes)
{
    DWORD Size = sizeof(*Attributes);
    CLSID Class;
    HKEY Key;

    *Attributes = 0;
    if (FsTypeClass(Name, L"CLSID", &Class) != S_OK || FAILED(SHRegGetCLSIDKeyW(Class, L"ShellFolder", FALSE, FALSE, &Key)))
        return FALSE;
    if (RegGetValueW(Key, NULL, L"Attributes", RRF_RT_REG_DWORD, NULL, Attributes, &Size))
        *Attributes = 0;
    RegCloseKey(Key);
    return !*Attributes || (*Attributes & SFGAO_FOLDER);
}

BOOL FsClassHasKey(REFCLSID Class, PCWSTR SubKey)
{
    HKEY Key;

    if (FAILED(SHRegGetCLSIDKeyW(Class, SubKey, FALSE, FALSE, &Key)))
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

HRESULT FsDirectoryClass(PCWSTR Directory, PCWSTR Entry, CLSID *Class)
{
    WCHAR File[MAX_PATH], Text[CHARS_IN_GUID];
    HRESULT hr = FsJoinPath(Directory, L"desktop.ini", File);

    if (FAILED(hr))
        return hr;
    if (!GetPrivateProfileStringW(L".ShellClassInfo", Entry, L"", Text, _countof(Text), File))
        return E_FAIL;
    return CLSIDFromString(Text, Class);
}

BOOL SHELL_FS_HideExtension(LPCWSTR pwszPath)
{
    WCHAR Class[MAX_PATH];
    DWORD Size = sizeof(Class);
    PCWSTR Extension;

    /* TODO: a class with AlwaysShowExt shows its extension even when the others are hidden */
    if (!SHELL_GetSetting(SSF_SHOWEXTENSIONS, fShowExtensions))
        return TRUE;
    Extension = PathFindExtensionW(pwszPath);
    return *Extension && !RegGetValueW(HKEY_CLASSES_ROOT, Extension, NULL, RRF_RT_REG_SZ, NULL, Class, &Size) && *Class &&
           !RegGetValueW(HKEY_CLASSES_ROOT, Class, L"NeverShowExt", RRF_RT_ANY, NULL, NULL, NULL);
}

void SHELL_FS_ProcessDisplayFilename(LPWSTR szPath, DWORD dwFlags)
{
    /* TODO: SHGDN_FOREDITING without SHGDN_INFOLDER keeps the extension */
    if ((dwFlags & SHGDN_FORPARSING) ||
        (dwFlags != SHGDN_NORMAL && !(dwFlags & (SHGDN_INFOLDER | SHGDN_FORADDRESSBAR))))
    {
        return;
    }
    if (szPath[0] != L'.' && SHELL_FS_HideExtension(szPath))
        PathRemoveExtensionW(szPath);
}
