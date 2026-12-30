/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The free space NTFS reports follows every allocation and release and matches a fresh count after a remount
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winioctl.h>
#include <versionhelpers.h>
#include <strsafe.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

#ifndef FSCTL_SET_ZERO_DATA
#define FSCTL_SET_ZERO_DATA CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 50, METHOD_BUFFERED, FILE_WRITE_DATA)
#endif

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define TEST_CLUSTERS 64

static WCHAR VolumeRoot[] = L"?:\\";
static WCHAR VolumeDevice[] = L"\\\\.\\?:";

static BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        VolumeRoot[0] = Letter;
        if (GetVolumeInformationW(VolumeRoot, Label, ARRAYSIZE(Label), NULL, NULL, NULL,
                                  FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) &&
            !wcscmp(FileSystem, L"NTFS"))
        {
            VolumeDevice[4] = Letter;
            return TRUE;
        }
    }
    return FALSE;
}

static ULONGLONG
FreeClusters(_Out_opt_ PULONG ClusterBytes)
{
    DWORD SectorsPerCluster = 0, BytesPerSector = 0, Free = 0, Total = 0;

    ok(GetDiskFreeSpaceW(VolumeRoot, &SectorsPerCluster, &BytesPerSector, &Free, &Total),
       "GetDiskFreeSpaceW failed: %lu\n", GetLastError());
    if (ClusterBytes)
        *ClusterBytes = SectorsPerCluster * BytesPerSector;
    return Free;
}

static BOOL
SetAllocation(_In_ HANDLE File, _In_ LONGLONG Bytes)
{
    FILE_ALLOCATION_INFO Allocation;

    Allocation.AllocationSize.QuadPart = Bytes;
    return SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation));
}

static BOOL
Remount(VOID)
{
    DWORD Returned;
    HANDLE Volume;
    BOOL Done;

    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = DeviceIoControl(Volume, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL) &&
           DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
    CloseHandle(Volume);
    return Done;
}

static NTSTATUS
VolumeControl(HANDLE Volume, ULONG Code)
{
    IO_STATUS_BLOCK IoStatus;

    return NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, Code, NULL, 0, NULL, 0);
}

static VOID
CheckVolumeMetadata(HANDLE Volume, PCSTR State, PVOID Data, ULONG Length)
{
    static const FS_INFORMATION_CLASS Classes[] =
    {
        FileFsVolumeInformation,
        FileFsSizeInformation,
        FileFsFullSizeInformation,
        FileFsFullSizeInformationEx,
        FileFsAttributeInformation,
        FileFsSectorSizeInformation
    };
    NTFS_FILE_RECORD_INPUT_BUFFER Record;
    STARTING_LCN_INPUT_BUFFER Start;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Classes); Index++)
    {
        Status = NtQueryVolumeInformationFile(Volume, &IoStatus, Data, Length, Classes[Index]);
        ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: Class %u returned %08lx\n", State, Classes[Index], Status);
    }
    Status = NtQueryVolumeInformationFile(Volume, &IoStatus, Data, Length, FileFsDeviceInformation);
    ok(Status == STATUS_SUCCESS && IoStatus.Information == sizeof(FILE_FS_DEVICE_INFORMATION),
       "%s: Device information returned %08lx\n", State, Status);
    Start.StartingLcn.QuadPart = 0;
    Status = NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, FSCTL_GET_VOLUME_BITMAP,
                             &Start, sizeof(Start), Data, Length);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: Bitmap returned %08lx\n", State, Status);
    Record.FileReferenceNumber.QuadPart = 5;
    Status = NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, FSCTL_GET_NTFS_FILE_RECORD,
                             &Record, sizeof(Record), Data, Length);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: Root file record returned %08lx\n", State, Status);
    Status = NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, FSCTL_QUERY_USN_JOURNAL,
                             NULL, 0, Data, Length);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: USN query returned %08lx\n", State, Status);
}

static VOID
CheckVolumeHandle(HANDLE Volume, PCSTR State, BOOL Unlocked)
{
    IO_STATUS_BLOCK IoStatus;
    GET_LENGTH_INFORMATION Length;
    LARGE_INTEGER Offset;
    NTSTATUS Status, Expected = Unlocked ? STATUS_VOLUME_DISMOUNTED : STATUS_SUCCESS;
    DWORD Returned;
    PVOID Data;

    Data = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Data != NULL, "%s: VirtualAlloc failed with %lu\n", State, GetLastError());
    if (!Data)
        return;
    CheckVolumeMetadata(Volume, State, Data, 4096);
    Status = VolumeControl(Volume, FSCTL_IS_VOLUME_MOUNTED);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: Mounted returned %08lx\n", State, Status);
    Status = NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, FSCTL_GET_NTFS_VOLUME_DATA,
                             NULL, 0, Data, 4096);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: NTFS volume data returned %08lx\n", State, Status);
    Status = NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, FSCTL_IS_VOLUME_DIRTY,
                             NULL, 0, Data, 4096);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "%s: Dirty returned %08lx\n", State, Status);
    ok(DeviceIoControl(Volume, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &Length, sizeof(Length), &Returned, NULL) &&
       Returned == sizeof(Length) && Length.Length.QuadPart > 0,
       "%s: Disk length failed with %lu\n", State, GetLastError());
    Offset.QuadPart = 0;
    Status = NtReadFile(Volume, NULL, NULL, NULL, &IoStatus, Data, 4096, &Offset, NULL);
    ok(Status == Expected, "%s: Read returned %08lx\n", State, Status);
    if (Status == STATUS_SUCCESS)
        ok(IoStatus.Information == 4096, "%s: Read returned %Iu bytes\n", State, (size_t)IoStatus.Information);
    Status = NtFlushBuffersFile(Volume, &IoStatus);
    ok(Status == Expected, "%s: Flush returned %08lx\n", State, Status);
    VirtualFree(Data, 0, MEM_RELEASE);
}

