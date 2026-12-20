/*
 * PROJECT:     LiberNT IF Monitor DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The interface context of NetSh
 * COPYRIGHT:   Copyright 2025 Eric Kohl <eric.kohl@reactos.org>
 *              Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <devguid.h>
#include <setupapi.h>
#include <netioapi.h>

#include "guid.h"
#include "interfaceres.h"

typedef struct _LAN_INTERFACE
{
    WCHAR Name[IF_MAX_STRING_SIZE + 1];
    UINT AdminState;
    UINT ConnectState;
} LAN_INTERFACE, *PLAN_INTERFACE;

C_ASSERT(RTL_FIELD_SIZE(LAN_INTERFACE, Name) == RTL_FIELD_SIZE(MIB_IF_ROW2, Alias));

static FN_HANDLE_CMD ShowInterface;

static CMD_ENTRY ShowCommands[] =
{
    {
        .pwszCmdToken = L"interface",
        .pfnCmdHandler = ShowInterface,
        .dwShortCmdHelpToken = IDS_IFCTX_SHOW_INTERFACE,
        .dwCmdHlpToken = IDS_IFCTX_SHOW_INTERFACE_USAGE,
    },
};

static CMD_GROUP_ENTRY InterfaceGroups[] =
{
    {
        .pwszCmdGroupToken = L"show",
        .dwShortCmdHelpToken = IDS_IFCTX_SHOW,
        .ulCmdGroupSize = ARRAYSIZE(ShowCommands),
        .pCmdGroup = ShowCommands,
    },
};

static BOOL
ReadLanInterface(
    _In_ HDEVINFO DeviceSet,
    _In_ PSP_DEVINFO_DATA Device,
    _Out_ PLAN_INTERFACE Interface)
{
    WCHAR InstanceId[40];
    DWORD Characteristics = 0, Size, Type;
    MIB_IF_ROW2 Row;
    GUID Guid;
    HKEY Key;
    LONG Error;

    Key = SetupDiOpenDevRegKey(DeviceSet, Device, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
    if (Key == INVALID_HANDLE_VALUE)
        return FALSE;
    Size = sizeof(Characteristics);
    Error = RegQueryValueExW(Key, L"Characteristics", NULL, &Type, (PBYTE)&Characteristics, &Size);
    if (Error != ERROR_SUCCESS || Type != REG_DWORD)
        Characteristics = 0;
    Size = sizeof(InstanceId) - sizeof(WCHAR);
    Error = RegQueryValueExW(Key, L"NetCfgInstanceId", NULL, &Type, (PBYTE)InstanceId, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || Type != REG_SZ || (Characteristics & NCF_HIDDEN))
        return FALSE;
    InstanceId[Size / sizeof(WCHAR)] = UNICODE_NULL;
    if (CLSIDFromString(InstanceId, &Guid) != NOERROR)
        return FALSE;

    Size = sizeof(Interface->Name);
    if (NhGetInterfaceNameFromGuid(&Guid, Interface->Name, &Size, FALSE, FALSE) != ERROR_SUCCESS)
        return FALSE;

    Interface->AdminState = IDS_IFCTX_DISABLED;
    Interface->ConnectState = IDS_IFCTX_DISCONNECTED;
    ZeroMemory(&Row, sizeof(Row));
    if (ConvertInterfaceGuidToLuid(&Guid, &Row.InterfaceLuid) == NO_ERROR && GetIfEntry2(&Row) == NO_ERROR)
    {
        if (Row.AdminStatus == NET_IF_ADMIN_STATUS_UP)
            Interface->AdminState = IDS_IFCTX_ENABLED;
        if (Row.MediaConnectState == MediaConnectStateConnected)
            Interface->ConnectState = IDS_IFCTX_CONNECTED;
    }
    return TRUE;
}

static PWSTR
LoadWord(
    _In_ UINT Id)
{
    PCWSTR Resource;
    PWSTR Text;
    int Length = LoadStringW(hDllInstance, Id, (PWSTR)&Resource, 0);

    Text = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
    if (Text)
    {
        CopyMemory(Text, Resource, Length * sizeof(WCHAR));
        Text[Length] = UNICODE_NULL;
    }
    return Text;
}

static VOID
PrintLanInterface(
    _In_ PLAN_INTERFACE Interface,
    _In_ BOOL Details)
{
    PWSTR Admin = LoadWord(Interface->AdminState);
    PWSTR Connect = LoadWord(Interface->ConnectState);
    PWSTR Type = LoadWord(IDS_IFCTX_DEDICATED);

    if (Admin && Connect && Type)
    {
        PrintMessageFromModule(hDllInstance, Details ? IDS_IFCTX_DETAILS : IDS_IFCTX_ROW,
                               Admin, Connect, Type, Interface->Name);
    }
    if (Admin)
        HeapFree(GetProcessHeap(), 0, Admin);
    if (Connect)
        HeapFree(GetProcessHeap(), 0, Connect);
    if (Type)
        HeapFree(GetProcessHeap(), 0, Type);
}

static DWORD
WINAPI
ShowInterface(
    _In_ LPCWSTR Machine,
    _Inout_ LPWSTR *Arguments,
    _In_ DWORD Current,
    _In_ DWORD Count,
    _In_ DWORD Flags,
    _In_ LPCVOID Data,
    _Out_ BOOL *Done)
{
    TAG_TYPE Tags[] = {{L"name", NS_REQ_ZERO, FALSE}};
    DWORD Index, Found = 0;
    PCWSTR Wanted = NULL;
    LAN_INTERFACE Interface;
    SP_DEVINFO_DATA Device;
    HDEVINFO DeviceSet;
    PDWORD TagTypes;
    DWORD Error;

    TagTypes = HeapAlloc(GetProcessHeap(), 0, (Count - Current + 1) * sizeof(DWORD));
    if (TagTypes == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = PreprocessCommand(hDllInstance, Arguments, Current, Count, Tags, ARRAYSIZE(Tags), 0, ARRAYSIZE(Tags),
                              TagTypes);
    HeapFree(GetProcessHeap(), 0, TagTypes);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Count > Current)
        Wanted = Arguments[Current];

    /* TODO: interfaces of the routing service (Client, Home Router, Full Router, Internal, Loopback) */
    DeviceSet = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    if (DeviceSet == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (Wanted == NULL)
        PrintMessageFromModule(hDllInstance, IDS_IFCTX_HEADER);
    for (Index = 0; ; Index++)
    {
        Device.cbSize = sizeof(Device);
        if (!SetupDiEnumDeviceInfo(DeviceSet, Index, &Device))
            break;
        if (!ReadLanInterface(DeviceSet, &Device, &Interface))
            continue;
        if (Wanted && _wcsicmp(Wanted, Interface.Name) != 0)
            continue;
        PrintLanInterface(&Interface, Wanted != NULL);
        Found++;
    }
    SetupDiDestroyDeviceInfoList(DeviceSet);

    if (Wanted == NULL)
    {
        PrintMessage(L"\n");
        return ERROR_SUCCESS;
    }
    if (Found)
        return ERROR_SUCCESS;
    PrintMessageFromModule(hDllInstance, IDS_IFCTX_NOT_REGISTERED);
    return ERROR_SUPPRESS_OUTPUT;
}

