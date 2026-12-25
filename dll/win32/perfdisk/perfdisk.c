/*
 * PROJECT:     LiberNT Disk Performance Counters
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PhysicalDisk and LogicalDisk performance objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <winperf.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>

#include <perfprov.h>

#define OBJECT_PHYSICAL_DISK 234
#define OBJECT_LOGICAL_DISK 236
#define TIME_FREQUENCY 10000000
#define DRIVE_COUNT 26
#define NO_DISK MAXDWORD

typedef enum _DISK_FIELD
{
    FieldFreeMegabytes,
    FieldTotalMegabytes,
    FieldQueueDepth,
    FieldDiskShare,
    FieldReadShare,
    FieldWriteShare,
    FieldIdleShare,
    FieldTime,
    FieldDiskTime,
    FieldReadTime,
    FieldWriteTime,
    FieldDiskTicks,
    FieldReadTicks,
    FieldWriteTicks,
    FieldTransfers,
    FieldReads,
    FieldWrites,
    FieldBytes,
    FieldBytesRead,
    FieldBytesWritten,
    FieldSplits,
    FieldCount
} DISK_FIELD;

typedef struct _DISK_INSTANCE
{
    WCHAR Name[MAX_PATH];
    DWORD Number;
    ULONGLONG Fields[FieldCount];
} DISK_INSTANCE, *PDISK_INSTANCE;

typedef struct _DISK_LIST
{
    PDISK_INSTANCE Items;
    DWORD Count;
    DWORD Capacity;
} DISK_LIST, *PDISK_LIST;

static const PERF_COUNTER_LAYOUT LogicalCounters[] =
{
    { 408, 409, 0, PERF_DETAIL_NOVICE, PERF_RAW_FRACTION, 4, 4 },
    { 408, 409, 0, PERF_DETAIL_NOVICE, PERF_RAW_BASE, 4, 8 },
    { 410, 411, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_RAWCOUNT, 4, 12 },
    { 198, 199, 1, PERF_DETAIL_NOVICE, PERF_COUNTER_RAWCOUNT, 4, 16 },
    { 200, 201, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_100NS_TIMER, 8, 24 },
    { 200, 201, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 184 },
    { 1400, 1401, 2, PERF_DETAIL_NOVICE, PERF_COUNTER_100NS_QUEUELEN_TYPE, 8, 32 },
    { 202, 203, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_100NS_TIMER, 8, 40 },
    { 202, 203, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 184 },
    { 1402, 1403, 2, PERF_DETAIL_NOVICE, PERF_COUNTER_100NS_QUEUELEN_TYPE, 8, 48 },
    { 204, 205, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_100NS_TIMER, 8, 56 },
    { 204, 205, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 184 },
    { 1404, 1405, 2, PERF_DETAIL_NOVICE, PERF_COUNTER_100NS_QUEUELEN_TYPE, 8, 64 },
    { 206, 207, 3, PERF_DETAIL_ADVANCED, PERF_AVERAGE_TIMER, 8, 72 },
    { 206, 207, 0, PERF_DETAIL_ADVANCED, PERF_AVERAGE_BASE, 4, 20 },
    { 208, 209, 3, PERF_DETAIL_ADVANCED, PERF_AVERAGE_TIMER, 8, 80 },
    { 208, 209, 0, PERF_DETAIL_ADVANCED, PERF_AVERAGE_BASE, 4, 96 },
    { 210, 211, 3, PERF_DETAIL_ADVANCED, PERF_AVERAGE_TIMER, 8, 88 },
    { 210, 211, 0, PERF_DETAIL_ADVANCED, PERF_AVERAGE_BASE, 4, 100 },
    { 212, 213, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 104 },
    { 214, 215, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 108 },
    { 216, 217, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 112 },
    { 218, 219, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 120 },
    { 220, 221, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 128 },
    { 222, 223, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 136 },
    { 224, 225, -2, PERF_DETAIL_EXPERT, PERF_AVERAGE_BULK, 8, 144 },
    { 224, 225, 0, PERF_DETAIL_EXPERT, PERF_AVERAGE_BASE, 4, 116 },
    { 226, 227, -2, PERF_DETAIL_EXPERT, PERF_AVERAGE_BULK, 8, 152 },
    { 226, 227, 0, PERF_DETAIL_EXPERT, PERF_AVERAGE_BASE, 4, 168 },
    { 228, 229, -2, PERF_DETAIL_EXPERT, PERF_AVERAGE_BULK, 8, 160 },
    { 228, 229, 0, PERF_DETAIL_EXPERT, PERF_AVERAGE_BASE, 4, 172 },
    { 1482, 1483, 0, PERF_DETAIL_ADVANCED, PERF_PRECISION_100NS_TIMER, 8, 176 },
    { 1482, 1483, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 184 },
    { 1484, 1485, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_COUNTER, 4, 192 },
};

static const BYTE LogicalFields[] =
{
    FieldFreeMegabytes,
    FieldTotalMegabytes,
    FieldFreeMegabytes,
    FieldQueueDepth,
    FieldDiskShare,
    FieldTime,
    FieldDiskTime,
    FieldReadShare,
    FieldTime,
    FieldReadTime,
    FieldWriteShare,
    FieldTime,
    FieldWriteTime,
    FieldDiskTicks,
    FieldTransfers,
    FieldReadTicks,
    FieldReads,
    FieldWriteTicks,
    FieldWrites,
    FieldTransfers,
    FieldReads,
    FieldWrites,
    FieldBytes,
    FieldBytesRead,
    FieldBytesWritten,
    FieldBytes,
    FieldTransfers,
    FieldBytesRead,
    FieldReads,
    FieldBytesWritten,
    FieldWrites,
    FieldIdleShare,
    FieldTime,
    FieldSplits,
};

static const PERF_COUNTER_LAYOUT PhysicalCounters[] =
{
    { 198, 199, 1, PERF_DETAIL_NOVICE, PERF_COUNTER_RAWCOUNT, 4, 4 },
    { 200, 201, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_100NS_TIMER, 8, 8 },
    { 200, 201, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 168 },
    { 1400, 1401, 2, PERF_DETAIL_NOVICE, PERF_COUNTER_100NS_QUEUELEN_TYPE, 8, 16 },
    { 202, 203, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_100NS_TIMER, 8, 24 },
    { 202, 203, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 168 },
    { 1402, 1403, 2, PERF_DETAIL_NOVICE, PERF_COUNTER_100NS_QUEUELEN_TYPE, 8, 32 },
    { 204, 205, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_100NS_TIMER, 8, 40 },
    { 204, 205, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 168 },
    { 1404, 1405, 2, PERF_DETAIL_NOVICE, PERF_COUNTER_100NS_QUEUELEN_TYPE, 8, 48 },
    { 206, 207, 3, PERF_DETAIL_ADVANCED, PERF_AVERAGE_TIMER, 8, 56 },
    { 206, 207, 0, PERF_DETAIL_ADVANCED, PERF_AVERAGE_BASE, 4, 72 },
    { 208, 209, 3, PERF_DETAIL_ADVANCED, PERF_AVERAGE_TIMER, 8, 64 },
    { 208, 209, 0, PERF_DETAIL_ADVANCED, PERF_AVERAGE_BASE, 4, 76 },
    { 210, 211, 3, PERF_DETAIL_ADVANCED, PERF_AVERAGE_TIMER, 8, 80 },
    { 210, 211, 0, PERF_DETAIL_ADVANCED, PERF_AVERAGE_BASE, 4, 88 },
    { 212, 213, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 92 },
    { 214, 215, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 96 },
    { 216, 217, 0, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 100 },
    { 218, 219, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 104 },
    { 220, 221, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 112 },
    { 222, 223, -4, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 120 },
    { 224, 225, -2, PERF_DETAIL_EXPERT, PERF_AVERAGE_BULK, 8, 128 },
    { 224, 225, 0, PERF_DETAIL_EXPERT, PERF_AVERAGE_BASE, 4, 144 },
    { 226, 227, -2, PERF_DETAIL_EXPERT, PERF_AVERAGE_BULK, 8, 136 },
    { 226, 227, 0, PERF_DETAIL_EXPERT, PERF_AVERAGE_BASE, 4, 148 },
    { 228, 229, -2, PERF_DETAIL_EXPERT, PERF_AVERAGE_BULK, 8, 152 },
    { 228, 229, 0, PERF_DETAIL_EXPERT, PERF_AVERAGE_BASE, 4, 176 },
    { 1482, 1483, 0, PERF_DETAIL_ADVANCED, PERF_PRECISION_100NS_TIMER, 8, 160 },
    { 1482, 1483, 0, PERF_DETAIL_NOVICE, PERF_PRECISION_TIMESTAMP, 8, 168 },
    { 1484, 1485, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_COUNTER, 4, 180 },
};

static const BYTE PhysicalFields[] =
{
    FieldQueueDepth,
    FieldDiskShare,
    FieldTime,
    FieldDiskTime,
    FieldReadShare,
    FieldTime,
    FieldReadTime,
    FieldWriteShare,
    FieldTime,
    FieldWriteTime,
    FieldDiskTicks,
    FieldTransfers,
    FieldReadTicks,
    FieldReads,
    FieldWriteTicks,
    FieldWrites,
    FieldTransfers,
    FieldReads,
    FieldWrites,
    FieldBytes,
    FieldBytesRead,
    FieldBytesWritten,
    FieldBytes,
    FieldTransfers,
    FieldBytesRead,
    FieldReads,
    FieldBytesWritten,
    FieldWrites,
    FieldIdleShare,
    FieldTime,
    FieldSplits,
};

C_ASSERT(ARRAYSIZE(LogicalFields) == ARRAYSIZE(LogicalCounters));
C_ASSERT(ARRAYSIZE(PhysicalFields) == ARRAYSIZE(PhysicalCounters));

static const PERF_OBJECT_LAYOUT LogicalLayout =
{
    OBJECT_LOGICAL_DISK, OBJECT_LOGICAL_DISK + 1, PERF_DETAIL_NOVICE, 5, 200, ARRAYSIZE(LogicalCounters), LogicalCounters
};

static const PERF_OBJECT_LAYOUT PhysicalLayout =
{
    OBJECT_PHYSICAL_DISK, OBJECT_PHYSICAL_DISK + 1, PERF_DETAIL_NOVICE, 2, 184, ARRAYSIZE(PhysicalCounters),
    PhysicalCounters
};

static HANDLE
OpenDevice(
    _In_ PCWSTR Path)
{
    return CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static ULONGLONG
TimeToTicks(
    _In_ ULONGLONG Time,
    _In_ ULONGLONG Frequency)
{
    return Time / TIME_FREQUENCY * Frequency + Time % TIME_FREQUENCY * Frequency / TIME_FREQUENCY;
}

static BOOL
ReadStatistics(
    _In_ HANDLE Device,
    _In_ ULONGLONG Frequency,
    _Out_ PDISK_INSTANCE Instance)
{
    DISK_PERFORMANCE Data;
    ULONGLONG *Fields = Instance->Fields;
    DWORD Bytes;

    if (!DeviceIoControl(Device, IOCTL_DISK_PERFORMANCE, NULL, 0, &Data, sizeof(Data), &Bytes, NULL))
        return FALSE;
    assert(Bytes == sizeof(Data));
    ZeroMemory(Instance, sizeof(*Instance));
    Instance->Number = Data.StorageDeviceNumber;
    Fields[FieldQueueDepth] = Data.QueueDepth;
    Fields[FieldReadTime] = Data.ReadTime.QuadPart;
    Fields[FieldWriteTime] = Data.WriteTime.QuadPart;
    Fields[FieldDiskTime] = Fields[FieldReadTime] + Fields[FieldWriteTime];
    Fields[FieldDiskShare] = Fields[FieldDiskTime];
    Fields[FieldReadShare] = Fields[FieldReadTime];
    Fields[FieldWriteShare] = Fields[FieldWriteTime];
    Fields[FieldIdleShare] = Data.IdleTime.QuadPart;
    Fields[FieldTime] = Data.QueryTime.QuadPart;
    Fields[FieldDiskTicks] = TimeToTicks(Fields[FieldDiskTime], Frequency);
    Fields[FieldReadTicks] = TimeToTicks(Fields[FieldReadTime], Frequency);
    Fields[FieldWriteTicks] = TimeToTicks(Fields[FieldWriteTime], Frequency);
    Fields[FieldReads] = Data.ReadCount;
    Fields[FieldWrites] = Data.WriteCount;
    Fields[FieldTransfers] = Fields[FieldReads] + Fields[FieldWrites];
    Fields[FieldBytesRead] = Data.BytesRead.QuadPart;
    Fields[FieldBytesWritten] = Data.BytesWritten.QuadPart;
    Fields[FieldBytes] = Fields[FieldBytesRead] + Fields[FieldBytesWritten];
    Fields[FieldSplits] = Data.SplitCount;
    return TRUE;
}

static BOOL
AddInstance(
    _Inout_ PDISK_LIST List,
    _In_ const DISK_INSTANCE *Instance)
{
    PDISK_INSTANCE Items;
    DWORD Capacity, i;

    assert(List->Count <= List->Capacity);
    if (List->Count == List->Capacity)
    {
        Capacity = List->Capacity + 8;
        Items = realloc(List->Items, Capacity * sizeof(*Items));
        if (Items == NULL)
            return FALSE;
        List->Items = Items;
        List->Capacity = Capacity;
    }
    for (i = List->Count; i > 0 && List->Items[i - 1].Number > Instance->Number; i--)
        List->Items[i] = List->Items[i - 1];
    List->Items[i] = *Instance;
    List->Count++;
    return TRUE;
}

static VOID
FindDriveDisks(
    _Out_writes_(DRIVE_COUNT) PDWORD Disks)
{
    WCHAR Root[] = L"A:\\", Path[] = L"\\\\.\\A:";
    STORAGE_DEVICE_NUMBER Number;
    HANDLE Device;
    DWORD Drives = GetLogicalDrives(), Bytes, i;
    UINT Type;

    for (i = 0; i < DRIVE_COUNT; i++)
    {
        Disks[i] = NO_DISK;
        if (!(Drives & (1u << i)))
            continue;
        Root[0] = (WCHAR)(L'A' + i);
        Path[4] = Root[0];
        Type = GetDriveTypeW(Root);
        if (Type != DRIVE_FIXED && Type != DRIVE_REMOVABLE)
            continue;
        Device = OpenDevice(Path);
        if (Device == INVALID_HANDLE_VALUE)
            continue;
        if (DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Bytes, NULL) &&
            Number.DeviceType == FILE_DEVICE_DISK)
        {
            Disks[i] = Number.DeviceNumber;
        }
        CloseHandle(Device);
    }
}

static PWSTR
QueryDeviceNames(VOID)
{
    DWORD Length = 16 * 1024;
    PWSTR Names;

    for (;;)
    {
        Names = malloc(Length * sizeof(*Names));
        if (Names == NULL)
            return NULL;
        if (QueryDosDeviceW(NULL, Names, Length) != 0)
            return Names;
        free(Names);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || Length > MAXLONG / 4)
            return NULL;
        Length *= 2;
    }
}

static BOOL
ListPhysicalDisks(
    _In_ ULONGLONG Frequency,
    _Inout_ PDISK_LIST List)
{
    static const WCHAR Prefix[] = L"PhysicalDrive";
    DWORD Disks[DRIVE_COUNT], i;
    PWSTR Names = QueryDeviceNames(), Name;
    DISK_INSTANCE Instance;
    WCHAR Path[MAX_PATH];
    BOOL Success = TRUE;
    HANDLE Device;
    SIZE_T Length;

    if (Names == NULL)
        return FALSE;
    FindDriveDisks(Disks);
    for (Name = Names; Success && *Name != UNICODE_NULL; Name += wcslen(Name) + 1)
    {
        if (_wcsnicmp(Name, Prefix, ARRAYSIZE(Prefix) - 1) != 0 || wcslen(Name) > 32)
            continue;
        _snwprintf(Path, ARRAYSIZE(Path), L"\\\\.\\%ls", Name);
        Device = OpenDevice(Path);
        if (Device == INVALID_HANDLE_VALUE)
            continue;
        if (ReadStatistics(Device, Frequency, &Instance))
        {
            Length = _snwprintf(Instance.Name, ARRAYSIZE(Instance.Name), L"%lu", Instance.Number);
            for (i = 0; i < DRIVE_COUNT; i++)
            {
                if (Disks[i] == Instance.Number)
                    Length += _snwprintf(Instance.Name + Length, ARRAYSIZE(Instance.Name) - Length, L" %lc:", L'A' + i);
            }
            assert(Length < ARRAYSIZE(Instance.Name));
            Success = AddInstance(List, &Instance);
        }
        CloseHandle(Device);
    }
    free(Names);
    return Success;
}

static VOID
NameVolume(
    _In_ PCWSTR Volume,
    _Inout_ PDISK_INSTANCE Instance)
{
    WCHAR Paths[1024];
    DWORD Length;
    PCWSTR Path;

    if (GetVolumePathNamesForVolumeNameW(Volume, Paths, ARRAYSIZE(Paths), &Length))
    {
        for (Path = Paths; *Path != UNICODE_NULL; Path += wcslen(Path) + 1)
        {
            if (wcslen(Path) == 3 && Path[1] == L':')
            {
                _snwprintf(Instance->Name, ARRAYSIZE(Instance->Name), L"%lc:", Path[0]);
                return;
            }
        }
    }
    _snwprintf(Instance->Name, ARRAYSIZE(Instance->Name), L"HarddiskVolume%lu", Instance->Number);
}

static BOOL
ListVolumes(
    _In_ ULONGLONG Frequency,
    _Inout_ PDISK_LIST List)
{
    ULARGE_INTEGER Free, Total;
    DISK_INSTANCE Instance;
    WCHAR Volume[MAX_PATH];
    BOOL Success = TRUE;
    HANDLE Device, Find;
    SIZE_T Length;
    UINT Type;

    Find = FindFirstVolumeW(Volume, ARRAYSIZE(Volume));
    if (Find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_NO_MORE_FILES;
    do
    {
        Type = GetDriveTypeW(Volume);
        if (Type == DRIVE_CDROM || Type == DRIVE_REMOTE)
            continue;
        Length = wcslen(Volume);
        assert(Length > 0);
        assert(Volume[Length - 1] == L'\\');
        Volume[Length - 1] = UNICODE_NULL;
        Device = OpenDevice(Volume);
        Volume[Length - 1] = L'\\';
        if (Device == INVALID_HANDLE_VALUE)
            continue;
        if (ReadStatistics(Device, Frequency, &Instance))
        {
            NameVolume(Volume, &Instance);
            if (GetDiskFreeSpaceExW(Volume, NULL, &Total, &Free))
            {
                Instance.Fields[FieldFreeMegabytes] = Free.QuadPart / (1024 * 1024);
                Instance.Fields[FieldTotalMegabytes] = Total.QuadPart / (1024 * 1024);
            }
            Success = AddInstance(List, &Instance);
        }
        CloseHandle(Device);
    } while (Success && FindNextVolumeW(Find, Volume, ARRAYSIZE(Volume)));
    FindVolumeClose(Find);
    return Success;
}

static VOID
WriteDisk(
    _Inout_ PPERF_WRITER Writer,
    _In_reads_(Count) const BYTE *Map,
    _In_ DWORD Count,
    _In_ const DISK_INSTANCE *Instance)
{
    ULONGLONG Values[ARRAYSIZE(LogicalFields)];
    DWORD i;

    assert(Count <= ARRAYSIZE(Values));
    for (i = 0; i < Count; i++)
    {
        assert(Map[i] < FieldCount);
        Values[i] = Instance->Fields[Map[i]];
    }
    PerfWriteInstance(Writer, Instance->Name, wcslen(Instance->Name), 0, 0, Values);
}

static VOID
WriteDisks(
    _Inout_ PPERF_WRITER Writer,
    _In_ const PERF_OBJECT_LAYOUT *Layout,
    _In_ const BYTE *Map,
    _In_ const DISK_LIST *List)
{
    static const BYTE Averages[] = { FieldDiskShare, FieldReadShare, FieldWriteShare, FieldIdleShare };
    DISK_INSTANCE Total = { L"_Total" };
    FILETIME Now;
    DWORD i, j;

    PerfBeginObject(Writer, Layout, 0, 0);
    for (i = 0; i < List->Count; i++)
    {
        WriteDisk(Writer, Map, Layout->CounterCount, &List->Items[i]);
        for (j = 0; j < FieldCount; j++)
            Total.Fields[j] += List->Items[i].Fields[j];
    }
    for (i = 0; List->Count != 0 && i < ARRAYSIZE(Averages); i++)
        Total.Fields[Averages[i]] /= List->Count;
    GetSystemTimeAsFileTime(&Now);
    Total.Fields[FieldTime] = ((ULONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime;
    WriteDisk(Writer, Map, Layout->CounterCount, &Total);
    PerfEndObject(Writer);
}

DWORD
WINAPI
OpenDiskObject(
    _In_opt_ LPWSTR DeviceNames)
{
    return ERROR_SUCCESS;
}

DWORD
WINAPI
CloseDiskObject(VOID)
{
    return ERROR_SUCCESS;
}

DWORD
WINAPI
CollectDiskObjectData(
    _In_opt_ LPWSTR Query,
    _Inout_ LPVOID *Data,
    _Inout_ LPDWORD TotalBytes,
    _Out_ LPDWORD ObjectCount)
{
    DISK_LIST Physical = { 0 }, Logical = { 0 };
    DWORD Status = ERROR_SUCCESS;
    LARGE_INTEGER Frequency;
    PERF_WRITER Writer;
    ULONG ErrorMode;

    if (Data == NULL || *Data == NULL || TotalBytes == NULL || ObjectCount == NULL)
        return ERROR_INVALID_PARAMETER;
    PerfInitializeWriter(&Writer, *Data, *TotalBytes);
    if (PerfIsObjectWanted(Query, OBJECT_PHYSICAL_DISK) || PerfIsObjectWanted(Query, OBJECT_LOGICAL_DISK))
    {
        QueryPerformanceFrequency(&Frequency);
        RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS, &ErrorMode);
        if (ListVolumes(Frequency.QuadPart, &Logical) && ListPhysicalDisks(Frequency.QuadPart, &Physical))
        {
            WriteDisks(&Writer, &LogicalLayout, LogicalFields, &Logical);
            WriteDisks(&Writer, &PhysicalLayout, PhysicalFields, &Physical);
        }
        else
        {
            Status = ERROR_NOT_ENOUGH_MEMORY;
        }
        RtlSetThreadErrorMode(ErrorMode, NULL);
        free(Physical.Items);
        free(Logical.Items);
    }
    if (Status != ERROR_SUCCESS)
    {
        *TotalBytes = 0;
        *ObjectCount = 0;
        return Status;
    }
    return PerfFinishWriter(&Writer, Data, TotalBytes, ObjectCount);
}
