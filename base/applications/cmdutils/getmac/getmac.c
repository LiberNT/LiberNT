/*
 * PROJECT:     LiberNT GetMac
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists the MAC addresses of the network adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cmdtool.h>
#include <winreg.h>
#include <iphlpapi.h>
#include <initguid.h>
#include <devguid.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <winnetwk.h>
#include <lmcons.h>
#include <lmapibuf.h>
#include <lmerr.h>
#include <lmwksta.h>

#include "resource.h"

#define GETMAC_TOOL L"GETMAC"

enum
{
    OptionHelp,
    OptionSystem,
    OptionUser,
    OptionPassword,
    OptionFormat,
    OptionNoHeader,
    OptionVerbose,
    OptionCount
};

static const PCWSTR Formats[] = { L"TABLE", L"LIST", L"CSV" };

static CMD_OPTION Options[OptionCount] =
{
    [OptionHelp] = { L"/?", CmdOptionSwitch },
    [OptionSystem] = { L"/S", CmdOptionValue },
    [OptionUser] = { L"/U", CmdOptionValue },
    [OptionPassword] = { L"/P", CmdOptionOptionalValue },
    [OptionFormat] = { L"/FO", CmdOptionValue, Formats, ARRAYSIZE(Formats) },
    [OptionNoHeader] = { L"/NH", CmdOptionSwitch },
    [OptionVerbose] = { L"/V", CmdOptionSwitch }
};

static CMD_COLUMN Columns[] = { { NULL, 15 }, { NULL, 15 }, { NULL, 19 }, { NULL, 58 } };
static ULONG RowCount;

static VOID
PrintAdapter(_In_ PCWSTR Connection, _In_ PCWSTR Adapter, _In_ PCWSTR Address, _In_ PCWSTR Transport)
{
    const PCWSTR Values[] = { Connection, Adapter, Address, Transport };
    ULONG First = Options[OptionVerbose].Present ? 0 : 2;

    if (!RowCount++)
        CmdReportHeader(Options[OptionFormat].Choice, Columns + First, ARRAYSIZE(Columns) - First,
                        Options[OptionNoHeader].Present);
    CmdReportRow(Options[OptionFormat].Choice, Columns + First, ARRAYSIZE(Columns) - First, Values + First);
}

static PCWSTR
DescribeState(_In_ IF_OPER_STATUS Status)
{
    switch (Status)
    {
        case IfOperStatusDown:
        case IfOperStatusLowerLayerDown:
            return CmdLoadString(IDS_MEDIA_DISCONNECTED);
        case IfOperStatusNotPresent:
            return CmdLoadString(IDS_NOT_PRESENT);
        default:
            return CmdLoadString(IDS_DISCONNECTED);
    }
}

typedef struct _LOCAL_ADAPTER
{
    ULONG Index;
    const IP_ADAPTER_ADDRESSES *Addresses;
    WCHAR Name[IF_MAX_STRING_SIZE + 1];
    WCHAR Description[IF_MAX_STRING_SIZE + 1];
} LOCAL_ADAPTER, *PLOCAL_ADAPTER;

static BOOL
IsListed(_In_ const IP_ADAPTER_ADDRESSES *Adapter)
{
    return Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK && Adapter->IfType != IF_TYPE_TUNNEL &&
           Adapter->PhysicalAddressLength && Adapter->PhysicalAddressLength <= MAX_ADAPTER_ADDRESS_LENGTH;
}

static VOID
PrintLocalAdapter(_In_ const IP_ADAPTER_ADDRESSES *Adapter)
{
    WCHAR Address[3 * MAX_ADAPTER_ADDRESS_LENGTH + 1], Transport[128];
    ULONG Index;

    for (Index = 0; Index < Adapter->PhysicalAddressLength; ++Index)
        _snwprintf(Address + 3 * Index, 4, L"%02X-", Adapter->PhysicalAddress[Index]);
    Address[3 * Index - 1] = UNICODE_NULL;
    _snwprintf(Transport, ARRAYSIZE(Transport), L"\\Device\\Tcpip_%hs", Adapter->AdapterName);
    Transport[ARRAYSIZE(Transport) - 1] = UNICODE_NULL;
    PrintAdapter(Adapter->FriendlyName, Adapter->Description, Address,
                 Adapter->OperStatus == IfOperStatusUp ? Transport : DescribeState(Adapter->OperStatus));
}

static BOOL
ReadString(_In_ HKEY Key, _In_ PCWSTR Name, _Out_writes_(Count) PWSTR Text, _In_ ULONG Count)
{
    DWORD Type, Size = (Count - 1) * sizeof(WCHAR);
    BOOL Success;

    Success = RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Text, &Size) == ERROR_SUCCESS && Type == REG_SZ;
    Text[Success ? Size / sizeof(WCHAR) : 0] = UNICODE_NULL;
    return Success && Text[0];
}

static BOOL
ReadConnectionName(_In_ PCWSTR Instance, _Out_writes_(Count) PWSTR Name, _In_ ULONG Count)
{
    WCHAR Path[160];
    BOOL Success;
    HKEY Key;

    _snwprintf(Path, ARRAYSIZE(Path),
               L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\%s\\Connection",
               Instance);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    Success = ReadString(Key, L"Name", Name, Count);
    RegCloseKey(Key);
    return Success;
}

/* A disabled adapter has no interface, so only its device tells that it exists. */
static BOOL
DescribeDevice(_In_ HDEVINFO Devices, _In_ PSP_DEVINFO_DATA Device, _In_opt_ const IP_ADAPTER_ADDRESSES *Adapters,
               _Out_ PLOCAL_ADAPTER Local)
{
    WCHAR Driver[MAX_PATH], Instance[64], Name[64];
    const IP_ADAPTER_ADDRESSES *Adapter;
    ULONG Status, Problem;
    PCWSTR Number;
    BOOL Success;
    HKEY Key;

    memset(Local, 0, sizeof(*Local));
    if (!SetupDiGetDeviceRegistryPropertyW(Devices, Device, SPDRP_DRIVER, NULL, (PBYTE)Driver, sizeof(Driver), NULL))
        return FALSE;
    Number = wcsrchr(Driver, L'\\');
    Key = SetupDiOpenDevRegKey(Devices, Device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
    if (!Number || Key == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = ReadString(Key, L"NetCfgInstanceId", Instance, ARRAYSIZE(Instance));
    RegCloseKey(Key);
    if (!Success)
        return FALSE;

    Local->Index = wcstoul(Number + 1, NULL, 10);
    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
    {
        _snwprintf(Name, ARRAYSIZE(Name), L"%hs", Adapter->AdapterName);
        Name[ARRAYSIZE(Name) - 1] = UNICODE_NULL;
        if (!_wcsicmp(Name, Instance))
        {
            Local->Addresses = Adapter;
            return IsListed(Adapter);
        }
    }
    return CM_Get_DevNode_Status(&Status, &Problem, Device->DevInst, 0) == CR_SUCCESS && (Status & DN_HAS_PROBLEM) &&
           Problem == CM_PROB_DISABLED && ReadConnectionName(Instance, Local->Name, ARRAYSIZE(Local->Name)) &&
           SetupDiGetDeviceRegistryPropertyW(Devices, Device, SPDRP_DEVICEDESC, NULL, (PBYTE)Local->Description,
                                             sizeof(Local->Description) - sizeof(WCHAR), NULL);
}

static int
CompareAdapters(const void *First, const void *Second)
{
    ULONG A = ((const LOCAL_ADAPTER *)First)->Index, B = ((const LOCAL_ADAPTER *)Second)->Index;

    return (A > B) - (A < B);
}

static DWORD
CollectDevices(_In_opt_ const IP_ADAPTER_ADDRESSES *Adapters, _Outptr_result_maybenull_ PLOCAL_ADAPTER *Locals,
               _Out_ PULONG Count)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    DWORD Error = ERROR_SUCCESS, Index;
    PLOCAL_ADAPTER Grown;
    HDEVINFO Devices;

    *Locals = NULL;
    *Count = 0;
    Devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return GetLastError();
    for (Index = 0; SetupDiEnumDeviceInfo(Devices, Index, &Device); ++Index)
    {
        Grown = realloc(*Locals, (*Count + 1) * sizeof(*Grown));
        if (!Grown)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        *Locals = Grown;
        if (DescribeDevice(Devices, &Device, Adapters, &Grown[*Count]))
            ++*Count;
    }
    SetupDiDestroyDeviceInfoList(Devices);
    if (*Count)
        qsort(*Locals, *Count, sizeof(**Locals), CompareAdapters);
    return Error;
}

static DWORD
ListLocalAdapters(VOID)
{
    const ULONG Flags = GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    PIP_ADAPTER_ADDRESSES Adapters = NULL, Adapter;
    ULONG Size = 16 * 1024, Error, Count, Index;
    PLOCAL_ADAPTER Locals;

    do
    {
        free(Adapters);
        Adapters = malloc(Size);
        if (!Adapters)
            return ERROR_NOT_ENOUGH_MEMORY;
        Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Adapters, &Size);
    } while (Error == ERROR_BUFFER_OVERFLOW);
    if (Error != ERROR_SUCCESS)
    {
        free(Adapters);
        Adapters = NULL;
        if (Error != ERROR_NO_DATA)
            return Error;
    }

    Error = CollectDevices(Adapters, &Locals, &Count);
    for (Index = 0; Error == ERROR_SUCCESS && Index < Count; ++Index)
    {
        if (Locals[Index].Addresses)
            PrintLocalAdapter(Locals[Index].Addresses);
        else
            PrintAdapter(Locals[Index].Name, Locals[Index].Description, CmdLoadString(IDS_DISABLED),
                         CmdLoadString(IDS_DISCONNECTED));
    }
    for (Adapter = Adapters; Error == ERROR_SUCCESS && Adapter; Adapter = Adapter->Next)
    {
        for (Index = 0; Index < Count && Locals[Index].Addresses != Adapter; ++Index)
            continue;
        if (Index == Count && IsListed(Adapter))
            PrintLocalAdapter(Adapter);
    }
    free(Locals);
    free(Adapters);
    return Error;
}

