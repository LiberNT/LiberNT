/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the interface context of netsh
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <objbase.h>
#include <setupapi.h>
#include <devguid.h>
#include <stdio.h>
#include <string.h>

#define NCF_HIDDEN 0x8
#define HEADER "\r\nAdmin State    State          Type             Interface Name\r\n" \
               "-------------------------------------------------------------------------\r\n"
#define NOT_REGISTERED "An interface with this name is not registered with the router.\r\n\r\n"
#define SAME_TAG "Two or more arguments in the command have the same name.\r\n"
#define SYNTAX "The syntax supplied for this command is not valid. Check help for the correct syntax.\r\n"
#define LONGEST_SHOWN_NAME 255
#define DUMP "#========================\r\n# Interface configuration\r\n#========================\r\n" \
             "pushd interface \r\n\r\n\r\npopd\r\n# End of interface configuration\r\n"

DWORD RunNetsh(PCWSTR Arguments, PCSTR Input, PSTR Output, DWORD OutputSize);

typedef struct _ADAPTER
{
    WCHAR Guid[40];
    BOOL Hidden;
} ADAPTER, *PADAPTER;

static CHAR Output[32 * 1024];
static CHAR List[32 * 1024];
static CHAR Help[8 * 1024];
static CHAR Expected[16 * 1024];
static ADAPTER Adapters[32];

static ULONG
ReadAdapters(VOID)
{
    SP_DEVINFO_DATA Device;
    HDEVINFO DeviceSet;
    DWORD Index, Size, Type, Characteristics;
    ULONG Count = 0;
    HKEY Key;

    DeviceSet = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    ok(DeviceSet != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs failed: %lu\n", GetLastError());
    if (DeviceSet == INVALID_HANDLE_VALUE)
        return 0;
    for (Index = 0; Count < ARRAYSIZE(Adapters); Index++)
    {
        Device.cbSize = sizeof(Device);
        if (!SetupDiEnumDeviceInfo(DeviceSet, Index, &Device))
            break;
        Key = SetupDiOpenDevRegKey(DeviceSet, &Device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        if (Key == INVALID_HANDLE_VALUE)
            continue;
        Size = sizeof(Characteristics);
        if (RegQueryValueExW(Key, L"Characteristics", NULL, &Type, (PBYTE)&Characteristics, &Size) || Type != REG_DWORD)
            Characteristics = 0;
        Size = sizeof(Adapters[Count].Guid) - sizeof(WCHAR);
        if (!RegQueryValueExW(Key, L"NetCfgInstanceId", NULL, &Type, (PBYTE)Adapters[Count].Guid, &Size) && Type == REG_SZ)
        {
            Adapters[Count].Guid[Size / sizeof(WCHAR)] = 0;
            Adapters[Count].Hidden = (Characteristics & NCF_HIDDEN) != 0;
            Count++;
        }
        RegCloseKey(Key);
    }
    SetupDiDestroyDeviceInfoList(DeviceSet);
    return Count;
}

static PADAPTER
FindAdapter(PMIB_IF_ROW2 Row, ULONG Count)
{
    WCHAR Guid[40];
    ULONG Index;

    StringFromGUID2(&Row->InterfaceGuid, Guid, ARRAYSIZE(Guid));
    for (Index = 0; Index < Count; Index++)
    {
        if (!_wcsicmp(Adapters[Index].Guid, Guid))
            return &Adapters[Index];
    }
    return NULL;
}

static PCSTR
AdminState(PMIB_IF_ROW2 Row)
{
    return Row->AdminStatus == NET_IF_ADMIN_STATUS_UP ? "Enabled" : "Disabled";
}

static PCSTR
ConnectState(PMIB_IF_ROW2 Row)
{
    return Row->MediaConnectState == MediaConnectStateConnected ? "Connected" : "Disconnected";
}

static VOID
TestNamed(PCWSTR Arguments, PMIB_IF_ROW2 Row)
{
    CHAR Details[512];
    DWORD Result;

    _snprintf(Details, sizeof(Details),
              "\r\n%ls                                      \r\n"
              "   Type:                 Dedicated             \r\n"
              "   Administrative state: %s             \r\n"
              "   Connect state:        %s             \r\n\r\n",
              Row->Alias, AdminState(Row), ConnectState(Row));
    Details[sizeof(Details) - 1] = 0;
    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 0, "netsh %ls returned %lu\n", Arguments, Result);
    ok(!strcmp(Output, Details), "netsh %ls printed '%s', expected '%s'\n", Arguments, Output, Details);
}

static VOID
TestNotRegistered(PCWSTR Name)
{
    WCHAR Arguments[300];
    DWORD Result;

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"interface show interface name=\"%ls\"", Name);
    Arguments[ARRAYSIZE(Arguments) - 1] = 0;
    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 1, "netsh %ls returned %lu\n", Arguments, Result);
    ok(!strcmp(Output, NOT_REGISTERED), "netsh %ls printed '%s'\n", Arguments, Output);
}

static VOID
TestSyntaxError(PCWSTR Arguments, PCSTR Message)
{
    DWORD Result;

    _snprintf(Expected, sizeof(Expected), "%s" SYNTAX "%s", Message, Help);
    Expected[sizeof(Expected) - 1] = 0;
    Result = RunNetsh(Arguments, "", Output, sizeof(Output));
    ok(Result == 0, "netsh %ls returned %lu\n", Arguments, Result);
    ok(!strcmp(Output, Expected), "netsh %ls printed '%s', expected '%s'\n", Arguments, Output, Expected);
}

