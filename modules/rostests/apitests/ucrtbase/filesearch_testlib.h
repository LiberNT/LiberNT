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
FileSearchSetup(void)
{
    HANDLE Handle;
    FILETIME CreateTime;
    FILETIME AccessTime;
    FILETIME WriteTime;
    int Ok = 1;

    SetFileAttributesA("fsearch\\hidden.txt", FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesA("fsearch\\read.txt", FILE_ATTRIBUTE_NORMAL);
    _mkdir("fsearch");
    _mkdir("fsearch\\dirx");
    remove("fsearch\\alpha.txt");
    remove("fsearch\\beta.bin");
    remove("fsearch\\hidden.txt");
    remove("fsearch\\read.txt");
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
    struct tm *Local = _localtime64(&Input);
    struct tm Midnight;

    if (!Local)
        return -1;
    Midnight = *Local;
    Midnight.tm_hour = 0;
    Midnight.tm_min = 0;
    Midnight.tm_sec = 0;
    Midnight.tm_isdst = -1;
    return _mktime64(&Midnight);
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
