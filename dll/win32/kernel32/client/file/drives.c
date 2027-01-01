/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive enumeration, volume classification and disk geometry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

static NTSTATUS
BasepDriveMap(PPROCESS_DEVICEMAP_INFORMATION Map)
{
    /* The query length excludes the union's pointer-alignment padding. */
    return NtQueryInformationProcess(NtCurrentProcess(), ProcessDeviceMap, Map, sizeof(Map->Query), NULL);
}

DWORD
WINAPI
GetLogicalDrives(VOID)
{
    PROCESS_DEVICEMAP_INFORMATION Map;
    NTSTATUS Status = BasepDriveMap(&Map);

    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }
    return Map.Query.DriveMap;
}

static DWORD
BasepDriveStrings(DWORD Capacity, PSTR Ansi, PWSTR Wide)
{
    DWORD Mask = GetLogicalDrives();
    DWORD Length = 0;
    ULONG Index;

    if (!Mask)
        return 0;

    /* Count every drive, including those omitted from the output. Publish
     * only whole roots with a second NUL after the last one written. */
    for (Index = 0; Index < 26; ++Index)
    {
        if (!(Mask & (1UL << Index)))
            continue;
        if (Length + 4 < Capacity)
        {
            if (Wide)
            {
                Wide[Length] = L'A' + Index;
                RtlCopyMemory(Wide + Length + 1, L":\\\0", sizeof(L":\\\0"));
            }
            else
            {
                Ansi[Length] = 'A' + Index;
                RtlCopyMemory(Ansi + Length + 1, ":\\\0", sizeof(":\\\0"));
            }
        }
        Length += 4;
    }
    ASSERT(Length <= 26 * 4);
    return Length < Capacity ? Length : Length + 1;
}

DWORD
WINAPI
GetLogicalDriveStringsW(DWORD Capacity, LPWSTR Buffer)
{
    return BasepDriveStrings(Capacity, NULL, Buffer);
}

DWORD
WINAPI
GetLogicalDriveStringsA(DWORD Capacity, LPSTR Buffer)
{
    return BasepDriveStrings(Capacity, Buffer, NULL);
}

