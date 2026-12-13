/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that mounting an NTFS volume never lets its transaction logs reach files outside it
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include "isotest.h"

#define TXF_DISK_SIZE (64ULL * 1024 * 1024)
#define TXF_PARTITION_OFFSET (1024 * 1024)
#define TXF_LOG_SIGNATURE 0x474F4C54
#define TXF_LOG_HEADER_SIZE 512
#define TXF_LOG_COMMITTED 2
#define TXF_KIND_DELETED 2
#define TXF_VICTIM_TEXT "victim"

typedef BOOLEAN (NTAPI *PTXF_FMIFS_CALLBACK)(ULONG Command, ULONG SubAction, PVOID ActionInfo);
typedef VOID (NTAPI *PTXF_FORMAT_EX)(PWCHAR DriveRoot, ULONG MediaFlag, PWCHAR Format, PWCHAR Label, BOOLEAN QuickFormat,
                                     ULONG ClusterSize, PTXF_FMIFS_CALLBACK Callback);
typedef ULONG (NTAPI *PTXF_CRC32)(ULONG, const UCHAR *, ULONG);

typedef struct _TXF_REPARSE
{
    ULONG ReparseTag;
    USHORT ReparseDataLength;
    USHORT Reserved;
    USHORT SubstituteNameOffset;
    USHORT SubstituteNameLength;
    USHORT PrintNameOffset;
    USHORT PrintNameLength;
    WCHAR PathBuffer[MAX_PATH * 2];
} TXF_REPARSE;

typedef struct _TXF_LOG_HEADER
{
    ULONG Signature;
    ULONG Version;
    ULONG State;
    ULONG Count;
    ULONG RecordBytes;
    ULONG Checksum;
} TXF_LOG_HEADER;

typedef struct _TXF_LOG_RECORD
{
    ULONG Kind;
    ULONG Directory;
    ULONGLONG Identity;
    USHORT NameLength;
    USHORT SourceLength;
    USHORT PhysicalLength;
    USHORT Reserved;
} TXF_LOG_RECORD;

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED,
                                          PHANDLE);
static const GUID VendorMicrosoft = { 0xEC984AEC, 0xA0F9, 0x47E9, { 0x90, 0x1F, 0x71, 0x41, 0x5A, 0x66, 0x34, 0x5B } };
static BOOLEAN FormatSucceeded;

static BOOLEAN NTAPI FormatCallback(ULONG Command, ULONG SubAction, PVOID ActionInfo)
{
    if (Command == 11 && ActionInfo)
        FormatSucceeded = *(PBOOLEAN)ActionInfo;
    return TRUE;
}

static WCHAR FindLetter(ULONG DiskNumber)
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
            Found = DeviceIoControl(Handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Returned,
                                    NULL) &&
                    Number.DeviceType == FILE_DEVICE_DISK && Number.DeviceNumber == DiskNumber;
            CloseHandle(Handle);
            if (Found)
                return Letter;
        }
        Sleep(50);
    }
    return 0;
}

static BOOL Partition(PCWSTR Device)
{
    struct
    {
        DRIVE_LAYOUT_INFORMATION_EX Layout;
        PARTITION_INFORMATION_EX Extra[3];
    } Layout;
    CREATE_DISK Create;
    DWORD Returned;
    HANDLE Disk;
    ULONG Index;
    BOOL Ret;

    Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Disk != INVALID_HANDLE_VALUE, "open the disk: error %lu\n", GetLastError());
    if (Disk == INVALID_HANDLE_VALUE)
        return FALSE;

    memset(&Create, 0, sizeof(Create));
    Create.PartitionStyle = PARTITION_STYLE_MBR;
    Create.Mbr.Signature = 0x4C4E5458;
    Ret = DeviceIoControl(Disk, IOCTL_DISK_CREATE_DISK, &Create, sizeof(Create), NULL, 0, &Returned, NULL);
    ok(Ret, "create disk: error %lu\n", GetLastError());

    memset(&Layout, 0, sizeof(Layout));
    Layout.Layout.PartitionStyle = PARTITION_STYLE_MBR;
    Layout.Layout.PartitionCount = 4;
    Layout.Layout.Mbr.Signature = 0x4C4E5458;
    Layout.Layout.PartitionEntry[0].PartitionStyle = PARTITION_STYLE_MBR;
    Layout.Layout.PartitionEntry[0].StartingOffset.QuadPart = TXF_PARTITION_OFFSET;
    Layout.Layout.PartitionEntry[0].PartitionLength.QuadPart = TXF_DISK_SIZE - 2 * TXF_PARTITION_OFFSET;
    Layout.Layout.PartitionEntry[0].PartitionNumber = 1;
    Layout.Layout.PartitionEntry[0].RewritePartition = TRUE;
    Layout.Layout.PartitionEntry[0].Mbr.PartitionType = PARTITION_IFS;
    Layout.Layout.PartitionEntry[0].Mbr.RecognizedPartition = TRUE;
    Layout.Layout.PartitionEntry[0].Mbr.HiddenSectors = TXF_PARTITION_OFFSET / 512;
    for (Index = 1; Index < 4; Index++)
    {
        Layout.Layout.PartitionEntry[Index].PartitionStyle = PARTITION_STYLE_MBR;
        Layout.Layout.PartitionEntry[Index].RewritePartition = TRUE;
    }
    if (Ret)
    {
        Ret = DeviceIoControl(Disk, IOCTL_DISK_SET_DRIVE_LAYOUT_EX, &Layout, sizeof(Layout), NULL, 0, &Returned, NULL);
        ok(Ret, "set layout: error %lu\n", GetLastError());
    }
    DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Returned, NULL);
    CloseHandle(Disk);
    return Ret;
}

