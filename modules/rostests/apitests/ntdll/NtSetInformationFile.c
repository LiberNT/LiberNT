/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Test for NtSetInformationFile
 * COPYRIGHT:   Copyright 2019 Thomas Faber (thomas.faber@reactos.org)
 */

#include "precomp.h"

static VOID
TestFileAllocationInformation(VOID)
{
    WCHAR TempPath[MAX_PATH], FileName[MAX_PATH];
    HANDLE File;
    IO_STATUS_BLOCK IoStatus;
    FILE_ALLOCATION_INFORMATION Allocation;
    FILE_STANDARD_INFORMATION Standard;
    LARGE_INTEGER Position;
    NTSTATUS Status;
    BOOL Result;
    DWORD Length;

    Length = GetTempPathW(RTL_NUMBER_OF(TempPath), TempPath);
    if (!Length || Length >= RTL_NUMBER_OF(TempPath))
    {
        skip("No usable temporary directory\n");
        return;
    }
    if (!GetTempFileNameW(TempPath, L"nsa", 0, FileName))
    {
        skip("Cannot create temporary file: %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(FileName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("Cannot open temporary file: %lu\n", GetLastError());
        DeleteFileW(FileName);
        return;
    }

    Allocation.AllocationSize.QuadPart = 65536;
    Status = NtSetInformationFile(File, &IoStatus, &Allocation, sizeof(Allocation), FileAllocationInformation);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryInformationFile(File, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Standard.AllocationSize.QuadPart >= Allocation.AllocationSize.QuadPart, "Allocation is only %I64d bytes\n", Standard.AllocationSize.QuadPart);
            ok(Standard.EndOfFile.QuadPart == 0, "Allocation changed EOF to %I64d\n", Standard.EndOfFile.QuadPart);
        }
    }

    /* Exercise the Win32 caller as well as the native information class. */
    Position.QuadPart = 4096;
    Result = SetFilePointerEx(File, Position, NULL, FILE_BEGIN);
    ok(Result, "SetFilePointerEx failed: %lu\n", GetLastError());
    if (Result)
    {
        Result = SetEndOfFile(File);
        ok(Result, "SetEndOfFile failed: %lu\n", GetLastError());
        Status = NtQueryInformationFile(File, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            ok(Standard.EndOfFile.QuadPart == Position.QuadPart, "EOF is %I64d, expected %I64d\n", Standard.EndOfFile.QuadPart, Position.QuadPart);
    }
    CloseHandle(File);
}

static VOID
TestFilePositionInformation(VOID)
{
    FILE_POSITION_INFORMATION Position;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE File;
    DWORD Result;

    /* The null device keeps no position of its own; the synchronous file object does */
    File = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("Cannot open NUL: %lu\n", GetLastError());
        return;
    }

    Position.CurrentByteOffset.QuadPart = 12345;
    Status = NtSetInformationFile(File, &IoStatus, &Position, sizeof(Position), FilePositionInformation);
    ok_hex(Status, STATUS_SUCCESS);

    Position.CurrentByteOffset.QuadPart = 0;
    Status = NtQueryInformationFile(File, &IoStatus, &Position, sizeof(Position), FilePositionInformation);
    ok_hex(Status, STATUS_SUCCESS);
    ok(Position.CurrentByteOffset.QuadPart == 12345, "Position is %I64d\n", Position.CurrentByteOffset.QuadPart);

    Position.CurrentByteOffset.QuadPart = -1;
    Status = NtSetInformationFile(File, &IoStatus, &Position, sizeof(Position), FilePositionInformation);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Result = SetFilePointer(File, 0, NULL, FILE_END);
    ok(Result == 0, "SetFilePointer returned %lu, error %lu\n", Result, GetLastError());

    CloseHandle(File);
}

