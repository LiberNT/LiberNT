/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the interfaces listing of the ipv4 context of netsh
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <netcon.h>
#include <winreg.h>
#include <stdio.h>
#include <string.h>

DWORD RunNetsh(PCWSTR Arguments, PCSTR Input, PSTR Output, DWORD OutputSize);

static CHAR Output[32 * 1024];
static CHAR AliasUtf8[(IF_MAX_STRING_SIZE + 1) * 3];
static CHAR ExpectedLine[sizeof(AliasUtf8) + 64];

static
ULONG
CountLines(
    _In_ PCSTR Text)
{
    ULONG Lines = 0;

    for (Text = strstr(Text, "\r\n"); Text; Text = strstr(Text + 2, "\r\n"))
        Lines++;
    return Lines;
}

static
VOID
TestInterfaces(
    _In_ PCWSTR Arguments,
    _In_ ADDRESS_FAMILY Family,
    _In_ NET_IFINDEX Wanted)
{
    PMIB_IPINTERFACE_TABLE Table = NULL;
    MIB_IF_ROW2 If;
    ULONG Index, Listed = 0;
    DWORD Result;
    int Length;

    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 0, "netsh %ls returned %lu: '%s'\n", Arguments, Result, Output);
    if (Result != 0)
        return;

    Result = GetIpInterfaceTable(Family, &Table);
    ok(Result == NO_ERROR, "GetIpInterfaceTable returned %lu\n", Result);
    if (Result != NO_ERROR)
        return;

    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        PMIB_IPINTERFACE_ROW Row = &Table->Table[Index];

        if (Wanted && Row->InterfaceIndex != Wanted)
            continue;
        ZeroMemory(&If, sizeof(If));
        If.InterfaceIndex = Row->InterfaceIndex;
        if (GetIfEntry2(&If) != NO_ERROR)
            continue;
        Length = WideCharToMultiByte(CP_UTF8, 0, If.Alias, -1, AliasUtf8, sizeof(AliasUtf8), NULL, NULL);
        ok(Length > 0, "Converting the alias of interface %lu failed, error %lu\n", Row->InterfaceIndex, GetLastError());
        if (Length <= 0)
            continue;
        Length = _snprintf(ExpectedLine, sizeof(ExpectedLine), "%3lu  %10lu  %10lu  %-12s  %s\r\n", Row->InterfaceIndex,
                           Row->Metric, Row->NlMtu, Row->Connected ? "connected" : "disconnected", AliasUtf8);
        ok(Length > 0 && Length < (int)sizeof(ExpectedLine), "The line of interface %lu does not fit\n",
           Row->InterfaceIndex);
        if (Length <= 0 || Length >= (int)sizeof(ExpectedLine))
            continue;
        ok(strstr(Output, ExpectedLine) != NULL, "netsh %ls does not list '%s': '%s'\n", Arguments, ExpectedLine,
           Output);
        Listed++;
    }
    ok(Listed > 0, "No interface to compare for netsh %ls\n", Arguments);
    ok(CountLines(Output) == Listed + 4, "netsh %ls printed %lu lines for %lu interfaces: '%s'\n", Arguments,
       CountLines(Output), Listed, Output);
    FreeMibTable(Table);
}

static
VOID
TestError(
    _In_ PCWSTR Arguments,
    _In_ DWORD Error)
{
    WCHAR Text[256];
    CHAR Message[ARRAYSIZE(Text) * 3];
    DWORD Result;

    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 1, "netsh %ls returned %lu: '%s'\n", Arguments, Result, Output);
    Result = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Text,
                            ARRAYSIZE(Text), NULL);
    ok(Result != 0, "No message for error %lu\n", Error);
    if (Result == 0)
        return;
    WideCharToMultiByte(CP_UTF8, 0, Text, -1, Message, sizeof(Message), NULL, NULL);
    ok(strstr(Output, Message) != NULL, "netsh %ls printed '%s', not '%s'\n", Arguments, Output, Message);
}

