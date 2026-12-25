/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Per-interface DNS settings and ownership of returned strings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <objbase.h>
#include <strsafe.h>

static DWORD (WINAPI *pGet)(GUID, DNS_INTERFACE_SETTINGS *);
static DWORD (WINAPI *pSet)(GUID, const DNS_INTERFACE_SETTINGS *);
static VOID (WINAPI *pFree)(DNS_INTERFACE_SETTINGS *);

static void
CheckShared(const DNS_INTERFACE_SETTINGS *Settings)
{
    ok(Settings->Domain && !wcscmp(Settings->Domain, L"example.test"), "domain\n");
    ok(Settings->RegistrationEnabled == 0, "registration %lu\n", Settings->RegistrationEnabled);
    ok(Settings->RegisterAdapterName == 1, "register name %lu\n", Settings->RegisterAdapterName);
    ok(Settings->EnableLLMNR == 0, "LLMNR %lu\n", Settings->EnableLLMNR);
    ok(Settings->QueryAdapterName == 0, "query name %lu\n", Settings->QueryAdapterName);
}

static void
CheckFree(DNS_INTERFACE_SETTINGS *Settings)
{
    ULONG64 Flags = Settings->Flags;

    pFree(Settings);
    ok(!Settings->Domain && !Settings->NameServer && !Settings->SearchList && !Settings->ProfileNameServer,
       "free must clear all four pointers\n");
    ok(Settings->Version == DNS_INTERFACE_SETTINGS_VERSION1 && Settings->Flags == Flags,
       "free changed version or flags\n");
}

