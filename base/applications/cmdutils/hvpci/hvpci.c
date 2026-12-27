/*
 * PROJECT:     LiberNT PCI Assignment Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sets PCI devices aside for virtual machines and gives them back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <sddl.h>
#include <initguid.h>

#define PROXY_SERVICE L"pcip"
#define SAVED_SERVICE L"HypervisorSavedService"
#define SAVED_SECURITY L"HypervisorSavedSecurity"
#define MESSAGE_KEY L"Interrupt Management\\MessageSignaledInterruptProperties"
#define ID_LENGTH 200

static
BOOL
GetText(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Device,
    _In_ DWORD Property,
    _Out_writes_(Length) PWSTR Text,
    _In_ DWORD Length)
{
    Text[0] = 0;
    return SetupDiGetDeviceRegistryPropertyW(Set, Device, Property, NULL, (PBYTE)Text, Length * sizeof(WCHAR), NULL);
}

static
int
Report(
    _In_ PCWSTR What,
    _In_ DWORD Error)
{
    fwprintf(stderr, L"hvpci: %ls: error %lu\n", What, Error);
    return 1;
}

static
int
List(
    _In_ HDEVINFO Set)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Id[ID_LENGTH], Service[64], Name[128];
    DWORD Index;

    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Device); Index++)
    {
        if (!SetupDiGetDeviceInstanceIdW(Set, &Device, Id, RTL_NUMBER_OF(Id), NULL))
            continue;
        GetText(Set, &Device, SPDRP_SERVICE, Service, RTL_NUMBER_OF(Service));
        GetText(Set, &Device, SPDRP_DEVICEDESC, Name, RTL_NUMBER_OF(Name));
        wprintf(L"%ls %ls  %ls (%ls)\n", _wcsicmp(Service, PROXY_SERVICE) == 0 ? L"*" : L" ", Id, Name, Service);
    }
    wprintf(L"Devices with a * are set aside for virtual machines.\n");
    return 0;
}

static
BOOL
Find(
    _In_ HDEVINFO Set,
    _In_ PCWSTR Wanted,
    _Out_ PSP_DEVINFO_DATA Device)
{
    WCHAR Id[ID_LENGTH];
    DWORD Index;

    Device->cbSize = sizeof(*Device);
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, Device); Index++)
    {
        if (SetupDiGetDeviceInstanceIdW(Set, Device, Id, RTL_NUMBER_OF(Id), NULL) && _wcsicmp(Id, Wanted) == 0)
            return TRUE;
    }
    return FALSE;
}

static
DWORD
AllowMessages(
    _In_ HKEY DeviceKey)
{
    DWORD One = 1, Error;
    HKEY Key;

    Error = RegCreateKeyExW(DeviceKey, MESSAGE_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, L"MSISupported", 0, REG_DWORD, (PBYTE)&One, sizeof(One));
    /* The guest decides how many of them it uses */
    RegDeleteValueW(Key, L"MessageNumberLimit");
    RegCloseKey(Key);
    return Error;
}

/*
 * Only administrators may open a device that is set aside. Its class may say otherwise: display adapters, for one,
 * are for the system alone.
 */
static
DWORD
ReplaceSecurity(
    _In_ HKEY DeviceKey,
    _In_ DEVINST Instance,
    _In_ BOOL Take)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    BYTE Saved[1024];
    ULONG Size = sizeof(Saved);
    CONFIGRET Result;
    DWORD Error;

    if (!Take)
    {
        Error = RegQueryValueExW(DeviceKey, SAVED_SECURITY, NULL, NULL, Saved, &Size);
        RegDeleteValueW(DeviceKey, SAVED_SECURITY);
        Result = CM_Set_DevNode_Registry_PropertyW(Instance,
                                                   CM_DRP_SECURITY,
                                                   Error == ERROR_SUCCESS ? Saved : NULL,
                                                   Error == ERROR_SUCCESS ? Size : 0,
                                                   0);
        return Result == CR_SUCCESS || Result == CR_NO_SUCH_VALUE ? ERROR_SUCCESS : ERROR_INVALID_SECURITY_DESCR;
    }

    Result = CM_Get_DevNode_Registry_PropertyW(Instance, CM_DRP_SECURITY, NULL, Saved, &Size, 0);
    if (Result == CR_SUCCESS)
    {
        Error = RegSetValueExW(DeviceKey, SAVED_SECURITY, 0, REG_BINARY, Saved, Size);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)", SDDL_REVISION_1, &Descriptor, &Size))
        return GetLastError();
    Result = CM_Set_DevNode_Registry_PropertyW(Instance, CM_DRP_SECURITY, Descriptor, Size, 0);
    LocalFree(Descriptor);
    return Result == CR_SUCCESS ? ERROR_SUCCESS : ERROR_INVALID_SECURITY_DESCR;
}

static
int
Restart(
    _In_ DEVINST Instance)
{
    CONFIGRET Result;
    DEVINST Parent;

    Result = CM_Query_And_Remove_SubTreeW(Instance, NULL, NULL, 0, CM_REMOVE_NO_RESTART);
    if (Result == CR_SUCCESS)
    {
        CM_Setup_DevNode(Instance, CM_SETUP_DEVNODE_READY);
        if (CM_Get_Parent(&Parent, Instance, 0) == CR_SUCCESS)
            Result = CM_Reenumerate_DevNode(Parent, CM_REENUMERATE_SYNCHRONOUS);
    }
    if (Result != CR_SUCCESS)
    {
        wprintf(L"The device is in use (%lu). The change takes effect after a restart of the system.\n", Result);
        return 2;
    }
    wprintf(L"Done.\n");
    return 0;
}

