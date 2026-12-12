/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared file timestamp fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_FILETIME_TESTLIB_H
#define UCRTBASE_FILETIME_TESTLIB_H

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#ifdef CreateMetaFile
#undef CreateMetaFile
#endif

static char FileTimeRunDirectory[MAX_PATH];
static char FileTimeOriginalDirectory[MAX_PATH];
static int FileTimeInside;

static void FileTimeRemoveFile(const char *Path)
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

static void FileTimeRemoveDirectory(const char *Path)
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

static void FileTimeRemoveKnownFixtures(void)
{
    static const char *Files[] =
    {
        "ftfutime-file.tmp",
        "ftutime-file.tmp",
        "ftutime-readonly.tmp",
        "ftwutime-file.tmp",
        "ftwutime-readonly.tmp",
    };
    char Path[MAX_PATH];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Files); ++i)
    {
        snprintf(Path, sizeof(Path), "%s\\%s", FileTimeRunDirectory, Files[i]);
        FileTimeRemoveFile(Path);
    }
    snprintf(Path, sizeof(Path), "%s\\ftutime-dir", FileTimeRunDirectory);
    FileTimeRemoveDirectory(Path);
    snprintf(Path, sizeof(Path), "%s\\ftwutime-dir", FileTimeRunDirectory);
    FileTimeRemoveDirectory(Path);
}

static int FileTimeFilesystemIsFat(void)
{
    static int Cached = -1;
    char CurrentDirectory[MAX_PATH];
    char VolumePath[MAX_PATH];
    char FileSystem[32];
    int Queried;
    DWORD Error = 0;

    if (Cached >= 0)
        return Cached;
    if (!_getcwd(CurrentDirectory, sizeof(CurrentDirectory)))
    {
        ok(FALSE, "fixture filesystem current directory query failed with errno %d\n", errno);
        return 0;
    }
    if (!GetVolumePathNameA(CurrentDirectory, VolumePath, sizeof(VolumePath)))
    {
        Error = GetLastError();
        ok(FALSE, "fixture filesystem volume path query failed with error %lu\n", Error);
        return 0;
    }
    Queried = GetVolumeInformationA(VolumePath, NULL, 0, NULL, NULL, NULL,
                                    FileSystem, sizeof(FileSystem)) != 0;
    Error = GetLastError();
    ok(Queried, "fixture filesystem %s query failed with error %lu\n", VolumePath, Error);
    if (!Queried)
        return 0;
    Cached = !_stricmp(FileSystem, "FAT") || !_stricmp(FileSystem, "FAT32");
    return Cached;
}

static int FileTimeEnter(void)
{
    int Attempt;

    if (!_getcwd(FileTimeOriginalDirectory, sizeof(FileTimeOriginalDirectory)))
        return 0;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Length = snprintf(FileTimeRunDirectory, sizeof(FileTimeRunDirectory),
                              "filetime-run-%lu-%d", (unsigned long)GetCurrentProcessId(), Attempt);

        if (Length < 0 || (size_t)Length >= sizeof(FileTimeRunDirectory))
            return 0;
        if (_mkdir(FileTimeRunDirectory) != 0)
        {
            if (errno == EEXIST)
                continue;
            return 0;
        }
        if (_chdir(FileTimeRunDirectory) == 0)
        {
            FileTimeInside = 1;
            return 1;
        }
        _rmdir(FileTimeRunDirectory);
        return 0;
    }
    return 0;
}

static void FileTimeLeave(void)
{
    int Restored;

    if (!FileTimeInside)
        return;
    Restored = _chdir(FileTimeOriginalDirectory) == 0;
    ok(Restored, "original working directory restoration failed with errno %d\n", errno);
    if (!Restored)
        return;
    FileTimeInside = 0;
    FileTimeRemoveKnownFixtures();
    FileTimeRemoveDirectory(FileTimeRunDirectory);
}

#endif
