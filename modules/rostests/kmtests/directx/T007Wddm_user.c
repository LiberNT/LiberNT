/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loads a full (non-DOD) miniport declaring the 0xF000 family base
 *              through the real DxgkInitialize against the live dxgkrnl and
 *              proves the interface-version allow-list no longer rejects it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <string.h>
#include <d3dkmthk.h>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif
#ifndef STATUS_PROCEDURE_NOT_FOUND
#define STATUS_PROCEDURE_NOT_FOUND ((NTSTATUS)0xC000007AL)
#endif

/* Number of adapter entries to probe (primary + the test fixture + a few). */
#define T007_MAX_ADAPTERS 8

/* Display class: the WDDM miniport binds the same way as BasicDisplay. */
static const GUID DisplayClass = {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR AdapterIds[] = L"ROOT\\KMTESTT007WDDM\0";
static const PCWSTR ServiceKey = L"SYSTEM\\CurrentControlSet\\Services\\KmtestT007Wddm";

/* STATUS_REVISION_MISMATCH, the value DxgkInitialize returned before the
 * miniport allow-list admitted 0xF000. */
#define REVISION_MISMATCH_LITERAL (0xC0000028UL)

static DWORD QueryStatus(PCWSTR Name, PBOOL Present)
{
    DWORD Value = 0, Size = sizeof(Value), Type = 0;
    LONG Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, ServiceKey, Name, RRF_RT_REG_DWORD, &Type, &Value, &Size);
    if (Present)
        *Present = (Error == ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS && Value == 0)
        Value = 0;
    return Value;
}

static BOOL LocateInf(PWSTR InfPath, DWORD Length)
{
    PWSTR Filename;

    if (GetModuleFileNameW(NULL, InfPath, Length) == 0)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_t007wddm.inf") > (LONG_PTR)Length)
        return FALSE;
    wcscpy(Filename + 1, L"kmtest_t007wddm.inf");
    return TRUE;
}

