/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register the installation disk's boot driver in the target SYSTEM hive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "libernt.h"
#include "registry.h"
#include <cfgmgr32.h>
#include <ndk/cmfuncs.h>
#include <ndk/obfuncs.h>
#include <winioctl.h>
#include <initguid.h>
#include <ntddstor.h>
#include <winsvc.h>

#define NDEBUG
#include <debug.h>

static DWORD
MatchesBootDisk(
    _In_ PCWSTR InterfacePath,
    _In_ ULONG DiskNumber,
    _Out_ BOOL *Matches)
{
    STORAGE_DEVICE_NUMBER Number;
    DWORD Length, Error;
    HANDLE Disk = CreateFileW(InterfacePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, 0, NULL);

    if (Disk == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (DeviceIoControl(Disk, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0,
                        &Number, sizeof(Number), &Length, NULL))
    {
        Error = Length == sizeof(Number) ? ERROR_SUCCESS : ERROR_INVALID_DATA;
    }
    else
    {
        Error = GetLastError();
    }
    CloseHandle(Disk);
    if (Error == ERROR_SUCCESS)
        *Matches = Number.DeviceType == FILE_DEVICE_DISK && Number.DeviceNumber == DiskNumber;
    return Error;
}

static DWORD
MatchDiskInterface(
    _In_ HDEVINFO Devices,
    _In_ PSP_DEVICE_INTERFACE_DATA Interface,
    _Inout_ PSP_DEVINFO_DATA Device,
    _In_ ULONG DiskNumber,
    _Out_ BOOL *Matches)
{
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
    DWORD Size = 0, Error;

    if (SetupDiGetDeviceInterfaceDetailW(Devices, Interface, NULL, 0, &Size, NULL))
        return ERROR_INVALID_DATA;
    Error = GetLastError();
    if (Error != ERROR_INSUFFICIENT_BUFFER)
        return Error;
    if (Size < sizeof(*Detail))
        return ERROR_INVALID_DATA;

    Detail = HeapAlloc(ProcessHeap, 0, Size);
    if (!Detail)
        return ERROR_NOT_ENOUGH_MEMORY;
    Detail->cbSize = sizeof(*Detail);
    if (SetupDiGetDeviceInterfaceDetailW(Devices, Interface, Detail, Size, NULL, Device))
        Error = MatchesBootDisk(Detail->DevicePath, DiskNumber, Matches);
    else
        Error = GetLastError();
    HeapFree(ProcessHeap, 0, Detail);
    return Error;
}

static CONFIGRET
ReadDeviceService(
    _In_ DEVINST Node,
    _Out_writes_(ServiceSize) PWSTR Service,
    _In_ DWORD ServiceSize)
{
    ULONG Type, Size = ServiceSize * sizeof(WCHAR);
    CONFIGRET Result;

    Result = CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_SERVICE, &Type, Service, &Size, 0);
    if (Result != CR_SUCCESS)
        return Result;
    if (Type != REG_SZ || Size < sizeof(WCHAR) || Size > ServiceSize * sizeof(WCHAR) ||
        Size % sizeof(WCHAR) || Service[Size / sizeof(WCHAR) - 1] != UNICODE_NULL ||
        !*Service || wcspbrk(Service, L"\\/:"))
    {
        return CR_INVALID_PROPERTY;
    }
    return CR_SUCCESS;
}

static DWORD
ReadServiceInf(
    _In_ DEVINST Node,
    _Out_writes_bytes_(InfSize) PWSTR Inf,
    _In_ DWORD InfSize)
{
    HKEY Driver;
    LONG Error;

    if (CM_Open_DevNode_Key(Node, KEY_QUERY_VALUE, 0, RegDisposition_OpenExisting,
                            &Driver, CM_REGISTRY_SOFTWARE) != CR_SUCCESS)
        return ERROR_GEN_FAILURE;
    Error = RegGetValueW(Driver, NULL, L"InfPath", RRF_RT_REG_SZ, NULL, Inf, &InfSize);
    RegCloseKey(Driver);
    return Error;
}