START_TEST(VolumeLock)
{
    HANDLE Volume, Fresh, Remounted;
    NTSTATUS Status;

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled NTFSTEST\n");
        return;
    }

    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "Open volume failed with %lu\n", GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return;

    Status = VolumeControl(Volume, FSCTL_UNLOCK_VOLUME);
    ok(Status == STATUS_NOT_LOCKED, "Unlock without lock returned %08lx\n", Status);
    Status = VolumeControl(Volume, FSCTL_LOCK_VOLUME);
    ok(Status == STATUS_SUCCESS, "Lock returned %08lx\n", Status);
    if (!NT_SUCCESS(Status))
    {
        CloseHandle(Volume);
        return;
    }
    CheckVolumeHandle(Volume, "locked", FALSE);
    Status = VolumeControl(Volume, FSCTL_LOCK_VOLUME);
    ok(Status == STATUS_ACCESS_DENIED, "Second lock returned %08lx\n", Status);
    Status = VolumeControl(Volume, FSCTL_UNLOCK_VOLUME);
    ok(Status == STATUS_SUCCESS, "Unlock after second lock returned %08lx\n", Status);
    Status = VolumeControl(Volume, FSCTL_LOCK_VOLUME);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "Relock returned %08lx\n", Status);
    Status = VolumeControl(Volume, FSCTL_UNLOCK_VOLUME);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "Second unlock returned %08lx\n", Status);
    CheckVolumeHandle(Volume, "unlocked", TRUE);
    Status = VolumeControl(Volume, FSCTL_DISMOUNT_VOLUME);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "Dismount after unlock returned %08lx\n", Status);

    Fresh = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
    ok(Fresh != INVALID_HANDLE_VALUE, "Reopen failed with %lu\n", GetLastError());
    if (Fresh != INVALID_HANDLE_VALUE)
    {
        Status = VolumeControl(Fresh, FSCTL_IS_VOLUME_MOUNTED);
        ok(Status == STATUS_SUCCESS, "Mounted after reopen returned %08lx\n", Status);
        Status = VolumeControl(Fresh, FSCTL_LOCK_VOLUME);
        ok(Status == STATUS_SUCCESS, "Lock after reopen returned %08lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            Status = VolumeControl(Volume, FSCTL_UNLOCK_VOLUME);
            ok(Status == STATUS_VOLUME_DISMOUNTED, "Old unlock with a new owner returned %08lx\n", Status);
            Status = VolumeControl(Fresh, FSCTL_DISMOUNT_VOLUME);
            ok(Status == STATUS_SUCCESS, "Dismount while locked returned %08lx\n", Status);
            if (NT_SUCCESS(Status))
            {
                Status = VolumeControl(Fresh, FSCTL_DISMOUNT_VOLUME);
                ok(Status == STATUS_VOLUME_DISMOUNTED, "Second dismount returned %08lx\n", Status);
                CheckVolumeHandle(Fresh, "locked after dismount", FALSE);
            }
            Status = VolumeControl(Fresh, FSCTL_UNLOCK_VOLUME);
            ok(Status == STATUS_SUCCESS, "Unlock after reopen returned %08lx\n", Status);
            if (NT_SUCCESS(Status))
            {
                CheckVolumeHandle(Fresh, "unlocked after dismount", TRUE);
                Remounted = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        NULL, OPEN_EXISTING, 0, NULL);
                ok(Remounted != INVALID_HANDLE_VALUE, "Remount failed with %lu\n", GetLastError());
                if (Remounted != INVALID_HANDLE_VALUE)
                {
                    Status = VolumeControl(Remounted, FSCTL_IS_VOLUME_MOUNTED);
                    ok(Status == STATUS_SUCCESS, "Mounted before last close returned %08lx\n", Status);
                    ok(CloseHandle(Remounted), "Close remounted handle failed with %lu\n", GetLastError());
                }
            }
        }
        ok(CloseHandle(Fresh), "Close new handle failed with %lu\n", GetLastError());
    }
    Status = VolumeControl(Volume, FSCTL_LOCK_VOLUME);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "Original lock after reopen returned %08lx\n", Status);
    ok(CloseHandle(Volume), "Close unlocked handle failed with %lu\n", GetLastError());
}

static NTSTATUS
ShrinkControl(HANDLE Volume, SHRINK_VOLUME_REQUEST_TYPES Action, LONGLONG Sectors)
{
    SHRINK_VOLUME_INFORMATION Request;
    IO_STATUS_BLOCK IoStatus;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.ShrinkRequestType = Action;
    Request.NewNumberOfSectors = Sectors;
    return NtFsControlFile(Volume, NULL, NULL, NULL, &IoStatus, FSCTL_SHRINK_VOLUME,
                           &Request, sizeof(Request), NULL, 0);
}

