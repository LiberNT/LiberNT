/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Rename and link a file with names that do not fit their buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winbase.h>
#include <ndk/iofuncs.h>

static WCHAR Folder[MAX_PATH], Source[MAX_PATH];

static ULONG
TargetLength(void)
{
    WIN32_FIND_DATAW Data;
    WCHAR Pattern[MAX_PATH];
    ULONG Length = 0;
    HANDLE Find;

    wcscpy(Pattern, Folder);
    wcscat(Pattern, L"\\q*");
    Find = FindFirstFileW(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        Length = (ULONG)wcslen(Data.cFileName);
        FindClose(Find);
    }
    return Length;
}

static void
Set(FILE_INFORMATION_CLASS Class, BOOL WithFolder, ULONG Room, ULONG NameLength, NTSTATUS Expected)
{
    PFILE_RENAME_INFORMATION Information;
    HANDLE File, Root = NULL;
    IO_STATUS_BLOCK IoStatus;
    ULONG i, Length;
    NTSTATUS Status;

    File = CreateFileW(Source, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    if (WithFolder)
        Root = CreateFileW(Folder, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

    Information = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Information) + Room + NameLength);
    Information->RootDirectory = Root;
    Information->FileNameLength = NameLength;
    for (i = 0; i < (Room + NameLength) / sizeof(WCHAR); i++)
        Information->FileName[i] = L'q';

    Status = NtSetInformationFile(File, &IoStatus, Information, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Room, Class);
    ok(Status == Expected, "class %d, folder %d, room %lu, name %lu: status %08lx instead of %08lx\n", Class, WithFolder, Room, NameLength, Status, Expected);

    Length = TargetLength();
    ok(Length == (NT_SUCCESS(Expected) ? NameLength / sizeof(WCHAR) : 0), "class %d, folder %d, room %lu, name %lu: the new name has %lu characters\n", Class, WithFolder, Room, NameLength, Length);

    HeapFree(GetProcessHeap(), 0, Information);
    if (Root)
        CloseHandle(Root);
    CloseHandle(File);
}

START_TEST(NtSetInformationFile_Rename)
{
    static const FILE_INFORMATION_CLASS Classes[] =
    {
        FileRenameInformation, FileLinkInformation, FileRenameInformationEx, FileLinkInformationEx
    };
    ULONG WithFolder, i;

    GetTempPathW(_countof(Folder), Folder);
    wcscat(Folder, L"rename");
    wcscpy(Source, Folder);
    wcscat(Source, L"\\old");
    CreateDirectoryW(Folder, NULL);

    for (WithFolder = 0; WithFolder <= 1; WithFolder++)
    {
        Set(FileRenameInformation, WithFolder, 8, 8, STATUS_SUCCESS);
        Set(FileRenameInformation, WithFolder, 20, 8, STATUS_SUCCESS);
        Set(FileRenameInformation, WithFolder, 510, 510, STATUS_SUCCESS);

        for (i = 0; i < _countof(Classes); i++)
        {
            Set(Classes[i], WithFolder, 8, 10, STATUS_INVALID_PARAMETER);
            Set(Classes[i], WithFolder, 8, 12, STATUS_INVALID_PARAMETER);
            Set(Classes[i], WithFolder, 8, 7, STATUS_INVALID_PARAMETER);
            Set(Classes[i], WithFolder, 8, 1, STATUS_INVALID_PARAMETER);
            Set(Classes[i], WithFolder, 8, 0, STATUS_INVALID_PARAMETER);
        }
    }
    RemoveDirectoryW(Folder);
}