static
VOID
TestUsage(
    _In_ PCWSTR Arguments)
{
    DWORD Result;

    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 0, "netsh %ls returned %lu: '%s'\n", Arguments, Result, Output);
    ok(strstr(Output, "show interfaces") != NULL, "netsh %ls printed no usage: '%s'\n", Arguments, Output);
    ok(strstr(Output, "---  ----------") == NULL, "netsh %ls listed interfaces: '%s'\n", Arguments, Output);
}

static
VOID
TestArguments(
    _In_ PCWSTR Context,
    _In_ ADDRESS_FAMILY Family)
{
    static const struct
    {
        PCWSTR Arguments;
        BOOL Loopback;
    } Lists[] =
    {
        { L"level=normal", FALSE },
        { L"LEV=NORM", FALSE },
        { L"store=active", FALSE },
        { L"%lu 0 normal active", TRUE },
        { L"interface=%lu level=normal", TRUE },
        { L"int=%lu st=act lev=norm", TRUE },
        { L"\"loopback pseudo-interface %lu\" level=normal", TRUE },
        { L"interface=loopback level=normal", TRUE },
    };
    static const struct
    {
        PCWSTR Arguments;
        DWORD Error;
    } Errors[] =
    {
        { L"nosuchinterface level=normal", ERROR_INVALID_NAME },
        { L"nosuchinterface", ERROR_INVALID_NAME },
        { L"interface=4294967294 level=normal", ERROR_INVALID_NAME },
        { L"\"\" level=normal", ERROR_NOT_FOUND },
        { L"level=bogus", ERROR_INVALID_PARAMETER },
        { L"store=bogus", ERROR_INVALID_PARAMETER },
        { L"rr=bogus", ERROR_INVALID_PARAMETER },
        { L"1 normal", ERROR_INVALID_PARAMETER },
    };
    WCHAR Command[128], Arguments[96];
    PMIB_IPINTERFACE_TABLE Table;
    NET_IFINDEX Loopback = 0;
    MIB_IF_ROW2 If;
    ULONG Index;
    DWORD Result;

    Result = GetIpInterfaceTable(Family, &Table);
    ok(Result == NO_ERROR, "GetIpInterfaceTable returned %lu\n", Result);
    if (Result != NO_ERROR)
        return;
    for (Index = 0; Index < Table->NumEntries && !Loopback; Index++)
    {
        ZeroMemory(&If, sizeof(If));
        If.InterfaceIndex = Table->Table[Index].InterfaceIndex;
        if (GetIfEntry2(&If) == NO_ERROR && If.Type == IF_TYPE_SOFTWARE_LOOPBACK)
            Loopback = If.InterfaceIndex;
    }
    FreeMibTable(Table);
    ok(Loopback != 0, "No loopback interface for netsh %ls\n", Context);
    if (!Loopback)
        return;

    for (Index = 0; Index < ARRAYSIZE(Lists); Index++)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), Lists[Index].Arguments, Loopback);
        _snwprintf(Command, ARRAYSIZE(Command), L"interface %ls show interfaces %ls", Context, Arguments);
        TestInterfaces(Command, Family, Lists[Index].Loopback ? Loopback : 0);
    }
    for (Index = 0; Index < ARRAYSIZE(Errors); Index++)
    {
        _snwprintf(Command, ARRAYSIZE(Command), L"interface %ls show interfaces %ls", Context,
                   Errors[Index].Arguments);
        TestError(Command, Errors[Index].Error);
    }
    _snwprintf(Command, ARRAYSIZE(Command), L"interface %ls show interfaces bogus=1", Context);
    TestUsage(Command);
    _snwprintf(Command, ARRAYSIZE(Command), L"interface %ls show interfaces 1 0 normal active extra", Context);
    TestUsage(Command);
    _snwprintf(Command, ARRAYSIZE(Command), L"interface %ls show interfaces level=normal level=normal", Context);
    Result = RunNetsh(Command, "", Output, sizeof(Output));
    ok(Result == 1, "netsh %ls returned %lu: '%s'\n", Command, Result, Output);
}

