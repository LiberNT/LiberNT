/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the mouse and keyboard class drivers send their port device no disconnect request on
 *              removal and nothing once the removal has been passed down
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#include <swdevice.h>
#include <strsafe.h>
#include "IoClassRemove.h"

static const GUID MouseClass = {0x4d36e96f, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR HardwareIds[] = L"ROOT\\KMTESTMOUREMOVE\0";
static const WCHAR KeyboardIds[] = L"KMTESTKBDREMOVE\0";

typedef struct _FIXTURE
{
    HANDLE Started;
    HANDLE Removed;
    HANDLE Control;
} FIXTURE, *PFIXTURE;

static HANDLE CreateFixtureEvent(PCWSTR Service, PCWSTR Suffix)
{
    WCHAR Name[96];
    HANDLE Event;

    StringCchPrintfW(Name, RTL_NUMBER_OF(Name), L"Global\\%s%s", Service, Suffix);
    Event = CreateEventW(NULL, TRUE, FALSE, Name);
    ok(Event != NULL, "Creating the event %ls failed: %lu\n", Name, GetLastError());
    return Event;
}

static VOID CloseFixture(PFIXTURE Fixture)
{
    if (Fixture->Control != INVALID_HANDLE_VALUE)
        CloseHandle(Fixture->Control);
    if (Fixture->Started)
        CloseHandle(Fixture->Started);
    if (Fixture->Removed)
        CloseHandle(Fixture->Removed);
}

static BOOL PrepareFixture(PCWSTR Service, PCWSTR InfName, PWSTR InfPath, DWORD Capacity, PFIXTURE Fixture)
{
    PWSTR Filename;
    DWORD Length;

    Fixture->Control = INVALID_HANDLE_VALUE;
    Fixture->Started = NULL;
    Fixture->Removed = NULL;
    Length = GetModuleFileNameW(NULL, InfPath, Capacity);
    ok(Length != 0 && Length < Capacity, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= Capacity)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + 2 + wcslen(InfName) > Capacity)
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, InfName);

    Fixture->Started = CreateFixtureEvent(Service, CLASS_REMOVE_STARTED);
    Fixture->Removed = CreateFixtureEvent(Service, CLASS_REMOVE_REMOVED);
    if (Fixture->Started && Fixture->Removed)
        return TRUE;
    CloseFixture(Fixture);
    return FALSE;
}

static BOOL QueryFixture(PFIXTURE Fixture, PCLASS_REMOVE_COUNTS Counts)
{
    DWORD Returned = 0;
    BOOL Success;

    Success = DeviceIoControl(Fixture->Control, IOCTL_CLASS_REMOVE_QUERY, NULL, 0, Counts, sizeof(*Counts), &Returned,
                              NULL);
    ok(Success, "Reading the counts failed: %lu\n", GetLastError());
    ok(!Success || Returned == sizeof(*Counts), "Read %lu bytes of counts\n", Returned);
    return Success && Returned == sizeof(*Counts);
}

/* The control device stays open from the start to the release, so the counts cannot be those of another device */
static BOOL OpenFixture(PCWSTR Service, PFIXTURE Fixture)
{
    CLASS_REMOVE_COUNTS Counts;
    WCHAR Path[64];
    DWORD Wait;

    Wait = WaitForSingleObject(Fixture->Started, 60000);
    ok(Wait == WAIT_OBJECT_0, "The device did not start: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;
    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"\\\\.\\%s", Service);
    Fixture->Control = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Fixture->Control != INVALID_HANDLE_VALUE, "Opening the fixture failed: %lu\n", GetLastError());
    if (Fixture->Control == INVALID_HANDLE_VALUE)
        return FALSE;
    if (QueryFixture(Fixture, &Counts))
    {
        ok(Counts.Starts == 1, "The device was started %lu times\n", Counts.Starts);
        ok(Counts.Removals == 0, "The device was removed %lu times too early\n", Counts.Removals);
        ok(Counts.Attached, "The class driver is not attached\n");
    }
    return TRUE;
}