static DWORD
WINAPI
DumpInterfaceContext(
    _In_ LPCWSTR Machine,
    _In_reads_(Count) LPWSTR *Arguments,
    _In_ DWORD Count,
    _In_ LPCVOID Data)
{
    PrintMessageFromModule(hDllInstance, IDS_IFCTX_DUMP_HEADER);
    PrintMessage(L"pushd interface \n");
    /* TODO: the configuration of the interfaces of the routing service */
    PrintMessage(L"\n\npopd\n");
    PrintMessageFromModule(hDllInstance, IDS_IFCTX_DUMP_FOOTER);
    return ERROR_SUCCESS;
}

static DWORD
WINAPI
StartInterfaceContext(
    _In_ const GUID *Parent,
    _In_ DWORD Version)
{
    NS_CONTEXT_ATTRIBUTES Context;

    ZeroMemory(&Context, sizeof(Context));
    Context.dwVersion = 1;
    Context.pwszContext = L"interface";
    Context.guidHelper = GUID_IFMON_INTERFACE;
    Context.ulNumGroups = ARRAYSIZE(InterfaceGroups);
    Context.pCmdGroups = InterfaceGroups;
    Context.pfnDumpFn = DumpInterfaceContext;
    return RegisterContext(&Context);
}

DWORD
WINAPI
RegisterInterfaceHelper(VOID)
{
    NS_HELPER_ATTRIBUTES Helper;

    ZeroMemory(&Helper, sizeof(Helper));
    Helper.dwVersion = 1;
    Helper.guidHelper = GUID_IFMON_INTERFACE;
    Helper.pfnStart = StartInterfaceContext;
    return RegisterHelper(NULL, &Helper);
}
