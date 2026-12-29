/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     End-to-end probes of the Setup disk path on blank test disks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "libernt.h"
#include <ntddstor.h>
#include <fslib/volresize.h>
#include <ndk/cmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/setypes.h>
#include <objbase.h>
#include <sddl.h>

#define SELFTEST_MEGABYTE       (1024ULL * 1024ULL)
#define SELFTEST_GIGABYTE       (1024ULL * SELFTEST_MEGABYTE)
#define SELFTEST_PATTERN_SIZE   (8 * 1024 * 1024)
#define SELFTEST_MAX_DISKS      2
#define SELFTEST_BOOT_ORDER_MAX 128

typedef struct _SELFTEST_CONTEXT
{
    PSETUPDATA SetupData;
    PPARTLIST List;
    ULONG Failures;
    ULONG Passes;
    HANDLE LogFile;
    PVOLENTRY SystemVolume;
    PVOLENTRY InstallVolume;
} SELFTEST_CONTEXT, *PSELFTEST_CONTEXT;

static ULONG SelfTestVolumesInUse;

static const GUID SelfTestEfiGuid =
{ 0xC12A7328, 0xF81F, 0x11D2, { 0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B } };
static const GUID SelfTestMsrGuid =
{ 0xE3C9E316, 0x0B5C, 0x4DB8, { 0x81, 0x7D, 0xF9, 0x2D, 0xF0, 0x02, 0x15, 0xAE } };
static const GUID SelfTestBasicDataGuid =
{ 0xEBD0A0A2, 0xB9E5, 0x4433, { 0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7 } };
static const GUID SelfTestRecoveryGuid =
{ 0xDE94BBA4, 0x06D1, 0x4D40, { 0xA1, 0x6A, 0xBF, 0xD5, 0x01, 0x79, 0xD6, 0xAC } };

static VOID
SelfTestLog(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PCWSTR Format,
    ...)
{
    WCHAR Line[512];
    CHAR Ansi[512];
    va_list Args;
    DWORD Written;
    int Length;

    va_start(Args, Format);
    StringCchVPrintfW(Line, ARRAYSIZE(Line), Format, Args);
    va_end(Args);
    StringCchCatW(Line, ARRAYSIZE(Line), L"\n");

    OutputDebugStringW(Line);
    if (Context->LogFile != INVALID_HANDLE_VALUE)
    {
        Length = WideCharToMultiByte(CP_ACP, 0, Line, -1, Ansi, sizeof(Ansi), NULL, NULL);
        if (Length > 1)
            WriteFile(Context->LogFile, Ansi, Length - 1, &Written, NULL);
    }
}

static BOOLEAN
SelfTestCheck(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ BOOLEAN Condition,
    _In_ PCWSTR Probe,
    _In_ PCWSTR Format,
    ...)
{
    WCHAR Detail[384];
    va_list Args;

    va_start(Args, Format);
    StringCchVPrintfW(Detail, ARRAYSIZE(Detail), Format, Args);
    va_end(Args);

    SelfTestLog(Context, L"SETUPTEST %s %s %s", Condition ? L"PASS" : L"FAIL", Probe, Detail);
    if (Condition)
        Context->Passes++;
    else
        Context->Failures++;
    return Condition;
}

static BOOLEAN
NTAPI
SelfTestChkdskCallback(
    _In_ CALLBACKCOMMAND Command,
    _In_ ULONG Modifier,
    _In_ PVOID Argument)
{
    if (Command == VOLUMEINUSE)
        SelfTestVolumesInUse++;
    return TRUE;
}

static FSVOL_OP
CALLBACK
SelfTestFsVolCallback(
    _In_opt_ PVOID Context,
    _In_ FSVOLNOTIFY FormatStatus,
    _In_ ULONG_PTR Param1,
    _In_ ULONG_PTR Param2)
{
    PSELFTEST_CONTEXT Test = (PSELFTEST_CONTEXT)Context;

    UNREFERENCED_PARAMETER(Param2);

    switch (FormatStatus)
    {
        case ChangeSystemPartition:
            return FSVOL_DOIT;

        case FSVOLNOTIFY_PARTITIONERROR:
            SelfTestLog(Test, L"SETUPTEST INFO partition error 0x%08lx", (ULONG)Param1);
            return FSVOL_ABORT;

        case FSVOLNOTIFY_STARTFORMAT:
        {
            PFORMAT_VOLUME_INFO FmtInfo = (PFORMAT_VOLUME_INFO)Param1;

            if (FmtInfo->Volume == Test->SystemVolume)
            {
                FmtInfo->FileSystemName = L"FAT32";
                FmtInfo->Label = L"System";
            }
            else if (FmtInfo->Volume == Test->InstallVolume)
            {
                FmtInfo->FileSystemName = L"NTFS";
                FmtInfo->Label = NULL;
            }
            else
            {
                return FSVOL_SKIP;
            }

            FmtInfo->MediaFlag = FMIFS_HARDDISK;
            FmtInfo->QuickFormat = TRUE;
            FmtInfo->ClusterSize = 0;
            FmtInfo->Callback = NULL;
            return FSVOL_DOIT;
        }

        case FSVOLNOTIFY_FORMATERROR:
        {
            PFORMAT_VOLUME_INFO FmtInfo = (PFORMAT_VOLUME_INFO)Param1;

            SelfTestLog(Test, L"SETUPTEST INFO format error 0x%08lx on %s",
                        FmtInfo->ErrorStatus, FmtInfo->Volume->Info.DeviceName);
            return FSVOL_ABORT;
        }

        case FSVOLNOTIFY_STARTCHECK:
        {
            PCHECK_VOLUME_INFO ChkInfo = (PCHECK_VOLUME_INFO)Param1;

            ChkInfo->FixErrors = TRUE;
            ChkInfo->Verbose = FALSE;
            ChkInfo->CheckOnlyIfDirty = TRUE;
            ChkInfo->ScanDrive = FALSE;
            ChkInfo->Callback = SelfTestChkdskCallback;
            return FSVOL_DOIT;
        }

        case FSVOLNOTIFY_CHECKERROR:
        {
            PCHECK_VOLUME_INFO ChkInfo = (PCHECK_VOLUME_INFO)Param1;

            SelfTestLog(Test, L"SETUPTEST INFO check error 0x%08lx on %s",
                        ChkInfo->ErrorStatus, ChkInfo->Volume->Info.DeviceName);
            return FSVOL_SKIP;
        }

        default:
            return FSVOL_DOIT;
    }
}

static PDISKENTRY
SelfTestFindDisk(
    _In_ PPARTLIST List,
    _In_ ULONG DiskNumber)
{
    PLIST_ENTRY Entry;
    PDISKENTRY DiskEntry;

    for (Entry = List->DiskListHead.Flink; Entry != &List->DiskListHead; Entry = Entry->Flink)
    {
        DiskEntry = CONTAINING_RECORD(Entry, DISKENTRY, ListEntry);
        if (DiskEntry->DiskNumber == DiskNumber)
            return DiskEntry;
    }

    return NULL;
}

static PPARTENTRY
SelfTestFirstFreeRegion(
    _In_ PDISKENTRY DiskEntry)
{
    PLIST_ENTRY Entry;
    PPARTENTRY PartEntry;

    for (Entry = DiskEntry->PrimaryPartListHead.Flink;
         Entry != &DiskEntry->PrimaryPartListHead;
         Entry = Entry->Flink)
    {
        PartEntry = CONTAINING_RECORD(Entry, PARTENTRY, ListEntry);
        if (!PartEntry->IsPartitioned)
            return PartEntry;
    }

    return NULL;
}

static BOOLEAN
SelfTestRefreshList(
    _In_ PSELFTEST_CONTEXT Context)
{
    if (Context->List)
        DestroyPartitionList(Context->List);

    Context->List = CreatePartitionList();
    Context->SetupData->PartitionList = Context->List;
    return (Context->List != NULL);
}

