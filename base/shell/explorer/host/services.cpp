/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starts and stops the shell service objects the machine registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define DELAY_LOAD_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\ShellServiceObjectDelayLoad"

static VOID
StartService(HDPA Services, REFCLSID Clsid)
{
    IOleCommandTarget *Service;
    HRESULT hr;

    hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IOleCommandTarget, &Service));
    if (FAILED(hr))
        return;
    hr = Service->Exec(&CGID_ShellServiceObject, OLECMDID_NEW, OLECMDEXECOPT_DODEFAULT, NULL, NULL);
    if (FAILED(hr))
    {
        Service->Release();
        return;
    }
    if (DPA_AppendPtr(Services, Service) == -1)
    {
        Service->Exec(&CGID_ShellServiceObject, OLECMDID_SAVE, OLECMDEXECOPT_DODEFAULT, NULL, NULL);
        Service->Release();
    }
}

HRESULT
InitShellServices(HDPA *Services)
{
    WCHAR Name[MAX_PATH], Data[64];
    DWORD Index, NameLength, Size, Type;
    LSTATUS Status;
    HDPA List;
    CLSID Clsid;
    HKEY Key;

    ASSERT(Services != NULL);
    *Services = NULL;
    List = DPA_Create(4);
    if (!List)
        return E_OUTOFMEMORY;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, DELAY_LOAD_KEY, 0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        for (Index = 0;; Index++)
        {
            NameLength = _countof(Name);
            Size = sizeof(Data) - sizeof(WCHAR);
            Status = RegEnumValueW(Key, Index, Name, &NameLength, NULL, &Type, (LPBYTE)Data, &Size);
            if (Status == ERROR_NO_MORE_ITEMS)
                break;
            if (Status != ERROR_SUCCESS || Type != REG_SZ)
                continue;
            ASSERT(Size <= sizeof(Data) - sizeof(WCHAR));
            Data[Size / sizeof(WCHAR)] = UNICODE_NULL;
            if (SUCCEEDED(CLSIDFromString(Data, &Clsid)))
                StartService(List, Clsid);
        }
        RegCloseKey(Key);
    }

    *Services = List;
    return S_OK;
}

HRESULT
ShutdownShellServices(HDPA Services)
{
    IOleCommandTarget *Service;
    INT Index;

    if (!Services)
        return S_FALSE;
    for (Index = DPA_GetPtrCount(Services) - 1; Index >= 0; Index--)
    {
        Service = (IOleCommandTarget *)DPA_FastGetPtr(Services, Index);
        ASSERT(Service != NULL);
        Service->Exec(&CGID_ShellServiceObject, OLECMDID_SAVE, OLECMDEXECOPT_DODEFAULT, NULL, NULL);
        Service->Release();
    }
    DPA_Destroy(Services);
    return S_OK;
}
