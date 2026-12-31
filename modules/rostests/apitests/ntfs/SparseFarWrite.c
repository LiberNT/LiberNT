/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test writes far past the end of a sparse file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>

#define BLOCK 4096
#define GIB(n) ((ULONGLONG)(n) << 30)

static PUCHAR Block;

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
    if (GetTempFileNameW(Temp, L"spf", 0, Path) == 0)
    {
        ok(FALSE, "GetTempFileNameW failed: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

static HANDLE
OpenSparse(_In_ PCWSTR Path, _In_ DWORD Disposition, _In_ DWORD Flags)
{
    DWORD Returned;
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, Disposition, Flags, NULL);

    if (File == INVALID_HANDLE_VALUE)
    {
        ok(FALSE, "CreateFileW failed: %lu\n", GetLastError());
        return NULL;
    }
    if (!DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL))
    {
        ok(FALSE, "FSCTL_SET_SPARSE failed: %lu\n", GetLastError());
        CloseHandle(File);
        return NULL;
    }
    return File;
}

static VOID
Put(_In_ PCSTR What, _In_ HANDLE File, _In_ ULONGLONG Offset, _In_ DWORD Length, _In_ UCHAR Fill)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Done = 0;
    BOOL Result;

    memset(Block, Fill, BLOCK);
    Overlapped.Offset = (DWORD)Offset;
    Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
    Result = WriteFile(File, Block, Length, &Done, &Overlapped);
    ok(Result && Done == Length, "%s: wrote %lu bytes at %I64x, error %lu\n", What, Done, Offset,
       Result ? 0 : GetLastError());
}

static VOID
Expect(_In_ PCSTR What, _In_ HANDLE File, _In_ ULONGLONG Offset, _In_ DWORD Length, _In_ UCHAR Fill)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Done = 0, i;
    BOOL Result;

    memset(Block, 0xEE, BLOCK);
    Overlapped.Offset = (DWORD)Offset;
    Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
    Result = ReadFile(File, Block, BLOCK, &Done, &Overlapped);
    ok(Result && Done >= Length, "%s: read %lu bytes at %I64x, error %lu\n", What, Done, Offset,
       Result ? 0 : GetLastError());
    for (i = 0; i < Length && Block[i] == Fill; i++)
        ;
    ok(i == Length, "%s: byte %lu at %I64x is %02x, expected %02x\n", What, i, Offset, i < BLOCK ? Block[i] : 0, Fill);
}

static VOID
ExpectSize(_In_ PCSTR What, _In_ HANDLE File, _In_ ULONGLONG Size, _In_ ULONGLONG MaximumAllocation)
{
    FILE_STANDARD_INFO Info = { 0 };

    ok(GetFileInformationByHandleEx(File, FileStandardInfo, &Info, sizeof(Info)), "%s: no size, error %lu\n", What,
       GetLastError());
    ok(Info.EndOfFile.QuadPart == (LONGLONG)Size, "%s: size %I64x, expected %I64x\n", What, Info.EndOfFile.QuadPart,
       Size);
    ok(Info.AllocationSize.QuadPart <= (LONGLONG)MaximumAllocation, "%s: allocation %I64x\n", What,
       Info.AllocationSize.QuadPart);
}

static VOID
TestFirstWrite(_In_ PCSTR What, _In_ PCWSTR Path, _In_ PCWSTR Stream, _In_ DWORD Flags, _In_ DWORD Length,
               _In_ DWORD Resident)
{
    WCHAR Name[MAX_PATH];
    HANDLE Base = OpenSparse(Path, CREATE_ALWAYS, 0), File = NULL;

    if (Base != NULL && SUCCEEDED(StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s%s", Path, Stream)))
        File = OpenSparse(Name, OPEN_ALWAYS, Flags);
    ok(File != NULL, "%s: no sparse file\n", What);
    if (File != NULL)
    {
        if (Resident)
            Put(What, File, 0, Resident, 'r');
        Put(What, File, GIB(4), Length, 'w');
        ExpectSize(What, File, GIB(4) + Length, 0x100000);
        Expect(What, File, GIB(4), Length, 'w');
        ok(FlushFileBuffers(File), "%s: FlushFileBuffers failed: %lu\n", What, GetLastError());
        ExpectSize(What, File, GIB(4) + Length, 0x100000);
        if (Resident)
            Expect(What, File, 0, Resident, 'r');
        else
            Expect(What, File, 0, BLOCK, 0);
        Expect(What, File, GIB(2), BLOCK, 0);
        CloseHandle(File);
    }
    if (Base != NULL)
        CloseHandle(Base);
    DeleteFileW(Path);
}

static VOID
TestKeptData(_In_ PCSTR What, _In_ PCWSTR Path, _In_ DWORD Flags, _In_ BOOL SetAllocation)
{
    HANDLE File = OpenSparse(Path, CREATE_ALWAYS, Flags);
    FILE_ALLOCATION_INFO Allocation;

    ok(File != NULL, "%s: no sparse file\n", What);
    if (File == NULL)
    {
        DeleteFileW(Path);
        return;
    }
    Put(What, File, 0, BLOCK, 'a');
    Put(What, File, GIB(3), BLOCK, 'b');
    ok(FlushFileBuffers(File), "%s: FlushFileBuffers failed: %lu\n", What, GetLastError());
    if (SetAllocation)
    {
        Allocation.AllocationSize.QuadPart = GIB(4) + BLOCK;
        ok(SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation)),
           "%s: SetFileInformationByHandle failed: %lu\n", What, GetLastError());
        ExpectSize(What, File, GIB(3) + BLOCK, 0x100000);
    }
    else
    {
        Put(What, File, GIB(5), BLOCK, 'c');
        ExpectSize(What, File, GIB(5) + BLOCK, 0x100000);
        Expect(What, File, GIB(5), BLOCK, 'c');
    }
    Expect(What, File, GIB(3), BLOCK, 'b');
    Expect(What, File, 0, BLOCK, 'a');
    CloseHandle(File);
    DeleteFileW(Path);
}

START_TEST(SparseFarWrite)
{
    WCHAR Path[MAX_PATH];

    if (!FindTestPath(Path))
        return;
    Block = VirtualAlloc(NULL, BLOCK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Block != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (Block == NULL)
    {
        DeleteFileW(Path);
        return;
    }

    TestFirstWrite("small", Path, L"", 0, 3, 0);
    TestFirstWrite("block", Path, L"", 0, BLOCK, 0);
    TestFirstWrite("uncached", Path, L"", FILE_FLAG_NO_BUFFERING, BLOCK, 0);
    TestFirstWrite("after data", Path, L"", 0, 3, 5);
    TestFirstWrite("stream", Path, L":far", 0, 3, 0);
    TestFirstWrite("stream after data", Path, L":far", 0, 3, 5);
    TestKeptData("growth", Path, 0, FALSE);
    TestKeptData("uncached growth", Path, FILE_FLAG_NO_BUFFERING, FALSE);
    TestKeptData("allocation", Path, 0, TRUE);

    VirtualFree(Block, 0, MEM_RELEASE);
}
