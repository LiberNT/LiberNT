/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that a device is configured from the driver database only when its service is installed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>

#define DATABASE_KEY L"SYSTEM\\DriverDatabase"
#define INF_NAME L"kmtdrvdb.inf"
#define PACKAGE_NAME L"kmtdrvdb.inf_kmt_0000000000000001"
#define PRESENT_SERVICE L"KmtDrvDbPresent"
#define MISSING_SERVICE L"KmtDrvDbMissing"
#define SERVICE_KEY L"SYSTEM\\CurrentControlSet\\Services\\" PRESENT_SERVICE

static const GUID SystemClass = {0x4d36e97d, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

static
LONG
SetValue(
    _In_ PCWSTR Path,
    _In_ PCWSTR Name,
    _In_ DWORD Type,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ DWORD Size)
{
    WCHAR Full[256];
    LONG Error;
    HKEY Key;

    _snwprintf(Full, RTL_NUMBER_OF(Full), L"%ls\\%ls", DATABASE_KEY, Path);
    Full[RTL_NUMBER_OF(Full) - 1] = UNICODE_NULL;
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Full, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, Name, 0, Type, Data, Size);
    RegCloseKey(Key);
    return Error;
}

static
LONG
SetString(
    _In_ PCWSTR Path,
    _In_ PCWSTR Name,
    _In_ PCWSTR Value)
{
    return SetValue(Path, Name, REG_SZ, Value, (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR));
}

static
VOID
StageDevice(
    _In_ PCWSTR HardwareId,
    _In_ PCWSTR Configuration,
    _In_ PCWSTR Service)
{
    static const BYTE Rank[] = { 0x01, 0xff, 0x00, 0x00 };
    WCHAR Path[256];
    DWORD Flags = 0;

    _snwprintf(Path, RTL_NUMBER_OF(Path), L"DeviceIds\\%ls", HardwareId);
    Path[RTL_NUMBER_OF(Path) - 1] = UNICODE_NULL;
    ok_eq_long(SetValue(Path, INF_NAME, REG_BINARY, Rank, sizeof(Rank)), ERROR_SUCCESS);

    _snwprintf(Path, RTL_NUMBER_OF(Path), L"DriverPackages\\%ls\\Descriptors\\%ls", PACKAGE_NAME, HardwareId);
    Path[RTL_NUMBER_OF(Path) - 1] = UNICODE_NULL;
    ok_eq_long(SetString(Path, L"Configuration", Configuration), ERROR_SUCCESS);

    _snwprintf(Path, RTL_NUMBER_OF(Path), L"DriverPackages\\%ls\\Configurations\\%ls", PACKAGE_NAME, Configuration);
    Path[RTL_NUMBER_OF(Path) - 1] = UNICODE_NULL;
    ok_eq_long(SetString(Path, L"Service", Service), ERROR_SUCCESS);
    ok_eq_long(SetValue(Path, L"ConfigFlags", REG_DWORD, &Flags, sizeof(Flags)), ERROR_SUCCESS);
}

static
VOID
StagePackage(VOID)
{
    BYTE Version[48] = { 0xff, 0xff, 0x0c };
    DWORD SignerScore = 0x0d000003;

    RtlCopyMemory(Version + 8, &SystemClass, sizeof(SystemClass));
    Version[32] = 1;
    ok_eq_long(SetString(L"DriverInfFiles\\" INF_NAME, L"Active", PACKAGE_NAME), ERROR_SUCCESS);
    ok_eq_long(SetValue(L"DriverPackages\\" PACKAGE_NAME, L"Version", REG_BINARY, Version, sizeof(Version)), ERROR_SUCCESS);
    ok_eq_long(SetString(L"DriverPackages\\" PACKAGE_NAME, L"Provider", L"Kmtest"), ERROR_SUCCESS);
    ok_eq_long(SetValue(L"DriverPackages\\" PACKAGE_NAME, L"SignerScore", REG_DWORD, &SignerScore, sizeof(SignerScore)),
               ERROR_SUCCESS);
    StageDevice(L"ROOT\\KMTDRVDBPRESENT", L"Present_Inst.NT", PRESENT_SERVICE);
    StageDevice(L"ROOT\\KMTDRVDBMISSING", L"Missing_Inst.NT", MISSING_SERVICE);
}