static VOID
PrintRemoteTransport(_In_ const WKSTA_TRANSPORT_INFO_0 *Info)
{
    static const WCHAR Prefix[] = L"\\Device\\NetBT_";
    WCHAR Address[3 * MAX_ADAPTER_ADDRESS_LENGTH + 1], Transport[256];
    PCWSTR Digits = Info->wkti0_transport_address, Name = Info->wkti0_transport_name;
    size_t Length = Digits ? wcslen(Digits) : 0, Index;

    if (!Name || !Length || Length % 2 || Length / 2 > MAX_ADAPTER_ADDRESS_LENGTH || wcsspn(Digits, L"0") == Length)
        return;
    for (Index = 0; Index < Length / 2; ++Index)
        _snwprintf(Address + 3 * Index, 4, L"%c%c-", towupper(Digits[2 * Index]), towupper(Digits[2 * Index + 1]));
    Address[3 * Index - 1] = UNICODE_NULL;
    if (!_wcsnicmp(Name, Prefix, ARRAYSIZE(Prefix) - 1))
    {
        _snwprintf(Transport, ARRAYSIZE(Transport), L"\\Device\\%s", Name + ARRAYSIZE(Prefix) - 1);
        Transport[ARRAYSIZE(Transport) - 1] = UNICODE_NULL;
        Name = Transport;
    }
    PrintAdapter(CmdLoadString(IDS_NOT_AVAILABLE), CmdLoadString(IDS_NOT_AVAILABLE), Address, Name);
}