START_TEST(ShrinkLock)
{
    HANDLE Volume, Fresh;
    NTSTATUS Status;
    LONGLONG Sectors;
    DWORD SectorsPerCluster, BytesPerSector, Free, Total;

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled NTFSTEST\n");
        return;
    }
    if (!GetDiskFreeSpaceW(VolumeRoot, &SectorsPerCluster, &BytesPerSector, &Free, &Total) ||
        !SectorsPerCluster || Total < 2)
    {
        ok(FALSE, "Cannot get test volume size\n");
        return;
    }
    Sectors = (LONGLONG)(Total - 1) * SectorsPerCluster;
    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "Open volume failed with %lu\n", GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return;
    Status = ShrinkControl(Volume, ShrinkPrepare, Sectors);
    ok(Status == STATUS_SUCCESS, "Prepare returned %08lx\n", Status);
    if (Status != STATUS_SUCCESS)
        goto Close;

    Status = VolumeControl(Volume, FSCTL_LOCK_VOLUME);
    ok(Status == STATUS_SUCCESS, "Lock after prepare returned %08lx\n", Status);
    if (Status != STATUS_SUCCESS)
    {
        ShrinkControl(Volume, ShrinkAbort, 0);
        goto Close;
    }
    Status = ShrinkControl(Volume, ShrinkAbort, 0);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "Abort while locked returned %08lx\n", Status);
    Status = VolumeControl(Volume, FSCTL_UNLOCK_VOLUME);
    ok(Status == STATUS_SUCCESS, "Unlock returned %08lx\n", Status);
    if (Status != STATUS_SUCCESS)
        goto Close;
    Fresh = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
    ok(Fresh != INVALID_HANDLE_VALUE, "Reopen volume failed with %lu\n", GetLastError());
    if (Fresh != INVALID_HANDLE_VALUE)
    {
        Status = ShrinkControl(Fresh, ShrinkPrepare, Sectors);
        ok(Status == STATUS_SUCCESS, "Prepare on new open returned %08lx\n", Status);
        if (Status == STATUS_SUCCESS)
        {
            Status = ShrinkControl(Volume, ShrinkAbort, 0);
            ok(Status == STATUS_VOLUME_DISMOUNTED, "Abort on old open returned %08lx\n", Status);
            CloseHandle(Volume);
            Status = ShrinkControl(Fresh, ShrinkAbort, 0);
            ok(Status == STATUS_SUCCESS, "Abort after closing old handle returned %08lx\n", Status);
            CloseHandle(Fresh);
            return;
        }
        CloseHandle(Fresh);
    }
Close:
    CloseHandle(Volume);
}

static VOID
CheckEaValue(HANDLE File, PCSTR Stage, NTSTATUS Expected)
{
    ULONGLONG Data[4] = {0};
    PFILE_FULL_EA_INFORMATION Ea = (PFILE_FULL_EA_INFORMATION)Data;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = NtQueryEaFile(File, &IoStatus, Ea, sizeof(Data), FALSE, NULL, 0, NULL, TRUE);
    ok(Status == Expected, "%s: querying EA returned %08lx\n", Stage, Status);
    if (NT_SUCCESS(Status))
    {
        ok(IoStatus.Information == FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 6 &&
           Ea->EaNameLength == 4 && Ea->EaValueLength == 1 &&
           !memcmp((PUCHAR)Data + FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName), "DEMO\0\1", 6),
           "%s: EA did not match the value written before dismount\n", Stage);
    }
}

static VOID
CheckObjectId(HANDLE File, PCSTR Stage, NTSTATUS Expected)
{
    FILE_OBJECTID_BUFFER Id = {0}, Current = {0};
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_CREATE_OR_GET_OBJECT_ID,
                             NULL, 0, &Id, sizeof(Id));
    ok(Status == Expected, "%s: creating object ID returned %08lx\n", Stage, Status);
    if (NT_SUCCESS(Status))
        ok(IoStatus.Information == sizeof(Id), "%s: got %Iu object ID bytes\n", Stage, (size_t)IoStatus.Information);
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_GET_OBJECT_ID,
                             NULL, 0, &Current, sizeof(Current));
    ok(Status == Expected, "%s: reading object ID returned %08lx\n", Stage, Status);
    if (NT_SUCCESS(Status))
    {
        ok(IoStatus.Information == sizeof(Current) && !memcmp(Id.ObjectId, Current.ObjectId, sizeof(Id.ObjectId)),
           "%s: object ID did not match\n", Stage);
    }
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_SET_OBJECT_ID_EXTENDED,
                             Id.ExtendedInfo, sizeof(Id.ExtendedInfo), NULL, 0);
    ok(Status == Expected, "%s: updating object ID returned %08lx\n", Stage, Status);
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_DELETE_OBJECT_ID, NULL, 0, NULL, 0);
    ok(Status == Expected, "%s: deleting object ID returned %08lx\n", Stage, Status);
}

static VOID
CheckUpdates(HANDLE File, PCSTR Stage, NTSTATUS Expected)
{
    union
    {
        FILE_FULL_EA_INFORMATION Ea;
        UCHAR Bytes[32];
    } Input = {0};
    ULONG Length = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 6;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Range[2];
    ULONG Reparse[2] = {IO_REPARSE_TAG_MOUNT_POINT, 0};
    USHORT Format = COMPRESSION_FORMAT_NONE;
    NTSTATUS Status;

    CheckObjectId(File, Stage, Expected);
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_DELETE_REPARSE_POINT,
                             Reparse, sizeof(Reparse), NULL, 0);
    ok(Status == (Expected == STATUS_SUCCESS ? STATUS_NOT_A_REPARSE_POINT : Expected),
       "%s: deleting absent reparse point returned %08lx\n", Stage, Status);

    Input.Ea.EaNameLength = 4;
    Input.Ea.EaValueLength = 1;
    RtlCopyMemory(Input.Bytes + FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName), "DEMO", 5);
    Input.Bytes[Length - 1] = Expected == STATUS_SUCCESS ? 1 : 2;
    Status = NtSetEaFile(File, &IoStatus, &Input, Length);
    ok(Status == Expected, "%s: setting EA returned %08lx\n", Stage, Status);
    CheckEaValue(File, Stage, Expected);

    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_SET_COMPRESSION,
                             &Format, sizeof(Format), NULL, 0);
    ok(Status == Expected, "%s: setting compression returned %08lx\n", Stage, Status);
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_SET_SPARSE, NULL, 0, NULL, 0);
    ok(Status == Expected, "%s: setting sparse returned %08lx\n", Stage, Status);
    Range[0].QuadPart = Expected == STATUS_SUCCESS ? 1 : 0;
    Range[1].QuadPart = 2;
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatus, FSCTL_SET_ZERO_DATA,
                             Range, sizeof(Range), NULL, 0);
    ok(Status == Expected, "%s: zeroing data returned %08lx\n", Stage, Status);
}