static PDRIVE_LAYOUT_INFORMATION_EX
SelfTestReadLayout(
    _In_ ULONG DiskNumber)
{
    WCHAR Path[64];
    HANDLE Disk;
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    DWORD Size = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry[128]);
    DWORD Returned;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\.\\PhysicalDrive%lu", DiskNumber);
    Disk = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Disk == INVALID_HANDLE_VALUE)
        return NULL;

    Layout = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Layout &&
        !DeviceIoControl(Disk, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, Layout, Size, &Returned, NULL))
    {
        HeapFree(GetProcessHeap(), 0, Layout);
        Layout = NULL;
    }

    CloseHandle(Disk);
    return Layout;
}

static ULONG
SelfTestCountType(
    _In_ PDRIVE_LAYOUT_INFORMATION_EX Layout,
    _In_ const GUID *Type,
    _Out_opt_ PPARTITION_INFORMATION_EX *First)
{
    ULONG Index;
    ULONG Count = 0;

    if (First)
        *First = NULL;

    for (Index = 0; Index < Layout->PartitionCount; Index++)
    {
        if (IsEqualGUID(&Layout->PartitionEntry[Index].Gpt.PartitionType, Type))
        {
            if (Count == 0 && First)
                *First = &Layout->PartitionEntry[Index];
            Count++;
        }
    }

    return Count;
}

static BOOLEAN
SelfTestGetFileSystem(
    _In_ PCWSTR DeviceName,
    _Out_writes_(cchName) PWSTR Name,
    _In_ DWORD cchName)
{
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION;
        WCHAR Buffer[MAX_PATH];
    } Attribute;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Path;
    WCHAR Root[MAX_PATH];
    HANDLE Handle;
    NTSTATUS Status;

    Name[0] = UNICODE_NULL;
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"%s\\", DeviceName);
    RtlInitUnicodeString(&Path, Root);
    InitializeObjectAttributes(&ObjectAttributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle, SYNCHRONIZE | FILE_READ_ATTRIBUTES, &ObjectAttributes, &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Status = NtQueryVolumeInformationFile(Handle, &IoStatusBlock, &Attribute, sizeof(Attribute),
                                          FileFsAttributeInformation);
    NtClose(Handle);
    if (!NT_SUCCESS(Status))
        return FALSE;

    StringCchCopyNW(Name, cchName, Attribute.FileSystemName, Attribute.FileSystemNameLength / sizeof(WCHAR));
    return TRUE;
}

