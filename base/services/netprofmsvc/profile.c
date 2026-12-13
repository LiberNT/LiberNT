/*
 * PROJECT:     LiberNT Network List Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Records a profile for every network the computer connects to
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "netprofmsvc.h"
#include <initguid.h>
#include <libernt/netlist.h>

#define GUID_CHARS 39

static SRWLOCK ProfileLock = SRWLOCK_INIT;
static GUID *ConnectedIds;
static ULONG ConnectedCount;
static HANDLE InterfaceChange;
static HANDLE AddressChange;

static
ULONG
QueryAdapters(
    _Outptr_result_maybenull_ PIP_ADAPTER_ADDRESSES *Adapters)
{
    ULONG Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG Error = ERROR_BUFFER_OVERFLOW, Size = 4096;

    *Adapters = NULL;
    while (Error == ERROR_BUFFER_OVERFLOW)
    {
        free(*Adapters);
        *Adapters = malloc(Size);
        if (!*Adapters)
            return ERROR_NOT_ENOUGH_MEMORY;
        Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, *Adapters, &Size);
    }
    if (Error == ERROR_SUCCESS)
        return ERROR_SUCCESS;

    free(*Adapters);
    *Adapters = NULL;
    return Error == ERROR_NO_DATA ? ERROR_SUCCESS : Error;
}

static
BOOL
QueryConnectedNetwork(
    _In_ const IP_ADAPTER_ADDRESSES *Adapter,
    _Out_ GUID *Id)
{
    if (Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || !Adapter->FirstUnicastAddress)
        return FALSE;
    return ConvertInterfaceLuidToGuid(&Adapter->Luid, Id) == NO_ERROR;
}

static
BOOL
IsKnownConnected(
    _In_ const GUID *Id)
{
    ULONG i;

    for (i = 0; i < ConnectedCount; i++)
    {
        if (IsEqualGUID(&ConnectedIds[i], Id))
            return TRUE;
    }
    return FALSE;
}

static
BOOL
IsNameUsed(
    _In_ HKEY Profiles,
    _In_ PCWSTR Name)
{
    WCHAR Subkey[MAX_PATH], Value[256];
    DWORD i, Length, Size;

    for (i = 0; ; i++)
    {
        Length = ARRAYSIZE(Subkey);
        if (RegEnumKeyExW(Profiles, i, Subkey, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            return FALSE;
        Size = sizeof(Value);
        if (RegGetValueW(Profiles, Subkey, L"ProfileName", RRF_RT_REG_SZ, NULL, Value, &Size) == ERROR_SUCCESS &&
            !_wcsicmp(Value, Name))
        {
            return TRUE;
        }
    }
}

static
LONG
SetDefaultString(
    _In_ HKEY Profile,
    _In_ PCWSTR Value,
    _In_ PCWSTR Data)
{
    if (RegQueryValueExW(Profile, Value, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    return RegSetValueExW(Profile, Value, 0, REG_SZ, (const BYTE *)Data, (DWORD)(wcslen(Data) + 1) * sizeof(WCHAR));
}

static
LONG
SetDefaultDword(
    _In_ HKEY Profile,
    _In_ PCWSTR Value,
    _In_ DWORD Data)
{
    if (RegQueryValueExW(Profile, Value, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
        return ERROR_SUCCESS;
    return RegSetValueExW(Profile, Value, 0, REG_DWORD, (const BYTE *)&Data, sizeof(Data));
}

static
LONG
WriteNewProfile(
    _In_ HKEY Profiles,
    _In_ HKEY Profile,
    _In_ ULONG IfType)
{
    WCHAR Name[32] = NETLIST_DEFAULT_NAME;
    ULONG i;
    LONG Error;

    for (i = 2; IsNameUsed(Profiles, Name); i++)
        swprintf(Name, ARRAYSIZE(Name), L"%ls %lu", NETLIST_DEFAULT_NAME, i);

    Error = SetDefaultString(Profile, L"ProfileName", Name);
    if (Error == ERROR_SUCCESS)
        Error = SetDefaultString(Profile, L"Description", Name);
    if (Error == ERROR_SUCCESS)
        Error = SetDefaultDword(Profile, L"Managed", 0);
    if (Error == ERROR_SUCCESS)
        Error = SetDefaultDword(Profile, L"Category", 0);
    if (Error == ERROR_SUCCESS)
        Error = SetDefaultDword(Profile, L"NameType", IfType);
    return Error;
}

static
LONG
RecordConnection(
    _In_ HKEY Profiles,
    _In_ const GUID *Id,
    _In_ ULONG IfType)
{
    WCHAR Subkey[GUID_CHARS];
    SYSTEMTIME Now;
    HKEY Profile;
    BOOL New;
    LONG Error;

    /* TODO: identify the network by its gateway and DNS suffix (NetworkList\Signatures), not by its adapter */
    StringFromGUID2(Id, Subkey, ARRAYSIZE(Subkey));
    Error = RegCreateKeyExW(Profiles, Subkey, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Profile, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;

    GetLocalTime(&Now);
    New = RegQueryValueExW(Profile, NETLIST_CREATED, NULL, NULL, NULL, NULL) != ERROR_SUCCESS;
    if (New)
        Error = WriteNewProfile(Profiles, Profile, IfType);
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Profile, NETLIST_LAST_CONNECTED, 0, REG_BINARY, (const BYTE *)&Now, sizeof(Now));
    if (Error == ERROR_SUCCESS && New)
        Error = RegSetValueExW(Profile, NETLIST_CREATED, 0, REG_BINARY, (const BYTE *)&Now, sizeof(Now));

    RegCloseKey(Profile);
    return Error;
}

