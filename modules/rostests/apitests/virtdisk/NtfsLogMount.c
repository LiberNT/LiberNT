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

/* The extents of a system file's data come from its file record (NTFS on-disk format) */
static ULONG FindSystemFile(HANDLE Volume, ULONG FileRecord, PULONG ClusterSize, PULONG FileRecordSize, LOG_EXTENT *Extents,
                            PULONGLONG DataSize)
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
        if (*(ULONG *)Attribute != 0x80 || Attribute[8] == 0)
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

    Count = FindSystemFile(Volume, 2, &ClusterSize, &RecordSize, Extents, LogSize);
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

    MftCount = FindSystemFile(Volume, 0, &ClusterSize, &RecordSize, MftExtents, &MftSize);
    LogCount = FindSystemFile(Volume, 2, &ClusterSize, &RecordSize, LogExtents, &LogSize);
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