static VOID
TestNotListed(PCSTR Listing, PCWSTR Name)
{
    CHAR Line[400];

    _snprintf(Line, sizeof(Line), " %ls\r\n", Name);
    Line[sizeof(Line) - 1] = 0;
    ok(!strstr(Listing, Line), "netsh interface show interface lists '%ls'\n", Name);
    TestNotRegistered(Name);
}

static VOID
TestDump(VOID)
{
    static CHAR Dump[1024 * 1024];
    PCSTR Block;
    DWORD Result;

    Result = RunNetsh(L"dump", "", Dump, sizeof(Dump));
    ok(Result == 0, "netsh dump returned %lu\n", Result);
    Block = strstr(Dump, "# Interface configuration");
    ok(Block != NULL, "netsh dump has no interface configuration: '%.300s'\n", Dump);
    ok(strstr(Dump, DUMP) != NULL, "netsh dump prints the interface configuration as '%.200s'\n",
       Block && Block - Dump > 30 ? Block - 30 : Dump);
}

START_TEST(interface)
{
    PMIB_IF_TABLE2 Table = NULL;
    PMIB_IF_ROW2 Shown = NULL;
    ULONG Count, Index, Rows = 0, Hidden = 0, Long = 0;
    WCHAR Arguments[300];
    size_t Used;
    DWORD Result;

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The output check needs an English user interface\n");
        return;
    }

    Count = ReadAdapters();
    ok(Count > 0, "No network adapter found\n");
    Result = GetIfTable2(&Table);
    ok(Result == NO_ERROR, "GetIfTable2 returned %lu\n", Result);
    if (Result != NO_ERROR)
        return;

    Result = RunNetsh(L"interface show interface", "", List, sizeof(List));
    ok(Result == 0, "netsh interface show interface returned %lu\n", Result);
    ok(!strncmp(List, HEADER, strlen(HEADER)), "netsh interface show interface printed '%s'\n", List);
    Used = strlen(HEADER) + strlen("\r\n");
    for (Index = 0; Index < Table->NumEntries; Index++)
    {
        PMIB_IF_ROW2 Row = &Table->Table[Index];
        PADAPTER Adapter = FindAdapter(Row, Count);
        CHAR Line[400];

        if (Row->Type == IF_TYPE_SOFTWARE_LOOPBACK || (Adapter && Adapter->Hidden))
        {
            TestNotListed(List, Row->Alias);
            Hidden++;
            continue;
        }
        if (!Adapter)
            continue;
        if (wcslen(Row->Alias) > LONGEST_SHOWN_NAME)
        {
            TestNotListed(List, Row->Alias);
            Long++;
            continue;
        }
        _snprintf(Line, sizeof(Line), "%-14s %-14s %-16s %ls\r\n", AdminState(Row), ConnectState(Row), "Dedicated",
                  Row->Alias);
        Line[sizeof(Line) - 1] = 0;
        ok(strstr(List, Line) != NULL, "netsh interface show interface does not list '%s'\n", Line);
        Used += strlen(Line);
        if (!Shown)
            Shown = Row;
        Rows++;
    }
    ok(Rows + Long > 0, "No visible network adapter in the interface table\n");
    ok(Hidden > 0, "No loopback or hidden interface in the interface table\n");
    ok(strlen(List) == Used, "netsh interface show interface printed %Iu bytes instead of %Iu: '%s'\n", strlen(List),
       Used, List);
    ok(strlen(List) >= 4 && !strcmp(List + strlen(List) - 4, "\r\n\r\n"), "The list does not end with a blank line: '%s'\n",
       List);

    if (Shown)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"interface show interface name=\"%ls\"", Shown->Alias);
        Arguments[ARRAYSIZE(Arguments) - 1] = 0;
        TestNamed(Arguments, Shown);
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"interface show interface \"%ls\"", Shown->Alias);
        Arguments[ARRAYSIZE(Arguments) - 1] = 0;
        TestNamed(Arguments, Shown);
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"interface show interface NAME=\"%ls\"", Shown->Alias);
        Arguments[ARRAYSIZE(Arguments) - 1] = 0;
        _wcslwr(Arguments + wcslen(L"interface show interface NAME="));
        TestNamed(Arguments, Shown);
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"interface show interface n=\"%ls\"", Shown->Alias);
        Arguments[ARRAYSIZE(Arguments) - 1] = 0;
        TestNamed(Arguments, Shown);
    }
    TestNotRegistered(L"lntnosuch");

    Result = RunNetsh(L"interface show interface ?", "", Help, sizeof(Help));
    ok(Result == 0, "netsh interface show interface ? returned %lu\n", Result);
    ok(!strncmp(Help, "\r\nUsage: show interface [[name=]", 32), "netsh interface show interface ? printed '%s'\n", Help);
    TestSyntaxError(L"interface show interface lntnosuch extra", "");
    TestSyntaxError(L"interface show interface bogus=x", "'bogus' is not a valid argument for this command.\r\n");
    Result = RunNetsh(L"interface show interface name=a name=b", "", Output, sizeof(Output));
    ok(Result == 1, "netsh interface show interface name=a name=b returned %lu\n", Result);
    ok(!strcmp(Output, SAME_TAG SAME_TAG "\r\n"), "netsh interface show interface name=a name=b printed '%s'\n", Output);

    TestDump();

    FreeMibTable(Table);
}