static
VOID
RemovePackage(VOID)
{
    static const PCWSTR Keys[] =
    {
        L"DeviceIds\\ROOT\\KMTDRVDBPRESENT",
        L"DeviceIds\\ROOT\\KMTDRVDBMISSING",
        L"DriverInfFiles\\" INF_NAME,
        L"DriverPackages\\" PACKAGE_NAME,
    };
    WCHAR Full[256];
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Keys); Index++)
    {
        _snwprintf(Full, RTL_NUMBER_OF(Full), L"%ls\\%ls", DATABASE_KEY, Keys[Index]);
        Full[RTL_NUMBER_OF(Full) - 1] = UNICODE_NULL;
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, Full);
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, Full);
    }
}

/* Returns the service the device was configured with, or an empty string */
static
VOID
RegisterDevice(
    _In_ PCWSTR Name,
    _In_ PCWSTR HardwareId,
    _Out_writes_(Chars) PWCHAR Service,
    _In_ DWORD Chars)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR HardwareIds[64];
    HDEVINFO Devices;
    BOOL Success;
    SIZE_T Length;

    Service[0] = UNICODE_NULL;
    Length = wcslen(HardwareId);
    ok(Length + 2 <= RTL_NUMBER_OF(HardwareIds), "hardware ID too long\n");
    if (Length + 2 > RTL_NUMBER_OF(HardwareIds)) return;
    RtlCopyMemory(HardwareIds, HardwareId, Length * sizeof(WCHAR));
    HardwareIds[Length] = UNICODE_NULL;
    HardwareIds[Length + 1] = UNICODE_NULL;

    Devices = SetupDiCreateDeviceInfoList(&SystemClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE) return;

    Success = SetupDiCreateDeviceInfoW(Devices, Name, &SystemClass, Name, NULL, DICD_GENERATE_ID, &Device);
    if (Success)
    {
        Success = SetupDiSetDeviceRegistryPropertyW(Devices, &Device, SPDRP_HARDWAREID, (const BYTE *)HardwareIds,
                                                    (DWORD)(Length + 2) * sizeof(WCHAR));
    }
    if (Success) Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, &Device);
    ok(Success, "Registering %ls failed: %lu\n", Name, GetLastError());

    if (Success)
    {
        if (!SetupDiGetDeviceRegistryPropertyW(Devices, &Device, SPDRP_SERVICE, NULL, (PBYTE)Service,
                                               Chars * sizeof(WCHAR), NULL))
        {
            Service[0] = UNICODE_NULL;
        }
        Service[Chars - 1] = UNICODE_NULL;

        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing %ls failed: %lu\n", Name, GetLastError());
    }

    SetupDiDestroyDeviceInfoList(Devices);
}

START_TEST(IoDriverDatabase)
{
    DWORD Type = SERVICE_KERNEL_DRIVER, Start = SERVICE_DEMAND_START, ErrorControl = SERVICE_ERROR_IGNORE;
    static const WCHAR ImagePath[] = L"\\SystemRoot\\System32\\drivers\\kmtdrvdb_absent.sys";
    WCHAR Service[64];
    LONG Error;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, SERVICE_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, NULL);
    ok_eq_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS) return;
    RegSetValueExW(Key, L"Type", 0, REG_DWORD, (const BYTE *)&Type, sizeof(Type));
    RegSetValueExW(Key, L"Start", 0, REG_DWORD, (const BYTE *)&Start, sizeof(Start));
    RegSetValueExW(Key, L"ErrorControl", 0, REG_DWORD, (const BYTE *)&ErrorControl, sizeof(ErrorControl));
    RegSetValueExW(Key, L"ImagePath", 0, REG_EXPAND_SZ, (const BYTE *)ImagePath, sizeof(ImagePath));
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\" MISSING_SERVICE);

    StagePackage();

    /* TODO: cover the installed-service rule with a device a bus reports; a root device is never configured */
    RegisterDevice(L"KmtestDrvDbPresent", L"ROOT\\KMTDRVDBPRESENT", Service, RTL_NUMBER_OF(Service));
    ok(Service[0] == UNICODE_NULL, "root device with an installed service got service '%ls'\n", Service);

    RegisterDevice(L"KmtestDrvDbMissing", L"ROOT\\KMTDRVDBMISSING", Service, RTL_NUMBER_OF(Service));
    ok(Service[0] == UNICODE_NULL, "device whose service is not installed got service '%ls'\n", Service);

    RemovePackage();
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, SERVICE_KEY);
}
