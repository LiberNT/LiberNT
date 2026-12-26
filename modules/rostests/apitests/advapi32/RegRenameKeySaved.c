/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a renamed key keeps its new name in the hive file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/setypes.h>

#define SOURCE_KEY L"Software\\LiberNTRenameSource"
#define MOUNT_NAME L"LiberNTRenameTest"
#define KEY_COUNT 3000

#define HIVE_HEADER_SIZE 0x1000
#define HIVE_ROOT_OFFSET 0x24
#define KEY_SIGNATURE 0x6b6e
#define KEY_COUNT_OFFSET 0x14
#define KEY_LIST_OFFSET 0x1c
#define LIST_FAST 0x666c
#define LIST_HASH 0x686c
#define LIST_ROOT 0x6972
#define LIST_ENTRIES_OFFSET 4

static LONG (WINAPI *RenameKey)(HKEY, PCWSTR, PCWSTR);

static
BOOL
SaveKeys(PCWSTR Path)
{
    WCHAR Name[32];
    HKEY Source, Key;
    LONG Error;
    ULONG i;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, SOURCE_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Source, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; i < KEY_COUNT && Error == ERROR_SUCCESS; i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"Key%04lu", i);
        Error = RegCreateKeyExW(Source, Name, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
        if (Error == ERROR_SUCCESS)
            RegCloseKey(Key);
    }
    ok(Error == ERROR_SUCCESS, "creating key %lu returned %ld\n", i, Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSaveKeyW(Source, Path, NULL);
        ok(Error == ERROR_SUCCESS, "RegSaveKeyW returned %ld\n", Error);
    }
    RegCloseKey(Source);
    RegDeleteTreeW(HKEY_CURRENT_USER, SOURCE_KEY);
    return Error == ERROR_SUCCESS;
}

