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
#include <d3dkmthk.h>
#define COBJMACROS
#include <initguid.h>
#include <dxgi1_2.h>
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

typedef NTSTATUS (APIENTRY *PFN_OPEN_ADAPTER)(D3DKMT_OPENADAPTERFROMDEVICENAME *);
typedef NTSTATUS (APIENTRY *PFN_QUERY_ADAPTER_INFO)(const D3DKMT_QUERYADAPTERINFO *);
typedef NTSTATUS (APIENTRY *PFN_CLOSE_ADAPTER)(const D3DKMT_CLOSEADAPTER *);

static const GUID DisplayAdapterInterface = {0x5b45201d, 0xf2f2, 0x4f3b, {0x85, 0xbb, 0x30, 0xff, 0x1f, 0x95, 0x35, 0x99}};
static const GUID DisplayArrivalInterface = {0x1ca05180, 0xa699, 0x450a, {0x9a, 0x0c, 0xde, 0x4f, 0xbe, 0x3d, 0xdd, 0x89}};

static PWSTR GetAdapterInterface(DEVINST Adapter, const GUID *Class)
{
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    ULONG Length = 0;
    PWSTR List;
    CONFIGRET Result;

    Result = CM_Get_Device_IDW(Adapter, InstanceId, RTL_NUMBER_OF(InstanceId), 0);
    ok_eq_ulong(Result, (CONFIGRET)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return NULL;

    ok_eq_ulong(CM_Get_Device_Interface_List_SizeW(&Length, (LPGUID)Class, InstanceId,
                                                   CM_GET_DEVICE_INTERFACE_LIST_PRESENT), CR_SUCCESS);
    ok(Length > 1, "The adapter has no interface of the class\n");
    if (Length <= 1)
        return NULL;
    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (!List)
        return NULL;
    if (CM_Get_Device_Interface_ListW((LPGUID)Class, InstanceId, List, Length,
                                      CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, List);
        return NULL;
    }
    return List;
}

static VOID QueryLeavesDriverCaps(PFN_QUERY_ADAPTER_INFO QueryAdapterInfo, D3DKMT_HANDLE Adapter,
                                  KMTQUERYADAPTERINFOTYPE Type, PVOID Data, UINT Size)
{
    D3DKMT_QUERYADAPTERINFO Query;
    DWORD Before, After;
    NTSTATUS Status;

    RtlZeroMemory(&Query, sizeof(Query));
    Query.hAdapter = Adapter;
    Query.Type = Type;
    Query.pPrivateDriverData = Data;
    Query.PrivateDriverDataSize = Size;
    Before = QueryStep(CAPS_VALUE_QUERIES);
    Status = QueryAdapterInfo(&Query);
    After = QueryStep(CAPS_VALUE_QUERIES);
    ok(Status == STATUS_SUCCESS, "Query type %d returned 0x%08lx\n", Type, Status);
    ok(After == Before, "Query type %d asked the miniport for its caps again: %lu queries before, %lu after\n",
       Type, Before, After);
}

static VOID TestDriverCapsQueries(DEVINST Device)
{
    HMODULE Gdi = LoadLibraryW(L"win32u.dll");
    PFN_OPEN_ADAPTER OpenAdapter;
    PFN_QUERY_ADAPTER_INFO QueryAdapterInfo;
    PFN_CLOSE_ADAPTER CloseAdapter;
    D3DKMT_OPENADAPTERFROMDEVICENAME Open;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_WDDM_1_2_CAPS Caps12;
    D3DKMT_WDDM_1_3_CAPS Caps13;
    PWSTR Interface;
    NTSTATUS Status;

    ok_eq_ulong(QueryStep(CAPS_VALUE_QUERIES), 1UL);
    ok(Gdi != NULL, "Loading win32u failed: %lu\n", GetLastError());
    if (!Gdi)
        return;
    OpenAdapter = (PFN_OPEN_ADAPTER)GetProcAddress(Gdi, "NtGdiDdDDIOpenAdapterFromDeviceName");
    QueryAdapterInfo = (PFN_QUERY_ADAPTER_INFO)GetProcAddress(Gdi, "NtGdiDdDDIQueryAdapterInfo");
    CloseAdapter = (PFN_CLOSE_ADAPTER)GetProcAddress(Gdi, "NtGdiDdDDICloseAdapter");
    ok(OpenAdapter && QueryAdapterInfo && CloseAdapter, "win32u lacks the adapter functions\n");
    Interface = GetAdapterInterface(Device, &DisplayAdapterInterface);
    if (OpenAdapter && CloseAdapter && Interface)
    {
        RtlZeroMemory(&Open, sizeof(Open));
        Open.pDeviceName = Interface;
        Status = OpenAdapter(&Open);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        if (NT_SUCCESS(Status))
        {
            Close.hAdapter = Open.hAdapter;
            CloseAdapter(&Close);
        }
    }
    if (Interface)
        HeapFree(GetProcessHeap(), 0, Interface);
    Interface = GetAdapterInterface(Device, &DisplayArrivalInterface);
    if (OpenAdapter && QueryAdapterInfo && CloseAdapter && Interface)
    {
        RtlZeroMemory(&Open, sizeof(Open));
        Open.pDeviceName = Interface;
        Status = OpenAdapter(&Open);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            QueryLeavesDriverCaps(QueryAdapterInfo, Open.hAdapter, KMTQAITYPE_WDDM_1_2_CAPS, &Caps12, sizeof(Caps12));
            QueryLeavesDriverCaps(QueryAdapterInfo, Open.hAdapter, KMTQAITYPE_WDDM_1_3_CAPS, &Caps13, sizeof(Caps13));
            Close.hAdapter = Open.hAdapter;
            Status = CloseAdapter(&Close);
            ok_eq_hex(Status, STATUS_SUCCESS);
        }
    }
    if (Interface)
        HeapFree(GetProcessHeap(), 0, Interface);
    FreeLibrary(Gdi);
}

