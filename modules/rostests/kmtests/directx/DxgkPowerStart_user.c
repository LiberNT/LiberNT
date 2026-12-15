/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a display miniport is told when its power components are managed, and can then switch them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <winsvc.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include "DxgkPowerStart.h"

static const GUID TestClass = {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR AdapterIds[] = L"ROOT\\KMTESTDXGKPOWER\0";
static const WCHAR MiniportService[] = L"KmtestDxgkDisplay";
static const WCHAR ServiceKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestDxgkDisplay";

static BOOL LocateMiniport(PWSTR Path, DWORD PathLength)
{
    WCHAR Module[MAX_PATH];
    DWORD Length;
    PWSTR Filename;

    Length = GetModuleFileNameW(NULL, Module, RTL_NUMBER_OF(Module));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Module), "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= RTL_NUMBER_OF(Module))
        return FALSE;
    Filename = wcsrchr(Module, L'\\');
    if (!Filename)
        return FALSE;
    *Filename = UNICODE_NULL;
    if (_snwprintf(Path, PathLength, L"\\??\\%ls\\dxgkdisplay_mp.sys", Module) < 0)
        return FALSE;
    Path[PathLength - 1] = UNICODE_NULL;
    return TRUE;
}

static VOID DeleteMiniportService(SC_HANDLE Manager)
{
    SC_HANDLE Service = OpenServiceW(Manager, MiniportService, DELETE);

    if (Service)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }
}

static BOOL CreateMiniportService(SC_HANDLE Manager, DWORD Request)
{
    WCHAR Path[MAX_PATH];
    SC_HANDLE Service;
    LONG Error;

    if (!LocateMiniport(Path, RTL_NUMBER_OF(Path)))
        return FALSE;
    Service = CreateServiceW(Manager, MiniportService, MiniportService, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                             SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, Path, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "Creating the miniport service failed: %lu\n", GetLastError());
    if (!Service)
        return FALSE;
    CloseServiceHandle(Service);

    Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, ServiceKey, POWER_VALUE_REQUEST, REG_DWORD, &Request, sizeof(Request));
    ok_eq_long(Error, ERROR_SUCCESS);
    return Error == ERROR_SUCCESS;
}

static BOOL RegisterAdapter(HDEVINFO Devices, PSP_DEVINFO_DATA Device)
{
    BOOL Success;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestDxgkPower", &TestClass, L"Kmtest display adapter", NULL,
                                       DICD_GENERATE_ID, Device);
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
    return Success;
}

static BOOL BindAndStart(HDEVINFO Devices, PSP_DEVINFO_DATA Device)
{
    DWORD ConfigFlags = 0;
    BOOL Success;

    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_SERVICE, (const BYTE *)MiniportService,
                                                sizeof(MiniportService));
    ok(Success, "Setting the service failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_CONFIGFLAGS, (const BYTE *)&ConfigFlags,
                                                sizeof(ConfigFlags));
    ok(Success, "Clearing the config flags failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    ok_eq_ulong(CM_Setup_DevNode(Device->DevInst, CM_SETUP_DEVNODE_READY), CR_SUCCESS);
    return TRUE;
}

static VOID CheckStarted(DEVINST Adapter)
{
    ULONG Status = 0, Problem = 0;

    ok_eq_ulong(CM_Reenumerate_DevNode(Adapter, CM_REENUMERATE_SYNCHRONOUS), CR_SUCCESS);
    ok_eq_ulong(CM_Get_DevNode_Status(&Status, &Problem, Adapter, 0), CR_SUCCESS);
    ok(Status & DN_STARTED, "The adapter did not start: status %lx, problem %lu\n", Status, Problem);
}

static DWORD QueryStep(PCWSTR Name)
{
    DWORD Value = 0, Size = sizeof(Value);

    RegGetValueW(HKEY_LOCAL_MACHINE, ServiceKey, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size);
    return Value;
}

typedef struct _REMOVE_CONTEXT
{
    HDEVINFO Devices;
    PSP_DEVINFO_DATA Device;
    BOOL Success;
    DWORD Error;
} REMOVE_CONTEXT, *PREMOVE_CONTEXT;

static DWORD WINAPI RemoveThread(PVOID Parameter)
{
    PREMOVE_CONTEXT Context = Parameter;

    Context->Success = SetupDiCallClassInstaller(DIF_REMOVE, Context->Devices, Context->Device);
    Context->Error = GetLastError();
    return 0;
}

/* Returns whether the removal ended, so that nothing it uses is freed while it still runs */
static BOOL RemoveAdapter(PREMOVE_CONTEXT Context)
{
    HANDLE Thread = CreateThread(NULL, 0, RemoveThread, Context, 0, NULL);
    DWORD Wait;

    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return FALSE;
    Wait = WaitForSingleObject(Thread, 10000);
    ok(Wait == WAIT_OBJECT_0, "Removing the adapter did not end: %lu\n", Wait);
    CloseHandle(Thread);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;
    ok(Context->Success, "Removing the test devnode failed: %lu\n", Context->Error);
    return TRUE;
}

/* Returns whether the fixture is gone and another round can run */
static BOOL TestRequest(SC_HANDLE Manager, DWORD Request)
{
    static SP_DEVINFO_DATA Device;
    static REMOVE_CONTEXT Remove;
    BOOL Removed = TRUE;
    HDEVINFO Devices;
    HANDLE Shared;

    trace("Request %lu\n", Request);
    Device.cbSize = sizeof(Device);
    DeleteMiniportService(Manager);
    Shared = CreateEventW(NULL, TRUE, FALSE, L"Global\\" POWER_EVENT_SHARED);
    ok(Shared != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());

    if (Shared && Devices != INVALID_HANDLE_VALUE && CreateMiniportService(Manager, Request) && RegisterAdapter(Devices, &Device))
    {
        if (BindAndStart(Devices, &Device))
        {
            /* The idle component is switched off, and on again only when the miniport asks for it */
            ok_eq_ulong(WaitForSingleObject(Shared, 10000), WAIT_OBJECT_0);
            ok_eq_ulong(QueryStep(POWER_VALUE_PREPARE), 1UL);
            ok_eq_ulong(QueryStep(POWER_VALUE_STARTED), 2UL);
            CheckStarted(Device.DevInst);
        }
        Remove.Devices = Devices;
        Remove.Device = &Device;
        Removed = RemoveAdapter(&Remove);
    }

    if (Devices != INVALID_HANDLE_VALUE && Removed)
        SetupDiDestroyDeviceInfoList(Devices);
    if (Shared)
        CloseHandle(Shared);
    DeleteMiniportService(Manager);
    return Removed;
}

START_TEST(DxgkPowerStart)
{
    SC_HANDLE Manager;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    ok(Manager != NULL, "OpenSCManager failed: %lu\n", GetLastError());
    if (!Manager)
        return;
    if (TestRequest(Manager, POWER_REQUEST_ACTIVATE))
        TestRequest(Manager, POWER_REQUEST_LEAVE);
    CloseServiceHandle(Manager);
}
