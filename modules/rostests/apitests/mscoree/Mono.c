/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that mscoree.dll starts Wine Mono when the .NET Framework is not installed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <initguid.h>
#include <mscoree.h>
#include <metahost.h>
#include <strsafe.h>

typedef HRESULT (WINAPI *PFN_CLRCreateInstance)(REFCLSID, REFIID, void **);
typedef HRESULT (WINAPI *PFN_LoadLibraryShim)(LPCWSTR, LPCWSTR, void *, HMODULE *);

static BOOL IsWindowsFile(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path));
    StringCchCatW(Path, RTL_NUMBER_OF(Path), Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

START_TEST(Mono)
{
    PFN_CLRCreateInstance pCLRCreateInstance;
    PFN_LoadLibraryShim pLoadLibraryShim;
    ICLRMetaHost *MetaHost = NULL;
    ICLRRuntimeInfo *Info = NULL;
    ICLRRuntimeHost *Host = NULL;
    HMODULE Mscoree, Fusion = NULL;
    HRESULT hr;

    if (IsWindowsFile(L"\\Microsoft.NET\\Framework\\v4.0.30319\\clr.dll") ||
        !IsWindowsFile(L"\\mono\\mono-2.0\\lib\\mono\\4.5\\mscorlib.dll"))
    {
        skip("Wine Mono is not the .NET runtime of this system\n");
        return;
    }

    Mscoree = LoadLibraryW(L"mscoree.dll");
    ok(Mscoree != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (!Mscoree)
        return;
    pCLRCreateInstance = (PFN_CLRCreateInstance)GetProcAddress(Mscoree, "CLRCreateInstance");
    pLoadLibraryShim = (PFN_LoadLibraryShim)GetProcAddress(Mscoree, "LoadLibraryShim");

    hr = pLoadLibraryShim(L"fusion.dll", L"v4.0.30319", NULL, &Fusion);
    ok_hr(hr, S_OK);
    ok(Fusion != NULL && GetProcAddress(Fusion, "CreateAssemblyCache") != NULL, "There is no assembly cache\n");

    hr = pCLRCreateInstance(&CLSID_CLRMetaHost, &IID_ICLRMetaHost, (void **)&MetaHost);
    ok_hr(hr, S_OK);
    if (!MetaHost)
        return;
    hr = ICLRMetaHost_GetRuntime(MetaHost, L"v4.0.30319", &IID_ICLRRuntimeInfo, (void **)&Info);
    ok_hr(hr, S_OK);
    if (Info)
    {
        hr = ICLRRuntimeInfo_GetInterface(Info, &CLSID_CLRRuntimeHost, &IID_ICLRRuntimeHost, (void **)&Host);
        ok_hr(hr, S_OK);
        if (Host)
        {
            hr = ICLRRuntimeHost_Start(Host);
            ok_hr(hr, S_OK);
            ICLRRuntimeHost_Release(Host);
        }
        ICLRRuntimeInfo_Release(Info);
    }
    ICLRMetaHost_Release(MetaHost);
}
