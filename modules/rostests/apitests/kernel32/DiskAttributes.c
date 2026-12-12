/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the disk attribute requests and the disks and drives an OFFLINEALL start keeps offline
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>

#define BOTH_ATTRIBUTES (DISK_ATTRIBUTE_OFFLINE | DISK_ATTRIBUTE_READ_ONLY)
#define MAX_DISKS 64
#define MAX_DRIVES 16
#define DRIVE_READ_SIZE 2048

static
BOOL
StartedOfflineAll(VOID)
{
    WCHAR Options[1024];
    DWORD Size = sizeof(Options) - sizeof(WCHAR);
    PCWSTR Text;
    HKEY Key;
    LONG Error;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    ZeroMemory(Options, sizeof(Options));
    Error = RegQueryValueExW(Key, L"SystemStartOptions", NULL, NULL, (PBYTE)Options, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        return FALSE;

    for (Text = Options; *Text; Text++)
    {
        if ((Text == Options || Text[-1] == L' ') &&
            _wcsnicmp(Text, L"SANPOLICY=OFFLINEALL", 20) == 0 &&
            (Text[20] == UNICODE_NULL || Text[20] == L' '))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
DWORD
VolumeDisk(
    _In_ PCWSTR Volume)
{
    VOLUME_DISK_EXTENTS Extents;
    DWORD Bytes, Disk = MAXDWORD;
    HANDLE Handle;

    Handle = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return MAXDWORD;
    if (DeviceIoControl(Handle, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &Extents, sizeof(Extents), &Bytes, NULL) &&
        Extents.NumberOfDiskExtents == 1)
    {
        Disk = Extents.Extents[0].DiskNumber;
    }
    CloseHandle(Handle);
    return Disk;
}

static
DWORD
DriveDisk(
    _In_ PCWSTR Path)
{
    WCHAR Volume[] = L"\\\\.\\X:";

    Volume[4] = Path[0];
    return VolumeDisk(Volume);
}

static
BOOL
DiskHasVolume(
    _In_ DWORD Disk)
{
    WCHAR Name[MAX_PATH];
    HANDLE Find;
    SIZE_T Length;
    BOOL Found = FALSE;

    Find = FindFirstVolumeW(Name, RTL_NUMBER_OF(Name));
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        Length = wcslen(Name);
        if (Length != 0 && Name[Length - 1] == L'\\')
            Name[Length - 1] = UNICODE_NULL;
        Found = (VolumeDisk(Name) == Disk);
    } while (!Found && FindNextVolumeW(Find, Name, RTL_NUMBER_OF(Name)));
    FindVolumeClose(Find);
    return Found;
}

static
BOOL
WaitForVolume(
    _In_ DWORD Disk,
    _In_ BOOL Present)
{
    ULONG Try;

    for (Try = 0; Try < 100; Try++)
    {
        if (DiskHasVolume(Disk) == Present)
            return TRUE;
        Sleep(50);
    }
    return FALSE;
}

static
BOOL
DiskVolumesInUse(
    _In_ DWORD Disk)
{
    WCHAR Name[MAX_PATH];
    HANDLE Find, Handle;
    SIZE_T Length;
    DWORD Bytes;
    BOOL InUse = FALSE;

    Find = FindFirstVolumeW(Name, RTL_NUMBER_OF(Name));
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        Length = wcslen(Name);
        if (Length != 0 && Name[Length - 1] == L'\\')
            Name[Length - 1] = UNICODE_NULL;
        if (VolumeDisk(Name) != Disk)
            continue;
        Handle = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
        {
            InUse = TRUE;
            continue;
        }
        if (DeviceIoControl(Handle, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Bytes, NULL))
            DeviceIoControl(Handle, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &Bytes, NULL);
        else
            InUse = TRUE;
        CloseHandle(Handle);
    } while (!InUse && FindNextVolumeW(Find, Name, RTL_NUMBER_OF(Name)));
    FindVolumeClose(Find);
    return InUse;
}

static
HANDLE
OpenDisk(
    _In_ DWORD Disk,
    _In_ DWORD Access)
{
    WCHAR Name[32];

    StringCchPrintfW(Name, RTL_NUMBER_OF(Name), L"\\\\.\\PhysicalDrive%lu", Disk);
    return CreateFileW(Name, Access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static
BOOL
GetAttributes(
    _In_ HANDLE Handle,
    _Out_ PGET_DISK_ATTRIBUTES Attributes)
{
    DWORD Bytes = 0;
    BOOL Success;

    FillMemory(Attributes, sizeof(*Attributes), 0xCC);
    Success = DeviceIoControl(Handle, IOCTL_DISK_GET_DISK_ATTRIBUTES, NULL, 0, Attributes, sizeof(*Attributes), &Bytes, NULL);
    ok(!Success || Bytes == sizeof(*Attributes), "Returned %lu bytes\n", Bytes);
    return Success;
}

#define MAX_TWIN_PARTITIONS 16

typedef struct _DISK_IDENTITY
{
    BOOL Known;
    BOOL Offline;
    DWORD Style;
    DWORD Signature;
    GUID DiskId;
    LONGLONG DiskSize;
    DWORD Partitions;
    LONGLONG Start[MAX_TWIN_PARTITIONS];
    LONGLONG Length[MAX_TWIN_PARTITIONS];
} DISK_IDENTITY;

static
VOID
GetIdentity(
    _In_ DWORD Disk,
    _Out_ DISK_IDENTITY *Identity)
{
    static BYTE Buffer[0x4000];
    PDRIVE_LAYOUT_INFORMATION_EX Layout = (PDRIVE_LAYOUT_INFORMATION_EX)Buffer;
    GET_DISK_ATTRIBUTES Attributes;
    DISK_GEOMETRY_EX Geometry;
    DWORD Bytes, Index;
    HANDLE Handle;

    ZeroMemory(Identity, sizeof(*Identity));
    Handle = OpenDisk(Disk, 0);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    if (DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, Buffer, sizeof(Buffer), &Bytes, NULL) &&
        DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0, &Geometry, sizeof(Geometry), &Bytes, NULL) &&
        (Layout->PartitionStyle == PARTITION_STYLE_MBR || Layout->PartitionStyle == PARTITION_STYLE_GPT))
    {
        Identity->Known = TRUE;
        Identity->Style = Layout->PartitionStyle;
        Identity->DiskSize = Geometry.DiskSize.QuadPart;
        if (Layout->PartitionStyle == PARTITION_STYLE_MBR)
            Identity->Signature = Layout->Mbr.Signature;
        else
            Identity->DiskId = Layout->Gpt.DiskId;
        for (Index = 0; Index < Layout->PartitionCount && Identity->Partitions < MAX_TWIN_PARTITIONS; Index++)
        {
            if (Layout->PartitionEntry[Index].PartitionLength.QuadPart == 0)
                continue;
            Identity->Start[Identity->Partitions] = Layout->PartitionEntry[Index].StartingOffset.QuadPart;
            Identity->Length[Identity->Partitions] = Layout->PartitionEntry[Index].PartitionLength.QuadPart;
            Identity->Partitions++;
        }
    }
    if (DeviceIoControl(Handle, IOCTL_DISK_GET_DISK_ATTRIBUTES, NULL, 0, &Attributes, sizeof(Attributes), &Bytes, NULL))
        Identity->Offline = (Attributes.Attributes & DISK_ATTRIBUTE_OFFLINE) != 0;
    CloseHandle(Handle);
}

/* Two attachments of one disk image: the same signature, or the same size and partitions once a signature was renewed */
static
BOOL
SameIdentity(
    _In_ const DISK_IDENTITY *First,
    _In_ const DISK_IDENTITY *Second)
{
    if (!First->Known || !Second->Known || First->Style != Second->Style)
        return FALSE;
    if (First->Style == PARTITION_STYLE_MBR ? (First->Signature != 0 && First->Signature == Second->Signature)
                                            : IsEqualGUID(&First->DiskId, &Second->DiskId))
    {
        return TRUE;
    }
    return First->Partitions != 0 && First->Partitions == Second->Partitions && First->DiskSize == Second->DiskSize &&
           memcmp(First->Start, Second->Start, sizeof(First->Start)) == 0 &&
           memcmp(First->Length, Second->Length, sizeof(First->Length)) == 0;
}

static
BOOL
SetAttributes(
    _In_ HANDLE Handle,
    _In_ ULONG Version,
    _In_ ULONGLONG Attributes,
    _In_ ULONGLONG Mask)
{
    SET_DISK_ATTRIBUTES Set;
    DWORD Bytes;

    ZeroMemory(&Set, sizeof(Set));
    Set.Version = Version;
    Set.Persist = FALSE;
    Set.Attributes = Attributes;
    Set.AttributesMask = Mask;
    return DeviceIoControl(Handle, IOCTL_DISK_SET_DISK_ATTRIBUTES, &Set, sizeof(Set), NULL, 0, &Bytes, NULL);
}

static
VOID
TestEveryDisk(
    _In_ DWORD SystemDisk,
    _In_ BOOL OfflineAll)
{
    static DISK_IDENTITY Identities[MAX_DISKS];
    GET_DISK_ATTRIBUTES Attributes;
    DWORD Disk, Other, Twins, OnlineTwins, Bytes, Seen = 0;
    HANDLE Handle;
    BOOL Isolated;

    for (Disk = 0; Disk < MAX_DISKS; Disk++)
        GetIdentity(Disk, &Identities[Disk]);

    for (Disk = 0; Disk < MAX_DISKS; Disk++)
    {
        Handle = OpenDisk(Disk, 0);
        if (Handle == INVALID_HANDLE_VALUE)
            continue;
        Seen++;

        ok(GetAttributes(Handle, &Attributes), "Disk %lu: attributes not returned, error %lu\n", Disk, GetLastError());
        ok(Attributes.Version == sizeof(Attributes), "Disk %lu: version %lu\n", Disk, Attributes.Version);

        Isolated = OfflineAll && Disk != SystemDisk;
        Twins = OnlineTwins = 0;
        for (Other = 0; Other < MAX_DISKS; Other++)
        {
            if (SameIdentity(&Identities[Disk], &Identities[Other]))
            {
                Twins++;
                if (!Identities[Other].Offline)
                    OnlineTwins++;
            }
        }
        if (Twins > 1 && !Isolated)
        {
            /* Of the attachments of one disk image, a single one is online: the others collided with its signature */
            ok(Disk != SystemDisk || !(Attributes.Attributes & BOTH_ATTRIBUTES),
               "Disk %lu: the system disk has attributes 0x%I64x\n", Disk, Attributes.Attributes);
            ok(!(Attributes.Attributes & DISK_ATTRIBUTE_READ_ONLY), "Disk %lu: attributes 0x%I64x\n", Disk, Attributes.Attributes);
            ok(OnlineTwins == 1, "Disk %lu: %lu of the %lu attachments of its image are online\n", Disk, OnlineTwins, Twins);
        }
        else
        {
            ok((Attributes.Attributes & BOTH_ATTRIBUTES) == (Isolated ? BOTH_ATTRIBUTES : 0),
               "Disk %lu: attributes 0x%I64x\n", Disk, Attributes.Attributes);
        }
        if (Isolated)
        {
            ok(!DiskHasVolume(Disk), "Disk %lu: a volume of an offline disk is present\n", Disk);
            SetLastError(0xdeadbeef);
            ok(!DeviceIoControl(Handle, IOCTL_DISK_IS_WRITABLE, NULL, 0, NULL, 0, &Bytes, NULL) &&
               GetLastError() == ERROR_WRITE_PROTECT,
               "Disk %lu: writable check error %lu\n", Disk, GetLastError());
        }

        SetLastError(0xdeadbeef);
        ok(!DeviceIoControl(Handle, IOCTL_DISK_GET_DISK_ATTRIBUTES, NULL, 0, &Attributes, sizeof(ULONG), &Bytes, NULL),
           "Disk %lu: a short buffer was accepted\n", Disk);
        ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Disk %lu: short buffer error %lu\n", Disk, GetLastError());

        CloseHandle(Handle);
    }

    ok(Seen != 0, "No disk could be opened\n");
}

static
VOID
TestSetWithoutChange(
    _In_ DWORD SystemDisk)
{
    GET_DISK_ATTRIBUTES Before, After;
    HANDLE Handle;

    Handle = OpenDisk(SystemDisk, GENERIC_READ | GENERIC_WRITE);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        skip("Disk %lu cannot be opened for writing, error %lu\n", SystemDisk, GetLastError());
        return;
    }

    ok(GetAttributes(Handle, &Before), "Attributes not returned, error %lu\n", GetLastError());
    ok(SetAttributes(Handle, sizeof(SET_DISK_ATTRIBUTES), 0, 0), "An empty change failed, error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!SetAttributes(Handle, 0, 0, 0), "Version 0 was accepted\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Version 0 error %lu\n", GetLastError());

    ok(GetAttributes(Handle, &After), "Attributes not returned, error %lu\n", GetLastError());
    ok(After.Attributes == Before.Attributes, "Attributes 0x%I64x became 0x%I64x\n", Before.Attributes, After.Attributes);
    CloseHandle(Handle);
}

static
VOID
TestOfflineAndBack(
    _In_ DWORD SystemDisk,
    _In_ DWORD TestDisk)
{
    GET_DISK_ATTRIBUTES Attributes;
    DWORD Disk, Bytes;
    HANDLE Handle = INVALID_HANDLE_VALUE;

    for (Disk = 0; Disk < MAX_DISKS; Disk++)
    {
        if (Disk == SystemDisk || Disk == TestDisk || !DiskHasVolume(Disk) || DiskVolumesInUse(Disk))
            continue;
        Handle = OpenDisk(Disk, GENERIC_READ | GENERIC_WRITE);
        if (Handle != INVALID_HANDLE_VALUE)
            break;
    }
    if (Handle == INVALID_HANDLE_VALUE)
    {
        skip("No spare disk with a volume to take offline\n");
        return;
    }

    ok(SetAttributes(Handle, sizeof(SET_DISK_ATTRIBUTES), BOTH_ATTRIBUTES, BOTH_ATTRIBUTES),
       "Disk %lu: going offline failed, error %lu\n", Disk, GetLastError());
    ok(GetAttributes(Handle, &Attributes), "Disk %lu: attributes not returned, error %lu\n", Disk, GetLastError());
    ok((Attributes.Attributes & BOTH_ATTRIBUTES) == BOTH_ATTRIBUTES, "Disk %lu: attributes 0x%I64x\n", Disk, Attributes.Attributes);
    SetLastError(0xdeadbeef);
    ok(!DeviceIoControl(Handle, IOCTL_DISK_IS_WRITABLE, NULL, 0, NULL, 0, &Bytes, NULL) && GetLastError() == ERROR_WRITE_PROTECT,
       "Disk %lu: writable check error %lu\n", Disk, GetLastError());
    ok(WaitForVolume(Disk, FALSE), "Disk %lu: its volume stayed\n", Disk);

    ok(SetAttributes(Handle, sizeof(SET_DISK_ATTRIBUTES), 0, BOTH_ATTRIBUTES),
       "Disk %lu: going online failed, error %lu\n", Disk, GetLastError());
    ok(GetAttributes(Handle, &Attributes), "Disk %lu: attributes not returned, error %lu\n", Disk, GetLastError());
    ok((Attributes.Attributes & BOTH_ATTRIBUTES) == 0, "Disk %lu: attributes 0x%I64x\n", Disk, Attributes.Attributes);
    ok(DeviceIoControl(Handle, IOCTL_DISK_IS_WRITABLE, NULL, 0, NULL, 0, &Bytes, NULL),
       "Disk %lu: not writable, error %lu\n", Disk, GetLastError());
    ok(WaitForVolume(Disk, TRUE), "Disk %lu: its volume did not come back\n", Disk);

    CloseHandle(Handle);
}

static
HANDLE
OpenDrive(
    _In_ PCWSTR Device,
    _In_ ACCESS_MASK Access,
    _Out_ PNTSTATUS Status)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    HANDLE Handle = NULL;

    RtlInitUnicodeString(&Name, Device);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    *Status = NtOpenFile(&Handle, Access | SYNCHRONIZE, &Attributes, &Io,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    return NT_SUCCESS(*Status) ? Handle : NULL;
}

static
BOOL
DriveHasVolume(
    _In_ PCWSTR Device)
{
    WCHAR Name[MAX_PATH], Target[MAX_PATH];
    HANDLE Find;
    SIZE_T Length;
    BOOL Found = FALSE;

    Find = FindFirstVolumeW(Name, RTL_NUMBER_OF(Name));
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        Length = wcslen(Name);
        if (Length > 5 && Name[Length - 1] == L'\\')
        {
            Name[Length - 1] = UNICODE_NULL;
            Found = QueryDosDeviceW(Name + 4, Target, RTL_NUMBER_OF(Target)) != 0 && _wcsicmp(Target, Device) == 0;
        }
    } while (!Found && FindNextVolumeW(Find, Name, RTL_NUMBER_OF(Name)));
    FindVolumeClose(Find);
    return Found;
}

