/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Rename files on an exFAT volume, and delete them when they are closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winbase.h>
#include <ndk/iofuncs.h>

#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static WCHAR Folder[] = L"A:\\exfat_rename", Source[] = L"A:\\exfat_rename\\old";

static ULONG
CountFiles(PULONG NameLength)
{
    WCHAR Pattern[] = L"A:\\exfat_rename\\*";
    WIN32_FIND_DATAW Data;
    ULONG Count = 0;
    HANDLE Find;

    *NameLength = 0;
    Pattern[0] = Folder[0];
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        if (Data.cFileName[0] == L'.')
            continue;
        Count++;
        *NameLength = (ULONG)wcslen(Data.cFileName);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Count;
}

static void
Rename(DWORD Flags, ULONG Room, ULONG NameBytes, NTSTATUS Expected)
{
    PFILE_RENAME_INFORMATION Information;
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    IO_STATUS_BLOCK IoStatus;
    ULONG i, Count, Length;
    NTSTATUS Status;
    HANDLE File;

    File = CreateFileW(Source, GENERIC_WRITE | DELETE, SHARE_ALL, NULL, CREATE_ALWAYS, Flags, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Information = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Information) + Room + NameBytes);
    Information->FileNameLength = NameBytes;
    for (i = 0; i < (Room + NameBytes) / sizeof(WCHAR); i++)
        Information->FileName[i] = L'q';
    Status = NtSetInformationFile(File, &IoStatus, Information, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Room, FileRenameInformation);
    ok(Status == Expected, "flags %lx, room %lu, name %lu: status %08lx instead of %08lx\n", Flags, Room, NameBytes, Status, Expected);
    HeapFree(GetProcessHeap(), 0, Information);

    Count = CountFiles(&Length);
    ok(Count == 1, "flags %lx, room %lu, name %lu: %lu files\n", Flags, Room, NameBytes, Count);
    ok(Length == (NT_SUCCESS(Expected) ? NameBytes / sizeof(WCHAR) : 3), "flags %lx, room %lu, name %lu: the name has %lu characters\n", Flags, Room, NameBytes, Length);

    if (!Flags)
        NtSetInformationFile(File, &IoStatus, &Disposition, sizeof(Disposition), FileDispositionInformation);
    CloseHandle(File);
    Count = CountFiles(&Length);
    ok(Count == 0, "flags %lx, room %lu, name %lu: %lu files after the close\n", Flags, Room, NameBytes, Count);
}

static void
TestDeleteOnClose(void)
{
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK IoStatus;
    HANDLE File, Second, Third;
    ULONG Length;
    NTSTATUS Status;

    File = CreateFileW(Source, GENERIC_WRITE | DELETE, SHARE_ALL, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());

    Standard.DeletePending = 0x55;
    Status = NtQueryInformationFile(File, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
    ok(Status == STATUS_SUCCESS, "Status %08lx\n", Status);
    ok(Standard.DeletePending == FALSE, "DeletePending is %u before the close\n", Standard.DeletePending);

    Second = CreateFileW(Source, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
    ok(Second != INVALID_HANDLE_VALUE, "The file cannot be opened again: %lu\n", GetLastError());
    CloseHandle(File);

    if (Second != INVALID_HANDLE_VALUE)
    {
        Status = NtQueryInformationFile(Second, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
        ok(Status == STATUS_SUCCESS, "Status %08lx\n", Status);
        ok(Standard.DeletePending == TRUE, "DeletePending is %u after the close\n", Standard.DeletePending);

        Third = CreateFileW(Source, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
        ok(Third == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED, "Opened a deleted file: %p, %lu\n", Third, GetLastError());
        if (Third != INVALID_HANDLE_VALUE)
            CloseHandle(Third);
        CloseHandle(Second);
    }
    ok(CountFiles(&Length) == 0, "The file is still there\n");
}

START_TEST(ExFatRename)
{
    static const DWORD Flags[] = { 0, FILE_FLAG_DELETE_ON_CLOSE };
    WCHAR Drive[] = L"A:\\", System[32];
    DWORD Drives = GetLogicalDrives();
    ULONG i;

    for (; Drives; Drives >>= 1, Drive[0]++)
    {
        if ((Drives & 1) && GetVolumeInformationW(Drive, NULL, 0, NULL, NULL, NULL, System, _countof(System)) && !wcscmp(System, L"exFAT"))
            break;
    }
    if (!Drives)
    {
        skip("No exFAT volume\n");
        return;
    }
    Folder[0] = Source[0] = Drive[0];
    ok(CreateDirectoryW(Folder, NULL), "CreateDirectoryW failed: %lu\n", GetLastError());

    for (i = 0; i < _countof(Flags); i++)
    {
        Rename(Flags[i], 8, 8, STATUS_SUCCESS);
        Rename(Flags[i], 20, 8, STATUS_SUCCESS);
        Rename(Flags[i], 510, 510, STATUS_SUCCESS);
        Rename(Flags[i], 512, 512, STATUS_OBJECT_NAME_INVALID);
        Rename(Flags[i], 0x10008, 0x10008, STATUS_OBJECT_NAME_INVALID);
        Rename(Flags[i], 8, 10, STATUS_INVALID_PARAMETER);
        Rename(Flags[i], 8, 7, STATUS_INVALID_PARAMETER);
    }
    TestDeleteOnClose();
    ok(RemoveDirectoryW(Folder), "RemoveDirectoryW failed: %lu\n", GetLastError());
}