static
HRESULT
RenameInRegistry(
    _In_ const GUID *Guid,
    _In_ PCWSTR Name)
{
    WCHAR Path[160], Text[40];
    LSTATUS Status;

    StringFromGUID2(Guid, Text, ARRAYSIZE(Text));
    _snwprintf(Path, ARRAYSIZE(Path),
               L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\%ls\\Connection",
               Text);
    Status = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Path, L"Name", REG_SZ, Name, (wcslen(Name) + 1) * sizeof(WCHAR));
    return HRESULT_FROM_WIN32(Status);
}

static
HRESULT
RenameConnection(
    _In_ const GUID *Guid,
    _In_ PCWSTR Name)
{
    INetConnectionManager *Manager;
    IEnumNetConnection *Enum;
    INetConnection *Connection;
    NETCON_PROPERTIES *Properties;
    HRESULT hr, Renamed = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    ULONG Fetched;

    hr = CoCreateInstance(&CLSID_ConnectionManager, NULL, CLSCTX_ALL, &IID_INetConnectionManager, (PVOID *)&Manager);
    /* TODO: Remove when LiberNT has the connection manager as a COM class */
    if (hr == REGDB_E_CLASSNOTREG)
        return RenameInRegistry(Guid, Name);
    if (FAILED(hr))
        return hr;
    hr = INetConnectionManager_EnumConnections(Manager, NCME_DEFAULT, &Enum);
    INetConnectionManager_Release(Manager);
    if (FAILED(hr))
        return hr;
    while (IEnumNetConnection_Next(Enum, 1, &Connection, &Fetched) == S_OK)
    {
        if (INetConnection_GetProperties(Connection, &Properties) == S_OK)
        {
            if (IsEqualGUID(&Properties->guidId, Guid))
                Renamed = INetConnection_Rename(Connection, Name);
            CoTaskMemFree(Properties->pszwName);
            CoTaskMemFree(Properties->pszwDeviceName);
            CoTaskMemFree(Properties);
        }
        INetConnection_Release(Connection);
    }
    IEnumNetConnection_Release(Enum);
    return Renamed;
}

static
VOID
TestLongAlias(VOID)
{
    WCHAR Alias[121], Command[192];
    MIB_IF_ROW2 If = {0}, Renamed = {0};
    ULONG Index;
    DWORD Result;
    HRESULT hr;

    Result = GetBestInterface(inet_addr("198.51.100.1"), &If.InterfaceIndex);
    if (Result != NO_ERROR || GetIfEntry2(&If) != NO_ERROR)
    {
        skip("No interface to rename, error %lu\n", Result);
        return;
    }

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL,
                              EOAC_NONE, NULL);
    ok(hr == S_OK, "CoInitializeSecurity returned 0x%lx\n", hr);

    for (Index = 0; Index < ARRAYSIZE(Alias) - 1; Index++)
        Alias[Index] = 0x3042 + Index % 2 * 2;
    Alias[Index] = UNICODE_NULL;

    hr = RenameConnection(&If.InterfaceGuid, Alias);
    ok(hr == S_OK, "Renaming the connection returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        Renamed.InterfaceIndex = If.InterfaceIndex;
        Result = GetIfEntry2(&Renamed);
        ok(Result == NO_ERROR && !wcscmp(Renamed.Alias, Alias), "The alias is '%ls', error %lu\n", Renamed.Alias,
           Result);
        TestInterfaces(L"interface ipv4 show interfaces", AF_INET, 0);
        _snwprintf(Command, ARRAYSIZE(Command), L"interface ipv4 show interfaces \"%ls\" level=normal", Alias);
        TestInterfaces(Command, AF_INET, If.InterfaceIndex);

        hr = RenameConnection(&If.InterfaceGuid, If.Alias);
        ok(hr == S_OK, "Restoring the name of the connection returned 0x%lx\n", hr);
    }
    CoUninitialize();
}

START_TEST(ipv4)
{
    TestInterfaces(L"interface ipv4 show interfaces", AF_INET, 0);
    TestInterfaces(L"interface ip show interfaces", AF_INET, 0);
    TestInterfaces(L"interface ipv4 show interface", AF_INET, 0);
    TestArguments(L"ipv4", AF_INET);
    TestArguments(L"ipv6", AF_INET6);
    TestLongAlias();
}