static BOOLEAN
SelfTestVolumeIdle(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PCWSTR Probe,
    _In_ PCWSTR DeviceName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Path;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Attempt;

    RtlInitUnicodeString(&Path, DeviceName);
    InitializeObjectAttributes(&ObjectAttributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    for (Attempt = 0; Attempt < 8; Attempt++)
    {
        if (Attempt != 0)
            Sleep(1000);
        Status = NtOpenFile(&Handle, FILE_GENERIC_READ | FILE_GENERIC_WRITE, &ObjectAttributes, &IoStatusBlock,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
        if (NT_SUCCESS(Status))
        {
            Status = NtFsControlFile(Handle, NULL, NULL, NULL, &IoStatusBlock, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0);
            if (NT_SUCCESS(Status))
                NtFsControlFile(Handle, NULL, NULL, NULL, &IoStatusBlock, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0);
            NtClose(Handle);
        }
        if (NT_SUCCESS(Status))
            break;
    }
    return SelfTestCheck(Context, NT_SUCCESS(Status), Probe, L"%s lockable after %lu attempts 0x%08lx",
                         DeviceName, Attempt + 1, Status);
}

static BYTE
SelfTestPatternByte(
    _In_ ULONG Offset)
{
    return (BYTE)((Offset * 2654435761UL) >> 24);
}

static BOOLEAN
SelfTestWritePattern(
    _In_ PCWSTR DeviceName)
{
    WCHAR Path[MAX_PATH];
    PBYTE Buffer;
    HANDLE File;
    DWORD Written;
    ULONG Index;
    BOOL Ok;

    Buffer = HeapAlloc(GetProcessHeap(), 0, SELFTEST_PATTERN_SIZE);
    if (!Buffer)
        return FALSE;

    for (Index = 0; Index < SELFTEST_PATTERN_SIZE; Index++)
        Buffer[Index] = SelfTestPatternByte(Index);

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\?\\GLOBALROOT%s\\setuptest.bin", DeviceName);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_WRITE_THROUGH, NULL);
    Ok = (File != INVALID_HANDLE_VALUE);
    if (Ok)
    {
        Ok = WriteFile(File, Buffer, SELFTEST_PATTERN_SIZE, &Written, NULL) &&
             Written == SELFTEST_PATTERN_SIZE &&
             FlushFileBuffers(File);
        CloseHandle(File);
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return Ok;
}

static BOOLEAN
SelfTestVerifyPattern(
    _In_ PCWSTR DeviceName)
{
    WCHAR Path[MAX_PATH];
    PBYTE Buffer;
    HANDLE File;
    DWORD Read;
    ULONG Index;
    BOOL Ok;

    Buffer = HeapAlloc(GetProcessHeap(), 0, SELFTEST_PATTERN_SIZE);
    if (!Buffer)
        return FALSE;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\?\\GLOBALROOT%s\\setuptest.bin", DeviceName);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Ok = (File != INVALID_HANDLE_VALUE);
    if (Ok)
    {
        Ok = ReadFile(File, Buffer, SELFTEST_PATTERN_SIZE, &Read, NULL) && Read == SELFTEST_PATTERN_SIZE;
        CloseHandle(File);
    }

    for (Index = 0; Ok && Index < SELFTEST_PATTERN_SIZE; Index++)
    {
        if (Buffer[Index] != SelfTestPatternByte(Index))
            Ok = FALSE;
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return Ok;
}

static BOOLEAN
SelfTestQuery(
    _In_ PCWSTR DeviceName,
    _Out_ PVOLRESIZE_INFO Info)
{
    UNICODE_STRING Path;

    RtlInitUnicodeString(&Path, DeviceName);
    return NT_SUCCESS(VolResizeQuery(&Path, Info));
}

static BOOLEAN
SelfTestLayoutDisk(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ ULONG DiskNumber,
    _In_ BOOLEAN ExpectOwnEsp,
    _In_ PCWSTR Name,
    _Out_ PWSTR InstallDevice,
    _In_ SIZE_T cchInstallDevice,
    _Out_ PWSTR SystemDevice,
    _In_ SIZE_T cchSystemDevice)
{
    PDISKENTRY DiskEntry;
    PPARTENTRY Region;
    PPARTENTRY EfiPart = NULL;
    PPARTENTRY ReservedPart = NULL;
    PPARTENTRY SystemPart = NULL;
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    PPARTITION_INFORMATION_EX Esp, Msr, Data;
    WCHAR Probe[32];
    WCHAR FileSystem[MAX_PATH];
    ULONGLONG DiskBytes;
    BOOLEAN NeedsSystem;
    BOOLEAN Ok;

    InstallDevice[0] = UNICODE_NULL;
    SystemDevice[0] = UNICODE_NULL;

    if (!SelfTestRefreshList(Context))
        return SelfTestCheck(Context, FALSE, L"list", L"CreatePartitionList failed");

    DiskEntry = SelfTestFindDisk(Context->List, DiskNumber);
    Region = DiskEntry ? SelfTestFirstFreeRegion(DiskEntry) : NULL;
    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.region", Name);
    if (!SelfTestCheck(Context, Region != NULL && DiskEntry->DiskStyle == PARTITION_STYLE_GPT,
                       Probe, L"disk %lu style %lu", DiskNumber, DiskEntry ? (ULONG)DiskEntry->DiskStyle : 99))
    {
        return FALSE;
    }

    DiskBytes = DiskEntry->SectorCount.QuadPart * DiskEntry->BytesPerSector;
    NeedsSystem = GptDiskNeedsSystemPartitions(Region);
    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.needs", Name);
    SelfTestCheck(Context, NeedsSystem, Probe, L"GptDiskNeedsSystemPartitions %u", NeedsSystem);

    if (NeedsSystem &&
        (!CreateGptSystemPartitions(Context->List, &Region, &EfiPart, &ReservedPart) || !Region))
    {
        StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.system", Name);
        return SelfTestCheck(Context, FALSE, Probe, L"CreateGptSystemPartitions failed");
    }

    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.espplan", Name);
    SelfTestCheck(Context, (EfiPart != NULL) == ExpectOwnEsp, Probe,
                  L"ESP planned %u expected %u", EfiPart != NULL, ExpectOwnEsp);

    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.create", Name);
    if (!SelfTestCheck(Context, CreatePartition(Context->List, Region, 0, 0) && Region->Volume != NULL,
                       Probe, L"data partition"))
    {
        return FALSE;
    }

    Ok = InitSystemPartition(Context->List, Region, &SystemPart, SelfTestFsVolCallback, Context);
    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.sysinit", Name);
    if (!SelfTestCheck(Context, Ok && SystemPart != NULL && SystemPart->Volume != NULL, Probe,
                       L"InitSystemPartition disk %lu partition %lu",
                       SystemPart ? SystemPart->DiskEntry->DiskNumber : 0,
                       SystemPart ? SystemPart->OnDiskPartitionNumber : 0))
    {
        return FALSE;
    }

    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.sysdisk", Name);
    SelfTestCheck(Context,
                  ExpectOwnEsp ? (SystemPart == EfiPart) : (SystemPart->DiskEntry->DiskNumber != DiskNumber),
                  Probe, L"system partition on disk %lu", SystemPart->DiskEntry->DiskNumber);

    Context->SystemVolume = SystemPart->Volume;
    Context->InstallVolume = Region->Volume;
    SelfTestVolumesInUse = 0;
    Ok = FsVolCommitOpsQueue(Context->List, Context->SystemVolume, Context->InstallVolume,
                             SelfTestFsVolCallback, Context);
    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.commit", Name);
    if (!SelfTestCheck(Context, Ok, Probe, L"FsVolCommitOpsQueue"))
        return FALSE;
    SelfTestLog(Context, L"SETUPTEST INFO %s %lu volumes in use during checks", Probe, SelfTestVolumesInUse);

    StringCchCopyW(InstallDevice, cchInstallDevice, Context->InstallVolume->Info.DeviceName);
    StringCchCopyW(SystemDevice, cchSystemDevice, Context->SystemVolume->Info.DeviceName);

    Layout = SelfTestReadLayout(DiskNumber);
    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.layout", Name);
    if (!SelfTestCheck(Context, Layout != NULL && Layout->PartitionStyle == PARTITION_STYLE_GPT,
                       Probe, L"IOCTL_DISK_GET_DRIVE_LAYOUT_EX"))
    {
        if (Layout)
            HeapFree(GetProcessHeap(), 0, Layout);
        return FALSE;
    }

    SelfTestCheck(Context, SelfTestCountType(Layout, &SelfTestEfiGuid, &Esp) == (ExpectOwnEsp ? 1UL : 0UL),
                  Probe, L"ESP count %lu", SelfTestCountType(Layout, &SelfTestEfiGuid, NULL));
    SelfTestCheck(Context, SelfTestCountType(Layout, &SelfTestMsrGuid, &Msr) == 1,
                  Probe, L"MSR count %lu", SelfTestCountType(Layout, &SelfTestMsrGuid, NULL));
    SelfTestCheck(Context, SelfTestCountType(Layout, &SelfTestBasicDataGuid, &Data) == 1,
                  Probe, L"data count %lu", SelfTestCountType(Layout, &SelfTestBasicDataGuid, NULL));

    if (ExpectOwnEsp && Esp)
    {
        SelfTestCheck(Context,
                      Esp->StartingOffset.QuadPart == SELFTEST_MEGABYTE &&
                      Esp->PartitionLength.QuadPart == 100 * SELFTEST_MEGABYTE,
                      Probe, L"ESP at %I64u size %I64u",
                      Esp->StartingOffset.QuadPart, Esp->PartitionLength.QuadPart);
    }

    if (Msr)
    {
        SelfTestCheck(Context,
                      Msr->PartitionLength.QuadPart == 16 * SELFTEST_MEGABYTE &&
                      Msr->StartingOffset.QuadPart == (ExpectOwnEsp ? 101 : 1) * SELFTEST_MEGABYTE,
                      Probe, L"MSR at %I64u size %I64u",
                      Msr->StartingOffset.QuadPart, Msr->PartitionLength.QuadPart);
    }

    if (Data && Msr)
    {
        SelfTestCheck(Context,
                      Data->StartingOffset.QuadPart == Msr->StartingOffset.QuadPart + Msr->PartitionLength.QuadPart &&
                      Data->StartingOffset.QuadPart % SELFTEST_MEGABYTE == 0 &&
                      Data->StartingOffset.QuadPart + Data->PartitionLength.QuadPart + SELFTEST_MEGABYTE >= DiskBytes - 2 * SELFTEST_MEGABYTE,
                      Probe, L"data at %I64u size %I64u disk %I64u",
                      Data->StartingOffset.QuadPart, Data->PartitionLength.QuadPart, DiskBytes);
    }

    HeapFree(GetProcessHeap(), 0, Layout);

    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.format", Name);
    SelfTestCheck(Context,
                  SelfTestGetFileSystem(InstallDevice, FileSystem, ARRAYSIZE(FileSystem)) &&
                  _wcsicmp(FileSystem, L"NTFS") == 0,
                  Probe, L"install volume %s file system %s", InstallDevice, FileSystem);
    if (ExpectOwnEsp)
    {
        FileSystem[0] = UNICODE_NULL;
        SelfTestCheck(Context,
                      SelfTestGetFileSystem(SystemDevice, FileSystem, ARRAYSIZE(FileSystem)) &&
                      _wcsicmp(FileSystem, L"FAT32") == 0,
                      Probe, L"system volume %s file system %s", SystemDevice, FileSystem);
    }

    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"%s.idle", Name);
    SelfTestVolumeIdle(Context, Probe, InstallDevice);
    SelfTestVolumeIdle(Context, Probe, SystemDevice);

    return TRUE;
}

static NTSTATUS
SelfTestCreateItem(
    _In_ PCWSTR Root,
    _In_ PCWSTR Path,
    _In_ BOOLEAN Directory)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING NameU;
    WCHAR Name[MAX_PATH];
    HANDLE Handle;
    NTSTATUS Status;

    StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s\\%s", Root, Path);
    RtlInitUnicodeString(&NameU, Name);
    InitializeObjectAttributes(&ObjectAttributes, &NameU, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&Handle, FILE_GENERIC_WRITE | SYNCHRONIZE, &ObjectAttributes, &IoStatusBlock,
                          NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          Directory ? FILE_OPEN_IF : FILE_OVERWRITE_IF,
                          (Directory ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE) |
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL, 0);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
    return Status;
}

static PWSTR
SelfTestReadSddl(
    _In_ PCWSTR Root,
    _In_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING NameU;
    WCHAR Name[MAX_PATH];
    UCHAR Buffer[1024];
    PWSTR Sddl = NULL;
    HANDLE Handle;
    ULONG Length;
    NTSTATUS Status;

    StringCchPrintfW(Name, ARRAYSIZE(Name), *Path ? L"%s\\%s" : L"%s\\", Root, Path);
    RtlInitUnicodeString(&NameU, Name);
    InitializeObjectAttributes(&ObjectAttributes, &NameU, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle, READ_CONTROL | SYNCHRONIZE, &ObjectAttributes, &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return NULL;

    Status = NtQuerySecurityObject(Handle,
                                   OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                   DACL_SECURITY_INFORMATION,
                                   Buffer, sizeof(Buffer), &Length);
    NtClose(Handle);
    if (NT_SUCCESS(Status))
    {
        ConvertSecurityDescriptorToStringSecurityDescriptorW(
            Buffer, SDDL_REVISION_1,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            &Sddl, NULL);
    }
    return Sddl;
}

/* Setup gives what it installs the security the preinstalled image gets from image/data/filesecurity.txt */
static VOID
SelfTestSecurityMatches(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PFILESEC_POLICY Policy,
    _In_ PCWSTR Root,
    _In_ PCWSTR Path,
    _In_ BOOLEAN Directory,
    _In_ PCWSTR Tag)
{
    PSECURITY_DESCRIPTOR Expected;
    WCHAR RulePath[MAX_PATH];
    PWSTR Actual, Wanted = NULL;
    PWSTR Cursor;

    StringCchCopyW(RulePath, ARRAYSIZE(RulePath), Path);
    for (Cursor = RulePath; *Cursor; Cursor++)
        *Cursor = (*Cursor == L'\\') ? L'/' : towlower(*Cursor);

    Expected = FileSecurityFindDescriptor(Policy, RulePath, Directory);
    if (Expected)
    {
        SetSecurityDescriptorControl(Expected, SE_DACL_AUTO_INHERIT_REQ, 0);
        ConvertSecurityDescriptorToStringSecurityDescriptorW(
            Expected, SDDL_REVISION_1,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            &Wanted, NULL);
    }
    Actual = SelfTestReadSddl(Root, Path);
    SelfTestCheck(Context,
                  Wanted && Actual && wcscmp(Wanted, Actual) == 0,
                  Tag, L"'%s' is %s", *Path ? Path : L"\\",
                  Actual ? Actual : L"(unreadable)");
    if (Wanted && (!Actual || wcscmp(Wanted, Actual) != 0))
        SelfTestLog(Context, L"SETUPTEST INFO security expected %s", Wanted);
    LocalFree(Wanted);
    LocalFree(Actual);
}

static VOID
SelfTestFileSecurity(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PCWSTR InstallDevice)
{
    static const struct
    {
        PCWSTR Path;
        BOOLEAN Directory;
    } Items[] =
    {
        { L"", TRUE },
        { L"Windows", TRUE },
        { L"Windows\\system32", TRUE },
        { L"Windows\\system32\\config", TRUE },
        { L"Windows\\system32\\config\\SELFTEST", FALSE },
        { L"Windows\\system32\\selftest.dll", FALSE },
        { L"Windows\\system32\\d3dcompiler_43.dll", FALSE },
        { L"Windows\\system32\\spool", TRUE },
        { L"Windows\\system32\\spool\\PRINTERS", TRUE },
        { L"Program Files", TRUE },
        { L"Program Files\\SelfTest", TRUE },
        { L"Program Files\\SelfTest\\app.exe", FALSE },
        { L"Users", TRUE },
        { L"Users\\Default", TRUE },
        { L"Users\\Default\\NTUSER.DAT", FALSE },
    };
    PFILESEC_POLICY Policy = NULL;
    WCHAR Root[MAX_PATH];
    PWSTR Before;
    NTSTATUS Status;
    DWORD Error;
    ULONG Index;

    StringCchCopyW(Root, ARRAYSIZE(Root), InstallDevice);
    for (Index = 1; Index < ARRAYSIZE(Items); Index++)
    {
        Status = SelfTestCreateItem(Root, Items[Index].Path, Items[Index].Directory);
        if (!SelfTestCheck(Context, NT_SUCCESS(Status), L"security.create", L"%s status 0x%08lx",
                           Items[Index].Path, Status))
            return;
    }

    Error = FileSecurityLoadPolicy(&Policy);
    if (!SelfTestCheck(Context, Error == ERROR_SUCCESS, L"security.policy", L"load error %lu", Error))
        return;

    Before = SelfTestReadSddl(Root, L"Windows\\system32\\selftest.dll");
    SelfTestLog(Context, L"SETUPTEST INFO security before %s", Before ? Before : L"(none)");
    LocalFree(Before);

    StringCchCatW(Root, ARRAYSIZE(Root), L"\\");
    Status = InstallApplyFileSecurity(Root, L"\\Windows", TRUE);
    Root[wcslen(Root) - 1] = UNICODE_NULL;
    SelfTestCheck(Context, NT_SUCCESS(Status), L"security.apply", L"status 0x%08lx", Status);

    for (Index = 0; Index < ARRAYSIZE(Items); Index++)
        SelfTestSecurityMatches(Context, Policy, Root, Items[Index].Path, Items[Index].Directory, L"security.match");

    FileSecurityFreePolicy(Policy);
}

static VOID
SelfTestUpgradeFileSecurity(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PCWSTR InstallDevice)
{
    static const FILESEC_ITEM Listed[] =
    {
        { L"Windows", TRUE },
        { L"Windows\\system32", TRUE },
        { L"Windows\\system32\\upgraded.dll", FALSE },
        { L"Windows\\system32\\notshipped.dll", FALSE },
    };
    PFILESEC_POLICY Policy = NULL;
    WCHAR Root[MAX_PATH];
    PWSTR Before, After;
    NTSTATUS Status;
    DWORD Error;
    ULONG Index;

    StringCchCopyW(Root, ARRAYSIZE(Root), InstallDevice);
    Status = SelfTestCreateItem(Root, L"Windows\\system32\\upgraded.dll", FALSE);
    if (!SelfTestCheck(Context, NT_SUCCESS(Status), L"security.upgrade.create", L"upgraded.dll status 0x%08lx", Status))
        return;
    Status = SelfTestCreateItem(Root, L"Windows\\system32\\appadded.dll", FALSE);
    if (!SelfTestCheck(Context, NT_SUCCESS(Status), L"security.upgrade.create", L"appadded.dll status 0x%08lx", Status))
        return;

    Error = FileSecurityLoadPolicy(&Policy);
    if (!SelfTestCheck(Context, Error == ERROR_SUCCESS, L"security.upgrade.policy", L"load error %lu", Error))
        return;

    Before = SelfTestReadSddl(Root, L"Windows\\system32\\appadded.dll");

    StringCchCatW(Root, ARRAYSIZE(Root), L"\\");
    Status = InstallApplyFileSecurityToItems(Root, L"\\Windows", ARRAYSIZE(Listed), Listed);
    Root[wcslen(Root) - 1] = UNICODE_NULL;
    SelfTestCheck(Context, NT_SUCCESS(Status), L"security.upgrade.apply", L"status 0x%08lx", Status);

    for (Index = 0; Index < 3; Index++)
        SelfTestSecurityMatches(Context, Policy, Root, Listed[Index].Path, Listed[Index].Directory, L"security.upgrade.match");

    After = SelfTestReadSddl(Root, L"Windows\\system32\\appadded.dll");
    SelfTestCheck(Context, Before && After && wcscmp(Before, After) == 0, L"security.upgrade.keep",
                  L"'Windows\\system32\\appadded.dll' was %s, is %s",
                  Before ? Before : L"(unreadable)", After ? After : L"(unreadable)");
    LocalFree(Before);
    LocalFree(After);
    FileSecurityFreePolicy(Policy);
}

static VOID
SelfTestResize(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PCWSTR DeviceName)
{
    UNICODE_STRING Path;
    VOLRESIZE_INFO Before, After;
    ULONGLONG Reclaim;
    NTSTATUS Status;

    RtlInitUnicodeString(&Path, DeviceName);

    SelfTestCheck(Context, SelfTestWritePattern(DeviceName), L"A.data", L"write 8 MiB pattern");
    SelfTestCheck(Context, SelfTestVerifyPattern(DeviceName), L"A.data", L"read back pattern");

    if (!SelfTestCheck(Context, SelfTestQuery(DeviceName, &Before), L"A.query", L"VolResizeQuery"))
        return;

    SelfTestLog(Context, L"SETUPTEST INFO partition %I64u volume %I64u max %I64u",
                Before.PartitionBytes, Before.VolumeBytes, Before.MaxReclaimableBytes);

    if (!SelfTestCheck(Context, Before.MaxReclaimableBytes >= SELFTEST_GIGABYTE, L"A.query",
                       L"max reclaimable %I64u", Before.MaxReclaimableBytes))
    {
        return;
    }

    Status = VolResizeShrink(&Path, SELFTEST_GIGABYTE, NULL, NULL);
    SelfTestCheck(Context, NT_SUCCESS(Status), L"A.shrink", L"VolResizeShrink 1 GiB 0x%08lx", Status);
    if (SelfTestQuery(DeviceName, &After))
    {
        SelfTestCheck(Context,
                      After.PartitionBytes == Before.PartitionBytes - SELFTEST_GIGABYTE &&
                      After.VolumeBytes <= After.PartitionBytes &&
                      After.VolumeBytes + SELFTEST_MEGABYTE >= After.PartitionBytes,
                      L"A.shrink", L"partition %I64u volume %I64u",
                      After.PartitionBytes, After.VolumeBytes);
    }
    SelfTestCheck(Context, SelfTestVerifyPattern(DeviceName), L"A.shrink", L"pattern intact");

    Status = VolResizeExtend(&Path, SELFTEST_GIGABYTE, TRUE);
    SelfTestCheck(Context, NT_SUCCESS(Status), L"A.extend", L"VolResizeExtend 1 GiB 0x%08lx", Status);
    if (SelfTestQuery(DeviceName, &After))
    {
        SelfTestCheck(Context,
                      After.PartitionBytes == Before.PartitionBytes &&
                      After.VolumeBytes + SELFTEST_MEGABYTE >= After.PartitionBytes,
                      L"A.extend", L"partition %I64u volume %I64u",
                      After.PartitionBytes, After.VolumeBytes);
    }
    SelfTestCheck(Context, SelfTestVerifyPattern(DeviceName), L"A.extend", L"pattern intact");

    if (!SelfTestQuery(DeviceName, &Before))
        return;

    Reclaim = Before.MaxReclaimableBytes & ~(SELFTEST_MEGABYTE - 1);
    Status = VolResizeShrink(&Path, Reclaim, NULL, NULL);
    SelfTestCheck(Context, NT_SUCCESS(Status), L"A.shrinkmax", L"VolResizeShrink %I64u 0x%08lx", Reclaim, Status);
    if (SelfTestQuery(DeviceName, &After))
    {
        SelfTestCheck(Context, After.PartitionBytes == Before.PartitionBytes - Reclaim,
                      L"A.shrinkmax", L"partition %I64u volume %I64u", After.PartitionBytes, After.VolumeBytes);
    }
    SelfTestCheck(Context, SelfTestVerifyPattern(DeviceName), L"A.shrinkmax", L"pattern intact");

    Status = VolResizeExtend(&Path, Reclaim, TRUE);
    SelfTestCheck(Context, NT_SUCCESS(Status), L"A.extendmax", L"VolResizeExtend %I64u 0x%08lx", Reclaim, Status);
    if (SelfTestQuery(DeviceName, &After))
    {
        SelfTestCheck(Context, After.PartitionBytes == Before.PartitionBytes,
                      L"A.extendmax", L"partition %I64u volume %I64u", After.PartitionBytes, After.VolumeBytes);
    }
    SelfTestCheck(Context, SelfTestVerifyPattern(DeviceName), L"A.extendmax", L"pattern intact");
}

static BOOLEAN
SelfTestKeyExists(
    _In_ PCWSTR Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING KeyName;
    HANDLE Key;

    RtlInitUnicodeString(&KeyName, Name);
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenKey(&Key, KEY_READ, &ObjectAttributes)))
        return FALSE;

    NtClose(Key);
    return TRUE;
}

static VOID
SelfTestBoot(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ PCWSTR SystemDevice)
{
    PUSETUP_DATA USetupData = &Context->SetupData->USetupData;
    WCHAR PathBuffer[MAX_PATH];
    WCHAR Probe[MAX_PATH];
    USHORT OldOrder[SELFTEST_BOOT_ORDER_MAX];
    USHORT NewOrder[SELFTEST_BOOT_ORDER_MAX];
    WCHAR Name[16];
    DWORD OldSize, NewSize;
    ULONG Index, Old;
    BOOLEAN Known;
    BOOLEAN Enabled;
    NTSTATUS Status;

    RtlAdjustPrivilege(SE_SYSTEM_ENVIRONMENT_PRIVILEGE, TRUE, FALSE, &Enabled);
    OldSize = GetFirmwareEnvironmentVariableExW(L"BootOrder", L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}",
                                                OldOrder, sizeof(OldOrder), NULL);

    Status = InitDestinationPaths(USetupData, NULL, Context->InstallVolume);
    if (!SelfTestCheck(Context, NT_SUCCESS(Status), L"A.boot", L"InitDestinationPaths 0x%08lx", Status))
        return;

    RtlFreeUnicodeString(&USetupData->SystemRootPath);
    StringCchPrintfW(PathBuffer, ARRAYSIZE(PathBuffer), L"%s\\", Context->SystemVolume->PartEntry->DeviceName);
    RtlCreateUnicodeString(&USetupData->SystemRootPath, PathBuffer);

    Status = InstallBootManagerAndBootEntries(USetupData->ArchType,
                                              &USetupData->SystemRootPath,
                                              &USetupData->SourceRootPath,
                                              &USetupData->DestinationArcPath,
                                              0);
    SelfTestCheck(Context, NT_SUCCESS(Status), L"A.boot", L"InstallBootManagerAndBootEntries 0x%08lx on %wZ",
                  Status, &USetupData->SystemRootPath);
    SelfTestCheck(Context, !SelfTestKeyExists(L"\\Registry\\Machine\\SetupBcd"), L"A.boot", L"BCD hive unloaded");
    SelfTestVolumeIdle(Context, L"A.boot", SystemDevice);

    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"\\\\?\\GLOBALROOT%s\\EFI\\LiberNT\\Boot\\BCD", SystemDevice);
    SelfTestCheck(Context, GetFileAttributesW(Probe) != INVALID_FILE_ATTRIBUTES, L"A.boot", L"BCD present");
    StringCchPrintfW(Probe, ARRAYSIZE(Probe), L"\\\\?\\GLOBALROOT%s\\EFI\\LiberNT\\Boot\\bootmgfw.efi", SystemDevice);
    SelfTestCheck(Context, GetFileAttributesW(Probe) != INVALID_FILE_ATTRIBUTES, L"A.boot", L"boot manager present");

    NewSize = GetFirmwareEnvironmentVariableExW(L"BootOrder", L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}",
                                                NewOrder, sizeof(NewOrder), NULL);
    SelfTestCheck(Context, NewSize >= sizeof(USHORT), L"A.boot", L"BootOrder has %lu entries after install",
                  NewSize / (ULONG)sizeof(USHORT));
    if (NewSize < sizeof(USHORT) || OldSize == 0)
        return;

    SelfTestLog(Context, L"SETUPTEST INFO first boot entry Boot%04X", NewOrder[0]);
    for (Index = 0; Index < NewSize / sizeof(USHORT); Index++)
    {
        Known = FALSE;
        for (Old = 0; Old < OldSize / sizeof(USHORT); Old++)
        {
            if (OldOrder[Old] == NewOrder[Index])
                Known = TRUE;
        }

        if (!Known)
        {
            StringCchPrintfW(Name, ARRAYSIZE(Name), L"Boot%04X", NewOrder[Index]);
            SetFirmwareEnvironmentVariableExW(Name, L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}", NULL, 0, 7);
        }
    }

    SelfTestCheck(Context,
                  SetFirmwareEnvironmentVariableExW(L"BootOrder", L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}",
                                                    OldOrder, OldSize, 7),
                  L"A.boot", L"firmware boot order restored");
}

