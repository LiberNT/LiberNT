/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an overwriting open of a file removes its named data streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>
#include <ndk/rtlfuncs.h>

#include <ndk/obfuncs.h>

typedef struct _OVERWRITE_STREAMS_TEST
{
    BOOL Native;
    DWORD Disposition;
    ULONG StreamOpen;
    ULONG Result;
    ULONG Kept;
    ULONG ReadError;
    ULONG ReadBytes;
    ULONG NameError;
    BOOL Listed;
    ULONG CreateError;
} OVERWRITE_STREAMS_TEST;

#define OS_OPEN_CACHED 1
#define OS_OPEN_UNBUFFERED 2

#define OS_KEPT_S 1
#define OS_KEPT_T 2
#define OS_KEPT_WHILE_OPEN 4

#define OS_SECTOR 4096

static WCHAR Item[MAX_PATH];
static WCHAR ItemStream[MAX_PATH];
static WCHAR ItemOther[MAX_PATH];

static BOOL
WriteItem(PCWSTR Path, PCSTR Text)
{
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Made;

    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    Made = Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, Text, (DWORD)strlen(Text), &Written, NULL) &&
           Written == strlen(Text);
    if (Handle != INVALID_HANDLE_VALUE)
        Made = CloseHandle(Handle) && Made;
    return Made;
}

