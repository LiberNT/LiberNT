/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for attaching CD and DVD image files with the virtual disk API
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddcdrm.h>
#include <ntddstor.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include "isotest.h"

#define ISO_ROOT_SECTOR 20
#define ISO_FILE_SECTOR 21

const char IsoFileText[] = "LiberNT ISO mount test\r\n";
static const GUID CdRomInterface = { 0x53f56308, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };

DWORD (WINAPI *pOpenVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, OPEN_VIRTUAL_DISK_FLAG, POPEN_VIRTUAL_DISK_PARAMETERS, PHANDLE);
DWORD (WINAPI *pAttachVirtualDisk)(HANDLE, PSECURITY_DESCRIPTOR, ATTACH_VIRTUAL_DISK_FLAG, ULONG, PATTACH_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED);
DWORD (WINAPI *pDetachVirtualDisk)(HANDLE, DETACH_VIRTUAL_DISK_FLAG, ULONG);
DWORD (WINAPI *pGetVirtualDiskPhysicalPath)(HANDLE, PULONG, PWSTR);
DWORD (WINAPI *pGetVirtualDiskInformation)(HANDLE, PULONG, PGET_VIRTUAL_DISK_INFO, PULONG);
DWORD (WINAPI *pGetStorageDependencyInformation)(HANDLE, GET_STORAGE_DEPENDENCY_FLAG, ULONG, PSTORAGE_DEPENDENCY_INFO, PULONG);
DWORD (WINAPI *pGetAllAttachedVirtualDiskPhysicalPaths)(PULONG, PWSTR);

BOOL LoadVirtDisk(void)
{
    HMODULE VirtDisk;

    VirtDisk = LoadLibraryW(L"virtdisk.dll");
    if (!VirtDisk)
        return FALSE;
    pOpenVirtualDisk = (void *)GetProcAddress(VirtDisk, "OpenVirtualDisk");
    pAttachVirtualDisk = (void *)GetProcAddress(VirtDisk, "AttachVirtualDisk");
    pDetachVirtualDisk = (void *)GetProcAddress(VirtDisk, "DetachVirtualDisk");
    pGetVirtualDiskPhysicalPath = (void *)GetProcAddress(VirtDisk, "GetVirtualDiskPhysicalPath");
    pGetVirtualDiskInformation = (void *)GetProcAddress(VirtDisk, "GetVirtualDiskInformation");
    pGetStorageDependencyInformation = (void *)GetProcAddress(VirtDisk, "GetStorageDependencyInformation");
    pGetAllAttachedVirtualDiskPhysicalPaths = (void *)GetProcAddress(VirtDisk, "GetAllAttachedVirtualDiskPhysicalPaths");
    return pOpenVirtualDisk && pAttachVirtualDisk && pDetachVirtualDisk && pGetVirtualDiskPhysicalPath && pGetVirtualDiskInformation &&
           pGetStorageDependencyInformation && pGetAllAttachedVirtualDiskPhysicalPaths;
}

static HDEVINFO (WINAPI *pSetupDiGetClassDevsW)(const GUID *, PCWSTR, HWND, DWORD);
static BOOL (WINAPI *pSetupDiEnumDeviceInterfaces)(HDEVINFO, PSP_DEVINFO_DATA, const GUID *, DWORD, PSP_DEVICE_INTERFACE_DATA);
static BOOL (WINAPI *pSetupDiGetDeviceInterfaceDetailW)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, PSP_DEVICE_INTERFACE_DETAIL_DATA_W, DWORD, PDWORD, PSP_DEVINFO_DATA);
static BOOL (WINAPI *pSetupDiDestroyDeviceInfoList)(HDEVINFO);
static CONFIGRET (WINAPI *pCM_Get_Device_IDW)(DEVINST, PWSTR, ULONG, ULONG);
static CONFIGRET (WINAPI *pCM_Get_Parent)(PDEVINST, DEVINST, ULONG);
static CONFIGRET (WINAPI *pCM_Get_DevNode_Registry_PropertyW)(DEVINST, ULONG, PULONG, PVOID, PULONG, ULONG);
static CONFIGRET (WINAPI *pCM_Request_Device_EjectW)(DEVINST, PPNP_VETO_TYPE, PWSTR, ULONG, ULONG);

static WCHAR IsoPath[MAX_PATH];
static WCHAR OddPath[MAX_PATH];
static WCHAR NoIdPath[MAX_PATH];
static WCHAR ShortPath[MAX_PATH];
static WCHAR MinPath[MAX_PATH];
static WCHAR MissingPath[MAX_PATH];

static void Put16(UCHAR *p, USHORT v)
{
    p[0] = (UCHAR)v; p[1] = (UCHAR)(v >> 8);
    p[2] = (UCHAR)(v >> 8); p[3] = (UCHAR)v;
}

static void Put32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)v; p[1] = (UCHAR)(v >> 8); p[2] = (UCHAR)(v >> 16); p[3] = (UCHAR)(v >> 24);
    p[4] = (UCHAR)(v >> 24); p[5] = (UCHAR)(v >> 16); p[6] = (UCHAR)(v >> 8); p[7] = (UCHAR)v;
}

static ULONG PutDirRecord(UCHAR *p, ULONG Extent, ULONG Size, UCHAR Flags, const char *Id, UCHAR IdLength)
{
    ULONG Length = 33 + IdLength + ((IdLength & 1) ? 0 : 1);

    memset(p, 0, Length);
    p[0] = (UCHAR)Length;
    Put32(p + 2, Extent);
    Put32(p + 10, Size);
    p[18] = 126; p[19] = 11; p[20] = 29; p[21] = 12;
    p[25] = Flags;
    Put16(p + 28, 1);
    p[32] = IdLength;
    memcpy(p + 33, Id, IdLength);
    return Length;
}

