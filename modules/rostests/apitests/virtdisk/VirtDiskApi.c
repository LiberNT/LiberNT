/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Parameter validation, attach options and host files of the virtual disk API, pinned to Windows 11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>
#include <ntddcdrm.h>
#include <ntddstor.h>
#include <sddl.h>
#include <aclapi.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devguid.h>
#include <shlobj.h>
#include <wbemcli.h>
#include <dbt.h>
#include "isotest.h"

#define VHD_SIZE (16 * 1024 * 1024)

typedef struct _TEST_FS_DEVICE_INFORMATION
{
    DEVICE_TYPE DeviceType;
    ULONG Characteristics;
} TEST_FS_DEVICE_INFORMATION;

typedef struct _TEST_IO_STATUS_BLOCK
{
    LONG_PTR Status;
    ULONG_PTR Information;
} TEST_IO_STATUS_BLOCK;

#define TEST_FILE_FS_DEVICE_INFORMATION 4

typedef struct _PIN
{
    PCSTR Name;
    ULONG Value;
    PCWSTR Text;
} PIN;

#include "VirtDiskApiData.h"

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED, PHANDLE);
static WCHAR TempDir[MAX_PATH];

static const PIN *FindPin(PCSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Pins); Index++)
    {
        if (!strcmp(Pins[Index].Name, Name))
            return &Pins[Index];
    }
    return NULL;
}

static void Section(PCSTR Name)
{
    trace("section %s\n", Name);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
}

static void Pin(PCSTR Name, ULONG Value)
{
    const PIN *Expect = FindPin(Name);

    trace("pin %s: %lu\n", Name, Value);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
    ok(Expect != NULL && !Expect->Text, "%s: no Windows 11 result\n", Name);
    if (Expect && !Expect->Text)
        ok(Value == Expect->Value, "%s: %lu, Windows 11 %lu\n", Name, Value, Expect->Value);
}

static void PinText(PCSTR Name, PCWSTR Text)
{
    const PIN *Expect = FindPin(Name);

    trace("pinstr %s: %ls\n", Name, Text);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
    ok(Expect != NULL && Expect->Text, "%s: no Windows 11 result\n", Name);
    if (Expect && Expect->Text)
        ok(!wcscmp(Text, Expect->Text), "%s: %ls, Windows 11 %ls\n", Name, Text, Expect->Text);
}

static PCSTR TypeName(ULONG DeviceId)
{
    return DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? "iso" : DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD ? "vhd" : "vhdx";
}

static void MakePath(PWSTR Path, PCWSTR Name)
{
    lstrcpyW(Path, TempDir);
    lstrcatW(Path, Name);
}

static DWORD Open(ULONG DeviceId, PCWSTR Path, VIRTUAL_DISK_ACCESS_MASK Mask, OPEN_VIRTUAL_DISK_FLAG Flags,
                  POPEN_VIRTUAL_DISK_PARAMETERS Parameters, PHANDLE Handle)
{
    VIRTUAL_STORAGE_TYPE Type;

    Type.DeviceId = DeviceId;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    *Handle = NULL;
    return pOpenVirtualDisk(&Type, Path, Mask, Flags, Parameters, Handle);
}

static DWORD CreateImage(ULONG DeviceId, PCWSTR Path, BOOL Fixed, PCREATE_VIRTUAL_DISK_PARAMETERS Parameters, PHANDLE Handle)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Local;
    VIRTUAL_STORAGE_TYPE Type;

    Type.DeviceId = DeviceId;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    if (!Parameters)
    {
        memset(&Local, 0, sizeof(Local));
        Local.Version = CREATE_VIRTUAL_DISK_VERSION_2;
        Local.Version2.MaximumSize = VHD_SIZE;
        Parameters = &Local;
    }
    DeleteFileW(Path);
    *Handle = NULL;
    return pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL,
                              Fixed ? CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION : CREATE_VIRTUAL_DISK_FLAG_NONE,
                              0, Parameters, NULL, Handle);
}

static BOOL MakeImage(ULONG DeviceId, PCWSTR Path)
{
    UCHAR *Image;
    HANDLE Handle;
    BOOL Ret;

    if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        Ret = CreateImage(DeviceId, Path, FALSE, NULL, &Handle) == ERROR_SUCCESS;
        if (Ret)
            CloseHandle(Handle);
        return Ret;
    }
    Image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ISO_SECTORS * ISO_SECTOR);
    if (!Image)
        return FALSE;
    BuildIso(Image, ISO_SECTORS);
    Ret = WriteImage(Path, Image, ISO_SECTORS * ISO_SECTOR);
    HeapFree(GetProcessHeap(), 0, Image);
    return Ret;
}

static void CloseIf(DWORD Error, HANDLE Handle)
{
    if (Error == ERROR_SUCCESS && Handle)
        CloseHandle(Handle);
}

static void OpenValidation(ULONG DeviceId, PCWSTR Path)
{
    static const VIRTUAL_DISK_ACCESS_MASK Masks[] =
    {
        VIRTUAL_DISK_ACCESS_NONE, VIRTUAL_DISK_ACCESS_ATTACH_RO, VIRTUAL_DISK_ACCESS_ATTACH_RW, VIRTUAL_DISK_ACCESS_DETACH,
        VIRTUAL_DISK_ACCESS_GET_INFO, VIRTUAL_DISK_ACCESS_CREATE, VIRTUAL_DISK_ACCESS_METAOPS, VIRTUAL_DISK_ACCESS_READ,
        VIRTUAL_DISK_ACCESS_ALL, VIRTUAL_DISK_ACCESS_WRITABLE, 0x00000001, 0x01000000
    };
    OPEN_VIRTUAL_DISK_PARAMETERS Parameters;
    char Name[96];
    HANDLE Handle;
    ULONG Index, Version, Combo;
    DWORD Error;

    for (Index = 0; Index < 13; Index++)
    {
        if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO && (1u << Index) == OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE)
            continue;
        Error = Open(DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, (OPEN_VIRTUAL_DISK_FLAG)(1u << Index), NULL, &Handle);
        sprintf(Name, "open-%s-read-flag%x", TypeName(DeviceId), 1u << Index);
        Pin(Name, Error);
        CloseIf(Error, Handle);
        if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
            continue;
        memset(&Parameters, 0, sizeof(Parameters));
        Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
        Error = Open(DeviceId, Path, VIRTUAL_DISK_ACCESS_NONE, (OPEN_VIRTUAL_DISK_FLAG)(1u << Index), &Parameters, &Handle);
        sprintf(Name, "open-%s-v2rw-flag%x", TypeName(DeviceId), 1u << Index);
        Pin(Name, Error);
        CloseIf(Error, Handle);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Masks); Index++)
    {
        if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO && Masks[Index] == VIRTUAL_DISK_ACCESS_METAOPS)
        {
            trace("open-iso-mask%08lx is left out: closing that handle never returns on Windows 11\n", (ULONG)Masks[Index]);
            continue;
        }
        Error = Open(DeviceId, Path, Masks[Index], OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
        sprintf(Name, "open-%s-mask%08lx", TypeName(DeviceId), (ULONG)Masks[Index]);
        Pin(Name, Error);
        CloseIf(Error, Handle);
    }
    for (Version = 0; Version <= 5; Version++)
    {
        for (Combo = 0; Combo < 4; Combo++)
        {
            memset(&Parameters, 0, sizeof(Parameters));
            Parameters.Version = (OPEN_VIRTUAL_DISK_VERSION)Version;
            if (Version == OPEN_VIRTUAL_DISK_VERSION_1)
            {
                Parameters.Version1.RWDepth = Combo;
            }
            else if (Version == OPEN_VIRTUAL_DISK_VERSION_2)
            {
                Parameters.Version2.GetInfoOnly = (Combo & 1) != 0;
                Parameters.Version2.ReadOnly = (Combo & 2) != 0;
            }
            else if (Version == OPEN_VIRTUAL_DISK_VERSION_3)
            {
                Parameters.Version3.GetInfoOnly = (Combo & 1) != 0;
                Parameters.Version3.ReadOnly = (Combo & 2) != 0;
            }
            Error = Open(DeviceId, Path, Version == OPEN_VIRTUAL_DISK_VERSION_1 ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_NONE,
                         OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
            sprintf(Name, "open-%s-v%lu-%lu", TypeName(DeviceId), Version, Combo);
            Pin(Name, Error);
            CloseIf(Error, Handle);
        }
    }
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_3;
    Parameters.Version3.ReadOnly = TRUE;
    Parameters.Version3.ResiliencyGuid.Data1 = 0x12345678;
    Error = Open(DeviceId, Path, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    sprintf(Name, "open-%s-v3-resiliency", TypeName(DeviceId));
    Pin(Name, Error);
    CloseIf(Error, Handle);
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_3;
    Parameters.Version3.ReadOnly = TRUE;
    Parameters.Version3.SnapshotId.Data1 = 0x12345678;
    Error = Open(DeviceId, Path, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    sprintf(Name, "open-%s-v3-snapshot", TypeName(DeviceId));
    Pin(Name, Error);
    CloseIf(Error, Handle);
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.ReadOnly = TRUE;
    Error = Open(DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    sprintf(Name, "open-%s-v2-with-mask", TypeName(DeviceId));
    Pin(Name, Error);
    CloseIf(Error, Handle);
}

static void BlankFile(ULONG DeviceId)
{
    union
    {
        GET_VIRTUAL_DISK_INFO Info;
        UCHAR Bytes[512];
    } u;
    static const GET_VIRTUAL_DISK_INFO_VERSION Versions[] =
    {
        GET_VIRTUAL_DISK_INFO_SIZE, GET_VIRTUAL_DISK_INFO_IDENTIFIER, GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE,
        GET_VIRTUAL_DISK_INFO_PROVIDER_SUBTYPE, GET_VIRTUAL_DISK_INFO_VIRTUAL_DISK_ID
    };
    WCHAR Path[MAX_PATH];
    char Name[96];
    HANDLE Handle;
    ULONG Index, Size;
    DWORD Error;

    MakePath(Path, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD ? L"lntapiblank.vhd" : L"lntapiblank.vhdx");
    ok(MakeImage(DeviceId, Path), "cannot make %ls\n", Path);
    Error = Open(DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE, NULL, &Handle);
    sprintf(Name, "blank-%s-open", TypeName(DeviceId));
    Pin(Name, Error);
    if (Error == ERROR_SUCCESS)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Versions); Index++)
        {
            memset(&u, 0, sizeof(u));
            u.Info.Version = Versions[Index];
            Size = sizeof(u);
            Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
            sprintf(Name, "blank-%s-info%u", TypeName(DeviceId), Versions[Index]);
            Pin(Name, Error);
        }
        Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
        sprintf(Name, "blank-%s-attach", TypeName(DeviceId));
        Pin(Name, Error);
        if (Error == ERROR_SUCCESS)
            pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        sprintf(Name, "blank-%s-exists-open", TypeName(DeviceId));
        Pin(Name, GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES);
        CloseHandle(Handle);
    }
    sprintf(Name, "blank-%s-exists-closed", TypeName(DeviceId));
    Pin(Name, GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES);
    DeleteFileW(Path);
}

static void CreateValidation(ULONG DeviceId)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    WCHAR Path[MAX_PATH], Source[MAX_PATH];
    char Name[96];
    HANDLE Handle;
    ULONG Version, Variant;
    DWORD Error;

    MakePath(Path, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? L"lntapicreate.iso" :
                   DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD ? L"lntapicreate.vhd" : L"lntapicreate.vhdx");
    MakePath(Source, L"lntapisource.vhdx");
    {
        static const ULONGLONG Alignments[] = { 512, 4096, 64 * 1024, 2 * 1024 * 1024, 4 * 1024 * 1024 };
        ULONG Index;

        for (Index = 0; Index < RTL_NUMBER_OF(Alignments); Index++)
        {
            memset(&Parameters, 0, sizeof(Parameters));
            Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_4;
            Parameters.Version4.MaximumSize = VHD_SIZE;
            Parameters.Version4.DataAlignment = Alignments[Index];
            Error = CreateImage(DeviceId, Path, FALSE, &Parameters, &Handle);
            sprintf(Name, "create-%s-v4-align%I64u", TypeName(DeviceId), Alignments[Index]);
            Pin(Name, Error);
            CloseIf(Error, Handle);
            DeleteFileW(Path);
        }
    }
    for (Version = 0; Version <= 5; Version++)
    {
        for (Variant = 0; Variant < 3; Variant++)
        {
            memset(&Parameters, 0, sizeof(Parameters));
            Parameters.Version = (CREATE_VIRTUAL_DISK_VERSION)Version;
            switch (Version)
            {
                case CREATE_VIRTUAL_DISK_VERSION_1:
                    Parameters.Version1.MaximumSize = VHD_SIZE;
                    if (Variant == 1)
                        Parameters.Version1.BlockSizeInBytes = 512 * 1024;
                    if (Variant == 2)
                        Parameters.Version1.SectorSizeInBytes = 4096;
                    break;
                case CREATE_VIRTUAL_DISK_VERSION_2:
                case CREATE_VIRTUAL_DISK_VERSION_3:
                case CREATE_VIRTUAL_DISK_VERSION_4:
                    Parameters.Version2.MaximumSize = VHD_SIZE;
                    if (Version == CREATE_VIRTUAL_DISK_VERSION_3 && Variant == 1)
                        Parameters.Version3.SourceLimitPath = Source;
                    if (Version == CREATE_VIRTUAL_DISK_VERSION_3 && Variant == 2)
                        Parameters.Version3.BackingStorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
                    if (Version == CREATE_VIRTUAL_DISK_VERSION_4 && Variant == 1)
                        Parameters.Version4.DataAlignment = 1024 * 1024;
                    if (Version == CREATE_VIRTUAL_DISK_VERSION_4 && Variant == 2)
                        Parameters.Version4.PmemAddressAbstractionType.Data1 = 0x12345678;
                    break;
                default:
                    if (Variant)
                        continue;
                    break;
            }
            Error = CreateImage(DeviceId, Path, FALSE, &Parameters, &Handle);
            sprintf(Name, "create-%s-v%lu-%lu", TypeName(DeviceId), Version, Variant);
            Pin(Name, Error);
            CloseIf(Error, Handle);
            DeleteFileW(Path);
        }
    }
}

static DWORD AttachPath(HANDLE Handle, ATTACH_VIRTUAL_DISK_FLAG Flags, PATTACH_VIRTUAL_DISK_PARAMETERS Parameters,
                        PSECURITY_DESCRIPTOR Sd, PWSTR Path)
{
    ULONG Size = MAX_PATH * sizeof(WCHAR);
    DWORD Error;

    Path[0] = 0;
    Error = pAttachVirtualDisk(Handle, Sd, Flags, 0, Parameters, NULL);
    if (Error == ERROR_SUCCESS)
        pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    return Error;
}

static void Detach(HANDLE Handle, PCWSTR Path)
{
    pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    if (Path[0])
        WaitDevice(Path, FALSE);
}

