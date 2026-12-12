/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared file metadata fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_FILEMETA_TESTLIB_H
#define UCRTBASE_FILEMETA_TESTLIB_H

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#ifdef CreateMetaFile
#undef CreateMetaFile
#endif

static char FileMetaRunDirectory[MAX_PATH];
static char FileMetaOriginalDirectory[MAX_PATH];
static int FileMetaInside;

static void FileMetaRemoveFile(const char *Path)
{
    DWORD Attributes = GetFileAttributesA(Path);
    int Removed;
    DWORD Error;

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return;
    SetFileAttributesA(Path, FILE_ATTRIBUTE_NORMAL);
    Removed = DeleteFileA(Path) != 0;
    Error = GetLastError();
    ok(Removed, "fixture file %s removal failed with error %lu\n", Path, Error);
}

static void FileMetaRemoveDirectory(const char *Path)
{
    DWORD Attributes = GetFileAttributesA(Path);
    int Removed;
    DWORD Error;

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return;
    SetFileAttributesA(Path, FILE_ATTRIBUTE_NORMAL);
    Removed = RemoveDirectoryA(Path) != 0;
    Error = GetLastError();
    ok(Removed, "fixture directory %s removal failed with error %lu\n", Path, Error);
}

static void FileMetaRemoveKnownFixtures(void)
{
    static const char *Files[] =
    {
        "fmaccess-file.tmp",
        "fmaccess-wide.tmp",
        "fmchmod-file.tmp",
        "fmchmod-wide.tmp",
        "fmfstat-file.tmp",
        "fmstat-file.tmp",
    };
    char Path[MAX_PATH];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Files); ++i)
    {
        snprintf(Path, sizeof(Path), "%s\\%s", FileMetaRunDirectory, Files[i]);
        FileMetaRemoveFile(Path);
    }
    snprintf(Path, sizeof(Path), "%s\\fmstat-dir", FileMetaRunDirectory);
    FileMetaRemoveDirectory(Path);
}

static int FileMetaEnter(void)
{
    int Attempt;

    if (!_getcwd(FileMetaOriginalDirectory, sizeof(FileMetaOriginalDirectory)))
        return 0;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Length = snprintf(FileMetaRunDirectory, sizeof(FileMetaRunDirectory),
                              "filemeta-run-%lu-%d", (unsigned long)GetCurrentProcessId(), Attempt);

        if (Length < 0 || (size_t)Length >= sizeof(FileMetaRunDirectory))
            return 0;
        if (_mkdir(FileMetaRunDirectory) != 0)
        {
            if (errno == EEXIST)
                continue;
            return 0;
        }
        if (_chdir(FileMetaRunDirectory) == 0)
        {
            FileMetaInside = 1;
            return 1;
        }
        _rmdir(FileMetaRunDirectory);
        return 0;
    }
    return 0;
}

static void FileMetaLeave(void)
{
    int Restored;

    if (!FileMetaInside)
        return;
    Restored = _chdir(FileMetaOriginalDirectory) == 0;
    ok(Restored, "original working directory restoration failed with errno %d\n", errno);
    if (!Restored)
        return;
    FileMetaInside = 0;
    FileMetaRemoveKnownFixtures();
    FileMetaRemoveDirectory(FileMetaRunDirectory);
}

#endif
