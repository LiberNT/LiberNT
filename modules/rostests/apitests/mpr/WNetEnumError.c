/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for listing connections when a network provider answers with an error
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <winnetwk.h>
#include <npapi.h>

#define PROVIDERS 2

typedef DWORD (WINAPI *OPENENUM)(DWORD, DWORD, DWORD, LPNETRESOURCEW, LPHANDLE);
typedef DWORD (WINAPI *ENUMRESOURCE)(HANDLE, LPDWORD, LPVOID, LPDWORD);
typedef DWORD (WINAPI *CLOSEENUM)(HANDLE);
typedef DWORD (WINAPI *CLEARCONNECTIONS)(HWND);

static DWORD OpenResult[PROVIDERS], EnumResult[PROVIDERS];
static ULONG_PTR Opened;
static ULONG Listed[PROVIDERS];

DWORD
WINAPI
NPGetCaps(DWORD Index)
{
    switch (Index)
    {
        case WNNC_SPEC_VERSION: return WNNC_SPEC_VERSION51;
        case WNNC_NET_TYPE: return 0x00fe0000;
        case WNNC_DRIVER_VERSION: return 1;
        case WNNC_START: return 1;
        case WNNC_ENUMERATION: return WNNC_ENUM_LOCAL | WNNC_ENUM_GLOBAL;
        default: return 0;
    }
}

DWORD
WINAPI
NPOpenEnum(DWORD Scope, DWORD Type, DWORD Usage, LPNETRESOURCEW Resource, LPHANDLE Enum)
{
    ULONG_PTR Provider = Opened++ % PROVIDERS;

    if (OpenResult[Provider] != WN_SUCCESS)
        return OpenResult[Provider];
    *Enum = (HANDLE)(Provider + 1);
    return WN_SUCCESS;
}

DWORD
WINAPI
NPEnumResource(HANDLE Enum, LPDWORD Count, LPVOID Buffer, LPDWORD Size)
{
    ULONG_PTR Provider = (ULONG_PTR)Enum - 1;
    NETRESOURCEW *Resource = Buffer;
    WCHAR *Strings = (WCHAR *)(Resource + 1);

    if (EnumResult[Provider] != WN_SUCCESS)
        return EnumResult[Provider];
    if (Listed[Provider]++)
    {
        *Count = 0;
        return WN_NO_MORE_ENTRIES;
    }
    ZeroMemory(Resource, sizeof(*Resource));
    Resource->dwScope = RESOURCE_CONNECTED;
    Resource->dwType = RESOURCETYPE_DISK;
    Resource->lpLocalName = wcscpy(Strings, L"Q:");
    Resource->lpRemoteName = wcscpy(Strings + 8, L"\\\\server\\share");
    Resource->lpProvider = wcscpy(Strings + 32, L"Test Network");
    *Count = 1;
    return WN_SUCCESS;
}

DWORD
WINAPI
NPCloseEnum(HANDLE Enum)
{
    return WN_SUCCESS;
}

static
BOOL
SetString(HKEY Root, PCWSTR Key, PCWSTR Name, PCWSTR Value)
{
    HKEY Handle;
    LSTATUS Status;

    if (RegCreateKeyExW(Root, Key, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Handle, NULL) != ERROR_SUCCESS)
        return FALSE;
    Status = RegSetValueExW(Handle, Name, 0, REG_SZ, (const BYTE *)Value, (wcslen(Value) + 1) * sizeof(WCHAR));
    RegCloseKey(Handle);
    return Status == ERROR_SUCCESS;
}