static BOOL
IsKnownSystem(_In_ PCWSTR System)
{
    PADDRINFOW Addresses = NULL;
    WSADATA Data;
    BOOL Known;

    if (WSAStartup(MAKEWORD(2, 2), &Data))
        return TRUE;
    Known = GetAddrInfoW(System, NULL, NULL, &Addresses) == 0;
    if (Known)
        FreeAddrInfoW(Addresses);
    WSACleanup();
    return Known;
}

static DWORD
ListRemoteAdapters(_In_ PCWSTR System, _In_opt_ PCWSTR User, _In_opt_ PCWSTR Password)
{
    WCHAR Server[CNLEN + DNLEN + 260], Share[CNLEN + DNLEN + 270];
    PWKSTA_TRANSPORT_INFO_0 Info;
    NETRESOURCEW Resource = { 0 };
    DWORD Error = ERROR_SUCCESS, Read, Total, Resume = 0, Index;
    BOOL Connected = FALSE;

    if (!IsKnownSystem(System))
        return RPC_S_SERVER_UNAVAILABLE;
    _snwprintf(Server, ARRAYSIZE(Server), L"\\\\%s", System);
    Server[ARRAYSIZE(Server) - 1] = UNICODE_NULL;
    if (User)
    {
        _snwprintf(Share, ARRAYSIZE(Share), L"%s\\IPC$", Server);
        Share[ARRAYSIZE(Share) - 1] = UNICODE_NULL;
        Resource.dwType = RESOURCETYPE_ANY;
        Resource.lpRemoteName = Share;
        Error = WNetAddConnection2W(&Resource, Password, User, 0);
        Connected = Error == ERROR_SUCCESS;
    }
    while (Error == ERROR_SUCCESS)
    {
        Info = NULL;
        Read = Total = 0;
        Error = NetWkstaTransportEnum(Server, 0, (PBYTE *)&Info, MAX_PREFERRED_LENGTH, &Read, &Total, &Resume);
        for (Index = 0; (Error == NERR_Success || Error == ERROR_MORE_DATA) && Index < Read; ++Index)
            PrintRemoteTransport(&Info[Index]);
        if (Info)
            NetApiBufferFree(Info);
        if (Error != ERROR_MORE_DATA || !Read)
            break;
        Error = ERROR_SUCCESS;
    }
    if (Connected)
        WNetCancelConnection2W(Share, 0, FALSE);
    if (Error == ERROR_BAD_NETPATH || Error == ERROR_BAD_NET_NAME || Error == ERROR_NETWORK_UNREACHABLE ||
        Error == ERROR_HOST_UNREACHABLE || Error == ERROR_NO_NETWORK || Error == ERROR_NO_NET_OR_BAD_PATH)
        Error = RPC_S_SERVER_UNAVAILABLE;
    return Error;
}

