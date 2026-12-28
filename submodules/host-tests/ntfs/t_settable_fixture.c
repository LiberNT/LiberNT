/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check failure paths in the NTFS attribute test without touching a volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wchar.h>

typedef wchar_t WCHAR;
typedef unsigned DWORD;
typedef int HANDLE, BOOL;

#define MAX_PATH 260
#define INVALID_HANDLE_VALUE (-1)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define START_TEST(name) static void name(void)
#define ok(test, ...) do { if (!(test)) ++Errors; } while (0)
#define skip(...) (++Errors)

enum { Success, NoPath, LongPath, NoName, Reservation, BaseDirectory, FileCreate, ChildDirectory };
static int Failure, Errors, Invalid, Checks, Closes;
static BOOL Reserved, OwnBase, OwnFile, OwnFolder;

/* Model the reservation, file and directory by distinct path markers. */
static BOOL
Reserve(WCHAR *Path)
{
    Path[0] = L'B';
    Reserved = Failure != NoName;
    return Reserved;
}

static BOOL
Delete(WCHAR *Path)
{
    if (Path[0] == L'B')
    {
        if (!Reserved)
            ++Invalid;
        if (Failure == Reservation)
            return 0;
        Reserved = 0;
    }
    else
    {
        if (!OwnFile || Path[0] != L'F')
            ++Invalid;
        OwnFile = 0;
    }
    return 1;
}

static BOOL
Directory(WCHAR *Path)
{
    if (Path[0] == L'B')
    {
        if (Reserved || Failure == NoName)
            ++Invalid;
        OwnBase = Failure != BaseDirectory;
        return OwnBase;
    }
    if (!OwnBase || Path[0] != L'D')
        ++Invalid;
    OwnFolder = Failure != ChildDirectory;
    return OwnFolder;
}

static BOOL
Remove(WCHAR *Path)
{
    BOOL *Owned = Path[0] == L'B' ? &OwnBase : &OwnFolder;

    if ((Path[0] != L'B' && Path[0] != L'D') || !*Owned || (Path[0] == L'B' && (OwnFile || OwnFolder)))
        ++Invalid;
    *Owned = 0;
    return 1;
}

static HANDLE
Create(WCHAR *Path)
{
    if (!OwnBase || Path[0] != L'F')
        ++Invalid;
    OwnFile = Failure != FileCreate;
    return OwnFile ? 1 : INVALID_HANDLE_VALUE;
}

#define GetTempPathW(size, buf) (Failure == NoPath ? 0u : Failure == LongPath ? (size) : 3u)
#define GetVolumePathNameW(path, root, size) ((void)(path), (void)(root), Failure == NoPath || Failure == LongPath ? ++Invalid : 1)
#define GetVolumeInformationW(root, a, b, c, d, e, fs, size) ((void)(fs), 1)
#define _wcsicmp(a, b) 0
#define GetTempFileNameW(path, prefix, unique, base) Reserve(base)
#define DeleteFileW(path) Delete(path)
#define CreateDirectoryW(path, sa) Directory(path)
#define RemoveDirectoryW(path) Remove(path)
#define CreateFileW(path, ...) Create(path)
#define CloseHandle(handle) ((handle) == 1 ? ++Closes : ++Invalid)
#define _snwprintf(buf, size, fmt, base) ((buf)[0] = wcscmp(fmt, L"%s\\file") == 0 ? L'F' : L'D')
#define CheckSettable(path, flags, kind) (OwnFile && OwnFolder ? ++Checks : ++Invalid)

#include "settable.h"

int main(void)
{
    int Failed = 0;

    for (Failure = Success; Failure <= ChildDirectory; ++Failure)
    {
        Errors = Invalid = Checks = Closes = 0;
        Reserved = OwnBase = OwnFile = OwnFolder = 0;
        SettableAttributes();
        if (Errors != (Failure != Success) || Invalid || OwnBase || OwnFile || OwnFolder ||
            Reserved != (Failure == Reservation) || Checks != (Failure == Success ? 2 : 0) ||
            Closes != (Failure == Success || Failure == ChildDirectory))
        {
            fprintf(stderr, "case %d: %d errors, %d invalid operations, %d checks, %d closes\n",
                    Failure, Errors, Invalid, Checks, Closes);
            Failed = 1;
        }
    }
    return Failed;
}