static void AttachValidation(ULONG DeviceId, PCWSTR Image)
{
    ATTACH_VIRTUAL_DISK_PARAMETERS Parameters;
    ATTACH_VIRTUAL_DISK_FLAG Base = DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY : 0;
    WCHAR Path[MAX_PATH];
    char Name[96];
    HANDLE Handle;
    ULONG Index, Version;
    DWORD Error;

    for (Index = 3; Index <= 10; Index++)
    {
        Error = Open(DeviceId, Image, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_ALL,
                     OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
        if (Error != ERROR_SUCCESS)
        {
            sprintf(Name, "attach-%s-flag%x-open", TypeName(DeviceId), 1u << Index);
            Pin(Name, Error);
            continue;
        }
        Error = AttachPath(Handle, Base | (ATTACH_VIRTUAL_DISK_FLAG)(1u << Index), NULL, NULL, Path);
        sprintf(Name, "attach-%s-flag%x", TypeName(DeviceId), 1u << Index);
        Pin(Name, Error);
        if (Error == ERROR_SUCCESS)
            Detach(Handle, Path);
        CloseHandle(Handle);
    }
    for (Version = 0; Version <= 3; Version++)
    {
        for (Index = 0; Index < 2; Index++)
        {
            Error = Open(DeviceId, Image, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
            if (Error != ERROR_SUCCESS)
                continue;
            memset(&Parameters, 0, sizeof(Parameters));
            Parameters.Version = (ATTACH_VIRTUAL_DISK_VERSION)Version;
            if (Version == ATTACH_VIRTUAL_DISK_VERSION_2)
            {
                Parameters.Version2.RestrictedOffset = Index ? 2048 : 0;
                Parameters.Version2.RestrictedLength = Index ? 4096 : 0;
            }
            Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY |
                                       (Index && Version == ATTACH_VIRTUAL_DISK_VERSION_2 ? ATTACH_VIRTUAL_DISK_FLAG_RESTRICTED_RANGE : 0),
                               &Parameters, NULL, Path);
            sprintf(Name, "attach-%s-v%lu-%lu", TypeName(DeviceId), Version, Index);
            Pin(Name, Error);
            if (Error == ERROR_SUCCESS)
                Detach(Handle, Path);
            CloseHandle(Handle);
        }
    }
    Error = Open(DeviceId, Image, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    if (Error == ERROR_SUCCESS)
    {
        Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | 0x00000800, NULL, NULL, Path);
        sprintf(Name, "attach-%s-flag800", TypeName(DeviceId));
        Pin(Name, Error);
        if (Error == ERROR_SUCCESS)
            Detach(Handle, Path);
        CloseHandle(Handle);
    }
}

static BOOL ReadAt(HANDLE Device, ULONG64 Offset, PVOID Buffer, ULONG Length)
{
    LARGE_INTEGER Position;
    DWORD Read = 0;

    Position.QuadPart = Offset;
    return SetFilePointerEx(Device, Position, NULL, FILE_BEGIN) && ReadFile(Device, Buffer, Length, &Read, NULL) && Read == Length;
}

static BOOL ImageBytes(PCWSTR Image, ULONG64 Offset, PVOID Buffer, ULONG Length)
{
    HANDLE File = CreateFileW(Image, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    BOOL Ret;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = ReadAt(File, Offset, Buffer, Length);
    CloseHandle(File);
    return Ret;
}

static void IoctlPin(HANDLE Device, PCSTR Name, ULONG Code)
{
    UCHAR Out[1024];
    STORAGE_PROPERTY_QUERY Query;
    DWORD Returned = 0;
    BOOL Ret;

    memset(&Query, 0, sizeof(Query));
    Ret = DeviceIoControl(Device, Code, Code == IOCTL_STORAGE_QUERY_PROPERTY ? &Query : NULL,
                          Code == IOCTL_STORAGE_QUERY_PROPERTY ? sizeof(Query) : 0, Out, sizeof(Out), &Returned, NULL);
    Pin(Name, Ret ? 0 : GetLastError());
}

static BOOL AttachedListHas(PCWSTR Image)
{
    WCHAR Paths[2048], *Item;
    ULONG Size = sizeof(Paths);

    memset(Paths, 0, sizeof(Paths));
    if (pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Paths) != ERROR_SUCCESS)
        return FALSE;
    for (Item = Paths; *Item; Item += wcslen(Item) + 1)
    {
        if (!lstrcmpiW(Item, Image))
            return TRUE;
    }
    return FALSE;
}

static void NonPnp(ULONG DeviceId, PCWSTR Image)
{
    WCHAR Path[MAX_PATH];
    UCHAR Sector[2048], Expect[2048];
    GET_LENGTH_INFORMATION Length;
    DISK_GEOMETRY Geometry;
    PCSTR Type = TypeName(DeviceId);
    ULONG SectorSize = DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? 2048 : 512;
    ULONG64 SectorOffset = DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? 16 * 2048 : 0;
    char Name[96];
    HANDLE Handle, Device;
    DWORD Error, Returned;
    GUID Guid;
    BOOL Ret;

    Error = Open(DeviceId, Image, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_ALL,
                 OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "%s non-PnP open: %lu\n", Type, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_NON_PNP |
                               (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY : 0), NULL, NULL, Path);
    sprintf(Name, "nonpnp-%s-attach", Type);
    Pin(Name, Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }
    sprintf(Name, "nonpnp-%s-path-form", Type);
    Pin(Name, !wcsncmp(Path, L"\\\\.\\VhdHardDisk{", 16) && wcslen(Path) == 16 + 36 + 1 && Path[52] == L'}' &&
              CLSIDFromString((LPCOLESTR)(Path + 15), &Guid) == NOERROR);
    sprintf(Name, "nonpnp-%s-listed", Type);
    Pin(Name, AttachedListHas(Image));
    Device = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    sprintf(Name, "nonpnp-%s-open-attributes", Type);
    Pin(Name, Device == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (Device != INVALID_HANDLE_VALUE)
    {
        LONG (NTAPI *pNtQueryVolumeInformationFile)(HANDLE, TEST_IO_STATUS_BLOCK *, PVOID, ULONG, ULONG);
        TEST_FS_DEVICE_INFORMATION DeviceInfo;
        TEST_IO_STATUS_BLOCK Iosb;

        pNtQueryVolumeInformationFile = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryVolumeInformationFile");
        memset(&DeviceInfo, 0, sizeof(DeviceInfo));
        if (pNtQueryVolumeInformationFile &&
            pNtQueryVolumeInformationFile(Device, &Iosb, &DeviceInfo, sizeof(DeviceInfo), TEST_FILE_FS_DEVICE_INFORMATION) >= 0)
        {
            sprintf(Name, "nonpnp-%s-device-type", Type);
            Pin(Name, DeviceInfo.DeviceType);
            sprintf(Name, "nonpnp-%s-device-characteristics", Type);
            Pin(Name, DeviceInfo.Characteristics);
        }
        CloseHandle(Device);
    }
    Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    sprintf(Name, "nonpnp-%s-open", Type);
    Pin(Name, Device == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (Device != INVALID_HANDLE_VALUE)
    {
        sprintf(Name, "nonpnp-%s-read", Type);
        Ret = ReadAt(Device, SectorOffset, Sector, SectorSize);
        Pin(Name, Ret ? 0 : GetLastError());
        if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
        {
            sprintf(Name, "nonpnp-%s-read-matches", Type);
            Pin(Name, Ret && ImageBytes(Image, SectorOffset, Expect, SectorSize) && !memcmp(Sector, Expect, SectorSize));
        }
        Ret = DeviceIoControl(Device, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &Length, sizeof(Length), &Returned, NULL);
        sprintf(Name, "nonpnp-%s-length", Type);
        Pin(Name, Ret ? (ULONG)(Length.Length.QuadPart / 512) : 0xFFFFFFFF);
        Ret = DeviceIoControl(Device, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL);
        sprintf(Name, "nonpnp-%s-geometry", Type);
        Pin(Name, Ret ? 0 : GetLastError());
        if (Ret)
        {
            sprintf(Name, "nonpnp-%s-geometry-cylinders", Type);
            Pin(Name, (ULONG)Geometry.Cylinders.QuadPart);
            sprintf(Name, "nonpnp-%s-geometry-media", Type);
            Pin(Name, Geometry.MediaType);
            sprintf(Name, "nonpnp-%s-geometry-tracks", Type);
            Pin(Name, Geometry.TracksPerCylinder);
            sprintf(Name, "nonpnp-%s-geometry-sectors", Type);
            Pin(Name, Geometry.SectorsPerTrack);
            sprintf(Name, "nonpnp-%s-geometry-bytes", Type);
            Pin(Name, Geometry.BytesPerSector);
        }
        sprintf(Name, "nonpnp-%s-cdgeometry", Type);
        IoctlPin(Device, Name, IOCTL_CDROM_GET_DRIVE_GEOMETRY);
        sprintf(Name, "nonpnp-%s-devnumber", Type);
        IoctlPin(Device, Name, IOCTL_STORAGE_GET_DEVICE_NUMBER);
        sprintf(Name, "nonpnp-%s-property", Type);
        IoctlPin(Device, Name, IOCTL_STORAGE_QUERY_PROPERTY);
        sprintf(Name, "nonpnp-%s-partition", Type);
        IoctlPin(Device, Name, IOCTL_DISK_GET_PARTITION_INFO_EX);
        sprintf(Name, "nonpnp-%s-iswritable", Type);
        IoctlPin(Device, Name, IOCTL_DISK_IS_WRITABLE);
        sprintf(Name, "nonpnp-%s-scsiaddress", Type);
        IoctlPin(Device, Name, IOCTL_SCSI_GET_ADDRESS);
        CloseHandle(Device);
    }
    if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        Device = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        sprintf(Name, "nonpnp-%s-open-rw", Type);
        Pin(Name, Device == INVALID_HANDLE_VALUE ? GetLastError() : 0);
        if (Device != INVALID_HANDLE_VALUE)
        {
            LARGE_INTEGER Position;
            DWORD Written = 0;

            memset(Sector, 0x5A, SectorSize);
            Position.QuadPart = 1024 * 1024;
            Ret = SetFilePointerEx(Device, Position, NULL, FILE_BEGIN) && WriteFile(Device, Sector, SectorSize, &Written, NULL);
            sprintf(Name, "nonpnp-%s-write", Type);
            Pin(Name, Ret ? 0 : GetLastError());
            memset(Expect, 0, sizeof(Expect));
            Ret = ReadAt(Device, 1024 * 1024, Expect, SectorSize);
            sprintf(Name, "nonpnp-%s-write-reads-back", Type);
            Pin(Name, Ret && !memcmp(Sector, Expect, SectorSize));
            CloseHandle(Device);
        }
    }
    Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    sprintf(Name, "nonpnp-%s-detach", Type);
    Pin(Name, Error);
    sprintf(Name, "nonpnp-%s-exists-after-detach", Type);
    Pin(Name, DeviceExists(Path));
    CloseHandle(Handle);

    Error = Open(DeviceId, Image, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    if (Error == ERROR_SUCCESS)
    {
        Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_NON_PNP | ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, NULL, NULL, Path);
        CloseHandle(Handle);
        if (Error == ERROR_SUCCESS)
        {
            sprintf(Name, "nonpnp-%s-gone-on-close", Type);
            Pin(Name, WaitDevice(Path, FALSE));
        }
    }
}

static WCHAR DriveLetterOf(ULONG DeviceId, PCWSTR Path)
{
    STORAGE_DEVICE_NUMBER Number;

    if (!GetDeviceNumber(Path, &Number))
        return 0;
    Sleep(2000);
    return DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? FindDriveLetter(Number.DeviceNumber) : FindVhdVolumeLetter(Number.DeviceNumber);
}

static ULONG NoLetterEntries(void)
{
    WCHAR Value[256];
    DWORD Length, Index = 0, Count = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\MountedDevices", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return 0xFFFFFFFF;
    for (;;)
    {
        Length = RTL_NUMBER_OF(Value);
        if (RegEnumValueW(Key, Index++, Value, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (Value[0] == L'#')
            Count++;
    }
    RegCloseKey(Key);
    return Count;
}

static BOOL VolumeGptAttributes(PCWSTR DiskPath, PULONGLONG Attributes)
{
    STORAGE_DEVICE_NUMBER Number;
    VOLUME_DISK_EXTENTS Extents;
    WCHAR Volume[MAX_PATH];
    HANDLE Find, Handle;
    DWORD Returned;
    BOOL Found = FALSE;
    SIZE_T Length;

    if (!GetDeviceNumber(DiskPath, &Number))
        return FALSE;
    Find = FindFirstVolumeW(Volume, RTL_NUMBER_OF(Volume));
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        Length = wcslen(Volume);
        if (Length && Volume[Length - 1] == L'\\')
            Volume[Length - 1] = 0;
        Handle = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            continue;
        if (DeviceIoControl(Handle, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &Extents, sizeof(Extents), &Returned, NULL) &&
            Extents.NumberOfDiskExtents && Extents.Extents[0].DiskNumber == Number.DeviceNumber)
        {
            Found = DeviceIoControl(Handle, IOCTL_VOLUME_GET_GPT_ATTRIBUTES, NULL, 0, Attributes, sizeof(*Attributes), &Returned, NULL);
            if (!Found)
                *Attributes = 0xFFFFFFFF00000000ULL | GetLastError();
            Found = TRUE;
        }
        CloseHandle(Handle);
    } while (!Found && FindNextVolumeW(Find, Volume, RTL_NUMBER_OF(Volume)));
    FindVolumeClose(Find);
    return Found;
}

static void NoDriveLetter(ULONG DeviceId, PCWSTR Image)
{
    ATTACH_VIRTUAL_DISK_FLAG Base = DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY : 0;
    WCHAR Path[MAX_PATH], Volumes[MAX_PATH];
    char Name[96];
    HANDLE Handle;
    ULONG Round;
    DWORD Error;

    ULONG Before = NoLetterEntries();

    for (Round = 0; Round < 3; Round++)
    {
        Error = Open(DeviceId, Image, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_ALL,
                     OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
        if (Error != ERROR_SUCCESS)
            break;
        Error = AttachPath(Handle, Base | (Round == 1 ? 0 : ATTACH_VIRTUAL_DISK_FLAG_NO_DRIVE_LETTER), NULL, NULL, Path);
        sprintf(Name, "noletter-%s-attach%lu", TypeName(DeviceId), Round);
        Pin(Name, Error);
        if (Error == ERROR_SUCCESS)
        {
            sprintf(Name, "noletter-%s-has-letter%lu", TypeName(DeviceId), Round);
            Pin(Name, DriveLetterOf(DeviceId, Path) != 0);
            sprintf(Name, "noletter-%s-hash-entries-attached%lu", TypeName(DeviceId), Round);
            Pin(Name, NoLetterEntries() - Before);
            if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
            {
                ULONGLONG Attributes = 0;

                sprintf(Name, "noletter-%s-gpt-attributes-high%lu", TypeName(DeviceId), Round);
                Pin(Name, VolumeGptAttributes(Path, &Attributes) ? (ULONG)(Attributes >> 32) : 0xDEAD);
                sprintf(Name, "noletter-%s-gpt-attributes-low%lu", TypeName(DeviceId), Round);
                Pin(Name, (ULONG)Attributes);
            }
            if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
            {
                HANDLE Find = FindFirstVolumeW(Volumes, RTL_NUMBER_OF(Volumes));
                ULONG Count = 0;

                if (Find != INVALID_HANDLE_VALUE)
                {
                    do
                        Count++;
                    while (FindNextVolumeW(Find, Volumes, RTL_NUMBER_OF(Volumes)));
                    FindVolumeClose(Find);
                }
                trace("noletter round %lu: %lu volumes\n", Round, Count);
            }
            Detach(Handle, Path);
            Sleep(1000);
            sprintf(Name, "noletter-%s-hash-entries-detached%lu", TypeName(DeviceId), Round);
            Pin(Name, NoLetterEntries() - Before);
        }
        CloseHandle(Handle);
    }
}

static BOOL ReadSecurity(PCWSTR Path, BOOL Object, PSECURITY_DESCRIPTOR *Sd, PWSTR *Text)
{
    SECURITY_INFORMATION Info = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    HANDLE Handle;
    DWORD Error;

    *Sd = NULL;
    *Text = NULL;
    if (Object)
    {
        Handle = CreateFileW(Path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            return FALSE;
        Error = GetSecurityInfo(Handle, SE_KERNEL_OBJECT, Info, NULL, NULL, NULL, NULL, Sd);
        CloseHandle(Handle);
    }
    else
    {
        Error = GetNamedSecurityInfoW((LPWSTR)Path, SE_FILE_OBJECT, Info, NULL, NULL, NULL, NULL, Sd);
    }
    if (Error != ERROR_SUCCESS)
        return FALSE;
    return ConvertSecurityDescriptorToStringSecurityDescriptorW(*Sd, SDDL_REVISION_1, Info, Text, NULL);
}

static void FreeSecurity(PSECURITY_DESCRIPTOR Sd, PWSTR Text)
{
    if (Sd)
        LocalFree(Sd);
    if (Text)
        LocalFree(Text);
}

static BOOL SameAcesWithoutInheritance(PSECURITY_DESCRIPTOR Volume, PSECURITY_DESCRIPTOR File)
{
    BOOL Present1, Present2, Defaulted;
    PACL Acl1, Acl2;
    ULONG Index;

    if (!GetSecurityDescriptorDacl(Volume, &Present1, &Acl1, &Defaulted) ||
        !GetSecurityDescriptorDacl(File, &Present2, &Acl2, &Defaulted) || !Present1 || !Present2 || !Acl1 || !Acl2 ||
        Acl1->AceCount != Acl2->AceCount)
    {
        return FALSE;
    }
    for (Index = 0; Index < Acl1->AceCount; Index++)
    {
        PACE_HEADER A, B;

        if (!GetAce(Acl1, Index, (PVOID *)&A) || !GetAce(Acl2, Index, (PVOID *)&B))
            return FALSE;
        if (A->AceType != B->AceType || A->AceSize != B->AceSize || A->AceFlags != (B->AceFlags & ~INHERITED_ACE) ||
            memcmp(A + 1, B + 1, A->AceSize - sizeof(ACE_HEADER)))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static void PinOwnerGroup(PCSTR Prefix, PSECURITY_DESCRIPTOR Sd)
{
    PSID Owner = NULL, Group = NULL;
    BOOL Defaulted;
    PWSTR Text;
    char Name[96];

    GetSecurityDescriptorOwner(Sd, &Owner, &Defaulted);
    GetSecurityDescriptorGroup(Sd, &Group, &Defaulted);
    sprintf(Name, "%s-owner", Prefix);
    if (Owner && ConvertSidToStringSidW(Owner, &Text))
    {
        PinText(Name, Text);
        LocalFree(Text);
    }
    sprintf(Name, "%s-group", Prefix);
    if (Group && ConvertSidToStringSidW(Group, &Text))
    {
        PinText(Name, Text);
        LocalFree(Text);
    }
}

static void PinOpen(PCSTR Prefix, PCSTR Suffix, PCWSTR Path, DWORD Access, DWORD Flags)
{
    char Name[160];
    HANDLE Probe;

    Probe = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, Flags, NULL);
    sprintf(Name, "%s-%s", Prefix, Suffix);
    Pin(Name, Probe == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (Probe != INVALID_HANDLE_VALUE)
        CloseHandle(Probe);
}

static const GUID TestCdRomInterface = { 0x53f56308, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

static HANDLE RestrictedToken(void)
{
    BYTE UserBuffer[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)], Admins[SECURITY_MAX_SID_SIZE];
    SID_AND_ATTRIBUTES Disable[2];
    HANDLE Token, Restricted = NULL;
    DWORD Size = sizeof(Admins);

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ASSIGN_PRIMARY, &Token))
        return NULL;
    if (GetTokenInformation(Token, TokenUser, UserBuffer, sizeof(UserBuffer), &Size) &&
        (Size = sizeof(Admins), CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Admins, &Size)))
    {
        Disable[0].Sid = ((PTOKEN_USER)UserBuffer)->User.Sid;
        Disable[0].Attributes = 0;
        Disable[1].Sid = Admins;
        Disable[1].Attributes = 0;
        if (!CreateRestrictedToken(Token, 0, 2, Disable, 0, NULL, 0, NULL, &Restricted))
            Restricted = NULL;
    }
    CloseHandle(Token);
    return Restricted;
}

static void PinRestrictedOpen(PCSTR Prefix, PCSTR Suffix, PCWSTR Path, DWORD Access, DWORD Flags)
{
    HANDLE Token = RestrictedToken();
    char Name[160];

    if (!Token)
    {
        sprintf(Name, "%s-%s-token", Prefix, Suffix);
        Pin(Name, GetLastError());
        return;
    }
    if (ImpersonateLoggedOnUser(Token))
    {
        PinOpen(Prefix, Suffix, Path, Access, Flags);
        RevertToSelf();
    }
    CloseHandle(Token);
}

static void PinDeviceSecurity(PCSTR Prefix, PCSTR Suffix, PCWSTR Path, PSECURITY_DESCRIPTOR FileSd)
{
    PSECURITY_DESCRIPTOR Sd;
    char Name[160];
    PWSTR Sddl;
    BOOL FileAcl;

    sprintf(Name, "%s-%s", Prefix, Suffix);
    if (!ReadSecurity(Path, TRUE, &Sd, &Sddl))
    {
        Pin(Name, GetLastError());
        return;
    }
    FileAcl = FileSd && SameAcesWithoutInheritance(Sd, FileSd);
    sprintf(Name, "%s-%s-is-file-acl", Prefix, Suffix);
    Pin(Name, FileAcl);
    sprintf(Name, "%s-%s", Prefix, Suffix);
    if (FileAcl)
        PinOwnerGroup(Name, Sd);
    else
        PinText(Name, Sddl);
    FreeSecurity(Sd, Sddl);
}

static void CdOpenProbe(PCSTR Prefix, PCWSTR Path, PSECURITY_DESCRIPTOR FileSd)
{
    WCHAR Child[MAX_PATH], Text[512], Letter;
    STORAGE_DEVICE_NUMBER Number, Other;
    SP_DEVICE_INTERFACE_DATA Interface;
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    DWORD Type, Size, Index;
    char Name[160];

    Sleep(3000);
    PinOpen(Prefix, "device-open", Path, GENERIC_READ, 0);
    PinOpen(Prefix, "device-direct-open", Path, FILE_READ_ATTRIBUTES, 0);
    PinOpen(Prefix, "device-zero-open", Path, 0, 0);
    PinOpen(Prefix, "device-read-control-open", Path, READ_CONTROL, 0);
    wsprintfW(Child, L"%ls\\", Path);
    PinOpen(Prefix, "root-open", Child, GENERIC_READ, FILE_FLAG_BACKUP_SEMANTICS);
    wsprintfW(Child, L"%ls\\HELLO.TXT", Path);
    PinOpen(Prefix, "file-open", Child, GENERIC_READ, 0);
    PinDeviceSecurity(Prefix, "device-late", Path, FileSd);

    Letter = DriveLetterOf(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Path);
    sprintf(Name, "%s-letter", Prefix);
    Pin(Name, Letter != 0);
    if (Letter)
    {
        WCHAR Label[MAX_PATH], FsName[MAX_PATH];
        DWORD Serial, MaxLength, FsFlags;

        wsprintfW(Child, L"\\\\.\\%c:", Letter);
        PinOpen(Prefix, "letter-direct-open", Child, FILE_READ_ATTRIBUTES, 0);
        PinOpen(Prefix, "letter-open", Child, GENERIC_READ, 0);
        wsprintfW(Child, L"%c:\\", Letter);
        sprintf(Name, "%s-letter-volume-information", Prefix);
        Pin(Name, GetVolumeInformationW(Child, Label, MAX_PATH, &Serial, &MaxLength, &FsFlags, FsName, MAX_PATH) ? 0 : GetLastError());
        sprintf(Name, "%s-letter-drive-type", Prefix);
        Pin(Name, GetDriveTypeW(Child));
        wsprintfW(Child, L"%c:\\HELLO.TXT", Letter);
        PinOpen(Prefix, "letter-file-open", Child, GENERIC_READ, 0);
        PinRestrictedOpen(Prefix, "restricted-letter-file-open", Child, GENERIC_READ, 0);
        wsprintfW(Child, L"%c:\\", Letter);
        PinRestrictedOpen(Prefix, "restricted-letter-root-open", Child, GENERIC_READ, FILE_FLAG_BACKUP_SEMANTICS);
        wsprintfW(Child, L"\\\\.\\%c:", Letter);
        PinRestrictedOpen(Prefix, "restricted-letter-direct-open", Child, FILE_READ_ATTRIBUTES, 0);
        GetModuleFileNameW(NULL, Child, MAX_PATH);
        PinRestrictedOpen(Prefix, "restricted-own-exe-open", Child, GENERIC_READ, 0);
        PinRestrictedOpen(Prefix, "restricted-system-root-open", L"C:\\Windows", GENERIC_READ, FILE_FLAG_BACKUP_SEMANTICS);
    }

    if (!GetDeviceNumber(Path, &Number))
        return;
    Set = SetupDiGetClassDevsW(&TestCdRomInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0;; Index++)
    {
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + MAX_PATH * sizeof(WCHAR)];
        BOOL Same;

        Interface.cbSize = sizeof(Interface);
        if (!SetupDiEnumDeviceInterfaces(Set, NULL, &TestCdRomInterface, Index, &Interface))
            break;
        Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
        Detail->cbSize = sizeof(*Detail);
        Data.cbSize = sizeof(Data);
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Interface, Detail, sizeof(Buffer), NULL, &Data))
            continue;
        Same = GetDeviceNumber(Detail->DevicePath, &Other) && Other.DeviceNumber == Number.DeviceNumber;
        if (!Same)
            continue;
        memset(Text, 0, sizeof(Text));
        sprintf(Name, "%s-devnode-security", Prefix);
        if (SetupDiGetDeviceRegistryPropertyW(Set, &Data, SPDRP_SECURITY_SDS, &Type, (PBYTE)Text, sizeof(Text) - sizeof(WCHAR), &Size))
            PinText(Name, Text);
        else
            Pin(Name, GetLastError());
        memset(Text, 0, sizeof(Text));
        if (SetupDiGetDeviceRegistryPropertyW(Set, &Data, SPDRP_PHYSICAL_DEVICE_OBJECT_NAME, &Type, (PBYTE)Text,
                                              sizeof(Text) - sizeof(WCHAR), &Size))
        {
            wsprintfW(Child, L"\\\\?\\GLOBALROOT%ls", Text);
            PinDeviceSecurity(Prefix, "pdo-sd", Child, FileSd);
            PinOpen(Prefix, "pdo-direct-open", Child, FILE_READ_ATTRIBUTES, 0);
            PinOpen(Prefix, "pdo-open", Child, GENERIC_READ, 0);
        }
        break;
    }
    SetupDiDestroyDeviceInfoList(Set);
}

static void AttachSecurity(PCWSTR Vhdx, PCWSTR Iso)
{
    static const struct { PCSTR Name; PCWSTR Sddl; ATTACH_VIRTUAL_DISK_FLAG Flags; } Cases[] =
    {
        { "default", NULL, 0 },
        { "system-only", L"O:BAG:SYD:P(A;;GA;;;SY)", 0 },
        { "no-sd", NULL, ATTACH_VIRTUAL_DISK_FLAG_NO_SECURITY_DESCRIPTOR },
        { "no-sd-with-sd", L"O:BAG:SYD:P(A;;GA;;;SY)", ATTACH_VIRTUAL_DISK_FLAG_NO_SECURITY_DESCRIPTOR },
    };
    PSECURITY_DESCRIPTOR FileSd, VolumeSd, DiskSd, SystemSd, Given, IsoSd;
    PWSTR FileText, VolumeText, DiskText, SystemText, IsoText;
    WCHAR Path[MAX_PATH], Volume[] = L"\\\\.\\A:";
    char Name[96];
    HANDLE Handle, Probe;
    ULONG Index;
    DWORD Error;
    WCHAR Letter;

    ok(ReadSecurity(Iso, FALSE, &IsoSd, &IsoText), "no security for %ls\n", Iso);
    ok(ReadSecurity(L"\\\\.\\C:", TRUE, &SystemSd, &SystemText), "no security for C:\n");
    if (SystemText)
        PinText("security-c-volume", SystemText);
    ok(ReadSecurity(Vhdx, FALSE, &FileSd, &FileText), "no security for %ls\n", Vhdx);
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Given = NULL;
        if (Cases[Index].Sddl && !ConvertStringSecurityDescriptorToSecurityDescriptorW(Cases[Index].Sddl, SDDL_REVISION_1, &Given, NULL))
            continue;
        Error = Open(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx, VIRTUAL_DISK_ACCESS_ALL, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
        if (Error == ERROR_SUCCESS)
        {
            Error = AttachPath(Handle, Cases[Index].Flags, NULL, Given, Path);
            sprintf(Name, "security-vhdx-%s-attach", Cases[Index].Name);
            Pin(Name, Error);
            if (Error == ERROR_SUCCESS)
            {
                if (ReadSecurity(Path, TRUE, &DiskSd, &DiskText))
                {
                    sprintf(Name, "security-vhdx-%s-disk", Cases[Index].Name);
                    PinText(Name, DiskText);
                    FreeSecurity(DiskSd, DiskText);
                }
                Letter = DriveLetterOf(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path);
                sprintf(Name, "security-vhdx-%s-letter", Cases[Index].Name);
                Pin(Name, Letter != 0);
                if (Letter)
                {
                    Volume[4] = Letter;
                    if (ReadSecurity(Volume, TRUE, &VolumeSd, &VolumeText))
                    {
                        sprintf(Name, "security-vhdx-%s-volume-is-file-acl", Cases[Index].Name);
                        Pin(Name, FileSd && SameAcesWithoutInheritance(VolumeSd, FileSd));
                        sprintf(Name, "security-vhdx-%s-volume-is-c", Cases[Index].Name);
                        Pin(Name, SystemText && !wcscmp(VolumeText, SystemText));
                        if (Cases[Index].Sddl)
                        {
                            sprintf(Name, "security-vhdx-%s-volume", Cases[Index].Name);
                            PinText(Name, VolumeText);
                        }
                        sprintf(Name, "security-vhdx-%s-volume", Cases[Index].Name);
                        PinOwnerGroup(Name, VolumeSd);
                        FreeSecurity(VolumeSd, VolumeText);
                    }
                    else
                    {
                        sprintf(Name, "security-vhdx-%s-volume-read", Cases[Index].Name);
                        Pin(Name, GetLastError());
                    }
                    Probe = CreateFileW(Volume, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
                    sprintf(Name, "security-vhdx-%s-volume-open", Cases[Index].Name);
                    Pin(Name, Probe == INVALID_HANDLE_VALUE ? GetLastError() : 0);
                    if (Probe != INVALID_HANDLE_VALUE)
                        CloseHandle(Probe);
                }
                Detach(Handle, Path);
            }
            CloseHandle(Handle);
        }
        Error = OpenIso(Iso, VIRTUAL_DISK_ACCESS_READ, &Handle);
        if (Error == ERROR_SUCCESS)
        {
            Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | Cases[Index].Flags, NULL, Given, Path);
            sprintf(Name, "security-iso-%s-attach", Cases[Index].Name);
            Pin(Name, Error);
            if (Error == ERROR_SUCCESS)
            {
                if (ReadSecurity(Path, TRUE, &DiskSd, &DiskText))
                {
                    trace("security-iso-%s-device right after the attach: %ls\n", Cases[Index].Name, DiskText);
                    FreeSecurity(DiskSd, DiskText);
                }
                sprintf(Name, "security-iso-%s", Cases[Index].Name);
                CdOpenProbe(Name, Path, IsoSd);
                Detach(Handle, Path);
            }
            CloseHandle(Handle);
        }
        if (Given)
            LocalFree(Given);
    }
    FreeSecurity(FileSd, FileText);
    FreeSecurity(SystemSd, SystemText);
    FreeSecurity(IsoSd, IsoText);
}

static void ClassSecurity(PCWSTR Iso)
{
    WCHAR Text[1024], Path[MAX_PATH], Instance[512];
    STORAGE_DEVICE_NUMBER Number;
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    HANDLE Handle;
    DWORD Type, Size, Error;
    ULONG Index;

    memset(Text, 0, sizeof(Text));
    if (SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_CDROM, SPCRP_SECURITY_SDS, &Type, (PBYTE)Text, sizeof(Text) - sizeof(WCHAR), &Size, NULL, NULL))
        PinText("security-cdrom-class", Text);
    else
        Pin("security-cdrom-class-error", GetLastError());
    memset(Text, 0, sizeof(Text));
    if (SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_SECURITY_SDS, &Type, (PBYTE)Text, sizeof(Text) - sizeof(WCHAR), &Size, NULL, NULL))
        PinText("security-disk-class", Text);
    else
        Pin("security-disk-class-error", GetLastError());
    {
        static const GUID UnknownClass = { 0x6f1d3b2a, 0x51c4, 0x4e8b, { 0x9a, 0x27, 0x3c, 0x58, 0xd1, 0x0e, 0x42, 0x7b } };
        WCHAR Small[2];
        BOOL Ret;

        SetLastError(0xDEAD);
        Ret = SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_UPPERFILTERS, &Type, (PBYTE)Text, sizeof(Text), &Size, NULL, NULL);
        Pin("class-property-success", Ret);
        Pin("class-property-success-last-error", GetLastError());
        SetLastError(0);
        Ret = SetupDiGetClassRegistryPropertyW(&UnknownClass, SPCRP_UPPERFILTERS, &Type, (PBYTE)Text, sizeof(Text), &Size, NULL, NULL);
        Pin("class-property-unknown-class", Ret ? 0 : GetLastError());
        SetLastError(0);
        Ret = SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_MAXIMUM_PROPERTY, &Type, (PBYTE)Text, sizeof(Text), &Size, NULL, NULL);
        Pin("class-property-out-of-range", Ret ? 0 : GetLastError());
        SetLastError(0);
        Size = 0;
        Ret = SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_UPPERFILTERS, &Type, (PBYTE)Small, sizeof(Small), &Size, NULL, NULL);
        Pin("class-property-small-buffer", Ret ? 0 : GetLastError());
        Pin("class-property-small-buffer-size", Size);
        Pin("class-property-small-buffer-type", Type);
        SetLastError(0);
        Ret = SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_UPPERFILTERS, &Type, (PBYTE)Text, sizeof(Text), &Size, NULL, (PVOID)1);
        Pin("class-property-reserved", Ret ? 0 : GetLastError());
        SetLastError(0);
        Ret = SetupDiGetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_EXCLUSIVE, &Type, (PBYTE)Text, sizeof(Text), &Size, NULL, NULL);
        Pin("class-property-missing", Ret ? 0 : GetLastError());
        Size = sizeof(Text);
        Pin("cm-class-property-unknown-class",
            CM_Get_Class_Registry_PropertyW((LPGUID)&UnknownClass, CM_CRP_UPPERFILTERS, &Type, Text, &Size, 0, NULL));
        Size = sizeof(Text);
        Pin("cm-class-property-missing",
            CM_Get_Class_Registry_PropertyW((LPGUID)&GUID_DEVCLASS_DISKDRIVE, CM_CRP_EXCLUSIVE, &Type, Text, &Size, 0, NULL));
        Pin("cm-class-property-missing-size", Size);
        Size = sizeof(Small);
        Pin("cm-class-property-small-buffer",
            CM_Get_Class_Registry_PropertyW((LPGUID)&GUID_DEVCLASS_DISKDRIVE, CM_CRP_UPPERFILTERS, &Type, Small, &Size, 0, NULL));
        Pin("cm-class-property-small-buffer-size", Size);
        SetLastError(0);
        Ret = SetupDiSetClassRegistryPropertyW(&GUID_DEVCLASS_DISKDRIVE, SPCRP_MAXIMUM_PROPERTY, (PBYTE)Text, sizeof(WCHAR), NULL, NULL);
        Pin("class-property-set-out-of-range", Ret ? 0 : GetLastError());
    }

    for (Index = 0; Index < 10; Index++)
    {
        UCHAR Descriptor[512];
        STORAGE_PROPERTY_QUERY Query;
        PSECURITY_DESCRIPTOR Sd;
        PWSTR Sddl;
        DWORD Returned;

        wsprintfW(Path, L"\\\\.\\CDROM%lu", Index);
        Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            continue;
        memset(&Query, 0, sizeof(Query));
        memset(Descriptor, 0, sizeof(Descriptor));
        Returned = 0;
        DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), Descriptor, sizeof(Descriptor), &Returned, NULL);
        CloseHandle(Handle);
        if (Returned >= sizeof(STORAGE_DEVICE_DESCRIPTOR) && ((PSTORAGE_DEVICE_DESCRIPTOR)Descriptor)->ProductIdOffset &&
            strstr((PCSTR)Descriptor + ((PSTORAGE_DEVICE_DESCRIPTOR)Descriptor)->ProductIdOffset, "Virtual DVD"))
        {
            continue;
        }
        if (ReadSecurity(Path, TRUE, &Sd, &Sddl))
        {
            PinText("security-real-cdrom-device", Sddl);
            FreeSecurity(Sd, Sddl);
        }
        break;
    }

    Error = OpenIso(Iso, VIRTUAL_DISK_ACCESS_READ, &Handle);
    if (Error != ERROR_SUCCESS)
        return;
    if (AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, NULL, NULL, Path) == ERROR_SUCCESS && GetDeviceNumber(Path, &Number))
    {
        Set = SetupDiGetClassDevsW(&GUID_DEVCLASS_CDROM, NULL, NULL, DIGCF_PRESENT);
        for (Index = 0; Set != INVALID_HANDLE_VALUE; Index++)
        {
            Data.cbSize = sizeof(Data);
            if (!SetupDiEnumDeviceInfo(Set, Index, &Data))
                break;
            if (!SetupDiGetDeviceInstanceIdW(Set, &Data, Instance, RTL_NUMBER_OF(Instance), NULL))
                continue;
            CharUpperW(Instance);
            if (!wcsstr(Instance, L"VIRTUAL_DVD"))
                continue;
            memset(Text, 0, sizeof(Text));
            if (SetupDiGetDeviceRegistryPropertyW(Set, &Data, SPDRP_SECURITY_SDS, &Type, (PBYTE)Text, sizeof(Text) - sizeof(WCHAR), &Size))
                PinText("security-cdrom-device-property", Text);
            else
                Pin("security-cdrom-device-property-error", GetLastError());
            break;
        }
        if (Set != INVALID_HANDLE_VALUE)
            SetupDiDestroyDeviceInfoList(Set);
        Detach(Handle, Path);
    }
    CloseHandle(Handle);
}

