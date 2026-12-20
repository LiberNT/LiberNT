/*
 * PROJECT:    ReactOS IF Monitor DLL
 * LICENSE:    GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:    NetSh Helper interface context functions
 * COPYRIGHT:  Copyright 2025 Eric Kohl <eric.kohl@reactos.org>
 */

#include "precomp.h"

#include <guiddef.h>
#include <devguid.h>
#include <setupapi.h>
#include <netioapi.h>

#define NDEBUG
#include <debug.h>

#include "guid.h"
#include "resource.h"

static FN_HANDLE_CMD InterfaceShowInterface;

static
CMD_ENTRY
InterfaceShowCommands[] = 
{
    {L"interface", InterfaceShowInterface, IDS_HLP_INTERFACE_SHOW_INTERFACE, IDS_HLP_INTERFACE_SHOW_INTERFACE_EX, 0}
};

static
CMD_GROUP_ENTRY
InterfaceGroups[] = 
{
    {L"show", IDS_HLP_INTERFACE_SHOW, sizeof(InterfaceShowCommands) / sizeof(CMD_ENTRY), 0, InterfaceShowCommands, NULL},
};


typedef struct _LAN_INTERFACE
{
    WCHAR Name[256];
    UINT AdminState;
    UINT ConnectState;
} LAN_INTERFACE, *PLAN_INTERFACE;

static
BOOL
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

    Interface->AdminState = IDS_INTERFACE_DISABLED;
    Interface->ConnectState = IDS_INTERFACE_DISCONNECTED;
    ZeroMemory(&Row, sizeof(Row));
    if (ConvertInterfaceGuidToLuid(&Guid, &Row.InterfaceLuid) == NO_ERROR && GetIfEntry2(&Row) == NO_ERROR)
    {
        if (Row.AdminStatus == NET_IF_ADMIN_STATUS_UP)
            Interface->AdminState = IDS_INTERFACE_ENABLED;
        if (Row.MediaConnectState == MediaConnectStateConnected)
            Interface->ConnectState = IDS_INTERFACE_CONNECTED;
    }
    return TRUE;
}

static
PWSTR
LoadInterfaceString(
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

static
VOID
PrintLanInterface(
    _In_ PLAN_INTERFACE Interface,
    _In_ BOOL Details)
{
    PWSTR Admin = LoadInterfaceString(Interface->AdminState);
    PWSTR Connect = LoadInterfaceString(Interface->ConnectState);
    PWSTR Type = LoadInterfaceString(IDS_INTERFACE_DEDICATED);

    if (Admin && Connect && Type)
    {
        PrintMessageFromModule(hDllInstance, Details ? IDS_INTERFACE_DETAILS : IDS_INTERFACE_ROW,
                               Admin, Connect, Type, Interface->Name);
    }
    if (Admin)
        HeapFree(GetProcessHeap(), 0, Admin);
    if (Connect)
        HeapFree(GetProcessHeap(), 0, Connect);
    if (Type)
        HeapFree(GetProcessHeap(), 0, Type);
}

static
DWORD
WINAPI
InterfaceShowInterface(
    LPCWSTR pwszMachine,
    LPWSTR *argv,
    DWORD dwCurrentIndex,
    DWORD dwArgCount,
    DWORD dwFlags,
    LPCVOID pvData,
    BOOL *pbDone)
{
    TAG_TYPE Tags[] = {{L"name", NS_REQ_ZERO, FALSE}};
    DWORD Index, Found = 0;
    PCWSTR Wanted = NULL;
    LAN_INTERFACE Interface;
    SP_DEVINFO_DATA Device;
    HDEVINFO DeviceSet;
    PDWORD TagTypes;
    DWORD Error;

    TagTypes = HeapAlloc(GetProcessHeap(), 0, (dwArgCount - dwCurrentIndex + 1) * sizeof(DWORD));
    if (TagTypes == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = PreprocessCommand(hDllInstance, argv, dwCurrentIndex, dwArgCount, Tags, ARRAYSIZE(Tags), 0,
                              ARRAYSIZE(Tags), TagTypes);
    HeapFree(GetProcessHeap(), 0, TagTypes);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (dwArgCount > dwCurrentIndex)
        Wanted = argv[dwCurrentIndex];

    /* TODO: interfaces of the routing service (Client, Home Router, Full Router, Internal, Loopback) */
    DeviceSet = SetupDiGetClassDevsW(&GUID_DEVCLASS_NET, NULL, NULL, DIGCF_PRESENT);
    if (DeviceSet == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (Wanted == NULL)
        PrintMessageFromModule(hDllInstance, IDS_INTERFACE_HEADER);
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
    PrintMessageFromModule(hDllInstance, IDS_INTERFACE_NOT_REGISTERED);
    return ERROR_SUPPRESS_OUTPUT;
}


static
DWORD
WINAPI
InterfaceDumpFn(
    _In_ LPCWSTR pwszRouter,
    _In_ LPWSTR *ppwcArguments,
    _In_ DWORD dwArgCount,
    _In_ LPCVOID pvData)
{
    DPRINT("InterfaceDumpFn(%S %p %lu %p)\n", pwszRouter, ppwcArguments, dwArgCount, pvData);

    PrintMessageFromModule(hDllInstance, IDS_DUMP_HEADERLINE);
    PrintMessage(L"# Interface Configuration\n");
    PrintMessageFromModule(hDllInstance, IDS_DUMP_HEADERLINE);
    PrintMessage(L"pushd interface\n");
    PrintMessageFromModule(hDllInstance, IDS_DUMP_NEWLINE);

    PrintMessageFromModule(hDllInstance, IDS_DUMP_NEWLINE);
    PrintMessage(L"popd\n");
    PrintMessage(L"# End of Interface Configuration\n");
    PrintMessageFromModule(hDllInstance, IDS_DUMP_NEWLINE);

    return ERROR_SUCCESS;
}


DWORD
WINAPI
InterfaceStart(
    _In_ const GUID *pguidParent,
    _In_ DWORD dwVersion)
{
    NS_CONTEXT_ATTRIBUTES ContextAttributes;

    DPRINT("InterfaceStart()\n");

    ZeroMemory(&ContextAttributes, sizeof(ContextAttributes));
    ContextAttributes.dwVersion = 1;
    ContextAttributes.pwszContext = L"interface";
    ContextAttributes.guidHelper = GUID_IFMON_INTERFACE;

    ContextAttributes.ulNumTopCmds = 0;
    ContextAttributes.pTopCmds = NULL;

    ContextAttributes.ulNumGroups = sizeof(InterfaceGroups) / sizeof(CMD_GROUP_ENTRY);
    ContextAttributes.pCmdGroups = InterfaceGroups;

    ContextAttributes.pfnDumpFn = InterfaceDumpFn;

    RegisterContext(&ContextAttributes);

    return ERROR_SUCCESS;
}


DWORD
WINAPI
RegisterInterfaceHelper(VOID)
{
    NS_HELPER_ATTRIBUTES HelperAttributes;

    DPRINT("RegisterInterfaceHelper()\n");

    ZeroMemory(&HelperAttributes, sizeof(HelperAttributes));
    HelperAttributes.dwVersion = 1;
    HelperAttributes.guidHelper = GUID_IFMON_INTERFACE;
    HelperAttributes.pfnStart = InterfaceStart;
    HelperAttributes.pfnStop = NULL;
    RegisterHelper(NULL, &HelperAttributes);

    return ERROR_SUCCESS;
}
