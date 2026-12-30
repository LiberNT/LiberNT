/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the mount of an NTFS volume whose $LogFile is empty or was left open
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <aclapi.h>
#include <sddl.h>
#include <ndk/rtlfuncs.h>
#include <ndk/setypes.h>
#include <fslib/volresize.h>
#include "isotest.h"

#define LOG_DISK_SIZE (8ULL * 1024 * 1024 * 1024)
#define LOG_PARTITION_OFFSET (1024 * 1024)
#define LOG_CHUNK (1024 * 1024)
#define LOG_MAX_EXTENTS 64

#define LFS_PAGE 4096
#define LFS_FIRST_PAGE (4 * LFS_PAGE)
#define LFS_RECORD_HEADER 0x30
#define LFS_CLIENT_RECORD 1
#define LFS_CLIENT_RESTART 2
#define NTFS_LOG_HEADER 0x28
#define TEXT_LENGTH 16

typedef enum
{
    LogCommandProgress,
    LogCommandDone = 11
} LOG_FMIFS_COMMAND;

typedef BOOLEAN (NTAPI *PLOG_FMIFS_CALLBACK)(ULONG Command, ULONG SubAction, PVOID ActionInfo);
typedef VOID (NTAPI *PLOG_FORMAT_EX)(PWCHAR DriveRoot, ULONG MediaFlag, PWCHAR Format, PWCHAR Label, BOOLEAN QuickFormat,
                                     ULONG ClusterSize, PLOG_FMIFS_CALLBACK Callback);

typedef struct _LOG_EXTENT
{
    ULONGLONG Lcn;
    ULONGLONG Clusters;
} LOG_EXTENT;

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED,
                                          PHANDLE);
static const GUID VendorMicrosoft = { 0xEC984AEC, 0xA0F9, 0x47E9, { 0x90, 0x1F, 0x71, 0x41, 0x5A, 0x66, 0x34, 0x5B } };
static const WCHAR PartmgrKey[] = L"SYSTEM\\CurrentControlSet\\Services\\Partmgr";
static BOOLEAN FormatSucceeded;
static ULONG TestDisk = MAXDWORD;

static BOOLEAN NTAPI FormatCallback(ULONG Command, ULONG SubAction, PVOID ActionInfo)
{
    if (Command == LogCommandDone && ActionInfo)
        FormatSucceeded = *(PBOOLEAN)ActionInfo;
    else if (Command != LogCommandProgress)
        trace("format callback %lu (%lu)\n", Command, SubAction);
    return TRUE;
}