static VOID
CheckRootNames(HANDLE Directory, PCSTR Stage, NTSTATUS Expected)
{
    FILE_NAME_INFORMATION Name;
    FILE_LINKS_INFORMATION Links;
    FILE_INTERNAL_INFORMATION Id;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    Status = NtQueryInformationFile(Directory, &IoStatus, &Name, sizeof(Name), FileAlternateNameInformation);
    ok(Status == Expected, "%s: root alternate name returned %08lx\n", Stage, Status);
    if (NT_SUCCESS(Status))
    {
        ok(IoStatus.Information == FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + sizeof(WCHAR) &&
           Name.FileNameLength == sizeof(WCHAR) && Name.FileName[0] == L'\\',
           "%s: unexpected root alternate name\n", Stage);
    }

    Status = NtQueryInformationFile(Directory, &IoStatus, &Links, sizeof(Links), FileHardLinkInformation);
    ok(Status == Expected, "%s: root links returned %08lx\n", Stage, Status);
    if (NT_SUCCESS(Status))
    {
        ok(IoStatus.Information == sizeof(Links) && Links.BytesNeeded == sizeof(Links) &&
           Links.EntriesReturned == 1 && !Links.Entry.NextEntryOffset &&
           Links.Entry.FileNameLength == 1 && Links.Entry.FileName[0] == L'.',
           "%s: root links returned %Iu bytes, needed %lu\n", Stage, (size_t)IoStatus.Information, Links.BytesNeeded);
        Status = NtQueryInformationFile(Directory, &IoStatus, &Id, sizeof(Id), FileInternalInformation);
        ok(Status == STATUS_SUCCESS && Id.IndexNumber.QuadPart == Links.Entry.ParentFileId,
           "%s: root link has an unexpected parent, status %08lx\n", Stage, Status);
    }
}

static VOID
CheckInformation(HANDLE File, BOOL Directory, PCSTR Stage, NTSTATUS Expected)
{
    static const FILE_INFORMATION_CLASS Classes[] =
    {
        FileBasicInformation, FileStandardInformation, FileInternalInformation, FileNameInformation,
        FileNetworkOpenInformation, FileAttributeTagInformation, FileStreamInformation, FileAllInformation
    };
    FILE_BASIC_INFORMATION Basic;
    FILE_POSITION_INFORMATION Position;
    FILE_END_OF_FILE_INFORMATION End;
    IO_STATUS_BLOCK IoStatus;
    ULONGLONG Buffer[512];
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Classes); Index++)
    {
        Status = NtQueryInformationFile(File, &IoStatus, Buffer, sizeof(Buffer), Classes[Index]);
        ok(Status == Expected, "%s %s: class %u returned %08lx\n",
           Stage, Directory ? "directory" : "file", Classes[Index], Status);
    }
    Status = NtQueryVolumeInformationFile(File, &IoStatus, Buffer, sizeof(Buffer), FileFsSizeInformation);
    ok(Status == Expected, "%s: volume size returned %08lx\n", Stage, Status);
    Status = NtQueryVolumeInformationFile(File, &IoStatus, Buffer, sizeof(Buffer), FileFsDeviceInformation);
    ok(Status == STATUS_SUCCESS && IoStatus.Information == sizeof(FILE_FS_DEVICE_INFORMATION),
       "%s: volume device returned %08lx\n", Stage, Status);
    if (Directory)
    {
        CheckRootNames(File, Stage, Expected);
        Status = NtQueryDirectoryFile(File, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer),
                                      FileNamesInformation, TRUE, NULL, TRUE);
        ok(Status == Expected, "%s: listing returned %08lx\n", Stage, Status);
        return;
    }

    Position.CurrentByteOffset.QuadPart = 0;
    Status = NtSetInformationFile(File, &IoStatus, &Position, sizeof(Position), FilePositionInformation);
    ok(Status == STATUS_SUCCESS, "%s: setting position returned %08lx\n", Stage, Status);
    Position.CurrentByteOffset.QuadPart = -1;
    Status = NtQueryInformationFile(File, &IoStatus, &Position, sizeof(Position), FilePositionInformation);
    ok(Status == STATUS_SUCCESS && Position.CurrentByteOffset.QuadPart == 0,
       "%s: querying position returned %08lx, offset %I64d\n", Stage, Status, Position.CurrentByteOffset.QuadPart);
    Status = NtFlushBuffersFile(File, &IoStatus);
    ok(Status == Expected, "%s: flush returned %08lx\n", Stage, Status);
    RtlZeroMemory(&Basic, sizeof(Basic));
    Status = NtSetInformationFile(File, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
    ok(Status == Expected, "%s: setting basic information returned %08lx\n", Stage, Status);
    End.EndOfFile.QuadPart = 2;
    Status = NtSetInformationFile(File, &IoStatus, &End, sizeof(End), FileEndOfFileInformation);
    ok(Status == Expected, "%s: setting end of file returned %08lx\n", Stage, Status);
}

