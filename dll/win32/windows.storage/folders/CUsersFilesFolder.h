/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     User's Files folder, the user profile folder in the shell namespace
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <libernt/shellfoldermethods.h>

#include "../resource.h"

class CUsersFilesFolder :
    public CComCoClass<CUsersFilesFolder, &CLSID_UsersFilesFolder>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellFolder2,
    public IPersistFolder2
{
private:
    CComHeapPtr<ITEMIDLIST> m_pidlRoot;
    CComPtr<IShellFolder2> m_pProfile;

    HRESULT EnsureProfile();

public:
    DECLARE_SHELL_FOLDER_METHODS()

    DECLARE_PROTECT_FINAL_CONSTRUCT()
    DECLARE_NOT_AGGREGATABLE(CUsersFilesFolder)
    DECLARE_REGISTRY_RESOURCEID(IDR_USERSFILES)

    BEGIN_COM_MAP(CUsersFilesFolder)
        SHELL_FOLDER_INTERFACES()
    END_COM_MAP()
};
