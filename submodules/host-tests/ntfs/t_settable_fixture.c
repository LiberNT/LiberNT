/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check failure paths in the NTFS attribute test without touching a volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "modules/rostests/apitests/ntfs/SettableAttributes.c"
#include <hostapitest.h>

#define BASE L"T:\\set1.tmp"
#define ATTRIBUTES (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE | \
                    FILE_ATTRIBUTE_TEMPORARY | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_NOT_CONTENT_INDEXED | \
                    FILE_ATTRIBUTE_NO_SCRUB_DATA | FILE_ATTRIBUTE_PINNED | FILE_ATTRIBUTE_UNPINNED)

typedef struct
{
    BOOL Exists;
    DWORD Attributes;
} ITEM;

enum { Success, NoPath, LongPath, OtherFileSystem, NoName, Reservation, BaseDirectory, FileCreate, ChildDirectory,
       NotSet, NotReset, Lost };
static int Failure, Handles, Sets;
static ITEM Base, File, Folder;
static DWORD LastError;

static ITEM *
Find(LPCWSTR Path)
{
    if (!wcscmp(Path, BASE))
        return &Base;
    HOST_CHECK(Base.Exists && (Base.Attributes & FILE_ATTRIBUTE_DIRECTORY));
    if (!wcscmp(Path, BASE L"\\file"))
        return &File;
    HOST_CHECK(!wcscmp(Path, BASE L"\\folder"));
    return &Folder;
}

static BOOL
Fail(DWORD Error)
{
    LastError = Error;
    return FALSE;
}

static BOOL
Make(ITEM *Item, DWORD Attributes)
{
    HOST_CHECK(!Item->Exists);
    Item->Exists = TRUE;
    Item->Attributes = Attributes;
    return TRUE;
}

DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

DWORD WINAPI
GetTempPathW(DWORD Size, LPWSTR Path)
{
    if (Failure == NoPath || Failure == LongPath)
        return Failure == LongPath ? Size : 0;
    wcscpy(Path, L"T:\\");
    return 3;
}

BOOL WINAPI
GetVolumePathNameW(LPCWSTR Path, LPWSTR Root, DWORD Size)
{
    HOST_CHECK(Failure != NoPath && Failure != LongPath && !wcscmp(Path, L"T:\\"));
    wcscpy(Root, Path);
    return TRUE;
}

BOOL WINAPI
GetVolumeInformationW(LPCWSTR Root, LPWSTR Name, DWORD NameSize, LPDWORD Serial, LPDWORD Component, LPDWORD Flags,
                      LPWSTR FileSystem, DWORD Size)
{
    HOST_CHECK(!wcscmp(Root, L"T:\\"));
    wcscpy(FileSystem, Failure == OtherFileSystem ? L"FAT32" : L"NTFS");
    return TRUE;
}

UINT WINAPI
GetTempFileNameW(LPCWSTR Path, LPCWSTR Prefix, UINT Unique, LPWSTR Name)
{
    HOST_CHECK(!wcscmp(Path, L"T:\\") && !Unique);
    if (Failure == NoName)
        return 0;
    wcscpy(Name, BASE);
    return Make(&Base, FILE_ATTRIBUTE_ARCHIVE);
}

BOOL WINAPI
CreateDirectoryW(LPCWSTR Path, LPSECURITY_ATTRIBUTES Security)
{
    ITEM *Item = Find(Path);

    if (Failure == (Item == &Base ? BaseDirectory : ChildDirectory))
        return Fail(ERROR_DISK_FULL);
    HOST_CHECK(Item != &File);
    return Make(Item, FILE_ATTRIBUTE_DIRECTORY);
}

HANDLE WINAPI
CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags,
            HANDLE Template)
{
    ITEM *Item = Find(Path);

    HOST_CHECK(Item == &File && Disposition == CREATE_NEW);
    if (Failure == FileCreate)
    {
        LastError = ERROR_DISK_FULL;
        return INVALID_HANDLE_VALUE;
    }
    Make(Item, FILE_ATTRIBUTE_ARCHIVE);
    Handles++;
    return Item;
}

BOOL WINAPI
CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle == &File && Handles == 1);
    Handles--;
    return TRUE;
}

BOOL WINAPI
DeleteFileW(LPCWSTR Path)
{
    ITEM *Item = Find(Path);

    HOST_CHECK(Item->Exists && !(Item->Attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY)) && !Handles);
    if (Item == &Base && Failure == Reservation)
        return Fail(ERROR_ACCESS_DENIED);
    Item->Exists = FALSE;
    return TRUE;
}

BOOL WINAPI
RemoveDirectoryW(LPCWSTR Path)
{
    ITEM *Item = Find(Path);

    HOST_CHECK(Item->Exists && (Item->Attributes & FILE_ATTRIBUTE_DIRECTORY));
    HOST_CHECK(Item != &Base || (!File.Exists && !Folder.Exists));
    Item->Exists = FALSE;
    return TRUE;
}

/* SettableAttributes passes on Windows 11 with these rules */
BOOL WINAPI
SetFileAttributesW(LPCWSTR Path, DWORD Attributes)
{
    ITEM *Item = Find(Path);
    DWORD Kind = Item->Attributes & FILE_ATTRIBUTE_DIRECTORY;

    HOST_CHECK(Item->Exists && !Handles);
    Sets++;
    if (Kind && (Attributes & FILE_ATTRIBUTE_TEMPORARY))
        return Fail(ERROR_INVALID_PARAMETER);
    if (Failure == NotSet && (Attributes & FILE_ATTRIBUTE_OFFLINE))
        return Fail(ERROR_ACCESS_DENIED);
    if (Failure == NotReset && Attributes == FILE_ATTRIBUTE_NORMAL && (Item->Attributes & FILE_ATTRIBUTE_PINNED))
        return Fail(ERROR_ACCESS_DENIED);
    if (Failure == Lost)
        Attributes &= ~FILE_ATTRIBUTE_UNPINNED;
    Item->Attributes = Kind | (Attributes & ATTRIBUTES);
    return TRUE;
}

DWORD WINAPI
GetFileAttributesW(LPCWSTR Path)
{
    ITEM *Item = Find(Path);

    HOST_CHECK(Item->Exists);
    return Item->Attributes ? Item->Attributes : FILE_ATTRIBUTE_NORMAL;
}

int
main(void)
{
    /* The set, the read after it, and the read after the reset for a file and a folder */
    static const int Errors[] = { 0, 1, 1, 0, 1, 1, 1, 1, 1, 4, 4, 2 };

    for (Failure = Success; Failure <= Lost; ++Failure)
    {
        BOOL Checked = Failure == Success || Failure >= NotSet;

        ZeroMemory(&Base, sizeof(Base));
        ZeroMemory(&File, sizeof(File));
        ZeroMemory(&Folder, sizeof(Folder));
        Handles = Sets = winetest_failures = winetest_skipped = 0;
        func_SettableAttributes();
        HOST_CHECK_MSG(winetest_failures == Errors[Failure], "case %d: %d errors", Failure, (int)winetest_failures);
        HOST_CHECK(winetest_skipped == (Failure == OtherFileSystem));
        HOST_CHECK(!File.Exists && !Folder.Exists && !Handles && Base.Exists == (Failure == Reservation));
        HOST_CHECK(Sets == (Checked ? 4 * ARRAYSIZE(Settable) : 0));
    }
    return HOST_CHECK_DONE();
}