START_TEST(DismountInformation)
{
    HANDLE Volume, Directory, File, Fresh;
    DWORD Share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    DWORD Bytes;
    WCHAR Path[MAX_PATH];
    NTSTATUS Status;
    CHAR Data[2];

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled NTFSTEST\n");
        return;
    }
    if (!GetTempFileNameW(VolumeRoot, L"inf", 0, Path))
    {
        ok(FALSE, "GetTempFileNameW failed with %lu\n", GetLastError());
        return;
    }
    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, Share, NULL, OPEN_EXISTING, 0, NULL);
    Directory = CreateFileW(VolumeRoot, GENERIC_READ, Share, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Volume != INVALID_HANDLE_VALUE && File != INVALID_HANDLE_VALUE && Directory != INVALID_HANDLE_VALUE,
       "Cannot open volume, file or root directory\n");
    if (Volume == INVALID_HANDLE_VALUE || File == INVALID_HANDLE_VALUE || Directory == INVALID_HANDLE_VALUE)
        goto Close;
    if (!WriteFile(File, "N!", 2, &Bytes, NULL) || Bytes != 2)
    {
        ok(FALSE, "Writing test bytes failed with %lu\n", GetLastError());
        goto Close;
    }
    Status = VolumeControl(Volume, FSCTL_LOCK_VOLUME);
    ok(Status == STATUS_ACCESS_DENIED, "Lock with open files returned %08lx\n", Status);
    if (Status == STATUS_SUCCESS)
    {
        VolumeControl(Volume, FSCTL_UNLOCK_VOLUME);
        goto Close;
    }
    CheckInformation(File, FALSE, "before dismount", STATUS_SUCCESS);
    CheckUpdates(File, "before dismount", STATUS_SUCCESS);
    CheckInformation(Directory, TRUE, "before dismount", STATUS_SUCCESS);
    Status = VolumeControl(Volume, FSCTL_DISMOUNT_VOLUME);
    ok(Status == STATUS_SUCCESS, "Dismount returned %08lx\n", Status);
    if (Status != STATUS_SUCCESS)
        goto Close;
    CheckInformation(File, FALSE, "dismounted", STATUS_VOLUME_DISMOUNTED);
    CheckUpdates(File, "dismounted", STATUS_VOLUME_DISMOUNTED);
    CheckInformation(Directory, TRUE, "dismounted", STATUS_VOLUME_DISMOUNTED);
    CloseHandle(Volume);
    Volume = INVALID_HANDLE_VALUE;
    Fresh = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, Share, NULL, OPEN_EXISTING, 0, NULL);
    ok(Fresh != INVALID_HANDLE_VALUE, "Reopen failed with %lu\n", GetLastError());
    if (Fresh != INVALID_HANDLE_VALUE)
    {
        CheckInformation(File, FALSE, "after remount", STATUS_VOLUME_DISMOUNTED);
        CheckUpdates(File, "after remount", STATUS_VOLUME_DISMOUNTED);
        CheckInformation(Directory, TRUE, "after remount", STATUS_VOLUME_DISMOUNTED);
        ok(ReadFile(Fresh, Data, 2, &Bytes, NULL) && Bytes == 2 && Data[0] == 'N' && Data[1] == 0,
           "Unexpected contents after remount\n");
        CheckEaValue(Fresh, "after remount", STATUS_SUCCESS);
        CheckUpdates(Fresh, "new handle", STATUS_SUCCESS);
        CloseHandle(Fresh);
    }
Close:
    if (Volume != INVALID_HANDLE_VALUE)
        CloseHandle(Volume);
    if (Directory != INVALID_HANDLE_VALUE)
        CloseHandle(Directory);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(DeleteFileW(Path), "Deleting test file failed with %lu\n", GetLastError());
}

START_TEST(FreeClusters)
{
    WCHAR Path[MAX_PATH];
    FILE_STANDARD_INFO Standard;
    ULONGLONG Before, Grown, Shrunk, Remounted;
    LARGE_INTEGER Position;
    DWORD Written;
    BYTE Marker = 0xa5;
    ULONG ClusterBytes;
    HANDLE File, Reader;

    if (!FindTestVolume())
    {
        skip("no NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%sFreeClusters.bin", VolumeRoot);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Before = FreeClusters(&ClusterBytes);
    ok(SetAllocation(File, (LONGLONG)TEST_CLUSTERS * ClusterBytes), "growing the allocation failed: %lu\n", GetLastError());
    ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)),
       "FileStandardInfo failed: %lu\n", GetLastError());
    Grown = FreeClusters(NULL);
    ok(Before - Grown == (ULONGLONG)Standard.AllocationSize.QuadPart / ClusterBytes,
       "free clusters went from %I64u to %I64u for %I64u allocated bytes\n",
       Before, Grown, Standard.AllocationSize.QuadPart);

    Position.QuadPart = ClusterBytes + 2;
    ok(SetFilePointerEx(File, Position, NULL, FILE_BEGIN) && WriteFile(File, &Marker, 1, &Written, NULL) && Written == 1,
       "growing EOF within reserved space failed: %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "flushing reserved file failed: %lu\n", GetLastError());
    ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)),
       "querying grown file failed: %lu\n", GetLastError());
    ok(Standard.EndOfFile.QuadPart == Position.QuadPart + 1, "EOF %I64d\n", Standard.EndOfFile.QuadPart);
    ok(Standard.AllocationSize.QuadPart == (LONGLONG)TEST_CLUSTERS * ClusterBytes,
       "growing EOF trimmed the reserved allocation to %I64d bytes\n", Standard.AllocationSize.QuadPart);
    ok(FreeClusters(NULL) == Grown, "growing EOF released reserved clusters\n");

    Reader = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Reader != INVALID_HANDLE_VALUE, "opening a second handle failed: %lu\n", GetLastError());
    CloseHandle(File);
    if (Reader != INVALID_HANDLE_VALUE)
    {
        ok(GetFileInformationByHandleEx(Reader, FileStandardInfo, &Standard, sizeof(Standard)) &&
           Standard.AllocationSize.QuadPart == (LONGLONG)TEST_CLUSTERS * ClusterBytes,
           "first close trimmed the reservation\n");
        CloseHandle(Reader);
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "reopening reserved file failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return;
    }
    ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)) &&
       Standard.AllocationSize.QuadPart == 2 * (LONGLONG)ClusterBytes && Standard.EndOfFile.QuadPart == Position.QuadPart + 1,
       "after last close allocation %I64d, EOF %I64d\n", Standard.AllocationSize.QuadPart, Standard.EndOfFile.QuadPart);
    Marker = 0;
    ok(SetFilePointerEx(File, Position, NULL, FILE_BEGIN) && ReadFile(File, &Marker, 1, &Written, NULL) &&
       Written == 1 && Marker == 0xa5, "last close lost the written byte\n");

    ok(SetAllocation(File, 0), "releasing the allocation failed: %lu\n", GetLastError());
    Shrunk = FreeClusters(NULL);
    ok(Shrunk == Before, "free clusters are %I64u after the release, %I64u before the growth\n", Shrunk, Before);
    CloseHandle(File);

    Before = FreeClusters(NULL);
    if (!Remount())
    {
        skip("the test volume could not be dismounted: %lu\n", GetLastError());
        return;
    }
    Remounted = FreeClusters(NULL);
    ok(Remounted == Before, "a fresh count found %I64u free clusters, the volume reported %I64u\n", Remounted, Before);
}

