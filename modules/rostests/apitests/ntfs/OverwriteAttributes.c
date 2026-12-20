/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which attributes an overwriting open must ask for on a hidden or system file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>

#include <ndk/obfuncs.h>

#define OW_H FILE_ATTRIBUTE_HIDDEN
#define OW_S FILE_ATTRIBUTE_SYSTEM
#define OW_R FILE_ATTRIBUTE_READONLY
#define OW_A FILE_ATTRIBUTE_ARCHIVE
#define OW_N FILE_ATTRIBUTE_NORMAL

typedef struct _OVERWRITE_TEST
{
    DWORD Existing;
    ULONG Disposition;
    DWORD Requested;
    NTSTATUS Status;
    DWORD After;
} OVERWRITE_TEST;

typedef struct _OVERWRITE_WIN32_TEST
{
    DWORD Existing;
    DWORD Disposition;
    DWORD Requested;
    DWORD Error;
    DWORD After;
} OVERWRITE_WIN32_TEST;

typedef struct _OVERWRITE_STREAM_TEST
{
    DWORD Existing;
    BOOL StreamExists;
    ULONG Disposition;
    DWORD Requested;
    NTSTATUS Status;
    DWORD After;
} OVERWRITE_STREAM_TEST;

static WCHAR Item[MAX_PATH];
static WCHAR ItemStream[MAX_PATH];

static BOOL
MakeItem(DWORD Attributes)
{
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Made;

    SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Item);
    Handle = CreateFileW(Item, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    Made = Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, "x", 1, &Written, NULL) && Written == 1;
    if (Handle != INVALID_HANDLE_VALUE)
        Made = CloseHandle(Handle) && Made;
    if (Made)
        Made = SetFileAttributesW(Item, Attributes);
    ok(Made, "%ls was not made with 0x%lx: %lu\n", Item, Attributes, GetLastError());
    return Made;
}

static VOID
CheckItem(PCSTR Kind, ULONG Index, BOOL Opened, DWORD After)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    BOOL Read = GetFileAttributesExW(Item, GetFileExInfoStandard, &Data);

    ok(Read, "%s %lu: the attributes were not read: %lu\n", Kind, Index, GetLastError());
    if (!Read)
        return;
    ok(Data.dwFileAttributes == After, "%s %lu: attributes 0x%lx\n", Kind, Index, Data.dwFileAttributes);
    ok(Data.nFileSizeHigh == 0 && Data.nFileSizeLow == (Opened ? 0 : 1), "%s %lu: size %lu\n", Kind, Index,
       Data.nFileSizeLow);
}