static VOID
TestFileBasicInformationTimes(VOID)
{
    WCHAR TempPath[MAX_PATH], FileName[MAX_PATH], FsName[32];
    HANDLE File;
    IO_STATUS_BLOCK IoStatus;
    FILE_BASIC_INFORMATION Basic, ReadBack;
    NTSTATUS Status;
    DWORD Length;
    BOOLEAN IsFatLike = FALSE, IsNtfs = FALSE;

    Length = GetTempPathW(RTL_NUMBER_OF(TempPath), TempPath);
    if (!Length || Length >= RTL_NUMBER_OF(TempPath))
    {
        skip("No usable temporary directory\n");
        return;
    }
    if (!GetTempFileNameW(TempPath, L"nsb", 0, FileName))
    {
        skip("Cannot create temporary file: %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(FileName, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL,
                       OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("Cannot open temporary file: %lu\n", GetLastError());
        DeleteFileW(FileName);
        return;
    }

    /* FAT-class volumes store years as seven bits counting from 1980 and
       reject earlier timestamps with STATUS_INVALID_PARAMETER, while NTFS
       class volumes accept them. The expectation follows the volume type,
       matched against the Windows 11 exFAT baseline either way. */
    if (GetVolumeInformationByHandleW(File, NULL, 0, NULL, NULL, NULL,
                                      FsName, RTL_NUMBER_OF(FsName)))
    {
        IsFatLike = !_wcsicmp(FsName, L"exFAT") || !_wcsicmp(FsName, L"FAT") ||
                    !_wcsicmp(FsName, L"FAT32") || !_wcsicmp(FsName, L"VFAT");
        IsNtfs = !_wcsicmp(FsName, L"NTFS");
        trace("volume fs: %ls\n", FsName);
    }

    /* A representable time round-trips on every file system. */
    RtlZeroMemory(&Basic, sizeof(Basic));
    Basic.LastWriteTime.QuadPart = 132223104000000000LL; /* 2020-01-01 UTC */
    Status = NtSetInformationFile(File, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryInformationFile(File, &IoStatus, &ReadBack, sizeof(ReadBack), FileBasicInformation);
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        ok(ReadBack.LastWriteTime.QuadPart == Basic.LastWriteTime.QuadPart,
           "write time came back as %I64d, expected %I64d\n",
           ReadBack.LastWriteTime.QuadPart, Basic.LastWriteTime.QuadPart);
    }

    /* -1 is the documented do-not-update marker: accepted, never stored as
       a literal value, and the previously written time survives untouched. */
    RtlZeroMemory(&Basic, sizeof(Basic));
    Basic.LastWriteTime.QuadPart = -1;
    Status = NtSetInformationFile(File, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryInformationFile(File, &IoStatus, &ReadBack, sizeof(ReadBack), FileBasicInformation);
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        ok(ReadBack.LastWriteTime.QuadPart != -1,
           "-1 control marker was stored literally\n");
        ok(ReadBack.LastWriteTime.QuadPart == 132223104000000000LL,
           "write time moved to %I64d under the do-not-update marker\n",
           ReadBack.LastWriteTime.QuadPart);
    }

    if (!IsFatLike && !IsNtfs)
    {
        skip("No pre-1980 expectation for this volume\n");
        goto Cleanup;
    }

    /* A pre-1980 timestamp cannot be represented in FAT-class formats. */
    RtlZeroMemory(&Basic, sizeof(Basic));
    Basic.LastWriteTime.QuadPart = 500000000LL; /* 1601-01-01 00:00:50 UTC */
    Status = NtSetInformationFile(File, &IoStatus, &Basic, sizeof(Basic), FileBasicInformation);
    if (IsFatLike)
    {
        ok(Status == STATUS_INVALID_PARAMETER,
           "pre-1980 write time on FAT-class volume: Status = %lx, expected STATUS_INVALID_PARAMETER\n", Status);
    }
    else
    {
        ok(Status == STATUS_SUCCESS,
           "pre-1980 write time on this volume: Status = %lx\n", Status);
    }

Cleanup:
    CloseHandle(File);
}

static VOID
TestShortNameLength(VOID)
{
    FILE_NAME_INFORMATION Name = {0};
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    /* The current process pseudo-handle is never a file. Once the buffer
     * is large enough, the object type check must be reached. */
    Status = NtSetInformationFile(NtCurrentProcess(), &IoStatus, &Name, sizeof(Name) - 1, FileShortNameInformation);
    ok_eq_hex(Status, STATUS_INFO_LENGTH_MISMATCH);
    Status = NtSetInformationFile(NtCurrentProcess(), &IoStatus, &Name, sizeof(Name), FileShortNameInformation);
    ok_eq_hex(Status, STATUS_OBJECT_TYPE_MISMATCH);
}

START_TEST(NtSetInformationFile)
{
    NTSTATUS Status;

    Status = NtSetInformationFile(NULL, NULL, NULL, 0, 0);
    ok(Status == STATUS_INVALID_INFO_CLASS, "Status = %lx\n", Status);

    Status = NtSetInformationFile(NULL, NULL, NULL, 0, 0x80000000);
    ok(Status == STATUS_INVALID_INFO_CLASS, "Status = %lx\n", Status);

    TestShortNameLength();
    TestFileAllocationInformation();
    TestFilePositionInformation();
    TestFileBasicInformationTimes();
}
