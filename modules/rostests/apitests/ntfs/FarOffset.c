/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test cached and mapped data far from the start of a file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>

#define BLOCK 4096
#define GRANULARITY 0x10000

static const ULONGLONG Offsets[] =
{
    0, 0x1FFFF000, 0x20000000, 0x20013000, 0x40000000, 0x80000000, 0xFFFFF000, 0x100000000ULL, 0x120025000ULL
};

static ULONGLONG
Transfer(_In_ HANDLE File, _In_ ULONGLONG Offset, _In_ BOOL Write, _In_ ULONGLONG Value)
{
    PULONGLONG Data = VirtualAlloc(NULL, BLOCK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    OVERLAPPED Overlapped = { 0 };
    DWORD Done = 0;
    BOOL Result;

    ok(Data != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (Data == NULL)
        return MAXULONGLONG;
    Data[0] = Value;
    Overlapped.Offset = (DWORD)Offset;
    Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
    Result = Write ? WriteFile(File, Data, BLOCK, &Done, &Overlapped) : ReadFile(File, Data, BLOCK, &Done, &Overlapped);
    ok(Result && Done == BLOCK, "%s at %I64x: %lu bytes, error %lu\n", Write ? "write" : "read", Offset, Done,
       Result ? 0 : GetLastError());
    Value = Data[0];
    VirtualFree(Data, 0, MEM_RELEASE);
    return Value;
}

static VOID
MappedWrite(_In_ HANDLE Section, _In_ ULONGLONG Offset, _In_ ULONGLONG Expected, _In_ ULONGLONG Value)
{
    ULONGLONG Start = Offset & ~(ULONGLONG)(GRANULARITY - 1);
    PUCHAR View = MapViewOfFile(Section, FILE_MAP_WRITE, (DWORD)(Start >> 32), (DWORD)Start, GRANULARITY);
    PULONGLONG Data;

    ok(View != NULL, "MapViewOfFile at %I64x failed: %lu\n", Start, GetLastError());
    if (View == NULL)
        return;
    Data = (PULONGLONG)(View + (Offset - Start));
    ok(*Data == Expected, "view at %I64x: %I64x, expected %I64x\n", Offset, *Data, Expected);
    *Data = Value;
    ok(FlushViewOfFile(View, 0), "FlushViewOfFile at %I64x failed: %lu\n", Offset, GetLastError());
    UnmapViewOfFile(View);
}

static VOID
CheckAll(_In_ PCSTR What, _In_ HANDLE File, _In_ ULONGLONG Tag)
{
    ULONGLONG Value;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Offsets); i++)
    {
        Value = Transfer(File, Offsets[i], FALSE, 0);
        ok(Value == (Offsets[i] | Tag), "%s at %I64x: %I64x\n", What, Offsets[i], Value);
    }
}

START_TEST(FarOffset)
{
    WCHAR Temp[MAX_PATH], Path[MAX_PATH], Volume[MAX_PATH], FileSystem[MAX_PATH];
    HANDLE Cached, Direct, Section;
    LARGE_INTEGER End;
    DWORD Returned;
    ULONG i;

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!GetVolumePathNameW(Temp, Volume, ARRAYSIZE(Volume)) ||
        !GetVolumeInformationW(Volume, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) ||
        wcscmp(FileSystem, L"NTFS") != 0)
    {
        skip("The temporary folder is not on NTFS\n");
        return;
    }

    ok(GetTempFileNameW(Temp, L"far", 0, Path) != 0, "GetTempFileNameW failed: %lu\n", GetLastError());
    Cached = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
                         0, NULL);
    ok(Cached != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (Cached == INVALID_HANDLE_VALUE)
        return;
    ok(DeviceIoControl(Cached, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL), "FSCTL_SET_SPARSE failed: %lu\n",
       GetLastError());
    End.QuadPart = Offsets[ARRAYSIZE(Offsets) - 1] + GRANULARITY;
    ok(SetFilePointerEx(Cached, End, NULL, FILE_BEGIN) && SetEndOfFile(Cached), "SetEndOfFile failed: %lu\n",
       GetLastError());
    Direct = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_NO_BUFFERING, NULL);
    ok(Direct != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Offsets); i++)
        Transfer(Cached, Offsets[i], TRUE, Offsets[i] | 1);
    CheckAll("cached data", Cached, 1);
    ok(FlushFileBuffers(Cached), "FlushFileBuffers failed: %lu\n", GetLastError());
    CheckAll("cached data on the disk", Direct, 1);

    for (i = 0; i < ARRAYSIZE(Offsets); i++)
        Transfer(Direct, Offsets[i], TRUE, Offsets[i] | 2);
    CheckAll("data from the disk", Cached, 2);

    Section = CreateFileMappingW(Cached, NULL, PAGE_READWRITE, 0, 0, NULL);
    ok(Section != NULL, "CreateFileMappingW failed: %lu\n", GetLastError());
    if (Section != NULL)
    {
        for (i = 0; i < ARRAYSIZE(Offsets); i++)
            MappedWrite(Section, Offsets[i], Offsets[i] | 2, Offsets[i] | 3);
        CloseHandle(Section);
        ok(FlushFileBuffers(Cached), "FlushFileBuffers failed: %lu\n", GetLastError());
        CheckAll("mapped data on the disk", Direct, 3);
    }

    CloseHandle(Direct);
    CloseHandle(Cached);
    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
}
