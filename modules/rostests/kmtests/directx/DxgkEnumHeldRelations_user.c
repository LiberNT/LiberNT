/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that enumerating display devices and their monitors does not wait for a new adapter's bus relations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <wingdi.h>
#include <winuser.h>
#include <winsvc.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include "DxgkEnumHeldRelations.h"

static const GUID TestClass = {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR AdapterIds[] = TEST_ADAPTER_ID L"\0";
static const WCHAR MiniportService[] = L"KmtestDxgkDisplay";
static const WCHAR FilterService[] = L"KmtestDxgkEnumHeldFilter";
static const WCHAR LowerFilters[] = L"KmtestDxgkEnumHeldFilter\0";

typedef struct _FIXTURE_EVENTS
{
    HANDLE Removed;
    HANDLE Queried;
    HANDLE HoldRelations;
    HANDLE RelationsHeld;
    HANDLE ReleaseRelations;
} FIXTURE_EVENTS, *PFIXTURE_EVENTS;

static BOOL LocateDirectory(PWSTR Directory, DWORD DirectoryLength)
{
    DWORD Length;
    PWSTR Filename;

    Length = GetModuleFileNameW(NULL, Directory, DirectoryLength);
    ok(Length != 0 && Length < DirectoryLength, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= DirectoryLength)
        return FALSE;
    Filename = wcsrchr(Directory, L'\\');
    if (!Filename)
        return FALSE;
    *Filename = UNICODE_NULL;
    return TRUE;
}

static BOOL CreateDriverService(SC_HANDLE Manager, PCWSTR Name, PCWSTR Directory, PCWSTR Image)
{
    WCHAR Path[MAX_PATH];
    SC_HANDLE Service;

    if (_snwprintf(Path, RTL_NUMBER_OF(Path), L"\\??\\%ls\\%ls", Directory, Image) < 0)
        return FALSE;
    Path[RTL_NUMBER_OF(Path) - 1] = UNICODE_NULL;
    Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START,
                             SERVICE_ERROR_NORMAL, Path, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "Creating service %ls failed: %lu\n", Name, GetLastError());
    if (!Service)
        return FALSE;
    CloseServiceHandle(Service);
    return TRUE;
}

static VOID DeleteDriverService(SC_HANDLE Manager, PCWSTR Name)
{
    SC_HANDLE Service = OpenServiceW(Manager, Name, DELETE);

    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }
}

static HANDLE CreateFixtureEvent(PCWSTR Name, BOOL Signaled)
{
    HANDLE Event = CreateEventW(NULL, TRUE, Signaled, Name);

    ok(Event != NULL, "Creating %ls failed: %lu\n", Name, GetLastError());
    return Event;
}