START_TEST(GetInterfaceDnsSettings)
{
    static WCHAR Servers[] = L"192.0.2.1, 192.0.2.2";
    static WCHAR Servers6[] = L"2001:db8::1,2001:db8::2";
    static WCHAR Profile[] = L"192.0.2.3";
    static WCHAR Suffixes[] = L"foo.test,bar.test";
    HMODULE Module = GetModuleHandleW(L"iphlpapi.dll");
    DNS_INTERFACE_SETTINGS Input = { 0 }, Result = { 0 }, Other = { 0 };
    GUID Id;
    WCHAR Guid[39], Path4[128], Path6[128];
    DWORD Error;

    pGet = (void *)GetProcAddress(Module, "GetInterfaceDnsSettings");
    pSet = (void *)GetProcAddress(Module, "SetInterfaceDnsSettings");
    pFree = (void *)GetProcAddress(Module, "FreeInterfaceDnsSettings");
    ok(pSet != NULL, "missing SetInterfaceDnsSettings\n");
    ok(pGet != NULL, "missing GetInterfaceDnsSettings\n");
    ok(pFree != NULL, "missing FreeInterfaceDnsSettings\n");
    if (!pSet || !pGet || !pFree)
        return;

    /* Use a new GUID, never an installed interface. */
    if (FAILED(CoCreateGuid(&Id)) || !StringFromGUID2(&Id, Guid, ARRAYSIZE(Guid)))
    {
        ok(0, "creating test GUID\n");
        return;
    }
    StringCchPrintfW(Path4, ARRAYSIZE(Path4), L"SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters\\Interfaces\\%s", Guid);
    StringCchPrintfW(Path6, ARRAYSIZE(Path6), L"SYSTEM\\CurrentControlSet\\Services\\Tcpip6\\Parameters\\Interfaces\\%s", Guid);
    ok(pSet(Id, &Input) == ERROR_INVALID_PARAMETER, "set version zero\n");
    ok(pGet(Id, &Result) == ERROR_INVALID_PARAMETER, "get version zero\n");

    Input.Version = Result.Version = Other.Version = DNS_INTERFACE_SETTINGS_VERSION1;
    Other.Flags = DNS_SETTING_IPV6;
    Error = pGet(Id, &Result);
    ok(Error == ERROR_FILE_NOT_FOUND, "absent IPv4 key %lu\n", Error);
    if (Error != ERROR_FILE_NOT_FOUND)
        return;
    Error = pGet(Id, &Other);
    ok(Error == ERROR_FILE_NOT_FOUND, "absent IPv6 key %lu\n", Error);
    if (Error != ERROR_FILE_NOT_FOUND)
        return;

    Input.Flags = DNS_SETTING_IPV6 | DNS_SETTING_NAMESERVER;
    Input.NameServer = Servers6;
    Error = pSet(Id, &Input);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Writing per-interface settings requires an administrator\n");
        return;
    }
    ok(!Error, "set IPv6 %lu\n", Error);
    if (Error)
        goto cleanup;

    Error = pGet(Id, &Result);
    ok(!Error, "read shared defaults %lu\n", Error);
    if (!Error)
    {
        ok(!Result.Domain && !Result.SearchList && !Result.NameServer && !Result.ProfileNameServer,
           "expected absent IPv4 values\n");
        ok(Result.RegistrationEnabled == 1 && Result.RegisterAdapterName == 0 &&
           Result.EnableLLMNR == 1 && Result.QueryAdapterName == 1, "unexpected defaults\n");
        CheckFree(&Result);
    }

    Input.Flags = DNS_SETTING_NAMESERVER | DNS_SETTING_PROFILE_NAMESERVER | DNS_SETTING_SEARCHLIST |
                  DNS_SETTING_DOMAIN | DNS_SETTING_REGISTRATION_ENABLED | DNS_SETTING_REGISTER_ADAPTER_NAME |
                  DNS_SETTINGS_ENABLE_LLMNR | DNS_SETTINGS_QUERY_ADAPTER_NAME;
    Input.Domain = L"example.test";
    Input.NameServer = Servers;
    Input.SearchList = Suffixes;
    Input.ProfileNameServer = Profile;
    Input.RegisterAdapterName = 1;
    Error = pSet(Id, &Input);
    ok(!Error, "set IPv4 %lu\n", Error);
    if (Error)
        goto cleanup;

    Input.Flags = DNS_SETTING_NAMESERVER | DNS_SETTING_DOMAIN;
    Input.NameServer = Servers6;
    Input.Domain = L"must-not-stick.test";
    ok(pSet(Id, &Input) == ERROR_INVALID_PARAMETER, "IPv6 address in IPv4 list\n");
    Input.Flags |= DNS_SETTING_IPV6;
    Input.NameServer = Servers;
    ok(pSet(Id, &Input) == ERROR_INVALID_PARAMETER, "IPv4 address in IPv6 list\n");
    Input.Flags = DNS_SETTING_PROFILE_NAMESERVER;
    Input.ProfileNameServer = L"bad";
    ok(pSet(Id, &Input) == ERROR_INVALID_PARAMETER, "malformed profile server\n");
    Input.Flags = DNS_SETTING_SEARCHLIST;
    Input.SearchList = NULL;
    ok(pSet(Id, &Input) == ERROR_INVALID_PARAMETER, "null search list\n");
    Input.Flags = DNS_SETTING_DOMAIN;
    Input.Domain = NULL;
    ok(pSet(Id, &Input) == ERROR_INVALID_PARAMETER, "null domain\n");

    Error = pGet(Id, &Other);
    ok(!Error, "get IPv6 %lu\n", Error);
    if (!Error)
    {
        CheckShared(&Other);
        ok(Other.Flags == DNS_SETTING_IPV6, "IPv6 flag lost\n");
        ok(Other.NameServer && !wcscmp(Other.NameServer, Servers6), "IPv6 servers\n");
        ok(!Other.SearchList && !Other.ProfileNameServer, "IPv4 values appeared under IPv6\n");
        CheckFree(&Other);
    }

    Error = pGet(Id, &Result);
    ok(!Error, "get IPv4 %lu\n", Error);
    if (Error)
        goto cleanup;
    CheckShared(&Result);
    ok(!Result.Flags, "unexpected flags\n");
    ok(Result.SearchList && !wcscmp(Result.SearchList, Suffixes), "search list\n");
    ok(Result.ProfileNameServer && !wcscmp(Result.ProfileNameServer, Profile), "profile\n");

    Input.Flags = DNS_SETTING_NAMESERVER;
    Input.NameServer = NULL;
    ok(!pSet(Id, &Input), "clear IPv4 servers\n");
    Other.Flags = 0;
    Error = pGet(Id, &Other);
    ok(!Error, "read cleared IPv4 servers %lu\n", Error);
    if (!Error)
    {
        ok(Other.NameServer && !*Other.NameServer, "empty value after clear\n");
        ok(Other.ProfileNameServer && !wcscmp(Other.ProfileNameServer, Profile), "profile lost\n");
        CheckFree(&Other);
    }
    ok(Result.NameServer && !wcscmp(Result.NameServer, Servers), "original IPv4 copy changed\n");
    CheckFree(&Result);

cleanup:
    Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path6);
    ok(!Error || Error == ERROR_FILE_NOT_FOUND, "delete IPv6 test key %lu\n", Error);
    Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path4);
    ok(!Error || Error == ERROR_FILE_NOT_FOUND, "delete IPv4 test key %lu\n", Error);
}