static BOOL RegisterAdapter(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PWSTR Instance, DWORD InstanceLength)
{
    if (!SetupDiCreateDeviceInfoW(Devices, L"KmtestT007Wddm", &DisplayClass,
                                  L"Kmtest full WDDM 3.0 interface version fixture", NULL, DICD_GENERATE_ID, Device))
    {
        ok(FALSE, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (!SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)AdapterIds,
                                           sizeof(AdapterIds)))
    {
        ok(FALSE, "Setting hardware ID failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (!SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device))
    {
        ok(FALSE, "Registering the test devnode failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (!SetupDiGetDeviceInstanceIdW(Devices, Device, Instance, InstanceLength, NULL))
    {
        ok(FALSE, "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
        Instance[0] = UNICODE_NULL;
    }
    return TRUE;
}

typedef NTSTATUS (APIENTRY *KMT_CALL)(void *);

static FARPROC T007KmtProc(const char *Name)
{
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll");

    return Gdi32 ? GetProcAddress(Gdi32, Name) : NULL;
}

static NTSTATUS T007KmtCall(const char *Name, void *Arguments)
{
    KMT_CALL Call = (KMT_CALL)T007KmtProc(Name);

    return Call ? Call(Arguments) : STATUS_PROCEDURE_NOT_FOUND;
}

/*
 * Drive a real submit through D3DKMTSubmitCommand, which the kernel dispatches to
 * DxgkDdiSubmitCommandVirtual (d3dkmt.c:11917/11966), not the classic
 * DxgkDdiSubmitCommand. A synthetic KMD-only adapter has no programmed root page
 * table, so DxgkGpuVaPageTableReady (gpuva.c:6005) is false; the kernel lets the
 * submit through only when BOTH the context and the submit carry NullRendering
 * (d3dkmt.c:11999/12001). A real DOD such as BasicDisplay rejects this chain
 * before reaching our miniport, so the fixture's MpSubmitCommandVirtual bumps
 * SubmitCount only for the test adapter. Defensive: every step is traced and any
 * failure is skipped, never fatal to the already-proven gate-6 assertions. The
 * D3DKMT entry points are resolved from gdi32.dll at runtime (appsmoke idiom), so
 * the fixture carries no static import against the unvalidated user chain.
 */
static void TrySubmitOnAdapter(LUID AdapterLuid)
{
    D3DKMT_OPENADAPTERFROMLUID Open;
    D3DKMT_CREATEDEVICE CreateDevice;
    D3DKMT_CREATEALLOCATION CreateAllocation;
    D3DKMT_CREATECONTEXTVIRTUAL CreateContext;
    D3DKMT_SUBMITCOMMAND Submit;
    NTSTATUS Status;

    memset(&Open, 0, sizeof(Open));
    Open.AdapterLuid = AdapterLuid;
    Status = T007KmtCall("D3DKMTOpenAdapterFromLuid", &Open);
    if (!NT_SUCCESS(Status))
    {
        trace("T007: OpenAdapterFromLuid failed 0x%08lx\n", Status);
        return;
    }

    memset(&CreateDevice, 0, sizeof(CreateDevice));
    CreateDevice.hAdapter = Open.hAdapter;
    Status = T007KmtCall("D3DKMTCreateDevice", &CreateDevice);
    if (!NT_SUCCESS(Status))
    {
        trace("T007: CreateDevice failed 0x%08lx\n", Status);
        return;
    }

    /* Optional: a null submit needs no allocation body (NumAllocations=0). */
    memset(&CreateAllocation, 0, sizeof(CreateAllocation));
    CreateAllocation.hDevice = CreateDevice.hDevice;
    CreateAllocation.NumAllocations = 0;
    Status = T007KmtCall("D3DKMTCreateAllocation", &CreateAllocation);
    trace("T007: CreateAllocation 0x%08lx (optional)\n", Status);

    memset(&CreateContext, 0, sizeof(CreateContext));
    CreateContext.hDevice = CreateDevice.hDevice;
    CreateContext.Flags.NullRendering = 1;
    Status = T007KmtCall("D3DKMTCreateContextVirtual", &CreateContext);
    if (!NT_SUCCESS(Status))
    {
        trace("T007: CreateContextVirtual(NullRendering) failed 0x%08lx\n", Status);
        return;
    }

    memset(&Submit, 0, sizeof(Submit));
    Submit.Commands = 0x40;                 /* Commands != 0 required (d3dkmt.c:11941) */
    Submit.CommandLength = 4;               /* CommandLength != 0 required (d3dkmt.c:11929) */
    Submit.Flags.NullRendering = 1;         /* both flags required to pass the GpuVa gate */
    Submit.BroadcastContextCount = 1;       /* exactly one, non-zero (d3dkmt.c:11929) */
    Submit.BroadcastContext[0] = CreateContext.hContext;
    Status = T007KmtCall("D3DKMTSubmitCommand", &Submit);
    trace("T007: SubmitCommand 0x%08lx\n", Status);
}

static void RunNullRenderingSubmitChain(void)
{
    D3DKMT_ENUMADAPTERS2 Enum;
    D3DKMT_ADAPTERINFO Adapters[T007_MAX_ADAPTERS];
    NTSTATUS Status;
    ULONG Index;

    memset(&Enum, 0, sizeof(Enum));
    Enum.NumAdapters = T007_MAX_ADAPTERS;
    Enum.pAdapters = Adapters;
    Status = T007KmtCall("D3DKMTEnumAdapters2", &Enum);
    if (!NT_SUCCESS(Status))
    {
        trace("T007: EnumAdapters2 failed 0x%08lx\n", Status);
        return;
    }
    trace("T007: enumerated %lu adapters; attempting null-rendering virtual submit\n", Enum.NumAdapters);
    for (Index = 0; Index < Enum.NumAdapters; Index++)
        TrySubmitOnAdapter(Adapters[Index].AdapterLuid);
}

START_TEST(T007Wddm)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    WCHAR InfPath[MAX_PATH];
    HDEVINFO Devices;
    BOOL Reboot = FALSE, Success, Present;
    DWORD InitStatus, DeclaredVersion, CapsQueries, Submits, Presents, Error;

    if (!LocateInf(InfPath, RTL_NUMBER_OF(InfPath)))
    {
        ok(FALSE, "Cannot locate kmtest_t007wddm.inf next to kmtest.exe\n");
        return;
    }

    Devices = SetupDiCreateDeviceInfoList(&DisplayClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    if (!RegisterAdapter(Devices, &Device, Instance, RTL_NUMBER_OF(Instance)))
    {
        SetupDiDestroyDeviceInfoList(Devices);
        return;
    }

    /* Install and start: dxgkrnl loads the miniport and DriverEntry calls the
     * real DxgkInitialize with the 0xF000 family base. */
    Success = UpdateDriverForPlugAndPlayDevicesW(NULL, AdapterIds, InfPath,
                                                 INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
    Error = GetLastError();
    ok(Success, "Installing the 0xF000 fixture failed: %lu\n", Error);

    /* The decisive gate-6 claim: the live handshake accepted 0xF000, so the
     * revision mismatch that displib used to raise before the kernel is gone. */
    InitStatus = QueryStatus(L"InitStatus", &Present);
    ok(Present, "The miniport did not record its DxgkInitialize status (driver never loaded?)\n");
    ok(InitStatus != REVISION_MISMATCH_LITERAL,
       "DxgkInitialize(0xF000) still returns STATUS_REVISION_MISMATCH: the allow-list fix is not in effect\n");
    ok_eq_hex(InitStatus, 0UL);

    DeclaredVersion = QueryStatus(L"DeclaredVersion", &Present);
    ok(Present, "The miniport did not record its declared version\n");
    ok_eq_hex(DeclaredVersion, 0xF000UL);

    /* Reached the adapter topology (StartDevice + DRIVERCAPS query). Reported as
     * a lead: caps follow a successful start; their count is informational. */
    CapsQueries = QueryStatus(L"DriverCapsQueries", &Present);
    trace("DriverCapsQueries reached %lu (Present=%d)\n", CapsQueries, Present);

    /* Drive a real D3DKMTSubmitCommand; only the fixture adapter reaches
     * MpSubmitCommandVirtual, so this is what turns SubmitCount>0 on. */
    RunNullRenderingSubmitChain();

    Submits = QueryStatus(L"SubmitCount", &Present);
    ok(Present && Submits > 0,
       "The fixture never saw a virtual submit (SubmitCount=%lu, Present=%d)\n", Submits, Present);

    /* Present parity is a separate gate: the adapter does not expose
     * DXGKMDT_OPS::DxgkDdiPresent to the scheduler without a committed VidPn/monitor,
     * so the in-guest present count is informational; the dispatch is proven
     * host-native instead (see the t007 host-tests file). */
    Presents = QueryStatus(L"PresentCount", &Present);
    trace("SubmitCount=%lu PresentCount=%lu (present parity is a separate gate)\n", Submits, Presents);

    SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    SetupDiDestroyDeviceInfoList(Devices);
}