static VOID TestDriverCapsRestart(DEVINST Adapter)
{
    ULONG Status = 0, Problem = 0;
    CONFIGRET Result;
    LONG Error;

    Result = CM_Disable_DevNode(Adapter, CM_DISABLE_UI_NOT_OK);
    ok_eq_ulong(Result, (CONFIGRET)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    Result = CM_Get_DevNode_Status(&Status, &Problem, Adapter, 0);
    ok_eq_ulong(Result, (CONFIGRET)CR_SUCCESS);
    if (Result == CR_SUCCESS)
    {
        ok(!(Status & DN_STARTED), "Disabled adapter still started, status %lx\n", Status);
        ok_eq_ulong(Problem, (ULONG)CM_PROB_DISABLED);
    }
    ok_eq_ulong(QueryStep(CAPS_VALUE_QUERIES), 1UL);
    Error = RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, ServiceKey, CAPS_VALUE_QUERIES);
    ok_eq_long(Error, ERROR_SUCCESS);

    Result = CM_Enable_DevNode(Adapter, 0);
    ok_eq_ulong(Result, (CONFIGRET)CR_SUCCESS);
    if (Result != CR_SUCCESS)
        return;

    CheckStarted(Adapter);
    TestDriverCapsQueries(Adapter);
}

typedef HRESULT (WINAPI *PFN_CREATE_FACTORY)(REFIID, void **);

static VOID QueryAdapterType(PFN_QUERY_ADAPTER_INFO QueryAdapterInfo, D3DKMT_HANDLE Adapter,
                             KMTQUERYADAPTERINFOTYPE Type, D3DKMT_ADAPTERTYPE *AdapterType)
{
    D3DKMT_QUERYADAPTERINFO Query;

    RtlZeroMemory(AdapterType, sizeof(*AdapterType));
    RtlZeroMemory(&Query, sizeof(Query));
    Query.hAdapter = Adapter;
    Query.Type = Type;
    Query.pPrivateDriverData = AdapterType;
    Query.PrivateDriverDataSize = sizeof(*AdapterType);
    ok_eq_hex(QueryAdapterInfo(&Query), STATUS_SUCCESS);
}

/* DXGI lists the display with the identity of the basic renderer, ahead of the renderer itself */
static VOID TestDisplayOnlyDxgi(const LUID *Display)
{
    UINT Index, DisplayIndex = MAXUINT, RenderIndex = MAXUINT;
    PFN_CREATE_FACTORY CreateFactory;
    IDXGIFactory1 *Factory = NULL;
    DXGI_ADAPTER_DESC1 Desc;
    IDXGIAdapter1 *Adapter;
    IDXGIOutput *Output;
    HMODULE Dxgi;
    HRESULT Result;

    Dxgi = LoadLibraryW(L"dxgi.dll");
    ok(Dxgi != NULL, "Loading dxgi failed: %lu\n", GetLastError());
    if (!Dxgi)
        return;
    CreateFactory = (PFN_CREATE_FACTORY)GetProcAddress(Dxgi, "CreateDXGIFactory1");
    Result = CreateFactory ? CreateFactory(&IID_IDXGIFactory1, (void **)&Factory) : E_NOINTERFACE;
    ok_eq_hex(Result, S_OK);
    for (Index = 0; Factory && IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter) == S_OK; ++Index)
    {
        Result = IDXGIAdapter1_GetDesc1(Adapter, &Desc);
        ok_eq_hex(Result, S_OK);
        trace("DXGI adapter %u: LUID %08lx:%08lx, %04x:%04x, flags %x\n", Index, Desc.AdapterLuid.HighPart,
              Desc.AdapterLuid.LowPart, Desc.VendorId, Desc.DeviceId, Desc.Flags);
        if (RtlEqualMemory(&Desc.AdapterLuid, Display, sizeof(*Display)))
        {
            DisplayIndex = Index;
            ok_eq_hex(Desc.VendorId, 0x1414U);
            ok_eq_hex(Desc.DeviceId, 0x8cU);
            ok_eq_hex(Desc.Flags, 0U);
        }
        else if (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        {
            RenderIndex = Index;
            Output = NULL;
            Result = IDXGIAdapter1_EnumOutputs(Adapter, 0, &Output);
            ok_eq_hex(Result, DXGI_ERROR_NOT_FOUND);
            if (Output)
                IDXGIOutput_Release(Output);
        }
        IDXGIAdapter1_Release(Adapter);
    }
    ok(DisplayIndex != MAXUINT, "DXGI does not list the display-only adapter\n");
    ok(RenderIndex != MAXUINT, "DXGI does not list the basic renderer\n");
    ok(DisplayIndex < RenderIndex, "The display is adapter %u, the renderer adapter %u\n", DisplayIndex, RenderIndex);
    if (Factory)
        IDXGIFactory1_Release(Factory);
    FreeLibrary(Dxgi);
}

