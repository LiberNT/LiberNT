/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The device list of a service holds the devices it filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>

#define LIST_LENGTH 32768

static
BOOL
ListHolds(
    _In_ PCWSTR List,
    _In_ PCWSTR Name)
{
    for (; *List; List += wcslen(List) + 1)
    {
        if (!_wcsicmp(List, Name))
            return TRUE;
    }
    return FALSE;
}

static
BOOL
ServiceHolds(
    _In_ PCWSTR Service,
    _In_ ULONG Flags,
    _In_ PCWSTR InstanceId)
{
    static WCHAR List[LIST_LENGTH];
    ULONG Size = 0;
    CONFIGRET Cr;

    Cr = CM_Get_Device_ID_List_SizeW(&Size, Service, CM_GETIDLIST_FILTER_SERVICE | CM_GETIDLIST_DONOTGENERATE | Flags);
    ok(Cr == CR_SUCCESS, "%ls 0x%lx: size returned %lu\n", Service, Flags, Cr);
    List[0] = List[1] = UNICODE_NULL;
    Cr = CM_Get_Device_ID_ListW(Service, List, ARRAYSIZE(List), CM_GETIDLIST_FILTER_SERVICE | CM_GETIDLIST_DONOTGENERATE | Flags);
    ok(Cr == CR_SUCCESS, "%ls 0x%lx: list returned %lu\n", Service, Flags, Cr);
    if (!ListHolds(List, InstanceId))
        return FALSE;
    ok(Size > wcslen(InstanceId) + 1, "%ls 0x%lx: size %lu\n", Service, Flags, Size);
    return TRUE;
}

static
BOOL
ServiceKeyHolds(
    _In_ PCWSTR Service,
    _In_ PCWSTR InstanceId)
{
    WCHAR Path[MAX_PATH], Name[16], Value[MAX_DEVICE_ID_LEN];
    DWORD Count = 0, Index, Size = sizeof(Count);

    _snwprintf(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%ls\\Enum", Service);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"Count", RRF_RT_REG_DWORD, NULL, &Count, &Size))
        return FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        _snwprintf(Name, ARRAYSIZE(Name), L"%lu", Index);
        Size = sizeof(Value);
        if (!RegGetValueW(HKEY_LOCAL_MACHINE, Path, Name, RRF_RT_REG_SZ, NULL, Value, &Size) && !_wcsicmp(Value, InstanceId))
            return TRUE;
    }
    return FALSE;
}

