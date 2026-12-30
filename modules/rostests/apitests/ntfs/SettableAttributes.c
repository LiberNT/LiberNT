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
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], FileSystem[16], Base[MAX_PATH];
    WCHAR File[MAX_PATH + ARRAYSIZE(L"\\file")], Folder[MAX_PATH + ARRAYSIZE(L"\\folder")];
    DWORD Length;
    HANDLE Handle;
    BOOL Created;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
    {
        ok(0, "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
        return;
    }
    if (!GetVolumePathNameW(Temp, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) ||
        _wcsicmp(FileSystem, L"NTFS") != 0)
    {
        skip("The temporary folder is not on NTFS\n");
        return;
    }
    if (!GetTempFileNameW(Temp, L"set", 0, Base))
    {
        ok(0, "GetTempFileNameW failed, error %lu\n", GetLastError());
        return;
    }
    if (!DeleteFileW(Base))
    {
        ok(0, "Deleting the reservation failed, error %lu\n", GetLastError());
        return;
    }
    Created = CreateDirectoryW(Base, NULL);
    ok(Created, "Creating the base directory failed, error %lu\n", GetLastError());
    if (!Created)
        return;

    _snwprintf(File, ARRAYSIZE(File), L"%s\\file", Base);
    _snwprintf(Folder, ARRAYSIZE(Folder), L"%s\\folder", Base);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        CloseHandle(Handle);
        Created = CreateDirectoryW(Folder, NULL);
        ok(Created, "Creating the child directory failed, error %lu\n", GetLastError());
        if (Created)
        {
            CheckSettable(File, 0, "file");
            CheckSettable(Folder, FILE_ATTRIBUTE_DIRECTORY, "folder");
            ok(RemoveDirectoryW(Folder), "Removing the child directory failed, error %lu\n", GetLastError());
        }
        ok(DeleteFileW(File), "Deleting the file failed, error %lu\n", GetLastError());
    }
    ok(RemoveDirectoryW(Base), "Removing the base directory failed, error %lu\n", GetLastError());
}
