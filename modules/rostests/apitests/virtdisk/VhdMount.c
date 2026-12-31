/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for creating and attaching VHD and VHDX files with the virtual disk API
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include "isotest.h"

#define VHD_SIZE (16 * 1024 * 1024)
#define VHD_SECTOR 512
#define VOLUME_OFFSET (1024 * 1024)
#define VOLUME_SECTORS 16384

static const GUID VendorMicrosoft = { 0xEC984AEC, 0xA0F9, 0x47E9, { 0x90, 0x1F, 0x71, 0x41, 0x5A, 0x66, 0x34, 0x5B } };
static const GUID ZeroGuid = { 0 };
static const char VolumeFileText[] = "LiberNT VHD mount test\r\n";

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED, PHANDLE);

typedef struct _VHD_KIND
{
    PCSTR Name;
    ULONG DeviceId;
    BOOL Fixed;
    PCWSTR Extension;
} VHD_KIND;

static const VHD_KIND Kinds[] =
{
    { "VHD fixed", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, TRUE, L".vhd" },
    { "VHD dynamic", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, FALSE, L".vhd" },
    { "VHDX fixed", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, TRUE, L".vhdx" },
    { "VHDX dynamic", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, FALSE, L".vhdx" },
};

static WCHAR WorkDir[MAX_PATH];
static BOOL KeepFiles;

static void MakePath(PWSTR Path, PCWSTR Name, PCWSTR Extension)
{
    lstrcpyW(Path, WorkDir);
    lstrcatW(Path, Name);
    lstrcatW(Path, Extension);
}

static DWORD CreateDisk(ULONG DeviceId, PCWSTR Path, BOOL Fixed, ULONG64 Size, PCWSTR ParentPath, PHANDLE Handle)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;

    Type.DeviceId = DeviceId;
    Type.VendorId = VendorMicrosoft;
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.MaximumSize = ParentPath ? 0 : Size;
    Parameters.Version2.ParentPath = ParentPath;
    *Handle = NULL;
    return pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL,
                              Fixed ? CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION : CREATE_VIRTUAL_DISK_FLAG_NONE,
                              0, &Parameters, NULL, Handle);
}

static DWORD OpenDisk(ULONG DeviceId, PCWSTR Path, VIRTUAL_DISK_ACCESS_MASK Mask, OPEN_VIRTUAL_DISK_FLAG Flags, PHANDLE Handle)
{
    VIRTUAL_STORAGE_TYPE Type;

    Type.DeviceId = DeviceId;
    Type.VendorId = VendorMicrosoft;
    *Handle = NULL;
    return pOpenVirtualDisk(&Type, Path, Mask, Flags, NULL, Handle);
}

static DWORD OpenDiskV2(ULONG DeviceId, PCWSTR Path, BOOL ReadOnly, PHANDLE Handle)
{
    OPEN_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;

    Type.DeviceId = DeviceId;
    Type.VendorId = VendorMicrosoft;
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.ReadOnly = ReadOnly;
    *Handle = NULL;
    return pOpenVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, Handle);
}

static ULONG GetDiskNumber(HANDLE Handle, PWSTR Path)
{
    ULONG Size = MAX_PATH * sizeof(WCHAR);
    DWORD Error;

    memset(Path, 0, Size);
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_SUCCESS, "physical path: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return MAXDWORD;
    ok(!wcsncmp(Path, L"\\\\.\\PhysicalDrive", 17), "physical path '%ls'\n", Path);
    if (wcsncmp(Path, L"\\\\.\\PhysicalDrive", 17))
        return MAXDWORD;
    return wcstoul(Path + 17, NULL, 10);
}

static BOOL ReadSector(PCWSTR Device, ULONG64 Lba, PUCHAR Buffer)
{
    LARGE_INTEGER Offset;
    HANDLE Handle;
    DWORD Read = 0;
    BOOL Ret;

    Handle = CreateFileW(Device, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Offset.QuadPart = (LONGLONG)(Lba * VHD_SECTOR);
    Ret = SetFilePointerEx(Handle, Offset, NULL, FILE_BEGIN) && ReadFile(Handle, Buffer, VHD_SECTOR, &Read, NULL) && Read == VHD_SECTOR;
    CloseHandle(Handle);
    return Ret;
}

static DWORD WriteSector(PCWSTR Device, ULONG64 Lba, const UCHAR *Buffer)
{
    LARGE_INTEGER Offset, Position, Zero = {{0}};
    OVERLAPPED Overlapped = {0};
    HANDLE Handle;
    DWORD Written = 0, Error = ERROR_SUCCESS;

    Handle = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return GetLastError();
    Offset.QuadPart = (LONGLONG)(Lba * VHD_SECTOR);
    if (!SetFilePointerEx(Handle, Offset, NULL, FILE_BEGIN) || !WriteFile(Handle, Buffer, VHD_SECTOR, &Written, NULL))
        Error = GetLastError();
    else if (Written != VHD_SECTOR)
        Error = ERROR_WRITE_FAULT;
    else
    {
        ok(SetFilePointerEx(Handle, Zero, &Position, FILE_CURRENT) && Position.QuadPart == Offset.QuadPart + VHD_SECTOR,
           "%ls: a write at %I64d left the position at %I64d\n", Device, Offset.QuadPart, Position.QuadPart);
        Overlapped.Offset = Offset.LowPart;
        Overlapped.OffsetHigh = Offset.HighPart;
        ok(WriteFile(Handle, Buffer, VHD_SECTOR, &Written, &Overlapped) && Written == VHD_SECTOR, "%ls: error %lu\n", Device, GetLastError());
        ok(SetFilePointerEx(Handle, Zero, &Position, FILE_CURRENT) && Position.QuadPart == Offset.QuadPart + 2 * VHD_SECTOR,
           "%ls: a write with its own offset %I64d left the position at %I64d\n", Device, Offset.QuadPart, Position.QuadPart);
    }
    CloseHandle(Handle);
    return Error;
}

static void FillPattern(PUCHAR Buffer, PCSTR Name, ULONG Tag)
{
    ULONG Index;

    memset(Buffer, 0, VHD_SECTOR);
    for (Index = 0; Index < VHD_SECTOR; Index++)
        Buffer[Index] = (UCHAR)(Index * 7 + Tag);
    lstrcpynA((PSTR)Buffer, Name, 32);
}

static void GetHostSectors(PULONG Logical, PULONG Physical)
{
    WCHAR Volume[] = L"\\\\.\\A:";
    STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Alignment;
    STORAGE_PROPERTY_QUERY Query;
    DISK_GEOMETRY Geometry;
    HANDLE Handle;
    DWORD Returned;

    *Logical = *Physical = 0;
    Volume[4] = WorkDir[0];
    Handle = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    if (DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL))
        *Logical = *Physical = Geometry.BytesPerSector;
    memset(&Query, 0, sizeof(Query));
    Query.PropertyId = StorageAccessAlignmentProperty;
    Query.QueryType = PropertyStandardQuery;
    memset(&Alignment, 0, sizeof(Alignment));
    if (DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &Alignment, sizeof(Alignment), &Returned, NULL) &&
        Alignment.BytesPerPhysicalSector)
    {
        *Logical = Alignment.BytesPerLogicalSector;
        *Physical = Alignment.BytesPerPhysicalSector;
    }
    CloseHandle(Handle);
}

static PUCHAR ReadWholeFile(PCWSTR Path, PULONG Size)
{
    LARGE_INTEGER FileSize;
    PUCHAR Data = NULL;
    HANDLE File;
    DWORD Read;

    *Size = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    if (GetFileSizeEx(File, &FileSize) && FileSize.QuadPart < 64 * 1024 * 1024)
    {
        Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)FileSize.QuadPart + 1);
        if (Data && ReadFile(File, Data, (DWORD)FileSize.QuadPart, &Read, NULL) && Read == (DWORD)FileSize.QuadPart)
            *Size = Read;
    }
    CloseHandle(File);
    return Data;
}

static ULONG GetBe32(const UCHAR *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }
static ULONG GetLe32(const UCHAR *p) { return p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24); }

static const UCHAR *FindVhdxItem(const UCHAR *Data, ULONG Size, const GUID *Item)
{
    ULONG Region, Count, Index, Offset;

    if (Size < 4 * 1024 * 1024)
        return NULL;
    for (Index = 0; Index < GetLe32(Data + 196608 + 8); Index++)
    {
        if (GetLe32(Data + 196608 + 16 + 32 * Index) == 0x8B7CA206)
            break;
    }
    Region = GetLe32(Data + 196608 + 16 + 32 * Index + 16);
    if (Region + 65536 > Size)
        return NULL;
    Count = Data[Region + 10] | (Data[Region + 11] << 8);
    for (Index = 0; Index < Count; Index++)
    {
        if (!memcmp(Data + Region + 32 + 32 * Index, Item, sizeof(GUID)))
        {
            Offset = GetLe32(Data + Region + 32 + 32 * Index + 16);
            return Data + Region + Offset;
        }
    }
    return NULL;
}

static const UCHAR *VhdxCurrentHeader(const UCHAR *Data)
{
    ULONG64 First = *(const ULONG64 *)(Data + 65536 + 8), Second = *(const ULONG64 *)(Data + 131072 + 8);

    return Second > First ? Data + 131072 : Data + 65536;
}

