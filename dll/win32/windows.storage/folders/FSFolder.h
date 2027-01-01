/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the parts of the file system folder share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define FS_E_PATH_TOO_LONG HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE)
#define FS_CUSTOMIZED      (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_READONLY)

/* Name and Path are buffers of MAX_PATH characters */
BOOL FsItemName(PCUIDLIST_RELATIVE Item, PWSTR Name);
HRESULT FsJoinPath(PCWSTR Directory, PCWSTR Name, PWSTR Path);
HRESULT FsItemPath(PCWSTR Directory, PCUIDLIST_RELATIVE Item, PWSTR Path);

HKEY FsOpenTypeKey(PCWSTR Name, PCWSTR SubKey);
HRESULT FsTypeClass(PCWSTR Name, PCWSTR SubKey, CLSID *Class);
HRESULT FsItemClass(PCUIDLIST_RELATIVE Item, CLSID *Class);
BOOL FsTypeIsFolder(PCWSTR Name, SFGAOF *Attributes);
BOOL FsClassHasKey(REFCLSID Class, PCWSTR SubKey);
HRESULT FsDirectoryClass(PCWSTR Directory, PCWSTR Entry, CLSID *Class);

HRESULT FsCreateEnumerator(PCWSTR Directory, SHCONTF Flags, IEnumIDList **Enumerator);
HRESULT FsCreateIcon(IShellFolder *Folder, PCUITEMID_CHILD Item, REFIID Interface, void **Object);

EXTERN_C HRESULT CFSPropertyStoreFactory_CreateInstance(PCIDLIST_ABSOLUTE pidlFolder, IShellFolder2 *psf,
                                                        PCUITEMID_CHILD pidl, PCWSTR pszPath, REFIID riid, void **ppv);
