/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the classes, sizes and errors of GetFileInformationByHandleEx
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static DECLSPEC_ALIGN(16) UCHAR Buffer[4096];

static DWORD
Query(HANDLE File, ULONG Class, PVOID Data, DWORD Size)
{
    SetLastError(KEPT);
    return GetFileInformationByHandleEx(File, (FILE_INFO_BY_HANDLE_CLASS)Class, Data, Size) ? ERROR_SUCCESS : GetLastError();
}

START_TEST(FileInformationClasses)
{
    /* 0: the class cannot be asked for */
    static const UCHAR Sizes[] = { 40, 24, 8, 0, 0, 0, 0, 32, 16, 8, 112, 112, 0, 116, 72, 72, 28, 4, 24, 96, 96, 0, 0, 4, 8, 0, 0, 0 };
    HANDLE File, Folder, Read, Write;
    WCHAR Path[MAX_PATH];
    DWORD Error;
    ULONG i;

    GetTempPathW(MAX_PATH, Path);
    Folder = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Folder != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    wcscat(Path, L"k32classes.txt");
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(CreatePipe(&Read, &Write, NULL, 0), "error %lu\n", GetLastError());

    ok_long(Query(File, ~0u, Buffer, sizeof(Buffer)), ERROR_INVALID_PARAMETER);
    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        winetest_push_context("class %lu", i);
        if (Sizes[i])
        {
            ok_long(Query(File, i, Buffer, Sizes[i] - 1), ERROR_BAD_LENGTH);
            ok_long(Query(File, i, Buffer, 0), ERROR_BAD_LENGTH);
        }
        else
        {
            ok_long(Query(File, i, Buffer, sizeof(Buffer)), ERROR_INVALID_PARAMETER);
            ok_long(Query(File, i, Buffer, 0), ERROR_INVALID_PARAMETER);
            ok_long(Query(NULL, i, Buffer, sizeof(Buffer)), ERROR_INVALID_PARAMETER);
        }
        winetest_pop_context();
    }

    ok_long(Query(File, FileBasicInfo, Buffer, 40), ERROR_SUCCESS);
    ok_long(GetLastError(), KEPT);
    ok_long(Query(File, FileStandardInfo, Buffer, 24), ERROR_SUCCESS);
    ok_long(Query(File, FileAlignmentInfo, Buffer, 4), ERROR_SUCCESS);
    ok_long(Query(File, FileNameInfo, Buffer, 8), ERROR_MORE_DATA);
    ok_long(Query(File, FileNormalizedNameInfo, Buffer, 8), ERROR_MORE_DATA);
    ok_long(Query(File, FileIdBothDirectoryInfo, Buffer, sizeof(Buffer)), ERROR_INVALID_PARAMETER);
    ok_long(Query(File, FileFullDirectoryInfo, Buffer, sizeof(Buffer)), ERROR_INVALID_PARAMETER);
    ok_long(Query(File, FileBasicInfo, NULL, 40), ERROR_NOACCESS);
    ok_long(Query(NULL, FileBasicInfo, Buffer, 40), ERROR_INVALID_HANDLE);

    /* An enumeration goes on until it is started again */
    ok_long(Query(Folder, FileFullDirectoryRestartInfo, Buffer, sizeof(Buffer)), ERROR_SUCCESS);
    for (i = 0, Error = ERROR_SUCCESS; i < 4096 && !Error; i++)
        Error = Query(Folder, FileFullDirectoryInfo, Buffer, sizeof(Buffer));
    ok_long(Error, ERROR_NO_MORE_FILES);
    ok_long(Query(Folder, FileFullDirectoryInfo, Buffer, sizeof(Buffer)), ERROR_NO_MORE_FILES);
    ok_long(Query(Folder, FileFullDirectoryRestartInfo, Buffer, sizeof(Buffer)), ERROR_SUCCESS);
    ok_long(Query(Folder, FileIdBothDirectoryRestartInfo, Buffer, sizeof(Buffer)), ERROR_SUCCESS);

    ok_long(Query(Read, FileBasicInfo, Buffer, sizeof(Buffer)), ERROR_SUCCESS);
    ok_long(Query(Read, FileStorageInfo, Buffer, sizeof(Buffer)), ERROR_NOT_SUPPORTED);
    ok_long(Query(Read, FileStreamInfo, Buffer, sizeof(Buffer)), ERROR_INVALID_PARAMETER);

    CloseHandle(Read);
    CloseHandle(Write);
    CloseHandle(File);
    CloseHandle(Folder);
}
