/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "precomp.h"

#include <winioctl.h>

#define COMPRESSED_BUFFER 0x40000

static VOID
CheckSize(_In_ HANDLE File, _In_ const char *Name, _In_ DWORD Written, _In_ const char *Step, _In_ BOOL Success, _In_ LONGLONG Size)
{
    DWORD Error = GetLastError();
    LARGE_INTEGER Now = { 0 };

    ok(Success, "%s, %#lx bytes, %s: error %lu\n", Name, Written, Step, Error);
    ok(GetFileSizeEx(File, &Now) && Now.QuadPart == Size, "%s, %#lx bytes, %s: size %#I64x, not %#I64x\n", Name, Written, Step, Now.QuadPart, Size);
}

static BOOL
SetAllocation(_In_ HANDLE File, _In_ LONGLONG Size)
{
    FILE_ALLOCATION_INFO Allocation;

    Allocation.AllocationSize.QuadPart = Size;
    return SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation));
}

static BOOL
SetEnd(_In_ HANDLE File, _In_ LONG Size)
{
    return SetFilePointer(File, Size, NULL, FILE_BEGIN) == (DWORD)Size && SetEndOfFile(File);
}

/* An allocation counts in whole clusters, or in units of 8 bytes while the data is in the file record */
static VOID
TestSmall(_In_ PCWSTR Path, _In_ DWORD Cluster)
{
    static const DWORD Sizes[] = { 0x200, 0x1800, 0x5234 };
    BYTE Data[0x5234];
    DWORD Bytes, i;

    memset(Data, 0x5a, sizeof(Data));
    for (i = 0; i < _countof(Sizes); i++)
    {
        HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

        ok(File != INVALID_HANDLE_VALUE, "not opened, error %lu\n", GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            break;
        ok(WriteFile(File, Data, Sizes[i], &Bytes, NULL) && Bytes == Sizes[i], "not written, error %lu\n", GetLastError());
        CheckSize(File, "plain", Sizes[i], "one byte less", SetAllocation(File, Sizes[i] - 1), Sizes[i]);
        CheckSize(File, "plain", Sizes[i], "one byte", SetAllocation(File, 1), i ? min(Sizes[i], Cluster) : 8);
        CheckSize(File, "plain", Sizes[i], "nothing", SetAllocation(File, 0), 0);
        CloseHandle(File);
    }
}

/* asks the file and not the flags of the volume */
static BOOL
CanCompress(_In_ PCWSTR Path)
{
    USHORT Format = COMPRESSION_FORMAT_LZNT1;
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Bytes;
    BOOL Set, Now;

    ok(File != INVALID_HANDLE_VALUE, "not opened, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Set = DeviceIoControl(File, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Bytes, NULL);
    Format = COMPRESSION_FORMAT_NONE;
    Now = DeviceIoControl(File, FSCTL_GET_COMPRESSION, NULL, 0, &Format, sizeof(Format), &Bytes, NULL);
    CloseHandle(File);
    return Set && Now && Format == COMPRESSION_FORMAT_LZNT1;
}

static VOID
TestCompressed(_In_ PCWSTR Path, _In_ BOOL Random)
{
    static const DWORD Sizes[] = { 0, 0x200, 0x5000, COMPRESSED_BUFFER };
    const char *Name = Random ? "random" : "repeated";
    PBYTE Data = HeapAlloc(GetProcessHeap(), 0, 2 * COMPRESSED_BUFFER), Read;
    USHORT Format = COMPRESSION_FORMAT_LZNT1;
    DWORD Seed = 7, Bytes, i, j;
    BOOL Flushed;

    ok(Data != NULL, "no memory\n");
    if (Data == NULL)
        return;
    Read = Data + COMPRESSED_BUFFER;
    for (i = 0; i < COMPRESSED_BUFFER; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        Data[i] = Random ? (BYTE)(Seed >> 16) : (BYTE)(i / 512);
    }
    for (i = 0; i < _countof(Sizes); i++)
    {
        HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

        ok(File != INVALID_HANDLE_VALUE, "not opened, error %lu\n", GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            break;
        ok(DeviceIoControl(File, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Bytes, NULL), "not compressed, error %lu\n", GetLastError());
        ok(WriteFile(File, Data, Sizes[i], &Bytes, NULL) && Bytes == Sizes[i], "%s: not written, error %lu\n", Name, GetLastError());
        Flushed = FlushFileBuffers(File);
        ok(Flushed, "%s: not flushed, error %lu\n", Name, GetLastError());
        if (!Flushed)
        {
            CloseHandle(File);
            break;
        }
        CheckSize(File, Name, Sizes[i], "more allocation", SetAllocation(File, 0x80000), Sizes[i]);
        CheckSize(File, Name, Sizes[i], "larger", SetEnd(File, 0x70000), 0x70000);
        CheckSize(File, Name, Sizes[i], "larger, in the middle of a cluster", SetEnd(File, 0x71234), 0x71234);
        Bytes = 0;
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
        ok(ReadFile(File, Read, COMPRESSED_BUFFER, &Bytes, NULL) && Bytes == COMPRESSED_BUFFER, "%s: not read, error %lu\n", Name, GetLastError());
        for (j = 0; j < Bytes && Read[j] == (j < Sizes[i] ? Data[j] : 0); j++)
            ;
        ok(j == COMPRESSED_BUFFER, "%s, %#lx bytes: byte %#lx is wrong\n", Name, Sizes[i], j);
        CheckSize(File, Name, Sizes[i], "less allocation", SetAllocation(File, 0x13000), 0x13000);
        CheckSize(File, Name, Sizes[i], "smaller", SetEnd(File, 0x1000), 0x1000);
        Bytes = 0;
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
        ok(ReadFile(File, Read, COMPRESSED_BUFFER, &Bytes, NULL) && Bytes == 0x1000, "%s: %#lx bytes read, error %lu\n", Name, Bytes, GetLastError());
        for (j = 0; j < Bytes && Read[j] == (j < Sizes[i] ? Data[j] : 0); j++)
            ;
        ok(j == 0x1000, "%s, %#lx bytes: byte %#lx is wrong in the small file\n", Name, Sizes[i], j);
        CheckSize(File, Name, Sizes[i], "no allocation", SetAllocation(File, 0), 0);
        CloseHandle(File);
    }
    HeapFree(GetProcessHeap(), 0, Data);
}

START_TEST(SetFileAllocationInfo)
{
    BOOL (WINAPI *SetInfo)(HANDLE, FILE_INFO_BY_HANDLE_CLASS, void *, DWORD);
    NTSTATUS (NTAPI *QueryInfo)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, FILE_INFORMATION_CLASS);
    WCHAR path[MAX_PATH], name[MAX_PATH], system[MAX_PATH] = L"";
    FILE_ALLOCATION_INFO allocation;
    FILE_STANDARD_INFORMATION standard;
    IO_STATUS_BLOCK iosb;
    BYTE data[4096], readback[512];
    HANDLE file;
    DWORD count, sectors = 1, bytes = 512, unused, size;
    NTSTATUS status;
    BOOL ret, compressed;

    SetInfo = (void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetFileInformationByHandle");
    QueryInfo = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile");
    if (!SetInfo || !QueryInfo)
    {
        skip("File information APIs unavailable\n");
        return;
    }
    if (!GetTempPathW(_countof(path), path) || !GetTempFileNameW(path, L"alc", 0, name))
    {
        skip("Cannot create temporary file: %lu\n", GetLastError());
        return;
    }
    file = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(name);
        return;
    }

    memset(data, 0x5a, sizeof(data));
    ret = WriteFile(file, data, sizeof(data), &count, NULL);
    ok(ret && count == sizeof(data), "Write failed: %lu, %lu bytes\n", GetLastError(), count);

    allocation.AllocationSize.QuadPart = 65536;
    ret = SetInfo(file, FileAllocationInfo, &allocation, sizeof(allocation));
    ok(ret, "Preallocation failed: %lu\n", GetLastError());
    status = QueryInfo(file, &iosb, &standard, sizeof(standard), FileStandardInformation);
    ok(NT_SUCCESS(status), "Query failed: %lx\n", status);
    if (NT_SUCCESS(status))
    {
        ok(standard.EndOfFile.QuadPart == sizeof(data), "Preallocation changed EOF: %I64d\n", standard.EndOfFile.QuadPart);
        ok(standard.AllocationSize.QuadPart >= 65536, "Allocation too small: %I64d\n", standard.AllocationSize.QuadPart);
    }

    ok(GetVolumePathNameW(name, path, _countof(path)) && GetDiskFreeSpaceW(path, &sectors, &bytes, &unused, &unused),
       "no cluster size: %lu\n", GetLastError());
    size = min(sizeof(data), sectors * bytes);
    allocation.AllocationSize.QuadPart = sizeof(readback);
    ret = SetInfo(file, FileAllocationInfo, &allocation, sizeof(allocation));
    ok(ret, "Shrinking allocation failed: %lu\n", GetLastError());
    status = QueryInfo(file, &iosb, &standard, sizeof(standard), FileStandardInformation);
    ok(NT_SUCCESS(status), "Query failed: %lx\n", status);
    if (NT_SUCCESS(status))
        ok(standard.EndOfFile.QuadPart == size, "EOF not truncated to a cluster: %I64d\n", standard.EndOfFile.QuadPart);
    SetFilePointer(file, 0, NULL, FILE_BEGIN);
    ret = ReadFile(file, readback, sizeof(readback), &count, NULL);
    ok(ret && count == sizeof(readback), "Read failed: %lu, %lu bytes\n", GetLastError(), count);
    ok(!memcmp(readback, data, sizeof(readback)), "Preallocation damaged file contents\n");

    ret = SetInfo(file, FileAllocationInfo, &allocation, sizeof(allocation) - 1);
    ok(!ret, "Short input accepted\n");
    allocation.AllocationSize.QuadPart = -1;
    ret = SetInfo(file, FileAllocationInfo, &allocation, sizeof(allocation));
    ok(!ret, "Negative allocation accepted\n");
    allocation.AllocationSize.QuadPart = 0;
    ret = SetInfo(INVALID_HANDLE_VALUE, FileAllocationInfo, &allocation, sizeof(allocation));
    ok(!ret && GetLastError() == ERROR_INVALID_HANDLE, "Invalid handle returned %d, error %lu\n", ret, GetLastError());
    CloseHandle(file);

    ok(GetVolumeInformationW(path, NULL, 0, NULL, NULL, &count, system, _countof(system)), "no volume information: %lu\n", GetLastError());
    if (!lstrcmpiW(system, L"NTFS"))
    {
        TestSmall(name, sectors * bytes);
    }
    compressed = CanCompress(name);
    ok(!!(count & FILE_FILE_COMPRESSION) == compressed, "flags %#lx, clusters of %lu bytes, a file can be compressed: %s\n",
       count, sectors * bytes, compressed ? "yes" : "no");
    if (compressed)
    {
        TestCompressed(name, FALSE);
        TestCompressed(name, TRUE);
    }
    else
    {
        skip("no compressed files on this volume\n");
    }
    DeleteFileW(name);
}