static DWORD
FindBootDiskDriver(
    _In_ ULONG DiskNumber,
    _Out_writes_(ServiceSize) PWSTR Service,
    _In_ DWORD ServiceSize,
    _Out_ PDEVINST DevInst)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    HDEVINFO Devices;
    DWORD Index, InterfaceError, Error = ERROR_SUCCESS;
    BOOL Matches;
    DEVINST Node, Parent;
    CONFIGRET Result;

    Devices = SetupDiGetClassDevsW(&GUID_DEVINTERFACE_DISK, NULL, NULL,
                                   DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Devices == INVALID_HANDLE_VALUE)
        return GetLastError();

    for (Index = 0; ; Index++)
    {
        if (!SetupDiEnumDeviceInterfaces(Devices, NULL, &GUID_DEVINTERFACE_DISK, Index, &Interface))
        {
            InterfaceError = GetLastError();
            if (Error == ERROR_SUCCESS)
                Error = InterfaceError == ERROR_NO_MORE_ITEMS ? ERROR_NOT_FOUND : InterfaceError;
            break;
        }
        InterfaceError = MatchDiskInterface(Devices, &Interface, &Device, DiskNumber, &Matches);
        if (InterfaceError != ERROR_SUCCESS)
        {
            if (Error == ERROR_SUCCESS)
                Error = InterfaceError;
            continue;
        }
        if (!Matches)
            continue;

        Node = Device.DevInst;
        for (;;)
        {
            Result = CM_Get_Parent(&Parent, Node, 0);
            if (Result == CR_NO_SUCH_DEVNODE)
            {
                Service[0] = UNICODE_NULL;
                Result = CR_SUCCESS;
                break;
            }
            if (Result != CR_SUCCESS)
                break;
            Node = Parent;
            Result = ReadDeviceService(Node, Service, ServiceSize);
            if (Result != CR_NO_SUCH_VALUE)
                break;
        }
        *DevInst = Node;
        Error = CM_MapCrToWin32Err(Result, ERROR_GEN_FAILURE);
        break;
    }

    SetupDiDestroyDeviceInfoList(Devices);
    return Error;
}


static LONG
CopyDriverKey(
    _In_ HKEY Source,
    _In_ HKEY Destination,
    _In_ PCWSTR Path)
{
    HKEY Key, Target;
    LONG Error = RegOpenKeyExW(Source, Path, 0, KEY_READ, &Key);

    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegCreateKeyExW(Destination, Path, 0, NULL, 0, KEY_READ | KEY_WRITE,
                            NULL, &Target, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegCopyTreeW(Key, NULL, Target);
        RegCloseKey(Target);
    }
    RegCloseKey(Key);
    return Error;
}

static LONG
CopyDriverId(
    _In_ HKEY Source,
    _In_ HKEY Destination,
    _In_ PCWSTR Path,
    _In_ PCWSTR Inf)
{
    DWORD Mapping, Size = sizeof(Mapping);
    HKEY Target;
    LONG Error = RegGetValueW(Source, Path, Inf, RRF_RT_REG_BINARY, NULL, &Mapping, &Size);

    if (Error != ERROR_SUCCESS)
        return Error;
    if (Size != sizeof(Mapping))
        return ERROR_INVALID_DATA;
    Error = RegCreateKeyExW(Destination, Path, 0, NULL, 0, KEY_SET_VALUE, NULL, &Target, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Target, Inf, 0, REG_BINARY, (const BYTE *)&Mapping, Size);
        RegCloseKey(Target);
    }
    return Error;
}