static
BOOL
DriverRuns(
    _In_ PCWSTR Name)
{
    SERVICE_STATUS Status = { 0 };
    SC_HANDLE Manager, Service;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Manager != NULL, "No service manager, error %lu\n", GetLastError());
    if (Manager == NULL)
        return FALSE;
    Service = OpenServiceW(Manager, Name, SERVICE_QUERY_STATUS);
    if (Service != NULL)
    {
        ok(QueryServiceStatus(Service, &Status), "%ls: no status, error %lu\n", Name, GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
    return Status.dwCurrentState == SERVICE_RUNNING;
}

static
ULONG
CheckFilters(
    _In_ PCWSTR InstanceId,
    _In_ PCWSTR Filters)
{
    WCHAR Upper[MAX_PATH];
    ULONG Checked = 0;

    for (; *Filters; Filters += wcslen(Filters) + 1)
    {
        if (!DriverRuns(Filters))
            continue;
        ok(ServiceHolds(Filters, 0, InstanceId), "%ls: %ls is not in the list\n", Filters, InstanceId);
        ok(ServiceHolds(Filters, CM_GETIDLIST_FILTER_PRESENT, InstanceId), "%ls: %ls is not in the present list\n", Filters, InstanceId);
        ok(ServiceKeyHolds(Filters, InstanceId), "%ls: %ls is not below its key\n", Filters, InstanceId);
        wcscpy(Upper, Filters);
        _wcsupr(Upper);
        ok(ServiceHolds(Upper, CM_GETIDLIST_FILTER_PRESENT, InstanceId), "%ls: %ls is not in the present list\n", Upper, InstanceId);
        Checked++;
    }
    return Checked;
}

static
VOID
TestRunningDevices(VOID)
{
    static const DEVPROPKEY *const Keys[] = { &DEVPKEY_Device_UpperFilters, &DEVPKEY_Device_LowerFilters };
    static const DEVPROPKEY *const ClassKeys[] = { &DEVPKEY_DeviceClass_UpperFilters, &DEVPKEY_DeviceClass_LowerFilters };
    static WCHAR Devices[LIST_LENGTH], Filters[4096];
    ULONG Size, Index, Status, Problem, Device = 0, Class = 0;
    DEVPROPTYPE Type;
    DEVINST Instance;
    PCWSTR Id;
    GUID ClassGuid;
    CONFIGRET Cr;

    Cr = CM_Get_Device_ID_ListW(NULL, Devices, ARRAYSIZE(Devices), CM_GETIDLIST_FILTER_PRESENT);
    ok(Cr == CR_SUCCESS, "device list returned %lu\n", Cr);
    if (Cr != CR_SUCCESS)
        return;
    for (Id = Devices; *Id; Id += wcslen(Id) + 1)
    {
        if (CM_Locate_DevNodeW(&Instance, (DEVINSTID_W)Id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
            CM_Get_DevNode_Status(&Status, &Problem, Instance, 0) != CR_SUCCESS || !(Status & DN_STARTED))
            continue;
        for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
        {
            Size = sizeof(Filters);
            if (CM_Get_DevNode_PropertyW(Instance, Keys[Index], &Type, (PBYTE)Filters, &Size, 0) == CR_SUCCESS)
                Device += CheckFilters(Id, Filters);
        }
        Size = sizeof(ClassGuid);
        if (CM_Get_DevNode_PropertyW(Instance, &DEVPKEY_Device_ClassGuid, &Type, (PBYTE)&ClassGuid, &Size, 0) != CR_SUCCESS)
            continue;
        for (Index = 0; Index < ARRAYSIZE(ClassKeys); Index++)
        {
            Size = sizeof(Filters);
            Cr = CM_Get_Class_PropertyW(&ClassGuid, ClassKeys[Index], &Type, (PBYTE)Filters, &Size, 0);
            ok(Cr == CR_SUCCESS || Cr == CR_NO_SUCH_VALUE, "%ls: the filters of the class returned %lu\n", Id, Cr);
            if (Cr == CR_SUCCESS)
                Class += CheckFilters(Id, Filters);
        }
    }
    trace("%lu filters of devices, %lu filters of classes\n", Device, Class);
    ok(Class != 0, "No device has a class filter\n");
}

static
VOID
TestDeviceNotRunning(VOID)
{
    static const WCHAR Filters[] = L"LiberNTNoSuchFilter\0partmgr\0";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Id[MAX_DEVICE_ID_LEN];
    HDEVINFO Set;
    BOOL Ret;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "No device set, error %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    Ret = SetupDiCreateDeviceInfoW(Set, L"LNTFILTERTEST", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data);
    ok(Ret, "No device, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_UPPERFILTERS, (const BYTE *)Filters, sizeof(Filters)),
           "Filters not set, error %lu\n", GetLastError());
        Ret = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
        ok(Ret, "Device not registered, error %lu\n", GetLastError());
        if (Ret)
        {
            ok(SetupDiGetDeviceInstanceIdW(Set, &Data, Id, ARRAYSIZE(Id), NULL), "No instance ID, error %lu\n", GetLastError());
            ok(ServiceHolds(L"partmgr", 0, Id), "partmgr: %ls is not in the list\n", Id);
            ok(ServiceHolds(L"LiberNTNoSuchFilter", 0, Id), "LiberNTNoSuchFilter: %ls is not in the list\n", Id);
            ok(!ServiceKeyHolds(L"partmgr", Id), "partmgr: %ls is below its key\n", Id);
            ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "Device not removed, error %lu\n", GetLastError());
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(ServiceFilterDrivers)
{
    TestRunningDevices();
    TestDeviceNotRunning();
}