static BOOL
IsLocalSystem(_In_ PCWSTR System)
{
    static const COMPUTER_NAME_FORMAT Names[] = { ComputerNameNetBIOS, ComputerNameDnsHostname, ComputerNameDnsFullyQualified };
    WCHAR Name[256];
    DWORD Size;
    ULONG Index;

    if (!_wcsicmp(System, L"localhost") || !wcscmp(System, L"127.0.0.1") || !wcscmp(System, L"::1") || !wcscmp(System, L"."))
        return TRUE;
    for (Index = 0; Index < ARRAYSIZE(Names); ++Index)
    {
        Size = ARRAYSIZE(Name);
        if (GetComputerNameExW(Names[Index], Name, &Size) && !_wcsicmp(System, Name))
            return TRUE;
    }
    return FALSE;
}

static BOOL
CheckOptions(_In_ int Count)
{
    UINT Message = 0;

    if (Options[OptionHelp].Present && Count > 2)
    {
        CmdPrintResource(STD_ERROR_HANDLE, IDS_CMD_INVALID_SYNTAX);
        CmdPrintResource(STD_ERROR_HANDLE, IDS_CMD_USAGE_HINT, GETMAC_TOOL);
        return FALSE;
    }
    if (Options[OptionUser].Present && !Options[OptionSystem].Present)
        Message = IDS_USER_NEEDS_SYSTEM;
    else if (Options[OptionPassword].Present && !Options[OptionUser].Present)
        Message = IDS_PASSWORD_NEEDS_USER;
    else if (Options[OptionNoHeader].Present && Options[OptionFormat].Choice == CmdFormatList)
        Message = IDS_NO_HEADER_LIST;
    if (Message)
        CmdPrintResource(STD_ERROR_HANDLE, Message);
    return !Message;
}

int
wmain(int Count, WCHAR **Arguments)
{
    static const UINT Titles[] = { IDS_CONNECTION_NAME, IDS_NETWORK_ADAPTER, IDS_PHYSICAL_ADDRESS, IDS_TRANSPORT_NAME };
    WCHAR Typed[PWLEN + 1], Prompt[320];
    PCWSTR System, User, Password, PromptFormat;
    DWORD Error;
    ULONG Index;

    if (!CmdParseOptions(GETMAC_TOOL, Count, Arguments, Options, OptionCount) || !CheckOptions(Count))
        return 1;
    if (Options[OptionHelp].Present)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 0;
    }
    for (Index = 0; Index < ARRAYSIZE(Columns); ++Index)
        Columns[Index].Title = CmdLoadString(Titles[Index]);

    System = Options[OptionSystem].Value;
    User = Options[OptionUser].Value;
    Password = Options[OptionPassword].Value;
    if (System)
        System += wcsspn(System, L"\\");
    if (!System || IsLocalSystem(System))
    {
        if (User)
            CmdPrintResource(STD_ERROR_HANDLE, IDS_LOCAL_CREDENTIALS);
        Error = ListLocalAdapters();
    }
    else
    {
        if (User && (!Password || !wcscmp(Password, L"*")))
        {
            PromptFormat = CmdLoadString(IDS_PASSWORD_PROMPT);
            _snwprintf(Prompt, ARRAYSIZE(Prompt), PromptFormat, User);
            Prompt[ARRAYSIZE(Prompt) - 1] = UNICODE_NULL;
            CmdReadPassword(Prompt, Typed, ARRAYSIZE(Typed));
            Password = Typed;
        }
        Error = ListRemoteAdapters(System, User, Password);
        SecureZeroMemory(Typed, sizeof(Typed));
    }
    if (Error != ERROR_SUCCESS)
    {
        CmdPrintSystemError(Error);
        return 1;
    }
    if (!RowCount)
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_NO_ADAPTERS);
    return 0;
}
