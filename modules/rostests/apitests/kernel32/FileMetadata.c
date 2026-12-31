/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 file positions, sizes and metadata publication
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
TestPositions(HANDLE File)
{
    LARGE_INTEGER Delta, Position;
    LONG High;
    DWORD Low, Error, Method;

    High = 0;
    SetLastError(42);
    Low = SetFilePointer(File, -1, &High, FILE_BEGIN);
    Error = GetLastError();
    ok_eq_ulong(Low, MAXDWORD);
    ok_eq_ulong(Error, ERROR_SUCCESS);
    ok_eq_long(High, 0);

    SetLastError(42);
    Low = SetFilePointer(File, 1, NULL, FILE_CURRENT);
    Error = GetLastError();
    ok_eq_ulong(Low, INVALID_SET_FILE_POINTER);
    ok_eq_ulong(Error, ERROR_INVALID_PARAMETER);
    Delta.QuadPart = 0;
    ok(SetFilePointerEx(File, Delta, &Position, FILE_CURRENT), "Cannot query position\n");
    ok_eq_longlong(Position.QuadPart, MAXDWORD);

    Delta.QuadPart = -8;
    Position.QuadPart = 42;
    ok(!SetFilePointerEx(File, Delta, &Position, FILE_END), "Negative seek succeeded\n");
    ok_eq_ulong(GetLastError(), ERROR_NEGATIVE_SEEK);
    ok_eq_longlong(Position.QuadPart, 42);
    High = 5;
    Low = SetFilePointer(File, 0, &High, 42);
    Error = GetLastError();
    ok_eq_ulong(Low, INVALID_SET_FILE_POINTER);
    ok_eq_ulong(Error, ERROR_INVALID_PARAMETER);
    ok_eq_long(High, 5);

    /* Only a position that could not be set replaces the high part */
    for (Method = FILE_BEGIN; Method <= FILE_END; Method++)
    {
        High = 1;
        Low = SetFilePointer(INVALID_HANDLE_VALUE, 0, &High, Method);
        Error = GetLastError();
        ok_eq_ulong(Low, INVALID_SET_FILE_POINTER);
        ok_eq_ulong(Error, ERROR_INVALID_HANDLE);
        ok_eq_long(High, (Method == FILE_BEGIN) ? -1L : 1L);
        ok(!SetFilePointerEx(INVALID_HANDLE_VALUE, Delta, &Position, Method), "Seek without a file succeeded\n");
        ok_eq_longlong(Position.QuadPart, 42);
    }

    Delta.QuadPart = MAXLONGLONG;
    ok(SetFilePointerEx(File, Delta, NULL, FILE_BEGIN), "Cannot seek to final offset\n");
    Delta.QuadPart = 1;
    ok(!SetFilePointerEx(File, Delta, &Position, FILE_CURRENT), "Offset wrapped\n");
    ok_eq_ulong(GetLastError(), ERROR_NEGATIVE_SEEK);
    ok_eq_longlong(Position.QuadPart, 42);

    ok_eq_ulong(SetFilePointer(File, -3, NULL, FILE_END), 4);
    ok(SetEndOfFile(File), "Cannot truncate file, error %lu\n", GetLastError());
    ok(GetFileSizeEx(File, &Position), "Cannot query size\n");
    ok_eq_longlong(Position.QuadPart, 4);
}