static LONG
CopyDriverIds(
    _In_ HKEY Source,
    _In_ HKEY Destination,
    _In_ HKEY Descriptors,
    _Inout_updates_(Capacity) PWSTR Path,
    _In_ DWORD Capacity,
    _In_ DWORD Used,
    _In_ PCWSTR Inf,
    _Inout_ BOOL *Copied)
{
    WCHAR ChildName[MAX_DEVICE_ID_LEN];
    DWORD Index, Length;
    HKEY Child;
    LONG Error;

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(ChildName);
        Error = RegEnumKeyExW(Descriptors, Index, ChildName, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            return ERROR_SUCCESS;
        if (Error != ERROR_SUCCESS)
            return Error;
        if (Length + 1 >= Capacity - Used)
            return ERROR_BUFFER_OVERFLOW;
        Path[Used] = L'\\';
        memcpy(Path + Used + 1, ChildName, (Length + 1) * sizeof(WCHAR));
        Error = RegOpenKeyExW(Descriptors, ChildName, 0, KEY_READ, &Child);
        if (Error != ERROR_SUCCESS)
            return Error;
        Error = RegQueryValueExW(Child, L"Configuration", NULL, NULL, NULL, NULL);
        if (Error == ERROR_SUCCESS)
        {
            Error = CopyDriverId(Source, Destination, Path, Inf);
            if (Error == ERROR_SUCCESS)
                *Copied = TRUE;
        }
        else if (Error == ERROR_FILE_NOT_FOUND)
        {
            Error = ERROR_SUCCESS;
        }
        if (Error == ERROR_SUCCESS)
            Error = CopyDriverIds(Source, Destination, Child, Path, Capacity,
                                  Used + 1 + Length, Inf, Copied);
        RegCloseKey(Child);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

static DWORD
ValidateBootDriverInf(
    _In_ PCWSTR Inf,
    _In_ PCWSTR Service)
{
    WCHAR Section[MAX_INF_SECTION_NAME_LENGTH + 1], Name[MAX_PATH];
    INFCONTEXT Line;
    HINF File;
    UINT Index;
    DWORD Error;
    BOOL Found;

    File = SetupOpenInfFileW(Inf, NULL, INF_STYLE_WIN4, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();

    /* The handoff copies every configuration in the package. */
    for (Index = 0; ; Index++)
    {
        if (!SetupEnumInfSectionsW(File, Index, Section, ARRAYSIZE(Section), NULL))
        {
            Error = GetLastError();
            if (Error == ERROR_NO_MORE_ITEMS)
                Error = ERROR_SUCCESS;
            break;
        }
        if (SetupFindFirstLineW(File, Section, L"Include", &Line) ||
            SetupFindFirstLineW(File, Section, L"Needs", &Line) ||
            SetupFindFirstLineW(File, Section, L"AddFilter", &Line))
        {
            Error = ERROR_NOT_SUPPORTED;
            break;
        }
        Found = SetupFindFirstLineW(File, Section, L"AddService", &Line);
        while (Found)
        {
            if (!SetupGetStringFieldW(&Line, 1, Name, ARRAYSIZE(Name), NULL) ||
                _wcsicmp(Name, Service) != 0)
            {
                Error = ERROR_NOT_SUPPORTED;
                goto Cleanup;
            }
            Found = SetupFindNextMatchLineW(&Line, L"AddService", &Line);
        }
        Error = GetLastError();
        if (Error != ERROR_LINE_NOT_FOUND)
            break;
    }

Cleanup:
    SetupCloseInfFile(File);
    return Error;
}

static LONG
ValidateBootDriverFilters(
    _In_ HKEY Database,
    _In_ PCWSTR Package)
{
    WCHAR Path[MAX_PATH + ARRAYSIZE(L"DriverPackages\\\\Configurations")];
    WCHAR Configuration[MAX_INF_SECTION_NAME_LENGTH + ARRAYSIZE(L"\\Filters")];
    HKEY Configurations, Filters;
    DWORD Index, Length;
    LONG Error;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"DriverPackages\\%s\\Configurations", Package);
    Error = RegOpenKeyExW(Database, Path, 0, KEY_READ, &Configurations);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (Index = 0; ; Index++)
    {
        Length = ARRAYSIZE(Configuration) - (ARRAYSIZE(L"\\Filters") - 1);
        Error = RegEnumKeyExW(Configurations, Index, Configuration, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
        {
            Error = ERROR_SUCCESS;
            break;
        }
        if (Error != ERROR_SUCCESS)
            break;
        StringCchCatW(Configuration, ARRAYSIZE(Configuration), L"\\Filters");
        Error = RegOpenKeyExW(Configurations, Configuration, 0, KEY_READ, &Filters);
        if (Error == ERROR_SUCCESS)
        {
            RegCloseKey(Filters);
            Error = ERROR_NOT_SUPPORTED;
        }
        if (Error != ERROR_FILE_NOT_FOUND)
            break;
    }

    RegCloseKey(Configurations);
    return Error;
}

static LONG
CopyBootDriverPackage(
    _In_ HKEY LiveSystem,
    _In_ HKEY TargetSystem,
    _In_ PCWSTR Inf,
    _In_ PCWSTR Service)
{
    WCHAR Package[MAX_PATH], Path[MAX_PATH + 32];
    WCHAR IdPath[ARRAYSIZE(L"DeviceIds\\") + MAX_DEVICE_ID_LEN] = L"DeviceIds";
    DWORD Size = sizeof(Package);
    HKEY Source, Destination, Descriptors;
    LONG Error;
    BOOL Copied = FALSE;

    if (!*Inf || wcspbrk(Inf, L"\\/:"))
        return ERROR_INVALID_DATA;
    Error = ValidateBootDriverInf(Inf, Service);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegOpenKeyExW(LiveSystem, L"DriverDatabase", 0, KEY_READ, &Source);
    if (Error != ERROR_SUCCESS)
        return Error;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"DriverInfFiles\\%s", Inf);
    Error = RegGetValueW(Source, Path, L"Active", RRF_RT_REG_SZ, NULL, Package, &Size);
    if (Error == ERROR_SUCCESS && (!*Package || wcspbrk(Package, L"\\/:")))
        Error = ERROR_INVALID_DATA;
    if (Error == ERROR_SUCCESS)
        Error = ValidateBootDriverFilters(Source, Package);
    if (Error == ERROR_SUCCESS)
        Error = RegCreateKeyExW(TargetSystem, L"DriverDatabase", 0, NULL, 0, KEY_READ | KEY_WRITE,
                                NULL, &Destination, NULL);
    if (Error != ERROR_SUCCESS)
    {
        RegCloseKey(Source);
        return Error;
    }

    Error = CopyDriverKey(Source, Destination, Path);
    if (Error == ERROR_SUCCESS)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"DriverPackages\\%s", Package);
        Error = CopyDriverKey(Source, Destination, Path);
    }
    if (Error == ERROR_SUCCESS)
    {
        StringCchCatW(Path, ARRAYSIZE(Path), L"\\Descriptors");
        Error = RegOpenKeyExW(Source, Path, 0, KEY_READ, &Descriptors);
        if (Error == ERROR_SUCCESS)
        {
            Error = CopyDriverIds(Source, Destination, Descriptors, IdPath, ARRAYSIZE(IdPath),
                                  ARRAYSIZE(L"DeviceIds") - 1, Inf, &Copied);
            RegCloseKey(Descriptors);
            if (Error == ERROR_SUCCESS && !Copied)
                Error = ERROR_NOT_FOUND;
        }
    }

    RegCloseKey(Destination);
    RegCloseKey(Source);
    return Error;
}