static VOID
TestNative(VOID)
{
    static const OVERWRITE_TEST Tests[] =
    {
        { OW_H, FILE_OVERWRITE_IF, OW_N, STATUS_ACCESS_DENIED, OW_H },
        { OW_H, FILE_OVERWRITE_IF, OW_H, STATUS_SUCCESS, OW_H | OW_A },
        { OW_H, FILE_OVERWRITE_IF, OW_S, STATUS_ACCESS_DENIED, OW_H },
        { OW_H, FILE_OVERWRITE_IF, OW_H | OW_S, STATUS_SUCCESS, OW_H | OW_S | OW_A },
        { OW_S, FILE_OVERWRITE_IF, OW_N, STATUS_ACCESS_DENIED, OW_S },
        { OW_S, FILE_OVERWRITE_IF, OW_S, STATUS_SUCCESS, OW_S | OW_A },
        { OW_S, FILE_OVERWRITE_IF, OW_H, STATUS_ACCESS_DENIED, OW_S },
        { OW_H | OW_S, FILE_OVERWRITE_IF, OW_H, STATUS_ACCESS_DENIED, OW_H | OW_S },
        { OW_H | OW_S, FILE_OVERWRITE_IF, OW_S, STATUS_ACCESS_DENIED, OW_H | OW_S },
        { OW_H | OW_S, FILE_OVERWRITE_IF, OW_H | OW_S, STATUS_SUCCESS, OW_H | OW_S | OW_A },
        { OW_H | OW_A, FILE_OVERWRITE_IF, OW_H | OW_A, STATUS_SUCCESS, OW_H | OW_A },
        { OW_A, FILE_OVERWRITE_IF, OW_N, STATUS_SUCCESS, OW_A },
        { OW_A, FILE_OVERWRITE_IF, OW_H, STATUS_SUCCESS, OW_H | OW_A },
        { OW_H, FILE_OVERWRITE, OW_N, STATUS_ACCESS_DENIED, OW_H },
        { OW_H, FILE_OVERWRITE, OW_H, STATUS_SUCCESS, OW_H | OW_A },
        { OW_S, FILE_OVERWRITE, OW_N, STATUS_ACCESS_DENIED, OW_S },
        { OW_H, FILE_SUPERSEDE, OW_N, STATUS_ACCESS_DENIED, OW_H },
        { OW_H, FILE_SUPERSEDE, OW_H, STATUS_SUCCESS, OW_H | OW_A },
        { OW_S, FILE_SUPERSEDE, OW_N, STATUS_ACCESS_DENIED, OW_S },
        { OW_H | OW_R, FILE_OVERWRITE_IF, OW_H, STATUS_ACCESS_DENIED, OW_H | OW_R },
        { OW_H | OW_R, FILE_OVERWRITE_IF, OW_N, STATUS_ACCESS_DENIED, OW_H | OW_R },
        { OW_H, FILE_OPEN, OW_N, STATUS_SUCCESS, OW_H },
        { OW_H, FILE_OPEN_IF, OW_N, STATUS_SUCCESS, OW_H },
        { OW_H, FILE_OVERWRITE, 0, STATUS_ACCESS_DENIED, OW_H },
        { OW_H, FILE_OVERWRITE_IF, 0, STATUS_ACCESS_DENIED, OW_H },
        { OW_H, FILE_SUPERSEDE, 0, STATUS_ACCESS_DENIED, OW_H },
        { OW_S, FILE_OVERWRITE, 0, STATUS_ACCESS_DENIED, OW_S },
        { OW_A, FILE_OVERWRITE, 0, STATUS_SUCCESS, OW_A },
        { OW_R, FILE_SUPERSEDE, OW_N, STATUS_ACCESS_DENIED, OW_R },
        { OW_R, FILE_OVERWRITE, OW_N, STATUS_ACCESS_DENIED, OW_R },
        { OW_R, FILE_OVERWRITE_IF, OW_R, STATUS_ACCESS_DENIED, OW_R },
    };
    UNICODE_STRING Name;
    ULONG Index;

    if (!RtlDosPathNameToNtPathName_U(Item, &Name, NULL, NULL))
    {
        ok(0, "%ls was not converted\n", Item);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        OBJECT_ATTRIBUTES Attributes;
        IO_STATUS_BLOCK Io;
        HANDLE Handle = NULL;
        NTSTATUS Status;
        BOOL Opened;

        if (!MakeItem(Tests[Index].Existing))
            break;
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtCreateFile(&Handle, GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Io, NULL, Tests[Index].Requested, 0,
                              Tests[Index].Disposition, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                              NULL, 0);
        ok(Status == Tests[Index].Status, "native %lu: status 0x%lx\n", Index, Status);
        Opened = NT_SUCCESS(Status);
        if (Opened)
            NtClose(Handle);
        CheckItem("native", Index, Opened && Tests[Index].Disposition != FILE_OPEN &&
                  Tests[Index].Disposition != FILE_OPEN_IF, Tests[Index].After);
    }
    RtlFreeUnicodeString(&Name);
}

static VOID
TestWin32(VOID)
{
    static const OVERWRITE_WIN32_TEST Tests[] =
    {
        { OW_H, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, ERROR_ACCESS_DENIED, OW_H },
        { OW_H, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, ERROR_SUCCESS, OW_H | OW_A },
        { OW_S, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, ERROR_ACCESS_DENIED, OW_S },
        { OW_H, CREATE_ALWAYS, 0, ERROR_ACCESS_DENIED, OW_H },
        { OW_H | OW_S, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM, ERROR_SUCCESS,
          OW_H | OW_S | OW_A },
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        HANDLE Handle;
        DWORD Error;

        if (!MakeItem(Tests[Index].Existing))
            break;
        SetLastError(0xdeadbeef);
        Handle = CreateFileW(Item, GENERIC_WRITE, 0, NULL, Tests[Index].Disposition, Tests[Index].Requested, NULL);
        Error = Handle == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
        ok(Error == Tests[Index].Error, "win32 %lu: error %lu\n", Index, Error);
        if (Handle != INVALID_HANDLE_VALUE)
            CloseHandle(Handle);
        CheckItem("win32", Index, Handle != INVALID_HANDLE_VALUE, Tests[Index].After);
    }
}

