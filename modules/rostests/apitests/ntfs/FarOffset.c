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

static BOOL
FindTestPath(_Out_writes_(MAX_PATH) PWSTR Path)
{
    WCHAR Temp[MAX_PATH], Volume[MAX_PATH], FileSystem[MAX_PATH];
    DWORD Length = GetTempPathW(ARRAYSIZE(Temp), Temp);

    ok(Length != 0 && Length < ARRAYSIZE(Temp), "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Temp))
        return FALSE;
    if (!GetVolumePathNameW(Temp, Volume, ARRAYSIZE(Volume)) ||
        !GetVolumeInformationW(Volume, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)))
    {
        ok(FALSE, "the volume query failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (wcscmp(FileSystem, L"NTFS") != 0)
    {
        skip("The temporary folder is not on NTFS\n");
        return FALSE;
    }
    if (GetTempFileNameW(Temp, L"far", 0, Path) == 0)
    {
        ok(FALSE, "GetTempFileNameW failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

static BOOL
MakeSparse(_In_ HANDLE File)
{
    LARGE_INTEGER End;
    DWORD Returned;

    if (!DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL))
    {
        ok(FALSE, "FSCTL_SET_SPARSE failed: %lu\n", GetLastError());
        return FALSE;
    }
    End.QuadPart = Offsets[ARRAYSIZE(Offsets) - 1] + GRANULARITY;
    if (!SetFilePointerEx(File, End, NULL, FILE_BEGIN) || !SetEndOfFile(File))
    {
        ok(FALSE, "SetEndOfFile failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

static HANDLE
OpenTestFile(_In_ PCWSTR Path, _In_ DWORD Disposition, _In_ DWORD Flags)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              Disposition, Flags, NULL);

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    return File;
}

static VOID
TestFile(_In_ HANDLE Cached, _In_ HANDLE Direct)
{
    HANDLE Section;
    ULONG i;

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
    if (Section == NULL)
        return;
    for (i = 0; i < ARRAYSIZE(Offsets); i++)
        MappedWrite(Section, Offsets[i], Offsets[i] | 2, Offsets[i] | 3);
    CloseHandle(Section);
    ok(FlushFileBuffers(Cached), "FlushFileBuffers failed: %lu\n", GetLastError());
    CheckAll("mapped data on the disk", Direct, 3);
}

START_TEST(FarOffset)
{
    WCHAR Path[MAX_PATH];
    HANDLE Cached, Direct;

    if (!FindTestPath(Path))
        return;
    Cached = OpenTestFile(Path, CREATE_ALWAYS, 0);
    if (Cached != INVALID_HANDLE_VALUE)
    {
        if (MakeSparse(Cached))
        {
            Direct = OpenTestFile(Path, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING);
            if (Direct != INVALID_HANDLE_VALUE)
            {
                TestFile(Cached, Direct);
                CloseHandle(Direct);
            }
        }
        CloseHandle(Cached);
    }
    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
}