static void TestLayout(PCSTR What, PCWSTR Path, const VHD_KIND *Kind, const GUID *Identifier, const GUID *DiskId)
{
    static const GUID FileParameters = { 0xCAA16737, 0xFA36, 0x4D43, { 0xB3, 0xB6, 0x33, 0xF0, 0xAA, 0x44, 0xE7, 0x6B } };
    static const GUID VirtualDiskIdItem = { 0xBECA12AB, 0xB2E6, 0x4523, { 0x93, 0xEF, 0xC3, 0x09, 0xE0, 0x00, 0xC7, 0x46 } };
    const UCHAR *Footer, *Dynamic, *Header, *Item;
    PUCHAR Data;
    ULONG Size;

    Data = ReadWholeFile(Path, &Size);
    ok(Data && Size, "%s cannot read %ls\n", What, Path);
    if (!Data || !Size)
        return;
    if (Kind->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD)
    {
        ok(Size == (Kind->Fixed ? VHD_SIZE + 512 : 8192), "%s created file size %lu\n", What, Size);
        Footer = Data + Size - 512;
        ok(!memcmp(Footer, "conectix", 8), "%s no footer\n", What);
        ok(GetBe32(Footer + 8) == 2, "%s features 0x%lx\n", What, GetBe32(Footer + 8));
        ok(GetBe32(Footer + 12) == 0x10000, "%s format version 0x%lx\n", What, GetBe32(Footer + 12));
        ok(GetBe32(Footer + 56) == ((481 << 16) | (4 << 8) | 17), "%s geometry 0x%lx\n", What, GetBe32(Footer + 56));
        ok(GetBe32(Footer + 60) == (Kind->Fixed ? 2u : 3u), "%s disk type %lu\n", What, GetBe32(Footer + 60));
        ok(!memcmp(Identifier, Footer + 68, 16), "%s identifier is not the footer unique ID\n", What);
        trace("%s disk id is the footer unique ID: %d\n", What, !memcmp(DiskId, Footer + 68, 16));
        if (!Kind->Fixed)
        {
            ok(!memcmp(Data, Footer, 512), "%s no footer copy at the start\n", What);
            ok(GetBe32(Footer + 20) == 512, "%s data offset %lu\n", What, GetBe32(Footer + 20));
            Dynamic = Data + 512;
            ok(!memcmp(Dynamic, "cxsparse", 8), "%s no dynamic header\n", What);
            ok(GetBe32(Dynamic + 20) == 1536, "%s table offset %lu\n", What, GetBe32(Dynamic + 20));
            ok(GetBe32(Dynamic + 28) == VHD_SIZE / (2 * 1024 * 1024), "%s max table entries %lu\n", What, GetBe32(Dynamic + 28));
            ok(GetBe32(Dynamic + 32) == 2 * 1024 * 1024, "%s block size %lu\n", What, GetBe32(Dynamic + 32));
        }
    }
    else
    {
        ok(Size == (Kind->Fixed ? VHD_SIZE + 4 * 1024 * 1024 : 4 * 1024 * 1024), "%s created file size %lu\n", What, Size);
        ok(!memcmp(Data, "vhdxfile", 8), "%s no file identifier\n", What);
        Header = VhdxCurrentHeader(Data);
        ok(GetLe32(Header + 68) == 1024 * 1024, "%s log length %lu\n", What, GetLe32(Header + 68));
        ok(*(const ULONG64 *)(Header + 72) == 1024 * 1024, "%s log offset %I64u\n", What, *(const ULONG64 *)(Header + 72));
        ok(!memcmp(Header + 48, &ZeroGuid, 16), "%s log GUID is not zero\n", What);
        trace("%s identifier is the data write GUID: %d, the file write GUID: %d\n", What,
              !memcmp(Identifier, Header + 32, 16), !memcmp(Identifier, Header + 16, 16));
        Item = FindVhdxItem(Data, Size, &FileParameters);
        ok(Item && GetLe32(Item) == (Kind->Fixed ? 2u : 32u) * 1024 * 1024, "%s file block size %lu\n", What, Item ? GetLe32(Item) : 0);
        ok(Item && GetLe32(Item + 4) == (Kind->Fixed ? 1u : 0u), "%s file parameter flags %lu\n", What, Item ? GetLe32(Item + 4) : 0);
        Item = FindVhdxItem(Data, Size, &VirtualDiskIdItem);
        ok(Item != NULL, "%s no virtual disk ID item\n", What);
        if (Item)
            trace("%s identifier is the virtual disk ID: %d, disk id is the virtual disk ID: %d\n", What,
                  !memcmp(Identifier, Item, 16), !memcmp(DiskId, Item, 16));
    }
    HeapFree(GetProcessHeap(), 0, Data);
}

static void TraceDependency(PCSTR What, PCWSTR Device)
{
    union
    {
        STORAGE_DEPENDENCY_INFO Info;
        UCHAR Buffer[4096];
    } u;
    STORAGE_DEPENDENCY_INFO_TYPE_2 *Entry;
    WCHAR Paths[2048];
    ULONG Used = 0, Size;
    HANDLE Handle;
    DWORD Error;
    PWSTR p;

    Handle = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    memset(&u, 0, sizeof(u));
    u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
    Error = pGetStorageDependencyInformation(Handle, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES,
                                             sizeof(u), &u.Info, &Used);
    trace("%s dependency: error %lu used %lu entries %lu\n", What, Error, Used, u.Info.NumberEntries);
    if (Error == ERROR_SUCCESS && u.Info.NumberEntries)
    {
        Entry = &u.Info.Version2Entries[0];
        trace("%s dependency flags 0x%x type %lu device '%ls' host '%ls' relative '%ls'\n", What, Entry->DependencyTypeFlags,
              Entry->VirtualStorageType.DeviceId, Entry->DependencyDeviceName, Entry->HostVolumeName, Entry->DependentVolumeRelativePath);
    }
    CloseHandle(Handle);
    Size = sizeof(Paths);
    memset(Paths, 0, sizeof(Paths));
    Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Paths);
    for (p = Paths; Error == ERROR_SUCCESS && *p && p < Paths + RTL_NUMBER_OF(Paths); p += wcslen(p) + 1)
        trace("%s attached '%ls'\n", What, p);
}

static void TestInformation(PCSTR What, HANDLE Handle, const VHD_KIND *Kind, ULONG Subtype)
{
    union
    {
        GET_VIRTUAL_DISK_INFO Info;
        UCHAR Buffer[1024];
    } u;
    ULONG Size, Used, HostLogical, HostPhysical;
    DWORD Error;

    GetHostSectors(&HostLogical, &HostPhysical);
    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = sizeof(u);
    Used = 0;
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, &Used);
    ok(Error == ERROR_SUCCESS, "%s size: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(u.Info.Size.VirtualSize == VHD_SIZE, "%s VirtualSize %I64u\n", What, u.Info.Size.VirtualSize);
        trace("%s PhysicalSize %I64u BlockSize %lu SectorSize %lu used %lu\n", What, u.Info.Size.PhysicalSize,
              u.Info.Size.BlockSize, u.Info.Size.SectorSize, Used);
        ok(u.Info.Size.SectorSize == VHD_SECTOR, "%s SectorSize %lu\n", What, u.Info.Size.SectorSize);
        if (Kind->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD)
            ok(u.Info.Size.BlockSize == (Kind->Fixed ? 0 : 2 * 1024 * 1024), "%s BlockSize %lu\n", What, u.Info.Size.BlockSize);
        else
            ok(u.Info.Size.BlockSize == (Kind->Fixed ? 0 : 32 * 1024 * 1024), "%s BlockSize %lu\n", What, u.Info.Size.BlockSize);
    }

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PROVIDER_SUBTYPE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s subtype: got %lu\n", What, Error);
    ok(u.Info.ProviderSubtype == Subtype, "%s subtype %lu\n", What, u.Info.ProviderSubtype);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s storage type: got %lu\n", What, Error);
    ok(u.Info.VirtualStorageType.DeviceId == Kind->DeviceId, "%s DeviceId %lu\n", What, u.Info.VirtualStorageType.DeviceId);
    ok(IsEqualGUID(&u.Info.VirtualStorageType.VendorId, &VendorMicrosoft), "%s vendor mismatch\n", What);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_IDENTIFIER;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s identifier: got %lu\n", What, Error);
    ok(!IsEqualGUID(&u.Info.Identifier, &ZeroGuid), "%s identifier is zero\n", What);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PHYSICAL_DISK;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s physical disk: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(u.Info.PhysicalDisk.LogicalSectorSize == HostLogical, "%s host logical sector %lu, expected %lu\n", What,
           u.Info.PhysicalDisk.LogicalSectorSize, HostLogical);
        ok(u.Info.PhysicalDisk.PhysicalSectorSize == HostPhysical, "%s host physical sector %lu, expected %lu\n", What,
           u.Info.PhysicalDisk.PhysicalSectorSize, HostPhysical);
        ok(u.Info.PhysicalDisk.IsRemote == FALSE, "%s remote %d\n", What, u.Info.PhysicalDisk.IsRemote);
    }

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_IS_4K_ALIGNED;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s 4K aligned: got %lu\n", What, Error);
    ok(u.Info.Is4kAligned == TRUE, "%s 4K aligned %d\n", What, u.Info.Is4kAligned);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_IS_LOADED;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s loaded: got %lu\n", What, Error);
    trace("%s loaded %d\n", What, u.Info.IsLoaded);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_DISK_ID;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s disk id: got %lu\n", What, Error);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_VHD_PHYSICAL_SECTOR_SIZE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s VHD physical sector size: got %lu\n", What, Error);
    ok(u.Info.VhdPhysicalSectorSize == (Kind->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD ? 512u : 4096u), "%s VHD physical sector size %lu\n",
       What, u.Info.VhdPhysicalSectorSize);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SMALLEST_SAFE_VIRTUAL_SIZE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_VHD_COULD_NOT_COMPUTE_MINIMUM_VIRTUAL_SIZE, "%s smallest safe size: got 0x%lx\n", What, Error);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_FRAGMENTATION;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS && u.Info.FragmentationPercentage == 0, "%s fragmentation: error %lu value %lu\n", What, Error,
       u.Info.FragmentationPercentage);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PARENT_LOCATION;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_VHD_INVALID_TYPE, "%s parent location: got 0x%lx\n", What, Error);
}