static DWORD
GetTargetDriverImage(
    _In_ HKEY Service,
    _In_ PCWSTR Name,
    _In_ PCUNICODE_STRING TargetRoot,
    _Out_writes_(MAX_PATH) PWSTR Path)
{
    WCHAR StoredPath[MAX_PATH], TargetPath[MAX_PATH];
    PCWSTR Relative = StoredPath;
    DWORD Size = sizeof(StoredPath);
    UNICODE_STRING FileName;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE File;
    LONG Error;
    NTSTATUS Status;

    Error = RegGetValueW(Service, NULL, L"ImagePath",
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                         NULL, StoredPath, &Size);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        if (FAILED(StringCchPrintfW(StoredPath, ARRAYSIZE(StoredPath),
                                    L"system32\\drivers\\%s.sys", Name)))
            return ERROR_BUFFER_OVERFLOW;
    }
    else if (Error != ERROR_SUCCESS)
    {
        return Error;
    }

    if (!_wcsnicmp(Relative, L"\\SystemRoot\\", ARRAYSIZE(L"\\SystemRoot\\") - 1))
        Relative += ARRAYSIZE(L"\\SystemRoot\\") - 1;
    else if (!_wcsnicmp(Relative, L"%SystemRoot%\\", ARRAYSIZE(L"%SystemRoot%\\") - 1))
        Relative += ARRAYSIZE(L"%SystemRoot%\\") - 1;
    if (!*Relative || *Relative == L'\\' || wcspbrk(Relative, L":/%") ||
        wcsstr(Relative, L".."))
        return ERROR_INVALID_DATA;

    if (FAILED(StringCchCopyW(Path, MAX_PATH, Relative)) ||
        !NT_SUCCESS(CombinePaths(TargetPath, ARRAYSIZE(TargetPath), 2, TargetRoot->Buffer, Relative)))
        return ERROR_BUFFER_OVERFLOW;
    RtlInitUnicodeString(&FileName, TargetPath);
    InitializeObjectAttributes(&Attributes, &FileName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, FILE_READ_ATTRIBUTES, &Attributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_NON_DIRECTORY_FILE);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    NtClose(File);
    return ERROR_SUCCESS;
}