static NTSTATUS
BasepOpenVolumePath(PUNICODE_STRING Name, BOOL Directory, PHANDLE File)
{
    OBJECT_ATTRIBUTES Object;
    IO_STATUS_BLOCK Io;

    InitializeObjectAttributes(&Object, Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenFile(File,
                      Directory ? FILE_LIST_DIRECTORY : FILE_READ_ATTRIBUTES,
                      &Object,
                      &Io,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      Directory ? FILE_DIRECTORY_FILE : 0);
}

static BOOL
BasepIsSlash(WCHAR Character)
{
    return Character == L'\\' || Character == L'/';
}

static UINT
BasepClassifyDrive(PUNICODE_STRING Path)
{
    FILE_FS_DEVICE_INFORMATION Device;
    IO_STATUS_BLOCK Io;
    HANDLE File;
    NTSTATUS Status;
    UNICODE_STRING Target = *Path;

    /* For a non-root path the final slash requests volume classification
     * even if the last component is a file. Preserve share and volume roots. */
    if (!IsThisARootDirectory(NULL, Path))
    {
        while (Target.Length && BasepIsSlash(Target.Buffer[Target.Length / sizeof(WCHAR) - 1]))
            Target.Length -= sizeof(WCHAR);
    }
    Status = BasepOpenVolumePath(&Target, FALSE, &File);
    if (Status == STATUS_UNRECOGNIZED_VOLUME &&
        Target.Length && BasepIsSlash(Target.Buffer[Target.Length / sizeof(WCHAR) - 1]))
    {
        /* A raw volume has a device but no root directory. */
        Target.Length -= sizeof(WCHAR);
        Status = BasepOpenVolumePath(&Target, FALSE, &File);
    }
    if (!NT_SUCCESS(Status))
        return DRIVE_NO_ROOT_DIR;

    Status = NtQueryVolumeInformationFile(File, &Io, &Device, sizeof(Device), FileFsDeviceInformation);
    NtClose(File);
    if (!NT_SUCCESS(Status))
        return DRIVE_UNKNOWN;

    if (Device.Characteristics & FILE_REMOTE_DEVICE)
        return DRIVE_REMOTE;
    switch (Device.DeviceType)
    {
        case FILE_DEVICE_CD_ROM:
        case FILE_DEVICE_CD_ROM_FILE_SYSTEM:
            return DRIVE_CDROM;
        case FILE_DEVICE_NETWORK_FILE_SYSTEM:
        case FILE_DEVICE_NETWORK_REDIRECTOR:
            return DRIVE_REMOTE;
        case FILE_DEVICE_VIRTUAL_DISK:
            return DRIVE_RAMDISK;
        case FILE_DEVICE_DISK:
        case FILE_DEVICE_DISK_FILE_SYSTEM:
            return (Device.Characteristics & FILE_REMOVABLE_MEDIA) ? DRIVE_REMOVABLE : DRIVE_FIXED;
        default:
            return DRIVE_UNKNOWN;
    }
}

static UINT
BasepRootType(PUNICODE_STRING Path, BOOL TrailingSlash)
{
    PROCESS_DEVICEMAP_INFORMATION Map;
    ULONG Index, Type;
    PCWSTR Buffer = Path->Buffer;
    ULONG Count = Path->Length / sizeof(WCHAR);

    ASSERT(!(Path->Length % sizeof(WCHAR)));
    ASSERT(Path->Length <= Path->MaximumLength);
    /* A drive normalized to its root may have been spelled ".", "D:" or
     * "D:\.". For mounted directories query the destination volume. */
    if (Count == 7 && !wcsncmp(Buffer, L"\\??\\", 4) && Buffer[5] == L':' && BasepIsSlash(Buffer[6]))
    {
        Index = (ULONG)(RtlUpcaseUnicodeChar(Buffer[4]) - L'A');
        if (Index >= 26)
            return DRIVE_NO_ROOT_DIR;
        if (NT_SUCCESS(BasepDriveMap(&Map)))
        {
            Type = Map.Query.DriveType[Index];
            if ((Map.Query.DriveMap & (1UL << Index)) && Type >= DRIVE_REMOVABLE && Type <= DRIVE_RAMDISK)
                return Type;
        }
    }
    else if (!TrailingSlash)
    {
        return DRIVE_NO_ROOT_DIR;
    }
    return BasepClassifyDrive(Path);
}

UINT
WINAPI
GetDriveTypeW(LPCWSTR Root)
{
    UNICODE_STRING Path;
    WCHAR Drive[] = L"A:\\";
    SIZE_T Length;
    UINT Type;

    if (!Root)
        Root = L"\\";
    Length = wcslen(Root);
    if (!Length)
        return DRIVE_NO_ROOT_DIR;
    if (Length == 2 && Root[1] == L':')
    {
        Drive[0] = Root[0];
        Root = Drive;
        Length = 3;
    }
    if (!NT_SUCCESS(RtlDosPathNameToNtPathName_U_WithStatus(Root, &Path, NULL, NULL)))
        return DRIVE_NO_ROOT_DIR;
    Type = BasepRootType(&Path, BasepIsSlash(Root[Length - 1]));
    RtlFreeUnicodeString(&Path);
    return Type;
}

UINT
WINAPI
GetDriveTypeA(LPCSTR Root)
{
    UNICODE_STRING Path;
    UINT Type;

    if (!Root)
        return GetDriveTypeW(NULL);
    if (!Basep8BitStringToDynamicUnicodeString(&Path, Root))
        return DRIVE_NO_ROOT_DIR;
    Type = GetDriveTypeW(Path.Buffer);
    RtlFreeUnicodeString(&Path);
    return Type;
}

static NTSTATUS
BasepVolumeSize(HANDLE File, PFILE_FS_FULL_SIZE_INFORMATION Size, BOOL Extended)
{
    FILE_FS_SIZE_INFORMATION Basic;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    if (Extended)
    {
        Status = NtQueryVolumeInformationFile(File, &Io, Size, sizeof(*Size), FileFsFullSizeInformation);
        if (Status != STATUS_INVALID_INFO_CLASS && Status != STATUS_INVALID_PARAMETER &&
            Status != STATUS_INVALID_DEVICE_REQUEST && Status != STATUS_NOT_SUPPORTED)
            return Status;
    }
    Status = NtQueryVolumeInformationFile(File, &Io, &Basic, sizeof(Basic), FileFsSizeInformation);
    if (NT_SUCCESS(Status))
    {
        Size->TotalAllocationUnits = Basic.TotalAllocationUnits;
        Size->CallerAvailableAllocationUnits = Basic.AvailableAllocationUnits;
        Size->ActualAvailableAllocationUnits = Basic.AvailableAllocationUnits;
        Size->SectorsPerAllocationUnit = Basic.SectorsPerAllocationUnit;
        Size->BytesPerSector = Basic.BytesPerSector;
    }
    return Status;
}

static BOOL
BasepDriveSpace(PCWSTR Directory, PFILE_FS_FULL_SIZE_INFORMATION Size, BOOL Extended, PDWORD SectorBytes)
{
    UNICODE_STRING Path;
    HANDLE File;
    NTSTATUS Status;

    if (!Directory)
        Directory = L"\\";
    if (!*Directory)
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }

    Status = RtlDosPathNameToNtPathName_U_WithStatus(Directory, &Path, NULL, NULL);
    if (NT_SUCCESS(Status))
    {
        Status = BasepOpenVolumePath(&Path, TRUE, &File);
        RtlFreeUnicodeString(&Path);
        if (NT_SUCCESS(Status))
        {
            Status = BasepVolumeSize(File, Size, Extended);
            NtClose(File);
        }
        else if (SectorBytes)
            *SectorBytes = 0;
    }

    if (NT_SUCCESS(Status))
        return TRUE;
    if (Extended && Status == STATUS_OBJECT_NAME_NOT_FOUND)
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
GetDiskFreeSpaceW(LPCWSTR Root, PDWORD Sectors, PDWORD Bytes, PDWORD Free, PDWORD Total)
{
    FILE_FS_FULL_SIZE_INFORMATION Size;

    if (!BasepDriveSpace(Root, &Size, FALSE, Bytes))
        return FALSE;
    if (Sectors)
        *Sectors = Size.SectorsPerAllocationUnit;
    if (Bytes)
        *Bytes = Size.BytesPerSector;
    if (Free)
        *Free = Size.CallerAvailableAllocationUnits.HighPart ? MAXDWORD : Size.CallerAvailableAllocationUnits.LowPart;
    if (Total)
        *Total = Size.TotalAllocationUnits.HighPart ? MAXDWORD : Size.TotalAllocationUnits.LowPart;
    return TRUE;
}

BOOL
WINAPI
GetDiskFreeSpaceA(LPCSTR Root, PDWORD Sectors, PDWORD Bytes, PDWORD Free, PDWORD Total)
{
    UNICODE_STRING Path;
    BOOL Result;

    if (!Root)
        return GetDiskFreeSpaceW(NULL, Sectors, Bytes, Free, Total);
    if (!Basep8BitStringToDynamicUnicodeString(&Path, Root))
        return FALSE;
    Result = GetDiskFreeSpaceW(Path.Buffer, Sectors, Bytes, Free, Total);
    RtlFreeUnicodeString(&Path);
    return Result;
}

BOOL
WINAPI
GetDiskFreeSpaceExW(LPCWSTR Directory, PULARGE_INTEGER Available, PULARGE_INTEGER Total, PULARGE_INTEGER Free)
{
    FILE_FS_FULL_SIZE_INFORMATION Size;
    ULONGLONG Unit;

    if (!BasepDriveSpace(Directory, &Size, TRUE, NULL))
        return FALSE;

    Unit = (ULONGLONG)Size.SectorsPerAllocationUnit * Size.BytesPerSector;
    if (Available)
        Available->QuadPart = Size.CallerAvailableAllocationUnits.QuadPart * Unit;
    if (Total)
        Total->QuadPart = Size.TotalAllocationUnits.QuadPart * Unit;
    if (Free)
        Free->QuadPart = Size.ActualAvailableAllocationUnits.QuadPart * Unit;
    return TRUE;
}

BOOL
WINAPI
GetDiskFreeSpaceExA(LPCSTR Directory, PULARGE_INTEGER Available, PULARGE_INTEGER Total, PULARGE_INTEGER Free)
{
    UNICODE_STRING Path;
    BOOL Result;

    if (!Directory)
        return GetDiskFreeSpaceExW(NULL, Available, Total, Free);
    if (!Basep8BitStringToDynamicUnicodeString(&Path, Directory))
        return FALSE;
    Result = GetDiskFreeSpaceExW(Path.Buffer, Available, Total, Free);
    RtlFreeUnicodeString(&Path);
    return Result;
}