static void AllAttachedSizes(PCWSTR Iso)
{
    static const ULONG Sizes[] = { 0, 1, 2, 8, 9, 10, 11, 12, 20, 64 };
    WCHAR Path[MAX_PATH], Buffer[1024], *Item;
    ULONG Index, Size, Full, Chars = 0;
    char Name[96];
    HANDLE Handle;
    DWORD Error;

    Size = 20;
    Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, NULL);
    Pin("allattached-none-null-error", Error);
    Pin("allattached-none-null-size", Size);
    Size = sizeof(Buffer);
    Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Buffer);
    Pin("allattached-none-error", Error);
    Pin("allattached-none-size", Size);
    Error = OpenIso(Iso, VIRTUAL_DISK_ACCESS_READ, &Handle);
    if (Error != ERROR_SUCCESS)
        return;
    Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, NULL, NULL, Path);
    if (Error == ERROR_SUCCESS)
    {
        Full = sizeof(Buffer);
        memset(Buffer, 0, sizeof(Buffer));
        Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Full, Buffer);
        Pin("allattached-one-error", Error);
        for (Item = Buffer; *Item; Item += wcslen(Item) + 1)
            Chars += (ULONG)wcslen(Item) + 1;
        Pin("allattached-one-size-is-formula", Full == (Chars + 5) * sizeof(WCHAR));
        Pin("allattached-one-is-image", !lstrcmpiW(Buffer, Iso));
        for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
        {
            Size = Sizes[Index];
            Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Buffer);
            sprintf(Name, "allattached-one-in%lu-error", Sizes[Index]);
            Pin(Name, Error);
            sprintf(Name, "allattached-one-in%lu-size", Sizes[Index]);
            Pin(Name, Size == Full ? 1 : Size == 10 ? 2 : 0);
        }
        Size = 20;
        Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, NULL);
        Pin("allattached-one-null-error", Error);
        Pin("allattached-one-null-size", Size == Full ? 1 : Size == 10 ? 2 : 0);
        Size = Full;
        Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Buffer);
        Pin("allattached-one-exact-error", Error);
        Size = Full - sizeof(WCHAR);
        Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Buffer);
        Pin("allattached-one-exact-minus-1-error", Error);
        sprintf(Name, "allattached-one-exact-minus-1-size");
        Pin(Name, Size == Full ? 1 : Size == 10 ? 2 : 0);
        Detach(Handle, Path);
    }
    CloseHandle(Handle);
}