static
NTSTATUS
ReadDriveStart(
    _In_ PCWSTR Device)
{
    static UCHAR Buffer[DRIVE_READ_SIZE];
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Handle;

    Handle = OpenDrive(Device, FILE_READ_DATA, &Status);
    if (Handle == NULL)
        return Status;

    Offset.QuadPart = 0;
    Status = NtReadFile(Handle, NULL, NULL, NULL, &Io, Buffer, sizeof(Buffer), &Offset, NULL);
    ok(!NT_SUCCESS(Status) || Io.Information == sizeof(Buffer), "%s: read %Iu bytes\n", wine_dbgstr_w(Device), (size_t)Io.Information);
    NtClose(Handle);
    return Status;
}

static
VOID
TestRemovableDrives(
    _In_ BOOL OfflineAll)
{
    static const PCWSTR Formats[] = { L"\\Device\\CdRom%lu", L"\\Device\\Floppy%lu" };
    WCHAR Device[32];
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Handle;
    ULONG Format, Drive;
    BOOL Media, HasVolume;

    for (Format = 0; Format < RTL_NUMBER_OF(Formats); Format++)
    {
        for (Drive = 0; Drive < MAX_DRIVES; Drive++)
        {
            StringCchPrintfW(Device, RTL_NUMBER_OF(Device), Formats[Format], Drive);
            Handle = OpenDrive(Device, FILE_READ_ATTRIBUTES, &Status);
            if (Handle == NULL)
                continue;
            Media = NT_SUCCESS(NtDeviceIoControlFile(Handle, NULL, NULL, NULL, &Io, IOCTL_STORAGE_CHECK_VERIFY2,
                                                     NULL, 0, NULL, 0));
            NtClose(Handle);

            HasVolume = DriveHasVolume(Device);
            ok(HasVolume == !OfflineAll, "%s: volume present %d\n", wine_dbgstr_w(Device), HasVolume);

            Status = ReadDriveStart(Device);
            trace("%s: media %d, read status 0x%lx\n", wine_dbgstr_w(Device), Media, Status);
            if (OfflineAll)
            {
                ok(!NT_SUCCESS(Status), "%s: an offline drive was read\n", wine_dbgstr_w(Device));
                ok(!Media || Status == STATUS_DEVICE_OFF_LINE, "%s: read status 0x%lx\n", wine_dbgstr_w(Device), Status);
            }
            else if (Media)
            {
                ok(NT_SUCCESS(Status), "%s: read status 0x%lx\n", wine_dbgstr_w(Device), Status);
            }
        }
    }
}

START_TEST(DiskAttributes)
{
    WCHAR Path[MAX_PATH];
    DWORD SystemDisk, TestDisk;
    BOOL OfflineAll = StartedOfflineAll();

    ok(GetSystemDirectoryW(Path, RTL_NUMBER_OF(Path)) != 0, "No system directory, error %lu\n", GetLastError());
    SystemDisk = DriveDisk(Path);
    ok(GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path)) != 0, "No module name, error %lu\n", GetLastError());
    TestDisk = DriveDisk(Path);
    trace("System disk %lu, test disk %lu, offline-all start %d\n", SystemDisk, TestDisk, OfflineAll);

    TestEveryDisk(SystemDisk, OfflineAll);
    TestRemovableDrives(OfflineAll);
    TestSetWithoutChange(SystemDisk);
    if (!OfflineAll)
        TestOfflineAndBack(SystemDisk, TestDisk);
}