static VOID
SelfTestClearDisk(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ ULONG DiskNumber)
{
    WCHAR Path[64];
    HANDLE Disk;
    DWORD Returned;
    BOOL Ok;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\.\\PhysicalDrive%lu", DiskNumber);
    Disk = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
    Ok = (Disk != INVALID_HANDLE_VALUE);
    if (Ok)
    {
        Ok = DeviceIoControl(Disk, IOCTL_DISK_DELETE_DRIVE_LAYOUT, NULL, 0, NULL, 0, &Returned, NULL);
        DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Returned, NULL);
        CloseHandle(Disk);
    }

    SelfTestCheck(Context, Ok, L"cleanup", L"disk %lu layout deleted", DiskNumber);
}

static ULONG
SelfTestFindTargets(
    _In_ PSELFTEST_CONTEXT Context,
    _Out_writes_(SELFTEST_MAX_DISKS) PULONG Targets)
{
    PLIST_ENTRY Entry;
    PDISKENTRY DiskEntry;
    ULONG Count = 0;

    if (!SelfTestRefreshList(Context))
        return 0;

    for (Entry = Context->List->DiskListHead.Flink;
         Entry != &Context->List->DiskListHead;
         Entry = Entry->Flink)
    {
        DiskEntry = CONTAINING_RECORD(Entry, DISKENTRY, ListEntry);
        SelfTestLog(Context, L"SETUPTEST INFO disk %lu media %lu style %lu new %u size %I64u boot medium %u",
                    DiskEntry->DiskNumber, (ULONG)DiskEntry->MediaType, (ULONG)DiskEntry->DiskStyle,
                    DiskEntry->NewDisk, DiskEntry->SectorCount.QuadPart * DiskEntry->BytesPerSector,
                    DiskEntry->BootMedium);
        if (DiskEntry->MediaType == FixedMedia && DiskEntry->NewDisk && !DiskEntry->BootMedium &&
            Count < SELFTEST_MAX_DISKS)
            Targets[Count++] = DiskEntry->DiskNumber;
    }

    return Count;
}