static void HostStorageInfo(PCSTR Prefix, PCWSTR Path)
{
    STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Alignment;
    PARTITION_INFORMATION_EX Partition;
    STORAGE_PROPERTY_QUERY Query;
    FILE_STORAGE_INFO Info;
    WCHAR Volume[] = L"\\\\.\\A:";
    ULONGLONG Start, Physical, Expected;
    HANDLE File, Device;
    DWORD Returned;
    char Name[96];
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    memset(&Info, 0xCC, sizeof(Info));
    Ret = GetFileInformationByHandleEx(File, FileStorageInfo, &Info, sizeof(Info));
    sprintf(Name, "%s-storage-info", Prefix);
    Pin(Name, Ret ? 0 : GetLastError());
    CloseHandle(File);
    if (!Ret)
        return;
    trace("%s storage info: logical %lu atomic %lu performance %lu fs %lu flags 0x%lx sector offset %lu partition offset %lu\n",
          Prefix, Info.LogicalBytesPerSector, Info.PhysicalBytesPerSectorForAtomicity, Info.PhysicalBytesPerSectorForPerformance,
          Info.FileSystemEffectivePhysicalBytesPerSectorForAtomicity, Info.Flags, Info.ByteOffsetForSectorAlignment,
          Info.ByteOffsetForPartitionAlignment);

    Volume[4] = Path[0];
    Device = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
        return;
    memset(&Query, 0, sizeof(Query));
    Query.PropertyId = StorageAccessAlignmentProperty;
    Query.QueryType = PropertyStandardQuery;
    memset(&Alignment, 0, sizeof(Alignment));
    Ret = DeviceIoControl(Device, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &Alignment, sizeof(Alignment), &Returned, NULL) &&
          DeviceIoControl(Device, IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0, &Partition, sizeof(Partition), &Returned, NULL);
    CloseHandle(Device);
    sprintf(Name, "%s-storage-volume-queries", Prefix);
    Pin(Name, Ret);
    if (!Ret || !Alignment.BytesPerPhysicalSector)
        return;
    trace("%s volume: logical %lu physical %lu sector offset %lu partition start %I64u\n", Prefix,
          Alignment.BytesPerLogicalSector, Alignment.BytesPerPhysicalSector, Alignment.BytesOffsetForSectorAlignment,
          Partition.StartingOffset.QuadPart);
    Start = Partition.StartingOffset.QuadPart;
    Physical = Alignment.BytesPerPhysicalSector;
    Expected = (Physical - ((Start + Physical - Alignment.BytesOffsetForSectorAlignment % Physical) % Physical)) % Physical;
    sprintf(Name, "%s-storage-logical-is-device", Prefix);
    Pin(Name, Info.LogicalBytesPerSector == Alignment.BytesPerLogicalSector);
    sprintf(Name, "%s-storage-physical-is-device", Prefix);
    Pin(Name, Info.PhysicalBytesPerSectorForPerformance == Alignment.BytesPerPhysicalSector);
    sprintf(Name, "%s-storage-sector-offset-is-device", Prefix);
    Pin(Name, Info.ByteOffsetForSectorAlignment == Alignment.BytesOffsetForSectorAlignment);
    sprintf(Name, "%s-storage-aligned-device-flag", Prefix);
    Pin(Name, !!(Info.Flags & STORAGE_INFO_FLAGS_ALIGNED_DEVICE) == (Alignment.BytesOffsetForSectorAlignment == 0));
    sprintf(Name, "%s-storage-partition-offset-known", Prefix);
    Pin(Name, Info.ByteOffsetForPartitionAlignment != STORAGE_INFO_OFFSET_UNKNOWN);
    sprintf(Name, "%s-storage-partition-offset-is-start", Prefix);
    Pin(Name, Info.ByteOffsetForPartitionAlignment == Expected);
    sprintf(Name, "%s-storage-partition-aligned-flag", Prefix);
    Pin(Name, !!(Info.Flags & STORAGE_INFO_FLAGS_PARTITION_ALIGNED_ON_DEVICE) == (Expected == 0));
}

