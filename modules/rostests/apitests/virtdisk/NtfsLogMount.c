/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that mounting an NTFS volume with an empty $LogFile reads only the start of the log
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
static BOOLEAN FormatSucceeded;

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

/* The extents of $LogFile come from its file record, MFT entry 2 (NTFS on-disk format) */
static ULONG FindLogFile(HANDLE Volume, PULONG ClusterSize, LOG_EXTENT *Extents, PULONGLONG LogSize)
{
    UCHAR Boot[512], *Record = NULL, *Attribute, *Run;
    ULONG BytesPerSector, RecordSize, Count = 0, Index, UsaOffset, UsaCount, AttributeOffset;
    ULONGLONG MftLcn, Lcn = 0;
    CHAR ClustersPerRecord;

    *LogSize = 0;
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
    if (!Record || !ReadAt(Volume, MftLcn * *ClusterSize + 2ULL * RecordSize, Record, RecordSize) ||
        memcmp(Record, "FILE", 4))
    {
        HeapFree(GetProcessHeap(), 0, Record);
        return 0;
    }

    UsaOffset = *(USHORT *)(Record + 4);
    UsaCount = *(USHORT *)(Record + 6);
    for (Index = 1; Index < UsaCount && Index * BytesPerSector <= RecordSize; Index++)
        memcpy(Record + Index * BytesPerSector - 2, Record + UsaOffset + Index * 2, 2);

    for (AttributeOffset = *(USHORT *)(Record + 0x14); AttributeOffset + 0x40 <= RecordSize;
         AttributeOffset += *(ULONG *)(Attribute + 4))
    {
        Attribute = Record + AttributeOffset;
        if (*(ULONG *)Attribute == 0xFFFFFFFF || *(ULONG *)(Attribute + 4) == 0)
            break;
        if (*(ULONG *)Attribute != 0x80 || Attribute[8] == 0)
            continue;

        *LogSize = *(ULONGLONG *)(Attribute + 0x30);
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

/* An all-0xFF $LogFile is the empty journal mkntfs and ntfs-3g write */
static BOOL EmptyLogFile(WCHAR Letter, PULONGLONG LogSize)
{
    WCHAR Path[] = L"\\\\.\\A:";
    LOG_EXTENT Extents[LOG_MAX_EXTENTS];
    ULONG ClusterSize = 0, Count, Index, Chunk;
    ULONGLONG Left, Offset;
    DWORD Returned;
    HANDLE Volume;
    PUCHAR Fill;
    BOOL Ret = TRUE;

    Path[4] = Letter;
    Volume = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
                         NULL);
    ok(Volume != INVALID_HANDLE_VALUE, "open the volume: error %lu\n", GetLastError());
    if (Volume == INVALID_HANDLE_VALUE)
        return FALSE;

    Count = FindLogFile(Volume, &ClusterSize, Extents, LogSize);
    ok(Count != 0, "no $LogFile extents found\n");
    ok(DeviceIoControl(Volume, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL), "lock: error %lu\n", GetLastError());
    ok(DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &Returned, NULL), "dismount: error %lu\n",
       GetLastError());

    Fill = HeapAlloc(GetProcessHeap(), 0, LOG_CHUNK);
    if (!Fill)
        Ret = FALSE;
    else
        memset(Fill, 0xFF, LOG_CHUNK);
    Left = *LogSize;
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
    CloseHandle(Volume);
    return Ret && Left == 0 && Count != 0;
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

START_TEST(NtfsLogMount)
{
    WCHAR Path[MAX_PATH], Device[MAX_PATH], Root[] = L"A:\\";
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    PLOG_FORMAT_EX pFormatEx;
    ULONG Size, Number;
    HMODULE Fmifs;
    HANDLE Handle;
    WCHAR Letter;
    DWORD Error, Counter;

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

    /* Disk counters answer IOCTL_DISK_PERFORMANCE only once they are enabled for it (diskperf -y) */
    Counter = 1;
    RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\Partmgr",
                    L"EnableCounterForIoctl", REG_DWORD, &Counter, sizeof(Counter));

    GetTempPathW(MAX_PATH, Path);
    lstrcatW(Path, L"lntntfslog.vhd");
    DeleteFileW(Path);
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
                pFormatEx(Root, 0xC, L"NTFS", L"LNTLOG", TRUE, 0, FormatCallback);
                if (!FormatSucceeded)
                {
                    lstrcpyW(wcsrchr(Path, L'\\') + 1, L"lntntfslog.txt");
                    FormatSucceeded = FormatWithCommand(Letter, Path);
                    lstrcpyW(wcsrchr(Path, L'\\') + 1, L"lntntfslog.vhd");
                }
                ok(FormatSucceeded, "formatting %ls failed\n", Root);
                if (FormatSucceeded)
                    TestMount(Letter, Device);
            }
        }
        pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
        WaitDevice(Device, FALSE);
    }
    CloseHandle(Handle);
    DeleteFileW(Path);
}