static void TestDevice(PCSTR What, PCWSTR Device, ULONG Number, const VHD_KIND *Kind, BOOL ReadOnly)
{
    union
    {
        STORAGE_DEVICE_DESCRIPTOR Device;
        STORAGE_ADAPTER_DESCRIPTOR Adapter;
        STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Alignment;
        UCHAR Buffer[1024];
    } u;
    STORAGE_PROPERTY_QUERY Query;
    STORAGE_DEVICE_NUMBER DeviceNumber;
    GET_LENGTH_INFORMATION Length;
    DISK_GEOMETRY_EX Geometry;
    HANDLE Handle;
    DWORD Returned, Error;
    BOOL Ret;

    Handle = CreateFileW(Device, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s open %ls: error %lu\n", What, Device, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;

    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &DeviceNumber, sizeof(DeviceNumber), &Returned, NULL);
    ok(Ret, "%s device number: error %lu\n", What, GetLastError());
    if (Ret)
    {
        ok(DeviceNumber.DeviceType == FILE_DEVICE_DISK, "%s device type %lu\n", What, DeviceNumber.DeviceType);
        ok(DeviceNumber.DeviceNumber == Number, "%s device number %lu, expected %lu\n", What, DeviceNumber.DeviceNumber, Number);
        ok(DeviceNumber.PartitionNumber == 0, "%s partition number %lu\n", What, DeviceNumber.PartitionNumber);
    }

    memset(&Query, 0, sizeof(Query));
    Query.PropertyId = StorageDeviceProperty;
    Query.QueryType = PropertyStandardQuery;
    memset(&u, 0, sizeof(u));
    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &u, sizeof(u), &Returned, NULL);
    ok(Ret, "%s device property: error %lu\n", What, GetLastError());
    if (Ret)
    {
        ok(u.Device.DeviceType == 0x00, "%s peripheral type %u\n", What, u.Device.DeviceType);
        ok(u.Device.RemovableMedia == FALSE, "%s removable %u\n", What, u.Device.RemovableMedia);
        ok(u.Device.BusType == BusTypeFileBackedVirtual, "%s bus %u\n", What, u.Device.BusType);
        ok(u.Device.VendorIdOffset && !strcmp((char *)u.Buffer + u.Device.VendorIdOffset, "Msft    "), "%s vendor '%s'\n", What,
           u.Device.VendorIdOffset ? (char *)u.Buffer + u.Device.VendorIdOffset : "");
        ok(u.Device.ProductIdOffset && !strcmp((char *)u.Buffer + u.Device.ProductIdOffset, "Virtual Disk    "), "%s product '%s'\n", What,
           u.Device.ProductIdOffset ? (char *)u.Buffer + u.Device.ProductIdOffset : "");
        ok(u.Device.ProductRevisionOffset && !strcmp((char *)u.Buffer + u.Device.ProductRevisionOffset, "1.0 "), "%s revision '%s'\n", What,
           u.Device.ProductRevisionOffset ? (char *)u.Buffer + u.Device.ProductRevisionOffset : "");
    }

    memset(&Query, 0, sizeof(Query));
    Query.PropertyId = StorageAccessAlignmentProperty;
    Query.QueryType = PropertyStandardQuery;
    memset(&u, 0, sizeof(u));
    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &u, sizeof(u), &Returned, NULL);
    ok(Ret, "%s alignment property: error %lu\n", What, GetLastError());
    if (Ret)
    {
        ok(u.Alignment.BytesPerLogicalSector == VHD_SECTOR, "%s logical sector %lu\n", What, u.Alignment.BytesPerLogicalSector);
        ok(u.Alignment.BytesPerPhysicalSector == (Kind->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD ? 512 : 4096),
           "%s physical sector %lu\n", What, u.Alignment.BytesPerPhysicalSector);
    }

    Ret = DeviceIoControl(Handle, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &Length, sizeof(Length), &Returned, NULL);
    ok(Ret, "%s length: error %lu\n", What, GetLastError());
    if (Ret)
        ok(Length.Length.QuadPart == VHD_SIZE, "%s length %I64d\n", What, Length.Length.QuadPart);

    Ret = DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL);
    ok(Ret, "%s geometry: error %lu\n", What, GetLastError());
    if (Ret)
    {
        ok(Geometry.Geometry.BytesPerSector == VHD_SECTOR, "%s bytes per sector %lu\n", What, Geometry.Geometry.BytesPerSector);
        ok(Geometry.Geometry.MediaType == FixedMedia, "%s media %u\n", What, Geometry.Geometry.MediaType);
        ok(Geometry.DiskSize.QuadPart == VHD_SIZE, "%s disk size %I64d\n", What, Geometry.DiskSize.QuadPart);
    }

    SetLastError(0xdeadbeef);
    Ret = DeviceIoControl(Handle, IOCTL_DISK_IS_WRITABLE, NULL, 0, NULL, 0, &Returned, NULL);
    Error = GetLastError();
    if (ReadOnly)
        ok(!Ret && Error == ERROR_WRITE_PROTECT, "%s writable: ret %d error %lu\n", What, Ret, Error);
    else
        ok(Ret, "%s writable: error %lu\n", What, Error);
    CloseHandle(Handle);
}

static void CheckPnpIds(PCSTR What, ULONG Number)
{
    static const GUID DiskInterface = { 0x53f56307, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
    union
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        UCHAR Buffer[1024];
    } u;
    SP_DEVICE_INTERFACE_DATA Interface;
    SP_DEVINFO_DATA DevInfo;
    STORAGE_DEVICE_NUMBER DeviceNumber;
    WCHAR Id[MAX_DEVICE_ID_LEN];
    DEVINST DevInst = 0, Parent;
    HDEVINFO Set;
    HANDLE Handle;
    DWORD Index, Returned;
    ULONG Capabilities, Size;

    Set = SetupDiGetClassDevsW(&DiskInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; !DevInst; Index++)
    {
        Interface.cbSize = sizeof(Interface);
        if (!SetupDiEnumDeviceInterfaces(Set, NULL, &DiskInterface, Index, &Interface))
            break;
        u.Detail.cbSize = sizeof(u.Detail);
        DevInfo.cbSize = sizeof(DevInfo);
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Interface, &u.Detail, sizeof(u), NULL, &DevInfo))
            continue;
        Handle = CreateFileW(u.Detail.DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            continue;
        if (DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &DeviceNumber, sizeof(DeviceNumber), &Returned, NULL) &&
            DeviceNumber.DeviceNumber == Number)
        {
            DevInst = DevInfo.DevInst;
        }
        CloseHandle(Handle);
    }
    SetupDiDestroyDeviceInfoList(Set);
    ok(DevInst != 0, "%s no device node\n", What);
    if (!DevInst)
        return;

    Id[0] = 0;
    CM_Get_Device_IDW(DevInst, Id, RTL_NUMBER_OF(Id), 0);
    ok(!_wcsnicmp(Id, L"SCSI\\Disk&Ven_Msft&Prod_Virtual_Disk\\", 37), "%s device ID '%ls'\n", What, Id);
    Size = sizeof(Capabilities);
    Capabilities = 0;
    CM_Get_DevNode_Registry_PropertyW(DevInst, CM_DRP_CAPABILITIES, NULL, &Capabilities, &Size, 0);
    trace("%s capabilities 0x%lx\n", What, Capabilities);
    ok(Capabilities == (CM_DEVCAP_EJECTSUPPORTED | CM_DEVCAP_SILENTINSTALL | CM_DEVCAP_RAWDEVICEOK), "%s capabilities 0x%lx\n", What, Capabilities);
    if (CM_Get_Parent(&Parent, DevInst, 0) == CR_SUCCESS)
    {
        Id[0] = 0;
        CM_Get_Device_IDW(Parent, Id, RTL_NUMBER_OF(Id), 0);
        ok(!_wcsnicmp(Id, L"{8e7bd593-6e6c-4c52-86a6-77175494dd8e}\\MsVhdHba\\", 48), "%s controller ID '%ls'\n", What, Id);
    }
}