static void HostFiles(PCWSTR FatRoot)
{
    static const struct { PCSTR Name; OPEN_VIRTUAL_DISK_FLAG Flag; } Kinds[] =
    {
        { "sparse", OPEN_VIRTUAL_DISK_FLAG_SUPPORT_SPARSE_FILES_ANY_FS },
        { "compressed", OPEN_VIRTUAL_DISK_FLAG_SUPPORT_COMPRESSED_VOLUMES },
        { "encrypted", OPEN_VIRTUAL_DISK_FLAG_SUPPORT_ENCRYPTED_FILES },
    };
    static const ULONG Types[] = { VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_STORAGE_TYPE_DEVICE_VHD, VIRTUAL_STORAGE_TYPE_DEVICE_VHDX };
    OPEN_VIRTUAL_DISK_PARAMETERS Parameters;
    USHORT Format = COMPRESSION_FORMAT_DEFAULT;
    WCHAR Path[MAX_PATH], Device[MAX_PATH];
    char Name[96];
    HANDLE File, Handle;
    ULONG Kind, Type;
    DWORD Error, Returned, Attributes;
    BOOL Ret;

    wsprintfW(Path, L"%slntstorage.bin", TempDir);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        WriteFile(File, Path, sizeof(WCHAR) * 8, &Returned, NULL);
        CloseHandle(File);
        HostStorageInfo("host-system", Path);
        DeleteFileW(Path);
    }
    if (FatRoot)
    {
        wsprintfW(Path, L"%slntstorage.bin", FatRoot);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            WriteFile(File, Path, sizeof(WCHAR) * 8, &Returned, NULL);
            CloseHandle(File);
            HostStorageInfo("host-fat", Path);
            DeleteFileW(Path);
        }
    }

    for (Type = 0; Type < RTL_NUMBER_OF(Types); Type++)
    {
        for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
        {
            wsprintfW(Path, L"%slntapi%S.%S", TempDir, Kinds[Kind].Name, TypeName(Types[Type]));
            DeleteFileW(Path);
            if (!MakeImage(Types[Type], Path))
                continue;
            if (Kind == 2)
            {
                SetLastError(0);
                Ret = EncryptFileW(Path);
                if (!Ret && GetLastError() == ERROR_NOT_SUPPORTED)
                {
                    skip("%s: the host has no encrypting file system\n", TypeName(Types[Type]));
                    DeleteFileW(Path);
                    continue;
                }
            }
            else
            {
                File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
                Ret = File != INVALID_HANDLE_VALUE &&
                      (Kind == 0 ? DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL)
                                 : DeviceIoControl(File, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Returned, NULL));
                if (File != INVALID_HANDLE_VALUE)
                    CloseHandle(File);
            }
            Attributes = GetFileAttributesW(Path);
            sprintf(Name, "host-%s-%s-set", Kinds[Kind].Name, TypeName(Types[Type]));
            Pin(Name, Ret);
            sprintf(Name, "host-%s-%s-attribute", Kinds[Kind].Name, TypeName(Types[Type]));
            Pin(Name, (Attributes & (FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_ENCRYPTED)) != 0);

            Error = Open(Types[Type], Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
            sprintf(Name, "host-%s-%s-open", Kinds[Kind].Name, TypeName(Types[Type]));
            Pin(Name, Error);
            if (Error == ERROR_SUCCESS)
            {
                Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, NULL, NULL, Device);
                sprintf(Name, "host-%s-%s-attach", Kinds[Kind].Name, TypeName(Types[Type]));
                Pin(Name, Error);
                if (Error == ERROR_SUCCESS)
                    Detach(Handle, Device);
                CloseHandle(Handle);
            }
            Error = Open(Types[Type], Path, VIRTUAL_DISK_ACCESS_READ, Kinds[Kind].Flag, NULL, &Handle);
            sprintf(Name, "host-%s-%s-open-flag", Kinds[Kind].Name, TypeName(Types[Type]));
            Pin(Name, Error);
            if (Error == ERROR_SUCCESS)
            {
                Error = AttachPath(Handle, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, NULL, NULL, Device);
                sprintf(Name, "host-%s-%s-attach-flag", Kinds[Kind].Name, TypeName(Types[Type]));
                Pin(Name, Error);
                if (Error == ERROR_SUCCESS)
                    Detach(Handle, Device);
                CloseHandle(Handle);
            }
            memset(&Parameters, 0, sizeof(Parameters));
            Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
            Parameters.Version2.GetInfoOnly = TRUE;
            Error = Open(Types[Type], Path, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
            sprintf(Name, "host-%s-%s-info-only", Kinds[Kind].Name, TypeName(Types[Type]));
            Pin(Name, Error);
            CloseIf(Error, Handle);
            Error = Open(Types[Type], Path, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
            sprintf(Name, "host-%s-%s-get-info", Kinds[Kind].Name, TypeName(Types[Type]));
            Pin(Name, Error);
            CloseIf(Error, Handle);
            if (Kind == 2)
                DecryptFileW(Path, 0);
            DeleteFileW(Path);
        }
    }
    if (FatRoot)
    {
        wsprintfW(Path, L"%slntapifat.txt", FatRoot);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        SetLastError(0);
        Ret = EncryptFileW(Path);
        if (!Ret && GetLastError() == ERROR_NOT_SUPPORTED)
        {
            skip("FAT: the host has no encrypting file system\n");
            DeleteFileW(Path);
            return;
        }
        Pin("host-encrypt-on-fat", Ret ? 0 : GetLastError());
        Pin("host-encrypt-on-fat-attribute", (GetFileAttributesW(Path) & FILE_ATTRIBUTE_ENCRYPTED) != 0);
        DeleteFileW(Path);
    }
}

#define WM_SHELL_EVENT (WM_APP + 21)

static WCHAR EventRoot[4];
static PIDLIST_ABSOLUTE EventDrives;
static LONG EventRootMask, EventDrivesMask, EventOtherMask;
static struct
{
    WPARAM Event;
    DWORD Units;
    WORD Flags;
} VolumeBroadcasts[32];
static ULONG VolumeBroadcastCount, DevNodesChangedCount, InterfaceArrivalCount, InterfaceRemovalCount;

static const GUID TestVolumeInterface;

static LRESULT CALLBACK ShellEventProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PIDLIST_ABSOLUTE *Pidls;
    WCHAR Path[MAX_PATH];
    HANDLE Lock;
    LONG Event;

    if (Message == WM_DEVICECHANGE)
    {
        PDEV_BROADCAST_HDR Header = (PDEV_BROADCAST_HDR)lParam;

        if (wParam == DBT_DEVNODES_CHANGED)
            DevNodesChangedCount++;
        if (Header && Header->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE && (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) &&
            IsEqualGUID(&((PDEV_BROADCAST_DEVICEINTERFACE_W)Header)->dbcc_classguid, &TestVolumeInterface))
        {
            if (wParam == DBT_DEVICEARRIVAL)
                InterfaceArrivalCount++;
            else
                InterfaceRemovalCount++;
        }

        if (Header && Header->dbch_devicetype == DBT_DEVTYP_VOLUME && VolumeBroadcastCount < RTL_NUMBER_OF(VolumeBroadcasts))
        {
            PDEV_BROADCAST_VOLUME Volume = (PDEV_BROADCAST_VOLUME)Header;

            VolumeBroadcasts[VolumeBroadcastCount].Event = wParam;
            VolumeBroadcasts[VolumeBroadcastCount].Units = Volume->dbcv_unitmask;
            VolumeBroadcasts[VolumeBroadcastCount].Flags = Volume->dbcv_flags;
            VolumeBroadcastCount++;
            trace("volume broadcast 0x%Ix units 0x%lx flags 0x%x\n", wParam, Volume->dbcv_unitmask, Volume->dbcv_flags);
        }
        return TRUE;
    }
    if (Message != WM_SHELL_EVENT)
        return DefWindowProcW(Window, Message, wParam, lParam);
    Lock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &Pidls, &Event);
    if (!Lock)
        return 0;
    if (Pidls && Pidls[0])
    {
        if (EventDrives && ILIsEqual(Pidls[0], EventDrives))
        {
            EventDrivesMask |= Event;
            trace("shell event 0x%lx on the computer folder\n", Event);
        }
        else if (SHGetPathFromIDListW(Pidls[0], Path))
        {
            if (EventRoot[0] && !lstrcmpiW(Path, EventRoot))
                EventRootMask |= Event;
            trace("shell event 0x%lx on %ls\n", Event, Path);
        }
        else
        {
            EventOtherMask |= Event;
            trace("shell event 0x%lx on a pidl with no path\n", Event);
        }
    }
    SHChangeNotification_Unlock(Lock);
    return 0;
}

static void PumpShellEvents(ULONG Milliseconds)
{
    DWORD End = GetTickCount() + Milliseconds;
    MSG Message;

    while ((LONG)(End - GetTickCount()) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, End - GetTickCount(), QS_ALLINPUT);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
}

static void PinShellEvents(PCSTR Prefix, LONG Mask)
{
    static const struct
    {
        LONG Event;
        PCSTR Name;
    } Events[] =
    {
        { SHCNE_MEDIAINSERTED, "mediainserted" },
        { SHCNE_MEDIAREMOVED, "mediaremoved" },
        { SHCNE_DRIVEADD, "driveadd" },
        { SHCNE_DRIVEREMOVED, "driveremoved" },
        { SHCNE_UPDATEDIR, "updatedir" },
        { SHCNE_UPDATEITEM, "updateitem" },
    };
    char Name[96];
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Events); Index++)
    {
        sprintf(Name, "%s-%s", Prefix, Events[Index].Name);
        Pin(Name, (Mask & Events[Index].Event) != 0);
    }
}

static void PinVolumeBroadcasts(PCSTR Prefix, WCHAR Letter)
{
    static const struct
    {
        WPARAM Event;
        PCSTR Name;
    } Events[] =
    {
        { DBT_DEVICEARRIVAL, "arrival" },
        { DBT_DEVICEREMOVECOMPLETE, "removecomplete" },
        { DBT_DEVICEQUERYREMOVE, "queryremove" },
        { DBT_DEVICEREMOVEPENDING, "removepending" },
    };
    DWORD Bit = (Letter >= L'A' && Letter <= L'Z') ? 1UL << (Letter - L'A') : 0;
    ULONG Index, Entry, Count, Exact;
    WORD Flags;
    char Name[128];

    for (Index = 0; Index < RTL_NUMBER_OF(Events); Index++)
    {
        Count = Exact = 0;
        Flags = 0;
        for (Entry = 0; Entry < VolumeBroadcastCount; Entry++)
        {
            if (VolumeBroadcasts[Entry].Event != Events[Index].Event || !(VolumeBroadcasts[Entry].Units & Bit))
                continue;
            Count++;
            if (VolumeBroadcasts[Entry].Units == Bit)
                Exact++;
            Flags |= VolumeBroadcasts[Entry].Flags;
        }
        sprintf(Name, "%s-broadcast-%s", Prefix, Events[Index].Name);
        Pin(Name, Count);
        sprintf(Name, "%s-broadcast-%s-single-unit", Prefix, Events[Index].Name);
        Pin(Name, Exact);
        sprintf(Name, "%s-broadcast-%s-flags", Prefix, Events[Index].Name);
        Pin(Name, Flags);
    }
    VolumeBroadcastCount = 0;
}

static volatile LONG BroadcastSeen, BroadcastSize, BroadcastType, BroadcastUnits;

