/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the options and the reports of the getmac command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <winreg.h>
#include <initguid.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HINT "Type \"GETMAC /?\" for usage.\r\n"
#define TABLE_TITLES "Physical Address    Transport Name                                            \r\n"
#define TABLE_RULES "=================== ==========================================================\r\n"
#define LONG_TITLES "Connection Name Network Adapter " TABLE_TITLES
#define LONG_RULES "=============== =============== " TABLE_RULES
#define CSV_TITLES "\"Physical Address\",\"Transport Name\"\r\n"
#define LONG_CSV_TITLES "\"Connection Name\",\"Network Adapter\"," CSV_TITLES

#define NET_CLASS "SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E972-E325-11CE-BFC1-08002BE10318}"

static CHAR Output[64 * 1024];
static CHAR Errors[16 * 1024];

static HANDLE
CreateCapture(VOID)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    WCHAR Temp[MAX_PATH], Path[MAX_PATH];

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetTempFileNameW(Temp, L"mac", 0, Path))
        return INVALID_HANDLE_VALUE;
    return CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &Security, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
}

static VOID
ReadCapture(HANDLE File, PSTR Text, DWORD Size)
{
    DWORD Length = 0;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    if (!ReadFile(File, Text, Size - 1, &Length, NULL))
        Length = 0;
    Text[Length] = 0;
    CloseHandle(File);
}

static DWORD
RunGetMac(PCWSTR Arguments)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR System[MAX_PATH], Command[MAX_PATH + 128];
    DWORD Result = MAXDWORD;

    Output[0] = Errors[0] = 0;
    GetSystemDirectoryW(System, ARRAYSIZE(System));
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\getmac.exe\" %ls", System, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = CreateCapture();
    Startup.hStdError = CreateCapture();
    if (CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Result);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    ReadCapture(Startup.hStdOutput, Output, sizeof(Output));
    ReadCapture(Startup.hStdError, Errors, sizeof(Errors));
    return Result;
}

static BOOL
IsEnglish(VOID)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
}

START_TEST(syntax)
{
    static const struct
    {
        PCWSTR Arguments;
        PCSTR Errors;
    } Tests[] =
    {
        { L"/X", "ERROR: Invalid argument/option - '/X'.\r\n" HINT },
        { L"/F CSV", "ERROR: Invalid argument/option - '/F'.\r\n" HINT },
        { L"foo", "ERROR: Invalid argument/option - 'foo'.\r\n" HINT },
        { L"/FO XML", "ERROR: Invalid syntax. 'XML' value is not allowed for '/FO' option.\r\n" HINT },
        { L"/FO", "ERROR: Invalid syntax. Value expected for '/FO'.\r\n" HINT },
        { L"/S", "ERROR: Invalid syntax. Value expected for '/S'.\r\n" HINT },
        { L"/fo xml", "ERROR: Invalid syntax. 'xml' value is not allowed for '/fo' option.\r\n" HINT },
        { L"-Fo xml", "ERROR: Invalid syntax. 'xml' value is not allowed for '-Fo' option.\r\n" HINT },
        { L"-s", "ERROR: Invalid syntax. Value expected for '-s'.\r\n" HINT },
        { L"/S \"\"", "ERROR: Value for '/S' option cannot be empty.\r\n" HINT },
        { L"/FO CSV /FO LIST", "ERROR: Invalid syntax. '/FO' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"/V /V", "ERROR: Invalid syntax. '/V' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"/NH /NH", "ERROR: Invalid syntax. '/NH' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"/U bob", "ERROR: Invalid syntax. /U can be specified only when /S is specified.\r\n" HINT },
        { L"/U bob /P x", "ERROR: Invalid syntax. /U can be specified only when /S is specified.\r\n" HINT },
        { L"/P x", "ERROR: Invalid syntax. /P can be specified only when /U is specified.\r\n" HINT },
        { L"/FO LIST /NH", "ERROR: Invalid syntax. /NH option is allowed only for TABLE and CSV formats.\r\n" HINT },
        { L"/? /V", "ERROR: Invalid syntax\r\r\n" HINT },
    };
    DWORD Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        Result = RunGetMac(Tests[Index].Arguments);
        ok(Result == 1, "getmac %ls returned %lu\n", Tests[Index].Arguments, Result);
        ok(!Output[0], "getmac %ls wrote '%s'\n", Tests[Index].Arguments, Output);
        if (IsEnglish())
            ok(!strcmp(Errors, Tests[Index].Errors), "getmac %ls reported '%s'\n", Tests[Index].Arguments, Errors);
    }

    Result = RunGetMac(L"/?");
    ok(Result == 0, "getmac /? returned %lu\n", Result);
    ok(!Errors[0], "getmac /? reported '%s'\n", Errors);
    ok(!strncmp(Output, "\r\nGETMAC [/S ", 13), "getmac /? wrote '%.40s'\n", Output);
}