/* format.com reports why a format failed; its output goes to the test log */
static BOOL FormatWithCommand(WCHAR Letter, PCWSTR LogPath)
{
    WCHAR Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    DWORD Exit = MAXDWORD, Read;
    HANDLE Output;
    CHAR Text[2048];

    Output = CreateFileW(LogPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, CREATE_ALWAYS,
                         0, NULL);
    if (Output == INVALID_HANDLE_VALUE)
        return FALSE;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Output;
    Startup.hStdError = Output;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    _snwprintf(Command, RTL_NUMBER_OF(Command), L"format.com %lc: /FS:NTFS /Q /Y /V:LNTLOG", Letter);
    if (CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Exit);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    SetFilePointer(Output, 0, NULL, FILE_BEGIN);
    if (ReadFile(Output, Text, sizeof(Text) - 1, &Read, NULL))
    {
        Text[Read] = 0;
        trace("format.com exit %lu: %s\n", Exit, Text);
    }
    CloseHandle(Output);
    DeleteFileW(LogPath);
    return Exit == 0;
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
    Create.Mbr.Signature = 0x4C4E544C;
    Ret = DeviceIoControl(Disk, IOCTL_DISK_CREATE_DISK, &Create, sizeof(Create), NULL, 0, &Returned, NULL);
    ok(Ret, "create disk: error %lu\n", GetLastError());

    memset(&Layout, 0, sizeof(Layout));
    Layout.Layout.PartitionStyle = PARTITION_STYLE_MBR;
    Layout.Layout.PartitionCount = 4;
    Layout.Layout.Mbr.Signature = 0x4C4E544C;
    Layout.Layout.PartitionEntry[0].PartitionStyle = PARTITION_STYLE_MBR;
    Layout.Layout.PartitionEntry[0].StartingOffset.QuadPart = LOG_PARTITION_OFFSET;
    Layout.Layout.PartitionEntry[0].PartitionLength.QuadPart = LOG_DISK_SIZE - 2 * LOG_PARTITION_OFFSET;
    Layout.Layout.PartitionEntry[0].PartitionNumber = 1;
    Layout.Layout.PartitionEntry[0].RewritePartition = TRUE;
    Layout.Layout.PartitionEntry[0].Mbr.PartitionType = PARTITION_IFS;
    Layout.Layout.PartitionEntry[0].Mbr.RecognizedPartition = TRUE;
    Layout.Layout.PartitionEntry[0].Mbr.HiddenSectors = LOG_PARTITION_OFFSET / 512;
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

static BOOL ReadAt(HANDLE Volume, ULONGLONG Offset, PVOID Buffer, ULONG Length)
{
    LARGE_INTEGER Position;
    DWORD Done;

    Position.QuadPart = (LONGLONG)Offset;
    return SetFilePointerEx(Volume, Position, NULL, FILE_BEGIN) && ReadFile(Volume, Buffer, Length, &Done, NULL) &&
           Done == Length;
}

static BOOL WriteAt(HANDLE Volume, ULONGLONG Offset, const VOID *Buffer, ULONG Length)
{
    LARGE_INTEGER Position;
    DWORD Done;

    Position.QuadPart = (LONGLONG)Offset;
    return SetFilePointerEx(Volume, Position, NULL, FILE_BEGIN) && WriteFile(Volume, Buffer, Length, &Done, NULL) &&
           Done == Length;
}

static VOID ApplyFixup(PUCHAR Record, ULONG Length)
{
    ULONG UsaOffset = *(USHORT *)(Record + 4), UsaCount = *(USHORT *)(Record + 6), Index;

    for (Index = 1; Index < UsaCount && Index * 512 <= Length; Index++)
        memcpy(Record + Index * 512 - 2, Record + UsaOffset + Index * 2, 2);
}

static VOID CommitFixup(PUCHAR Record, ULONG Length)
{
    ULONG UsaOffset = *(USHORT *)(Record + 4), Index;

    *(USHORT *)(Record + UsaOffset) = 1;
    for (Index = 1; Index * 512 <= Length; Index++)
    {
        memcpy(Record + UsaOffset + Index * 2, Record + Index * 512 - 2, 2);
        *(USHORT *)(Record + Index * 512 - 2) = 1;
    }
}

/* The extents of an attribute of a file in the first run of $MFT come from its file record (NTFS on-disk format) */
static ULONG FindExtents(HANDLE Volume, ULONG FileRecord, ULONG Type, PULONG ClusterSize, PULONG FileRecordSize,
                         LOG_EXTENT *Extents, PULONGLONG DataSize)
{
    UCHAR Boot[512], *Record = NULL, *Attribute, *Run;
    ULONG BytesPerSector, RecordSize, Count = 0, AttributeOffset;
    ULONGLONG MftLcn, Lcn = 0;
    CHAR ClustersPerRecord;

    *DataSize = 0;
    *FileRecordSize = 0;
    if (!ReadAt(Volume, 0, Boot, sizeof(Boot)))
        return 0;
    ok(!memcmp(Boot + 3, "NTFS    ", 8), "the volume is not NTFS\n");
    BytesPerSector = *(USHORT *)(Boot + 0x0B);
    *ClusterSize = BytesPerSector * Boot[0x0D];
    MftLcn = *(ULONGLONG *)(Boot + 0x30);
    ClustersPerRecord = (CHAR)Boot[0x40];
    RecordSize = ClustersPerRecord > 0 ? (ULONG)ClustersPerRecord * *ClusterSize : 1u << -ClustersPerRecord;
    if (BytesPerSector < 512 || *ClusterSize == 0 || RecordSize < 1024 || RecordSize > 4096)
        return 0;

    Record = HeapAlloc(GetProcessHeap(), 0, RecordSize);
    if (!Record || !ReadAt(Volume, MftLcn * *ClusterSize + (ULONGLONG)FileRecord * RecordSize, Record, RecordSize) ||
        memcmp(Record, "FILE", 4))
    {
        HeapFree(GetProcessHeap(), 0, Record);
        return 0;
    }

    ApplyFixup(Record, RecordSize);
    *FileRecordSize = RecordSize;

    for (AttributeOffset = *(USHORT *)(Record + 0x14); AttributeOffset + 0x40 <= RecordSize;
         AttributeOffset += *(ULONG *)(Attribute + 4))
    {
        Attribute = Record + AttributeOffset;
        if (*(ULONG *)Attribute == 0xFFFFFFFF || *(ULONG *)(Attribute + 4) == 0)
            break;
        if (*(ULONG *)Attribute != Type || Attribute[8] == 0)
            continue;

        *DataSize = *(ULONGLONG *)(Attribute + 0x30);
        for (Run = Attribute + *(USHORT *)(Attribute + 0x20); *Run && Count < LOG_MAX_EXTENTS;)
        {
            ULONG LengthBytes = *Run & 0xF, OffsetBytes = *Run >> 4, Byte;
            ULONGLONG Length = 0;
            LONGLONG Delta = 0;

            for (Byte = 0; Byte < LengthBytes; Byte++)
                Length |= (ULONGLONG)Run[1 + Byte] << (8 * Byte);
            for (Byte = 0; Byte < OffsetBytes; Byte++)
                Delta |= (LONGLONG)Run[1 + LengthBytes + Byte] << (8 * Byte);
            if (OffsetBytes && (Run[LengthBytes + OffsetBytes] & 0x80))
                Delta |= -1LL << (8 * OffsetBytes);
            Lcn += Delta;
            Extents[Count].Lcn = Lcn;
            Extents[Count].Clusters = Length;
            Count++;
            Run += 1 + LengthBytes + OffsetBytes;
        }
        break;
    }

    HeapFree(GetProcessHeap(), 0, Record);
    return Count;
}

static BOOL FillLogFile(HANDLE Volume, const LOG_EXTENT *Extents, ULONG Count, ULONG ClusterSize, ULONGLONG LogSize)
{
    ULONG Index, Chunk;
    ULONGLONG Left, Offset;
    PUCHAR Fill;
    BOOL Ret = TRUE;

    Fill = HeapAlloc(GetProcessHeap(), 0, LOG_CHUNK);
    if (!Fill)
        Ret = FALSE;
    else
        memset(Fill, 0xFF, LOG_CHUNK);
    Left = LogSize;
    for (Index = 0; Ret && Index < Count && Left; Index++)
    {
        Offset = Extents[Index].Lcn * ClusterSize;
        for (ULONGLONG Run = Extents[Index].Clusters * ClusterSize; Ret && Run && Left;)
        {
            Chunk = (ULONG)min(min(Run, Left), (ULONGLONG)LOG_CHUNK);
            Ret = WriteAt(Volume, Offset, Fill, Chunk);
            Offset += Chunk;
            Run -= Chunk;
            Left -= Chunk;
        }
    }
    ok(Ret && Left == 0, "filling $LogFile failed: error %lu, %I64u bytes left\n", GetLastError(), Left);
    HeapFree(GetProcessHeap(), 0, Fill);
    return Ret && Left == 0 && Count != 0;
}

/* Nothing is formatted or written unless the volume is the one partition of the attached test disk */
static BOOL IsTestVolume(HANDLE Volume)
{
    VOLUME_DISK_EXTENTS Extents;
    DWORD Returned;
    BOOL Ret;

    Ret = DeviceIoControl(Volume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0, &Extents, sizeof(Extents), &Returned, NULL);
    ok(Ret, "volume extents: error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    Ret = TestDisk != MAXDWORD && Extents.NumberOfDiskExtents == 1 && Extents.Extents[0].DiskNumber == TestDisk &&
          Extents.Extents[0].StartingOffset.QuadPart == LOG_PARTITION_OFFSET &&
          Extents.Extents[0].ExtentLength.QuadPart == LOG_DISK_SIZE - 2 * LOG_PARTITION_OFFSET;
    ok(Ret, "the volume is on disk %lu, not on the test disk %lu\n", Extents.Extents[0].DiskNumber, TestDisk);
    return Ret;
}

static HANDLE OpenVolume(WCHAR Letter)
{
    WCHAR Path[] = L"\\\\.\\A:";
    HANDLE Volume;

    Path[4] = Letter;
    Volume = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                         NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "open the volume: error %lu\n", GetLastError());
    if (Volume != INVALID_HANDLE_VALUE && !IsTestVolume(Volume))
    {
        CloseHandle(Volume);
        Volume = INVALID_HANDLE_VALUE;
    }
    return Volume;
}

static BOOL LockAndDismount(HANDLE Volume)
{
    DWORD Returned;
    BOOL Ret;

    Ret = DeviceIoControl(Volume, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Ret, "lock: error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    Ret = DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Ret, "dismount: error %lu\n", GetLastError());
    return Ret;
}

/* An all-0xFF $LogFile is the empty journal mkntfs and ntfs-3g write */
static BOOL EmptyLogFile(WCHAR Letter, PULONGLONG LogSize)
{
    LOG_EXTENT Extents[LOG_MAX_EXTENTS];
    ULONG ClusterSize = 0, RecordSize, Count;
    HANDLE Volume;
    BOOL Ret;

    Volume = OpenVolume(Letter);
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;

    Count = FindExtents(Volume, 2, 0x80, &ClusterSize, &RecordSize, Extents, LogSize);
    ok(Count != 0, "no $LogFile extents found\n");
    Ret = Count != 0 && LockAndDismount(Volume) && FillLogFile(Volume, Extents, Count, ClusterSize, *LogSize);
    CloseHandle(Volume);
    return Ret;
}

/* A handle with attribute access only reads the counters without mounting the volume */
static BOOL BytesRead(PCWSTR Device, PLONGLONG Bytes)
{
    DISK_PERFORMANCE Performance;
    DWORD Returned;
    HANDLE Handle;
    BOOL Ret;

    Handle = CreateFileW(Device, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = DeviceIoControl(Handle, IOCTL_DISK_PERFORMANCE, NULL, 0, &Performance, sizeof(Performance), &Returned, NULL);
    CloseHandle(Handle);
    if (Ret)
        *Bytes = Performance.BytesRead.QuadPart;
    return Ret;
}

static VOID TestMount(WCHAR Letter, PCWSTR Device)
{
    WCHAR Root[] = L"A:\\", FileSystem[MAX_PATH], Volume[] = L"\\\\.\\A:";
    PCWSTR Counters;
    ULONGLONG LogSize = 0;
    LONGLONG Before = 0, After = 0;
    BOOL Ret;

    Root[0] = Letter;
    if (!EmptyLogFile(Letter, &LogSize))
        return;
    ok(LogSize >= 8 * 1024 * 1024, "the $LogFile of an 8 GB volume is only %I64u bytes\n", LogSize);

    Volume[4] = Letter;
    Counters = BytesRead(Volume, &Before) ? Volume : Device;
    trace("volume counters %s\n", Counters == Volume ? "available" : "unavailable");
    ok(Counters == Volume || BytesRead(Device, &Before), "disk counters: error %lu\n", GetLastError());

    /* The first access mounts the volume again */
    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, RTL_NUMBER_OF(FileSystem));
    ok(Ret, "volume information: error %lu\n", GetLastError());
    if (Ret)
        ok(!wcscmp(FileSystem, L"NTFS"), "file system '%ls'\n", FileSystem);

    ok(BytesRead(Counters, &After), "disk counters: error %lu\n", GetLastError());
    trace("mount read %I64d bytes; $LogFile is %I64u bytes\n", After - Before, LogSize);
    ok(After - Before < (LONGLONG)(LogSize / 2), "the mount read %I64d bytes of a volume whose $LogFile is %I64u bytes\n",
       After - Before, LogSize);
}

typedef struct _LOG_WRITER
{
    UCHAR Page[LFS_PAGE];
    ULONGLONG Base;
    ULONG Position;
} LOG_WRITER;

/* The records have the shapes Windows 11 writes; an LSN is the sequence number followed by the offset in the log / 8 */
static PUCHAR AddRecord(LOG_WRITER *Log, PULONGLONG Lsn, ULONGLONG Previous, ULONGLONG UndoNext, ULONG Type,
                        ULONG Transaction, USHORT Flags, ULONG Length)
{
    PUCHAR Record = Log->Page + Log->Position;

    *Lsn = Log->Base + ((LFS_FIRST_PAGE + Log->Position) >> 3);
    memset(Record, 0, LFS_RECORD_HEADER + Length);
    *(ULONGLONG *)Record = *Lsn;
    *(ULONGLONG *)(Record + 0x08) = Previous;
    *(ULONGLONG *)(Record + 0x10) = UndoNext;
    *(ULONG *)(Record + 0x18) = Length;
    *(ULONG *)(Record + 0x20) = Type;
    *(ULONG *)(Record + 0x24) = Transaction;
    *(USHORT *)(Record + 0x28) = Flags;
    Log->Position += LFS_RECORD_HEADER + ((Length + 7) & ~7u);
    return Record + LFS_RECORD_HEADER;
}

static PUCHAR AddOperation(LOG_WRITER *Log, PULONGLONG Lsn, ULONGLONG Previous, ULONGLONG UndoNext, USHORT Flags,
                           USHORT Redo, USHORT Undo, USHORT RedoLength, USHORT UndoLength)
{
    PUCHAR Data = AddRecord(Log, Lsn, Previous, UndoNext, LFS_CLIENT_RECORD, 0x18, Flags,
                            NTFS_LOG_HEADER + RedoLength + UndoLength);

    *(USHORT *)(Data + 0x00) = Redo;
    *(USHORT *)(Data + 0x02) = Undo;
    *(USHORT *)(Data + 0x04) = NTFS_LOG_HEADER;
    *(USHORT *)(Data + 0x06) = RedoLength;
    *(USHORT *)(Data + 0x08) = NTFS_LOG_HEADER + RedoLength;
    *(USHORT *)(Data + 0x0A) = UndoLength;
    *(USHORT *)(Data + 0x0C) = 0x18;
    *(USHORT *)(Data + 0x16) = 2;
    *(ULONGLONG *)(Data + 0x20) = ~0ULL;
    return Data;
}

/* A tail copy carries the offset of the page it stands for, where that page itself would carry its last LSN */
static VOID FinishTailCopy(const LOG_WRITER *Log, ULONGLONG LastEndLsn, PUCHAR Page)
{
    memcpy(Page, Log->Page, LFS_PAGE);
    memcpy(Page, "RCRD", 4);
    *(USHORT *)(Page + 0x04) = 0x28;
    *(USHORT *)(Page + 0x06) = LFS_PAGE / 512 + 1;
    *(ULONGLONG *)(Page + 0x08) = LFS_FIRST_PAGE;
    *(ULONG *)(Page + 0x10) = 1;
    *(USHORT *)(Page + 0x14) = 1;
    *(USHORT *)(Page + 0x16) = 1;
    *(USHORT *)(Page + 0x18) = (USHORT)Log->Position;
    *(ULONGLONG *)(Page + 0x20) = LastEndLsn;
    CommitFixup(Page, LFS_PAGE);
}

static VOID BuildRestartPage(PUCHAR Page, ULONGLONG Lsn, ULONG SequenceBits, ULONGLONG LogSize)
{
    PUCHAR Area = Page + 0x30, Client = Area + 0x40;

    memset(Page, 0, LFS_PAGE);
    memcpy(Page, "RSTR", 4);
    *(USHORT *)(Page + 0x04) = 0x1E;
    *(USHORT *)(Page + 0x06) = LFS_PAGE / 512 + 1;
    *(ULONG *)(Page + 0x10) = LFS_PAGE;
    *(ULONG *)(Page + 0x14) = LFS_PAGE;
    *(USHORT *)(Page + 0x18) = 0x30;
    *(USHORT *)(Page + 0x1A) = 1;
    *(USHORT *)(Page + 0x1C) = 1;

    *(ULONGLONG *)(Area + 0x00) = Lsn;
    *(USHORT *)(Area + 0x08) = 1;
    *(USHORT *)(Area + 0x0A) = 0xFFFF;
    *(ULONG *)(Area + 0x10) = SequenceBits;
    *(USHORT *)(Area + 0x14) = 0xE0;
    *(USHORT *)(Area + 0x16) = 0x40;
    *(ULONGLONG *)(Area + 0x18) = LogSize;
    *(ULONG *)(Area + 0x20) = 0x70;
    *(USHORT *)(Area + 0x24) = LFS_RECORD_HEADER;
    *(USHORT *)(Area + 0x26) = 0x40;
    *(ULONG *)(Area + 0x28) = 1;

    *(ULONGLONG *)(Client + 0x00) = Lsn;
    *(ULONGLONG *)(Client + 0x08) = Lsn;
    *(USHORT *)(Client + 0x10) = 0xFFFF;
    *(USHORT *)(Client + 0x12) = 0xFFFF;
    *(ULONG *)(Client + 0x1C) = 8;
    memcpy(Client + 0x20, L"NTFS", 8);
    CommitFixup(Page, LFS_PAGE);
}

static BOOL ExtentOffset(const LOG_EXTENT *Extents, ULONG Count, ULONG ClusterSize, ULONGLONG Offset, PULONGLONG Position)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Offset < Extents[Index].Clusters * ClusterSize)
        {
            *Position = Extents[Index].Lcn * ClusterSize + Offset;
            return TRUE;
        }
        Offset -= Extents[Index].Clusters * ClusterSize;
    }
    return FALSE;
}

