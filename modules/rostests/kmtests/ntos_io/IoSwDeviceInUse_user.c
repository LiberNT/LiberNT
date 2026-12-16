/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a software device created again while its removed predecessor is still open gets one
 *              device node, which starts once the predecessor's last handle is closed
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <initguid.h>

DEFINE_GUID(GUID_KMTEST_SWDEVICE_INUSE, 0x765f3e7f, 0x1406, 0x49c6, 0xb7, 0x44, 0x3e, 0x98, 0x67, 0xf2, 0x99, 0xa8);

#define TEST_ENUMERATOR L"KmtestSwDevInUse"
#define TEST_INSTANCE   L"InUse0001"
#define TEST_DEVICE_ID  L"SWD\\" TEST_ENUMERATOR L"\\" TEST_INSTANCE

static const WCHAR HardwareIds[] = L"KMTESTSWDEVINUSE\0";
static const WCHAR ServiceKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestSwDevInUse";
static const PCWSTR Values[] = { L"Adds", L"Starts", L"Surprises", L"Removes", L"Opens", L"InterfaceFailures" };

typedef struct _CREATE_RESULT
{
    HANDLE Event;
    HRESULT Result;
} CREATE_RESULT, *PCREATE_RESULT;

static DWORD ReadValue(PCWSTR Name)
{
    DWORD Value = 0, Size = sizeof(Value), Type = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)&Value, &Size) != ERROR_SUCCESS || Type != REG_DWORD)
        Value = 0;
    RegCloseKey(Key);
    return Value;
}

static BOOL WaitValueFor(PCWSTR Name, DWORD Expected, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    while (ReadValue(Name) < Expected)
    {
        if (GetTickCount() - Start > Timeout)
            return FALSE;
        Sleep(10);
    }
    return TRUE;
}

static BOOL WaitValue(PCWSTR Name, DWORD Expected)
{
    return WaitValueFor(Name, Expected, 15000);
}

static VOID WINAPI CreateCallback(HSWDEVICE Device, HRESULT CreateResult, PVOID Context, PCWSTR InstanceId)
{
    PCREATE_RESULT Result = Context;

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(InstanceId);
    Result->Result = CreateResult;
    SetEvent(Result->Event);
}

static HRESULT CreateDevice(PCREATE_RESULT Result, HSWDEVICE *Device)
{
    SW_DEVICE_CREATE_INFO Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.pszInstanceId = TEST_INSTANCE;
    Info.pszzHardwareIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"Kmtest software device in use";
    ResetEvent(Result->Event);
    Result->Result = E_PENDING;
    *Device = NULL;
    return SwDeviceCreate(TEST_ENUMERATOR, L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, Result, Device);
}

static ULONG CountRootChildren(VOID)
{
    WCHAR Id[MAX_DEVICE_ID_LEN];
    DEVINST Root, Child, Next;
    ULONG Found = 0, Steps;

    if (CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS ||
        CM_Get_Child(&Child, Root, 0) != CR_SUCCESS)
        return 0;
    for (Steps = 0; Steps < 4096; Steps++)
    {
        if (CM_Get_Device_IDW(Child, Id, RTL_NUMBER_OF(Id), 0) == CR_SUCCESS && !_wcsicmp(Id, TEST_DEVICE_ID))
            Found++;
        if (CM_Get_Sibling(&Next, Child, 0) != CR_SUCCESS || Next == Child)
            break;
        Child = Next;
    }
    return Found;
}

static HANDLE OpenInterfaceFor(DWORD Access, DWORD Flags)
{
    BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + MAX_PATH * sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    HANDLE File = INVALID_HANDLE_VALUE;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(&GUID_KMTEST_SWDEVICE_INUSE, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Devices == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    if (SetupDiEnumDeviceInterfaces(Devices, NULL, &GUID_KMTEST_SWDEVICE_INUSE, 0, &Interface))
    {
        Detail->cbSize = sizeof(*Detail);
        if (SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, sizeof(Buffer), NULL, NULL))
            File = CreateFileW(Detail->DevicePath, Access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                               Flags, NULL);
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return File;
}

static HANDLE OpenInterface(VOID)
{
    return OpenInterfaceFor(0, 0);
}

static BOOL WaitForInterface(HANDLE *File)
{
    DWORD Start = GetTickCount();

    while ((*File = OpenInterface()) == INVALID_HANDLE_VALUE)
    {
        if (GetTickCount() - Start > 15000)
            return FALSE;
        Sleep(50);
    }
    return TRUE;
}

static BOOL WaitChildren(ULONG Expected)
{
    DWORD Start = GetTickCount();

    while (CountRootChildren() != Expected)
    {
        if (GetTickCount() - Start > 15000)
            return FALSE;
        Sleep(50);
    }
    return TRUE;
}

static VOID CheckStarted(VOID)
{
    ULONG Status, Problem;
    DEVINST DevInst;
    CONFIGRET cr;

    cr = CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_NORMAL);
    ok(cr == CR_SUCCESS, "The device is not present: %lu\n", cr);
    if (cr != CR_SUCCESS)
        return;
    cr = CM_Get_DevNode_Status(&Status, &Problem, DevInst, 0);
    ok(cr == CR_SUCCESS && (Status & DN_STARTED) && !(Status & DN_HAS_PROBLEM),
       "Device status %lu: 0x%08lx, problem %lu\n", cr, Status, Problem);
}