static BOOLEAN
SelfTestSectorIsZero(
    _In_ ULONG DiskNumber,
    _In_ ULONGLONG Offset,
    _In_ ULONG SectorSize,
    _In_ BOOLEAN Clear)
{
    WCHAR Path[64];
    HANDLE Disk;
    PBYTE Sector;
    LARGE_INTEGER Position;
    DWORD Read = 0;
    ULONG Index;
    BOOLEAN Zero = FALSE;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\.\\PhysicalDrive%lu", DiskNumber);
    Disk = CreateFileW(Path, GENERIC_READ | (Clear ? GENERIC_WRITE : 0), FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
    if (Disk == INVALID_HANDLE_VALUE)
        return FALSE;

    Sector = VirtualAlloc(NULL, SectorSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Position.QuadPart = Offset;
    if (Sector && Clear &&
        (!SetFilePointerEx(Disk, Position, NULL, FILE_BEGIN) ||
         !WriteFile(Disk, Sector, SectorSize, &Read, NULL) || Read != SectorSize))
    {
        VirtualFree(Sector, 0, MEM_RELEASE);
        Sector = NULL;
    }
    if (Sector && SetFilePointerEx(Disk, Position, NULL, FILE_BEGIN) &&
        ReadFile(Disk, Sector, SectorSize, &Read, NULL) && Read == SectorSize)
    {
        for (Index = 0; Index < SectorSize && Sector[Index] == 0; Index++);
        Zero = (Index == SectorSize);
    }

    if (Sector)
        VirtualFree(Sector, 0, MEM_RELEASE);
    CloseHandle(Disk);
    return Zero;
}

static BOOLEAN
SelfTestPartitionOffset(
    _In_ PCWSTR DeviceName,
    _Out_ PULONGLONG Offset)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Path;
    PARTITION_INFORMATION_EX Info;
    HANDLE Handle;
    NTSTATUS Status;

    *Offset = 0;
    RtlInitUnicodeString(&Path, DeviceName);
    InitializeObjectAttributes(&ObjectAttributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle, SYNCHRONIZE | FILE_READ_ATTRIBUTES, &ObjectAttributes, &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return FALSE;

    Status = NtDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatusBlock, IOCTL_DISK_GET_PARTITION_INFO_EX,
                                   NULL, 0, &Info, sizeof(Info));
    NtClose(Handle);
    if (!NT_SUCCESS(Status))
        return FALSE;

    *Offset = Info.StartingOffset.QuadPart;
    return TRUE;
}

static BOOLEAN
SelfTestReadBcdOsPartition(
    _In_ PCWSTR SystemDevice,
    _Out_ GUID *PartitionId)
{
    static const WCHAR MountName[] = L"\\Registry\\Machine\\SelfTestBcd";
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 0x58];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES KeyAttributes, FileAttributes;
    UNICODE_STRING MountPoint, FileName, KeyName;
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Element");
    WCHAR StorePath[MAX_PATH];
    WCHAR ElementPath[MAX_PATH];
    BOOLEAN Enabled, Found = FALSE;
    HANDLE Key;
    ULONG Length;

    RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, TRUE, FALSE, &Enabled);
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &Enabled);
    StringCchPrintfW(StorePath, ARRAYSIZE(StorePath), L"%s\\EFI\\LiberNT\\Boot\\BCD", SystemDevice);
    StringCchPrintfW(ElementPath, ARRAYSIZE(ElementPath),
                     L"%s\\Objects\\{354fa6e5-5e45-49af-91bf-1fd2754e470a}\\Elements\\21000001", MountName);
    RtlInitUnicodeString(&MountPoint, MountName);
    RtlInitUnicodeString(&FileName, StorePath);
    RtlInitUnicodeString(&KeyName, ElementPath);
    InitializeObjectAttributes(&KeyAttributes, &MountPoint, OBJ_CASE_INSENSITIVE, NULL, NULL);
    InitializeObjectAttributes(&FileAttributes, &FileName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtLoadKey(&KeyAttributes, &FileAttributes)))
        return FALSE;

    InitializeObjectAttributes(&FileAttributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(NtOpenKey(&Key, KEY_READ, &FileAttributes)))
    {
        if (NT_SUCCESS(NtQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer), &Length)) &&
            Value->DataLength >= 0x20 + sizeof(GUID))
        {
            RtlCopyMemory(PartitionId, Value->Data + 0x20, sizeof(GUID));
            Found = TRUE;
        }
        NtClose(Key);
    }
    NtUnloadKey(&KeyAttributes);
    return Found;
}