static VOID
TestNamedStream(VOID)
{
    static const OVERWRITE_STREAM_TEST Tests[] =
    {
        { OW_H, TRUE, FILE_OVERWRITE_IF, OW_N, STATUS_SUCCESS, OW_H | OW_A },
        { OW_H, TRUE, FILE_OVERWRITE, 0, STATUS_SUCCESS, OW_H | OW_A },
        { OW_H, TRUE, FILE_SUPERSEDE, OW_N, STATUS_SUCCESS, OW_H | OW_A },
        { OW_H, FALSE, FILE_OVERWRITE_IF, OW_N, STATUS_SUCCESS, OW_H | OW_A },
        { OW_S, TRUE, FILE_OVERWRITE_IF, OW_N, STATUS_SUCCESS, OW_S | OW_A },
        { OW_R, TRUE, FILE_OVERWRITE_IF, OW_N, STATUS_ACCESS_DENIED, OW_R },
        { OW_R, TRUE, FILE_OPEN, OW_N, STATUS_ACCESS_DENIED, OW_R },
    };
    UNICODE_STRING Name;
    ULONG Index;

    if (!RtlDosPathNameToNtPathName_U(ItemStream, &Name, NULL, NULL))
    {
        ok(0, "%ls was not converted\n", ItemStream);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        OBJECT_ATTRIBUTES Attributes;
        IO_STATUS_BLOCK Io;
        HANDLE Handle = NULL;
        NTSTATUS Status;
        DWORD Written = 0;
        BOOL Made = TRUE;

        if (!MakeItem(FILE_ATTRIBUTE_NORMAL))
            break;
        if (Tests[Index].StreamExists)
        {
            Handle = CreateFileW(ItemStream, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
            Made = Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, "s", 1, &Written, NULL) && Written == 1;
            if (Handle != INVALID_HANDLE_VALUE)
                Made = CloseHandle(Handle) && Made;
        }
        Made = Made && SetFileAttributesW(Item, Tests[Index].Existing);
        ok(Made, "stream %lu: %ls was not made: %lu\n", Index, ItemStream, GetLastError());
        if (!Made)
            continue;
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtCreateFile(&Handle, GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Io, NULL, Tests[Index].Requested, 0,
                              Tests[Index].Disposition, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                              NULL, 0);
        ok(Status == Tests[Index].Status, "stream %lu: status 0x%lx\n", Index, Status);
        if (NT_SUCCESS(Status))
            NtClose(Handle);
        CheckItem("stream", Index, FALSE, Tests[Index].After);
    }
    RtlFreeUnicodeString(&Name);
}

START_TEST(OverwriteAttributes)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], FileSystem[16], Base[MAX_PATH];
    DWORD Length;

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
    if (!GetTempFileNameW(Temp, L"ovw", 0, Base) || !DeleteFileW(Base) || !CreateDirectoryW(Base, NULL))
    {
        ok(0, "The test folder was not made: %lu\n", GetLastError());
        return;
    }
    if (_snwprintf(Item, ARRAYSIZE(Item), L"%ls\\item.txt", Base) < 0)
    {
        ok(0, "The item path is too long\n");
        RemoveDirectoryW(Base);
        return;
    }
    Item[ARRAYSIZE(Item) - 1] = UNICODE_NULL;
    if (_snwprintf(ItemStream, ARRAYSIZE(ItemStream), L"%ls:s", Item) < 0)
    {
        ok(0, "The stream path is too long\n");
        RemoveDirectoryW(Base);
        return;
    }
    ItemStream[ARRAYSIZE(ItemStream) - 1] = UNICODE_NULL;
    TestNative();
    TestWin32();
    TestNamedStream();
    SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Item);
    ok(RemoveDirectoryW(Base), "%ls was not removed: %lu\n", Base, GetLastError());
}