START_TEST(WNetEnumError)
{
    static const WCHAR TestKey[] = L"Software\\LiberNT_mpr_apitest";
    static const struct
    {
        DWORD Open[PROVIDERS], Enum[PROVIDERS], Count;
    } Cases[] =
    {
        { { WN_SUCCESS, WN_SUCCESS }, { WN_NO_MORE_ENTRIES, WN_NO_MORE_ENTRIES }, 0 },
        { { WN_SUCCESS, WN_SUCCESS }, { WN_NO_NETWORK, WN_NO_NETWORK }, 0 },
        { { WN_SUCCESS, WN_NOT_SUPPORTED }, { WN_NO_NETWORK, WN_SUCCESS }, 0 },
        { { WN_SUCCESS, WN_SUCCESS }, { WN_NO_MORE_ENTRIES, WN_NO_NETWORK }, 0 },
        { { WN_SUCCESS, WN_SUCCESS }, { WN_SUCCESS, WN_NO_NETWORK }, 1 },
        { { WN_SUCCESS, WN_SUCCESS }, { WN_NO_NETWORK, WN_SUCCESS }, 1 },
    };
    BYTE Buffer[0x1000];
    NETRESOURCEW *Resource = (NETRESOURCEW *)Buffer;
    WCHAR Path[MAX_PATH];
    OPENENUM OpenEnum;
    ENUMRESOURCE EnumResource;
    CLOSEENUM CloseEnum;
    CLEARCONNECTIONS ClearConnections;
    DWORD Result, Count, Size;
    HKEY Root;
    HMODULE Mpr;
    HANDLE Enum;
    ULONG i;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (RegCreateKeyExW(HKEY_CURRENT_USER, TestKey, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Root, NULL) != ERROR_SUCCESS)
    {
        skip("No registry key for the providers\n");
        return;
    }
    ok(SetString(Root, L"System\\CurrentControlSet\\Control\\NetworkProvider\\Order", L"ProviderOrder", L"MprTestA,MprTestB") &&
       SetString(Root, L"System\\CurrentControlSet\\Services\\MprTestA\\NetworkProvider", L"Name", L"Test Network A") &&
       SetString(Root, L"System\\CurrentControlSet\\Services\\MprTestA\\NetworkProvider", L"ProviderPath", Path) &&
       SetString(Root, L"System\\CurrentControlSet\\Services\\MprTestB\\NetworkProvider", L"Name", L"Test Network B") &&
       SetString(Root, L"System\\CurrentControlSet\\Services\\MprTestB\\NetworkProvider", L"ProviderPath", Path),
       "Could not register the providers\n");

    ok_int(RegOverridePredefKey(HKEY_LOCAL_MACHINE, Root), ERROR_SUCCESS);
    Mpr = LoadLibraryW(L"mpr.dll");
    ok(Mpr != NULL, "mpr.dll did not load, error %lu\n", GetLastError());
    OpenEnum = (OPENENUM)GetProcAddress(Mpr, "WNetOpenEnumW");
    EnumResource = (ENUMRESOURCE)GetProcAddress(Mpr, "WNetEnumResourceW");
    CloseEnum = (CLOSEENUM)GetProcAddress(Mpr, "WNetCloseEnum");
    ClearConnections = (CLEARCONNECTIONS)GetProcAddress(Mpr, "WNetClearConnections");
    ok(OpenEnum && EnumResource && CloseEnum, "mpr.dll has no enumeration\n");

    for (i = 0; i < ARRAYSIZE(Cases) && CloseEnum; i++)
    {
        winetest_push_context("case %lu", i);
        CopyMemory(OpenResult, Cases[i].Open, sizeof(OpenResult));
        CopyMemory(EnumResult, Cases[i].Enum, sizeof(EnumResult));
        ZeroMemory(Listed, sizeof(Listed));
        Opened = 0;

        Enum = NULL;
        Result = OpenEnum(RESOURCE_CONNECTED, RESOURCETYPE_ANY, 0, NULL, &Enum);
        ok(Result == WN_SUCCESS, "WNetOpenEnum returned %lu\n", Result);
        if (Result == WN_SUCCESS)
        {
            ZeroMemory(Buffer, sizeof(Buffer));
            Count = MAXDWORD;
            Size = sizeof(Buffer);
            Result = EnumResource(Enum, &Count, Buffer, &Size);
            ok(Opened == PROVIDERS, "%lu providers were opened\n", (ULONG)Opened);
            if (!Cases[i].Count)
            {
                ok(Result != WN_SUCCESS && Result != WN_MORE_DATA, "WNetEnumResource returned %lu with %lu entries\n", Result, Count);
            }
            else
            {
                ok(Result == WN_SUCCESS, "WNetEnumResource returned %lu\n", Result);
                ok(Count == Cases[i].Count, "WNetEnumResource listed %lu entries, expected %lu\n", Count, Cases[i].Count);
                ok(Resource->lpRemoteName && !wcscmp(Resource->lpRemoteName, L"\\\\server\\share"), "the entry has another remote name\n");
            }
            CloseEnum(Enum);
        }
        winetest_pop_context();
    }

    if (ClearConnections)
    {
        OpenResult[0] = WN_SUCCESS;
        OpenResult[1] = WN_NOT_SUPPORTED;
        EnumResult[0] = WN_NO_NETWORK;
        Opened = 0;
        Result = ClearConnections(NULL);
        ok(Opened == PROVIDERS, "%lu providers were opened\n", (ULONG)Opened);
        trace("WNetClearConnections returned %lu\n", Result);
    }

    if (Mpr)
        FreeLibrary(Mpr);
    RegOverridePredefKey(HKEY_LOCAL_MACHINE, NULL);
    RegDeleteTreeW(Root, NULL);
    RegCloseKey(Root);
    RegDeleteKeyW(HKEY_CURRENT_USER, TestKey);
}