static LRESULT CALLBACK BroadcastProbeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_DEVICECHANGE && wParam == DBT_DEVICEARRIVAL && lParam)
    {
        PDEV_BROADCAST_HDR Header = (PDEV_BROADCAST_HDR)lParam;

        BroadcastSize = Header->dbch_size;
        BroadcastType = Header->dbch_devicetype;
        if (Header->dbch_devicetype == DBT_DEVTYP_VOLUME)
            BroadcastUnits = ((PDEV_BROADCAST_VOLUME)Header)->dbcv_unitmask;
        InterlockedIncrement(&BroadcastSeen);
        return TRUE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI BroadcastProbeThread(LPVOID Parameter)
{
    HANDLE Ready = Parameter;
    WNDCLASSW Class;
    HWND Window;
    MSG Message;
    DWORD Start = GetTickCount();

    memset(&Class, 0, sizeof(Class));
    Class.lpfnWndProc = BroadcastProbeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LiberNTBroadcastProbe";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, Class.hInstance, NULL);
    SetEvent(Ready);
    while (Window && GetTickCount() - Start < 8000 && !BroadcastSeen)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    return 0;
}

static volatile LONG SentProbeSeen;

static LRESULT CALLBACK SentProbeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_USER + 0x77)
    {
        InterlockedIncrement(&SentProbeSeen);
        return 0x77;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI SentProbeSender(LPVOID Parameter)
{
    DWORD_PTR Reply = 0;

    Sleep(500);
    SendMessageTimeoutW((HWND)Parameter, WM_USER + 0x77, 0, 0, SMTO_NORMAL, 4000, &Reply);
    return (DWORD)Reply;
}

static void SentMessageWakeProbe(void)
{
    WNDCLASSW Class;
    HWND Window;
    HANDLE Thread;
    DWORD Start, Elapsed, Result, Reply = 0;
    MSG Message;

    memset(&Class, 0, sizeof(Class));
    Class.lpfnWndProc = SentProbeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LiberNTSentProbe";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, Class.hInstance, NULL);
    if (!Window)
        return;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SentProbeSeen = 0;
    Thread = CreateThread(NULL, 0, SentProbeSender, Window, 0, NULL);
    Start = GetTickCount();
    do
    {
        Result = MsgWaitForMultipleObjects(0, NULL, FALSE, 5000 - min(GetTickCount() - Start, 5000), QS_ALLINPUT);
        Elapsed = GetTickCount() - Start;
        trace("MsgWaitForMultipleObjects returned %lu after %lu ms\n", Result, Elapsed);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    } while (!SentProbeSeen && Result == WAIT_OBJECT_0 && Elapsed < 5000);
    Pin("shell-msgwait-sent-result", Result);
    Pin("shell-msgwait-sent-early", Elapsed < 3000);
    Pin("shell-msgwait-sent-dispatched", SentProbeSeen);
    if (Thread)
    {
        WaitForSingleObject(Thread, 6000);
        GetExitCodeThread(Thread, &Reply);
        Pin("shell-msgwait-sent-reply", Reply);
        CloseHandle(Thread);
    }
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

static void CrossProcessWakeProbe(void)
{
    WCHAR Exe[MAX_PATH], Command[MAX_PATH * 2], Value[32];
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    WNDCLASSW Class;
    HWND Window;
    DWORD Start, Elapsed, Result;
    MSG Message;

    memset(&Class, 0, sizeof(Class));
    Class.lpfnWndProc = SentProbeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LiberNTSentProbeX";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, Class.hInstance, NULL);
    if (!Window)
        return;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SentProbeSeen = 0;
    wsprintfW(Value, L"%Iu", (ULONG_PTR)Window);
    SetEnvironmentVariableW(L"LNT_SENT_PROBE_WINDOW", Value);
    GetModuleFileNameW(NULL, Exe, MAX_PATH);
    wsprintfW(Command, L"\"%ls\" SentProbeChild", Exe);
    memset(&Startup, 0, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    if (!CreateProcessW(Exe, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        Pin("shell-msgwait-process-started", GetLastError());
        DestroyWindow(Window);
        return;
    }
    Start = GetTickCount();
    do
    {
        Result = MsgWaitForMultipleObjects(0, NULL, FALSE, 8000, QS_ALLINPUT);
        if (Result == WAIT_OBJECT_0 && !SentProbeSeen)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
    } while (Result == WAIT_OBJECT_0 && !SentProbeSeen && GetTickCount() - Start < 8000);
    Elapsed = GetTickCount() - Start;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    trace("cross-process send seen %ld after %lu ms\n", SentProbeSeen, Elapsed);
    Pin("shell-msgwait-process-dispatched", SentProbeSeen);
    Pin("shell-msgwait-process-early", Elapsed < 5000);
    WaitForSingleObject(Process.hProcess, 10000);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    SetEnvironmentVariableW(L"LNT_SENT_PROBE_WINDOW", NULL);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

START_TEST(SentProbeChild)
{
    WCHAR Value[32];
    DWORD_PTR Reply = 0;
    HWND Window;

    if (!GetEnvironmentVariableW(L"LNT_SENT_PROBE_WINDOW", Value, RTL_NUMBER_OF(Value)))
        return;
    Window = (HWND)(ULONG_PTR)_wcstoui64(Value, NULL, 10);
    Sleep(1000);
    SendMessageTimeoutW(Window, WM_USER + 0x77, 0, 0, SMTO_NORMAL, 6000, &Reply);
}

static void BroadcastProbe(void)
{
    DEV_BROADCAST_VOLUME Volume;
    DWORD Recipients = BSM_APPLICATIONS;
    HANDLE Ready, Thread;
    LONG Result;

    BroadcastSeen = BroadcastSize = BroadcastType = BroadcastUnits = 0;
    Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, BroadcastProbeThread, Ready, 0, NULL);
    if (!Thread)
        return;
    WaitForSingleObject(Ready, 5000);
    memset(&Volume, 0, sizeof(Volume));
    Volume.dbcv_size = sizeof(Volume);
    Volume.dbcv_devicetype = DBT_DEVTYP_VOLUME;
    Result = BroadcastSystemMessageExW(BSF_NOHANG | BSF_NOTIMEOUTIFNOTHUNG | BSF_FORCEIFHUNG | BSF_IGNORECURRENTTASK,
                                       &Recipients, WM_DEVICECHANGE, DBT_DEVICEARRIVAL, (LPARAM)&Volume, NULL);
    Pin("shell-broadcast-probe-result", Result > 0);
    WaitForSingleObject(Thread, 10000);
    Pin("shell-broadcast-probe-seen", BroadcastSeen);
    Pin("shell-broadcast-probe-size", BroadcastSize);
    Pin("shell-broadcast-probe-type", BroadcastType);
    Pin("shell-broadcast-probe-units", BroadcastUnits);
    CloseHandle(Thread);
    CloseHandle(Ready);
}

static const GUID TestVolumeInterface = { 0x53f5630d, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

static void VolumeInterfaceProbe(PCSTR Prefix, WCHAR Letter)
{
    WCHAR Drive[] = L"A:", Target[MAX_PATH];
    SP_DEVICE_INTERFACE_DATA Interface;
    HDEVINFO Set;
    DWORD Index, Opened = 0, Named = 0, Found = 0, LastOpenError = 0, LastIoctlError = 0;
    char Name[128];

    Drive[0] = Letter;
    if (!QueryDosDeviceW(Drive, Target, RTL_NUMBER_OF(Target)))
        Target[0] = 0;
    trace("%s: %ls is %ls\n", Prefix, Drive, Target);
    Set = SetupDiGetClassDevsW(&TestVolumeInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    for (Index = 0; Set != INVALID_HANDLE_VALUE; Index++)
    {
        BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + MAX_PATH * sizeof(WCHAR)];
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
        BYTE Output[sizeof(USHORT) + MAX_PATH * sizeof(WCHAR)];
        DWORD Returned;
        HANDLE Device;

        Interface.cbSize = sizeof(Interface);
        if (!SetupDiEnumDeviceInterfaces(Set, NULL, &TestVolumeInterface, Index, &Interface))
            break;
        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Interface, Detail, sizeof(Buffer), NULL, NULL))
            continue;
        Device = CreateFileW(Detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Device == INVALID_HANDLE_VALUE)
        {
            LastOpenError = GetLastError();
            trace("%s: %ls open %lu\n", Prefix, Detail->DevicePath, LastOpenError);
            continue;
        }
        Opened++;
        memset(Output, 0, sizeof(Output));
        if (DeviceIoControl(Device, CTL_CODE(0x4D, 2, METHOD_BUFFERED, FILE_ANY_ACCESS), NULL, 0, Output,
                            sizeof(Output) - sizeof(WCHAR), &Returned, NULL))
        {
            PWSTR DeviceName = (PWSTR)(Output + sizeof(USHORT));

            Named++;
            DeviceName[*(PUSHORT)Output / sizeof(WCHAR)] = 0;
            trace("%s: %ls names %ls\n", Prefix, Detail->DevicePath, DeviceName);
            if (Target[0] && !lstrcmpiW(DeviceName, Target))
                Found++;
        }
        else
        {
            LastIoctlError = GetLastError();
            trace("%s: %ls device name %lu\n", Prefix, Detail->DevicePath, LastIoctlError);
        }
        CloseHandle(Device);
    }
    if (Set != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Set);
    sprintf(Name, "%s-interfaces-opened", Prefix);
    Pin(Name, Opened != 0);
    sprintf(Name, "%s-interfaces-named", Prefix);
    Pin(Name, Named != 0);
    sprintf(Name, "%s-interface-matches-letter", Prefix);
    Pin(Name, Found);
}

static void ShellEvents(ULONG DeviceId, PCWSTR Image)
{
    BOOL (WINAPI *pChangeWindowMessageFilterEx)(HWND, UINT, DWORD, PVOID);
    PCSTR Type = TypeName(DeviceId);
    SHChangeNotifyEntry Entry;
    PIDLIST_ABSOLUTE Desktop = NULL;
    WCHAR Path[MAX_PATH], Letter;
    WNDCLASSW Class;
    HDEVNOTIFY Notification = NULL;
    HANDLE Handle;
    HWND Window;
    char Name[96];
    ULONG Id;

    memset(&Class, 0, sizeof(Class));
    Class.lpfnWndProc = ShellEventProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LiberNTShellEvents";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "no window: %lu\n", GetLastError());
    if (!Window)
        return;
    pChangeWindowMessageFilterEx = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "ChangeWindowMessageFilterEx");
    if (pChangeWindowMessageFilterEx)
        pChangeWindowMessageFilterEx(Window, WM_SHELL_EVENT, 1, NULL);
    SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &EventDrives);
    SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOP, &Desktop);
    Entry.pidl = Desktop;
    Entry.fRecursive = TRUE;
    Id = SHChangeNotifyRegister(Window, SHCNRF_ShellLevel | SHCNRF_InterruptLevel | SHCNRF_NewDelivery, SHCNE_ALLEVENTS,
                                WM_SHELL_EVENT, 1, &Entry);
    sprintf(Name, "shell-events-%s-register", Type);
    Pin(Name, Id != 0);
    {
        DEV_BROADCAST_DEVICEINTERFACE_W Filter;

        memset(&Filter, 0, sizeof(Filter));
        Filter.dbcc_size = sizeof(Filter);
        Filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        Filter.dbcc_classguid = TestVolumeInterface;
        Notification = RegisterDeviceNotificationW(Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
        sprintf(Name, "shell-events-%s-interface-register", Type);
        Pin(Name, Notification != NULL);
    }
    PumpShellEvents(1000);
    EventRootMask = EventDrivesMask = EventOtherMask = 0;
    EventRoot[0] = 0;
    VolumeBroadcastCount = 0;
    DevNodesChangedCount = 0;
    InterfaceArrivalCount = InterfaceRemovalCount = 0;

    if (Open(DeviceId, Image, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? VIRTUAL_DISK_ACCESS_READ : VIRTUAL_DISK_ACCESS_ALL,
             OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle) == ERROR_SUCCESS)
    {
        if (AttachPath(Handle, DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO ? ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY : 0, NULL, NULL,
                       Path) == ERROR_SUCCESS)
        {
            Letter = DriveLetterOf(DeviceId, Path);
            sprintf(Name, "shell-events-%s-letter", Type);
            Pin(Name, Letter != 0);
            if (Letter)
            {
                EventRoot[0] = Letter;
                EventRoot[1] = L':';
                EventRoot[2] = L'\\';
                EventRoot[3] = 0;
            }
            PumpShellEvents(5000);
            if (Letter)
            {
                sprintf(Name, "shell-events-%s-volume", Type);
                VolumeInterfaceProbe(Name, Letter);
            }
            sprintf(Name, "shell-events-%s-mount-root", Type);
            PinShellEvents(Name, EventRootMask);
            sprintf(Name, "shell-events-%s-mount-drives", Type);
            PinShellEvents(Name, EventDrivesMask);
            sprintf(Name, "shell-events-%s-mount", Type);
            PinVolumeBroadcasts(Name, Letter);
            sprintf(Name, "shell-events-%s-mount-devnodes-changed", Type);
            Pin(Name, DevNodesChangedCount != 0);
            DevNodesChangedCount = 0;
            sprintf(Name, "shell-events-%s-mount-interface-arrival", Type);
            Pin(Name, InterfaceArrivalCount != 0);
            InterfaceArrivalCount = InterfaceRemovalCount = 0;
            EventRootMask = EventDrivesMask = EventOtherMask = 0;
            Detach(Handle, Path);
            PumpShellEvents(8000);
            sprintf(Name, "shell-events-%s-eject-root", Type);
            PinShellEvents(Name, EventRootMask);
            sprintf(Name, "shell-events-%s-eject-drives", Type);
            PinShellEvents(Name, EventDrivesMask);
            sprintf(Name, "shell-events-%s-eject", Type);
            PinVolumeBroadcasts(Name, Letter);
            sprintf(Name, "shell-events-%s-eject-interface-removal", Type);
            Pin(Name, InterfaceRemovalCount != 0);
            sprintf(Name, "shell-events-%s-eject-letter-gone", Type);
            Pin(Name, !(GetLogicalDrives() & (1UL << (Letter - L'A'))));
        }
        CloseHandle(Handle);
    }
    if (Notification)
        UnregisterDeviceNotification(Notification);
    EventRoot[0] = 0;
    if (Id)
        SHChangeNotifyDeregister(Id);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (EventDrives)
        CoTaskMemFree(EventDrives);
    EventDrives = NULL;
    if (Desktop)
        CoTaskMemFree(Desktop);
}

static DWORD RunDiskpart(PCWSTR Script, PWSTR Output, ULONG OutputChars)
{
    WCHAR ScriptPath[MAX_PATH], OutputPath[MAX_PATH], System[MAX_PATH], Command[MAX_PATH * 3];
    SECURITY_ATTRIBUTES Attributes;
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    CHAR Ansi[4096], Raw[16384];
    DWORD Written, Read, Exit = 0xFFFFFFFF;
    HANDLE File, Sink;
    int Length;

    Output[0] = 0;
    MakePath(ScriptPath, L"lntdiskpart.txt");
    MakePath(OutputPath, L"lntdiskpart.out");
    Length = WideCharToMultiByte(CP_ACP, 0, Script, -1, Ansi, sizeof(Ansi), NULL, NULL);
    File = CreateFileW(ScriptPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE || Length <= 1)
        return 0xFFFFFFFF;
    WriteFile(File, Ansi, Length - 1, &Written, NULL);
    CloseHandle(File);

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = NULL;
    Attributes.bInheritHandle = TRUE;
    Sink = CreateFileW(OutputPath, GENERIC_WRITE, FILE_SHARE_READ, &Attributes, CREATE_ALWAYS, 0, NULL);
    if (Sink == INVALID_HANDLE_VALUE)
        return 0xFFFFFFFF;
    GetSystemDirectoryW(System, MAX_PATH);
    wsprintfW(Command, L"\"%ls\\diskpart.exe\" /s \"%ls\"", System, ScriptPath);
    memset(&Startup, 0, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Sink;
    Startup.hStdError = Sink;
    if (CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        if (WaitForSingleObject(Process.hProcess, 180000) == WAIT_OBJECT_0)
            GetExitCodeProcess(Process.hProcess, &Exit);
        else
            TerminateProcess(Process.hProcess, 0xFFFFFFFE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Sink);

    File = CreateFileW(OutputPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        if (ReadFile(File, Raw, sizeof(Raw) - 1, &Read, NULL))
        {
            Raw[Read] = 0;
            MultiByteToWideChar(CP_OEMCP, 0, Raw, -1, Output, OutputChars);
            Output[OutputChars - 1] = 0;
        }
        CloseHandle(File);
    }
    DeleteFileW(OutputPath);
    DeleteFileW(ScriptPath);
    return Exit;
}

static void PinDetailLines(PCSTR Prefix, PCWSTR Output, PCWSTR Image)
{
    WCHAR Line[512], Value[512];
    PCWSTR Cursor = Output, End;
    char Name[160], Key[96];
    ULONG Length, Index, Out;

    while (*Cursor)
    {
        End = wcschr(Cursor, L'\n');
        Length = End ? (ULONG)(End - Cursor) : (ULONG)wcslen(Cursor);
        if (Length >= RTL_NUMBER_OF(Line))
            Length = RTL_NUMBER_OF(Line) - 1;
        memcpy(Line, Cursor, Length * sizeof(WCHAR));
        Line[Length] = 0;
        while (Length && (Line[Length - 1] == L'\r' || Line[Length - 1] == L' '))
            Line[--Length] = 0;
        Cursor = End ? End + 1 : Cursor + wcslen(Cursor);
        if (!wcschr(Line, L':') || Line[0] == L' ')
            continue;
        for (Index = 0, Out = 0; Line[Index] && Line[Index] != L':' && Out < sizeof(Key) - 1; Index++)
        {
            if (iswalnum(Line[Index]))
                Key[Out++] = (char)towlower(Line[Index]);
            else if (Out && Key[Out - 1] != '-')
                Key[Out++] = '-';
        }
        while (Out && Key[Out - 1] == '-')
            Out--;
        Key[Out] = 0;
        if (!Out || !strcmp(Key, "microsoft-diskpart-version") || !strcmp(Key, "copyright-c-microsoft-corporation") ||
            !strcmp(Key, "on-computer"))
            continue;
        for (Index++; Line[Index] == L' '; Index++);
        lstrcpynW(Value, Line + Index, RTL_NUMBER_OF(Value));
        if (!strcmp(Key, "filename") && !lstrcmpiW(Value, Image))
            lstrcpyW(Value, L"<image>");
        else if (!strcmp(Key, "physical-size") || !strcmp(Key, "associated-disk"))
            lstrcpyW(Value, iswdigit(Value[0]) ? L"<number>" : Value);
        sprintf(Name, "%s-%s", Prefix, Key);
        PinText(Name, Value);
    }
}

static BOOL DiskWritable(PCWSTR Image)
{
    WCHAR Path[MAX_PATH];
    HANDLE Handle, Device;
    ULONG Size = sizeof(Path);
    DWORD Returned;
    BOOL Ret = FALSE;

    if (Open(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Image, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL,
             &Handle) != ERROR_SUCCESS)
        return FALSE;
    if (pGetVirtualDiskPhysicalPath(Handle, &Size, Path) == ERROR_SUCCESS)
    {
        Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Device != INVALID_HANDLE_VALUE)
        {
            Ret = DeviceIoControl(Device, IOCTL_DISK_IS_WRITABLE, NULL, 0, NULL, 0, &Returned, NULL);
            CloseHandle(Device);
        }
    }
    CloseHandle(Handle);
    return Ret;
}

static ULONG FileSizeOf(PCWSTR Path)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;

    if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Data))
        return 0xFFFFFFFF;
    return Data.nFileSizeLow;
}

