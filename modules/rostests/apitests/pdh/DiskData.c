/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the PhysicalDisk and LogicalDisk performance objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>

typedef enum _TOTAL_RULE
{
    TotalSum,
    TotalAverage,
    TotalOther
} TOTAL_RULE;

typedef struct _COUNTER_ROW
{
    PCWSTR Name;
    DWORD Type;
    LONG Scale;
    TOTAL_RULE Rule;
    BOOL LogicalOnly;
} COUNTER_ROW;

static const COUNTER_ROW Rows[] =
{
    { L"% Free Space", 0x20020400, 0, TotalSum, TRUE },
    { L"Free Megabytes", 0x00010000, 0, TotalSum, TRUE },
    { L"Current Disk Queue Length", 0x00010000, 1, TotalSum },
    { L"% Disk Time", 0x20570500, 0, TotalAverage },
    { L"Avg. Disk Queue Length", 0x00550500, 2, TotalSum },
    { L"% Disk Read Time", 0x20570500, 0, TotalAverage },
    { L"Avg. Disk Read Queue Length", 0x00550500, 2, TotalSum },
    { L"% Disk Write Time", 0x20570500, 0, TotalAverage },
    { L"Avg. Disk Write Queue Length", 0x00550500, 2, TotalSum },
    { L"Avg. Disk sec/Transfer", 0x30020400, 3, TotalSum },
    { L"Avg. Disk sec/Read", 0x30020400, 3, TotalSum },
    { L"Avg. Disk sec/Write", 0x30020400, 3, TotalSum },
    { L"Disk Transfers/sec", 0x10410400, 0, TotalSum },
    { L"Disk Reads/sec", 0x10410400, 0, TotalSum },
    { L"Disk Writes/sec", 0x10410400, 0, TotalSum },
    { L"Disk Bytes/sec", 0x10410500, -4, TotalSum },
    { L"Disk Read Bytes/sec", 0x10410500, -4, TotalSum },
    { L"Disk Write Bytes/sec", 0x10410500, -4, TotalSum },
    { L"Avg. Disk Bytes/Transfer", 0x40020500, -2, TotalSum },
    { L"Avg. Disk Bytes/Read", 0x40020500, -2, TotalSum },
    { L"Avg. Disk Bytes/Write", 0x40020500, -2, TotalSum },
    { L"% Idle Time", 0x20570500, 0, TotalAverage },
    { L"Split IO/Sec", 0x10410400, 0, TotalSum },
};

typedef struct _SAMPLES
{
    PDH_RAW_COUNTER_ITEM_W *Items;
    DWORD Count;
} SAMPLES;

static HANDLE
OpenDevice(
    _In_ PCWSTR Path)
{
    return CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static VOID
TestObject(
    _In_ PCWSTR Object,
    _In_ BOOL Logical,
    _In_ PCWSTR Instance)
{
    PDH_HCOUNTER Counters[ARRAYSIZE(Rows)] = { NULL };
    SAMPLES Samples[ARRAYSIZE(Rows)] = { { NULL } };
    WCHAR List[1024], Path[256];
    DWORD Size = ARRAYSIZE(List), InstanceSize = 0, Found, i, j;
    PDH_COUNTER_INFO_W *Info;
    LONGLONG Sum, Value;
    PDH_RAW_COUNTER *Last;
    PCWSTR Name = List;
    PDH_STATUS Status;
    PDH_HQUERY Query;
    BYTE Buffer[2048];

    List[0] = UNICODE_NULL;
    Status = PdhEnumObjectItemsW(NULL, NULL, Object, List, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Object, Status);
    if (Status != PDH_MORE_DATA)
        return;
    Status = PdhOpenQueryW(NULL, 0, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        if (Rows[i].LogicalOnly && !Logical)
            continue;
        ok(wcscmp(Name, Rows[i].Name) == 0, "%ls: counter %lu is '%ls'\n", Object, i, Name);
        if (*Name != UNICODE_NULL)
            Name += wcslen(Name) + 1;
        swprintf(Path, ARRAYSIZE(Path), L"\\%ls(*)\\%ls", Object, Rows[i].Name);
        Status = PdhAddCounterW(Query, Path, 0, &Counters[i]);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        if (Status != ERROR_SUCCESS)
        {
            Counters[i] = NULL;
            continue;
        }
        Info = (PDH_COUNTER_INFO_W *)Buffer;
        Size = sizeof(Buffer);
        Status = PdhGetCounterInfoW(Counters[i], FALSE, &Size, Info);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        ok(Info->dwType == Rows[i].Type, "%ls: type 0x%lx\n", Path, Info->dwType);
        ok(Info->lDefaultScale == Rows[i].Scale, "%ls: scale %ld\n", Path, Info->lDefaultScale);
    }
    ok(*Name == UNICODE_NULL, "%ls: extra counter '%ls'\n", Object, Name);
    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Object, Status);
    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        if (Counters[i] == NULL)
            continue;
        Size = 0;
        Status = PdhGetRawCounterArrayW(Counters[i], &Size, &Samples[i].Count, NULL);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        if (Status != PDH_MORE_DATA)
            continue;
        Samples[i].Items = malloc(Size);
        Status = PdhGetRawCounterArrayW(Counters[i], &Size, &Samples[i].Count, Samples[i].Items);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        ok(Samples[i].Count >= 2, "%ls: %lu instances\n", Rows[i].Name, Samples[i].Count);
        if (Status != ERROR_SUCCESS || Samples[i].Count < 2)
            continue;
        ok(wcscmp(Samples[i].Items[Samples[i].Count - 1].szName, L"_Total") == 0, "%ls: last instance '%ls'\n",
           Rows[i].Name, Samples[i].Items[Samples[i].Count - 1].szName);
        Last = &Samples[i].Items[Samples[i].Count - 1].RawValue;
        Sum = 0;
        Found = 0;
        for (j = 0; j < Samples[i].Count - 1; j++)
        {
            Value = Samples[i].Items[j].RawValue.FirstValue;
            Sum += Value;
            if (_wcsicmp(Samples[i].Items[j].szName, Instance) == 0)
                Found++;
        }
        ok(Found == 1, "%ls: %lu instances '%ls'\n", Rows[i].Name, Found, Instance);
        if (Rows[i].Rule == TotalAverage)
            Sum /= Samples[i].Count - 1;
        ok(Last->FirstValue == Sum, "%ls: _Total %I64d, expected %I64d\n", Rows[i].Name, Last->FirstValue, Sum);
    }
    for (i = 0; i < ARRAYSIZE(Rows); i++)
        free(Samples[i].Items);
    PdhCloseQuery(Query);
}