static VOID CheckRemoval(PFIXTURE Fixture)
{
    CLASS_REMOVE_COUNTS Counts;
    DWORD Wait, Returned;
    BOOL Success;

    Wait = WaitForSingleObject(Fixture->Removed, 60000);
    ok(Wait == WAIT_OBJECT_0, "The device was not removed: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        return;
    if (QueryFixture(Fixture, &Counts))
    {
        ok(Counts.Removals == 1, "The device was removed %lu times\n", Counts.Removals);
        ok(Counts.Connects == 1, "The class driver connected %lu times\n", Counts.Connects);
        ok(Counts.Disconnects == 0, "The class driver sent %lu disconnect requests\n", Counts.Disconnects);
        ok(Counts.RequestsAfterRemove == 0, "The class driver sent %lu requests after the removal\n",
           Counts.RequestsAfterRemove);
        ok(!Counts.Attached, "The class driver did not detach from the fixture\n");
    }
    Success = DeviceIoControl(Fixture->Control, IOCTL_CLASS_REMOVE_RELEASE, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Success, "Releasing the fixture failed: %lu\n", GetLastError());
}

START_TEST(IoClassRemove)
{
    HDEVINFO Devices;
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR InfPath[MAX_PATH];
    FIXTURE Fixture;
    BOOL Success, Reboot = FALSE, Registered = FALSE, Opened = FALSE;

    if (!PrepareFixture(CLASS_REMOVE_MOUSE, L"kmtest_mouremove.inf", InfPath, RTL_NUMBER_OF(InfPath), &Fixture))
        return;

    Devices = SetupDiCreateDeviceInfoList(&MouseClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
    {
        CloseFixture(&Fixture);
        return;
    }
    Success = SetupDiCreateDeviceInfoW(Devices, CLASS_REMOVE_MOUSE, &MouseClass, L"Kmtest mouse class removal fixture",
                                       NULL, DICD_GENERATE_ID, &Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (!Success)
        goto Cleanup;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, &Device, SPDRP_HARDWAREID, (const BYTE *)HardwareIds,
                                                sizeof(HardwareIds));
    ok(Success, "Setting the hardware ID failed: %lu\n", GetLastError());
    if (!Success)
        goto Cleanup;
    Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, &Device);
    ok(Success, "Registering the devnode failed: %lu\n", GetLastError());
    if (!Success)
        goto Cleanup;
    Registered = TRUE;

    Success = UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareIds, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE,
                                                 &Reboot);
    ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
    Opened = Success && OpenFixture(CLASS_REMOVE_MOUSE, &Fixture);

    Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    ok(Success, "Removing the devnode failed: %lu\n", GetLastError());
    Registered = !Success;

Cleanup:
    if (Registered)
    {
        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    }
    if (Opened)
        CheckRemoval(&Fixture);
    CloseFixture(&Fixture);
    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}

static VOID WINAPI CreateCallback(HSWDEVICE Device, HRESULT CreateResult, PVOID Context, PCWSTR InstanceId)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(InstanceId);
    ok(CreateResult == S_OK, "Creating the keyboard failed: 0x%08lx\n", CreateResult);
    SetEvent(Context);
}

static BOOL FindKeyboard(PDEVINST DevInst)
{
    WCHAR DeviceId[] = L"SWD\\" CLASS_REMOVE_KEYBOARD L"\\0";

    return CM_Locate_DevNodeW(DevInst, DeviceId, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS;
}

static VOID UninstallKeyboard(VOID)
{
    DEVINST DevInst;

    if (FindKeyboard(&DevInst))
        CM_Uninstall_DevNode(DevInst, 0);
}

/* Without its package the next run has to install the driver again, like the first one */
static VOID RemoveKeyboardPackage(VOID)
{
    WCHAR InfName[MAX_PATH];
    ULONG Size = sizeof(InfName);
    DEVPROPTYPE Type;
    DEVINST DevInst;
    CONFIGRET Result = CR_NO_SUCH_DEVNODE;
    BOOL Success;

    if (FindKeyboard(&DevInst))
        Result = CM_Get_DevNode_PropertyW(DevInst, &DEVPKEY_Device_DriverInfPath, &Type, (PBYTE)InfName, &Size, 0);
    ok(Result == CR_SUCCESS, "The name of the driver package is missing: %lu\n", Result);
    UninstallKeyboard();
    if (Result != CR_SUCCESS)
        return;
    Success = SetupUninstallOEMInfW(InfName, SUOI_FORCEDELETE, NULL);
    ok(Success, "Removing the driver package %ls failed: %lu\n", InfName, GetLastError());
}

/* Windows 11 refuses DIF_REMOVE for a keyboard, so its bus takes the device away */
START_TEST(IoKeyboardRemove)
{
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    WCHAR InfPath[MAX_PATH];
    HSWDEVICE Device = NULL;
    FIXTURE Fixture;
    BOOL Success, Reboot = FALSE, Opened;
    HANDLE Created;
    HRESULT Result;
    DWORD Wait;

    if (!PrepareFixture(CLASS_REMOVE_KEYBOARD, L"kmtest_kbdremove.inf", InfPath, RTL_NUMBER_OF(InfPath), &Fixture))
        return;
    UninstallKeyboard();
    Created = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Created != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (!Created)
    {
        CloseFixture(&Fixture);
        return;
    }

    Info.pszInstanceId = L"0";
    Info.pszzHardwareIds = KeyboardIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"Kmtest keyboard class removal fixture";
    Result = SwDeviceCreate(CLASS_REMOVE_KEYBOARD, L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, Created, &Device);
    ok(Result == S_OK, "SwDeviceCreate failed: 0x%08lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Wait = WaitForSingleObject(Created, 60000);
        ok(Wait == WAIT_OBJECT_0, "No creation callback: %lu\n", Wait);
        Success = UpdateDriverForPlugAndPlayDevicesW(NULL, KeyboardIds, InfPath,
                                                     INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
        ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
        Opened = Success && OpenFixture(CLASS_REMOVE_KEYBOARD, &Fixture);
        SwDeviceClose(Device);
        if (Opened)
            CheckRemoval(&Fixture);
        if (Success)
            RemoveKeyboardPackage();
        else
            UninstallKeyboard();
    }
    CloseHandle(Created);
    CloseFixture(&Fixture);
}