static void TestKind(const VHD_KIND *Kind)
{
    WCHAR Path[MAX_PATH], Device[MAX_PATH];
    UCHAR Pattern[VHD_SECTOR], Sector[VHD_SECTOR];
    LARGE_INTEGER FileSize;
    HANDLE Handle, Handle2, File;
    ULONG Number, Number2;
    WCHAR Device2[MAX_PATH];
    PCSTR What = Kind->Name;
    DWORD Error;
    ULONG Size;

    MakePath(Path, Kind->Fixed ? L"lntfixed" : L"lntdynamic", Kind->Extension);
    DeleteFileW(Path);

    Error = CreateDisk(Kind->DeviceId, Path, Kind->Fixed, VHD_SIZE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "%s create: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    TestInformation(What, Handle, Kind, Kind->Fixed ? 2 : 3);
    {
        union
        {
            GET_VIRTUAL_DISK_INFO Info;
            UCHAR Buffer[256];
        } u;
        GUID Identifier, DiskId;

        memset(&u, 0, sizeof(u));
        u.Info.Version = GET_VIRTUAL_DISK_INFO_IDENTIFIER;
        Size = sizeof(u);
        pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
        Identifier = u.Info.Identifier;
        memset(&u, 0, sizeof(u));
        u.Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_DISK_ID;
        Size = sizeof(u);
        pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
        DiskId = u.Info.VirtualDiskId;
        CloseHandle(Handle);
        TestLayout(What, Path, Kind, &Identifier, &DiskId);
        Error = OpenDiskV2(Kind->DeviceId, Path, FALSE, &Handle);
        ok(Error == ERROR_SUCCESS, "%s open after create: got %lu\n", What, Error);
        if (Error != ERROR_SUCCESS)
            return;
    }

    Size = MAX_PATH * sizeof(WCHAR);
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Device);
    ok(Error == ERROR_DEV_NOT_EXIST, "%s path before attach: got %lu\n", What, Error);

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s attach: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }
    Number = GetDiskNumber(Handle, Device);
    trace("%s attached as %ls\n", What, Device);
    TestDevice(What, Device, Number, Kind, FALSE);
    CheckPnpIds(What, Number);
    TraceDependency(What, Device);

    FillPattern(Pattern, What, 1);
    Error = WriteSector(Device, 100, Pattern);
    ok(Error == ERROR_SUCCESS, "%s write: got %lu\n", What, Error);
    memset(Sector, 0xcc, sizeof(Sector));
    ok(ReadSector(Device, 100, Sector) && !memcmp(Sector, Pattern, VHD_SECTOR), "%s read back mismatch\n", What);
    memset(Sector, 0xcc, sizeof(Sector));
    ok(ReadSector(Device, 30000, Sector), "%s read unwritten: error %lu\n", What, GetLastError());
    ok(Sector[0] == 0 && !memcmp(Sector, Sector + 1, VHD_SECTOR - 1), "%s unwritten sector is not zero\n", What);

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SHARING_VIOLATION, "%s attach twice: got %lu\n", What, Error);

    Error = OpenDisk(Kind->DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle2);
    ok(Error == ERROR_SHARING_VIOLATION, "%s second open: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle2);
    Error = OpenDisk(Kind->DeviceId, Path, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle2);
    ok(Error == ERROR_SUCCESS, "%s information open while attached: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = MAX_PATH * sizeof(WCHAR);
        memset(Device2, 0, sizeof(Device2));
        Error = pGetVirtualDiskPhysicalPath(Handle2, &Size, Device2);
        ok(Error == ERROR_SUCCESS && !wcscmp(Device2, Device), "%s information handle path: got %lu '%ls'\n", What, Error, Device2);
        CloseHandle(Handle2);
    }
    ok(DeviceExists(Device), "%s closing the second handle detached the disk\n", What);

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
    ok(Error == ERROR_SUCCESS, "%s shared read of the file while attached read-write: got %lu\n", What, Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
    ok(Error == ERROR_SHARING_VIOLATION, "%s exclusive read of the file while attached read-write: got %lu\n", What, Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "%s detach: got %lu\n", What, Error);
    ok(WaitDevice(Device, FALSE), "%s %ls is still present after detach\n", What, Device);
    CloseHandle(Handle);

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s open the file: error %lu\n", What, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        GetFileSizeEx(File, &FileSize);
        trace("%s file size %I64d\n", What, FileSize.QuadPart);
        CloseHandle(File);
    }

    Error = OpenDisk(Kind->DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_SUCCESS, "%s reopen: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    TestInformation(What, Handle, Kind, Kind->Fixed ? 2 : 3);
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_ACCESS_DENIED, "%s read-write attach from a read handle: got %lu\n", What, Error);
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s attach read-only: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        Number2 = GetDiskNumber(Handle, Device2);
        TestDevice(What, Device2, Number2, Kind, TRUE);
        memset(Sector, 0xcc, sizeof(Sector));
        ok(ReadSector(Device2, 100, Sector) && !memcmp(Sector, Pattern, VHD_SECTOR), "%s data did not persist\n", What);
        Error = WriteSector(Device2, 101, Pattern);
        ok(Error == ERROR_IO_DEVICE, "%s write to a read-only disk: got %lu\n", What, Error);

        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : ERROR_SUCCESS;
        ok(Error == ERROR_SUCCESS, "%s open the file while attached read-only: got %lu\n", What, Error);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }
    CloseHandle(Handle);
    ok(WaitDevice(Device2, FALSE), "%s %ls is still present after the handle closed\n", What, Device2);

    Error = OpenDiskV2(Kind->DeviceId, Path, FALSE, &Handle);
    ok(Error == ERROR_SUCCESS, "%s version 2 open: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME, 0, NULL, NULL);
        ok(Error == ERROR_SUCCESS, "%s attach permanent: got %lu\n", What, Error);
        Number = (Error == ERROR_SUCCESS) ? GetDiskNumber(Handle, Device) : MAXDWORD;
        CloseHandle(Handle);
        if (Number != MAXDWORD)
        {
            Sleep(500);
            ok(DeviceExists(Device), "%s permanent disk detached when its handle closed\n", What);
            Error = OpenDisk(Kind->DeviceId, Path, VIRTUAL_DISK_ACCESS_DETACH | VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
            ok(Error == ERROR_SUCCESS, "%s open for detach: got %lu\n", What, Error);
            if (Error == ERROR_SUCCESS)
            {
                Size = MAX_PATH * sizeof(WCHAR);
                memset(Device2, 0, sizeof(Device2));
                Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Device2);
                ok(Error == ERROR_SUCCESS && !wcscmp(Device2, Device), "%s path from a new handle: got %lu '%ls'\n", What, Error, Device2);
                Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
                ok(Error == ERROR_SUCCESS, "%s detach from a new handle: got %lu\n", What, Error);
                ok(WaitDevice(Device, FALSE), "%s %ls is still present after a new handle detached it\n", What, Device);
                CloseHandle(Handle);
            }
        }
    }

    if (!KeepFiles)
        DeleteFileW(Path);
}

