/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for files that grow in so many pieces that one file record can not hold them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#include <winioctl.h>

#define PAGE_BYTES 4096
#define FILES 2
#define STEPS 600

typedef enum { GrowByWrite, GrowByEndOfFile, GrowByAllocation } GROWTH;

static const char *const GrowthNames[] = { "write", "end of file", "allocation" };

static BYTE
PageByte(_In_ DWORD File, _In_ DWORD Page)
{
    return (BYTE)(1 + (Page * FILES + File) % 251);
}

static DWORD
CountPieces(_In_ HANDLE File, _Out_writes_bytes_(Length) PVOID Buffer, _In_ DWORD Length)
{
    PRETRIEVAL_POINTERS_BUFFER Pointers = Buffer;
    STARTING_VCN_INPUT_BUFFER Start = { { { 0 } } };
    DWORD Bytes;

    if (!DeviceIoControl(File, FSCTL_GET_RETRIEVAL_POINTERS, &Start, sizeof(Start), Pointers, Length, &Bytes, NULL))
        return 0;
    return Pointers->ExtentCount;
}

static BOOL
GrowOnePage(_In_ HANDLE File, _In_ GROWTH Growth, _In_ DWORD Page)
{
    FILE_END_OF_FILE_INFO EndOfFile;
    FILE_ALLOCATION_INFO Allocation;

    EndOfFile.EndOfFile.QuadPart = Allocation.AllocationSize.QuadPart = (LONGLONG)(Page + 1) * PAGE_BYTES;
    if (Growth == GrowByEndOfFile)
        return SetFileInformationByHandle(File, FileEndOfFileInfo, &EndOfFile, sizeof(EndOfFile));
    if (Growth == GrowByAllocation)
        return SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation));
    return TRUE;
}

static DWORD
CountWrongPages(_In_ HANDLE File, _In_ DWORD Index, _Out_writes_(PAGE_BYTES) PBYTE Buffer, _Inout_ PDWORD Error)
{
    DWORD Page, Read, i, Wrong = 0;
    OVERLAPPED Where = { 0 };

    for (Page = 0; Page < STEPS; Page++)
    {
        Where.Offset = Page * PAGE_BYTES;
        ZeroMemory(Buffer, PAGE_BYTES);
        if (!ReadFile(File, Buffer, PAGE_BYTES, &Read, &Where) || Read != PAGE_BYTES)
        {
            *Error = GetLastError();
            Wrong++;
            continue;
        }
        for (i = 0; i < PAGE_BYTES && Buffer[i] == PageByte(Index, Page); i++)
            ;
        Wrong += i != PAGE_BYTES;
    }
    return Wrong;
}

static VOID
TestGrowth(_In_ PCWSTR Directory, _In_ GROWTH Growth, _In_ PBYTE Buffer)
{
    DWORD Failed[FILES] = { 0 }, Error[FILES] = { 0 }, Index, Page, Bytes, Wrong, ReadError;
    WCHAR Path[FILES][MAX_PATH];
    HANDLE File[FILES];
    LARGE_INTEGER Size;
    OVERLAPPED Where = { 0 };

    for (Index = 0; Index < FILES; Index++)
    {
        if (!GetTempFileNameW(Directory, L"frg", 0, Path[Index]))
        {
            ok(FALSE, "GetTempFileNameW failed %lu\n", GetLastError());
            break;
        }
        File[Index] = CreateFileW(Path[Index], GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_NO_BUFFERING, NULL);
        ok(File[Index] != INVALID_HANDLE_VALUE, "CreateFileW failed %lu\n", GetLastError());
        if (File[Index] == INVALID_HANDLE_VALUE)
        {
            DeleteFileW(Path[Index]);
            break;
        }
    }
    if (Index < FILES)
    {
        while (Index-- > 0)
        {
            CloseHandle(File[Index]);
            DeleteFileW(Path[Index]);
        }
        return;
    }

    /* each file takes the clusters the other one would have continued in */
    for (Page = 0; Page < STEPS; Page++)
    {
        for (Index = 0; Index < FILES; Index++)
        {
            FillMemory(Buffer, PAGE_BYTES, PageByte(Index, Page));
            Where.Offset = Page * PAGE_BYTES;
            Bytes = 0;
            if (GrowOnePage(File[Index], Growth, Page) &&
                WriteFile(File[Index], Buffer, PAGE_BYTES, &Bytes, &Where) && Bytes == PAGE_BYTES)
            {
                continue;
            }
            if (Failed[Index]++ == 0)
                Error[Index] = GetLastError();
        }
    }

    for (Index = 0; Index < FILES; Index++)
    {
        ok(Failed[Index] == 0, "%s, file %lu: %lu steps failed, the first with error %lu\n",
           GrowthNames[Growth], Index, Failed[Index], Error[Index]);
        trace("%s, file %lu: %lu pieces\n", GrowthNames[Growth], Index, CountPieces(File[Index], Buffer, 16 * PAGE_BYTES));
        ReadError = ERROR_SUCCESS;
        Wrong = CountWrongPages(File[Index], Index, Buffer, &ReadError);
        ok(Wrong == 0, "%s, file %lu: %lu pages are wrong, last error %lu\n", GrowthNames[Growth], Index, Wrong, ReadError);
        ok(GetFileSizeEx(File[Index], &Size) && Size.QuadPart == STEPS * PAGE_BYTES, "%s, file %lu: %I64d bytes\n",
           GrowthNames[Growth], Index, Size.QuadPart);
        CloseHandle(File[Index]);

        File[Index] = CreateFileW(Path[Index], GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
        ok(File[Index] != INVALID_HANDLE_VALUE, "%s, file %lu does not open again, error %lu\n", GrowthNames[Growth], Index, GetLastError());
        if (File[Index] == INVALID_HANDLE_VALUE)
            continue;
        ReadError = ERROR_SUCCESS;
        Wrong = CountWrongPages(File[Index], Index, Buffer, &ReadError);
        ok(Wrong == 0, "%s, file %lu opened again: %lu pages are wrong, last error %lu\n", GrowthNames[Growth], Index, Wrong, ReadError);
        CloseHandle(File[Index]);
    }
    for (Index = 0; Index < FILES; Index++)
        ok(DeleteFileW(Path[Index]), "DeleteFileW failed %lu\n", GetLastError());
}

START_TEST(FragmentedFileGrowth)
{
    WCHAR Directory[MAX_PATH];
    GROWTH Growth;
    PBYTE Buffer;

    if (!GetTempPathW(_countof(Directory), Directory))
    {
        ok(FALSE, "GetTempPathW failed %lu\n", GetLastError());
        return;
    }
    Buffer = VirtualAlloc(NULL, 16 * PAGE_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Buffer == NULL)
    {
        ok(FALSE, "no memory\n");
        return;
    }
    for (Growth = GrowByWrite; Growth <= GrowByAllocation; Growth++)
        TestGrowth(Directory, Growth, Buffer);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