static VOID TestDisplayOnlyRender(DEVINST Device)
{
    HMODULE Gdi = LoadLibraryW(L"win32u.dll");
    PFN_OPEN_ADAPTER OpenAdapter;
    PFN_QUERY_ADAPTER_INFO QueryAdapterInfo;
    PFN_CLOSE_ADAPTER CloseAdapter;
    D3DKMT_OPENADAPTERFROMDEVICENAME Open;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_ADAPTERTYPE Type;
    PWSTR Interface;
    NTSTATUS Status;

    ok(Gdi != NULL, "Loading win32u failed: %lu\n", GetLastError());
    if (!Gdi)
        return;
    OpenAdapter = (PFN_OPEN_ADAPTER)GetProcAddress(Gdi, "NtGdiDdDDIOpenAdapterFromDeviceName");
    QueryAdapterInfo = (PFN_QUERY_ADAPTER_INFO)GetProcAddress(Gdi, "NtGdiDdDDIQueryAdapterInfo");
    CloseAdapter = (PFN_CLOSE_ADAPTER)GetProcAddress(Gdi, "NtGdiDdDDICloseAdapter");
    ok(OpenAdapter && QueryAdapterInfo && CloseAdapter, "win32u lacks the adapter functions\n");
    Interface = GetAdapterInterface(Device, &DisplayArrivalInterface);
    if (OpenAdapter && QueryAdapterInfo && CloseAdapter && Interface)
    {
        RtlZeroMemory(&Open, sizeof(Open));
        Open.pDeviceName = Interface;
        Status = OpenAdapter(&Open);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            QueryAdapterType(QueryAdapterInfo, Open.hAdapter, KMTQAITYPE_ADAPTERTYPE, &Type);
            ok(Type.DisplaySupported && !Type.RenderSupported, "Display-only adapter type %x\n", Type.Value);
            QueryAdapterType(QueryAdapterInfo, Open.hAdapter, KMTQAITYPE_ADAPTERTYPE_RENDER, &Type);
            ok(Type.RenderSupported && Type.SoftwareDevice, "Type of the adapter that renders for it %x\n", Type.Value);
            TestDisplayOnlyDxgi(&Open.AdapterLuid);
            Close.hAdapter = Open.hAdapter;
            ok_eq_hex(CloseAdapter(&Close), STATUS_SUCCESS);
        }
    }
    if (Interface)
        HeapFree(GetProcessHeap(), 0, Interface);
    FreeLibrary(Gdi);
}

typedef VOID (*PFN_ADAPTER_TEST)(DEVINST Adapter);

static VOID TestDriverCaps(DEVINST Adapter)
{
    TestDriverCapsQueries(Adapter);
    TestDriverCapsRestart(Adapter);
}

static VOID RunOnAdapter(PFN_ADAPTER_TEST Test)
{
    static SP_DEVINFO_DATA Device;
    static REMOVE_CONTEXT Remove;
    BOOL Removed = TRUE;
    SC_HANDLE Manager;
    HDEVINFO Devices;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    ok(Manager != NULL, "OpenSCManager failed: %lu\n", GetLastError());
    if (!Manager)
        return;
    Device.cbSize = sizeof(Device);
    DeleteMiniportService(Manager);
    Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices != INVALID_HANDLE_VALUE && CreateMiniportService(Manager, 0) && RegisterAdapter(Devices, &Device))
    {
        if (BindAndStart(Devices, &Device))
        {
            CheckStarted(Device.DevInst);
            Test(Device.DevInst);
        }
        Remove.Devices = Devices;
        Remove.Device = &Device;
        Removed = RemoveAdapter(&Remove);
    }
    if (Devices != INVALID_HANDLE_VALUE && Removed)
        SetupDiDestroyDeviceInfoList(Devices);
    DeleteMiniportService(Manager);
    CloseServiceHandle(Manager);
}

START_TEST(DxgkDriverCapsOnce)
{
    RunOnAdapter(TestDriverCaps);
}

START_TEST(DxgkDisplayOnlyRender)
{
    RunOnAdapter(TestDisplayOnlyRender);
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