static VOID
TestFreeSpace(
    _In_ PCWSTR Drive)
{
    ULARGE_INTEGER Available, Total, Free;
    PDH_RAW_COUNTER Raw;
    PDH_HCOUNTER Counter;
    PDH_STATUS Status;
    PDH_HQUERY Query;
    WCHAR Path[64];

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\", Drive);
    ok(GetDiskFreeSpaceExW(Path, &Available, &Total, &Free), "error %lu\n", GetLastError());
    swprintf(Path, ARRAYSIZE(Path), L"\\LogicalDisk(%ls)\\%% Free Space", Drive);
    Status = PdhOpenQueryW(NULL, 0, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    Status = PdhAddCounterW(Query, Path, 0, &Counter);
    ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
    if (Status == ERROR_SUCCESS)
    {
        Status = PdhCollectQueryData(Query);
        ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
        ZeroMemory(&Raw, sizeof(Raw));
        Status = PdhGetRawCounterValue(Counter, NULL, &Raw);
        ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
        ok(Raw.SecondValue == (LONGLONG)(Total.QuadPart / (1024 * 1024)), "size %I64d, expected %I64u\n",
           Raw.SecondValue, Total.QuadPart / (1024 * 1024));
        ok(Raw.FirstValue <= Raw.SecondValue, "free %I64d of %I64d\n", Raw.FirstValue, Raw.SecondValue);
        ok(Raw.FirstValue != 0, "no free space\n");
    }
    PdhCloseQuery(Query);
}

START_TEST(DiskData)
{
    WCHAR Windows[MAX_PATH], Drive[3], Volume[16], Instance[64];
    STORAGE_DEVICE_NUMBER Number = { 0 }, Other;
    DWORD Bytes;
    HANDLE Device;
    SIZE_T Length;
    WCHAR Letter;

    GetWindowsDirectoryW(Windows, ARRAYSIZE(Windows));
    swprintf(Drive, ARRAYSIZE(Drive), L"%lc:", Windows[0]);
    swprintf(Volume, ARRAYSIZE(Volume), L"\\\\.\\%ls", Drive);
    Device = OpenDevice(Volume);
    ok(Device != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Bytes, NULL),
       "error %lu\n", GetLastError());
    CloseHandle(Device);
    Length = swprintf(Instance, ARRAYSIZE(Instance), L"%lu", Number.DeviceNumber);
    for (Letter = L'A'; Letter <= L'Z'; Letter++)
    {
        swprintf(Volume, ARRAYSIZE(Volume), L"\\\\.\\%lc:", Letter);
        Device = OpenDevice(Volume);
        if (Device == INVALID_HANDLE_VALUE)
            continue;
        if (DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Other, sizeof(Other), &Bytes, NULL) &&
            Other.DeviceType == FILE_DEVICE_DISK && Other.DeviceNumber == Number.DeviceNumber)
        {
            Length += swprintf(Instance + Length, ARRAYSIZE(Instance) - Length, L" %lc:", Letter);
        }
        CloseHandle(Device);
    }
    TestObject(L"LogicalDisk", TRUE, Drive);
    TestObject(L"PhysicalDisk", FALSE, Instance);
    TestFreeSpace(Drive);
}
