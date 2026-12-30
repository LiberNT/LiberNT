/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a display adapter start request completes before the miniport's adapter start returns
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>

static const GUID TestClass = {0x4d36e97d, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR AdapterIds[] = L"ROOT\\KMTESTDXGKSTART\0";

typedef struct _INSTALL_CONTEXT
{
    WCHAR InfPath[MAX_PATH];
    BOOL Success;
    DWORD Error;
} INSTALL_CONTEXT, *PINSTALL_CONTEXT;

typedef struct _FIXTURE_EVENTS
{
    HANDLE Entered;
    HANDLE Release;
    HANDLE Returned;
    HANDLE Removed;
    HANDLE Queried;
} FIXTURE_EVENTS, *PFIXTURE_EVENTS;

static DWORD WINAPI InstallThread(PVOID Parameter)
{
    PINSTALL_CONTEXT Context = Parameter;
    BOOL Reboot = FALSE;

    Context->Success = UpdateDriverForPlugAndPlayDevicesW(NULL, AdapterIds, Context->InfPath,
                                                          INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
    Context->Error = GetLastError();
    return 0;
}

static VOID WatchStart(PFIXTURE_EVENTS Events)
{
    DWORD Wait;

    Wait = WaitForSingleObject(Events->Entered, 10000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);
    if (Wait != WAIT_OBJECT_0)
        return;

    /* The device state is queried after the start request completed, while the miniport still holds its start */
    Wait = WaitForSingleObject(Events->Queried, 3000);
    ok(Wait == WAIT_OBJECT_0, "The start request did not complete while the miniport's adapter start ran\n");
    if (Wait == WAIT_OBJECT_0)
        ok_eq_ulong(WaitForSingleObject(Events->Returned, 0), (DWORD)WAIT_TIMEOUT);
    SetEvent(Events->Release);

    Wait = WaitForSingleObject(Events->Returned, 10000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);

    /* The failed adapter start is reported afterwards, and the device is removed */
    Wait = WaitForSingleObject(Events->Removed, 10000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);
}

static DWORD QueryStatus(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value), Type = 0;
    LONG Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\KmtestDxgkStart", Name,
                         RRF_RT_REG_DWORD, &Type, &Value, &Size);
    ok(Error == ERROR_SUCCESS, "The miniport did not record %ls: %ld\n", Name, Error);
    return Value;
}

/* The adapter has no ACPI node, so both requests fail, and for that reason only */
static VOID CheckAcpiRequests(VOID)
{
    DWORD Header = QueryStatus(L"AcpiHeaderStatus");
    DWORD Full = QueryStatus(L"AcpiFullStatus");

    ok(Full != (DWORD)STATUS_INVALID_PARAMETER, "The request with room for an argument was refused\n");
    ok_eq_hex(Header, Full);
}

static VOID CheckProblem(PCWSTR Instance)
{
    DEVINST Device;
    ULONG Status = 0, Problem = 0;
    CONFIGRET Cr;

    Cr = CM_Locate_DevNodeW(&Device, (DEVINSTID_W)Instance, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS)
        return;
    Cr = CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
    ok_eq_ulong(Cr, CR_SUCCESS);
    ok(!(Status & DN_STARTED), "The adapter is still started: status %lx\n", Status);
    ok(Status & DN_HAS_PROBLEM, "The adapter has no problem: status %lx\n", Status);
    ok_eq_ulong(Problem, (ULONG)CM_PROB_FAILED_POST_START);
}

static VOID InstallAndWatch(PINSTALL_CONTEXT Install, PCWSTR Instance, PFIXTURE_EVENTS Events)
{
    HANDLE Thread;
    DWORD Wait;

    /* The install waits for the adapter start, so it runs while this thread watches the start */
    Thread = CreateThread(NULL, 0, InstallThread, Install, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;

    WatchStart(Events);
    SetEvent(Events->Release);

    Wait = WaitForSingleObject(Thread, 30000);
    ok_eq_ulong(Wait, WAIT_OBJECT_0);
    if (Wait == WAIT_OBJECT_0)
    {
        ok(Install->Success, "Installing the fixture failed: %lu\n", Install->Error);
        ok_eq_hex(QueryStatus(L"InitStatus"), 0UL);
        CheckAcpiRequests();
        CheckProblem(Instance);
    }
    CloseHandle(Thread);
}

static BOOL RegisterAdapter(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PWSTR Instance, DWORD InstanceLength)
{
    BOOL Success;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestDxgkStart", &TestClass, L"Kmtest display adapter start fixture",
                                       NULL, DICD_GENERATE_ID, Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)AdapterIds,
                                                sizeof(AdapterIds));
    ok(Success, "Setting hardware ID failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device);
    ok(Success, "Registering the test devnode failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    if (!SetupDiGetDeviceInstanceIdW(Devices, Device, Instance, InstanceLength, NULL))
    {
        ok(FALSE, "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
        Instance[0] = UNICODE_NULL;
    }
    return TRUE;
}

static BOOL LocateInf(PINSTALL_CONTEXT Install)
{
    DWORD Length;
    PWSTR Filename;

    Length = GetModuleFileNameW(NULL, Install->InfPath, RTL_NUMBER_OF(Install->InfPath));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Install->InfPath), "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= RTL_NUMBER_OF(Install->InfPath))
        return FALSE;
    Filename = wcsrchr(Install->InfPath, L'\\');
    if (!Filename ||
        Filename - Install->InfPath + RTL_NUMBER_OF(L"\\kmtest_dxgkasyncstart.inf") > RTL_NUMBER_OF(Install->InfPath))
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_dxgkasyncstart.inf");
    return TRUE;
}

static HANDLE CreateFixtureEvent(PCWSTR Name)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, Name);

    ok(Event != NULL, "Creating %ls failed: %lu\n", Name, GetLastError());
    return Event;
}

START_TEST(DxgkAsyncStart)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    INSTALL_CONTEXT Install;
    FIXTURE_EVENTS Events;
    HDEVINFO Devices;
    BOOL Success;

    ZeroMemory(&Install, sizeof(Install));
    if (!LocateInf(&Install))
        return;

    Events.Entered = CreateFixtureEvent(L"Global\\KmtestDxgkStartEntered");
    Events.Release = CreateFixtureEvent(L"Global\\KmtestDxgkStartRelease");
    Events.Returned = CreateFixtureEvent(L"Global\\KmtestDxgkStartReturned");
    Events.Removed = CreateFixtureEvent(L"Global\\KmtestDxgkStartRemoved");
    Events.Queried = CreateFixtureEvent(L"Global\\KmtestDxgkStartQueried");

    if (Events.Entered && Events.Release && Events.Returned && Events.Removed && Events.Queried)
    {
        Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
        ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
        if (Devices != INVALID_HANDLE_VALUE)
        {
            if (RegisterAdapter(Devices, &Device, Instance, RTL_NUMBER_OF(Instance)))
            {
                InstallAndWatch(&Install, Instance, &Events);

                Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
                ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
            }
            Success = SetupDiDestroyDeviceInfoList(Devices);
            ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
        }
    }

    if (Events.Queried)
        CloseHandle(Events.Queried);
    if (Events.Removed)
        CloseHandle(Events.Removed);
    if (Events.Returned)
        CloseHandle(Events.Returned);
    if (Events.Release)
        CloseHandle(Events.Release);
    if (Events.Entered)
        CloseHandle(Events.Entered);
}