static void TestDifferencing(ULONG DeviceId, PCWSTR Extension, PCSTR What)
{
    WCHAR Parent[MAX_PATH], Child[MAX_PATH], Device[MAX_PATH], Moved[MAX_PATH];
    UCHAR Pattern[VHD_SECTOR], Pattern2[VHD_SECTOR], Sector[VHD_SECTOR];
    union
    {
        GET_VIRTUAL_DISK_INFO Info;
        UCHAR Buffer[2048];
    } u;
    GUID ParentId;
    HANDLE Handle;
    ULONG Size, Number;
    DWORD Error;

    MakePath(Parent, L"lntparent", Extension);
    MakePath(Child, L"lntchild", Extension);
    MakePath(Moved, L"lntmoved", Extension);
    DeleteFileW(Child);
    DeleteFileW(Parent);
    DeleteFileW(Moved);

    Error = CreateDisk(DeviceId, Parent, FALSE, VHD_SIZE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "%s parent create: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_IDENTIFIER;
    Size = sizeof(u);
    pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ParentId = u.Info.Identifier;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s parent attach: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        GetDiskNumber(Handle, Device);
        FillPattern(Pattern, "parent", 3);
        ok(WriteSector(Device, 200, Pattern) == ERROR_SUCCESS, "%s parent write failed\n", What);
        pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        WaitDevice(Device, FALSE);
    }
    CloseHandle(Handle);

    Error = OpenDisk(DeviceId, Parent, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_SUCCESS, "%s parent information open: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        memset(&u, 0, sizeof(u));
        u.Info.Version = GET_VIRTUAL_DISK_INFO_IDENTIFIER;
        Size = sizeof(u);
        pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
        trace("%s parent identifier changed with the write: %d\n", What, !IsEqualGUID(&u.Info.Identifier, &ParentId));
        ParentId = u.Info.Identifier;
        CloseHandle(Handle);
    }

    Error = CreateDisk(DeviceId, Child, FALSE, 0, Parent, &Handle);
    ok(Error == ERROR_SUCCESS, "%s child create: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PROVIDER_SUBTYPE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS && u.Info.ProviderSubtype == 4, "%s child subtype: error %lu subtype %lu\n", What, Error, u.Info.ProviderSubtype);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS && u.Info.Size.VirtualSize == VHD_SIZE, "%s child size: error %lu size %I64u\n", What, Error, u.Info.Size.VirtualSize);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PARENT_LOCATION;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s parent location: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(u.Info.ParentLocation.ParentResolved == TRUE, "%s parent resolved %d\n", What, u.Info.ParentLocation.ParentResolved);
        ok(!_wcsicmp(u.Info.ParentLocation.ParentLocationBuffer, Parent), "%s parent '%ls'\n", What, u.Info.ParentLocation.ParentLocationBuffer);
    }

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PARENT_IDENTIFIER;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS, "%s parent identifier: got %lu\n", What, Error);
    ok(IsEqualGUID(&u.Info.ParentIdentifier, &ParentId), "%s parent identifier mismatch\n", What);

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PARENT_TIMESTAMP;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD)
        ok(Error == ERROR_SUCCESS && u.Info.ParentTimestamp == 0, "%s parent timestamp: error %lu value %lu\n", What, Error, u.Info.ParentTimestamp);
    else
        ok(Error == ERROR_NOT_SUPPORTED, "%s parent timestamp: got %lu\n", What, Error);

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s child attach: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        Number = GetDiskNumber(Handle, Device);
        memset(Sector, 0xcc, sizeof(Sector));
        ok(ReadSector(Device, 200, Sector) && !memcmp(Sector, Pattern, VHD_SECTOR), "%s child does not show the parent's data\n", What);
        FillPattern(Pattern2, "child", 5);
        ok(WriteSector(Device, 201, Pattern2) == ERROR_SUCCESS, "%s child write failed\n", What);
        ok(WriteSector(Device, 200, Pattern2) == ERROR_SUCCESS, "%s child overwrite failed\n", What);
        memset(Sector, 0xcc, sizeof(Sector));
        ok(ReadSector(Device, 200, Sector) && !memcmp(Sector, Pattern2, VHD_SECTOR), "%s child overwrite not visible\n", What);
        memset(Sector, 0xcc, sizeof(Sector));
        ok(ReadSector(Device, 202, Sector) && Sector[0] == 0 && !memcmp(Sector, Sector + 1, VHD_SECTOR - 1), "%s child sector 202 not zero\n", What);
        pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        WaitDevice(Device, FALSE);
        (void)Number;
    }
    CloseHandle(Handle);

    Error = OpenDisk(DeviceId, Parent, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_SUCCESS, "%s parent reopen: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
        ok(Error == ERROR_SUCCESS, "%s parent attach read-only: got %lu\n", What, Error);
        if (Error == ERROR_SUCCESS)
        {
            GetDiskNumber(Handle, Device);
            memset(Sector, 0xcc, sizeof(Sector));
            ok(ReadSector(Device, 200, Sector) && !memcmp(Sector, Pattern, VHD_SECTOR), "%s parent was modified\n", What);
            memset(Sector, 0xcc, sizeof(Sector));
            ok(ReadSector(Device, 201, Sector) && Sector[0] == 0, "%s parent got the child's write\n", What);
        }
        CloseHandle(Handle);
        WaitDevice(Device, FALSE);
    }

    Error = OpenDisk(DeviceId, Child, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NO_PARENTS, &Handle);
    ok(Error == ERROR_SUCCESS, "%s child open without parents: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    ok(MoveFileW(Parent, Moved), "%s move the parent: error %lu\n", What, GetLastError());
    Error = OpenDisk(DeviceId, Child, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_VHD_PARENT_VHD_NOT_FOUND, "%s child open with a missing parent: got 0x%lx\n", What, Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    MoveFileW(Moved, Parent);

    if (!KeepFiles)
    {
        DeleteFileW(Child);
        DeleteFileW(Parent);
    }
}

static void PutLe16(PUCHAR p, USHORT v) { p[0] = (UCHAR)v; p[1] = (UCHAR)(v >> 8); }
static void PutLe32(PUCHAR p, ULONG v) { PutLe16(p, (USHORT)v); PutLe16(p + 2, (USHORT)(v >> 16)); }

static void BuildFat16(PUCHAR Volume)
{
    PUCHAR Boot = Volume, Fat, Root, Data;
    ULONG FatSectors = 64, RootSectors = 32, Index;

    memset(Volume, 0, (1 + 2 * FatSectors + RootSectors + 1) * VHD_SECTOR);
    Boot[0] = 0xEB; Boot[1] = 0x3C; Boot[2] = 0x90;
    memcpy(Boot + 3, "MSDOS5.0", 8);
    PutLe16(Boot + 11, VHD_SECTOR);
    Boot[13] = 1;
    PutLe16(Boot + 14, 1);
    Boot[16] = 2;
    PutLe16(Boot + 17, 512);
    PutLe16(Boot + 19, VOLUME_SECTORS);
    Boot[21] = 0xF8;
    PutLe16(Boot + 22, (USHORT)FatSectors);
    PutLe16(Boot + 24, 63);
    PutLe16(Boot + 26, 16);
    PutLe32(Boot + 28, VOLUME_OFFSET / VHD_SECTOR);
    Boot[36] = 0x80;
    Boot[38] = 0x29;
    PutLe32(Boot + 39, 0x4C4E5456);
    memcpy(Boot + 43, "LNTVHD     ", 11);
    memcpy(Boot + 54, "FAT16   ", 8);
    Boot[510] = 0x55; Boot[511] = 0xAA;

    for (Index = 0; Index < 2; Index++)
    {
        Fat = Volume + (1 + Index * FatSectors) * VHD_SECTOR;
        Fat[0] = 0xF8; Fat[1] = 0xFF; Fat[2] = 0xFF; Fat[3] = 0xFF;
        Fat[4] = 0xFF; Fat[5] = 0xFF;
    }

    Root = Volume + (1 + 2 * FatSectors) * VHD_SECTOR;
    memcpy(Root, "LNTVHD     ", 11);
    Root[11] = 0x08;
    memcpy(Root + 32, "HELLO   TXT", 11);
    Root[32 + 11] = 0x20;
    PutLe16(Root + 32 + 24, 0x5B7D);
    PutLe16(Root + 32 + 26, 2);
    PutLe32(Root + 32 + 28, sizeof(VolumeFileText) - 1);

    Data = Volume + (1 + 2 * FatSectors + RootSectors) * VHD_SECTOR;
    memcpy(Data, VolumeFileText, sizeof(VolumeFileText) - 1);
}

static WCHAR FindVolumeLetter(ULONG DiskNumber)
{
    WCHAR Root[] = L"A:\\", Volume[] = L"\\\\.\\A:";
    STORAGE_DEVICE_NUMBER Number;
    ULONG Waited;
    HANDLE Handle;
    DWORD Returned;
    WCHAR Letter;
    BOOL Found;

    for (Waited = 0; Waited <= 10000; Waited += 50)
    {
        for (Letter = L'C'; Letter <= L'Z'; Letter++)
        {
            Root[0] = Letter;
            if (GetDriveTypeW(Root) != DRIVE_FIXED)
                continue;
            Volume[4] = Letter;
            Handle = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (Handle == INVALID_HANDLE_VALUE)
                continue;
            Found = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Returned, NULL) &&
                    Number.DeviceType == FILE_DEVICE_DISK && Number.DeviceNumber == DiskNumber;
            CloseHandle(Handle);
            if (Found)
                return Letter;
        }
        Sleep(50);
    }
    return 0;
}

static void CheckChs(PCSTR What, PCSTR Name, const UCHAR *Chs, ULONG Lba, const DISK_GEOMETRY *Geometry)
{
    ULONG PerCylinder = Geometry->TracksPerCylinder * Geometry->SectorsPerTrack;
    ULONG Cylinder = Lba / PerCylinder;
    ULONG Head = (Lba % PerCylinder) / Geometry->SectorsPerTrack;
    ULONG Sector = Lba % Geometry->SectorsPerTrack + 1;

    ok(Cylinder <= 1023, "%s %s LBA %lu is past cylinder 1023\n", What, Name, Lba);
    ok(Chs[0] == Head, "%s %s head %u, expected %lu\n", What, Name, Chs[0], Head);
    ok((Chs[1] & 0x3F) == Sector, "%s %s sector %u, expected %lu\n", What, Name, Chs[1] & 0x3F, Sector);
    ok(((Chs[1] & 0xC0) << 2 | Chs[2]) == Cylinder, "%s %s cylinder %u, expected %lu\n", What, Name,
       (Chs[1] & 0xC0) << 2 | Chs[2], Cylinder);
}

static void TestMbrChs(PCSTR What, HANDLE Disk, PCWSTR Device)
{
    DISK_GEOMETRY Geometry;
    UCHAR Mbr[VHD_SECTOR];
    const UCHAR *Entry = Mbr + 0x1BE;
    DWORD Returned;
    BOOL Ret;

    Ret = DeviceIoControl(Disk, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL);
    ok(Ret, "%s geometry: error %lu\n", What, GetLastError());
    if (!Ret || !Geometry.TracksPerCylinder || !Geometry.SectorsPerTrack)
        return;
    Ret = ReadSector(Device, 0, Mbr);
    ok(Ret, "%s read the MBR: error %lu\n", What, GetLastError());
    if (!Ret)
        return;
    ok(Entry[4] == PARTITION_FAT_16, "%s partition type %02x\n", What, Entry[4]);
    CheckChs(What, "start CHS", Entry + 1, VOLUME_OFFSET / VHD_SECTOR, &Geometry);
    CheckChs(What, "end CHS", Entry + 5, VOLUME_OFFSET / VHD_SECTOR + VOLUME_SECTORS - 1, &Geometry);
}