static BOOL RegisterAdapter(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PWSTR Instance, DWORD InstanceLength)
{
    BOOL Success;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestDxgkStart", &TestClass, L"Kmtest display adapter",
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

static BOOL BindAndStart(HDEVINFO Devices, PSP_DEVINFO_DATA Device)
{
    DWORD ConfigFlags = 0;
    CONFIGRET Cr;
    BOOL Success;

    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_SERVICE, (const BYTE *)MiniportService,
                                                sizeof(MiniportService));
    ok(Success, "Setting the service failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_LOWERFILTERS, (const BYTE *)LowerFilters,
                                                sizeof(LowerFilters));
    ok(Success, "Setting the lower filter failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_CONFIGFLAGS, (const BYTE *)&ConfigFlags,
                                                sizeof(ConfigFlags));
    ok(Success, "Clearing the config flags failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Cr = CM_Setup_DevNode(Device->DevInst, CM_SETUP_DEVNODE_READY);
    ok_eq_ulong(Cr, CR_SUCCESS);
    return Cr == CR_SUCCESS;
}

static BOOL IsStarted(PCWSTR Instance)
{
    DEVINST Device;
    ULONG Status = 0, Problem = 0;
    CONFIGRET Cr;

    Cr = CM_Locate_DevNodeW(&Device, (DEVINSTID_W)Instance, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS)
        return FALSE;
    Cr = CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
    ok_eq_ulong(Cr, CR_SUCCESS);
    ok(Status & DN_STARTED, "The adapter did not start: status %lx, problem %lu\n", Status, Problem);
    return Cr == CR_SUCCESS && (Status & DN_STARTED);
}

static VOID CheckMonitorDevice(DEVINST Adapter)
{
    WCHAR Instance[MAX_DEVICE_ID_LEN] = L"";
    DEVINST Monitor;
    CONFIGRET Cr;

    Cr = CM_Get_Child(&Monitor, Adapter, 0);
    ok(Cr == CR_SUCCESS, "The test adapter has no child device: %lu\n", Cr);
    if (Cr != CR_SUCCESS)
        return;
    ok_eq_ulong(CM_Get_Device_IDW(Monitor, Instance, RTL_NUMBER_OF(Instance), 0), CR_SUCCESS);
    ok(_wcsnicmp(Instance, L"DISPLAY\\", 8) == 0, "The adapter's child %ls is not a monitor\n", Instance);
}

static BOOL StartEnumeration(PCWSTR Directory, PPROCESS_INFORMATION Child)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH];
    BOOL Success;

    if (_snwprintf(Path, RTL_NUMBER_OF(Path), L"%ls\\dxgkenum_child.exe", Directory) < 0)
        return FALSE;
    Path[RTL_NUMBER_OF(Path) - 1] = UNICODE_NULL;
    Success = CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, Child);
    ok(Success, "Starting %ls failed: %lu\n", Path, GetLastError());
    return Success;
}

/* The bus relations query is free by now, so the child ends by itself; it is ended if it does not. Returns whether it is gone */
static BOOL FinishEnumeration(PPROCESS_INFORMATION Child, DWORD Expected)
{
    DWORD Wait, Result = 0;

    Wait = WaitForSingleObject(Child->hProcess, 30000);
    ok(Wait == WAIT_OBJECT_0, "The enumeration did not end: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Child->hProcess, 0);
        Wait = WaitForSingleObject(Child->hProcess, 10000);
        ok(Wait == WAIT_OBJECT_0, "The enumeration could not be ended: %lu\n", Wait);
    }
    ok(GetExitCodeProcess(Child->hProcess, &Result), "GetExitCodeProcess failed: %lu\n", GetLastError());
    ok((Result & Expected) == Expected, "The enumeration found 0x%lx, expected 0x%lx\n", Result, Expected);
    CloseHandle(Child->hThread);
    CloseHandle(Child->hProcess);
    return Wait == WAIT_OBJECT_0;
}