void BuildIso(UCHAR *Image, ULONG Sectors)
{
    UCHAR *Pvd = Image + 16 * ISO_SECTOR;
    UCHAR *Root;
    UCHAR *Table;
    ULONG Offset;

    memset(Image, 0, Sectors * ISO_SECTOR);

    Pvd[0] = 1;
    memcpy(Pvd + 1, "CD001", 5);
    Pvd[6] = 1;
    memset(Pvd + 8, ' ', 64);
    memcpy(Pvd + 40, "LNTISO", 6);
    Put32(Pvd + 80, Sectors);
    Put16(Pvd + 120, 1);
    Put16(Pvd + 124, 1);
    Put16(Pvd + 128, ISO_SECTOR);
    Put32(Pvd + 132, 10);
    Pvd[140] = 18;
    Pvd[148 + 3] = 19;
    PutDirRecord(Pvd + 156, ISO_ROOT_SECTOR, ISO_SECTOR, 2, "\0", 1);
    memset(Pvd + 190, ' ', 623);
    memcpy(Pvd + 813, "2026112912000000", 16);
    memcpy(Pvd + 830, "2026112912000000", 16);
    memcpy(Pvd + 847, "0000000000000000", 16);
    memcpy(Pvd + 864, "0000000000000000", 16);
    Pvd[881] = 1;

    if (Sectors <= 17)
        return;

    Pvd = Image + 17 * ISO_SECTOR;
    Pvd[0] = 255;
    memcpy(Pvd + 1, "CD001", 5);
    Pvd[6] = 1;

    Table = Image + 18 * ISO_SECTOR;
    Table[0] = 1;
    Table[2] = ISO_ROOT_SECTOR;
    Table[6] = 1;

    Table = Image + 19 * ISO_SECTOR;
    Table[0] = 1;
    Table[5] = ISO_ROOT_SECTOR;
    Table[7] = 1;

    Root = Image + ISO_ROOT_SECTOR * ISO_SECTOR;
    Offset = PutDirRecord(Root, ISO_ROOT_SECTOR, ISO_SECTOR, 2, "\0", 1);
    Offset += PutDirRecord(Root + Offset, ISO_ROOT_SECTOR, ISO_SECTOR, 2, "\1", 1);
    PutDirRecord(Root + Offset, ISO_FILE_SECTOR, sizeof(IsoFileText) - 1, 0, "HELLO.TXT;1", 11);

    memcpy(Image + ISO_FILE_SECTOR * ISO_SECTOR, IsoFileText, sizeof(IsoFileText) - 1);
}

BOOL WriteImage(PCWSTR Path, const UCHAR *Data, ULONG Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Ret;
}

DWORD OpenIsoEx(PCWSTR Path, VIRTUAL_DISK_ACCESS_MASK Mask, POPEN_VIRTUAL_DISK_PARAMETERS Parameters, PHANDLE Handle)
{
    VIRTUAL_STORAGE_TYPE Type;

    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    *Handle = NULL;
    return pOpenVirtualDisk(&Type, Path, Mask, OPEN_VIRTUAL_DISK_FLAG_NONE, Parameters, Handle);
}

DWORD OpenIso(PCWSTR Path, VIRTUAL_DISK_ACCESS_MASK Mask, PHANDLE Handle)
{
    return OpenIsoEx(Path, Mask, NULL, Handle);
}

BOOL DeviceExists(PCWSTR Device)
{
    HANDLE Handle;

    Handle = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(Handle);
    return TRUE;
}

BOOL WaitDevice(PCWSTR Device, BOOL Present)
{
    ULONG Waited;

    for (Waited = 0; Waited < 10000; Waited += 50)
    {
        if (DeviceExists(Device) == Present)
            return TRUE;
        Sleep(50);
    }
    return DeviceExists(Device) == Present;
}

BOOL GetDeviceNumber(PCWSTR Device, STORAGE_DEVICE_NUMBER *Number)
{
    HANDLE Handle;
    DWORD Returned;
    BOOL Ret;

    Handle = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, Number, sizeof(*Number), &Returned, NULL);
    CloseHandle(Handle);
    return Ret;
}

WCHAR FindDriveLetter(ULONG DeviceNumber)
{
    WCHAR Root[] = L"A:\\";
    WCHAR Device[] = L"\\\\.\\A:";
    STORAGE_DEVICE_NUMBER Number;
    ULONG Waited;
    WCHAR Letter;

    for (Waited = 0; Waited <= 10000; Waited += 50)
    {
        for (Letter = L'C'; Letter <= L'Z'; Letter++)
        {
            Root[0] = Letter;
            if (GetDriveTypeW(Root) != DRIVE_CDROM)
                continue;
            Device[4] = Letter;
            if (GetDeviceNumber(Device, &Number) &&
                Number.DeviceType == FILE_DEVICE_CD_ROM &&
                Number.DeviceNumber == DeviceNumber)
            {
                return Letter;
            }
        }
        Sleep(50);
    }
    return 0;
}

static DEVINST FindDevInst(ULONG DeviceNumber)
{
    union
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        UCHAR Buffer[1024];
    } u;
    SP_DEVICE_INTERFACE_DATA Interface;
    SP_DEVINFO_DATA DevInfo;
    STORAGE_DEVICE_NUMBER Number;
    HDEVINFO Set;
    DEVINST Found = 0;
    DWORD Index;

    Set = pSetupDiGetClassDevsW(&CdRomInterface, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return 0;
    for (Index = 0; !Found; Index++)
    {
        Interface.cbSize = sizeof(Interface);
        if (!pSetupDiEnumDeviceInterfaces(Set, NULL, &CdRomInterface, Index, &Interface))
            break;
        u.Detail.cbSize = sizeof(u.Detail);
        DevInfo.cbSize = sizeof(DevInfo);
        if (!pSetupDiGetDeviceInterfaceDetailW(Set, &Interface, &u.Detail, sizeof(u), NULL, &DevInfo))
            continue;
        if (GetDeviceNumber(u.Detail.DevicePath, &Number) && Number.DeviceNumber == DeviceNumber)
            Found = DevInfo.DevInst;
    }
    pSetupDiDestroyDeviceInfoList(Set);
    return Found;
}

static void TestAllAttached(ULONG Expected)
{
    WCHAR Paths[4096];
    ULONG Size, Count, Characters;
    DWORD Error;
    PWSTR p;

    Size = sizeof(Paths);
    memset(Paths, 0xcc, sizeof(Paths));
    Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, Paths);
    ok(Error == ERROR_SUCCESS, "all attached: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Count = 0;
    Characters = 0;
    for (p = Paths; p < Paths + RTL_NUMBER_OF(Paths) && *p; p += wcslen(p) + 1)
    {
        if (!_wcsicmp(p, IsoPath))
            Count++;
        Characters += (ULONG)wcslen(p) + 1;
    }
    ok(Count == Expected, "all attached: %lu images, expected %lu\n", Count, Expected);
    ok(Size == (5 + Characters) * sizeof(WCHAR), "all attached: size %lu for %lu characters\n", Size, Characters);
    ok(Paths[Characters] == 0, "all attached: list not terminated\n");
    if (!Characters)
        ok(Paths[1] == 0xcccc, "all attached, none: second character 0x%x\n", Paths[1]);
}