static void TestVolume(ULONG DeviceId, PCWSTR Extension, PCSTR What)
{
    struct
    {
        DRIVE_LAYOUT_INFORMATION_EX Layout;
        PARTITION_INFORMATION_EX Extra[3];
    } Layout;
    WCHAR Path[MAX_PATH], Device[MAX_PATH], Root[] = L"A:\\", FilePath[] = L"A:\\HELLO.TXT", Label[MAX_PATH], FileSystem[MAX_PATH];
    CREATE_DISK Create;
    HANDLE Handle, Disk, File;
    PUCHAR Volume;
    ULONG Number, Index, Sectors;
    DWORD Error, Returned, Read;
    char Text[64];
    WCHAR Letter = 0;
    BOOL Ret;

    MakePath(Path, L"lntvolume", Extension);
    DeleteFileW(Path);
    Error = CreateDisk(DeviceId, Path, FALSE, VHD_SIZE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "%s volume create: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s volume attach: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }
    Number = GetDiskNumber(Handle, Device);

    Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Disk != INVALID_HANDLE_VALUE, "%s open the disk: error %lu\n", What, GetLastError());
    if (Disk != INVALID_HANDLE_VALUE)
    {
        Sectors = 1 + 2 * 64 + 32 + 1;
        Volume = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Sectors * VHD_SECTOR);
        BuildFat16(Volume);
        for (Index = 0; Index < Sectors; Index++)
        {
            Error = WriteSector(Device, VOLUME_OFFSET / VHD_SECTOR + Index, Volume + Index * VHD_SECTOR);
            if (Error != ERROR_SUCCESS)
                break;
        }
        ok(Error == ERROR_SUCCESS, "%s write the volume: got %lu\n", What, Error);
        HeapFree(GetProcessHeap(), 0, Volume);
        memset(&Create, 0, sizeof(Create));
        Create.PartitionStyle = PARTITION_STYLE_MBR;
        Create.Mbr.Signature = 0x4C4E5456;
        Ret = DeviceIoControl(Disk, IOCTL_DISK_CREATE_DISK, &Create, sizeof(Create), NULL, 0, &Returned, NULL);
        ok(Ret, "%s create disk: error %lu\n", What, GetLastError());

        memset(&Layout, 0, sizeof(Layout));
        Layout.Layout.PartitionStyle = PARTITION_STYLE_MBR;
        Layout.Layout.PartitionCount = 4;
        Layout.Layout.Mbr.Signature = 0x4C4E5456;
        Layout.Layout.PartitionEntry[0].PartitionStyle = PARTITION_STYLE_MBR;
        Layout.Layout.PartitionEntry[0].StartingOffset.QuadPart = VOLUME_OFFSET;
        Layout.Layout.PartitionEntry[0].PartitionLength.QuadPart = (LONGLONG)VOLUME_SECTORS * VHD_SECTOR;
        Layout.Layout.PartitionEntry[0].PartitionNumber = 1;
        Layout.Layout.PartitionEntry[0].RewritePartition = TRUE;
        Layout.Layout.PartitionEntry[0].Mbr.PartitionType = PARTITION_FAT_16;
        Layout.Layout.PartitionEntry[0].Mbr.RecognizedPartition = TRUE;
        Layout.Layout.PartitionEntry[0].Mbr.HiddenSectors = VOLUME_OFFSET / VHD_SECTOR;
        for (Index = 1; Index < 4; Index++)
        {
            Layout.Layout.PartitionEntry[Index].PartitionStyle = PARTITION_STYLE_MBR;
            Layout.Layout.PartitionEntry[Index].RewritePartition = TRUE;
        }
        Ret = DeviceIoControl(Disk, IOCTL_DISK_SET_DRIVE_LAYOUT_EX, &Layout, sizeof(Layout), NULL, 0, &Returned, NULL);
        ok(Ret, "%s set layout: error %lu\n", What, GetLastError());
        if (Ret)
            TestMbrChs(What, Disk, Device);

        DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Returned, NULL);
        CloseHandle(Disk);
    }

    pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    WaitDevice(Device, FALSE);
    CloseHandle(Handle);

    Error = OpenDisk(DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_SUCCESS, "%s volume reopen: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s volume attach read-only: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
    {
        Number = GetDiskNumber(Handle, Device);
        Letter = FindVolumeLetter(Number);
        ok(Letter != 0, "%s no drive letter for the volume\n", What);
        if (Letter)
        {
            trace("%s volume on %lc:\n", What, Letter);
            Root[0] = Letter;
            FilePath[0] = Letter;
            Ret = GetVolumeInformationW(Root, Label, MAX_PATH, NULL, NULL, NULL, FileSystem, MAX_PATH);
            ok(Ret, "%s volume information: error %lu\n", What, GetLastError());
            if (Ret)
            {
                ok(!wcscmp(Label, L"LNTVHD"), "%s label '%ls'\n", What, Label);
                ok(!wcscmp(FileSystem, L"FAT"), "%s file system '%ls'\n", What, FileSystem);
            }
            File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            ok(File != INVALID_HANDLE_VALUE, "%s open %ls: error %lu\n", What, FilePath, GetLastError());
            if (File != INVALID_HANDLE_VALUE)
            {
                memset(Text, 0, sizeof(Text));
                Ret = ReadFile(File, Text, sizeof(Text), &Read, NULL);
                ok(Ret && !strcmp(Text, VolumeFileText), "%s content '%s'\n", What, Text);
                CloseHandle(File);
            }
        }
    }
    CloseHandle(Handle);
    WaitDevice(Device, FALSE);
    if (Letter)
    {
        Root[0] = Letter;
        ok(GetDriveTypeW(Root) == DRIVE_NO_ROOT_DIR, "%s drive %lc: still present after detach\n", What, Letter);
    }
    if (!KeepFiles)
        DeleteFileW(Path);
}

static void TestCreateErrors(void)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    WCHAR Path[MAX_PATH];
    HANDLE Handle;
    DWORD Error;

    MakePath(Path, L"lnterror", L".vhd");
    DeleteFileW(Path);
    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    Type.VendorId = VendorMicrosoft;

    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "NULL parameters: got %lu\n", Error);

    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.MaximumSize = 2 * 1024 * 1024;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "2 MB disk: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);

    Parameters.Version2.MaximumSize = VHD_SIZE + 1;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "unaligned size: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);

    Parameters.Version2.MaximumSize = VHD_SIZE;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_ALL, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "version 2 with an access mask: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);

    Parameters.Version2.BlockSizeInBytes = 1024 * 1024;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "VHD 1 MB blocks: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);

    Parameters.Version2.BlockSizeInBytes = 0;
    Parameters.Version2.SectorSizeInBytes = 4096;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "VHD 4 KB sectors: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);

    Parameters.Version2.SectorSizeInBytes = 0;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "create: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_FILE_EXISTS, "create over an existing file: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);

    MakePath(Path, L"lnterror", L".vhdx");
    DeleteFileW(Path);
    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    Parameters.Version2.BlockSizeInBytes = 3 * 1024 * 1024;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "VHDX 3 MB blocks: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    DeleteFileW(Path);
}

static void TestForeignImage(PCWSTR Dir, PCWSTR Name, ULONG DeviceId, PCSTR Pattern, ULONG Tag, ULONG Subtype, BOOL Child)
{
    union
    {
        GET_VIRTUAL_DISK_INFO Info;
        UCHAR Buffer[2048];
    } u;
    WCHAR Path[MAX_PATH], Device[MAX_PATH];
    UCHAR Expected[VHD_SECTOR], Sector[VHD_SECTOR];
    HANDLE Handle;
    ULONG Size;
    DWORD Error;

    lstrcpyW(Path, Dir);
    lstrcatW(Path, L"\\");
    lstrcatW(Path, Name);
    Error = OpenDisk(DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_SUCCESS, "%ls open: got 0x%lx\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return;

    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_PROVIDER_SUBTYPE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS && u.Info.ProviderSubtype == Subtype, "%ls subtype: error %lu subtype %lu\n", Name, Error,
       u.Info.ProviderSubtype);
    memset(&u, 0, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_SUCCESS && u.Info.Size.VirtualSize == VHD_SIZE, "%ls size: error %lu size %I64u\n", Name, Error,
       u.Info.Size.VirtualSize);
    if (Child)
    {
        memset(&u, 0, sizeof(u));
        u.Info.Version = GET_VIRTUAL_DISK_INFO_PARENT_LOCATION;
        Size = sizeof(u);
        Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
        ok(Error == ERROR_SUCCESS && u.Info.ParentLocation.ParentResolved, "%ls parent: error %lu resolved %d\n", Name, Error,
           u.Info.ParentLocation.ParentResolved);
    }

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%ls attach read-only: got %lu\n", Name, Error);
    if (Error == ERROR_SUCCESS)
    {
        GetDiskNumber(Handle, Device);
        FillPattern(Expected, Pattern, Tag);
        memset(Sector, 0xcc, sizeof(Sector));
        ok(ReadSector(Device, Child ? 200 : 100, Sector) && !memcmp(Sector, Expected, VHD_SECTOR), "%ls written sector mismatch\n", Name);
        if (Child)
        {
            memset(Sector, 0xcc, sizeof(Sector));
            ok(ReadSector(Device, 201, Sector) && !memcmp(Sector, Expected, VHD_SECTOR), "%ls sector 201 mismatch\n", Name);
            memset(Sector, 0xcc, sizeof(Sector));
            ok(ReadSector(Device, 202, Sector) && Sector[0] == 0 && !memcmp(Sector, Sector + 1, VHD_SECTOR - 1),
               "%ls sector 202 not zero\n", Name);
        }
        else
        {
            memset(Sector, 0xcc, sizeof(Sector));
            ok(ReadSector(Device, 30000, Sector) && Sector[0] == 0 && !memcmp(Sector, Sector + 1, VHD_SECTOR - 1),
               "%ls unwritten sector not zero\n", Name);
        }
    }
    CloseHandle(Handle);
    if (Error == ERROR_SUCCESS)
        ok(WaitDevice(Device, FALSE), "%ls still present after the handle closed\n", Name);
}