static VOID Uninstall(VOID)
{
    DEVINST DevInst;

    if (CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
        CM_Uninstall_DevNode(DevInst, 0);
}

START_TEST(IoSwDeviceInUse)
{
    CREATE_RESULT First = { 0 }, Second = { 0 };
    HSWDEVICE Device = NULL, Again = NULL;
    HANDLE File = INVALID_HANDLE_VALUE;
    WCHAR InfPath[MAX_PATH];
    PWSTR Filename;
    DWORD Length, Wait;
    BOOL Reboot = FALSE, Success;
    HRESULT hr;
    HKEY Key;
    ULONG Index;

    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    ok(Length != 0 && Length < RTL_NUMBER_OF(InfPath), "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= RTL_NUMBER_OF(InfPath))
        return;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_swdinuse.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "INF path is too long\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_swdinuse.inf");

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Values); Index++)
            RegDeleteValueW(Key, Values[Index]);
        RegCloseKey(Key);
    }
    Uninstall();

    First.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Second.Event = CreateEventW(NULL, TRUE, FALSE, NULL);

    hr = CreateDevice(&First, &Device);
    ok(hr == S_OK, "SwDeviceCreate: 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;
    ok(WaitForSingleObject(First.Event, 15000) == WAIT_OBJECT_0, "No creation callback\n");

    if (!WaitValueFor(L"Starts", 1, 5000))
    {
        Success = UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareIds, InfPath,
                                                     INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
        ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
        if (!Success)
            goto Cleanup;
        ok(WaitValue(L"Starts", 1), "The device did not start\n");
    }
    ok_eq_ulong(ReadValue(L"Adds"), 1UL);
    ok(WaitForInterface(&File), "The device interface could not be opened: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    CheckStarted();

    SwDeviceClose(Device);
    Device = NULL;
    ok(WaitValue(L"Surprises", 1), "The open device was not surprise-removed\n");
    Sleep(500);
    ok_eq_ulong(ReadValue(L"Removes"), 0UL);

    hr = CreateDevice(&Second, &Again);
    ok(hr == S_OK, "SwDeviceCreate while the removed device is open: 0x%08lx\n", hr);
    Wait = WaitForSingleObject(Second.Event, 15000);
    ok(Wait == WAIT_OBJECT_0, "No creation callback while the removed device is open\n");
    ok(Second.Result == S_OK, "Creation result while the removed device is open: 0x%08lx\n", Second.Result);
    ok(WaitValue(L"Starts", 2), "The device created again did not start while the removed one is open\n");
    ok_eq_ulong(ReadValue(L"Adds"), 2UL);
    ok_eq_ulong(ReadValue(L"Removes"), 0UL);
    ok_eq_ulong(CountRootChildren(), 1UL);
    CheckStarted();

    CloseHandle(File);
    File = INVALID_HANDLE_VALUE;
    ok(WaitValue(L"Removes", 1), "The removed device was not removed after its last close\n");
    Sleep(500);
    ok_eq_ulong(ReadValue(L"Removes"), 1UL);
    ok_eq_ulong(ReadValue(L"Adds"), 2UL);
    ok_eq_ulong(ReadValue(L"InterfaceFailures"), 0UL);
    ok_eq_ulong(CountRootChildren(), 1UL);
    CheckStarted();

Cleanup:
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Again != NULL)
    {
        SwDeviceClose(Again);
        ok(WaitValue(L"Removes", 2), "The device created again was not removed\n");
    }
    if (Device != NULL)
        SwDeviceClose(Device);
    ok(WaitChildren(0), "%lu device nodes after the last close\n", CountRootChildren());
    Uninstall();
    CloseHandle(First.Event);
    CloseHandle(Second.Event);
}