#define DISMOUNT_WRITE_LENGTH (1024 * 1024)
#define DISMOUNT_WAIT_MS 10000

static BOOL
FinishOverlapped(HANDLE File, OVERLAPPED *Io, PDWORD Bytes)
{
    *Bytes = 0;
    if (WaitForSingleObject(Io->hEvent, DISMOUNT_WAIT_MS) != WAIT_OBJECT_0)
    {
        SetLastError(ERROR_TIMEOUT);
        return FALSE;
    }
    return GetOverlappedResult(File, Io, Bytes, FALSE);
}

static VOID
CheckDismountedData(PCWSTR Path, PUCHAR Data)
{
    HANDLE File;
    DWORD Bytes;
    DWORD i;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
    ok(File != INVALID_HANDLE_VALUE, "reopening flushed file failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    memset(Data, 0, DISMOUNT_WRITE_LENGTH);
    if (ReadFile(File, Data, DISMOUNT_WRITE_LENGTH, &Bytes, NULL) && Bytes == DISMOUNT_WRITE_LENGTH)
    {
        for (i = 0; i < DISMOUNT_WRITE_LENGTH && Data[i] == 0x39; ++i) {}
        ok(i == DISMOUNT_WRITE_LENGTH, "dismount lost data at byte %lu\n", i);
    }
    else
    {
        ok(FALSE, "short read after dismount: %lu bytes, error %lu\n", Bytes, GetLastError());
    }
    CloseHandle(File);
}

static BOOL
WriteAcrossDismount(HANDLE Volume, HANDLE File, OVERLAPPED *Io, PUCHAR Data)
{
    BOOL Submitted;
    BOOL Dismounted;
    DWORD Error;
    DWORD Bytes;

    if (!SetAllocation(File, DISMOUNT_WRITE_LENGTH))
    {
        ok(FALSE, "reserving write space failed: %lu\n", GetLastError());
        return FALSE;
    }
    memset(Data, 0x39, DISMOUNT_WRITE_LENGTH);
    Submitted = WriteFile(File, Data, DISMOUNT_WRITE_LENGTH, &Bytes, Io);
    Error = Submitted ? ERROR_SUCCESS : GetLastError();
    ok(Submitted || Error == ERROR_IO_PENDING, "submitting write failed: %lu\n", Error);
    if (!Submitted && Error != ERROR_IO_PENDING)
        return FALSE;
    Dismounted = DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Bytes, NULL);
    ok(Dismounted, "dismount failed: %lu\n", GetLastError());
    Submitted = FinishOverlapped(File, Io, &Bytes);
    ok(Submitted && Bytes == DISMOUNT_WRITE_LENGTH, "pending write completed with %lu bytes, error %lu\n", Bytes,
       GetLastError());
    if (!Dismounted || !Submitted)
        return FALSE;
    ResetEvent(Io->hEvent);
    Data[0] = 0x70;
    Submitted = WriteFile(File, Data, 4096, &Bytes, Io);
    if (!Submitted && GetLastError() == ERROR_IO_PENDING)
        Submitted = FinishOverlapped(File, Io, &Bytes);
    ok(!Submitted, "old handle wrote through a dismounted volume\n");
    return TRUE;
}