static BOOL
StreamListed(PCWSTR Stream)
{
    static ULONG Buffer[1024];
    PFILE_STREAM_INFORMATION Entry = (PFILE_STREAM_INFORMATION)Buffer;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Handle;
    SIZE_T Length = wcslen(Stream) * sizeof(WCHAR);

    Handle = CreateFileW(Item, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        ok(0, "%ls was not opened: %lu\n", Item, GetLastError());
        return FALSE;
    }
    Status = NtQueryInformationFile(Handle, &Io, Buffer, sizeof(Buffer), FileStreamInformation);
    CloseHandle(Handle);
    ok(Status == STATUS_SUCCESS, "The streams of %ls were not listed: 0x%lx\n", Item, Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    for (;;)
    {
        if (Entry->StreamNameLength == Length && !_wcsnicmp(Entry->StreamName, Stream, Length / sizeof(WCHAR)))
            return TRUE;
        if (!Entry->NextEntryOffset)
            return FALSE;
        Entry = (PFILE_STREAM_INFORMATION)((PUCHAR)Entry + Entry->NextEntryOffset);
    }
}

static VOID
TestStreams(VOID)
{
    static const OVERWRITE_STREAMS_TEST Tests[] =
    {
        { FALSE, CREATE_ALWAYS, 0, ERROR_SUCCESS, 0 },
        { TRUE, FILE_OVERWRITE, 0, STATUS_SUCCESS, 0 },
        { TRUE, FILE_OVERWRITE_IF, 0, STATUS_SUCCESS, 0 },
        { TRUE, FILE_SUPERSEDE, 0, STATUS_SUCCESS, 0 },
        { FALSE, CREATE_ALWAYS, OS_OPEN_CACHED, ERROR_SUCCESS, 0,
          ERROR_SUCCESS, 1, ERROR_ACCESS_DENIED, TRUE, ERROR_FILE_EXISTS },
        { TRUE, FILE_OVERWRITE, OS_OPEN_CACHED, STATUS_SUCCESS, 0,
          ERROR_SUCCESS, 1, ERROR_ACCESS_DENIED, TRUE, ERROR_FILE_EXISTS },
        { TRUE, FILE_OVERWRITE_IF, OS_OPEN_CACHED, STATUS_SUCCESS, 0,
          ERROR_SUCCESS, 1, ERROR_ACCESS_DENIED, TRUE, ERROR_FILE_EXISTS },
        { TRUE, FILE_SUPERSEDE, OS_OPEN_CACHED, STATUS_SUCCESS, 0,
          ERROR_SUCCESS, 1, ERROR_ACCESS_DENIED, TRUE, ERROR_FILE_EXISTS },
        { FALSE, CREATE_ALWAYS, OS_OPEN_UNBUFFERED, ERROR_SUCCESS, 0,
          ERROR_SUCCESS, 1, ERROR_ACCESS_DENIED, TRUE, ERROR_FILE_EXISTS },
        { TRUE, FILE_SUPERSEDE, OS_OPEN_UNBUFFERED, STATUS_SUCCESS, 0,
          ERROR_SUCCESS, 1, ERROR_ACCESS_DENIED, TRUE, ERROR_FILE_EXISTS },
    };
    UNICODE_STRING Name;
    PUCHAR Sector;
    ULONG Index;

    Sector = VirtualAlloc(NULL, OS_SECTOR, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Sector)
    {
        ok(0, "The read buffer was not allocated: %lu\n", GetLastError());
        return;
    }
    if (!RtlDosPathNameToNtPathName_U(Item, &Name, NULL, NULL))
    {
        ok(0, "%ls was not converted\n", Item);
        VirtualFree(Sector, 0, MEM_RELEASE);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        WIN32_FILE_ATTRIBUTE_DATA Data;
        HANDLE Handle, Stream = INVALID_HANDLE_VALUE;
        ULONG Result, Kept;
        BOOL Opened, Read;

        DeleteFileW(Item);
        if (!WriteItem(Item, "x") || !WriteItem(ItemStream, "s") || !WriteItem(ItemOther, "t"))
        {
            ok(0, "%lu: %ls was not made: %lu\n", Index, Item, GetLastError());
            break;
        }
        if (Tests[Index].StreamOpen)
        {
            Stream = CreateFileW(ItemStream, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 NULL, OPEN_EXISTING,
                                 Tests[Index].StreamOpen == OS_OPEN_UNBUFFERED ? FILE_FLAG_NO_BUFFERING : 0, NULL);
            ok(Stream != INVALID_HANDLE_VALUE, "%lu: %ls was not opened: %lu\n", Index, ItemStream, GetLastError());
        }
        if (Tests[Index].Native)
        {
            OBJECT_ATTRIBUTES Attributes;
            IO_STATUS_BLOCK Io;
            NTSTATUS Status;

            InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
            Status = NtCreateFile(&Handle, GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Tests[Index].Disposition,
                                  FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
            Opened = NT_SUCCESS(Status);
            Result = (ULONG)Status;
            if (Opened)
                NtClose(Handle);
        }
        else
        {
            Handle = CreateFileW(Item, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                 Tests[Index].Disposition, FILE_ATTRIBUTE_NORMAL, NULL);
            Opened = Handle != INVALID_HANDLE_VALUE;
            Result = Opened ? ERROR_SUCCESS : GetLastError();
            if (Opened)
                CloseHandle(Handle);
        }
        ok(Result == Tests[Index].Result, "%lu: result 0x%lx\n", Index, Result);
        Kept = 0;
        if (Stream != INVALID_HANDLE_VALUE)
        {
            DWORD Got = 0xdeadbeef;
            ULONG ReadError, NameError = ERROR_SUCCESS, CreateError;
            HANDLE New;
            BOOL Listed;

            SetLastError(0xdeadbeef);
            if (GetFileAttributesW(ItemStream) != INVALID_FILE_ATTRIBUTES)
                Kept |= OS_KEPT_WHILE_OPEN;
            else
                NameError = GetLastError();
            ok(NameError == Tests[Index].NameError, "%lu: name error %lu\n", Index, NameError);
            Listed = StreamListed(L":s:$DATA");
            ok(Listed == Tests[Index].Listed, "%lu: listed %d\n", Index, Listed);
            SetLastError(0xdeadbeef);
            ReadError = ReadFile(Stream, Sector, Tests[Index].StreamOpen == OS_OPEN_UNBUFFERED ? OS_SECTOR : 1, &Got,
                                 NULL) ? ERROR_SUCCESS : GetLastError();
            ok(ReadError == Tests[Index].ReadError, "%lu: read error %lu\n", Index, ReadError);
            ok(Got == Tests[Index].ReadBytes, "%lu: read %lu bytes\n", Index, Got);
            ok(Got != 1 || Sector[0] == 's', "%lu: read 0x%x\n", Index, Sector[0]);
            New = CreateFileW(ItemStream, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              CREATE_NEW, 0, NULL);
            CreateError = New == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
            ok(CreateError == Tests[Index].CreateError, "%lu: create error %lu\n", Index, CreateError);
            if (New != INVALID_HANDLE_VALUE)
                CloseHandle(New);
            CloseHandle(Stream);
        }
        if (GetFileAttributesW(ItemStream) != INVALID_FILE_ATTRIBUTES)
            Kept |= OS_KEPT_S;
        if (GetFileAttributesW(ItemOther) != INVALID_FILE_ATTRIBUTES)
            Kept |= OS_KEPT_T;
        ok(Kept == Tests[Index].Kept, "%lu: kept %lu\n", Index, Kept);
        Read = GetFileAttributesExW(Item, GetFileExInfoStandard, &Data);
        ok(Read, "%lu: attributes error %lu\n", Index, GetLastError());
        if (!Read)
            continue;
        ok(Data.nFileSizeLow == (Opened ? 0 : 1), "%lu: size %lu\n", Index, Data.nFileSizeLow);
    }
    RtlFreeUnicodeString(&Name);
    VirtualFree(Sector, 0, MEM_RELEASE);
}

START_TEST(OverwriteStreams)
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
    if (!GetTempFileNameW(Temp, L"ovs", 0, Base) || !DeleteFileW(Base) || !CreateDirectoryW(Base, NULL))
    {
        ok(0, "The test folder was not made: %lu\n", GetLastError());
        return;
    }
    if (_snwprintf(Item, ARRAYSIZE(Item), L"%ls\\item.txt", Base) < 0 ||
        _snwprintf(ItemStream, ARRAYSIZE(ItemStream), L"%ls\\item.txt:s", Base) < 0 ||
        _snwprintf(ItemOther, ARRAYSIZE(ItemOther), L"%ls\\item.txt:t", Base) < 0)
    {
        ok(0, "The item path is too long\n");
        RemoveDirectoryW(Base);
        return;
    }
    Item[ARRAYSIZE(Item) - 1] = UNICODE_NULL;
    ItemStream[ARRAYSIZE(ItemStream) - 1] = UNICODE_NULL;
    ItemOther[ARRAYSIZE(ItemOther) - 1] = UNICODE_NULL;
    TestStreams();
    DeleteFileW(Item);
    ok(RemoveDirectoryW(Base), "%ls was not removed: %lu\n", Base, GetLastError());
}