static PIP_ADAPTER_ADDRESSES
QueryAdapters(VOID)
{
    const ULONG Flags = GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    PIP_ADAPTER_ADDRESSES Adapters = NULL;
    ULONG Bytes = 0, Error;

    Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, NULL, &Bytes);
    if (Error == ERROR_BUFFER_OVERFLOW)
    {
        Adapters = malloc(Bytes);
        Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Adapters, &Bytes);
    }
    ok(Error == ERROR_SUCCESS, "GetAdaptersAddresses returned %lu\n", Error);
    return Error ? NULL : Adapters;
}

static VOID
FormatAdapter(const IP_ADAPTER_ADDRESSES *Adapter, BOOL Verbose, PCSTR Row, PSTR Text, size_t Size)
{
    CHAR Connection[256], Description[256], Address[32], Transport[128];
    size_t Used = strlen(Text);

    if (Adapter->IfType != IF_TYPE_ETHERNET_CSMACD || Adapter->PhysicalAddressLength != 6)
        return;
    WideCharToMultiByte(GetOEMCP(), 0, Adapter->FriendlyName, -1, Connection, sizeof(Connection), NULL, NULL);
    WideCharToMultiByte(GetOEMCP(), 0, Adapter->Description, -1, Description, sizeof(Description), NULL, NULL);
    sprintf(Address, "%02X-%02X-%02X-%02X-%02X-%02X", Adapter->PhysicalAddress[0], Adapter->PhysicalAddress[1],
            Adapter->PhysicalAddress[2], Adapter->PhysicalAddress[3], Adapter->PhysicalAddress[4], Adapter->PhysicalAddress[5]);
    if (Adapter->OperStatus == IfOperStatusUp)
        sprintf(Transport, "\\Device\\Tcpip_%s", Adapter->AdapterName);
    else
        strcpy(Transport, "Media disconnected");
    if (Verbose)
        _snprintf(Text + Used, Size - Used - 1, Row, Connection, Description, Address, Transport);
    else
        _snprintf(Text + Used, Size - Used - 1, Row, Address, Transport);
    Text[Size - 1] = 0;
}

/* The adapters are listed by the number of their driver key, whatever order the interfaces are in. */
static VOID
FormatAdapters(PCSTR Titles, BOOL Verbose, PCSTR Row, PSTR Text, size_t Size)
{
    PIP_ADAPTER_ADDRESSES Adapters = QueryAdapters(), Adapter;
    CHAR Path[128], Instance[64];
    ULONG Index;
    DWORD Bytes;
    HKEY Key;

    strcpy(Text, Titles);
    for (Index = 0; Index < 10000; ++Index)
    {
        sprintf(Path, NET_CLASS "\\%04lu", Index);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key))
            continue;
        Bytes = sizeof(Instance) - 1;
        memset(Instance, 0, sizeof(Instance));
        RegQueryValueExA(Key, "NetCfgInstanceId", NULL, NULL, (PBYTE)Instance, &Bytes);
        RegCloseKey(Key);
        for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
        {
            if (!_stricmp(Adapter->AdapterName, Instance))
                FormatAdapter(Adapter, Verbose, Row, Text, Size);
        }
    }
    free(Adapters);
}