static void DiskpartVdisk(PCWSTR Iso)
{
    WCHAR Vhdx[MAX_PATH], Vhd[MAX_PATH], Missing[MAX_PATH], Script[2048], Output[8192];

    MakePath(Vhdx, L"lntdp.vhdx");
    MakePath(Vhd, L"lntdp.vhd");
    MakePath(Missing, L"lntdpmissing.vhdx");
    DeleteFileW(Vhdx);
    DeleteFileW(Vhd);
    DeleteFileW(Missing);

    wsprintfW(Script, L"create vdisk file=\"%ls\" maximum=64 type=expandable\r\n", Vhdx);
    Pin("diskpart-create-expandable-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-create-expandable-file", GetFileAttributesW(Vhdx) != INVALID_FILE_ATTRIBUTES);
    wsprintfW(Script, L"create vdisk file=\"%ls\" maximum=8 type=fixed\r\n", Vhd);
    Pin("diskpart-create-fixed-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-create-fixed-size", FileSizeOf(Vhd));
    wsprintfW(Script, L"create vdisk file=\"%ls\" maximum=8 type=fixed\r\n", Vhd);
    Pin("diskpart-create-existing-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));

    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\n", Missing);
    Pin("diskpart-select-missing-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-attach-unselected-exit", RunDiskpart(L"attach vdisk\r\n", Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-detach-unselected-exit", RunDiskpart(L"detach vdisk\r\n", Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-detail-unselected-exit", RunDiskpart(L"detail vdisk\r\n", Output, RTL_NUMBER_OF(Output)));

    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\ndetail vdisk\r\n", Vhdx);
    Pin("diskpart-detail-detached-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    PinDetailLines("diskpart-detail-detached", Output, Vhdx);

    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\nattach vdisk\r\n", Vhdx);
    Pin("diskpart-attach-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-attach-listed", AttachedListHas(Vhdx));
    Pin("diskpart-attach-writable", DiskWritable(Vhdx));
    Pin("diskpart-attach-again-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\ndetail vdisk\r\n", Vhdx);
    Pin("diskpart-detail-attached-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    PinDetailLines("diskpart-detail-attached", Output, Vhdx);
    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\ndetach vdisk\r\n", Vhdx);
    Pin("diskpart-detach-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-detach-listed", AttachedListHas(Vhdx));
    Pin("diskpart-detach-again-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));

    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\nattach vdisk readonly\r\n", Vhdx);
    Pin("diskpart-attach-readonly-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-attach-readonly-listed", AttachedListHas(Vhdx));
    Pin("diskpart-attach-readonly-writable", DiskWritable(Vhdx));
    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\ndetach vdisk\r\n", Vhdx);
    Pin("diskpart-detach-readonly-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));

    wsprintfW(Script, L"select vdisk file=\"%ls\" noerr\r\ncreate vdisk file=\"%ls\" maximum=8 type=fixed noerr\r\n"
                      L"select vdisk file=\"%ls\"\r\nattach vdisk\r\ndetach vdisk\r\n", Missing, Vhd, Vhd);
    Pin("diskpart-noerr-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-noerr-listed", AttachedListHas(Vhd));

    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\n", Iso);
    Pin("diskpart-iso-select-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\nattach vdisk readonly\r\n", Iso);
    Pin("diskpart-iso-attach-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));
    Pin("diskpart-iso-attach-listed", AttachedListHas(Iso));
    wsprintfW(Script, L"select vdisk file=\"%ls\"\r\ndetach vdisk\r\n", Iso);
    Pin("diskpart-iso-detach-exit", RunDiskpart(Script, Output, RTL_NUMBER_OF(Output)));

    DeleteFileW(Vhdx);
    DeleteFileW(Vhd);
}

static const GUID TestClsidWbemLocator = { 0x4590f811, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };
static const GUID TestIidWbemLocator = { 0xdc12a687, 0x737f, 0x11cf, { 0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } };

static void WmiPinName(char *Name, size_t Size, PCSTR Prefix, PCWSTR Text)
{
    size_t Used = strlen(Prefix);
    ULONG Index;

    lstrcpynA(Name, Prefix, (int)Size);
    for (Index = 0; Text[Index] && Used + 1 < Size; Index++)
        Name[Used++] = (char)towlower(Text[Index]);
    Name[Used] = 0;
}

static void WmiPinProperties(PCSTR Prefix, IWbemClassObject *Object, BOOL Values, PCWSTR Image)
{
    char Name[192];
    BSTR Property;
    VARIANT Value;
    CIMTYPE Type;
    IWbemQualifierSet *Qualifiers;
    WCHAR Text[512];

    if (FAILED(IWbemClassObject_BeginEnumeration(Object, WBEM_FLAG_NONSYSTEM_ONLY)))
        return;
    while (IWbemClassObject_Next(Object, 0, &Property, &Value, &Type, NULL) == WBEM_S_NO_ERROR)
    {
        WmiPinName(Name, sizeof(Name), Prefix, Property);
        if (!Values)
        {
            Pin(Name, Type);
            if (SUCCEEDED(IWbemClassObject_GetPropertyQualifierSet(Object, Property, &Qualifiers)))
            {
                strcat(Name, "-key");
                Pin(Name, IWbemQualifierSet_Get(Qualifiers, L"key", 0, NULL, NULL) == WBEM_S_NO_ERROR);
                IWbemQualifierSet_Release(Qualifiers);
            }
        }
        else
        {
            if (V_VT(&Value) == VT_NULL || V_VT(&Value) == VT_EMPTY)
                lstrcpyW(Text, L"<null>");
            else if (SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_BSTR)))
                lstrcpynW(Text, V_BSTR(&Value), RTL_NUMBER_OF(Text));
            else
                lstrcpyW(Text, L"<other>");
            if (!lstrcmpiW(Property, L"ImagePath") && !lstrcmpiW(Text, Image))
                lstrcpyW(Text, L"<image>");
            else if (!lstrcmpiW(Property, L"DevicePath") || !lstrcmpiW(Property, L"Number"))
            {
                WCHAR *Digit;
                for (Digit = Text; *Digit; Digit++)
                    if (iswdigit(*Digit))
                        *Digit = L'#';
            }
            PinText(Name, Text);
        }
        SysFreeString(Property);
        VariantClear(&Value);
    }
    IWbemClassObject_EndEnumeration(Object);
}

static BSTR DiskImagePath(PCWSTR Image, ULONG StorageType)
{
    WCHAR Path[MAX_PATH * 2 + 64], *Cursor;
    ULONG Index;

    lstrcpyW(Path, L"MSFT_DiskImage.ImagePath=\"");
    Cursor = Path + lstrlenW(Path);
    for (Index = 0; Image[Index]; Index++)
    {
        if (Image[Index] == L'\\' || Image[Index] == L'"')
            *Cursor++ = L'\\';
        *Cursor++ = Image[Index];
    }
    wsprintfW(Cursor, L"\",StorageType=%lu", StorageType);
    return SysAllocString(Path);
}

static void DiskImageCall(IWbemServices *Services, IWbemClassObject *Class, PCSTR Prefix, PCWSTR Image, ULONG StorageType,
                          PCWSTR MethodName, LONG Access, LONG NoDriveLetter)
{
    IWbemClassObject *Signature = NULL, *In = NULL, *Out = NULL;
    BSTR ObjectPath = DiskImagePath(Image, StorageType), Method = SysAllocString(MethodName);
    char Name[160];
    VARIANT Value;
    HRESULT hr;

    if (SUCCEEDED(IWbemClassObject_GetMethod(Class, Method, 0, &Signature, NULL)) && Signature)
        IWbemClassObject_SpawnInstance(Signature, 0, &In);
    if (In && Access >= 0)
    {
        V_VT(&Value) = VT_I4;
        V_I4(&Value) = Access;
        IWbemClassObject_Put(In, L"Access", 0, &Value, 0);
    }
    if (In && NoDriveLetter >= 0)
    {
        V_VT(&Value) = VT_BOOL;
        V_BOOL(&Value) = NoDriveLetter ? VARIANT_TRUE : VARIANT_FALSE;
        IWbemClassObject_Put(In, L"NoDriveLetter", 0, &Value, 0);
    }
    hr = IWbemServices_ExecMethod(Services, ObjectPath, Method, 0, NULL, In, &Out, NULL);
    sprintf(Name, "%s-hr", Prefix);
    Pin(Name, hr);
    sprintf(Name, "%s-out", Prefix);
    Pin(Name, Out != NULL);
    VariantInit(&Value);
    if (Out && SUCCEEDED(IWbemClassObject_Get(Out, L"ReturnValue", 0, &Value, NULL, NULL)))
    {
        sprintf(Name, "%s-return-type", Prefix);
        Pin(Name, V_VT(&Value));
        sprintf(Name, "%s-return", Prefix);
        if (SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_UI4)))
            Pin(Name, V_UI4(&Value));
        else
            Pin(Name, 0xFFFFFFFF);
    }
    VariantClear(&Value);
    if (Out)
        IWbemClassObject_Release(Out);
    if (In)
        IWbemClassObject_Release(In);
    if (Signature)
        IWbemClassObject_Release(Signature);
    SysFreeString(Method);
    SysFreeString(ObjectPath);
}

static void AttachTwice(PCWSTR Iso)
{
    HANDLE First, Second;
    WCHAR Path[MAX_PATH];
    ULONG Size;

    if (OpenIso(Iso, VIRTUAL_DISK_ACCESS_READ, &First) != ERROR_SUCCESS)
        return;
    Pin("api-attach-twice-first", AttachPath(First, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME,
                                             NULL, NULL, Path));
    Pin("api-attach-twice-same-handle", pAttachVirtualDisk(First, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY |
                                                           ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME, 0, NULL, NULL));
    if (OpenIso(Iso, VIRTUAL_DISK_ACCESS_READ, &Second) == ERROR_SUCCESS)
    {
        Pin("api-attach-twice-second-handle", pAttachVirtualDisk(Second, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY |
                                                                 ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME, 0, NULL, NULL));
        CloseHandle(Second);
    }
    CloseHandle(First);
    Sleep(1000);
    Pin("api-attach-twice-listed", AttachedListHas(Iso));
    if (OpenIso(Iso, VIRTUAL_DISK_ACCESS_READ, &First) != ERROR_SUCCESS)
        return;
    Pin("api-attach-twice-detach1", pDetachVirtualDisk(First, DETACH_VIRTUAL_DISK_FLAG_NONE, 0));
    Sleep(2000);
    Pin("api-attach-twice-detach1-listed", AttachedListHas(Iso));
    Size = sizeof(Path);
    Pin("api-attach-twice-detach1-path", pGetVirtualDiskPhysicalPath(First, &Size, Path));
    Pin("api-attach-twice-detach2", pDetachVirtualDisk(First, DETACH_VIRTUAL_DISK_FLAG_NONE, 0));
    Sleep(2000);
    Pin("api-attach-twice-detach2-listed", AttachedListHas(Iso));
    Pin("api-attach-twice-detach3", pDetachVirtualDisk(First, DETACH_VIRTUAL_DISK_FLAG_NONE, 0));
    CloseHandle(First);
}

static void DiskImageErrors(IWbemServices *Services, IWbemClassObject *Class, PCWSTR Iso)
{
    WCHAR Missing[MAX_PATH], Vhdx[MAX_PATH];
    IWbemClassObject *Instance = NULL;
    BSTR ObjectPath;
    HRESULT hr;

    AttachTwice(Iso);
    MakePath(Missing, L"lntwmimissing.iso");
    DeleteFileW(Missing);
    ObjectPath = DiskImagePath(Missing, 1);
    hr = IWbemServices_GetObject(Services, ObjectPath, 0, NULL, &Instance, NULL);
    Pin("wmi-diskimage-get-missing", hr);
    if (Instance)
    {
        WmiPinProperties("wmi-diskimage-missing", Instance, TRUE, Missing);
        IWbemClassObject_Release(Instance);
        Instance = NULL;
    }
    SysFreeString(ObjectPath);
    ObjectPath = DiskImagePath(Iso, 3);
    hr = IWbemServices_GetObject(Services, ObjectPath, 0, NULL, &Instance, NULL);
    Pin("wmi-diskimage-get-wrong-type", hr);
    if (Instance)
    {
        WmiPinProperties("wmi-diskimage-wrong-type", Instance, TRUE, Iso);
        IWbemClassObject_Release(Instance);
    }
    SysFreeString(ObjectPath);
    DiskImageCall(Services, Class, "wmi-diskimage-mount-missing", Missing, 1, L"Mount", -1, -1);
    DiskImageCall(Services, Class, "wmi-diskimage-dismount-detached", Iso, 1, L"Dismount", -1, -1);
    DiskImageCall(Services, Class, "wmi-diskimage-mount-first", Iso, 1, L"Mount", -1, -1);
    DiskImageCall(Services, Class, "wmi-diskimage-mount-again", Iso, 1, L"Mount", -1, -1);
    Sleep(2000);
    Pin("wmi-diskimage-mount-again-listed", AttachedListHas(Iso));
    DiskImageCall(Services, Class, "wmi-diskimage-dismount-first", Iso, 1, L"Dismount", -1, -1);
    Sleep(2000);
    Pin("wmi-diskimage-dismount-first-listed", AttachedListHas(Iso));
    DiskImageCall(Services, Class, "wmi-diskimage-mount-bad-access", Iso, 1, L"Mount", 7, -1);
    Pin("wmi-diskimage-mount-bad-access-listed", AttachedListHas(Iso));
    DiskImageCall(Services, Class, "wmi-diskimage-dismount-bad-access", Iso, 1, L"Dismount", -1, -1);
    DiskImageCall(Services, Class, "wmi-diskimage-mount-iso-readwrite", Iso, 1, L"Mount", 2, -1);
    Pin("wmi-diskimage-mount-iso-readwrite-listed", AttachedListHas(Iso));
    DiskImageCall(Services, Class, "wmi-diskimage-dismount-iso-readwrite", Iso, 1, L"Dismount", -1, -1);
    DiskImageCall(Services, Class, "wmi-diskimage-mount-wrong-type", Iso, 3, L"Mount", -1, -1);
    Pin("wmi-diskimage-mount-wrong-type-listed", AttachedListHas(Iso));
    DiskImageCall(Services, Class, "wmi-diskimage-dismount-wrong-type", Iso, 1, L"Dismount", -1, -1);
    MakePath(Vhdx, L"lntwmi.vhdx");
    if (MakeVhdVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx))
    {
        DiskImageCall(Services, Class, "wmi-diskimage-mount-vhdx-readonly", Vhdx, 3, L"Mount", 3, -1);
        Pin("wmi-diskimage-mount-vhdx-readonly-listed", AttachedListHas(Vhdx));
        DiskImageCall(Services, Class, "wmi-diskimage-mount-vhdx-again", Vhdx, 3, L"Mount", 2, -1);
        DiskImageCall(Services, Class, "wmi-diskimage-dismount-vhdx", Vhdx, 3, L"Dismount", -1, -1);
        Pin("wmi-diskimage-dismount-vhdx-listed", AttachedListHas(Vhdx));
        DeleteFileW(Vhdx);
    }
}

static void DiskImageWmi(PCWSTR Iso)
{
    IWbemClassObject *Class = NULL, *Instance = NULL, *InSignature = NULL, *InParams = NULL, *OutParams = NULL;
    IWbemClassObject *In, *Out;
    IWbemServices *Services = NULL;
    IWbemLocator *Locator = NULL;
    WCHAR Path[MAX_PATH * 2 + 64], *Cursor;
    BSTR Namespace, ClassName, ObjectPath, Method, MethodName;
    char Name[192];
    VARIANT Value;
    HRESULT hr;
    ULONG Index;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CoInitializeSecurity(NULL, -1, NULL, NULL, RPC_C_AUTHN_LEVEL_DEFAULT, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE, NULL);
    hr = CoCreateInstance(&TestClsidWbemLocator, NULL, CLSCTX_INPROC_SERVER, &TestIidWbemLocator, (void **)&Locator);
    Pin("wmi-locator", hr);
    if (FAILED(hr))
        goto Done;
    Namespace = SysAllocString(L"ROOT\\Microsoft\\Windows\\Storage");
    hr = IWbemLocator_ConnectServer(Locator, Namespace, NULL, NULL, NULL, 0, NULL, NULL, &Services);
    SysFreeString(Namespace);
    Pin("wmi-storage-namespace", hr);
    if (FAILED(hr))
        goto Done;
    CoSetProxyBlanket((IUnknown *)Services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL, RPC_C_AUTHN_LEVEL_CALL,
                      RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
    ClassName = SysAllocString(L"MSFT_DiskImage");
    hr = IWbemServices_GetObject(Services, ClassName, 0, NULL, &Class, NULL);
    SysFreeString(ClassName);
    Pin("wmi-diskimage-class", hr);
    if (FAILED(hr))
        goto Done;
    WmiPinProperties("wmi-diskimage-property-", Class, FALSE, NULL);
    if (SUCCEEDED(IWbemClassObject_BeginMethodEnumeration(Class, 0)))
    {
        while (IWbemClassObject_NextMethod(Class, 0, &MethodName, &In, &Out) == WBEM_S_NO_ERROR)
        {
            WmiPinName(Name, sizeof(Name), "wmi-diskimage-method-", MethodName);
            Pin(Name, 1);
            strcat(Name, "-in-");
            if (In)
            {
                WmiPinProperties(Name, In, FALSE, NULL);
                IWbemClassObject_Release(In);
            }
            Name[strlen(Name) - 3] = 0;
            strcat(Name, "out-");
            if (Out)
            {
                WmiPinProperties(Name, Out, FALSE, NULL);
                IWbemClassObject_Release(Out);
            }
            SysFreeString(MethodName);
        }
        IWbemClassObject_EndMethodEnumeration(Class);
    }

    lstrcpyW(Path, L"MSFT_DiskImage.ImagePath=\"");
    Cursor = Path + lstrlenW(Path);
    for (Index = 0; Iso[Index]; Index++)
    {
        if (Iso[Index] == L'\\' || Iso[Index] == L'"')
            *Cursor++ = L'\\';
        *Cursor++ = Iso[Index];
    }
    lstrcpyW(Cursor, L"\",StorageType=1");
    ObjectPath = SysAllocString(Path);
    hr = IWbemServices_GetObject(Services, ObjectPath, 0, NULL, &Instance, NULL);
    Pin("wmi-diskimage-get-detached", hr);
    if (SUCCEEDED(hr))
    {
        WmiPinProperties("wmi-diskimage-detached-", Instance, TRUE, Iso);
        IWbemClassObject_Release(Instance);
        Instance = NULL;
    }
    Method = SysAllocString(L"Mount");
    if (SUCCEEDED(IWbemClassObject_GetMethod(Class, Method, 0, &InSignature, NULL)) && InSignature)
        IWbemClassObject_SpawnInstance(InSignature, 0, &InParams);
    hr = IWbemServices_ExecMethod(Services, ObjectPath, Method, 0, NULL, InParams, &OutParams, NULL);
    SysFreeString(Method);
    Pin("wmi-diskimage-mount", hr);
    if (OutParams)
    {
        VariantInit(&Value);
        if (SUCCEEDED(IWbemClassObject_Get(OutParams, L"ReturnValue", 0, &Value, NULL, NULL)) &&
            SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_UI4)))
            Pin("wmi-diskimage-mount-return", V_UI4(&Value));
        VariantClear(&Value);
        WmiPinProperties("wmi-diskimage-mount-out-", OutParams, TRUE, Iso);
        IWbemClassObject_Release(OutParams);
        OutParams = NULL;
    }
    Pin("wmi-diskimage-mount-listed", AttachedListHas(Iso));
    hr = IWbemServices_GetObject(Services, ObjectPath, 0, NULL, &Instance, NULL);
    Pin("wmi-diskimage-get-attached", hr);
    if (SUCCEEDED(hr))
    {
        WmiPinProperties("wmi-diskimage-attached-", Instance, TRUE, Iso);
        IWbemClassObject_Release(Instance);
        Instance = NULL;
    }
    Method = SysAllocString(L"Dismount");
    hr = IWbemServices_ExecMethod(Services, ObjectPath, Method, 0, NULL, NULL, &OutParams, NULL);
    SysFreeString(Method);
    Pin("wmi-diskimage-dismount", hr);
    if (OutParams)
    {
        VariantInit(&Value);
        if (SUCCEEDED(IWbemClassObject_Get(OutParams, L"ReturnValue", 0, &Value, NULL, NULL)) &&
            SUCCEEDED(VariantChangeType(&Value, &Value, 0, VT_UI4)))
            Pin("wmi-diskimage-dismount-return", V_UI4(&Value));
        VariantClear(&Value);
        IWbemClassObject_Release(OutParams);
        OutParams = NULL;
    }
    Sleep(2000);
    Pin("wmi-diskimage-dismount-listed", AttachedListHas(Iso));
    SysFreeString(ObjectPath);
    DiskImageErrors(Services, Class, Iso);

Done:
    if (InParams)
        IWbemClassObject_Release(InParams);
    if (InSignature)
        IWbemClassObject_Release(InSignature);
    if (Class)
        IWbemClassObject_Release(Class);
    if (Services)
        IWbemServices_Release(Services);
    if (Locator)
        IWbemLocator_Release(Locator);
    CoUninitialize();
}

static BOOL Setup(PWSTR Iso, PWSTR Vhd, PWSTR Vhdx)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    winetest_mute_threshold = 1000000;
    if (!LoadVirtDisk())
        return FALSE;
    pCreateVirtualDisk = (void *)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    ok(pCreateVirtualDisk != NULL, "no CreateVirtualDisk\n");
    if (!pCreateVirtualDisk)
        return FALSE;
    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);
    MakePath(Iso, L"lntapi.iso");
    MakePath(Vhd, L"lntapi.vhd");
    MakePath(Vhdx, L"lntapi.vhdx");
    ok(MakeImage(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Iso), "cannot make %ls\n", Iso);
    ok(MakeImage(VIRTUAL_STORAGE_TYPE_DEVICE_VHD, Vhd), "cannot make %ls\n", Vhd);
    ok(MakeImage(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx), "cannot make %ls\n", Vhdx);
    return TRUE;
}