static VOID
TestDismountWrite(_In_ HANDLE Volume, _In_ PCWSTR Path)
{
    OVERLAPPED Io = {0};
    HANDLE File;
    PUCHAR Data;
    BOOL Written = FALSE;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED, NULL);
    Data = VirtualAlloc(NULL, DISMOUNT_WRITE_LENGTH, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Io.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(File != INVALID_HANDLE_VALUE && Data && Io.hEvent, "setting up overlapped write failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE && Data && Io.hEvent)
        Written = WriteAcrossDismount(Volume, File, &Io, Data);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    CloseHandle(Volume);
    if (Written)
        CheckDismountedData(Path, Data);
    if (Io.hEvent)
        CloseHandle(Io.hEvent);
    if (Data)
        VirtualFree(Data, 0, MEM_RELEASE);
}

START_TEST(DismountWrite)
{
    WCHAR Path[MAX_PATH];
    HANDLE Volume;

    if (!FindTestVolume())
    {
        skip("no NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }
    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    if (Volume == INVALID_HANDLE_VALUE)
    {
        skip("opening test volume failed: %lu\n", GetLastError());
        return;
    }
    if (!GetTempFileNameW(VolumeRoot, L"dis", 0, Path))
    {
        ok(FALSE, "creating test file failed: %lu\n", GetLastError());
        CloseHandle(Volume);
        return;
    }
    TestDismountWrite(Volume, Path);
    DeleteFileW(Path);
}

#define REMOUNT_LENGTH 4096

static BOOL
FillFile(_In_ HANDLE File, _In_ BYTE Value)
{
    BYTE Data[REMOUNT_LENGTH];
    DWORD Bytes;

    memset(Data, Value, sizeof(Data));
    return SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 &&
           WriteFile(File, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data);
}

static ULONG
CountByte(_In_ HANDLE File, _In_ BYTE Value)
{
    BYTE Data[REMOUNT_LENGTH];
    DWORD Bytes = 0;
    ULONG Count = 0, Index;

    if (SetFilePointer(File, 0, NULL, FILE_BEGIN) != 0 || !ReadFile(File, Data, sizeof(Data), &Bytes, NULL))
        return 0;
    for (Index = 0; Index < Bytes; Index++)
        Count += (Data[Index] == Value);
    return Count;
}

START_TEST(DismountRemountWrite)
{
    WCHAR Path[MAX_PATH];
    HANDLE Volume, File, Fresh;
    BYTE Data[16];
    DWORD Bytes, Error;
    BOOL Dismounted, Done;

    if (!FindTestVolume())
    {
        skip("no NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }
    if (!GetTempFileNameW(VolumeRoot, L"rmt", 0, Path))
    {
        ok(FALSE, "creating test file failed: %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "opening test file failed: %lu\n", GetLastError());
    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "opening test volume failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE || Volume == INVALID_HANDLE_VALUE)
    {
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        if (Volume != INVALID_HANDLE_VALUE)
            CloseHandle(Volume);
        DeleteFileW(Path);
        return;
    }
    ok(FillFile(File, 0x41), "writing the original data failed: %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "flushing the original data failed: %lu\n", GetLastError());

    Dismounted = DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Bytes, NULL);
    ok(Dismounted, "dismount failed: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Fresh = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    Error = GetLastError();
    ok(Fresh == INVALID_HANDLE_VALUE, "the volume was mounted again while the dismounting handle was open\n");
    ok(Error == ERROR_NOT_READY, "opening the file before the dismounting handle closed failed with %lu\n", Error);
    if (Fresh != INVALID_HANDLE_VALUE)
        CloseHandle(Fresh);
    CloseHandle(Volume);

    Fresh = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Fresh != INVALID_HANDLE_VALUE, "opening the file on the remounted volume failed: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Done = FillFile(File, 0x42);
    Error = GetLastError();
    ok(!Done, "old handle wrote to the remounted volume\n");
    ok(Error == ERROR_NOT_READY, "old handle write failed with %lu\n", Error);
    SetLastError(0xdeadbeef);
    Done = SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && ReadFile(File, Data, sizeof(Data), &Bytes, NULL);
    Error = GetLastError();
    ok(!Done, "old handle read from the remounted volume\n");
    ok(Error == ERROR_NOT_READY, "old handle read failed with %lu\n", Error);

    if (Fresh != INVALID_HANDLE_VALUE)
    {
        ok(CountByte(Fresh, 0x41) == REMOUNT_LENGTH, "the remounted volume lost the original data\n");
        ok(CountByte(Fresh, 0x42) == 0, "the old handle's data reached the remounted volume\n");
        CloseHandle(Fresh);
    }
    CloseHandle(File);
    ok(DeleteFileW(Path), "deleting test file failed: %lu\n", GetLastError());
}

static BOOL
RetryDismount(HANDLE Volume, HANDLE File)
{
    NTSTATUS Status;
    BOOL Written;

    Status = VolumeControl(Volume, FSCTL_IS_VOLUME_MOUNTED);
    ok(Status == STATUS_SUCCESS, "Mount query after failed dismount returned %08lx\n", Status);
    ok(CountByte(File, 0xd1) == REMOUNT_LENGTH, "The original data changed after the failed dismount\n");
    Written = FillFile(File, 0xd2);
    ok(Written, "Write on the original handle failed: %lu\n", GetLastError());
    if (!Written)
        return FALSE;
    ok(CountByte(File, 0xd2) == REMOUNT_LENGTH, "Readback on the original handle failed\n");

    Status = VolumeControl(Volume, FSCTL_DISMOUNT_VOLUME);
    ok(Status == STATUS_SUCCESS, "Dismount retry returned %08lx\n", Status);
    return Status == STATUS_SUCCESS;
}

START_TEST(DismountFlushRetry)
{
    WCHAR Enabled[2], Path[MAX_PATH];
    HANDLE Volume, File;
    NTSTATUS Status, Expected;
    BOOL Written;
    BYTE Value = 0xd1;

    if (GetEnvironmentVariableW(L"NTFS_FLUSH_RETRY", Enabled, ARRAYSIZE(Enabled)) != 1 ||
        Enabled[0] != L'1')
    {
        skip("Requires NTFS_FLUSH_RETRY=1 and a disposable NTFSTEST volume with flush fault injection.\n");
        return;
    }
    if (!FindTestVolume())
    {
        ok(FALSE, "No NTFS volume labelled NTFSTEST for flush fault injection\n");
        return;
    }

    if (!GetTempFileNameW(VolumeRoot, L"rty", 0, Path))
    {
        ok(FALSE, "Creating the test file failed: %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening the test file failed: %lu\n", GetLastError());
    Volume = CreateFileW(VolumeDevice, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "Opening the test volume failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE || Volume == INVALID_HANDLE_VALUE)
        goto Cleanup;

    Written = FillFile(File, Value);
    ok(Written, "Initial write failed: %lu\n", GetLastError());
    if (!Written)
        goto Cleanup;
    /* Windows 11 completed the dismount despite the media error on the test disk. */
    Expected = IsReactOS() ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
    Status = VolumeControl(Volume, FSCTL_DISMOUNT_VOLUME);
    trace("Dismount with a failing media flush returned %08lx\n", Status);
    ok(Status == Expected, "Expected %08lx, got %08lx\n", Expected, Status);
    if (Status != Expected)
        goto Cleanup;
    if (Status == STATUS_IO_DEVICE_ERROR)
    {
        if (!RetryDismount(Volume, File))
            goto Cleanup;
        Value = 0xd2;
    }
    Status = VolumeControl(Volume, FSCTL_IS_VOLUME_MOUNTED);
    ok(Status == STATUS_VOLUME_DISMOUNTED, "Mount query after dismount returned %08lx\n", Status);
    CloseHandle(File);
    CloseHandle(Volume);
    Volume = INVALID_HANDLE_VALUE;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Reopening after dismount failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        ok(CountByte(File, Value) == REMOUNT_LENGTH, "The remounted file lost the last write\n");

Cleanup:
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Volume != INVALID_HANDLE_VALUE)
        CloseHandle(Volume);
    ok(DeleteFileW(Path), "Deleting the test file failed: %lu\n", GetLastError());
}

static BOOL
SignalRemovalReady(_In_ PCWSTR ControlPath)
{
    HANDLE Control;
    DWORD Bytes;
    BYTE Marker = '1';
    BOOL Written;

    Control = CreateFileW(ControlPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, NULL);
    if (Control == INVALID_HANDLE_VALUE)
        return FALSE;
    Written = WriteFile(Control, &Marker, sizeof(Marker), &Bytes, NULL) &&
              Bytes == sizeof(Marker) && FlushFileBuffers(Control);
    CloseHandle(Control);
    return Written;
}

START_TEST(SurpriseRemovalWrite)
{
    WCHAR ControlPath[MAX_PATH], Path[MAX_PATH];
    HANDLE File, Volume = INVALID_HANDLE_VALUE;
    DWORD Length, Bytes, Error, Attempt;
    BYTE Block[4096] = {0x41};
    BOOL Ready, Done, Removed = FALSE;

    Length = GetEnvironmentVariableW(L"NTFS_REMOVE_CONTROL", ControlPath, ARRAYSIZE(ControlPath));
    if (!Length || Length >= ARRAYSIZE(ControlPath) || !FindTestVolume())
    {
        skip("Requires a disposable NTFSTEST volume and an external removal controller.\n");
        return;
    }
    if (Length < 3 || ControlPath[1] != L':' || ControlPath[2] != L'\\' || !_wcsnicmp(ControlPath, VolumeRoot, 2))
    {
        skip("NTFS_REMOVE_CONTROL must name an existing control file on a separate drive.\n");
        return;
    }

    if (!GetTempFileNameW(VolumeRoot, L"rmv", 0, Path))
    {
        ok(0, "Creating the test file failed: %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        ok(0, "Opening the test file failed: %lu\n", GetLastError());
        DeleteFileW(Path);
        return;
    }
    Ready = WriteFile(File, Block, sizeof(Block), &Bytes, NULL) && Bytes == sizeof(Block) &&
            FlushFileBuffers(File) && SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0;
    ok(Ready, "Priming the cached file failed: %lu\n", GetLastError());
    if (!Ready)
        goto Cleanup;

    Volume = CreateFileW(VolumeDevice, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    Ready = Volume != INVALID_HANDLE_VALUE &&
            DeviceIoControl(Volume, FSCTL_IS_VOLUME_MOUNTED, NULL, 0, NULL, 0, &Bytes, NULL);
    ok(Ready, "Initial mount query failed: %lu\n", GetLastError());
    if (!Ready)
        goto Cleanup;

    Ready = SignalRemovalReady(ControlPath);
    ok(Ready, "Signalling removal readiness failed: %lu\n", GetLastError());
    if (!Ready)
        goto Cleanup;
    trace("Waiting for the test volume to disappear\n");
    for (Attempt = 0; Attempt < 300; ++Attempt)
    {
        if (!DeviceIoControl(Volume, FSCTL_IS_VOLUME_MOUNTED, NULL, 0, NULL, 0, &Bytes, NULL))
        {
            Error = GetLastError();
            trace("Mount query after removal returned %lu\n", Error);
            Removed = Error == ERROR_NOT_READY || Error == ERROR_DEVICE_NOT_CONNECTED;
            break;
        }
        Sleep(100);
    }
    ok(Removed, "Driver did not confirm volume removal.\n");
    if (Removed)
    {
        Block[0] = 0x42;
        Bytes = 0;
        SetLastError(ERROR_SUCCESS);
        Done = WriteFile(File, Block, sizeof(Block), &Bytes, NULL);
        Error = GetLastError();
        trace("Buffered write returned %d, error %lu, bytes %lu\n", Done, Error, Bytes);
        ok(!Done, "Old handle write after removal succeeded, %lu bytes, error %lu\n", Bytes, Error);
        ok(Bytes == 0, "Old handle write after removal reported %lu bytes\n", Bytes);
        ok(Error == ERROR_NOT_READY, "Old handle write after removal failed with error %lu, expected %lu\n",
           Error, (DWORD)ERROR_NOT_READY);
    }
Cleanup:
    if (Volume != INVALID_HANDLE_VALUE)
        CloseHandle(Volume);
    CloseHandle(File);
    if (!Removed)
        DeleteFileW(Path);
}
