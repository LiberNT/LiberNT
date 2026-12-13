/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test cached appends to a sparse file
 * COPYRIGHT:   Copyright 2026 Terrace Hung <terrace@terrace.zone>
 */

#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define RECORD_SIZE 4083
#define RECORD_COUNT 16436 /* a little over 64 MiB */
#define FILE_BYTES ((LONGLONG)RECORD_SIZE * RECORD_COUNT)

static WCHAR VolumeRoot[] = L"?:\\";
static UCHAR Record[RECORD_SIZE];
static UCHAR Read[RECORD_SIZE];

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR System[MAX_PATH];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        VolumeRoot[0] = Letter;
        if (GetVolumeInformationW(VolumeRoot, Label, ARRAYSIZE(Label), NULL, NULL, NULL,
                                  FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) &&
            !wcscmp(FileSystem, L"NTFS"))
        {
            return TRUE;
        }
    }

    if (GetSystemDirectoryW(System, ARRAYSIZE(System)) == 0)
        return FALSE;
    VolumeRoot[0] = System[0];
    return GetVolumeInformationW(VolumeRoot, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) &&
           !wcscmp(FileSystem, L"NTFS");
}

static
VOID
FillRecord(
    _Out_writes_(RECORD_SIZE) PUCHAR Buffer,
    _In_ ULONG Index)
{
    ULONG i;

    for (i = 0; i < RECORD_SIZE; i++)
        Buffer[i] = (UCHAR)(Index * 13 + i * 7);
}

/* Appends RECORD_COUNT records through the cache and returns the time it took in milliseconds, or -1 */
static
LONGLONG
AppendRecords(
    _In_ PCWSTR Path,
    _In_ BOOL Sparse)
{
    LARGE_INTEGER Frequency, Start, End, Size;
    HANDLE File;
    DWORD Done;
    ULONG i;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return -1;
    if (Sparse)
    {
        ok(DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Done, NULL),
           "FSCTL_SET_SPARSE failed: %lu\n", GetLastError());
    }

    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Start);
    for (i = 0; i < RECORD_COUNT; i++)
    {
        FillRecord(Record, i);
        Done = 0;
        if (!WriteFile(File, Record, RECORD_SIZE, &Done, NULL) || Done != RECORD_SIZE)
        {
            ok(0, "append %lu failed: %lu\n", i, GetLastError());
            CloseHandle(File);
            return -1;
        }
    }
    ok(FlushFileBuffers(File), "flush failed: %lu\n", GetLastError());
    QueryPerformanceCounter(&End);

    ok(GetFileSizeEx(File, &Size), "GetFileSizeEx failed: %lu\n", GetLastError());
    ok_eq_longlong(Size.QuadPart, FILE_BYTES);
    CloseHandle(File);
    return (End.QuadPart - Start.QuadPart) * 1000 / Frequency.QuadPart;
}

static
VOID
CheckSparseFile(
    _In_ PCWSTR Path)
{
    FILE_ALLOCATED_RANGE_BUFFER Query, Ranges[8];
    FILE_STANDARD_INFO Standard;
    OVERLAPPED Overlapped;
    HANDLE File;
    DWORD Done, Attributes;
    ULONG i;

    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_SPARSE_FILE),
       "attributes 0x%lx, the sparse attribute is missing\n", Attributes);

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard)),
       "FileStandardInfo failed: %lu\n", GetLastError());
    ok_eq_longlong(Standard.EndOfFile.QuadPart, FILE_BYTES);
    ok(Standard.AllocationSize.QuadPart >= FILE_BYTES,
       "allocation %I64d is below the %I64d bytes written\n", Standard.AllocationSize.QuadPart, FILE_BYTES);

    /* Appends leave no hole: one allocated range from 0 that covers the data */
    Query.FileOffset.QuadPart = 0;
    Query.Length.QuadPart = FILE_BYTES;
    Done = 0;
    ok(DeviceIoControl(File, FSCTL_QUERY_ALLOCATED_RANGES, &Query, sizeof(Query), Ranges, sizeof(Ranges), &Done, NULL),
       "FSCTL_QUERY_ALLOCATED_RANGES failed: %lu\n", GetLastError());
    ok_long(Done, sizeof(Ranges[0]));
    if (Done >= sizeof(Ranges[0]))
    {
        ok_eq_longlong(Ranges[0].FileOffset.QuadPart, 0);
        ok(Ranges[0].Length.QuadPart >= FILE_BYTES, "allocated range of %I64d bytes\n", Ranges[0].Length.QuadPart);
    }

    for (i = 0; i < RECORD_COUNT; i++)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = (DWORD)((ULONGLONG)i * RECORD_SIZE);
        Done = 0;
        if (!ReadFile(File, Read, RECORD_SIZE, &Done, &Overlapped) || Done != RECORD_SIZE)
        {
            ok(0, "read of record %lu failed: %lu\n", i, GetLastError());
            break;
        }
        FillRecord(Record, i);
        if (memcmp(Read, Record, RECORD_SIZE))
        {
            ok(0, "record %lu differs\n", i);
            break;
        }
    }
    CloseHandle(File);
}

START_TEST(SparseAppend)
{
    WCHAR Plain[MAX_PATH];
    WCHAR Sparse[MAX_PATH];
    LONGLONG PlainMs, SparseMs;

    if (!FindTestVolume())
    {
        skip("No NTFS volume\n");
        return;
    }

    StringCchPrintfW(Plain, ARRAYSIZE(Plain), L"%sSparseAppend-plain.tmp", VolumeRoot);
    StringCchPrintfW(Sparse, ARRAYSIZE(Sparse), L"%sSparseAppend-sparse.tmp", VolumeRoot);

    PlainMs = AppendRecords(Plain, FALSE);
    SparseMs = AppendRecords(Sparse, TRUE);
    if (PlainMs >= 0 && SparseMs >= 0)
    {
        /*
         * The cache absorbs appends to a sparse file as it does for any other
         * file. Sending each one to the disk on its own is many times slower.
         */
        trace("plain %I64d ms, sparse %I64d ms\n", PlainMs, SparseMs);
        ok(SparseMs <= PlainMs * 3 + 1000,
           "appends to the sparse file took %I64d ms, %I64d ms for the same appends to a plain file\n",
           SparseMs, PlainMs);
        CheckSparseFile(Sparse);
    }

    DeleteFileW(Plain);
    DeleteFileW(Sparse);
}
