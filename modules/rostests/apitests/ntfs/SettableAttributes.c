/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that every user-settable attribute can be set on a file and a folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

static const struct
{
    DWORD Flag;
    PCSTR Name;
} Settable[] =
{
    { FILE_ATTRIBUTE_READONLY, "READONLY" },
    { FILE_ATTRIBUTE_HIDDEN, "HIDDEN" },
    { FILE_ATTRIBUTE_SYSTEM, "SYSTEM" },
    { FILE_ATTRIBUTE_ARCHIVE, "ARCHIVE" },
    { FILE_ATTRIBUTE_TEMPORARY, "TEMPORARY" },
    { FILE_ATTRIBUTE_OFFLINE, "OFFLINE" },
    { FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, "NOT_CONTENT_INDEXED" },
    { FILE_ATTRIBUTE_NO_SCRUB_DATA, "NO_SCRUB_DATA" },
    { FILE_ATTRIBUTE_PINNED, "PINNED" },
    { FILE_ATTRIBUTE_UNPINNED, "UNPINNED" },
};

static VOID
CheckSettable(PCWSTR Path, DWORD Kept, PCSTR Kind)
{
    ULONG Index;
    DWORD Attributes;

    for (Index = 0; Index < ARRAYSIZE(Settable); ++Index)
    {
        BOOL Refused = Kept && Settable[Index].Flag == FILE_ATTRIBUTE_TEMPORARY;
        BOOL Done;

        SetLastError(0xdeadbeef);
        Done = SetFileAttributesW(Path, Settable[Index].Flag);
        if (Refused)
            ok(!Done && GetLastError() == ERROR_INVALID_PARAMETER, "%s %s: got %d, %lu\n",
               Kind, Settable[Index].Name, Done, GetLastError());
        else
            ok(Done, "%s %s: got %lu\n", Kind, Settable[Index].Name, GetLastError());
        Attributes = GetFileAttributesW(Path);
        ok(Attributes == (Kept | (Refused ? 0 : Settable[Index].Flag)), "%s %s: attributes 0x%lx\n",
           Kind, Settable[Index].Name, Attributes);
        ok(SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL), "%s %s: reset got %lu\n",
           Kind, Settable[Index].Name, GetLastError());
        Attributes = GetFileAttributesW(Path);
        ok(Attributes == (Kept ? Kept : FILE_ATTRIBUTE_NORMAL), "%s %s: reset left 0x%lx\n",
           Kind, Settable[Index].Name, Attributes);
    }
}

START_TEST(SettableAttributes)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], FileSystem[16], Base[MAX_PATH], File[MAX_PATH], Folder[MAX_PATH];
    HANDLE Handle;

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!GetVolumePathNameW(Temp, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) ||
        _wcsicmp(FileSystem, L"NTFS") != 0)
    {
        skip("The temporary folder is not on NTFS\n");
        return;
    }
    GetTempFileNameW(Temp, L"set", 0, Base);
    DeleteFileW(Base);
    ok(CreateDirectoryW(Base, NULL), "got %lu\n", GetLastError());
    _snwprintf(File, ARRAYSIZE(File), L"%s\\file", Base);
    _snwprintf(Folder, ARRAYSIZE(Folder), L"%s\\folder", Base);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    CloseHandle(Handle);
    ok(CreateDirectoryW(Folder, NULL), "got %lu\n", GetLastError());

    CheckSettable(File, 0, "file");
    CheckSettable(Folder, FILE_ATTRIBUTE_DIRECTORY, "folder");

    ok(DeleteFileW(File), "got %lu\n", GetLastError());
    ok(RemoveDirectoryW(Folder), "got %lu\n", GetLastError());
    ok(RemoveDirectoryW(Base), "got %lu\n", GetLastError());
}