static BOOL MakeJunction(PCWSTR Link, PCWSTR Target)
{
    TXF_REPARSE Reparse;
    WCHAR Substitute[MAX_PATH];
    USHORT SubstituteBytes, PrintBytes;
    DWORD Returned;
    HANDLE Directory;
    BOOL Ret;

    if (!CreateDirectoryW(Link, NULL))
        return FALSE;
    _snwprintf(Substitute, RTL_NUMBER_OF(Substitute), L"\\??\\%ls", Target);
    SubstituteBytes = (USHORT)(wcslen(Substitute) * sizeof(WCHAR));
    PrintBytes = (USHORT)(wcslen(Target) * sizeof(WCHAR));
    memset(&Reparse, 0, sizeof(Reparse));
    Reparse.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse.SubstituteNameOffset = 0;
    Reparse.SubstituteNameLength = SubstituteBytes;
    Reparse.PrintNameOffset = SubstituteBytes + sizeof(WCHAR);
    Reparse.PrintNameLength = PrintBytes;
    memcpy(Reparse.PathBuffer, Substitute, SubstituteBytes);
    memcpy((PUCHAR)Reparse.PathBuffer + Reparse.PrintNameOffset, Target, PrintBytes);
    Reparse.ReparseDataLength = (USHORT)(4 * sizeof(USHORT) + Reparse.PrintNameOffset + PrintBytes + sizeof(WCHAR));

    Directory = CreateFileW(Link, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (Directory == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = DeviceIoControl(Directory, FSCTL_SET_REPARSE_POINT, &Reparse,
                          FIELD_OFFSET(TXF_REPARSE, SubstituteNameOffset) + Reparse.ReparseDataLength, NULL, 0, &Returned,
                          NULL);
    CloseHandle(Directory);
    return Ret;
}

static ULONGLONG FileId(PCWSTR Path)
{
    BY_HANDLE_FILE_INFORMATION Information;
    HANDLE File;
    BOOL Ret;

    File = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 0;
    Ret = GetFileInformationByHandle(File, &Information);
    CloseHandle(File);
    return Ret ? ((ULONGLONG)Information.nFileIndexHigh << 32) | Information.nFileIndexLow : 0;
}

static BOOL WriteLog(PCWSTR Path, PCWSTR Name, ULONGLONG Identity)
{
    UCHAR Log[TXF_LOG_HEADER_SIZE + 256];
    TXF_LOG_HEADER *Header = (TXF_LOG_HEADER *)Log;
    TXF_LOG_RECORD *Record = (TXF_LOG_RECORD *)(Log + TXF_LOG_HEADER_SIZE);
    PTXF_CRC32 pCrc32 = (PTXF_CRC32)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlComputeCrc32");
    USHORT NameBytes = (USHORT)(wcslen(Name) * sizeof(WCHAR));
    ULONG RecordBytes = (sizeof(*Record) + NameBytes + 7) & ~7UL;
    DWORD Written;
    HANDLE File;
    BOOL Ret;

    if (pCrc32 == NULL || TXF_LOG_HEADER_SIZE + RecordBytes > sizeof(Log))
        return FALSE;
    memset(Log, 0, sizeof(Log));
    Record->Kind = TXF_KIND_DELETED;
    Record->Identity = Identity;
    Record->NameLength = NameBytes;
    memcpy(Record + 1, Name, NameBytes);
    Header->Signature = TXF_LOG_SIGNATURE;
    Header->Version = 1;
    Header->State = TXF_LOG_COMMITTED;
    Header->Count = 1;
    Header->RecordBytes = RecordBytes;
    Header->Checksum = pCrc32(0, Log + TXF_LOG_HEADER_SIZE, RecordBytes);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Log, TXF_LOG_HEADER_SIZE + RecordBytes, &Written, NULL) &&
          Written == TXF_LOG_HEADER_SIZE + RecordBytes;
    CloseHandle(File);
    return Ret;
}

static BOOL Remount(WCHAR Letter)
{
    WCHAR Volume[] = L"\\\\.\\A:";
    DWORD Returned;
    HANDLE Handle;
    BOOL Ret;

    Volume[4] = Letter;
    Handle = CreateFileW(Volume, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = DeviceIoControl(Handle, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL) &&
          DeviceIoControl(Handle, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Ret;
}

static BOOL ReadsVictim(PCWSTR Path)
{
    CHAR Buffer[16] = { 0 };
    DWORD Read = 0;
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Buffer, sizeof(Buffer) - 1, &Read, NULL);
    CloseHandle(File);
    return Read == strlen(TXF_VICTIM_TEXT) && !memcmp(Buffer, TXF_VICTIM_TEXT, Read);
}

static VOID TestReplay(WCHAR Letter)
{
    WCHAR Outside[MAX_PATH], Victim[MAX_PATH], Link[] = L"A:\\j", Staging[] = L"A:\\$Extend\\$TxfStaging",
          LogPath[] = L"A:\\$Extend\\$TxfStaging\\1.log", Probe[] = L"A:\\probe.txt";
    ULONGLONG Identity;
    DWORD Written;
    HANDLE File;
    BOOL Planted;

    Link[0] = Staging[0] = LogPath[0] = Probe[0] = Letter;
    GetTempPathW(MAX_PATH, Outside);
    lstrcatW(Outside, L"lnttxfoutside");
    _snwprintf(Victim, RTL_NUMBER_OF(Victim), L"%ls\\victim.txt", Outside);
    CreateDirectoryW(Outside, NULL);
    File = CreateFileW(Victim, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create the outside file: error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, TXF_VICTIM_TEXT, (DWORD)strlen(TXF_VICTIM_TEXT), &Written, NULL);
    CloseHandle(File);
    Identity = FileId(Victim);
    ok(Identity != 0, "no file id for the outside file: error %lu\n", GetLastError());

    ok(MakeJunction(Link, Outside), "junction to the outside directory: error %lu\n", GetLastError());
    CreateDirectoryW(Staging, NULL);
    Planted = WriteLog(LogPath, L"\\j\\victim.txt", Identity);
    trace("log planted: %d (error %lu)\n", Planted, GetLastError());

    ok(Remount(Letter), "dismount: error %lu\n", GetLastError());
    File = CreateFileW(Probe, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create a file on the remounted volume: error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    ok(ReadsVictim(Victim), "mounting the volume removed or changed a file outside it\n");
    trace("log left: %d\n", GetFileAttributesW(LogPath) != INVALID_FILE_ATTRIBUTES);
    RemoveDirectoryW(Link);
    DeleteFileW(Victim);
    RemoveDirectoryW(Outside);
}

START_TEST(TxfReplayMount)
{
    WCHAR Path[MAX_PATH], Device[MAX_PATH], Root[] = L"A:\\";
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    PTXF_FORMAT_EX pFormatEx;
    ULONG Size, Number;
    HMODULE Fmifs;
    HANDLE Handle;
    WCHAR Letter;
    DWORD Error;

    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    pCreateVirtualDisk = (void *)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    Fmifs = LoadLibraryW(L"fmifs.dll");
    pFormatEx = Fmifs ? (PTXF_FORMAT_EX)GetProcAddress(Fmifs, "FormatEx") : NULL;
    ok(pCreateVirtualDisk != NULL && pFormatEx != NULL, "CreateVirtualDisk or FormatEx is missing\n");
    if (!pCreateVirtualDisk || !pFormatEx)
        return;

    GetTempPathW(MAX_PATH, Path);
    lstrcatW(Path, L"lnttxfreplay.vhd");
    DeleteFileW(Path);
    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    Type.VendorId = VendorMicrosoft;
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.MaximumSize = TXF_DISK_SIZE;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters,
                               NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "create: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Error = pAttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach: got %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Device);
        Error = pGetVirtualDiskPhysicalPath(Handle, &Size, Device);
        ok(Error == ERROR_SUCCESS, "physical path: got %lu\n", Error);
        if (Error == ERROR_SUCCESS && Partition(Device))
        {
            Number = wcstoul(Device + 17, NULL, 10);
            Letter = FindLetter(Number);
            ok(Letter != 0, "no drive letter for the partition\n");
            if (Letter)
            {
                Root[0] = Letter;
                FormatSucceeded = FALSE;
                pFormatEx(Root, 0xC, L"NTFS", L"LNTTXF", TRUE, 0, FormatCallback);
                ok(FormatSucceeded, "formatting %ls failed\n", Root);
                if (FormatSucceeded)
                    TestReplay(Letter);
            }
        }
        pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        WaitDevice(Device, FALSE);
    }
    CloseHandle(Handle);
    DeleteFileW(Path);
}