static void CheckDependency(PCSTR What, HANDLE Object, GET_STORAGE_DEPENDENCY_FLAG Flags, PCWSTR Device, ULONG TypeFlags)
{
    union
    {
        STORAGE_DEPENDENCY_INFO Info;
        UCHAR Buffer[4096];
    } u;
    STORAGE_DEPENDENCY_INFO_TYPE_2 *Entry;
    WCHAR Root[] = L"A:\\", Host[MAX_PATH];
    ULONG Used = 0, Strings;
    DWORD Error;

    memset(&u, 0, sizeof(u));
    u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
    Error = pGetStorageDependencyInformation(Object, Flags, sizeof(u), &u.Info, &Used);
    ok(Error == ERROR_SUCCESS, "%s dependency: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;
    if (!Device)
    {
        ok(u.Info.NumberEntries == 0, "%s dependency: %lu entries\n", What, u.Info.NumberEntries);
        ok(Used == sizeof(STORAGE_DEPENDENCY_INFO), "%s dependency: used %lu\n", What, Used);
        return;
    }
    ok(u.Info.NumberEntries == 1, "%s dependency: %lu entries\n", What, u.Info.NumberEntries);
    if (u.Info.NumberEntries != 1)
        return;

    Root[0] = IsoPath[0];
    memset(Host, 0, sizeof(Host));
    GetVolumeNameForVolumeMountPointW(Root, Host, MAX_PATH);
    if (*Host)
        Host[wcslen(Host) - 1] = 0;

    Entry = &u.Info.Version2Entries[0];
    ok(Entry->DependencyTypeFlags == TypeFlags, "%s flags 0x%x\n", What, Entry->DependencyTypeFlags);
    ok(Entry->ProviderSpecificFlags == 0, "%s provider flags 0x%lx\n", What, Entry->ProviderSpecificFlags);
    ok(Entry->VirtualStorageType.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO, "%s type %lu\n", What, Entry->VirtualStorageType.DeviceId);
    ok(IsEqualGUID(&Entry->VirtualStorageType.VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT), "%s vendor mismatch\n", What);
    ok(Entry->AncestorLevel == 0, "%s ancestor %lu\n", What, Entry->AncestorLevel);
    ok(Entry->DependencyDeviceName && !wcscmp(Entry->DependencyDeviceName, Device), "%s device '%ls'\n", What,
       Entry->DependencyDeviceName ? Entry->DependencyDeviceName : L"(null)");
    ok(Entry->HostVolumeName && !_wcsicmp(Entry->HostVolumeName, Host), "%s host '%ls', expected '%ls'\n", What,
       Entry->HostVolumeName ? Entry->HostVolumeName : L"(null)", Host);
    ok(Entry->DependentVolumeName == NULL, "%s dependent '%ls'\n", What, Entry->DependentVolumeName);
    ok(Entry->DependentVolumeRelativePath && !_wcsicmp(Entry->DependentVolumeRelativePath, IsoPath + 2), "%s relative '%ls'\n", What,
       Entry->DependentVolumeRelativePath ? Entry->DependentVolumeRelativePath : L"(null)");
    Strings = (ULONG)(wcslen(Device) + 1 + wcslen(Host) + 1 + wcslen(IsoPath + 2) + 1) * sizeof(WCHAR);
    ok(Used == sizeof(STORAGE_DEPENDENCY_INFO) + Strings, "%s used %lu\n", What, Used);
}

static void TestOpenErrors(void)
{
    VIRTUAL_STORAGE_TYPE Type;
    OPEN_VIRTUAL_DISK_PARAMETERS Parameters;
    GET_VIRTUAL_DISK_INFO Info;
    HANDLE Handle;
    ULONG Size;
    DWORD Error;

    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;

    Error = pOpenVirtualDisk(NULL, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "NULL type: got %lu\n", Error);

    Error = pOpenVirtualDisk(&Type, NULL, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "NULL path: got %lu\n", Error);

    Error = pOpenVirtualDisk(&Type, IsoPath, (VIRTUAL_DISK_ACCESS_MASK)0x1, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "access 0x1: got %lu\n", Error);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_READ, (OPEN_VIRTUAL_DISK_FLAG)0x80000000, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "flags 0x80000000: got %lu\n", Error);

    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_UNSPECIFIED;
    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "parameters version 0: got %lu\n", Error);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NO_PARENTS, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "NO_PARENTS on ISO: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.ReadOnly = TRUE;
    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "version 2 with an access mask: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "version 1 without access: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    ok(Error == ERROR_SUCCESS, "version 2: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Parameters.Version2.ReadOnly = FALSE;
    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "version 2 read-write: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_ALL, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "access all: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_ATTACH_RW, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "access ATTACH_RW: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_CREATE, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "access CREATE: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN;
    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "unknown type: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        memset(&Info, 0, sizeof(Info));
        Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE;
        Size = sizeof(Info);
        Error = pGetVirtualDiskInformation(Handle, &Size, &Info, NULL);
        ok(Error == ERROR_SUCCESS, "unknown type, storage type: got %lu\n", Error);
        ok(Info.VirtualStorageType.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO, "unknown type resolved to %lu\n", Info.VirtualStorageType.DeviceId);
        ok(IsEqualGUID(&Info.VirtualStorageType.VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT), "unknown type vendor mismatch\n");
        CloseHandle(Handle);
    }

    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    Type.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Error = pOpenVirtualDisk(&Type, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "ISO opened as VHD: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(MissingPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_NOT_FOUND, "missing file: got %lu\n", Error);

    Error = OpenIso(OddPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "size not a sector multiple: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(NoIdPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "no volume identifier: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(ShortPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "16 sectors: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(MinPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "17 sectors: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
}

static void TestInformation(HANDLE Handle)
{
    union
    {
        GET_VIRTUAL_DISK_INFO Info;
        UCHAR Buffer[512];
    } u;
    ULONG Size, Used;
    DWORD Error;

    memset(&u, 0xcc, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE;
    Size = sizeof(u);
    Used = 0xdeadbeef;
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, &Used);
    ok(Error == ERROR_SUCCESS, "storage type: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(u.Info.VirtualStorageType.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO, "DeviceId %lu\n", u.Info.VirtualStorageType.DeviceId);
        ok(IsEqualGUID(&u.Info.VirtualStorageType.VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT), "VendorId mismatch\n");
        ok(Used == 32, "storage type used %lu\n", Used);
        ok(Size == sizeof(u), "storage type size %lu\n", Size);
    }

    memset(&u, 0xcc, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = sizeof(u);
    Used = 0xdeadbeef;
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, &Used);
    ok(Error == ERROR_SUCCESS, "size: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(u.Info.Size.VirtualSize == ISO_SECTORS * ISO_SECTOR, "VirtualSize %I64u\n", u.Info.Size.VirtualSize);
        ok(u.Info.Size.PhysicalSize == ISO_SECTORS * ISO_SECTOR, "PhysicalSize %I64u\n", u.Info.Size.PhysicalSize);
        ok(u.Info.Size.BlockSize == 0, "BlockSize %lu\n", u.Info.Size.BlockSize);
        ok(u.Info.Size.SectorSize == ISO_SECTOR, "SectorSize %lu\n", u.Info.Size.SectorSize);
        ok(Used == 32, "size used %lu\n", Used);
    }

    memset(&u, 0xcc, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = 8;
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "size, 8-byte buffer: got %lu\n", Error);
    ok(Size == 8, "size, 8-byte buffer: size %lu\n", Size);

    memset(&u, 0xcc, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = 16;
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "size, 16-byte buffer: got %lu\n", Error);
    ok(Size == 16, "size, 16-byte buffer: size %lu\n", Size);

    memset(&u, 0xcc, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_IDENTIFIER;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "identifier: got %lu\n", Error);

    memset(&u, 0xcc, sizeof(u));
    u.Info.Version = GET_VIRTUAL_DISK_INFO_UNSPECIFIED;
    Size = sizeof(u);
    Error = pGetVirtualDiskInformation(Handle, &Size, &u.Info, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "version 0: got %lu\n", Error);
}

static void TestDevice(PCWSTR Device, ULONG DeviceNumber)
{
    union
    {
        STORAGE_DEVICE_DESCRIPTOR Device;
        STORAGE_ADAPTER_DESCRIPTOR Adapter;
        UCHAR Buffer[1024];
    } u;
    STORAGE_PROPERTY_QUERY Query;
    STORAGE_DEVICE_NUMBER Number;
    GET_LENGTH_INFORMATION Length;
    DISK_GEOMETRY Geometry;
    CDROM_TOC Toc;
    LARGE_INTEGER Offset;
    UCHAR *Sector;
    HANDLE Handle;
    DWORD Returned, Error;
    BOOL Ret;

    Handle = CreateFileW(Device, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Device, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;

    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Returned, NULL);
    ok(Ret, "device number: error %lu\n", GetLastError());
    if (Ret)
    {
        ok(Number.DeviceType == FILE_DEVICE_CD_ROM, "DeviceType %lu\n", Number.DeviceType);
        ok(Number.DeviceNumber == DeviceNumber, "DeviceNumber %lu, expected %lu\n", Number.DeviceNumber, DeviceNumber);
        ok(Number.PartitionNumber == (ULONG)-1, "PartitionNumber %lu\n", Number.PartitionNumber);
    }

    memset(&Query, 0, sizeof(Query));
    Query.PropertyId = StorageDeviceProperty;
    Query.QueryType = PropertyStandardQuery;
    memset(&u, 0, sizeof(u));
    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &u, sizeof(u), &Returned, NULL);
    ok(Ret, "device property: error %lu\n", GetLastError());
    if (Ret)
    {
        ok(u.Device.DeviceType == 0x05, "device type %u\n", u.Device.DeviceType);
        ok(u.Device.RemovableMedia == TRUE, "RemovableMedia %u\n", u.Device.RemovableMedia);
        ok(u.Device.BusType == BusTypeFileBackedVirtual, "BusType %u\n", u.Device.BusType);
        ok(u.Device.VendorIdOffset != 0 && !strcmp((char *)u.Buffer + u.Device.VendorIdOffset, "Msft    "),
           "vendor '%s'\n", u.Device.VendorIdOffset ? (char *)u.Buffer + u.Device.VendorIdOffset : "");
        ok(u.Device.ProductIdOffset != 0 && !strcmp((char *)u.Buffer + u.Device.ProductIdOffset, "Virtual DVD-ROM "),
           "product '%s'\n", u.Device.ProductIdOffset ? (char *)u.Buffer + u.Device.ProductIdOffset : "");
        ok(u.Device.ProductRevisionOffset != 0 && !strcmp((char *)u.Buffer + u.Device.ProductRevisionOffset, "1.0 "),
           "revision '%s'\n", u.Device.ProductRevisionOffset ? (char *)u.Buffer + u.Device.ProductRevisionOffset : "");
    }

    memset(&Query, 0, sizeof(Query));
    Query.PropertyId = StorageAdapterProperty;
    Query.QueryType = PropertyStandardQuery;
    memset(&u, 0, sizeof(u));
    Ret = DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &u, sizeof(u), &Returned, NULL);
    ok(Ret, "adapter property: error %lu\n", GetLastError());
    if (Ret)
        ok(u.Adapter.BusType == BusTypeFileBackedVirtual, "adapter BusType %u\n", u.Adapter.BusType);

    Ret = DeviceIoControl(Handle, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &Length, sizeof(Length), &Returned, NULL);
    ok(Ret, "length: error %lu\n", GetLastError());
    if (Ret)
        ok(Length.Length.QuadPart == ISO_SECTORS * ISO_SECTOR, "length %I64d\n", Length.Length.QuadPart);

    Ret = DeviceIoControl(Handle, IOCTL_CDROM_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL);
    ok(Ret, "geometry: error %lu\n", GetLastError());
    if (Ret)
    {
        ok(Geometry.BytesPerSector == ISO_SECTOR, "BytesPerSector %lu\n", Geometry.BytesPerSector);
        ok(Geometry.MediaType == RemovableMedia, "MediaType %u\n", Geometry.MediaType);
    }

    memset(&Toc, 0, sizeof(Toc));
    Ret = DeviceIoControl(Handle, IOCTL_CDROM_READ_TOC, NULL, 0, &Toc, sizeof(Toc), &Returned, NULL);
    ok(Ret, "TOC: error %lu\n", GetLastError());
    if (Ret)
    {
        ok(Toc.FirstTrack == 1 && Toc.LastTrack == 1, "tracks %u-%u\n", Toc.FirstTrack, Toc.LastTrack);
        ok(Toc.TrackData[0].Control == 4, "track 1 control %u\n", Toc.TrackData[0].Control);
        ok(Toc.TrackData[1].TrackNumber == 0xAA, "lead-out track %u\n", Toc.TrackData[1].TrackNumber);
    }

    Sector = HeapAlloc(GetProcessHeap(), 0, ISO_SECTOR);
    Offset.QuadPart = 16 * ISO_SECTOR;
    SetFilePointerEx(Handle, Offset, NULL, FILE_BEGIN);
    Ret = ReadFile(Handle, Sector, ISO_SECTOR, &Returned, NULL);
    ok(Ret && Returned == ISO_SECTOR, "read sector 16: ret %d, %lu bytes, error %lu\n", Ret, Returned, GetLastError());
    if (Ret)
        ok(!memcmp(Sector + 1, "CD001", 5), "sector 16 has no CD001\n");

    Offset.QuadPart = ISO_SECTORS * ISO_SECTOR;
    SetFilePointerEx(Handle, Offset, NULL, FILE_BEGIN);
    Ret = ReadFile(Handle, Sector, ISO_SECTOR, &Returned, NULL);
    ok(!Ret || Returned == 0, "read past the end: ret %d, %lu bytes\n", Ret, Returned);
    HeapFree(GetProcessHeap(), 0, Sector);
    CloseHandle(Handle);

    Handle = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "open %ls for write: error %lu\n", Device, GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        UCHAR Data[ISO_SECTOR] = { 0 };

        SetLastError(0xdeadbeef);
        Ret = WriteFile(Handle, Data, sizeof(Data), &Returned, NULL);
        Error = GetLastError();
        ok(!Ret, "write succeeded\n");
        ok(Error == ERROR_INVALID_FUNCTION, "write: error %lu\n", Error);
        CloseHandle(Handle);
    }
}