static void TestForeignVolume(PCWSTR Dir, PCWSTR Name, ULONG DeviceId)
{
    WCHAR Path[MAX_PATH], Device[MAX_PATH], Root[] = L"A:\\", FilePath[] = L"A:\\HELLO.TXT", Label[MAX_PATH];
    HANDLE Handle, File;
    DWORD Error, Read;
    char Text[64];
    WCHAR Letter;
    BOOL Ret;

    lstrcpyW(Path, Dir);
    lstrcatW(Path, L"\\");
    lstrcatW(Path, Name);
    Error = OpenDisk(DeviceId, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_SUCCESS, "%ls open: got 0x%lx\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%ls attach read-only: got %lu\n", Name, Error);
    if (Error == ERROR_SUCCESS)
    {
        Letter = FindVolumeLetter(GetDiskNumber(Handle, Device));
        ok(Letter != 0, "%ls no drive letter\n", Name);
        if (Letter)
        {
            Root[0] = FilePath[0] = Letter;
            Ret = GetVolumeInformationW(Root, Label, MAX_PATH, NULL, NULL, NULL, NULL, 0);
            ok(Ret && !wcscmp(Label, L"LNTVHD"), "%ls label: ret %d '%ls'\n", Name, Ret, Ret ? Label : L"");
            File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            ok(File != INVALID_HANDLE_VALUE, "%ls open %ls: error %lu\n", Name, FilePath, GetLastError());
            if (File != INVALID_HANDLE_VALUE)
            {
                memset(Text, 0, sizeof(Text));
                Ret = ReadFile(File, Text, sizeof(Text), &Read, NULL);
                ok(Ret && !strcmp(Text, VolumeFileText), "%ls content '%s'\n", Name, Text);
                CloseHandle(File);
            }
        }
    }
    CloseHandle(Handle);
    if (Error == ERROR_SUCCESS)
        WaitDevice(Device, FALSE);
}

START_TEST(VhdForeign)
{
    WCHAR Dir[MAX_PATH];

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!GetEnvironmentVariableW(L"LNT_VHD_FOREIGN", Dir, RTL_NUMBER_OF(Dir)))
    {
        skip("LNT_VHD_FOREIGN names no directory of images made by another system\n");
        return;
    }
    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    TestForeignImage(Dir, L"lntfixed.vhd", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, "VHD fixed", 1, 2, FALSE);
    TestForeignImage(Dir, L"lntdynamic.vhd", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, "VHD dynamic", 1, 3, FALSE);
    TestForeignImage(Dir, L"lntfixed.vhdx", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, "VHDX fixed", 1, 2, FALSE);
    TestForeignImage(Dir, L"lntdynamic.vhdx", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, "VHDX dynamic", 1, 3, FALSE);
    TestForeignImage(Dir, L"lntchild.vhd", VIRTUAL_STORAGE_TYPE_DEVICE_VHD, "child", 5, 4, TRUE);
    TestForeignImage(Dir, L"lntchild.vhdx", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, "child", 5, 4, TRUE);
    TestForeignVolume(Dir, L"lntvolume.vhd", VIRTUAL_STORAGE_TYPE_DEVICE_VHD);
    TestForeignVolume(Dir, L"lntvolume.vhdx", VIRTUAL_STORAGE_TYPE_DEVICE_VHDX);
}

START_TEST(VhdMount)
{
    WCHAR Keep[8];
    HMODULE VirtDisk;
    ULONG Index;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    VirtDisk = GetModuleHandleW(L"virtdisk.dll");
    pCreateVirtualDisk = (void *)GetProcAddress(VirtDisk, "CreateVirtualDisk");
    ok(pCreateVirtualDisk != NULL, "no CreateVirtualDisk\n");
    if (!pCreateVirtualDisk)
        return;

    KeepFiles = GetEnvironmentVariableW(L"LNT_VHD_KEEP", Keep, RTL_NUMBER_OF(Keep)) != 0;
    GetTempPathW(MAX_PATH, WorkDir);
    GetLongPathNameW(WorkDir, WorkDir, MAX_PATH);

    TestCreateErrors();
    for (Index = 0; Index < RTL_NUMBER_OF(Kinds); Index++)
        TestKind(&Kinds[Index]);
    TestDifferencing(VIRTUAL_STORAGE_TYPE_DEVICE_VHD, L".vhd", "VHD differencing");
    TestDifferencing(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, L".vhdx", "VHDX differencing");
    TestVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHD, L".vhd", "VHD volume");
    TestVolume(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, L".vhdx", "VHDX volume");
}

BOOL MakeVhdVolume(ULONG DeviceId, PCWSTR Path)
{
    struct
    {
        DRIVE_LAYOUT_INFORMATION_EX Layout;
        PARTITION_INFORMATION_EX Extra[3];
    } Layout;
    WCHAR Device[MAX_PATH] = { 0 };
    CREATE_DISK Create;
    HANDLE Handle, Disk;
    PUCHAR Volume;
    ULONG Index, Sectors;
    DWORD Returned;
    BOOL Ret;

    if (!pCreateVirtualDisk)
        pCreateVirtualDisk = (void *)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    if (!pCreateVirtualDisk)
        return FALSE;
    DeleteFileW(Path);
    if (CreateDisk(DeviceId, Path, FALSE, VHD_SIZE, NULL, &Handle) != ERROR_SUCCESS)
        return FALSE;
    Ret = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL) == ERROR_SUCCESS;
    if (Ret)
        Ret = GetDiskNumber(Handle, Device) != MAXDWORD;
    if (Ret)
    {
        Sectors = 1 + 2 * 64 + 32 + 1;
        Volume = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Sectors * VHD_SECTOR);
        Ret = Volume != NULL;
        if (Ret)
        {
            BuildFat16(Volume);
            for (Index = 0; Index < Sectors && Ret; Index++)
                Ret = WriteSector(Device, VOLUME_OFFSET / VHD_SECTOR + Index, Volume + Index * VHD_SECTOR) == ERROR_SUCCESS;
            HeapFree(GetProcessHeap(), 0, Volume);
        }
    }
    if (Ret)
    {
        Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        Ret = Disk != INVALID_HANDLE_VALUE;
        if (Ret)
        {
            memset(&Create, 0, sizeof(Create));
            Create.PartitionStyle = PARTITION_STYLE_MBR;
            Create.Mbr.Signature = 0x4C4E5457;
            Ret = DeviceIoControl(Disk, IOCTL_DISK_CREATE_DISK, &Create, sizeof(Create), NULL, 0, &Returned, NULL);
            memset(&Layout, 0, sizeof(Layout));
            Layout.Layout.PartitionStyle = PARTITION_STYLE_MBR;
            Layout.Layout.PartitionCount = 4;
            Layout.Layout.Mbr.Signature = 0x4C4E5457;
            Layout.Layout.PartitionEntry[0].PartitionStyle = PARTITION_STYLE_MBR;
            Layout.Layout.PartitionEntry[0].StartingOffset.QuadPart = VOLUME_OFFSET;
            Layout.Layout.PartitionEntry[0].PartitionLength.QuadPart = (LONGLONG)VOLUME_SECTORS * VHD_SECTOR;
            Layout.Layout.PartitionEntry[0].PartitionNumber = 1;
            Layout.Layout.PartitionEntry[0].RewritePartition = TRUE;
            Layout.Layout.PartitionEntry[0].Mbr.PartitionType = PARTITION_FAT_16;
            Layout.Layout.PartitionEntry[0].Mbr.RecognizedPartition = TRUE;
            Layout.Layout.PartitionEntry[0].Mbr.HiddenSectors = VOLUME_OFFSET / VHD_SECTOR;
            for (Index = 1; Index < 4; Index++)
            {
                Layout.Layout.PartitionEntry[Index].PartitionStyle = PARTITION_STYLE_MBR;
                Layout.Layout.PartitionEntry[Index].RewritePartition = TRUE;
            }
            if (Ret)
                Ret = DeviceIoControl(Disk, IOCTL_DISK_SET_DRIVE_LAYOUT_EX, &Layout, sizeof(Layout), NULL, 0, &Returned, NULL);
            DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Returned, NULL);
            CloseHandle(Disk);
        }
    }
    pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    if (Device[0])
        WaitDevice(Device, FALSE);
    CloseHandle(Handle);
    return Ret;
}