static VOID
SelfTestAlongsideBootDevice(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ ULONG DiskNumber,
    _In_ ULONGLONG InstallOffset)
{
    WCHAR SystemDevice[MAX_PATH];
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    GUID Expected = GUID_NULL, Actual = GUID_NULL;
    ULONG Index;

    StringCchCopyW(SystemDevice, ARRAYSIZE(SystemDevice), Context->SystemVolume->Info.DeviceName);
    SelfTestBoot(Context, SystemDevice);

    Layout = SelfTestReadLayout(DiskNumber);
    if (!SelfTestCheck(Context, Layout != NULL, L"W.bcd", L"IOCTL_DISK_GET_DRIVE_LAYOUT_EX"))
        return;
    for (Index = 0; Index < Layout->PartitionCount; Index++)
    {
        if ((ULONGLONG)Layout->PartitionEntry[Index].StartingOffset.QuadPart == InstallOffset)
            Expected = Layout->PartitionEntry[Index].Gpt.PartitionId;
    }
    HeapFree(GetProcessHeap(), 0, Layout);

    SelfTestCheck(Context,
                  SelfTestReadBcdOsPartition(SystemDevice, &Actual) && !IsEqualGUID(&Expected, &GUID_NULL) &&
                  IsEqualGUID(&Expected, &Actual),
                  L"W.bcd", L"OS device is the install partition at %I64u", InstallOffset);
}