static void TestVolume(WCHAR Letter)
{
    WCHAR Root[] = L"A:\\";
    WCHAR FilePath[] = L"A:\\HELLO.TXT";
    WCHAR Label[MAX_PATH], FileSystem[MAX_PATH];
    char Text[64];
    HANDLE File;
    DWORD Read, Error;
    BOOL Ret;

    Root[0] = Letter;
    FilePath[0] = Letter;

    Ret = GetVolumeInformationW(Root, Label, MAX_PATH, NULL, NULL, NULL, FileSystem, MAX_PATH);
    ok(Ret, "volume information: error %lu\n", GetLastError());
    if (Ret)
    {
        ok(!wcscmp(Label, L"LNTISO"), "label '%ls'\n", Label);
        ok(!wcscmp(FileSystem, L"CDFS"), "file system '%ls'\n", FileSystem);
    }

    File = CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", FilePath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        memset(Text, 0, sizeof(Text));
        Ret = ReadFile(File, Text, sizeof(Text), &Read, NULL);
        ok(Ret && Read == sizeof(IsoFileText) - 1, "read: ret %d, %lu bytes\n", Ret, Read);
        ok(!strcmp(Text, IsoFileText), "content '%s'\n", Text);
        CloseHandle(File);
    }

    File = CreateFileW(FilePath, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Error = GetLastError();
    ok(File == INVALID_HANDLE_VALUE, "file opened for write\n");
    ok(Error == ERROR_ACCESS_DENIED, "open for write: error %lu\n", Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static void TestDependencies(PCWSTR Device, WCHAR Letter)
{
    union
    {
        STORAGE_DEPENDENCY_INFO Info;
        UCHAR Buffer[1024];
    } u;
    WCHAR Volume[] = L"\\\\.\\A:";
    HANDLE File;
    ULONG Used;
    DWORD Error;

    File = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Device, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        memset(&u, 0, sizeof(u));
        u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
        Used = 0xdeadbeef;
        Error = pGetStorageDependencyInformation(File, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE, sizeof(u), &u.Info, &Used);
        ok(Error == ERROR_INVALID_PARAMETER, "device dependency: got %lu\n", Error);

        CheckDependency("device", File, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES, Device, 0x46);

        memset(&u, 0, sizeof(u));
        u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_1;
        Used = 0;
        Error = pGetStorageDependencyInformation(File, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES,
                                                 sizeof(u), &u.Info, &Used);
        ok(Error == ERROR_SUCCESS, "version 1 dependency: got %lu\n", Error);
        ok(Used == sizeof(STORAGE_DEPENDENCY_INFO) + sizeof(STORAGE_DEPENDENCY_INFO_TYPE_1), "version 1 dependency: used %lu\n", Used);
        ok(u.Info.NumberEntries == 1, "version 1 dependency: %lu entries\n", u.Info.NumberEntries);
        if (Error == ERROR_SUCCESS && u.Info.NumberEntries == 1)
        {
            ok(u.Info.Version1Entries[0].DependencyTypeFlags == 0x46, "version 1 flags 0x%x\n", u.Info.Version1Entries[0].DependencyTypeFlags);
            ok(u.Info.Version1Entries[0].ProviderSpecificFlags == 0, "version 1 provider flags 0x%lx\n", u.Info.Version1Entries[0].ProviderSpecificFlags);
            ok(u.Info.Version1Entries[0].VirtualStorageType.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO, "version 1 type %lu\n",
               u.Info.Version1Entries[0].VirtualStorageType.DeviceId);
        }

        memset(&u, 0, sizeof(u));
        u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
        Used = 0xdeadbeef;
        Error = pGetStorageDependencyInformation(File, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES,
                                                 8, &u.Info, &Used);
        ok(Error == ERROR_INVALID_PARAMETER, "dependency, 8-byte buffer: got %lu\n", Error);
        ok(Used == 0xdeadbeef, "dependency, 8-byte buffer: used %lu\n", Used);
        CloseHandle(File);
    }

    if (Letter)
    {
        Volume[4] = Letter;
        File = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Volume, GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            CheckDependency("volume", File, GET_STORAGE_DEPENDENCY_FLAG_NONE, NULL, 0);
            CheckDependency("volume host", File, GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES, Device, 0x46);
            CloseHandle(File);
        }
    }

    Volume[4] = IsoPath[0];
    File = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Volume, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        CheckDependency("image volume", File, GET_STORAGE_DEPENDENCY_FLAG_NONE, NULL, 0);
        CloseHandle(File);
    }
}