/* The start completes after the state query; a synchronous enumeration drains what PnP still has queued */
static BOOL WaitForStart(PFIXTURE_EVENTS Events, DEVINST Adapter, PCWSTR Instance)
{
    CONFIGRET Cr;
    DWORD Wait;

    Wait = WaitForSingleObject(Events->Queried, 10000);
    ok(Wait == WAIT_OBJECT_0, "The adapter was not asked for its state: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;
    Cr = CM_Reenumerate_DevNode(Adapter, CM_REENUMERATE_SYNCHRONOUS);
    ok_eq_ulong(Cr, CR_SUCCESS);
    return Cr == CR_SUCCESS && IsStarted(Instance);
}

static VOID EnumerateWhileHeld(PFIXTURE_EVENTS Events, DEVINST Adapter, PCWSTR Directory)
{
    PROCESS_INFORMATION Child;
    BOOL Held, Started = FALSE;

    /* The filter keeps the query that this enumeration of the adapter sends */
    SetEvent(Events->HoldRelations);
    ok_eq_ulong(CM_Reenumerate_DevNode(Adapter, CM_REENUMERATE_ASYNCHRONOUS), CR_SUCCESS);
    Held = WaitForSingleObject(Events->RelationsHeld, 10000) == WAIT_OBJECT_0;
    ok(Held, "The adapter was not asked for its bus relations\n");
    if (Held)
        Started = StartEnumeration(Directory, &Child);
    if (Started)
    {
        ok(WaitForSingleObject(Child.hProcess, 10000) == WAIT_OBJECT_0,
           "Enumerating display devices waited for the new adapter's bus relations\n");
        ok(WaitForSingleObject(Events->RelationsHeld, 0) == WAIT_OBJECT_0, "The query was not held to the end\n");
    }

    ResetEvent(Events->HoldRelations);
    SetEvent(Events->ReleaseRelations);
    if (Started && !FinishEnumeration(&Child, ENUM_FINISHED | ENUM_FOUND_DISPLAYS))
        return;

    /* The released query and a complete one have ended when this returns */
    ok_eq_ulong(CM_Reenumerate_DevNode(Adapter, CM_REENUMERATE_SYNCHRONOUS), CR_SUCCESS);
    if (StartEnumeration(Directory, &Child))
        FinishEnumeration(&Child, ENUM_FINISHED | ENUM_FOUND_DISPLAYS | ENUM_FOUND_ADAPTER);
    CheckMonitorDevice(Adapter);
}

START_TEST(DxgkEnumHeldRelations)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN], Directory[MAX_PATH];
    FIXTURE_EVENTS Events;
    SC_HANDLE Manager;
    HANDLE *Event;
    HDEVINFO Devices;
    BOOL Success, Started;

    if (!LocateDirectory(Directory, RTL_NUMBER_OF(Directory)))
        return;
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    ok(Manager != NULL, "OpenSCManager failed: %lu\n", GetLastError());
    if (!Manager)
        return;
    DeleteDriverService(Manager, MiniportService);
    DeleteDriverService(Manager, FilterService);

    Events.Removed = CreateFixtureEvent(L"Global\\KmtestDxgkDisplayRemoved", FALSE);
    Events.Queried = CreateFixtureEvent(L"Global\\KmtestDxgkStartQueried", FALSE);
    Events.HoldRelations = CreateFixtureEvent(L"Global\\KmtestDxgkHoldRelations", FALSE);
    Events.RelationsHeld = CreateFixtureEvent(L"Global\\KmtestDxgkRelationsHeld", FALSE);
    Events.ReleaseRelations = CreateFixtureEvent(L"Global\\KmtestDxgkReleaseRelations", FALSE);

    if (Events.Removed && Events.Queried && Events.HoldRelations && Events.RelationsHeld && Events.ReleaseRelations &&
        CreateDriverService(Manager, MiniportService, Directory, L"dxgkdisplay_mp.sys") &&
        CreateDriverService(Manager, FilterService, Directory, L"dxgkenumheld_filter.sys"))
    {
        Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
        ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
        if (Devices != INVALID_HANDLE_VALUE)
        {
            if (RegisterAdapter(Devices, &Device, Instance, RTL_NUMBER_OF(Instance)))
            {
                Started = Instance[0] != UNICODE_NULL && BindAndStart(Devices, &Device);
                if (Started && WaitForStart(&Events, Device.DevInst, Instance))
                    EnumerateWhileHeld(&Events, Device.DevInst, Directory);

                Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
                ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
                if (Started)
                    ok_eq_ulong(WaitForSingleObject(Events.Removed, 10000), WAIT_OBJECT_0);
            }
            Success = SetupDiDestroyDeviceInfoList(Devices);
            ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
        }
    }

    DeleteDriverService(Manager, MiniportService);
    DeleteDriverService(Manager, FilterService);
    CloseServiceHandle(Manager);

    for (Event = &Events.Removed; Event <= &Events.ReleaseRelations; Event++)
    {
        if (*Event)
            CloseHandle(*Event);
    }
}