static VOID
SelfTestAlongside(
    _In_ PSELFTEST_CONTEXT Context,
    _In_ ULONG DiskNumber)
{
    static const struct
    {
        const GUID *Type;
        ULONGLONG Start;
        ULONGLONG Length;
        ULONGLONG Attributes;
        PCWSTR Name;
    } Plan[] =
    {
        { &SelfTestEfiGuid, 1, 100, 0, L"EFI system partition" },
        { &SelfTestMsrGuid, 101, 16, 0, L"Microsoft reserved partition" },
        { &SelfTestBasicDataGuid, 117, 1024, 0, L"Basic data partition" },
        { &SelfTestRecoveryGuid, 2165, 512,
          GPT_BASIC_DATA_ATTRIBUTE_NO_DRIVE_LETTER | GPT_ATTRIBUTE_PLATFORM_REQUIRED, L"Basic data partition" },
    };
    const ULONGLONG GapStart = (117 + 1024) * SELFTEST_MEGABYTE;
    const ULONGLONG GapEnd = 2165 * SELFTEST_MEGABYTE;
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    CREATE_DISK CreateDisk;
    WCHAR Path[64];
    WCHAR FileSystem[MAX_PATH];
    HANDLE Disk;
    DWORD Returned;
    DWORD Size = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry[ARRAYSIZE(Plan)]);
    PDISKENTRY DiskEntry;
    PPARTENTRY Region = NULL;
    PPARTENTRY SystemPart = NULL;
    PLIST_ENTRY Entry;
    DISK_GEOMETRY Geometry;
    ULONGLONG Offset = 0;
    ULONG Index, Found;
    BOOL Ok;

    Layout = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\.\\PhysicalDrive%lu", DiskNumber);
    Disk = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, 0, NULL);
    Ok = (Layout != NULL && Disk != INVALID_HANDLE_VALUE);
    if (Ok)
    {
        ZeroMemory(&CreateDisk, sizeof(CreateDisk));
        CreateDisk.PartitionStyle = PARTITION_STYLE_GPT;
        CreateDisk.Gpt.MaxPartitionCount = 128;
        Ok = DeviceIoControl(Disk, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL) &&
             SUCCEEDED(CoCreateGuid(&CreateDisk.Gpt.DiskId)) &&
             DeviceIoControl(Disk, IOCTL_DISK_CREATE_DISK, &CreateDisk, sizeof(CreateDisk), NULL, 0, &Returned, NULL);
    }
    if (Disk != INVALID_HANDLE_VALUE)
    {
        CloseHandle(Disk);
        Disk = INVALID_HANDLE_VALUE;
    }
    Ok = Ok &&
         SelfTestSectorIsZero(DiskNumber, Plan[2].Start * SELFTEST_MEGABYTE, Geometry.BytesPerSector, TRUE) &&
         SelfTestSectorIsZero(DiskNumber, Plan[3].Start * SELFTEST_MEGABYTE, Geometry.BytesPerSector, TRUE);
    if (Ok)
    {
        Disk = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
        Ok = (Disk != INVALID_HANDLE_VALUE);
    }
    if (Ok)
    {
        Layout->PartitionStyle = PARTITION_STYLE_GPT;
        Layout->PartitionCount = ARRAYSIZE(Plan);
        Layout->Gpt.DiskId = CreateDisk.Gpt.DiskId;
        Layout->Gpt.MaxPartitionCount = 128;
        for (Index = 0; Index < ARRAYSIZE(Plan) && Ok; Index++)
        {
            PPARTITION_INFORMATION_EX Partition = &Layout->PartitionEntry[Index];

            Partition->PartitionStyle = PARTITION_STYLE_GPT;
            Partition->StartingOffset.QuadPart = Plan[Index].Start * SELFTEST_MEGABYTE;
            Partition->PartitionLength.QuadPart = Plan[Index].Length * SELFTEST_MEGABYTE;
            Partition->RewritePartition = TRUE;
            Partition->Gpt.PartitionType = *Plan[Index].Type;
            Partition->Gpt.Attributes = Plan[Index].Attributes;
            StringCchCopyW(Partition->Gpt.Name, ARRAYSIZE(Partition->Gpt.Name), Plan[Index].Name);
            Ok = SUCCEEDED(CoCreateGuid(&Partition->Gpt.PartitionId));
        }
    }
    if (Ok)
    {
        Ok = DeviceIoControl(Disk, IOCTL_DISK_SET_DRIVE_LAYOUT_EX, Layout, Size, NULL, 0, &Returned, NULL);
        DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Returned, NULL);
    }
    if (Disk != INVALID_HANDLE_VALUE)
        CloseHandle(Disk);
    if (Layout)
        HeapFree(GetProcessHeap(), 0, Layout);
    if (!SelfTestCheck(Context, Ok, L"W.windows", L"disk %lu laid out as ESP, MSR, Windows, gap, Recovery", DiskNumber))
        return;

    if (!SelfTestRefreshList(Context))
    {
        SelfTestCheck(Context, FALSE, L"W.list", L"CreatePartitionList failed");
        return;
    }

    DiskEntry = SelfTestFindDisk(Context->List, DiskNumber);
    for (Entry = DiskEntry ? DiskEntry->PrimaryPartListHead.Flink : NULL;
         DiskEntry && Entry != &DiskEntry->PrimaryPartListHead;
         Entry = Entry->Flink)
    {
        PPARTENTRY PartEntry = CONTAINING_RECORD(Entry, PARTENTRY, ListEntry);
        ULONGLONG Start = PartEntry->StartSector.QuadPart * DiskEntry->BytesPerSector;

        if (!PartEntry->IsPartitioned && Start >= GapStart && Start < GapEnd)
        {
            Region = PartEntry;
            break;
        }
    }
    if (!SelfTestCheck(Context, Region != NULL, L"W.region", L"free region between Windows and Recovery"))
        return;

    if (!SelfTestCheck(Context, CreatePartition(Context->List, Region, 0, 0) && Region->Volume != NULL,
                       L"W.create", L"data partition in the gap"))
    {
        return;
    }

    Ok = InitSystemPartition(Context->List, Region, &SystemPart, SelfTestFsVolCallback, Context);
    if (!SelfTestCheck(Context,
                       Ok && SystemPart != NULL && SystemPart->Volume != NULL &&
                       SystemPart->DiskEntry->DiskNumber == DiskNumber &&
                       SystemPart->StartSector.QuadPart * DiskEntry->BytesPerSector == SELFTEST_MEGABYTE,
                       L"W.sysinit", L"existing ESP reused"))
    {
        return;
    }

    Context->SystemVolume = SystemPart->Volume;
    Context->InstallVolume = Region->Volume;
    if (!SelfTestCheck(Context,
                       FsVolCommitOpsQueue(Context->List, Context->SystemVolume, Context->InstallVolume,
                                           SelfTestFsVolCallback, Context),
                       L"W.commit", L"FsVolCommitOpsQueue"))
    {
        return;
    }

    Layout = SelfTestReadLayout(DiskNumber);
    if (!SelfTestCheck(Context, Layout != NULL && Layout->PartitionCount == ARRAYSIZE(Plan) + 1,
                       L"W.layout", L"%lu partitions", Layout ? Layout->PartitionCount : 0))
    {
        if (Layout)
            HeapFree(GetProcessHeap(), 0, Layout);
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Plan); Index++)
    {
        for (Found = 0; Found < Layout->PartitionCount; Found++)
        {
            if ((ULONGLONG)Layout->PartitionEntry[Found].StartingOffset.QuadPart == Plan[Index].Start * SELFTEST_MEGABYTE)
                break;
        }
        SelfTestCheck(Context,
                      Found < Layout->PartitionCount && Layout->PartitionEntry[Found].PartitionNumber == Index + 1,
                      L"W.numbers", L"partition at %I64u MB keeps number %lu (now %lu)", Plan[Index].Start, Index + 1,
                      Found < Layout->PartitionCount ? Layout->PartitionEntry[Found].PartitionNumber : 0);
    }
    HeapFree(GetProcessHeap(), 0, Layout);

    SelfTestCheck(Context,
                  SelfTestPartitionOffset(Context->InstallVolume->Info.DeviceName, &Offset) &&
                  Offset == Region->StartSector.QuadPart * DiskEntry->BytesPerSector,
                  L"W.target", L"install volume %s starts at %I64u", Context->InstallVolume->Info.DeviceName, Offset);
    FileSystem[0] = UNICODE_NULL;
    SelfTestCheck(Context,
                  SelfTestGetFileSystem(Context->InstallVolume->Info.DeviceName, FileSystem, ARRAYSIZE(FileSystem)) &&
                  _wcsicmp(FileSystem, L"NTFS") == 0,
                  L"W.format", L"install volume file system %s", FileSystem);
    SelfTestCheck(Context, SelfTestSectorIsZero(DiskNumber, Plan[2].Start * SELFTEST_MEGABYTE, DiskEntry->BytesPerSector, FALSE),
                  L"W.untouched", L"Windows partition boot sector");
    SelfTestCheck(Context, SelfTestSectorIsZero(DiskNumber, Plan[3].Start * SELFTEST_MEGABYTE, DiskEntry->BytesPerSector, FALSE),
                  L"W.untouched", L"Recovery partition boot sector");
    SelfTestAlongsideBootDevice(Context, DiskNumber, Region->StartSector.QuadPart * DiskEntry->BytesPerSector);
}