static void TestAttach(void)
{
    WCHAR Path[MAX_PATH], Path2[MAX_PATH], Root[] = L"A:\\";
    ATTACH_VIRTUAL_DISK_PARAMETERS Parameters;
    HANDLE Handle, Handle2, File;
    ULONG Size, DeviceNumber;
    WCHAR Letter;
    DWORD Error;

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "open: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "handle %p\n", Handle);

    TestInformation(Handle);

    Size = sizeof(Path);
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_DEV_NOT_EXIST, "path before attach: got %lu\n", Error);

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_ACCESS_DENIED, "attach read-write: got %lu\n", Error);

    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = ATTACH_VIRTUAL_DISK_VERSION_UNSPECIFIED;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, &Parameters, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "attach parameters version 0: got %lu\n", Error);

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_NO_LOCAL_HOST, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach NO_LOCAL_HOST: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        ok(Error == ERROR_SUCCESS, "detach NO_LOCAL_HOST: got %lu\n", Error);
    }

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 2, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach provider flags 2: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        ok(Error == ERROR_SUCCESS, "detach provider flags 2: got %lu\n", Error);
    }

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SHARING_VIOLATION, "attach twice: got %lu\n", Error);

    Size = sizeof(Path);
    memset(Path, 0, sizeof(Path));
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_SUCCESS, "path: got %lu\n", Error);
    ok(!wcsncmp(Path, L"\\\\.\\CDROM", 9), "path '%ls'\n", Path);
    ok(Size == (wcslen(Path) + 1) * sizeof(WCHAR), "path size %lu\n", Size);
    trace("physical path %ls\n", Path);

    Size = 0;
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, NULL);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "path size query: got %lu\n", Error);
    ok(Size == (wcslen(Path) + 1) * sizeof(WCHAR), "path size query: needed %lu\n", Size);

    Size = (ULONG)(wcslen(Path) * sizeof(WCHAR));
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path2);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "path one character short: got %lu\n", Error);
    DeviceNumber = wcstoul(Path + 9, NULL, 10);

    TestDevice(Path, DeviceNumber);

    TestAllAttached(1);
    Size = 0;
    Error = pGetAllAttachedVirtualDiskPhysicalPaths(&Size, NULL);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "all attached size query: got %lu\n", Error);
    ok(Size == 10, "all attached size query: size %lu\n", Size);

    Letter = FindDriveLetter(DeviceNumber);
    ok(Letter != 0, "no drive letter for %ls\n", Path);
    if (Letter)
    {
        trace("drive %lc:\n", Letter);
        TestVolume(Letter);
    }
    TestDependencies(Path, Letter);

    File = CreateFileW(IsoPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open the image for read: error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    File = CreateFileW(IsoPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    Error = GetLastError();
    ok(File == INVALID_HANDLE_VALUE, "image opened for write while attached\n");
    ok(Error == ERROR_SHARING_VIOLATION, "open the image for write: error %lu\n", Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    SetLastError(0xdeadbeef);
    Error = DeleteFileW(IsoPath) ? ERROR_SUCCESS : GetLastError();
    ok(Error == ERROR_SHARING_VIOLATION, "delete the image: error %lu\n", Error);

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_READ, &Handle2);
    ok(Error == ERROR_SUCCESS, "second open: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Path2);
        memset(Path2, 0, sizeof(Path2));
        Error = pGetVirtualDiskPhysicalPath(Handle2, &Size, Path2);
        ok(Error == ERROR_SUCCESS, "second handle path: got %lu\n", Error);
        ok(!wcscmp(Path2, Path), "second handle path '%ls', attached as '%ls'\n", Path2, Path);

        Error = pDetachVirtualDisk(Handle2, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        ok(Error == ERROR_NOT_READY, "second handle detach: got %lu\n", Error);

        Error = pAttachVirtualDisk(Handle2, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
        ok(Error == ERROR_SUCCESS, "attach from the second handle: got %lu\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            Size = sizeof(Path2);
            memset(Path2, 0, sizeof(Path2));
            Error = pGetVirtualDiskPhysicalPath(Handle2, &Size, Path2);
            ok(Error == ERROR_SUCCESS, "second attachment path: got %lu\n", Error);
            ok(wcscmp(Path2, Path) != 0, "second attachment has the first one's path %ls\n", Path2);
            TestAllAttached(2);
            CloseHandle(Handle2);
            ok(WaitDevice(Path2, FALSE), "%ls is still present after its handle closed\n", Path2);
        }
        else
        {
            CloseHandle(Handle2);
        }
    }
    ok(DeviceExists(Path), "closing the second handle detached the first image\n");

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_GET_INFO, &Handle2);
    ok(Error == ERROR_SUCCESS, "information open: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Path2);
        Error = pGetVirtualDiskPhysicalPath(Handle2, &Size, Path2);
        ok(Error == ERROR_SUCCESS, "information handle path: got %lu\n", Error);
        CloseHandle(Handle2);
    }

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_ATTACH_RO, &Handle2);
    ok(Error == ERROR_SUCCESS, "attach-only open: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Path2);
        Error = pGetVirtualDiskPhysicalPath(Handle2, &Size, Path2);
        ok(Error == ERROR_ACCESS_DENIED, "attach-only handle path: got %lu\n", Error);
        CloseHandle(Handle2);
    }

    CloseHandle(Handle);
    ok(WaitDevice(Path, FALSE), "%ls is still present after the handle closed\n", Path);
    if (Letter)
    {
        Root[0] = Letter;
        ok(GetDriveTypeW(Root) == DRIVE_NO_ROOT_DIR, "drive %lc: type %u after detach\n", Letter, GetDriveTypeW(Root));
    }
    TestAllAttached(0);

    File = CreateFileW(IsoPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open the image for write after detach: error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static void ProbeNewHandle(PCSTR What, VIRTUAL_DISK_ACCESS_MASK Mask, POPEN_VIRTUAL_DISK_PARAMETERS Parameters,
                           PCWSTR Attached, DWORD ExpectPath, DWORD ExpectDetach)
{
    WCHAR Path[MAX_PATH];
    HANDLE Handle;
    ULONG Size;
    DWORD Error;

    Error = OpenIsoEx(IsoPath, Mask, Parameters, &Handle);
    ok(Error == ERROR_SUCCESS, "%s open: got %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;

    Size = sizeof(Path);
    memset(Path, 0, sizeof(Path));
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ExpectPath, "%s path: got %lu\n", What, Error);
    if (Error == ERROR_SUCCESS)
        ok(!wcscmp(Path, Attached), "%s path '%ls', attached as '%ls'\n", What, Path, Attached);

    Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ExpectDetach, "%s detach: got %lu\n", What, Error);
    CloseHandle(Handle);
}

static WCHAR KeptPath[MAX_PATH];

static BOOL AttachPermanent(PWSTR Path)
{
    HANDLE Handle;
    ULONG Size;
    DWORD Error, Detach;

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME, 0, NULL, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Size = MAX_PATH * sizeof(WCHAR);
        memset(Path, 0, Size);
        Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
        if (Error != ERROR_SUCCESS)
        {
            Detach = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
            ok(Detach == ERROR_SUCCESS, "%ls stays attached, detach error %lu\n", IsoPath, Detach);
        }
    }
    CloseHandle(Handle);
    return Error == ERROR_SUCCESS;
}

static void TestPermanent(void)
{
    OPEN_VIRTUAL_DISK_PARAMETERS Parameters;
    WCHAR Path[MAX_PATH], Id[MAX_DEVICE_ID_LEN];
    PNP_VETO_TYPE VetoType;
    WCHAR VetoName[MAX_PATH];
    DEVINST DevInst, Parent;
    HANDLE Handle, Device;
    ULONG Size, Capabilities;
    DWORD Error;
    CONFIGRET Cr;

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "open: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_NOT_READY, "detach before attach: got %lu\n", Error);

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach permanent: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }

    Size = sizeof(Path);
    memset(Path, 0, sizeof(Path));
    Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_SUCCESS, "path: got %lu\n", Error);
    CloseHandle(Handle);

    Sleep(500);
    ok(DeviceExists(Path), "permanent image detached when its handle closed\n");
    TestAllAttached(1);

    Device = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Path, GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
    {
        CheckDependency("permanent device", Device, GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE | GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES, Path, 0x446);
        CloseHandle(Device);
    }

    ProbeNewHandle("information", VIRTUAL_DISK_ACCESS_GET_INFO, NULL, Path, ERROR_SUCCESS, ERROR_ACCESS_DENIED);
    ok(DeviceExists(Path), "an information handle detached the permanent image %ls\n", Path);

    DevInst = FindDevInst(wcstoul(Path + 9, NULL, 10));
    ok(DevInst != 0, "no device node for %ls\n", Path);
    if (!DevInst)
        return;

    Cr = pCM_Get_Device_IDW(DevInst, Id, RTL_NUMBER_OF(Id), 0);
    ok(Cr == CR_SUCCESS, "device ID: %lu\n", Cr);
    ok(!_wcsnicmp(Id, L"SCSI\\CdRom&Ven_Msft&Prod_Virtual_DVD-ROM\\", 41), "device ID '%ls'\n", Id);
    Size = sizeof(Capabilities);
    Capabilities = 0;
    Cr = pCM_Get_DevNode_Registry_PropertyW(DevInst, CM_DRP_CAPABILITIES, NULL, &Capabilities, &Size, 0);
    ok(Cr == CR_SUCCESS, "capabilities: %lu\n", Cr);
    ok(Capabilities == (CM_DEVCAP_EJECTSUPPORTED | CM_DEVCAP_SILENTINSTALL | CM_DEVCAP_RAWDEVICEOK), "capabilities 0x%lx\n", Capabilities);

    Cr = pCM_Get_Parent(&Parent, DevInst, 0);
    ok(Cr == CR_SUCCESS, "parent: %lu\n", Cr);
    Id[0] = 0;
    if (Cr == CR_SUCCESS)
        pCM_Get_Device_IDW(Parent, Id, RTL_NUMBER_OF(Id), 0);
    ok(!_wcsnicmp(Id, L"{8e7bd593-6e6c-4c52-86a6-77175494dd8e}\\MsVhdHba\\", 48), "controller ID '%ls'\n", Id);
    Cr = pCM_Get_Parent(&Parent, Parent, 0);
    Id[0] = 0;
    if (Cr == CR_SUCCESS)
        pCM_Get_Device_IDW(Parent, Id, RTL_NUMBER_OF(Id), 0);
    ok(!_wcsnicmp(Id, L"ROOT\\vdrvroot\\", 14), "enumerator ID '%ls'\n", Id);

    Cr = pCM_Get_Device_IDW(DevInst, Id, RTL_NUMBER_OF(Id), 0);
    ok(Cr == CR_SUCCESS, "device ID: %lu\n", Cr);
    VetoType = PNP_VetoTypeUnknown;
    memset(VetoName, 0, sizeof(VetoName));
    Cr = pCM_Request_Device_EjectW(DevInst, &VetoType, VetoName, RTL_NUMBER_OF(VetoName), 0);
    ok(Cr == CR_REMOVE_VETOED, "eject the device: %lu\n", Cr);
    ok(VetoType == PNP_VetoIllegalDeviceRequest, "eject the device: veto %d\n", VetoType);
    ok(!_wcsnicmp(VetoName, Id, wcslen(Id)), "eject the device: veto name '%ls'\n", VetoName);
    Sleep(500);
    ok(DeviceExists(Path), "%ls is gone after a vetoed eject\n", Path);
    TestAllAttached(1);

    ProbeNewHandle("detach-only", VIRTUAL_DISK_ACCESS_DETACH, NULL, Path, ERROR_ACCESS_DENIED, ERROR_SUCCESS);
    ok(WaitDevice(Path, FALSE), "%ls is still present after a detach-only handle detached it\n", Path);
    TestAllAttached(0);

    ok(AttachPermanent(Path), "attach permanent again\n");
    ProbeNewHandle("read", VIRTUAL_DISK_ACCESS_READ, NULL, Path, ERROR_SUCCESS, ERROR_SUCCESS);
    ok(WaitDevice(Path, FALSE), "%ls is still present after a read handle detached it\n", Path);

    ok(AttachPermanent(Path), "attach permanent for version 2\n");
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.ReadOnly = TRUE;
    ProbeNewHandle("version 2", VIRTUAL_DISK_ACCESS_NONE, &Parameters, Path, ERROR_SUCCESS, ERROR_SUCCESS);
    ok(WaitDevice(Path, FALSE), "%ls is still present after a version 2 handle detached it\n", Path);

    ok(AttachPermanent(KeptPath), "attach permanent to keep\n");
    TestAllAttached(1);
}