/*
 * Leaves the log as Windows leaves it on removable media that loses power: LFS 1.1, not marked clean, its checkpoint
 * and a committed change of a file's data only in the two tail copies, and the log page they stand for never written.
 */
static BOOL WriteOpenLog(HANDLE Volume, ULONG FileRecord, PCSTR OldText, PCSTR NewText)
{
    static LOG_WRITER Log;
    static UCHAR Pages[4][LFS_PAGE], Record[4096];
    LOG_EXTENT MftExtents[LOG_MAX_EXTENTS], LogExtents[LOG_MAX_EXTENTS];
    ULONG ClusterSize, RecordSize, MftCount, LogCount, Attribute, OffsetBits, Index;
    ULONGLONG MftSize, LogSize, Position, Lsn, NewestLsn, CheckpointLsn, OpenLsn, UpdateLsn, EndLsn;
    PUCHAR Data;
    BOOL Ret;

    MftCount = FindExtents(Volume, 0, 0x80, &ClusterSize, &RecordSize, MftExtents, &MftSize);
    LogCount = FindExtents(Volume, 2, 0x80, &ClusterSize, &RecordSize, LogExtents, &LogSize);
    ok(MftCount != 0 && LogCount != 0 && LogSize >= 1024 * 1024, "%lu $MFT and %lu $LogFile extents, %I64u bytes of log\n",
       MftCount, LogCount, LogSize);
    if (!MftCount || !LogCount || LogSize < 1024 * 1024 ||
        !ExtentOffset(MftExtents, MftCount, ClusterSize, (ULONGLONG)FileRecord * RecordSize, &Position) ||
        !ReadAt(Volume, Position, Record, RecordSize) || memcmp(Record, "FILE", 4))
    {
        ok(FALSE, "file record %lu not found\n", FileRecord);
        return FALSE;
    }
    ApplyFixup(Record, RecordSize);
    for (Attribute = *(USHORT *)(Record + 0x14); *(ULONG *)(Record + Attribute) < 0x80;)
        Attribute += *(ULONG *)(Record + Attribute + 4);
    Ret = *(ULONG *)(Record + Attribute) == 0x80 && Record[Attribute + 8] == 0 &&
          *(ULONG *)(Record + Attribute + 0x10) == TEXT_LENGTH && *(USHORT *)(Record + Attribute + 0x14) == 0x18 &&
          !memcmp(Record + Attribute + 0x18, OldText, TEXT_LENGTH);
    ok(Ret, "the file's data is not where the log record will change it\n");
    if (!Ret)
        return FALSE;

    /* The change is newer than anything on the volume */
    NewestLsn = *(ULONGLONG *)(Record + 0x08);
    if (ExtentOffset(LogExtents, LogCount, ClusterSize, 0, &Lsn) && ReadAt(Volume, Lsn, Pages[0], LFS_PAGE) &&
        !memcmp(Pages[0], "RSTR", 4))
    {
        NewestLsn = max(NewestLsn, *(ULONGLONG *)(Pages[0] + *(USHORT *)(Pages[0] + 0x18)));
    }
    for (OffsetBits = 1; (LogSize >> 3) >> OffsetBits; OffsetBits++);
    Log.Base = ((NewestLsn >> OffsetBits) + 2) << OffsetBits;
    Log.Position = 0x40;
    memset(Log.Page, 0, sizeof(Log.Page));

    Data = AddRecord(&Log, &CheckpointLsn, 0, 0, LFS_CLIENT_RESTART, 0, 0, 0x70);
    *(ULONG *)Data = 1;
    *(ULONGLONG *)(Data + 0x08) = CheckpointLsn;
    *(ULONGLONG *)(Data + 0x48) = CheckpointLsn;
    *(ULONG *)(Data + 0x50) = ClusterSize;
    *(ULONGLONG *)(Data + 0x68) = CheckpointLsn;
    FinishTailCopy(&Log, CheckpointLsn, Pages[2]);

    /* Open $MFT's data */
    Data = AddOperation(&Log, &OpenLsn, 0, 0, 4, 0x1C, 0x00, 0x28, 0) + NTFS_LOG_HEADER;
    *(ULONG *)Data = 0xFFFFFFFF;
    *(ULONG *)(Data + 0x08) = 0x80;
    *(ULONGLONG *)(Data + 0x10) = 1ULL << 48;
    *(ULONGLONG *)(Data + 0x18) = CheckpointLsn;

    /* Update the resident value of the file */
    Data = AddOperation(&Log, &UpdateLsn, OpenLsn, OpenLsn, 0, 0x07, 0x07, TEXT_LENGTH, TEXT_LENGTH);
    *(USHORT *)(Data + 0x0E) = 1;
    *(USHORT *)(Data + 0x10) = (USHORT)Attribute;
    *(USHORT *)(Data + 0x12) = 0x18;
    *(USHORT *)(Data + 0x14) = (USHORT)(Position % ClusterSize / 512);
    *(ULONGLONG *)(Data + 0x18) = (ULONGLONG)FileRecord * RecordSize / ClusterSize;
    *(ULONGLONG *)(Data + 0x20) = Position / ClusterSize;
    memcpy(Data + NTFS_LOG_HEADER, NewText, TEXT_LENGTH);
    memcpy(Data + NTFS_LOG_HEADER + TEXT_LENGTH, OldText, TEXT_LENGTH);

    /* Forget the transaction: the change is committed */
    AddOperation(&Log, &EndLsn, UpdateLsn, 0, 2, 0x1B, 0x01, 0, 0);
    FinishTailCopy(&Log, EndLsn, Pages[3]);

    BuildRestartPage(Pages[0], CheckpointLsn, 64 - OffsetBits, LogSize);
    memcpy(Pages[1], Pages[0], LFS_PAGE);

    Ret = FillLogFile(Volume, LogExtents, LogCount, ClusterSize, LogSize);
    for (Index = 0; Ret && Index < 4; Index++)
    {
        Ret = ExtentOffset(LogExtents, LogCount, ClusterSize, Index * LFS_PAGE, &Position) &&
              WriteAt(Volume, Position, Pages[Index], LFS_PAGE);
    }
    ok(Ret, "writing the log failed: error %lu\n", GetLastError());
    return Ret;
}