static BOOL StartFixture(PCREATE_RESULT Created, HSWDEVICE *Device)
{
    WCHAR InfPath[MAX_PATH];
    PWSTR Filename;
    DWORD Length;
    BOOL Reboot = FALSE;
    HRESULT hr;
    HKEY Key;
    ULONG Index;

    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = (Length && Length < RTL_NUMBER_OF(InfPath)) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_swdinuse.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "Cannot locate the fixture INF next to kmtest.exe\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_swdinuse.inf");

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Values); Index++)
            RegDeleteValueW(Key, Values[Index]);
        RegCloseKey(Key);
    }
    Uninstall();

    hr = CreateDevice(Created, Device);
    ok(hr == S_OK, "SwDeviceCreate: 0x%08lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    ok(WaitForSingleObject(Created->Event, 15000) == WAIT_OBJECT_0, "No creation callback\n");
    if (WaitValueFor(L"Starts", 1, 5000))
        return TRUE;
    if (!UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareIds, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE,
                                            &Reboot))
    {
        ok(FALSE, "Installing the fixture failed: %lu\n", GetLastError());
        return FALSE;
    }
    ok(WaitValue(L"Starts", 1), "The device did not start\n");
    return TRUE;
}

static VOID RemoveOpenDevice(VOID)
{
    SP_DEVINSTALL_PARAMS_W Params = { sizeof(Params) };
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    DEVINST DevInst;
    HDEVINFO Set;
    BOOL Result;

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    Result = SetupDiOpenDeviceInfoW(Set, TEST_DEVICE_ID, NULL, 0, &Data);
    ok(Result, "SetupDiOpenDeviceInfo: %lu\n", GetLastError());
    if (Result)
    {
        SetLastError(0xdeadbeef);
        Result = SetupDiRemoveDevice(Set, &Data);
        ok(Result, "Removing the open device failed: %lu\n", GetLastError());
        ok_eq_ulong(Data.DevInst, 0UL);
        ok(SetupDiGetDeviceInstallParamsW(Set, &Data, &Params), "SetupDiGetDeviceInstallParams: %lu\n", GetLastError());
        ok(Params.Flags & DI_NEEDREBOOT, "A removal the open handle vetoed did not ask for a restart: 0x%08lx\n",
           Params.Flags);
        ok_eq_ulong(CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_PHANTOM),
                    (ULONG)CR_NO_SUCH_DEVNODE);
        ok_eq_ulong(ReadValue(L"Removes"), 0UL);
    }
    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(IoSwDeviceRemoveInUse)
{
    CREATE_RESULT Created = { 0 };
    HSWDEVICE Device = NULL;
    HANDLE File = INVALID_HANDLE_VALUE;

    Created.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (StartFixture(&Created, &Device))
    {
        ok(WaitForInterface(&File), "The device interface could not be opened: %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
            RemoveOpenDevice();
    }
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Device != NULL)
        SwDeviceClose(Device);
    ok(WaitChildren(0), "%lu device nodes after the last close\n", CountRootChildren());
    Uninstall();
    CloseHandle(Created.Event);
}

static BOOL PublishedInf(PWSTR Path, DWORD Capacity)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Name[MAX_PATH];
    DWORD Size = sizeof(Name) - sizeof(WCHAR), Type = 0;
    LONG Error = ERROR_FILE_NOT_FOUND;
    HDEVINFO Set;
    HKEY Key;
    UINT Length;

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(Name, sizeof(Name));
    if (SetupDiOpenDeviceInfoW(Set, TEST_DEVICE_ID, NULL, 0, &Data))
    {
        Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        if (Key != INVALID_HANDLE_VALUE)
        {
            Error = RegQueryValueExW(Key, L"InfPath", NULL, &Type, (BYTE *)Name, &Size);
            RegCloseKey(Key);
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    if (Error != ERROR_SUCCESS || Type != REG_SZ || !Name[0])
        return FALSE;
    Length = GetSystemWindowsDirectoryW(Path, Capacity);
    return Length && Length + 5 + wcslen(Name) < Capacity && wcscat(wcscat(Path, L"\\inf\\"), Name);
}

START_TEST(IoSwDeviceUninstallInUse)
{
    CREATE_RESULT Created = { 0 };
    HSWDEVICE Device = NULL;
    HANDLE File = INVALID_HANDLE_VALUE;
    WCHAR InfPath[MAX_PATH];
    BOOL Reboot = FALSE, Result;
    DEVINST DevInst;

    Created.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (StartFixture(&Created, &Device))
    {
        ok(WaitForInterface(&File), "The device interface could not be opened: %lu\n", GetLastError());
        ok(PublishedInf(InfPath, RTL_NUMBER_OF(InfPath)), "The fixture has no published INF\n");
        if (File != INVALID_HANDLE_VALUE && PublishedInf(InfPath, RTL_NUMBER_OF(InfPath)))
        {
            Result = DiUninstallDriverW(NULL, InfPath, 0, &Reboot);
            ok(Result, "Uninstalling the driver of the open device failed: %lu\n", GetLastError());
            ok(Reboot, "Uninstalling the driver of the open device did not ask for a restart\n");
            ok_eq_ulong(CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_PHANTOM),
                        (ULONG)CR_NO_SUCH_DEVNODE);
            ok_eq_ulong(ReadValue(L"Removes"), 0UL);
        }
    }
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Device != NULL)
        SwDeviceClose(Device);
    ok(WaitChildren(0), "%lu device nodes after the last close\n", CountRootChildren());
    Uninstall();
    CloseHandle(Created.Event);
}