static
VOID
UpdateProfilesLocked(
    _In_ HKEY Profiles,
    _In_opt_ const IP_ADAPTER_ADDRESSES *Adapters)
{
    const IP_ADAPTER_ADDRESSES *Adapter;
    ULONG AdapterCount = 0, Count = 0;
    GUID *Ids, Id;
    LONG Error;

    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
        AdapterCount++;
    Ids = malloc((AdapterCount + 1) * sizeof(*Ids));
    if (!Ids)
        return;

    for (Adapter = Adapters; Adapter; Adapter = Adapter->Next)
    {
        if (!QueryConnectedNetwork(Adapter, &Id))
            continue;
        if (!IsKnownConnected(&Id))
        {
            Error = RecordConnection(Profiles, &Id, Adapter->IfType);
            if (Error != ERROR_SUCCESS)
            {
                DPRINT1("Failed to record a network connection, error %ld\n", Error);
                continue;
            }
        }
        ASSERT(Count < AdapterCount);
        Ids[Count++] = Id;
    }

    free(ConnectedIds);
    ConnectedIds = Ids;
    ConnectedCount = Count;
}

static
DWORD
UpdateProfiles(VOID)
{
    PIP_ADAPTER_ADDRESSES Adapters;
    HKEY Profiles;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, NETLIST_PROFILES_KEY, 0, NULL, 0,
                            KEY_ENUMERATE_SUB_KEYS | KEY_CREATE_SUB_KEY | KEY_QUERY_VALUE, NULL, &Profiles, NULL);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Failed to open the network profiles, error %ld\n", Error);
        return Error;
    }

    AcquireSRWLockExclusive(&ProfileLock);
    Error = QueryAdapters(&Adapters);
    if (Error == ERROR_SUCCESS)
        UpdateProfilesLocked(Profiles, Adapters);
    else
        DPRINT1("Failed to list the network adapters, error %ld\n", Error);
    ReleaseSRWLockExclusive(&ProfileLock);

    free(Adapters);
    RegCloseKey(Profiles);
    return ERROR_SUCCESS;
}

static
VOID
WINAPI
InterfaceChanged(
    _In_ PVOID Context,
    _In_opt_ PMIB_IPINTERFACE_ROW Row,
    _In_ MIB_NOTIFICATION_TYPE Type)
{
    UpdateProfiles();
}

static
VOID
WINAPI
AddressChanged(
    _In_ PVOID Context,
    _In_opt_ PMIB_UNICASTIPADDRESS_ROW Row,
    _In_ MIB_NOTIFICATION_TYPE Type)
{
    UpdateProfiles();
}

DWORD
ProfileStartWatch(VOID)
{
    DWORD Error;

    Error = NotifyIpInterfaceChange(AF_UNSPEC, InterfaceChanged, NULL, FALSE, &InterfaceChange);
    if (Error == NO_ERROR)
        Error = NotifyUnicastIpAddressChange(AF_UNSPEC, AddressChanged, NULL, FALSE, &AddressChange);
    if (Error == NO_ERROR)
        Error = UpdateProfiles();
    if (Error != NO_ERROR)
        ProfileStopWatch();
    return Error;
}

VOID
ProfileStopWatch(VOID)
{
    if (InterfaceChange)
        CancelMibChangeNotify2(InterfaceChange);
    if (AddressChange)
        CancelMibChangeNotify2(AddressChange);
    InterfaceChange = NULL;
    AddressChange = NULL;

    AcquireSRWLockExclusive(&ProfileLock);
    free(ConnectedIds);
    ConnectedIds = NULL;
    ConnectedCount = 0;
    ReleaseSRWLockExclusive(&ProfileLock);
}