static
HKEY
MountKeys(PCWSTR Path)
{
    HKEY Root = NULL;
    LONG Error;

    Error = RegLoadKeyW(HKEY_USERS, MOUNT_NAME, Path);
    ok(Error == ERROR_SUCCESS, "RegLoadKeyW returned %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return NULL;
    Error = RegOpenKeyExW(HKEY_USERS, MOUNT_NAME, 0, KEY_ALL_ACCESS, &Root);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW returned %ld\n", Error);
    return Root;
}

static
VOID
UnmountKeys(HKEY Root)
{
    LONG Error;

    if (Root)
        RegCloseKey(Root);
    Error = RegUnLoadKeyW(HKEY_USERS, MOUNT_NAME);
    ok(Error == ERROR_SUCCESS, "RegUnLoadKeyW returned %ld\n", Error);
}

static
VOID
CheckKeys(HKEY Root, PCWSTR OldName, PCWSTR NewName)
{
    DWORD Count = 0, Length;
    WCHAR Name[32];
    ULONG i, Seen = 0;
    BOOL Old = FALSE, New = FALSE;
    HKEY Key;
    LONG Error;

    Error = RegQueryInfoKeyW(Root, NULL, NULL, NULL, &Count, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "RegQueryInfoKeyW returned %ld\n", Error);
    ok(Count == KEY_COUNT, "%lu keys\n", Count);
    for (i = 0; i <= KEY_COUNT; i++)
    {
        Length = ARRAYSIZE(Name);
        if (RegEnumKeyExW(Root, i, Name, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Seen++;
        Old |= !lstrcmpiW(Name, OldName);
        New |= !lstrcmpiW(Name, NewName);
    }
    ok(Seen == KEY_COUNT, "%lu keys listed\n", Seen);
    ok(!Old, "%ls is still listed\n", OldName);
    ok(New, "%ls is not listed\n", NewName);
    Error = RegOpenKeyExW(Root, OldName, 0, KEY_READ, &Key);
    ok(Error == ERROR_FILE_NOT_FOUND, "opening %ls returned %ld\n", OldName, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    Error = RegOpenKeyExW(Root, NewName, 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "opening %ls returned %ld\n", NewName, Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
}

static
const BYTE *
GetCell(const BYTE *Hive, DWORD Size, DWORD Cell, DWORD Needed)
{
    LONG CellSize;

    if (Size < HIVE_HEADER_SIZE || Cell > Size - HIVE_HEADER_SIZE ||
        Size - HIVE_HEADER_SIZE - Cell < sizeof(LONG) + Needed)
    {
        return NULL;
    }
    CellSize = *(const LONG *)(Hive + HIVE_HEADER_SIZE + Cell);
    if (CellSize >= 0 || (DWORD)-CellSize < sizeof(LONG) + Needed)
        return NULL;
    return Hive + HIVE_HEADER_SIZE + Cell + sizeof(LONG);
}

static
ULONG
CheckList(const BYTE *Hive, DWORD Size, DWORD Cell, BOOL Nested)
{
    const BYTE *List = GetCell(Hive, Size, Cell, LIST_ENTRIES_OFFSET), *Key;
    ULONG i, Count, EntrySize, Bad = 0, Total = 0;
    WORD Signature;
    DWORD Entry;

    ok(List != NULL, "list 0x%lx is not allocated\n", Cell);
    if (!List)
        return 0;
    Signature = *(const WORD *)List;
    Count = *(const WORD *)(List + sizeof(WORD));
    EntrySize = Signature == LIST_FAST || Signature == LIST_HASH ? 2 * sizeof(DWORD) : sizeof(DWORD);
    List = GetCell(Hive, Size, Cell, LIST_ENTRIES_OFFSET + Count * EntrySize);
    ok(List != NULL, "list 0x%lx is too short for %lu entries\n", Cell, Count);
    if (!List)
        return 0;
    for (i = 0; i < Count; i++)
    {
        Entry = *(const DWORD *)(List + LIST_ENTRIES_OFFSET + i * EntrySize);
        if (Signature == LIST_ROOT && !Nested)
        {
            Total += CheckList(Hive, Size, Entry, TRUE);
            continue;
        }
        Key = GetCell(Hive, Size, Entry, KEY_LIST_OFFSET + sizeof(DWORD));
        if (!Key || *(const WORD *)Key != KEY_SIGNATURE)
            Bad++;
        Total++;
    }
    ok(Bad == 0, "list 0x%lx has %lu entries without a key\n", Cell, Bad);
    return Total;
}

static
VOID
CheckFile(PCWSTR Path)
{
    DWORD Size, Read = 0;
    const BYTE *Root;
    HANDLE File;
    BYTE *Hive;
    ULONG Count;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "opening the file failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Size = GetFileSize(File, NULL);
    Hive = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Hive && ReadFile(File, Hive, Size, &Read, NULL) && Read == Size && Size > HIVE_HEADER_SIZE)
    {
        Root = GetCell(Hive, Size, *(const DWORD *)(Hive + HIVE_ROOT_OFFSET), KEY_LIST_OFFSET + sizeof(DWORD));
        ok(Root != NULL, "the root key is not allocated\n");
        if (Root)
        {
            Count = *(const DWORD *)(Root + KEY_COUNT_OFFSET);
            ok(Count == KEY_COUNT, "%lu keys in the file\n", Count);
            Count = CheckList(Hive, Size, *(const DWORD *)(Root + KEY_LIST_OFFSET), FALSE);
            ok(Count == KEY_COUNT, "%lu list entries in the file\n", Count);
        }
    }
    else
    {
        ok(FALSE, "reading %lu of %lu bytes failed with %lu\n", Read, Size, GetLastError());
    }
    if (Hive)
        HeapFree(GetProcessHeap(), 0, Hive);
    CloseHandle(File);
}

static
VOID
TestRename(PCWSTR Path, PCWSTR OldName, PCWSTR NewName)
{
    HKEY Root;
    LONG Error;

    winetest_push_context("%ls to %ls", OldName, NewName);
    Root = MountKeys(Path);
    if (Root)
    {
        Error = RenameKey(Root, OldName, NewName);
        ok(Error == ERROR_SUCCESS, "RegRenameKey returned %ld\n", Error);
        CheckKeys(Root, OldName, NewName);
        UnmountKeys(Root);
        CheckFile(Path);
        Root = MountKeys(Path);
        if (Root)
        {
            CheckKeys(Root, OldName, NewName);
            UnmountKeys(Root);
        }
    }
    winetest_pop_context();
}

START_TEST(RegRenameKeySaved)
{
    static const PCWSTR Suffixes[] = { L"", L".LOG", L".LOG1", L".LOG2" };
    BOOLEAN Backup = FALSE, Restore = FALSE, Ignored;
    WCHAR Path[MAX_PATH], File[MAX_PATH];
    ULONG i;

    RenameKey = (PVOID)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "RegRenameKey");
    ok(RenameKey != NULL, "no RegRenameKey\n");
    if (!RenameKey)
        return;
    if (!NT_SUCCESS(RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &Backup)) ||
        !NT_SUCCESS(RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, TRUE, FALSE, &Restore)))
    {
        skip("the backup and restore privileges are missing\n");
        return;
    }
    GetTempPathW(ARRAYSIZE(Path), Path);
    StringCchCatW(Path, ARRAYSIZE(Path), L"LiberNTRename.hiv");
    DeleteFileW(Path);
    if (SaveKeys(Path))
    {
        TestRename(Path, L"Key0000", L"Zebra");
        TestRename(Path, L"Key1500", L"Another");
        TestRename(Path, L"Key2999", L"Beaver");
        TestRename(Path, L"Key0700", L"Key0700Longer");
        TestRename(Path, L"Key2200", L"Yellow");
    }
    for (i = 0; i < ARRAYSIZE(Suffixes); i++)
    {
        StringCchPrintfW(File, ARRAYSIZE(File), L"%s%s", Path, Suffixes[i]);
        SetFileAttributesW(File, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(File);
    }
    RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, Restore, FALSE, &Ignored);
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, Backup, FALSE, &Ignored);
}