typedef struct _PENDING_READ
{
    HANDLE Closed;
    HANDLE Exit;
    OVERLAPPED Overlapped;
    BYTE Buffer[16];
    DWORD Error;
    BOOL Pending;
} PENDING_READ, *PPENDING_READ;

static DWORD WINAPI PendingReadThread(PVOID Parameter)
{
    PPENDING_READ Read = Parameter;
    HANDLE File;

    File = OpenInterfaceFor(GENERIC_READ, FILE_FLAG_OVERLAPPED);
    if (File == INVALID_HANDLE_VALUE)
    {
        Read->Error = GetLastError();
        SetEvent(Read->Closed);
        return 0;
    }
    Read->Pending = !ReadFile(File, Read->Buffer, sizeof(Read->Buffer), NULL, &Read->Overlapped);
    Read->Error = GetLastError();
    Read->Pending = Read->Pending && Read->Error == ERROR_IO_PENDING;
    CloseHandle(File);
    SetEvent(Read->Closed);
    WaitForSingleObject(Read->Exit, INFINITE);
    return 0;
}

/* The read the fixture keeps after its handle is closed is ended by the exit of the thread that issued it */
START_TEST(IoSwDeviceQueryRemoveClosed)
{
    CREATE_RESULT Created = { 0 };
    PENDING_READ Read = { 0 };
    HSWDEVICE Device = NULL;
    HANDLE Thread = NULL;
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    DEVINST DevInst;
    CONFIGRET cr;

    Created.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Read.Closed = CreateEventW(NULL, TRUE, FALSE, NULL);
    Read.Exit = CreateEventW(NULL, TRUE, FALSE, NULL);
    Read.Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!StartFixture(&Created, &Device))
        goto Cleanup;

    Thread = CreateThread(NULL, 0, PendingReadThread, &Read, 0, NULL);
    ok(Thread != NULL, "CreateThread: %lu\n", GetLastError());
    if (Thread == NULL)
        goto Cleanup;
    ok(WaitForSingleObject(Read.Closed, 15000) == WAIT_OBJECT_0, "The reading thread did not close its handle\n");
    ok(Read.Pending, "The read did not stay pending: %lu\n", Read.Error);
    if (!Read.Pending)
        goto Cleanup;
    ok(WaitForSingleObject(Read.Overlapped.hEvent, 0) == WAIT_TIMEOUT, "The read ended when its handle closed\n");

    cr = CM_Locate_DevNodeW(&DevInst, (DEVINSTID_W)TEST_DEVICE_ID, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(cr, (ULONG)CR_SUCCESS);
    if (cr != CR_SUCCESS)
        goto Cleanup;
    VetoType = PNP_VetoTypeUnknown;
    VetoName[0] = UNICODE_NULL;
    cr = CM_Query_And_Remove_SubTreeW(DevInst, &VetoType, VetoName, RTL_NUMBER_OF(VetoName),
                                      CM_REMOVE_UI_NOT_OK | CM_REMOVE_NO_RESTART);
    ok_eq_ulong(cr, (ULONG)CR_REMOVE_VETOED);
    ok_eq_int(VetoType, PNP_VetoOutstandingOpen);
    ok(!_wcsicmp(VetoName, TEST_DEVICE_ID), "Veto name '%ls'\n", VetoName);
    ok_eq_ulong(ReadValue(L"Removes"), 0UL);
    CheckStarted();

Cleanup:
    if (Thread != NULL)
    {
        SetEvent(Read.Exit);
        ok(WaitForSingleObject(Thread, 15000) == WAIT_OBJECT_0, "The reading thread did not end\n");
        CloseHandle(Thread);
        if (Read.Pending)
            ok(WaitForSingleObject(Read.Overlapped.hEvent, 0) == WAIT_OBJECT_0, "The read did not end with its thread\n");
    }
    if (Device != NULL)
        SwDeviceClose(Device);
    ok(WaitChildren(0), "%lu device nodes after the last close\n", CountRootChildren());
    Uninstall();
    CloseHandle(Read.Overlapped.hEvent);
    CloseHandle(Read.Exit);
    CloseHandle(Read.Closed);
    CloseHandle(Created.Event);
}