DWORD
InstallBootDiskDriver(
    _In_ const DISKENTRY *Disk,
    _In_ PCUNICODE_STRING TargetRoot)
{
    UNICODE_STRING SystemName = RTL_CONSTANT_STRING(REGISTRY_SETUP_MACHINE L"SYSTEM");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE TargetSystem;
    HKEY LiveSystem = NULL, TargetService, SourceService = NULL;
    WCHAR Service[MAX_PATH], ServicePath[MAX_PATH + ARRAYSIZE(L"CurrentControlSet\\Services\\")];
    WCHAR ImagePath[MAX_PATH], Inf[MAX_PATH];
    DWORD Size, Start, Type;
    LONG Error;
    NTSTATUS Status;
    DEVINST DevInst;

    Error = FindBootDiskDriver(Disk->DiskNumber, Service, ARRAYSIZE(Service), &DevInst);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!*Service)
        return ERROR_SUCCESS;
    if (FAILED(StringCchPrintfW(ServicePath, ARRAYSIZE(ServicePath),
                                L"CurrentControlSet\\Services\\%s", Service)))
        return ERROR_BUFFER_OVERFLOW;

    InitializeObjectAttributes(&Attributes, &SystemName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&TargetSystem, KEY_READ | KEY_WRITE, &Attributes);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    Error = RegOpenKeyExW(TargetSystem, ServicePath, 0, KEY_READ, &TargetService);
    if (Error != ERROR_FILE_NOT_FOUND)
    {
        if (Error == ERROR_SUCCESS)
            RegCloseKey(TargetService);
        goto Cleanup;
    }
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM", 0, KEY_READ, &LiveSystem);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Error = RegOpenKeyExW(LiveSystem, ServicePath, 0, KEY_READ, &SourceService);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Size = sizeof(Type);
    Error = RegGetValueW(SourceService, NULL, L"Type", RRF_RT_REG_DWORD, NULL, &Type, &Size);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Size = sizeof(Start);
    Error = RegGetValueW(SourceService, NULL, L"Start", RRF_RT_REG_DWORD, NULL, &Start, &Size);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    if (Type != SERVICE_KERNEL_DRIVER || Start != SERVICE_BOOT_START)
    {
        DPRINT1("Boot disk driver %S is not a boot-start kernel driver\n", Service);
        Error = ERROR_NOT_SUPPORTED;
        goto Cleanup;
    }

    Error = ReadServiceInf(DevInst, Inf, sizeof(Inf));
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Error = GetTargetDriverImage(SourceService, Service, TargetRoot, ImagePath);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Error = CopyBootDriverPackage(LiveSystem, TargetSystem, Inf, Service);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Refusing boot disk driver package %S for service %S: %lu\n", Inf, Service, Error);
        goto Cleanup;
    }

    Error = RegCreateKeyExW(TargetSystem, ServicePath, 0, NULL, 0, KEY_ALL_ACCESS,
                            NULL, &TargetService, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegCopyTreeW(SourceService, NULL, TargetService);
        if (Error == ERROR_SUCCESS)
        {
            Error = RegDeleteTreeW(TargetService, L"Enum");
            if (Error == ERROR_FILE_NOT_FOUND)
                Error = ERROR_SUCCESS;
        }
        if (Error == ERROR_SUCCESS)
        {
            Size = (DWORD)((wcslen(ImagePath) + 1) * sizeof(WCHAR));
            Error = RegSetValueExW(TargetService, L"ImagePath", 0, REG_EXPAND_SZ,
                                   (const BYTE *)ImagePath, Size);
        }
        RegCloseKey(TargetService);
        if (Error != ERROR_SUCCESS)
            RegDeleteTreeW(TargetSystem, ServicePath);
    }

Cleanup:
    if (SourceService)
        RegCloseKey(SourceService);
    if (LiveSystem)
        RegCloseKey(LiveSystem);
    NtClose(TargetSystem);
    return Error;
}