START_TEST(FileMetadata)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    BY_HANDLE_FILE_INFORMATION Info;
    WCHAR Path[MAX_PATH];
    CHAR AnsiPath[MAX_PATH];
    FILETIME Write;
    LARGE_INTEGER Size;
    HANDLE File;
    DWORD Low, High, Error, Written;

    High = 42;
    Low = GetFileSize(NULL, &High);
    Error = GetLastError();
    ok_eq_ulong(Low, INVALID_FILE_SIZE);
    ok_eq_ulong(Error, ERROR_INVALID_HANDLE);
    ok_eq_ulong(High, 42);
    Size.QuadPart = 42;
    ok(!GetFileSizeEx(NULL, &Size), "Accepted NULL handle\n");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_HANDLE);
    ok_eq_longlong(Size.QuadPart, 42);
    ok_eq_ulong(GetFileAttributesW(L"CON"), FILE_ATTRIBUTE_ARCHIVE);
    ok(!GetFileAttributesExW(L"CON", GetFileExInfoStandard, &Data), "CON has no file metadata\n");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    Low = GetCompressedFileSizeW(L"CON", &High);
    Error = GetLastError();
    ok_eq_ulong(Low, INVALID_FILE_SIZE);
    ok_eq_ulong(Error, ERROR_INVALID_PARAMETER);
    ok_eq_ulong(High, 42);
    ok_eq_ulong(GetFileAttributesW(L"NUL"), FILE_ATTRIBUTE_ARCHIVE);
    ok_eq_ulong(GetFileAttributesA("NUL"), FILE_ATTRIBUTE_ARCHIVE);
    ok(!GetFileAttributesExW(L"", GetFileExInfoStandard, &Data), "Accepted empty path\n");
    ok_eq_ulong(GetLastError(), ERROR_PATH_NOT_FOUND);

    if (!GetTempFileNameA(".", "fmd", 0, AnsiPath))
    {
        ok(FALSE, "Cannot create temp file, error %lu\n", GetLastError());
        return;
    }
    MultiByteToWideChar(CP_ACP, 0, AnsiPath, -1, Path, ARRAYSIZE(Path));
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Open failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;

    ok_eq_ulong(GetFileType(File), FILE_TYPE_DISK);
    ok(WriteFile(File, "1234567", 7, &Written, NULL), "Write failed\n");
    ok_eq_ulong(Written, 7);
    ok(FlushFileBuffers(File), "Flush failed, error %lu\n", GetLastError());
    ok_eq_ulong(GetFileSize(File, &High), 7);
    ok_eq_ulong(High, 0);
    High = 42;
    ok_eq_ulong(GetCompressedFileSizeW(Path, &High), 7);
    ok_eq_ulong(High, 0);
    ok_eq_ulong(GetCompressedFileSizeA(AnsiPath, NULL), 7);
    ok(GetFileInformationByHandle(File, &Info), "File information failed, error %lu\n", GetLastError());
    ok_eq_ulong(Info.nFileSizeHigh, 0);
    ok_eq_ulong(Info.nFileSizeLow, 7);
    ok_eq_ulong(Info.nNumberOfLinks, 1);
    ok(GetFileTime(File, NULL, NULL, &Write), "Cannot query write time\n");
    ok_eq_long(CompareFileTime(&Write, &Info.ftLastWriteTime), 0);
    ok(SetFileTime(File, NULL, NULL, &Write), "Cannot set write time\n");
    ok(SetFileTime(File, NULL, NULL, NULL), "Cannot leave all times unchanged\n");
    ok(GetFileTime(File, NULL, NULL, NULL), "Query without outputs failed\n");
    ok(!GetFileAttributesExW(Path, GetFileExMaxInfoLevel, &Data), "Invalid level accepted\n");
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);
    ok(GetFileAttributesExA(AnsiPath, GetFileExInfoStandard, &Data), "Cannot query attributes\n");
    ok_eq_ulong(Data.nFileSizeLow, 7);
    ok_eq_ulong(Data.nFileSizeHigh, 0);
    ok_eq_ulong(Data.dwFileAttributes, Info.dwFileAttributes);
    TestPositions(File);
    CloseHandle(File);

    ok(SetFileAttributesW(Path, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_DIRECTORY), "Cannot hide file\n");
    ok_eq_ulong(GetFileAttributesA(AnsiPath), FILE_ATTRIBUTE_HIDDEN);
    ok(SetFileAttributesA(AnsiPath, 0), "Cannot clear attributes\n");
    ok_eq_ulong(GetFileAttributesW(Path), FILE_ATTRIBUTE_NORMAL);
Cleanup:
    ok(DeleteFileW(Path), "Cannot delete temporary file\n");
    High = 42;
    Low = GetCompressedFileSizeW(Path, &High);
    Error = GetLastError();
    ok_eq_ulong(Low, INVALID_FILE_SIZE);
    ok_eq_ulong(Error, ERROR_FILE_NOT_FOUND);
    ok_eq_ulong(High, 42);
}
