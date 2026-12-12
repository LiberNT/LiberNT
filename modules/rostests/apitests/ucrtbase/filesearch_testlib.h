/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for file search tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <windows.h>

#define FS_CREATE_TIME 946782245LL
#define FS_ACCESS_TIME 981173106LL
#define FS_WRITE_TIME  1015218367LL
#define FS_WRITE_FAT   1015218368LL

static unsigned FileSearchHandlerCalls;
static char FileSearchRunDirectory[MAX_PATH];
static char FileSearchOriginalDirectory[MAX_PATH];
static int FileSearchInside;

static void __cdecl
FileSearchInvalidHandler(const wchar_t *Expression,
                         const wchar_t *Function,
                         const wchar_t *File,
                         unsigned Line,
                         uintptr_t Reserved)
{
    ++FileSearchHandlerCalls;
}

static void
FileSearchReset(void)
{
    FileSearchHandlerCalls = 0;
    errno = 7;
    _doserrno = 0;
}

static int
FileSearchFilesystemIsFat(void)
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

static void
FileSearchUnixFileTime(long long UnixTime, FILETIME *Output)
{
    unsigned long long Value = ((unsigned long long)UnixTime + 11644473600ull) * 10000000ull;
    Output->dwLowDateTime = (unsigned long)Value;
    Output->dwHighDateTime = (unsigned long)(Value >> 32);
}

static int
FileSearchWriteFile(const char *Path, const char *Data, size_t Length)
{
    FILE *Stream = fopen(Path, "wb");
    if (!Stream)
        return 0;
    if (Length && fwrite(Data, 1, Length, Stream) != Length)
    {
        fclose(Stream);
        return 0;
    }
    return fclose(Stream) == 0;
}

static int
FileSearchEnter(void)
{
    int Attempt;

    if (!_getcwd(FileSearchOriginalDirectory, sizeof(FileSearchOriginalDirectory)))
        return 0;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Length = snprintf(FileSearchRunDirectory, sizeof(FileSearchRunDirectory),
                              "fsearch-run-%lu-%d", (unsigned long)GetCurrentProcessId(), Attempt);

        if (Length < 0 || (size_t)Length >= sizeof(FileSearchRunDirectory))
            return 0;
        if (_mkdir(FileSearchRunDirectory) != 0)
        {
            if (errno == EEXIST)
                continue;
            return 0;
        }
        if (_chdir(FileSearchRunDirectory) == 0)
        {
            FileSearchInside = 1;
            return 1;
        }
        _rmdir(FileSearchRunDirectory);
        return 0;
    }
    return 0;
}

static void
FileSearchRemoveFile(const char *Path)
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

static void
FileSearchRemoveDirectory(const char *Path)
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

static void
FileSearchRemoveKnownFixtures(void)
{
    static const char *Files[] =
    {
        "fsearch\\alpha.txt",
        "fsearch\\beta.bin",
        "fsearch\\hidden.txt",
        "fsearch\\read.txt",
    };
    char Path[MAX_PATH];
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(Files); ++i)
    {
        snprintf(Path, sizeof(Path), "%s\\%s", FileSearchRunDirectory, Files[i]);
        FileSearchRemoveFile(Path);
    }
    snprintf(Path, sizeof(Path), "%s\\fsearch\\dirx", FileSearchRunDirectory);
    FileSearchRemoveDirectory(Path);
    snprintf(Path, sizeof(Path), "%s\\fsearch", FileSearchRunDirectory);
    FileSearchRemoveDirectory(Path);
}

static void
FileSearchLeave(void)
{
    int Restored;

    if (!FileSearchInside)
        return;

    Restored = _chdir(FileSearchOriginalDirectory) == 0;
    ok(Restored, "original working directory restoration failed with errno %d\n", errno);
    if (!Restored)
        return;
    FileSearchInside = 0;
    FileSearchRemoveKnownFixtures();
    FileSearchRemoveDirectory(FileSearchRunDirectory);
}

static int
FileSearchSetup(void)
{
    HANDLE Handle;
    FILETIME CreateTime;
    FILETIME AccessTime;
    FILETIME WriteTime;
    int Ok = 1;

    if (!FileSearchEnter())
        return 0;
    if (_mkdir("fsearch") != 0)
        return 0;
    if (_mkdir("fsearch\\dirx") != 0)
        return 0;
    if (!FileSearchWriteFile("fsearch\\alpha.txt", "abc", 3)) Ok = 0;
    if (!FileSearchWriteFile("fsearch\\beta.bin", "", 0)) Ok = 0;
    if (!FileSearchWriteFile("fsearch\\hidden.txt", "h", 1)) Ok = 0;
    if (!FileSearchWriteFile("fsearch\\read.txt", "r", 1)) Ok = 0;
    if (!SetFileAttributesA("fsearch\\hidden.txt", FILE_ATTRIBUTE_HIDDEN)) Ok = 0;
    if (!SetFileAttributesA("fsearch\\read.txt", FILE_ATTRIBUTE_READONLY)) Ok = 0;

    FileSearchUnixFileTime(FS_CREATE_TIME, &CreateTime);
    FileSearchUnixFileTime(FS_ACCESS_TIME, &AccessTime);
    FileSearchUnixFileTime(FS_WRITE_TIME, &WriteTime);
    Handle = CreateFileA("fsearch\\alpha.txt", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return 0;
    if (!SetFileTime(Handle, &CreateTime, &AccessTime, &WriteTime)) Ok = 0;
    CloseHandle(Handle);
    return Ok;
}

static long long
FileSearchExpectedAccessTime(void)
{
    __time64_t Input = FS_ACCESS_TIME;
    struct tm *Local;
    struct tm Midnight;

    if (!FileSearchFilesystemIsFat())
        return FS_ACCESS_TIME;
    Local = _localtime64(&Input);
    if (!Local)
        return -1;
    Midnight = *Local;
    Midnight.tm_hour = 0;
    Midnight.tm_min = 0;
    Midnight.tm_sec = 0;
    Midnight.tm_isdst = -1;
    return _mktime64(&Midnight);
}

static long long
FileSearchExpectedWriteTime(void)
{
    return FileSearchFilesystemIsFat() ? FS_WRITE_FAT : FS_WRITE_TIME;
}

static int
FileSearchNameIndex(const char *Name)
{
    static const char *const Names[] =
    {
        ".", "..", "alpha.txt", "beta.bin", "dirx", "hidden.txt", "read.txt"
    };
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Names); ++i)
        if (!strcmp(Name, Names[i]))
            return (int)i;
    return -1;
}