START_TEST(reports)
{
    static const struct
    {
        PCWSTR Arguments;
        PCSTR Titles;
        PCSTR Row;
        BOOL Verbose;
        PCSTR Errors;
    } Tests[] =
    {
        { L"", "\r\n" TABLE_TITLES TABLE_RULES, "%-19s %-58s\r\n", FALSE, "" },
        { L"/FO TABLE", "\r\n" TABLE_TITLES TABLE_RULES, "%-19s %-58s\r\n", FALSE, "" },
        { L"/NH", "\r\n", "%-19s %-58s\r\n", FALSE, "" },
        { L"/V", "\r\n" LONG_TITLES LONG_RULES, "%-15.15s %-15.15s %-19s %-58s\r\n", TRUE, "" },
        { L"/FO CSV", CSV_TITLES, "\"%s\",\"%s\"\r\n", FALSE, "" },
        { L"-fo csv", CSV_TITLES, "\"%s\",\"%s\"\r\n", FALSE, "" },
        { L"/FO:CSV", CSV_TITLES, "\"%s\",\"%s\"\r\n", FALSE, "" },
        { L"/FO CSV /NH", "", "\"%s\",\"%s\"\r\n", FALSE, "" },
        { L"/V /FO CSV", LONG_CSV_TITLES, "\"%s\",\"%s\",\"%s\",\"%s\"\r\n", TRUE, "" },
        { L"/V /FO CSV /NH", "", "\"%s\",\"%s\",\"%s\",\"%s\"\r\n", TRUE, "" },
        { L"/fo list", "", "\r\nPhysical Address: %s\r\nTransport Name:   %s\r\n", FALSE, "" },
        { L"/V /FO LIST", "", "\r\nConnection Name:  %s\r\nNetwork Adapter:  %s\r\nPhysical Address: %s\r\nTransport Name:   %s\r\n",
          TRUE, "" },
        { L"/S localhost", "\r\n" TABLE_TITLES TABLE_RULES, "%-19s %-58s\r\n", FALSE, "" },
        { L"/S localhost /U bob /P x", "\r\n" TABLE_TITLES TABLE_RULES, "%-19s %-58s\r\n", FALSE,
          "WARNING: User credentials cannot be used for local connections.\r\n" },
    };
    static CHAR Expected[64 * 1024];
    DWORD Result;
    ULONG Index;

    if (!IsEnglish())
    {
        skip("The reports are compared in English only\n");
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        FormatAdapters(Tests[Index].Titles, Tests[Index].Verbose, Tests[Index].Row, Expected, sizeof(Expected));
        Result = RunGetMac(Tests[Index].Arguments);
        ok(Result == 0, "getmac %ls returned %lu\n", Tests[Index].Arguments, Result);
        ok(!strcmp(Output, Expected), "getmac %ls wrote '%s', expected '%s'\n", Tests[Index].Arguments, Output, Expected);
        ok(!strcmp(Errors, Tests[Index].Errors), "getmac %ls reported '%s'\n", Tests[Index].Arguments, Errors);
    }
}

static BOOL
ChangeState(HDEVINFO Devices, PSP_DEVINFO_DATA Device, DWORD State)
{
    SP_PROPCHANGE_PARAMS Change = { { sizeof(Change.ClassInstallHeader), DIF_PROPERTYCHANGE }, State, DICS_FLAG_GLOBAL, 0 };

    return SetupDiSetClassInstallParamsW(Devices, Device, &Change.ClassInstallHeader, sizeof(Change)) &&
           SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, Devices, Device);
}

START_TEST(disabled)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    CHAR Instance[64] = "", Connection[256] = "", Description[256] = "", Expected[640];
    PIP_ADAPTER_ADDRESSES Adapters, Adapter = NULL;
    HDEVINFO Devices;
    DWORD Index, Bytes, Result;
    HKEY Key;

    if (!IsEnglish())
    {
        skip("The reports are compared in English only\n");
        return;
    }
    Devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    Adapters = QueryAdapters();
    for (Index = 0; !Adapter && SetupDiEnumDeviceInfo(Devices, Index, &Device); ++Index)
    {
        Key = SetupDiOpenDevRegKey(Devices, &Device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
        if (Key == INVALID_HANDLE_VALUE)
            continue;
        Bytes = sizeof(Instance) - 1;
        memset(Instance, 0, sizeof(Instance));
        RegQueryValueExA(Key, "NetCfgInstanceId", NULL, NULL, (PBYTE)Instance, &Bytes);
        RegCloseKey(Key);
        for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
        {
            if (!_stricmp(Adapter->AdapterName, Instance) && Adapter->IfType == IF_TYPE_ETHERNET_CSMACD)
                break;
        }
    }
    if (!Adapter)
    {
        skip("No network adapter to disable\n");
    }
    else
    {
        WideCharToMultiByte(GetOEMCP(), 0, Adapter->FriendlyName, -1, Connection, sizeof(Connection), NULL, NULL);
        SetupDiGetDeviceRegistryPropertyA(Devices, &Device, SPDRP_DEVICEDESC, NULL, (PBYTE)Description, sizeof(Description), NULL);
        ok(ChangeState(Devices, &Device, DICS_DISABLE), "Disabling %s failed with 0x%lx\n", Connection, GetLastError());
        Result = RunGetMac(L"/V /FO CSV /NH");
        ok(Result == 0, "getmac returned %lu\n", Result);
        sprintf(Expected, "\"%s\",\"%s\",\"Disabled\",\"Disconnected\"\r\n", Connection, Description);
        ok(strstr(Output, Expected) != NULL, "getmac wrote '%s', expected '%s' in it\n", Output, Expected);
        ok(ChangeState(Devices, &Device, DICS_ENABLE), "Enabling %s failed with 0x%lx\n", Connection, GetLastError());
        Result = RunGetMac(L"/V /FO CSV /NH");
        ok(Result == 0, "getmac returned %lu\n", Result);
        ok(!strstr(Output, "\"Disabled\""), "getmac wrote '%s'\n", Output);
    }
    free(Adapters);
    SetupDiDestroyDeviceInfoList(Devices);
}