WCHAR FindVhdVolumeLetter(ULONG DiskNumber)
{
    return FindVolumeLetter(DiskNumber);
}

static ULONG Crc32c(const UCHAR *Data, SIZE_T Length)
{
    ULONG Crc = 0xFFFFFFFF, Bit;

    while (Length--)
    {
        Crc ^= *Data++;
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc & 1) ? (Crc >> 1) ^ 0x82F63B78 : Crc >> 1;
    }
    return ~Crc;
}

static BOOL FileRange(PCWSTR Path, ULONG64 Offset, PVOID Buffer, ULONG Length, BOOL Write)
{
    LARGE_INTEGER Position;
    HANDLE File;
    DWORD Done = 0;
    BOOL Ret;

    File = CreateFileW(Path, Write ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Position.QuadPart = (LONGLONG)Offset;
    Ret = SetFilePointerEx(File, Position, NULL, FILE_BEGIN) &&
          (Write ? WriteFile(File, Buffer, Length, &Done, NULL) : ReadFile(File, Buffer, Length, &Done, NULL)) && Done == Length;
    CloseHandle(File);
    return Ret;
}

static void PutLe64(PUCHAR p, ULONG64 v) { PutLe32(p, (ULONG)v); PutLe32(p + 4, (ULONG)(v >> 32)); }
static ULONG64 GetLe64(const UCHAR *p) { return GetLe32(p) | ((ULONG64)GetLe32(p + 4) << 32); }

static BOOL WriteLog(PCWSTR Path, ULONG64 Target, const UCHAR *Sector, ULONG DescriptorCount)
{
    static const GUID LogGuid = { 0x4C4E5458, 0x0001, 0x4C4F, { 0x47, 0x47, 0x55, 0x49, 0x44, 0x00, 0x00, 0x01 } };
    UCHAR Header[4096], Entry[8192];
    LARGE_INTEGER Size;
    ULONG64 Sequence, LogOffset;
    ULONG Slot, Current;
    HANDLE File;

    if (!FileRange(Path, 65536, Header, sizeof(Header), FALSE))
        return FALSE;
    Current = 0;
    if (FileRange(Path, 131072, Entry, sizeof(Header), FALSE) && GetLe64(Entry + 8) > GetLe64(Header + 8))
    {
        memcpy(Header, Entry, sizeof(Header));
        Current = 1;
    }
    LogOffset = GetLe64(Header + 72);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE || !GetFileSizeEx(File, &Size))
        return FALSE;
    CloseHandle(File);

    memset(Entry, 0, sizeof(Entry));
    memcpy(Entry, "loge", 4);
    PutLe32(Entry + 8, sizeof(Entry));
    PutLe32(Entry + 12, 0);
    PutLe64(Entry + 16, 1);
    PutLe32(Entry + 24, DescriptorCount);
    memcpy(Entry + 32, &LogGuid, 16);
    PutLe64(Entry + 48, (ULONG64)Size.QuadPart);
    PutLe64(Entry + 56, (ULONG64)Size.QuadPart);
    memcpy(Entry + 64, "desc", 4);
    memcpy(Entry + 68, Sector + 4092, 4);
    memcpy(Entry + 72, Sector, 8);
    PutLe64(Entry + 80, Target);
    PutLe64(Entry + 88, 1);
    memcpy(Entry + 4096, "data", 4);
    PutLe32(Entry + 4100, 0);
    memcpy(Entry + 4104, Sector + 8, 4084);
    PutLe32(Entry + 8188, 1);
    PutLe32(Entry + 4, Crc32c(Entry, sizeof(Entry)));
    if (!FileRange(Path, LogOffset, Entry, sizeof(Entry), TRUE))
        return FALSE;

    Sequence = GetLe64(Header + 8);
    for (Slot = 0; Slot < 2; Slot++)
    {
        PutLe64(Header + 8, ++Sequence);
        memcpy(Header + 48, &LogGuid, 16);
        PutLe32(Header + 4, 0);
        PutLe32(Header + 4, Crc32c(Header, sizeof(Header)));
        Current ^= 1;
        if (!FileRange(Path, Current ? 131072 : 65536, Header, sizeof(Header), TRUE))
            return FALSE;
    }
    return TRUE;
}

static ULONG64 FirstBlockOffset(PCWSTR Path)
{
    UCHAR Region[4096];
    ULONG64 Entry;
    ULONG Index;

    if (!FileRange(Path, 196608, Region, sizeof(Region), FALSE))
        return 0;
    for (Index = 0; Index < GetLe32(Region + 8) && Index < 64; Index++)
    {
        if (GetLe32(Region + 16 + Index * 32) == 0x2DC27766)
        {
            if (!FileRange(Path, GetLe64(Region + 32 + Index * 32), &Entry, sizeof(Entry), FALSE) || (Entry & 7) != 6)
                return 0;
            return (Entry >> 20) * 1024 * 1024;
        }
    }
    return 0;
}

static BOOL LogGuidIsZero(PCWSTR Path)
{
    UCHAR First[4096], Second[4096];
    const UCHAR *Header;
    ULONG Index;

    if (!FileRange(Path, 65536, First, sizeof(First), FALSE) || !FileRange(Path, 131072, Second, sizeof(Second), FALSE))
        return FALSE;
    Header = GetLe64(Second + 8) > GetLe64(First + 8) ? Second : First;
    for (Index = 0; Index < 16 && !Header[48 + Index]; Index++);
    return Index == 16;
}

START_TEST(VhdLog)
{
    UCHAR Before[VHD_SECTOR], Logged[4096], Sector[VHD_SECTOR], File[VHD_SECTOR];
    WCHAR Path[MAX_PATH], Device[MAX_PATH];
    ULONG64 Block;
    HANDLE Handle;
    DWORD Error;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    pCreateVirtualDisk = (void *)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    GetTempPathW(MAX_PATH, WorkDir);
    GetLongPathNameW(WorkDir, WorkDir, MAX_PATH);
    MakePath(Path, L"lntlog", L".vhdx");
    DeleteFileW(Path);

    Error = CreateDisk(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path, FALSE, VHD_SIZE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "create: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        GetDiskNumber(Handle, Device);
        FillPattern(Before, "log before", 7);
        ok(WriteSector(Device, 0, Before) == ERROR_SUCCESS, "write sector 0 failed\n");
        pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        WaitDevice(Device, FALSE);
    }
    CloseHandle(Handle);

    Block = FirstBlockOffset(Path);
    ok(Block == 4 * 1024 * 1024, "first block at %I64u\n", Block);
    if (!Block)
        return;
    memset(Logged, 0, sizeof(Logged));
    FillPattern(Logged, "log replayed", 9);
    ok(WriteLog(Path, Block, Logged, 1), "cannot write the log\n");
    ok(!LogGuidIsZero(Path), "the log GUID is zero after writing the log\n");

    Error = OpenDisk(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_ACCESS_DENIED, "read-only open with a log: got 0x%lx\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    Error = OpenDisk(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_ACCESS_DENIED, "information open with a log: got 0x%lx\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    ok(!LogGuidIsZero(Path), "a read-only open cleared the log\n");
    ok(FileRange(Path, Block, File, sizeof(File), FALSE) && !memcmp(File, Before, VHD_SECTOR), "a read-only open wrote the file\n");

    Error = OpenDiskV2(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path, FALSE, &Handle);
    ok(Error == ERROR_SUCCESS, "read-write open with a log: got 0x%lx\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(LogGuidIsZero(Path), "the open left the log before the handle closed\n");
        Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
        ok(Error == ERROR_SUCCESS, "attach after replay: got 0x%lx\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            GetDiskNumber(Handle, Device);
            memset(Sector, 0xcc, sizeof(Sector));
            ok(ReadSector(Device, 0, Sector) && !memcmp(Sector, Logged, VHD_SECTOR), "the disk does not show the replayed sector\n");
        }
        CloseHandle(Handle);
        if (Error == ERROR_SUCCESS)
            WaitDevice(Device, FALSE);
    }
    ok(LogGuidIsZero(Path), "a read-write open left the log\n");
    ok(FileRange(Path, Block, File, sizeof(File), FALSE) && !memcmp(File, Logged, VHD_SECTOR), "a read-write open did not replay the log\n");

    ok(WriteLog(Path, Block, Before, 127), "cannot write the malformed log\n");
    Error = OpenDisk(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Handle);
    ok(Error == ERROR_ACCESS_DENIED, "read-only open with a malformed log: got 0x%lx\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    Error = OpenDiskV2(VIRTUAL_STORAGE_TYPE_DEVICE_VHDX, Path, FALSE, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "read-write open with a malformed log: got 0x%lx\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    ok(FileRange(Path, Block, File, sizeof(File), FALSE) && !memcmp(File, Logged, VHD_SECTOR), "a malformed log changed the file\n");

    DeleteFileW(Path);
}
