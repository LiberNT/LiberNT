/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that mscoree.dll hosts the installed .NET Framework 4 runtime
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <initguid.h>
#include <mscoree.h>
#include <metahost.h>
#include <strsafe.h>

typedef HRESULT (WINAPI *PFN_CLRCreateInstance)(REFCLSID, REFIID, void **);
typedef HRESULT (WINAPI *PFN_LoadLibraryShim)(LPCWSTR, LPCWSTR, void *, HMODULE *);

static BOOL GetFrameworkDirectory(WCHAR *Path, DWORD Count)
{
    DWORD Size = Count * sizeof(WCHAR);
    LONG Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\.NETFramework", L"InstallRoot",
                         RRF_RT_REG_SZ, NULL, Path, &Size);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    return SUCCEEDED(StringCchCatW(Path, Count, L"v4.0.30319\\"));
}

START_TEST(Runtime)
{
    PFN_CLRCreateInstance pCLRCreateInstance;
    PFN_LoadLibraryShim pLoadLibraryShim;
    WCHAR Expected[MAX_PATH], Directory[MAX_PATH], Version[64], Loaded[MAX_PATH];
    ICLRMetaHost *MetaHost;
    ICLRRuntimeInfo *Info;
    ICLRRuntimeHost *Host;
    IEnumUnknown *Runtimes;
    IUnknown *Item;
    HMODULE Mscoree, Fusion;
    DWORD Length;
    ULONG Fetched;
    BOOL Found;
    HRESULT hr;

    if (!GetFrameworkDirectory(Expected, RTL_NUMBER_OF(Expected)) ||
        GetFileAttributesW(Expected) == INVALID_FILE_ATTRIBUTES)
    {
        skip("The .NET Framework 4 is not installed\n");
        return;
    }
    StringCchCatW(Expected, RTL_NUMBER_OF(Expected), L"clr.dll");
    if (GetFileAttributesW(Expected) == INVALID_FILE_ATTRIBUTES)
    {
        skip("The .NET Framework 4 is not installed\n");
        return;
    }
    GetFrameworkDirectory(Expected, RTL_NUMBER_OF(Expected));

    Mscoree = LoadLibraryW(L"mscoree.dll");
    ok(Mscoree != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (!Mscoree)
        return;

    pCLRCreateInstance = (PFN_CLRCreateInstance)GetProcAddress(Mscoree, "CLRCreateInstance");
    pLoadLibraryShim = (PFN_LoadLibraryShim)GetProcAddress(Mscoree, "LoadLibraryShim");
    ok(pCLRCreateInstance != NULL, "CLRCreateInstance is not exported\n");
    ok(pLoadLibraryShim != NULL, "LoadLibraryShim is not exported\n");
    if (!pCLRCreateInstance || !pLoadLibraryShim)
        return;

    Fusion = NULL;
    hr = pLoadLibraryShim(L"fusion.dll", L"v4.0.30319", NULL, &Fusion);
    ok_hr(hr, S_OK);
    ok(Fusion != NULL, "LoadLibraryShim returned no module\n");
    if (Fusion)
    {
        GetModuleFileNameW(Fusion, Loaded, RTL_NUMBER_OF(Loaded));
        StringCchCopyW(Directory, RTL_NUMBER_OF(Directory), Expected);
        StringCchCatW(Directory, RTL_NUMBER_OF(Directory), L"fusion.dll");
        ok(_wcsicmp(Loaded, Directory) == 0, "fusion.dll was loaded from %ls, expected %ls\n", Loaded, Directory);
    }

    MetaHost = NULL;
    hr = pCLRCreateInstance(&CLSID_CLRMetaHost, &IID_ICLRMetaHost, (void **)&MetaHost);
    ok_hr(hr, S_OK);
    if (!MetaHost)
        return;

    Found = FALSE;
    hr = ICLRMetaHost_EnumerateInstalledRuntimes(MetaHost, &Runtimes);
    ok_hr(hr, S_OK);
    while (SUCCEEDED(hr) && IEnumUnknown_Next(Runtimes, 1, &Item, &Fetched) == S_OK)
    {
        hr = IUnknown_QueryInterface(Item, &IID_ICLRRuntimeInfo, (void **)&Info);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            Length = RTL_NUMBER_OF(Version);
            if (ICLRRuntimeInfo_GetVersionString(Info, Version, &Length) == S_OK && wcscmp(Version, L"v4.0.30319") == 0)
                Found = TRUE;
            ICLRRuntimeInfo_Release(Info);
        }
        IUnknown_Release(Item);
    }
    if (Runtimes)
        IEnumUnknown_Release(Runtimes);
    ok(Found, "v4.0.30319 is not among the installed runtimes\n");

    Info = NULL;
    hr = ICLRMetaHost_GetRuntime(MetaHost, L"v4.0.30319", &IID_ICLRRuntimeInfo, (void **)&Info);
    ok_hr(hr, S_OK);
    if (Info)
    {
        Host = NULL;
        hr = ICLRRuntimeInfo_GetInterface(Info, &CLSID_CLRRuntimeHost, &IID_ICLRRuntimeHost, (void **)&Host);
        ok_hr(hr, S_OK);
        if (Host)
        {
            hr = ICLRRuntimeHost_Start(Host);
            ok_hr(hr, S_OK);
            ok(GetModuleHandleW(L"clr.dll") != NULL, "clr.dll is not loaded after Start\n");
            ICLRRuntimeHost_Release(Host);
        }
        ICLRRuntimeInfo_Release(Info);
    }

    ICLRMetaHost_Release(MetaHost);
}