static VOID
SelfTestMbr(
    _In_ PSELFTEST_CONTEXT Context)
{
    PLIST_ENTRY DiskLink, PartLink;
    PDISKENTRY DiskEntry, SystemDisk;
    PPARTENTRY EspPart = NULL, DataPart = NULL, SystemPart = NULL;
    PPARTENTRY PartEntry;
    BOOLEAN Ok;

    if (!SelfTestRefreshList(Context))
    {
        SelfTestCheck(Context, FALSE, L"M.list", L"CreatePartitionList failed");
        return;
    }
    SystemDisk = Context->List->SystemPartition ? Context->List->SystemPartition->DiskEntry : NULL;

    for (DiskLink = Context->List->DiskListHead.Flink;
         DiskLink != &Context->List->DiskListHead;
         DiskLink = DiskLink->Flink)
    {
        DiskEntry = CONTAINING_RECORD(DiskLink, DISKENTRY, ListEntry);
        if (DiskEntry == SystemDisk || DiskEntry->MediaType != FixedMedia ||
            DiskEntry->DiskStyle != PARTITION_STYLE_MBR || DiskEntry->BootMedium)
        {
            continue;
        }

        EspPart = DataPart = NULL;
        for (PartLink = DiskEntry->PrimaryPartListHead.Flink;
             PartLink != &DiskEntry->PrimaryPartListHead;
             PartLink = PartLink->Flink)
        {
            PartEntry = CONTAINING_RECORD(PartLink, PARTENTRY, ListEntry);
            if (!PartEntry->IsPartitioned || !PartEntry->Volume)
                continue;
            if (PartEntry->PartitionType == PARTITION_SYSTEM)
                EspPart = PartEntry;
            else if (PartEntry->PartitionType == PARTITION_IFS)
                DataPart = PartEntry;
        }
        if (EspPart && DataPart)
            break;
    }

    if (!EspPart || !DataPart)
    {
        SelfTestLog(Context, L"SETUPTEST INFO MBR target not present");
        return;
    }

    Ok = InitSystemPartition(Context->List, DataPart, &SystemPart, SelfTestFsVolCallback, Context);
    SelfTestCheck(Context, Ok && SystemPart == EspPart, L"M.sysinit",
                  L"InitSystemPartition disk %lu partition %lu expected disk %lu partition %lu",
                  SystemPart ? SystemPart->DiskEntry->DiskNumber : 0,
                  SystemPart ? SystemPart->OnDiskPartitionNumber : 0,
                  EspPart->DiskEntry->DiskNumber, EspPart->OnDiskPartitionNumber);
    if (Ok && SystemPart == EspPart)
    {
        SelfTestCheck(Context, Context->List->SystemPartition == EspPart, L"M.system",
                      L"list system partition %p expected %p", Context->List->SystemPartition, EspPart);
        SelfTestCheck(Context, EspPart->BootIndicator, L"M.active", L"ESP boot indicator");
    }
}

ULONG
RunSetupSelfTest(
    _In_ PSETUPDATA SetupData)
{
    SELFTEST_CONTEXT Context;
    WCHAR LogPath[MAX_PATH];
    WCHAR InstallDevice[MAX_PATH];
    WCHAR SystemDevice[MAX_PATH];
    WCHAR OtherInstall[MAX_PATH];
    WCHAR OtherSystem[MAX_PATH];
    ULONG Targets[SELFTEST_MAX_DISKS];
    ULONG Count;
    ULONG Index;
    HRESULT hrCom = E_FAIL;

    ZeroMemory(&Context, sizeof(Context));
    Context.SetupData = SetupData;
    Context.LogFile = INVALID_HANDLE_VALUE;

    if (GetTempPathW(ARRAYSIZE(LogPath), LogPath) &&
        SUCCEEDED(StringCchCatW(LogPath, ARRAYSIZE(LogPath), L"setuptest.log")))
    {
        Context.LogFile = CreateFileW(LogPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    }

    SelfTestLog(&Context, L"SETUPTEST START source %wZ", &SetupData->USetupData.SourceRootPath);

    Count = SelfTestFindTargets(&Context, Targets);
    if (!SelfTestCheck(&Context, Count != 0, L"enum", L"%lu blank fixed disks", Count))
        goto Done;

    hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    DiskInfoRefresh();
    for (Index = 0; Index < Count; Index++)
    {
        WCHAR Description[128];
        BOOL Found = DiskInfoGetDescription(Targets[Index], Description, ARRAYSIZE(Description));

        SelfTestCheck(&Context,
                      Found && wcsncmp(Description, L"Wine", 4) != 0 && wcschr(Description, L'\x00B7') != NULL,
                      L"wmi", L"MSFT_PhysicalDisk %lu: %s", Targets[Index], Found ? Description : L"(none)");
    }
    DiskInfoFree();

    if (SelfTestLayoutDisk(&Context, Targets[0], TRUE, L"A",
                           InstallDevice, ARRAYSIZE(InstallDevice),
                           SystemDevice, ARRAYSIZE(SystemDevice)))
    {
        SelfTestFileSecurity(&Context, InstallDevice);
        SelfTestUpgradeFileSecurity(&Context, InstallDevice);
        SelfTestResize(&Context, InstallDevice);
        SelfTestVolumeIdle(&Context, L"A.resize", InstallDevice);
        SelfTestBoot(&Context, SystemDevice);
    }

    if (Count > 1)
    {
        SelfTestLayoutDisk(&Context, Targets[1], TRUE, L"B",
                           OtherInstall, ARRAYSIZE(OtherInstall),
                           OtherSystem, ARRAYSIZE(OtherSystem));
        SelfTestCheck(&Context, _wcsicmp(OtherSystem, SystemDevice) != 0, L"B.own",
                      L"system volume %s differs from %s", OtherSystem, SystemDevice);
    }

    SelfTestMbr(&Context);

    if (Context.List)
    {
        DestroyPartitionList(Context.List);
        Context.List = NULL;
        SetupData->PartitionList = NULL;
    }

    for (Index = Count; Index > 0; Index--)
        SelfTestClearDisk(&Context, Targets[Index - 1]);

    SelfTestAlongside(&Context, Targets[0]);
    if (Context.List)
    {
        DestroyPartitionList(Context.List);
        Context.List = NULL;
        SetupData->PartitionList = NULL;
    }
    SelfTestClearDisk(&Context, Targets[0]);

Done:
    SelfTestLog(&Context, L"SETUPTEST END pass %lu fail %lu", Context.Passes, Context.Failures);

    if (Context.List)
    {
        DestroyPartitionList(Context.List);
        SetupData->PartitionList = NULL;
    }
    if (Context.LogFile != INVALID_HANDLE_VALUE)
        CloseHandle(Context.LogFile);
    if (SUCCEEDED(hrCom))
        CoUninitialize();

    return Context.Failures;
}