static BOOL LeaveLogOpen(WCHAR Letter, ULONG FileRecord, PCSTR OldText, PCSTR NewText)
{
    HANDLE Volume;
    BOOL Ret;

    Volume = OpenVolume(Letter);
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = LockAndDismount(Volume) && WriteOpenLog(Volume, FileRecord, OldText, NewText);
    CloseHandle(Volume);
    return Ret;
}

static VOID TestReplay(WCHAR Letter, PCWSTR Device)
{
    static const CHAR OldText[TEXT_LENGTH + 1] = "before the crash", NewText[TEXT_LENGTH + 1] = "redone by replay";
    WCHAR Path[] = L"A:\\replay.txt", NewPath[] = L"A:\\written.txt";
    BY_HANDLE_FILE_INFORMATION Information;
    CHAR Text[TEXT_LENGTH + 1] = "";
    DWORD Done, Flags = 0;
    HANDLE File;
    BOOL Ret;

    Path[0] = Letter;
    NewPath[0] = Letter;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create the file: error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Ret = WriteFile(File, OldText, TEXT_LENGTH, &Done, NULL) && FlushFileBuffers(File) &&
          GetFileInformationByHandle(File, &Information);
    ok(Ret, "write the file: error %lu\n", GetLastError());
    CloseHandle(File);
    if (!Ret || !LeaveLogOpen(Letter, Information.nFileIndexLow, OldText, NewText))
        return;

    /* The first access mounts the volume again and replays its log */
    Path[3] = 0;
    Ret = GetVolumeInformationW(Path, NULL, 0, NULL, NULL, &Flags, NULL, 0);
    ok(Ret, "volume information: error %lu\n", GetLastError());
    ok(!(Flags & FILE_READ_ONLY_VOLUME), "the volume is read-only\n");
    Path[3] = L'r';

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open the file: error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Ret = ReadFile(File, Text, TEXT_LENGTH, &Done, NULL);
        ok(Ret && Done == TEXT_LENGTH, "read %lu bytes: error %lu\n", Done, GetLastError());
        ok(!strcmp(Text, NewText), "the file holds '%s'\n", Text);
        CloseHandle(File);
    }

    File = CreateFileW(NewPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create a file on the replayed volume: error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

typedef enum
{
    DamageNode,
    DamageRoot,
    DamageMft,
    DamageMirror,
    DamageUpcase
} NTFS_DAMAGE;

#define DAMAGE_FILES 60

static PUCHAR FindAttribute(PUCHAR Record, ULONG Length, ULONG Type)
{
    ULONG Offset;

    for (Offset = *(USHORT *)(Record + 0x14); Offset + 0x18 <= Length; Offset += *(ULONG *)(Record + Offset + 4))
    {
        if (*(ULONG *)(Record + Offset) == Type)
            return Record + Offset;
        if (*(ULONG *)(Record + Offset) == 0xFFFFFFFF || *(ULONG *)(Record + Offset + 4) == 0)
            break;
    }
    return NULL;
}

/* Walks down to the first entry that separates two blocks, names it and damages the block before it */
static BOOL DamageIndexBlock(HANDLE Volume, ULONG Directory, PUCHAR Header, PWCHAR Name)
{
    static UCHAR Node[4096];
    LOG_EXTENT Extents[LOG_MAX_EXTENTS];
    ULONG ClusterSize, RecordSize, Count, Depth;
    ULONGLONG Size, Position;
    PUCHAR Entry;

    Count = FindExtents(Volume, Directory, 0xA0, &ClusterSize, &RecordSize, Extents, &Size);
    for (Depth = 0; Count && Depth < 4; Depth++)
    {
        Entry = Header + *(ULONG *)Header;
        if (!(Entry[0x0C] & 1))
            break;
        if (!(Entry[0x0C] & 2))
        {
            memcpy(Name, Entry + 0x52, Entry[0x50] * sizeof(WCHAR));
            Name[Entry[0x50]] = 0;
        }
        if (!ExtentOffset(Extents, Count, ClusterSize, *(ULONGLONG *)(Entry + *(USHORT *)(Entry + 8) - 8) * ClusterSize,
                          &Position) ||
            !ReadAt(Volume, Position, Node, sizeof(Node)) || memcmp(Node, "INDX", 4))
        {
            break;
        }
        if (Name[0])
        {
            *(ULONG *)(Node + 0x1C) = 0x00400000;
            return WriteAt(Volume, Position, Node, sizeof(Node));
        }
        ApplyFixup(Node, sizeof(Node));
        Header = Node + 0x18;
    }
    return FALSE;
}

static BOOL DamageVolume(HANDLE Volume, NTFS_DAMAGE Damage, ULONG Directory, PWCHAR Name)
{
    static const ULONG Files[] = { 0, 0, 0, 1, 10 };
    static const ULONG Types[] = { 0x90, 0x90, 0x10, 0, 0x80 };
    static UCHAR Record[4096];
    LOG_EXTENT Extents[LOG_MAX_EXTENTS];
    ULONG ClusterSize, RecordSize, Count, Number;
    ULONGLONG Size, Position;
    PUCHAR Attribute;
    BOOL Ret;

    Number = Damage < DamageMft ? Directory : Files[Damage];
    Count = FindExtents(Volume, 0, 0x80, &ClusterSize, &RecordSize, Extents, &Size);
    Ret = Count && ExtentOffset(Extents, Count, ClusterSize, (ULONGLONG)Number * RecordSize, &Position) &&
          ReadAt(Volume, Position, Record, RecordSize) && !memcmp(Record, "FILE", 4);
    ok(Ret, "file record %lu not found\n", Number);
    if (!Ret)
        return FALSE;
    if (Damage == DamageMirror)
    {
        memcpy(Record, "BAAD", 4);
        return WriteAt(Volume, Position, Record, RecordSize);
    }

    ApplyFixup(Record, RecordSize);
    Attribute = FindAttribute(Record, RecordSize, Types[Damage]);
    ok(Attribute != NULL, "file record %lu lacks an attribute\n", Number);
    if (!Attribute)
        return FALSE;
    if (Damage == DamageUpcase)
    {
        /* The characters below U+0800 */
        *(ULONGLONG *)(Attribute + 0x30) = 0x1000;
        *(ULONGLONG *)(Attribute + 0x38) = 0x1000;
        CommitFixup(Record, RecordSize);
        return WriteAt(Volume, Position, Record, RecordSize);
    }
    Attribute += *(USHORT *)(Attribute + 0x14);
    if (Damage == DamageNode)
        return DamageIndexBlock(Volume, Directory, Attribute + 0x10, Name);
    if (Damage == DamageMft)
    {
        *(ULONG *)(Attribute + 0x20) |= FILE_ATTRIBUTE_SPARSE_FILE;
    }
    else
    {
        *(ULONG *)(Attribute + 0x10) = 0xFFFFFF00;
        *(ULONG *)(Attribute + 0x14) = 0xFFFFFFF8;
    }
    CommitFixup(Record, RecordSize);
    return WriteAt(Volume, Position, Record, RecordSize);
}

/* A volume with one wrong size or flag refuses what needs it and stays usable */
static VOID TestDamage(WCHAR Letter, NTFS_DAMAGE Damage)
{
    static const PCSTR Names[] = { "index block", "index root", "$MFT attributes", "$MFTMirr record", "$UpCase size" };
    WCHAR Root[] = L"A:\\", Path[MAX_PATH], Name[MAX_PATH] = L"";
    BY_HANDLE_FILE_INFORMATION Information;
    WIN32_FIND_DATAW Data;
    BOOL Damaged = Damage == DamageNode || Damage == DamageRoot;
    DWORD Flags = 0, Error, Index, Seen = 0;
    HANDLE Handle;
    BOOL Ret;

    Root[0] = Letter;
    _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsd", Root);
    ok(CreateDirectoryW(Path, NULL), "create the directory: error %lu\n", GetLastError());
    for (Index = 0; Index < DAMAGE_FILES; Index++)
    {
        _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsd\\a_rather_long_file_name_%02lu.txt", Root, Index);
        Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            break;
        CloseHandle(Handle);
    }
    ok(Index == DAMAGE_FILES, "created %lu files: error %lu\n", Index, GetLastError());
    _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsd", Root);
    Handle = CreateFileW(Path, 0, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    Ret = Handle != INVALID_HANDLE_VALUE && GetFileInformationByHandle(Handle, &Information);
    ok(Ret, "query the directory: error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
    if (!Ret)
        return;

    Handle = OpenVolume(Letter);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    Ret = LockAndDismount(Handle) && DamageVolume(Handle, Damage, Information.nFileIndexLow, Name);
    CloseHandle(Handle);
    ok(Ret, "could not change the %s\n", Names[Damage]);
    if (!Ret)
        return;

    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, NULL, 0);
    ok(Ret, "%s: mount: error %lu\n", Names[Damage], GetLastError());
    ok(!(Flags & FILE_READ_ONLY_VOLUME), "%s: the volume is read-only\n", Names[Damage]);

    if (Name[0])
    {
        _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsd\\%ls", Root, Name);
        SetLastError(0);
        Ret = DeleteFileW(Path);
        /* The entry goes when the handle closes, which has no way to report a failure */
        ok(Ret ? GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES : GetLastError() == ERROR_FILE_CORRUPT,
           "%s: delete '%ls': got %d, error %lu\n", Names[Damage], Name, Ret, GetLastError());
    }

    _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsd\\A_RATHER*", Root);
    SetLastError(0);
    Handle = FindFirstFileW(Path, &Data);
    Error = GetLastError();
    if (Handle != INVALID_HANDLE_VALUE)
    {
        do
            Seen++;
        while (Seen < 2 * DAMAGE_FILES && FindNextFileW(Handle, &Data));
        Error = GetLastError();
        FindClose(Handle);
    }
    if (Damaged)
        ok(Error == ERROR_FILE_CORRUPT, "%s: listed %lu entries: error %lu\n", Names[Damage], Seen, Error);
    else
        ok(Seen == DAMAGE_FILES && Error == ERROR_NO_MORE_FILES, "%s: listed %lu entries: error %lu\n", Names[Damage],
           Seen, Error);

    _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsd", Root);
    ok(!RemoveDirectoryW(Path), "%s: removed a directory with files\n", Names[Damage]);

    /* The rest of the volume still works */
    _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsnew.txt", Root);
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s: create a file: error %lu\n", Names[Damage], GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        Ret = WriteFile(Handle, Path, sizeof(Path), &Error, NULL) && FlushFileBuffers(Handle);
        ok(Ret, "%s: write a file: error %lu\n", Names[Damage], GetLastError());
        CloseHandle(Handle);
    }
    Ret = SetVolumeLabelW(Root, L"CHANGED");
    ok(Ret, "%s: set the label: error %lu\n", Names[Damage], GetLastError());
}

static VOID TestDamagedNode(WCHAR Letter, PCWSTR Device)
{
    TestDamage(Letter, DamageNode);
}

static VOID TestDamagedRoot(WCHAR Letter, PCWSTR Device)
{
    TestDamage(Letter, DamageRoot);
}

static VOID TestDamagedMft(WCHAR Letter, PCWSTR Device)
{
    TestDamage(Letter, DamageMft);
}

static VOID TestDamagedMirror(WCHAR Letter, PCWSTR Device)
{
    TestDamage(Letter, DamageMirror);
}

static VOID TestDamagedUpcase(WCHAR Letter, PCWSTR Device)
{
    TestDamage(Letter, DamageUpcase);
}

#define SHRINK_FILE_SIZE (4 * 1024 * 1024)
#define SHRINK_BYTES (2ULL * 1024 * 1024 * 1024)

static HANDLE OpenForBackup(PCWSTR Path, DWORD Access)
{
    return CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static BOOL FillFile(PCWSTR Path, PUCHAR Data)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    DWORD Done = 0;
    BOOL Ret;

    ok(File != INVALID_HANDLE_VALUE, "create %ls: error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Data, SHRINK_FILE_SIZE, &Done, NULL) && Done == SHRINK_FILE_SIZE && FlushFileBuffers(File);
    ok(Ret, "write %ls: error %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Ret;
}

/* Puts the whole file at the given distance from the end of the volume */
static BOOL MoveToEnd(HANDLE Volume, PCWSTR Path, const NTFS_VOLUME_DATA_BUFFER *Data, ULONGLONG Distance)
{
    STARTING_VCN_INPUT_BUFFER Start = { { { 0 } } };
    RETRIEVAL_POINTERS_BUFFER Extents;
    MOVE_FILE_DATA Move;
    DWORD Returned;
    BOOL Ret;

    Move.FileHandle = OpenForBackup(Path, FILE_READ_ATTRIBUTES);
    ok(Move.FileHandle != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Path, GetLastError());
    if (Move.FileHandle == INVALID_HANDLE_VALUE)
        return FALSE;
    Move.StartingVcn.QuadPart = 0;
    Move.StartingLcn.QuadPart = Data->TotalClusters.QuadPart - (Distance + SHRINK_FILE_SIZE) / Data->BytesPerCluster;
    Move.ClusterCount = SHRINK_FILE_SIZE / Data->BytesPerCluster;
    Ret = DeviceIoControl(Volume, FSCTL_MOVE_FILE, &Move, sizeof(Move), NULL, 0, &Returned, NULL);
    ok(Ret, "move %ls: error %lu\n", Path, GetLastError());
    Ret = Ret && DeviceIoControl(Move.FileHandle, FSCTL_GET_RETRIEVAL_POINTERS, &Start, sizeof(Start), &Extents,
                                 sizeof(Extents), &Returned, NULL);
    ok(Ret && Extents.ExtentCount == 1 && Extents.Extents[0].Lcn.QuadPart == Move.StartingLcn.QuadPart,
       "%ls is not at the end of the volume\n", Path);
    CloseHandle(Move.FileHandle);
    return Ret;
}

static VOID DenyEverybody(PCWSTR Path)
{
    ACL Empty;
    DWORD Error;

    ok(InitializeAcl(&Empty, sizeof(Empty), ACL_REVISION), "empty ACL: error %lu\n", GetLastError());
    Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                  NULL, NULL, &Empty, NULL);
    ok(Error == ERROR_SUCCESS, "protect %ls: got %lu\n", Path, Error);
}

/* A shrink has to move what nobody may open too, as Windows keeps its restore points in such a directory */
static VOID TestShrink(WCHAR Letter, PCWSTR Device)
{
    WCHAR Directory[] = L"A:\\closed", Closed[] = L"A:\\closed\\file.bin", Open[] = L"A:\\open.bin", NtPath[] = L"\\??\\A:";
    PCWSTR const Files[] = { Closed, Open };
    NTFS_VOLUME_DATA_BUFFER Data;
    UNICODE_STRING VolumePath;
    VOLRESIZE_INFO Before, After;
    BOOLEAN Backup, WasEnabled = TRUE;
    PUCHAR Written, Read;
    HANDLE Volume, File;
    DWORD Returned;
    NTSTATUS Status;
    ULONG Index;
    BOOL Ret;

    Directory[0] = Closed[0] = Open[0] = NtPath[4] = Letter;
    RtlInitUnicodeString(&VolumePath, NtPath);
    ok_hex(RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, FALSE, FALSE, &Backup), STATUS_SUCCESS);

    Written = HeapAlloc(GetProcessHeap(), 0, SHRINK_FILE_SIZE);
    Read = HeapAlloc(GetProcessHeap(), 0, SHRINK_FILE_SIZE);
    Volume = OpenVolume(Letter);
    if (!Written || !Read || Volume == INVALID_HANDLE_VALUE)
    {
        ok(FALSE, "the test cannot start\n");
        return;
    }
    for (Index = 0; Index < SHRINK_FILE_SIZE; Index++)
        Written[Index] = (UCHAR)(Index * 7 + (Index >> 12));
    Ret = DeviceIoControl(Volume, FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0, &Data, sizeof(Data), &Returned, NULL);
    ok(Ret, "volume data: error %lu\n", GetLastError());
    Ret = Ret && CreateDirectoryW(Directory, NULL) && FillFile(Closed, Written) && FillFile(Open, Written) &&
          MoveToEnd(Volume, Closed, &Data, 64 * 1024 * 1024) && MoveToEnd(Volume, Open, &Data, 32 * 1024 * 1024);
    CloseHandle(Volume);
    ok(Ret, "the files are not at the end of the volume\n");
    if (!Ret)
        return;
    DenyEverybody(Closed);
    DenyEverybody(Directory);

    File = OpenForBackup(Directory, FILE_LIST_DIRECTORY);
    ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED, "the directory is not closed: error %lu\n",
       GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    ok_hex(VolResizeQuery(&VolumePath, &Before), STATUS_SUCCESS);
    ok(Before.MaxReclaimableBytes > SHRINK_BYTES, "only %I64u bytes can be reclaimed\n", Before.MaxReclaimableBytes);
    Status = VolResizeShrink(&VolumePath, SHRINK_BYTES, NULL, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    ok_hex(VolResizeQuery(&VolumePath, &After), STATUS_SUCCESS);
    ok(After.PartitionBytes == Before.PartitionBytes - SHRINK_BYTES, "the partition has %I64u bytes after %I64u\n",
       After.PartitionBytes, Before.PartitionBytes);
    ok(After.VolumeBytes <= After.PartitionBytes, "the volume has %I64u bytes in a partition of %I64u\n", After.VolumeBytes,
       After.PartitionBytes);

    ok_hex(RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &WasEnabled), STATUS_SUCCESS);
    ok(!WasEnabled, "the shrink left the backup privilege enabled\n");
    for (Index = 0; Index < RTL_NUMBER_OF(Files); Index++)
    {
        File = OpenForBackup(Files[Index], GENERIC_READ);
        ok(File != INVALID_HANDLE_VALUE, "open %ls: error %lu\n", Files[Index], GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            continue;
        memset(Read, 0, SHRINK_FILE_SIZE);
        Ret = ReadFile(File, Read, SHRINK_FILE_SIZE, &Returned, NULL) && Returned == SHRINK_FILE_SIZE;
        ok(Ret && !memcmp(Read, Written, SHRINK_FILE_SIZE), "%ls changed: read %lu bytes, error %lu\n", Files[Index],
           Returned, GetLastError());
        CloseHandle(File);
    }
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, Backup, FALSE, &WasEnabled);
    HeapFree(GetProcessHeap(), 0, Written);
    HeapFree(GetProcessHeap(), 0, Read);
}

static BOOL FormatVolume(PLOG_FORMAT_EX pFormatEx, WCHAR Letter, PCWSTR Directory)
{
    WCHAR Root[] = L"A:\\", LogPath[MAX_PATH];
    HANDLE Volume;

    Volume = OpenVolume(Letter);
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(Volume);

    Root[0] = Letter;
    FormatSucceeded = FALSE;
    pFormatEx(Root, 0xC, L"NTFS", L"LNTLOG", TRUE, 0, FormatCallback);
    if (!FormatSucceeded)
    {
        lstrcpyW(LogPath, Directory);
        lstrcatW(LogPath, L"\\format.txt");
        FormatSucceeded = FormatWithCommand(Letter, LogPath);
    }
    ok(FormatSucceeded, "formatting %ls failed\n", Root);
    return FormatSucceeded;
}

/* Returns whether the disk is detached again, so that its file can go */
static BOOL RunOnAttachedDisk(HANDLE Disk, PLOG_FORMAT_EX pFormatEx, PCWSTR Directory, VOID (*Test)(WCHAR, PCWSTR))
{
    static const WCHAR Prefix[] = L"\\\\.\\PhysicalDrive";
    WCHAR Device[MAX_PATH] = L"";
    ULONG Size = sizeof(Device);
    WCHAR Letter;
    DWORD Error;
    BOOL Ret;

    Error = pAttachVirtualDisk(Disk, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "attach: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return TRUE;

    Error = pGetVirtualDiskPhysicalPath(Disk, &Size, Device);
    Ret = Error == ERROR_SUCCESS && !_wcsnicmp(Device, Prefix, RTL_NUMBER_OF(Prefix) - 1);
    ok(Ret, "physical path: got %lu, '%ls'\n", Error, Device);
    if (Ret)
    {
        TestDisk = wcstoul(Device + RTL_NUMBER_OF(Prefix) - 1, NULL, 10);
        if (Partition(Device))
        {
            Letter = FindLetter(TestDisk);
            ok(Letter != 0, "no drive letter for the partition\n");
            if (Letter && FormatVolume(pFormatEx, Letter, Directory))
                Test(Letter, Device);
        }
        TestDisk = MAXDWORD;
    }

    Error = pDetachVirtualDisk(Disk, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "detach: got %lu\n", Error);
    if (Error != ERROR_SUCCESS || !Ret)
        return Error == ERROR_SUCCESS;
    Ret = WaitDevice(Device, FALSE);
    ok(Ret, "%ls is still there after the detach\n", Device);
    return Ret;
}

static VOID RunInDirectory(PCWSTR Directory, PLOG_FORMAT_EX pFormatEx, VOID (*Test)(WCHAR, PCWSTR))
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    WCHAR Path[MAX_PATH];
    HANDLE Handle;
    BOOL Detached;
    DWORD Error;

    lstrcpyW(Path, Directory);
    lstrcatW(Path, L"\\log.vhd");
    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    Type.VendorId = VendorMicrosoft;
    memset(&Parameters, 0, sizeof(Parameters));
    Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.MaximumSize = LOG_DISK_SIZE;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, CREATE_VIRTUAL_DISK_FLAG_NONE, 0, &Parameters,
                               NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "create: got %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Detached = RunOnAttachedDisk(Handle, pFormatEx, Directory, Test);
    CloseHandle(Handle);
    if (Detached)
        ok(DeleteFileW(Path), "delete %ls: error %lu\n", Path, GetLastError());
}

static VOID RunOnNtfsVolume(VOID (*Test)(WCHAR Letter, PCWSTR Device))
{
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH];
    DWORD Counter = 1, OldCounter = 0, Size = sizeof(OldCounter);
    PLOG_FORMAT_EX pFormatEx;
    LSTATUS OldStatus;
    HMODULE Fmifs;

    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    pCreateVirtualDisk = (void *)GetProcAddress(GetModuleHandleW(L"virtdisk.dll"), "CreateVirtualDisk");
    Fmifs = LoadLibraryW(L"fmifs.dll");
    pFormatEx = Fmifs ? (PLOG_FORMAT_EX)GetProcAddress(Fmifs, "FormatEx") : NULL;
    ok(pCreateVirtualDisk != NULL && pFormatEx != NULL, "CreateVirtualDisk or FormatEx is missing\n");
    if (!pCreateVirtualDisk || !pFormatEx)
        return;

    OldStatus = RegGetValueW(HKEY_LOCAL_MACHINE, PartmgrKey, L"EnableCounterForIoctl", RRF_RT_REG_DWORD, NULL, &OldCounter,
                             &Size);
    ok(OldStatus == ERROR_SUCCESS || OldStatus == ERROR_FILE_NOT_FOUND, "read EnableCounterForIoctl: got %ld\n", OldStatus);
    if (OldStatus != ERROR_SUCCESS && OldStatus != ERROR_FILE_NOT_FOUND)
        return;

    /* The unique file only reserves a name for the directory of this run */
    if (!GetTempPathW(RTL_NUMBER_OF(Temp), Temp) || !GetTempFileNameW(Temp, L"ntl", 0, Directory) ||
        !DeleteFileW(Directory) || !CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "create a directory for the test: error %lu\n", GetLastError());
        return;
    }

    /* Disk counters answer IOCTL_DISK_PERFORMANCE only once they are enabled for it (diskperf -y) */
    ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, PartmgrKey, L"EnableCounterForIoctl", REG_DWORD, &Counter, sizeof(Counter)),
            ERROR_SUCCESS);

    RunInDirectory(Directory, pFormatEx, Test);

    if (OldStatus == ERROR_SUCCESS)
        ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, PartmgrKey, L"EnableCounterForIoctl", REG_DWORD, &OldCounter,
                                sizeof(OldCounter)), ERROR_SUCCESS);
    else
        ok_long(RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, PartmgrKey, L"EnableCounterForIoctl"), ERROR_SUCCESS);
    ok(RemoveDirectoryW(Directory), "remove %ls: error %lu\n", Directory, GetLastError());
}

START_TEST(NtfsLogMount)
{
    RunOnNtfsVolume(TestMount);
}

START_TEST(NtfsLogReplay)
{
    RunOnNtfsVolume(TestReplay);
}

START_TEST(NtfsDamagedVolume)
{
    static VOID (* const Tests[])(WCHAR, PCWSTR) = { TestDamagedNode, TestDamagedRoot, TestDamagedMft, TestDamagedMirror,
                                                          TestDamagedUpcase };
    char **Arguments;
    ULONG Index;

    /* One case can be named by its number */
    if (winetest_get_mainargs(&Arguments) > 2)
    {
        Index = atoi(Arguments[2]);
        if (Index < RTL_NUMBER_OF(Tests))
            RunOnNtfsVolume(Tests[Index]);
        return;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
        RunOnNtfsVolume(Tests[Index]);
}

START_TEST(NtfsShrink)
{
    RunOnNtfsVolume(TestShrink);
}
