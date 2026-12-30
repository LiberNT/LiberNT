/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the user-mode GPIO and I2C interface of the Resource Hub proxy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <winioctl.h>
#include <initguid.h>
#include <devpropdef.h>
#include <devpkey.h>
#include <cfgmgr32.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <libernt/drivers/rhproxy.h>

#define RHP_UNKNOWN_IOCTL CTL_CODE(FILE_DEVICE_UNKNOWN, 0xCA, METHOD_BUFFERED, FILE_ANY_ACCESS)

static
PWSTR
GetInterfaces(
    _In_ const GUID *Guid)
{
    ULONG Length = 0;
    PWSTR List;

    if (CM_Get_Device_Interface_List_SizeW(&Length, (LPGUID)Guid, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || Length == 0)
        return NULL;
    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (!List)
        return NULL;
    if (CM_Get_Device_Interface_ListW((LPGUID)Guid, NULL, List, Length, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || List[0] == UNICODE_NULL)
    {
        HeapFree(GetProcessHeap(), 0, List);
        return NULL;
    }
    return List;
}

static
BOOLEAN
ResourceHubProxyDevicePresent(VOID)
{
    static const WCHAR Prefix[] = L"ACPI\\MSFT8000\\";
    ULONG Length = 0;
    PWSTR List;
    PWSTR Id;
    BOOLEAN Found = FALSE;

    if (CM_Get_Device_ID_List_SizeW(&Length, L"ACPI", CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS || Length == 0)
        return FALSE;
    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    if (!List)
        return FALSE;
    if (CM_Get_Device_ID_ListW(L"ACPI", List, Length, CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) == CR_SUCCESS)
    {
        for (Id = List; *Id; Id += wcslen(Id) + 1)
        {
            if (_wcsnicmp(Id, Prefix, wcslen(Prefix)) == 0)
                Found = TRUE;
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Found;
}

static
NTSTATUS
OpenPath(
    _In_ PCWSTR InterfacePath,
    _In_opt_ PCWSTR Suffix,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ULONG ShareAccess,
    _Out_ PHANDLE Handle)
{
    WCHAR Path[512];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;

    *Handle = NULL;
    if (wcsncmp(InterfacePath, L"\\\\?\\", 4) != 0)
        return STATUS_OBJECT_PATH_SYNTAX_BAD;
    if (_snwprintf(Path, RTL_NUMBER_OF(Path), L"\\??\\%s%s", InterfacePath + 4, Suffix ? Suffix : L"") < 0)
        return STATUS_NAME_TOO_LONG;
    Path[RTL_NUMBER_OF(Path) - 1] = UNICODE_NULL;
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtCreateFile(Handle, DesiredAccess | SYNCHRONIZE, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL, ShareAccess,
                        FILE_OPEN, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
}

static
NTSTATUS
Ioctl(
    _In_ HANDLE Handle,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    IoStatus.Status = STATUS_PENDING;
    IoStatus.Information = (ULONG_PTR)-1;
    Status = NtDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatus, Code, Input, InputLength, Output, OutputLength);
    *Information = NT_SUCCESS(Status) ? IoStatus.Information : 0;
    return Status;
}

static
PCWSTR
ReferenceString(
    _In_ PCWSTR InterfacePath)
{
    PCWSTR Brace = wcsrchr(InterfacePath, L'}');

    if (!Brace || Brace[1] != L'\\')
        return NULL;
    return Brace + 2;
}

static
VOID
TestRestricted(
    _In_ PCWSTR InterfacePath)
{
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    DEVPROP_BOOLEAN Value = DEVPROP_TRUE;
    ULONG Size = sizeof(Value);
    CONFIGRET Result;

    Result = CM_Get_Device_Interface_PropertyW(InterfacePath, &DEVPKEY_DeviceInterface_Restricted, &Type, (PBYTE)&Value, &Size, 0);
    ok(Result == CR_SUCCESS, "%S: Restricted property returned %lu\n", InterfacePath, Result);
    if (Result != CR_SUCCESS)
        return;
    ok(Type == DEVPROP_TYPE_BOOLEAN, "%S: Restricted type 0x%lx\n", InterfacePath, Type);
    ok(Size == sizeof(DEVPROP_BOOLEAN), "%S: Restricted size %lu\n", InterfacePath, Size);
    ok(Value == DEVPROP_FALSE, "%S: Restricted value %d\n", InterfacePath, Value);
}

static
VOID
TestProxyInterface(
    _In_ PCWSTR InterfacePath)
{
    HANDLE Handle;
    NTSTATUS Status;

    Status = OpenPath(InterfacePath, NULL, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Handle);
    ok(Status == STATUS_UNSUCCESSFUL, "Open without a name returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
    Status = OpenPath(InterfacePath, L"\\NOSUCHBUS", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Handle);
    ok(Status == STATUS_NOT_FOUND, "Open of an unknown bus returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
}

static
NTSTATUS
SetI2c(
    _In_ HANDLE Handle,
    _In_ USHORT Address,
    _In_ ULONG AddressingMode,
    _In_ ULONG BusSpeed,
    _In_ ULONG SharingMode)
{
    RHPROXY_I2C_CONNECTION_SETTINGS Settings;
    ULONG_PTR Information;

    ZeroMemory(&Settings, sizeof(Settings));
    Settings.SlaveAddress = Address;
    Settings.AddressingMode = AddressingMode;
    Settings.BusSpeed = BusSpeed;
    Settings.SharingMode = SharingMode;
    return Ioctl(Handle, IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &Settings, sizeof(Settings), NULL, 0, &Information);
}

static
VOID
TestI2cInterface(
    _In_ PCWSTR InterfacePath)
{
    RHPROXY_I2C_CONNECTION_SETTINGS Settings;
    WCHAR FriendlyName[64];
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Size = sizeof(FriendlyName);
    PCWSTR Reference = ReferenceString(InterfacePath);
    HANDLE First;
    HANDLE Second;
    HANDLE Third;
    ULONG_PTR Information;
    IO_STATUS_BLOCK WriteStatus;
    UCHAR Byte = 0;
    CONFIGRET Result;
    NTSTATUS Status;

    ok(Reference != NULL, "%S has no reference string\n", InterfacePath);
    ZeroMemory(FriendlyName, sizeof(FriendlyName));
    Result = CM_Get_Device_Interface_PropertyW(InterfacePath, &DEVPKEY_DeviceInterface_Spb_FriendlyName, &Type, (PBYTE)FriendlyName, &Size, 0);
    ok(Result == CR_SUCCESS, "%S: friendly name returned %lu\n", InterfacePath, Result);
    if (Result == CR_SUCCESS)
    {
        ok(Type == DEVPROP_TYPE_STRING, "%S: friendly name type 0x%lx\n", InterfacePath, Type);
        ok(Reference && _wcsicmp(FriendlyName, Reference) == 0, "%S: friendly name %S\n", InterfacePath, FriendlyName);
    }
    TestRestricted(InterfacePath);

    Status = OpenPath(InterfacePath, NULL, GENERIC_READ | GENERIC_WRITE, 0, &First);
    ok(Status == STATUS_SUCCESS, "%S: open returned 0x%lx\n", InterfacePath, Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = Ioctl(First, IOCTL_RHPROXY_I2C_GET_CONNECTION_SETTINGS, NULL, 0, &Settings, sizeof(Settings), &Information);
    ok(Status == STATUS_INVALID_DEVICE_STATE, "GET before SET returned 0x%lx\n", Status);
    Status = Ioctl(First, RHP_UNKNOWN_IOCTL, NULL, 0, NULL, 0, &Information);
    ok(Status == STATUS_NOT_SUPPORTED, "Unknown IOCTL returned 0x%lx\n", Status);
    Status = Ioctl(First, IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS, &Settings, sizeof(Settings) / 2, NULL, 0, &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Short SET returned 0x%lx\n", Status);
    ok(SetI2c(First, 0x80, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE) == STATUS_INVALID_PARAMETER,
       "7-bit address 0x80 accepted\n");
    ok(SetI2c(First, 0x400, RHPROXY_I2C_ADDRESSING_MODE_10_BIT, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE) == STATUS_INVALID_PARAMETER,
       "10-bit address 0x400 accepted\n");
    ok(SetI2c(First, 0x50, 2, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE) == STATUS_INVALID_PARAMETER,
       "Addressing mode 2 accepted\n");
    ok(SetI2c(First, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, 2, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE) == STATUS_INVALID_PARAMETER,
       "Bus speed 2 accepted\n");
    ok(SetI2c(First, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_FAST, 2) == STATUS_INVALID_PARAMETER,
       "Sharing mode 2 accepted\n");
    Status = NtWriteFile(First, NULL, NULL, NULL, &WriteStatus, &Byte, sizeof(Byte), NULL, NULL);
    ok(Status == STATUS_INVALID_DEVICE_STATE, "Write before SET returned 0x%lx\n", Status);

    Status = SetI2c(First, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE);
    ok(Status == STATUS_SUCCESS, "Exclusive SET returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ZeroMemory(&Settings, sizeof(Settings));
        Status = Ioctl(First, IOCTL_RHPROXY_I2C_GET_CONNECTION_SETTINGS, NULL, 0, &Settings, sizeof(Settings), &Information);
        ok(Status == STATUS_SUCCESS, "GET returned 0x%lx\n", Status);
        ok(Information == sizeof(Settings), "GET returned %lu bytes\n", (ULONG)Information);
        ok(Settings.SlaveAddress == 0x50, "GET address 0x%x\n", Settings.SlaveAddress);
        ok(Settings.AddressingMode == RHPROXY_I2C_ADDRESSING_MODE_7_BIT, "GET addressing mode %lu\n", Settings.AddressingMode);
        ok(Settings.BusSpeed == RHPROXY_I2C_BUS_SPEED_FAST, "GET bus speed %lu\n", Settings.BusSpeed);
        ok(Settings.SharingMode == RHPROXY_I2C_SHARING_MODE_EXCLUSIVE, "GET sharing mode %lu\n", Settings.SharingMode);
        Status = SetI2c(First, 0x51, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_STANDARD, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE);
        ok(Status == STATUS_INVALID_DEVICE_STATE, "Second SET returned 0x%lx\n", Status);
    }

    Status = OpenPath(InterfacePath, NULL, GENERIC_READ | GENERIC_WRITE, 0, &Second);
    ok(Status == STATUS_SUCCESS, "Second open returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = SetI2c(Second, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE);
        ok(Status == STATUS_SHARING_VIOLATION, "Exclusive SET over an exclusive owner returned 0x%lx\n", Status);
        Status = SetI2c(Second, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_SHARED);
        ok(Status == STATUS_SHARING_VIOLATION, "Shared SET over an exclusive owner returned 0x%lx\n", Status);
        Status = SetI2c(Second, 0x50, RHPROXY_I2C_ADDRESSING_MODE_10_BIT, RHPROXY_I2C_BUS_SPEED_FAST, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE);
        ok(Status == STATUS_SUCCESS, "10-bit SET of the same number returned 0x%lx\n", Status);
        NtClose(Second);
    }
    NtClose(First);

    Status = OpenPath(InterfacePath, NULL, GENERIC_READ | GENERIC_WRITE, 0, &First);
    ok(Status == STATUS_SUCCESS, "Reopen returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = SetI2c(First, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_STANDARD, RHPROXY_I2C_SHARING_MODE_SHARED);
    ok(Status == STATUS_SUCCESS, "Shared SET after the owner closed returned 0x%lx\n", Status);
    Status = OpenPath(InterfacePath, NULL, GENERIC_READ | GENERIC_WRITE, 0, &Second);
    ok(Status == STATUS_SUCCESS, "Second open returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = SetI2c(Second, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_STANDARD, RHPROXY_I2C_SHARING_MODE_SHARED);
        ok(Status == STATUS_SUCCESS, "Second shared SET returned 0x%lx\n", Status);
        Status = OpenPath(InterfacePath, NULL, GENERIC_READ | GENERIC_WRITE, 0, &Third);
        ok(Status == STATUS_SUCCESS, "Third open returned 0x%lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            Status = SetI2c(Third, 0x50, RHPROXY_I2C_ADDRESSING_MODE_7_BIT, RHPROXY_I2C_BUS_SPEED_STANDARD, RHPROXY_I2C_SHARING_MODE_EXCLUSIVE);
            ok(Status == STATUS_SHARING_VIOLATION, "Exclusive SET over shared users returned 0x%lx\n", Status);
            NtClose(Third);
        }
        NtClose(Second);
    }
    NtClose(First);
}

static
VOID
TestGpioInterface(
    _In_ PCWSTR InterfacePath)
{
    RHPROXY_GPIO_GET_CONTROLLER_INFO_OUTPUT Info;
    RHPROXY_GPIO_PIN_GET_DRIVE_MODE_OUTPUT Mode;
    PCWSTR Reference = ReferenceString(InterfacePath);
    LARGE_INTEGER Frequency;
    WCHAR Suffix[32];
    HANDLE Root;
    HANDLE Pin = NULL;
    ULONG_PTR Information;
    ULONG Index;
    ULONG InitialMode;
    NTSTATUS Status;

    ok(Reference && _wcsicmp(Reference, RHPROXY_GPIO_REFERENCE_STRING) == 0, "GPIO reference string %S\n", Reference ? Reference : L"(none)");
    TestRestricted(InterfacePath);

    Status = OpenPath(InterfacePath, NULL, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Root);
    ok(Status == STATUS_SUCCESS, "GPIO root open returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    ZeroMemory(&Info, sizeof(Info));
    Status = Ioctl(Root, IOCTL_RHPROXY_GPIO_GET_CONTROLLER_INFO, NULL, 0, &Info, sizeof(Info), &Information);
    ok(Status == STATUS_SUCCESS, "GetControllerInfo returned 0x%lx\n", Status);
    ok(Information == sizeof(Info), "GetControllerInfo returned %lu bytes\n", (ULONG)Information);
    QueryPerformanceFrequency(&Frequency);
    ok(Info.PinCount > 0, "Pin count %u\n", Info.PinCount);
    ok(Info.SupportedDriveModes & RHPROXY_GPIO_DRIVE_MODE_INPUT, "Supported drive modes 0x%lx\n", Info.SupportedDriveModes);
    ok(Info.PerformanceCounterFrequency.QuadPart == Frequency.QuadPart, "Frequency %I64d, expected %I64d\n",
       Info.PerformanceCounterFrequency.QuadPart, Frequency.QuadPart);
    Status = Ioctl(Root, IOCTL_RHPROXY_GPIO_PIN_GET_DRIVE_MODE, NULL, 0, &Mode, sizeof(Mode), &Information);
    ok(Status == STATUS_NOT_SUPPORTED, "GetDriveMode on the root returned 0x%lx\n", Status);
    Status = Ioctl(Root, IOCTL_RHPROXY_GPIO_PIN_READ, NULL, 0, NULL, 0, &Information);
    ok(Status == STATUS_NOT_SUPPORTED, "Read on the root returned 0x%lx\n", Status);
    NtClose(Root);

    _snwprintf(Suffix, RTL_NUMBER_OF(Suffix), L"\\PIN\\%u", Info.PinCount);
    Status = OpenPath(InterfacePath, Suffix, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Pin);
    ok(Status == STATUS_NOT_FOUND, "Open of pin %u returned 0x%lx\n", Info.PinCount, Status);
    if (NT_SUCCESS(Status))
        NtClose(Pin);
    Status = OpenPath(InterfacePath, L"\\PIN\\X", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Pin);
    ok(Status == STATUS_NOT_FOUND, "Open of pin X returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        NtClose(Pin);

    Pin = NULL;
    for (Index = 0; Index < Info.PinCount && !Pin; Index++)
    {
        _snwprintf(Suffix, RTL_NUMBER_OF(Suffix), L"\\pin\\%lu", Index);
        Status = OpenPath(InterfacePath, Suffix, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Pin);
        if (!NT_SUCCESS(Status))
            Pin = NULL;
    }
    ok(Pin != NULL, "No pin opened\n");
    if (!Pin)
        return;
    Index--;
    ZeroMemory(&Mode, sizeof(Mode));
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_GET_DRIVE_MODE, NULL, 0, &Mode, sizeof(Mode), &Information);
    ok(Status == STATUS_SUCCESS, "GetDriveMode returned 0x%lx\n", Status);
    ok(Information == sizeof(Mode), "GetDriveMode returned %lu bytes\n", (ULONG)Information);
    ok(Mode.DriveMode == RHPROXY_GPIO_DRIVE_MODE_INPUT || Mode.DriveMode == RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_UP ||
       Mode.DriveMode == RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_DOWN, "Initial drive mode 0x%lx\n", Mode.DriveMode);
    InitialMode = Mode.DriveMode;
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_READ, NULL, 0, NULL, 0, &Information);
    ok(Status == STATUS_SUCCESS, "Read returned 0x%lx\n", Status);
    ok(Information <= 1, "Read value %lu\n", (ULONG)Information);
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_SET_DRIVE_MODE, (PVOID)(ULONG_PTR)InitialMode, 0, NULL, 0, &Information);
    ok(Status == STATUS_ACCESS_DENIED, "SetDriveMode on a read handle returned 0x%lx\n", Status);
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_GET_CONTROLLER_INFO, NULL, 0, &Info, sizeof(Info), &Information);
    ok(Status == STATUS_NOT_SUPPORTED, "GetControllerInfo on a pin returned 0x%lx\n", Status);
    NtClose(Pin);

    _snwprintf(Suffix, RTL_NUMBER_OF(Suffix), L"\\PIN\\%lu", Index);
    Status = OpenPath(InterfacePath, Suffix, GENERIC_READ | GENERIC_WRITE, 0, &Pin);
    ok(Status == STATUS_SUCCESS, "Exclusive open of pin %lu returned 0x%lx\n", Index, Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_SET_DRIVE_MODE, (PVOID)(ULONG_PTR)3, 0, NULL, 0, &Information);
    ok(Status == STATUS_INVALID_PARAMETER, "SetDriveMode(3) returned 0x%lx\n", Status);
    if (!(Info.SupportedDriveModes & RHPROXY_GPIO_DRIVE_MODE_OUTPUT_OPEN_DRAIN))
    {
        Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_SET_DRIVE_MODE, (PVOID)(ULONG_PTR)RHPROXY_GPIO_DRIVE_MODE_OUTPUT_OPEN_DRAIN, 0, NULL, 0, &Information);
        ok(Status == STATUS_NOT_SUPPORTED, "SetDriveMode(open drain) returned 0x%lx\n", Status);
    }
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_SET_DRIVE_MODE, (PVOID)(ULONG_PTR)InitialMode, 0, NULL, 0, &Information);
    ok(Status == STATUS_SUCCESS, "SetDriveMode(0x%lx) returned 0x%lx\n", InitialMode, Status);
    ZeroMemory(&Mode, sizeof(Mode));
    Status = Ioctl(Pin, IOCTL_RHPROXY_GPIO_PIN_GET_DRIVE_MODE, NULL, 0, &Mode, sizeof(Mode), &Information);
    ok(Status == STATUS_SUCCESS, "GetDriveMode returned 0x%lx\n", Status);
    ok(Mode.DriveMode == InitialMode, "Drive mode 0x%lx, expected 0x%lx\n", Mode.DriveMode, InitialMode);
    NtClose(Pin);
}

START_TEST(rhproxy)
{
    PWSTR List;
    PWSTR Path;

    List = GetInterfaces(&GUID_DEVINTERFACE_RHPROXY);
    if (!List)
    {
        if (ResourceHubProxyDevicePresent())
            ok(FALSE, "The MSFT8000 device has no Resource Hub proxy interface\n");
        else
            skip("No MSFT8000 device\n");
        return;
    }
    for (Path = List; *Path; Path += wcslen(Path) + 1)
        TestProxyInterface(Path);
    HeapFree(GetProcessHeap(), 0, List);

    List = GetInterfaces(&GUID_DEVINTERFACE_RHPROXY_I2C);
    if (List)
    {
        for (Path = List; *Path; Path += wcslen(Path) + 1)
            TestI2cInterface(Path);
        HeapFree(GetProcessHeap(), 0, List);
    }
    else
    {
        skip("No I2C bus is exposed\n");
    }

    List = GetInterfaces(&GUID_DEVINTERFACE_RHPROXY_GPIO);
    if (List)
    {
        for (Path = List; *Path; Path += wcslen(Path) + 1)
            TestGpioInterface(Path);
        HeapFree(GetProcessHeap(), 0, List);
    }
    else
    {
        skip("No GPIO pin is exposed\n");
    }
}