static void Cleanup(PCWSTR Iso, PCWSTR Vhd, PCWSTR Vhdx)
{
    DeleteFileW(Iso);
    DeleteFileW(Vhd);
    DeleteFileW(Vhdx);
}

START_TEST(VirtDiskApi)
{
    WCHAR Iso[MAX_PATH], Vhd[MAX_PATH], Vhdx[MAX_PATH];

    if (!Setup(Iso, Vhd, Vhdx))
        return;
    Section("open");
    OpenValidation(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Iso);
    OpenValidation(VIRTUAL_STORAGE_TYPE_DEVICE_VHD, Vhd);
    OpenValidation(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx);
    Section("blank");
    BlankFile(VIRTUAL_STORAGE_TYPE_DEVICE_VHD);
    BlankFile(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX);
    Section("create");
    CreateValidation(VIRTUAL_STORAGE_TYPE_DEVICE_ISO);
    CreateValidation(VIRTUAL_STORAGE_TYPE_DEVICE_VHD);
    CreateValidation(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX);
    Section("attach");
    AttachValidation(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Iso);
    AttachValidation(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx);
    Section("allattached");
    AllAttachedSizes(Iso);
    Section("class");
    ClassSecurity(Iso);
    Section("nonpnp");
    NonPnp(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Iso);
    NonPnp(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Vhdx);
    Section("end");
    Cleanup(Iso, Vhd, Vhdx);
}

START_TEST(VirtDiskLetters)
{
    WCHAR Iso[MAX_PATH], Vhd[MAX_PATH], Vhdx[MAX_PATH], Volume[MAX_PATH];

    if (!Setup(Iso, Vhd, Vhdx))
        return;
    MakePath(Volume, L"lntapivol.vhdx");
    Section("volume");
    ok(MakeVhdVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Volume), "cannot build %ls\n", Volume);
    Section("noletter");
    NoDriveLetter(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Iso);
    NoDriveLetter(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Volume);
    Section("security");
    AttachSecurity(Volume, Iso);
    Section("end");
    DeleteFileW(Volume);
    Cleanup(Iso, Vhd, Vhdx);
}

START_TEST(VirtDiskHost)
{
    WCHAR Iso[MAX_PATH], Vhd[MAX_PATH], Vhdx[MAX_PATH], Volume[MAX_PATH], FatRoot[4] = L"A:\\", Path[MAX_PATH];
    HANDLE Handle;
    WCHAR Letter = 0;

    if (!Setup(Iso, Vhd, Vhdx))
        return;
    MakePath(Volume, L"lntapifat.vhdx");
    Section("volume");
    ok(MakeVhdVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Volume), "cannot build %ls\n", Volume);
    if (Open(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Volume, VIRTUAL_DISK_ACCESS_ALL, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle) == ERROR_SUCCESS)
    {
        if (AttachPath(Handle, 0, NULL, NULL, Path) == ERROR_SUCCESS)
        {
            Letter = DriveLetterOf(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path);
            FatRoot[0] = Letter;
            Section("host");
            HostFiles(Letter ? FatRoot : NULL);
            Detach(Handle, Path);
        }
        CloseHandle(Handle);
    }
    ok(Letter != 0, "no volume for the FAT checks\n");
    Section("end");
    DeleteFileW(Volume);
    Cleanup(Iso, Vhd, Vhdx);
}

START_TEST(ShellImageEvents)
{
    WCHAR Iso[MAX_PATH], Vhd[MAX_PATH], Vhdx[MAX_PATH], Volume[MAX_PATH];

    if (!Setup(Iso, Vhd, Vhdx))
        return;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    MakePath(Volume, L"lntapievents.vhdx");
    Section("volume");
    ok(MakeVhdVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Volume), "cannot build %ls\n", Volume);
    Section("verbs");
    {
        static const PCWSTR Verbs[] = { L"Windows.IsoFile\\shell\\burn", L"Windows.IsoFile\\shell\\mount",
                                        L"Windows.VhdFile\\shell\\mount", L"Windows.VhdxFile\\shell\\mount" };
        static const PCSTR Names[] = { "shell-verb-iso-burn", "shell-verb-iso-mount", "shell-verb-vhd-mount", "shell-verb-vhdx-mount" };
        ULONG Index;
        HKEY Key;

        for (Index = 0; Index < RTL_NUMBER_OF(Verbs); Index++)
        {
            LONG Error = RegOpenKeyExW(HKEY_CLASSES_ROOT, Verbs[Index], 0, KEY_READ, &Key);

            Pin(Names[Index], Error);
            if (Error == ERROR_SUCCESS)
                RegCloseKey(Key);
        }
    }
    Section("events");
    SentMessageWakeProbe();
    CrossProcessWakeProbe();
    BroadcastProbe();
    ShellEvents(VIRTUAL_STORAGE_TYPE_DEVICE_ISO, Iso);
    ShellEvents(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Volume);
    Section("end");
    DeleteFileW(Volume);
    CoUninitialize();
    Cleanup(Iso, Vhd, Vhdx);
}

START_TEST(VdiskDiskpart)
{
    WCHAR Iso[MAX_PATH], Vhd[MAX_PATH], Vhdx[MAX_PATH];

    if (!Setup(Iso, Vhd, Vhdx))
        return;
    Section("diskpart");
    DiskpartVdisk(Iso);
    Section("end");
    Cleanup(Iso, Vhd, Vhdx);
}

START_TEST(DiskImageWmi)
{
    WCHAR Iso[MAX_PATH], Vhd[MAX_PATH], Vhdx[MAX_PATH];

    if (!Setup(Iso, Vhd, Vhdx))
        return;
    Section("wmi");
    DiskImageWmi(Iso);
    Section("end");
    Cleanup(Iso, Vhd, Vhdx);
}