/* The filters of the device were installed for its own driver, and would sit between the proxy driver and its users */
static
DWORD
ReplaceFilters(
    _In_ HKEY DeviceKey,
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Device,
    _In_ BOOL Take)
{
    static const struct
    {
        DWORD Property;
        PCWSTR SavedName;
    } Lists[] =
    {
        { SPDRP_UPPERFILTERS, L"HypervisorSavedUpperFilters" },
        { SPDRP_LOWERFILTERS, L"HypervisorSavedLowerFilters" }
    };
    WCHAR Filters[1024];
    DWORD Index, Size, Error;

    for (Index = 0; Index < RTL_NUMBER_OF(Lists); Index++)
    {
        Size = sizeof(Filters);
        if (Take)
        {
            RegDeleteValueW(DeviceKey, Lists[Index].SavedName);
            if (!SetupDiGetDeviceRegistryPropertyW(Set, Device, Lists[Index].Property, NULL, (PBYTE)Filters, Size, &Size))
            {
                Error = GetLastError();
                if (Error == ERROR_INVALID_DATA)
                    continue;
                return Error;
            }
            Error = RegSetValueExW(DeviceKey, Lists[Index].SavedName, 0, REG_MULTI_SZ, (PBYTE)Filters, Size);
            if (Error != ERROR_SUCCESS)
                return Error;
            if (!SetupDiSetDeviceRegistryPropertyW(Set, Device, Lists[Index].Property, NULL, 0))
                return GetLastError();
            continue;
        }

        Error = RegQueryValueExW(DeviceKey, Lists[Index].SavedName, NULL, NULL, (PBYTE)Filters, &Size);
        if (Error == ERROR_FILE_NOT_FOUND)
            continue;
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!SetupDiSetDeviceRegistryPropertyW(Set, Device, Lists[Index].Property, (PBYTE)Filters, Size))
            return GetLastError();
        RegDeleteValueW(DeviceKey, Lists[Index].SavedName);
    }
    return ERROR_SUCCESS;
}

/* TODO: the filter drivers of the whole class stay above the proxy driver */
static
int
Assign(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Device,
    _In_ BOOL Take)
{
    WCHAR Service[64], Saved[64] = L"";
    DWORD Size = sizeof(Saved), Error;
    HKEY Key;

    GetText(Set, Device, SPDRP_SERVICE, Service, RTL_NUMBER_OF(Service));
    if ((_wcsicmp(Service, PROXY_SERVICE) == 0) == Take)
    {
        wprintf(L"Nothing to do.\n");
        return 0;
    }
    Key = SetupDiCreateDevRegKeyW(Set, Device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, NULL, NULL);
    if (Key == INVALID_HANDLE_VALUE)
        return Report(L"the settings of the device cannot be opened", GetLastError());
    if (Take)
    {
        Error = RegSetValueExW(Key, SAVED_SERVICE, 0, REG_SZ, (PBYTE)Service, (lstrlenW(Service) + 1) * sizeof(WCHAR));
        if (Error == ERROR_SUCCESS)
            Error = AllowMessages(Key);
        if (Error == ERROR_SUCCESS)
            Error = ReplaceSecurity(Key, Device->DevInst, TRUE);
        if (Error == ERROR_SUCCESS)
            Error = ReplaceFilters(Key, Set, Device, TRUE);
        lstrcpyW(Saved, PROXY_SERVICE);
    }
    else
    {
        Error = RegQueryValueExW(Key, SAVED_SERVICE, NULL, NULL, (PBYTE)Saved, &Size);
        RegDeleteValueW(Key, SAVED_SERVICE);
        if (Error == ERROR_SUCCESS)
            Error = ReplaceSecurity(Key, Device->DevInst, FALSE);
        if (Error == ERROR_SUCCESS)
            Error = ReplaceFilters(Key, Set, Device, FALSE);
    }
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        return Report(L"the settings of the device cannot be changed", Error);
    if (!SetupDiSetDeviceRegistryPropertyW(Set,
                                           Device,
                                           SPDRP_SERVICE,
                                           Saved[0] != 0 ? (PBYTE)Saved : NULL,
                                           Saved[0] != 0 ? (lstrlenW(Saved) + 1) * sizeof(WCHAR) : 0))
    {
        return Report(L"the driver of the device cannot be changed", GetLastError());
    }
    return Restart(Device->DevInst);
}

int
wmain(
    int argc,
    WCHAR *argv[])
{
    SP_DEVINFO_DATA Device;
    HDEVINFO Set;
    int Result;

    if (!(argc == 2 && _wcsicmp(argv[1], L"list") == 0) &&
        !(argc == 3 && (_wcsicmp(argv[1], L"take") == 0 || _wcsicmp(argv[1], L"give") == 0)))
    {
        wprintf(L"hvpci list               shows the PCI devices\n"
                L"hvpci take <instance>    sets a device aside for virtual machines\n"
                L"hvpci give <instance>    gives it back to its own driver\n");
        return 1;
    }
    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (Set == INVALID_HANDLE_VALUE)
        return Report(L"the devices cannot be listed", GetLastError());
    if (argc == 2)
        Result = List(Set);
    else if (!Find(Set, argv[2], &Device))
        Result = Report(L"there is no such device", ERROR_NO_SUCH_DEVINST);
    else
        Result = Assign(Set, &Device, _wcsicmp(argv[1], L"take") == 0);
    SetupDiDestroyDeviceInfoList(Set);
    return Result;
}