static void TestEject(void)
{
    WCHAR Path[MAX_PATH];
    HANDLE Handle, Device;
    ULONG Size;
    DWORD Error, Returned;
    BOOL Ret;

    Error = OpenIso(IsoPath, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "open for eject: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach for eject: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }

    Size = sizeof(Path);
    memset(Path, 0, sizeof(Path));
    pGetVirtualDiskPhysicalPath(Handle, &Size, Path);
    Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Path, GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
    {
        Ret = DeviceIoControl(Device, IOCTL_STORAGE_CHECK_VERIFY, NULL, 0, NULL, 0, &Returned, NULL);
        ok(Ret, "check verify before eject: error %lu\n", GetLastError());
        Ret = DeviceIoControl(Device, IOCTL_STORAGE_EJECT_MEDIA, NULL, 0, NULL, 0, &Returned, NULL);
        ok(Ret, "eject: error %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        Ret = DeviceIoControl(Device, IOCTL_STORAGE_CHECK_VERIFY, NULL, 0, NULL, 0, &Returned, NULL);
        Error = GetLastError();
        ok(!Ret && Error == ERROR_NOT_READY, "check verify after eject: ret %d, error %lu\n", Ret, Error);
        Ret = DeviceIoControl(Device, IOCTL_STORAGE_LOAD_MEDIA, NULL, 0, NULL, 0, &Returned, NULL);
        ok(Ret, "load: error %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        Ret = DeviceIoControl(Device, IOCTL_STORAGE_CHECK_VERIFY, NULL, 0, NULL, 0, &Returned, NULL);
        Error = GetLastError();
        ok(!Ret && Error == ERROR_NOT_READY, "check verify after load: ret %d, error %lu\n", Ret, Error);
        CloseHandle(Device);
    }

    Device = CreateFileW(IsoPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    Error = GetLastError();
    ok(Device == INVALID_HANDLE_VALUE, "image opened for write after eject\n");
    ok(Error == ERROR_SHARING_VIOLATION, "open the image for write after eject: error %lu\n", Error);
    if (Device != INVALID_HANDLE_VALUE)
        CloseHandle(Device);

    Sleep(500);
    ok(DeviceExists(Path), "%ls is gone after eject\n", Path);
    TestAllAttached(2);

    Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "detach after eject: got %lu\n", Error);
    if (KeptPath[0])
    {
        ok(WaitDevice(KeptPath, FALSE), "the older permanent attachment %ls is still present after detach\n", KeptPath);
        ok(DeviceExists(Path), "detach removed this handle's attachment %ls before the older one\n", Path);
        Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        ok(Error == ERROR_SUCCESS, "detach twice: got %lu\n", Error);
    }
    ok(WaitDevice(Path, FALSE), "%ls is still present after detach\n", Path);
    Error = pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_NOT_READY, "detach with nothing attached: got %lu\n", Error);
    Error = pDetachVirtualDisk(Handle, (DETACH_VIRTUAL_DISK_FLAG)1, 0);
    ok(Error == ERROR_INVALID_PARAMETER, "detach flags 1: got %lu\n", Error);
    CloseHandle(Handle);
    TestAllAttached(0);
}

START_TEST(IsoMount)
{
    WCHAR TempDir[MAX_PATH];
    HMODULE VirtDisk, SetupApi, CfgMgr;
    UCHAR *Image;
    DWORD Error;
    BOOL Kept;

    setvbuf(stdout, NULL, _IONBF, 0);
    VirtDisk = GetModuleHandleW(L"virtdisk.dll");
    if (!VirtDisk)
        VirtDisk = LoadLibraryW(L"virtdisk.dll");
    SetupApi = LoadLibraryW(L"setupapi.dll");
    CfgMgr = LoadLibraryW(L"cfgmgr32.dll");
    ok(VirtDisk && SetupApi && CfgMgr, "library load: error %lu\n", GetLastError());
    if (!VirtDisk || !SetupApi || !CfgMgr)
        return;
    pSetupDiGetClassDevsW = (void *)GetProcAddress(SetupApi, "SetupDiGetClassDevsW");
    pSetupDiEnumDeviceInterfaces = (void *)GetProcAddress(SetupApi, "SetupDiEnumDeviceInterfaces");
    pSetupDiGetDeviceInterfaceDetailW = (void *)GetProcAddress(SetupApi, "SetupDiGetDeviceInterfaceDetailW");
    pSetupDiDestroyDeviceInfoList = (void *)GetProcAddress(SetupApi, "SetupDiDestroyDeviceInfoList");
    pCM_Get_Device_IDW = (void *)GetProcAddress(CfgMgr, "CM_Get_Device_IDW");
    pCM_Get_Parent = (void *)GetProcAddress(CfgMgr, "CM_Get_Parent");
    pCM_Get_DevNode_Registry_PropertyW = (void *)GetProcAddress(CfgMgr, "CM_Get_DevNode_Registry_PropertyW");
    pCM_Request_Device_EjectW = (void *)GetProcAddress(CfgMgr, "CM_Request_Device_EjectW");
    ok(LoadVirtDisk(), "virtdisk.dll lacks an export\n");
    ok(pSetupDiGetClassDevsW && pSetupDiEnumDeviceInterfaces && pSetupDiGetDeviceInterfaceDetailW && pSetupDiDestroyDeviceInfoList &&
       pCM_Get_Device_IDW && pCM_Get_Parent && pCM_Get_DevNode_Registry_PropertyW && pCM_Request_Device_EjectW,
       "setupapi.dll or cfgmgr32.dll lacks an export\n");
    if (!pOpenVirtualDisk || !pAttachVirtualDisk || !pDetachVirtualDisk || !pGetVirtualDiskPhysicalPath || !pGetVirtualDiskInformation ||
        !pGetStorageDependencyInformation || !pGetAllAttachedVirtualDiskPhysicalPaths || !pSetupDiGetClassDevsW ||
        !pSetupDiEnumDeviceInterfaces || !pSetupDiGetDeviceInterfaceDetailW || !pSetupDiDestroyDeviceInfoList ||
        !pCM_Get_Device_IDW || !pCM_Get_Parent || !pCM_Get_DevNode_Registry_PropertyW || !pCM_Request_Device_EjectW)
        return;

    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);
    lstrcpyW(IsoPath, TempDir); lstrcatW(IsoPath, L"lntmount");
    _ultow(GetCurrentProcessId(), IsoPath + wcslen(IsoPath), 10);
    lstrcatW(IsoPath, L".iso");
    lstrcpyW(OddPath, TempDir); lstrcatW(OddPath, L"lntodd.iso");
    lstrcpyW(NoIdPath, TempDir); lstrcatW(NoIdPath, L"lntnoid.iso");
    lstrcpyW(ShortPath, TempDir); lstrcatW(ShortPath, L"lntshort.iso");
    lstrcpyW(MinPath, TempDir); lstrcatW(MinPath, L"lntmin.iso");
    lstrcpyW(MissingPath, TempDir); lstrcatW(MissingPath, L"lntmissing.iso");
    DeleteFileW(MissingPath);

    Image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (ISO_SECTORS + 1) * ISO_SECTOR);
    BuildIso(Image, ISO_SECTORS);
    ok(WriteImage(IsoPath, Image, ISO_SECTORS * ISO_SECTOR), "cannot write %ls\n", IsoPath);
    ok(WriteImage(OddPath, Image, ISO_SECTORS * ISO_SECTOR + 1), "cannot write %ls\n", OddPath);
    ok(WriteImage(ShortPath, Image, 16 * ISO_SECTOR), "cannot write %ls\n", ShortPath);
    BuildIso(Image, 17);
    ok(WriteImage(MinPath, Image, 17 * ISO_SECTOR), "cannot write %ls\n", MinPath);
    BuildIso(Image, ISO_SECTORS);
    memset(Image + 16 * ISO_SECTOR, 0, 2 * ISO_SECTOR);
    ok(WriteImage(NoIdPath, Image, ISO_SECTORS * ISO_SECTOR), "cannot write %ls\n", NoIdPath);
    HeapFree(GetProcessHeap(), 0, Image);

    TestOpenErrors();
    TestAllAttached(0);
    TestAttach();
    TestPermanent();
    TestEject();

    Kept = AttachPermanent(KeptPath);
    ok(Kept, "attach permanent before delete\n");
    if (Kept)
    {
        SetLastError(0xdeadbeef);
        Error = DeleteFileW(IsoPath) ? ERROR_SUCCESS : GetLastError();
        ok(Error == ERROR_SHARING_VIOLATION, "delete %ls with an unowned permanent attachment: error %lu\n", IsoPath, Error);
        ProbeNewHandle("kept", VIRTUAL_DISK_ACCESS_READ, NULL, KeptPath, ERROR_SUCCESS, ERROR_SUCCESS);
        ok(WaitDevice(KeptPath, FALSE), "%ls is still present at the end\n", KeptPath);
    }
    TestAllAttached(0);
    ok(DeleteFileW(IsoPath), "delete %ls: error %lu\n", IsoPath, GetLastError());
    DeleteFileW(OddPath);
    DeleteFileW(NoIdPath);
    DeleteFileW(ShortPath);
    DeleteFileW(MinPath);
    FreeLibrary(CfgMgr);
    FreeLibrary(SetupApi);
}
