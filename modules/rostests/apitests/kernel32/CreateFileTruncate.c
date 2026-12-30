/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what CreateFileW with TRUNCATE_EXISTING keeps of the file it empties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CT_H FILE_ATTRIBUTE_HIDDEN
#define CT_S FILE_ATTRIBUTE_SYSTEM
#define CT_R FILE_ATTRIBUTE_READONLY
#define CT_A FILE_ATTRIBUTE_ARCHIVE
#define CT_N FILE_ATTRIBUTE_NORMAL

typedef struct _TRUNCATE_TEST
{
    DWORD Existing;
    BOOL Stream;
    DWORD Access;
    DWORD Requested;
    DWORD Error;
    DWORD After;
    BOOL StreamKept;
    DWORD Size;
} TRUNCATE_TEST;

static WCHAR Item[MAX_PATH];
static WCHAR ItemStream[MAX_PATH];

static BOOL
MakeItem(DWORD Attributes, BOOL Stream)
{
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Made;

    SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Item);
    Handle = CreateFileW(Item, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    Made = Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, "xyz", 3, &Written, NULL) && Written == 3;
    if (Handle != INVALID_HANDLE_VALUE)
        Made = CloseHandle(Handle) && Made;
    if (Made && Stream)
    {
        Handle = CreateFileW(ItemStream, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        Made = Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, "s", 1, &Written, NULL) && Written == 1;
        if (Handle != INVALID_HANDLE_VALUE)
            Made = CloseHandle(Handle) && Made;
    }
    if (Made)
        Made = SetFileAttributesW(Item, Attributes);
    ok(Made, "%ls was not made with 0x%lx: %lu\n", Item, Attributes, GetLastError());
    return Made;
}

START_TEST(CreateFileTruncate)
{
    static const TRUNCATE_TEST Tests[] =
    {
        { CT_N, FALSE, GENERIC_WRITE, CT_N, ERROR_SUCCESS, CT_A, FALSE, 0 },
        { CT_N, TRUE, GENERIC_WRITE, CT_N, ERROR_SUCCESS, CT_A, TRUE, 0 },
        { CT_A, TRUE, GENERIC_WRITE, CT_H, ERROR_SUCCESS, CT_A, TRUE, 0 },
        { CT_H, FALSE, GENERIC_WRITE, CT_N, ERROR_SUCCESS, CT_H | CT_A, FALSE, 0 },
        { CT_S, FALSE, GENERIC_WRITE, CT_H, ERROR_SUCCESS, CT_S | CT_A, FALSE, 0 },
        { CT_H | CT_S, TRUE, GENERIC_WRITE, CT_N, ERROR_SUCCESS, CT_H | CT_S | CT_A, TRUE, 0 },
        { CT_R, FALSE, GENERIC_WRITE, CT_N, ERROR_ACCESS_DENIED, CT_R, FALSE, 3 },
        { CT_N, FALSE, GENERIC_READ, CT_N, ERROR_INVALID_PARAMETER, CT_N, FALSE, 3 },
        { CT_N, FALSE, FILE_WRITE_DATA, CT_N, ERROR_INVALID_PARAMETER, CT_N, FALSE, 3 },
        { CT_N, FALSE, GENERIC_READ | GENERIC_WRITE, CT_N, ERROR_SUCCESS, CT_A, FALSE, 0 },
        { CT_N, FALSE, GENERIC_WRITE, CT_N | FILE_FLAG_DELETE_ON_CLOSE, ERROR_SUCCESS, INVALID_FILE_ATTRIBUTES, FALSE,
          0 },
    };
    WCHAR Temp[MAX_PATH], Base[MAX_PATH];
    DWORD Length;
    ULONG Index;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"trn", 0, Base) || !DeleteFileW(Base) ||
        !CreateDirectoryW(Base, NULL))
    {
        ok(0, "The test folder was not made: %lu\n", GetLastError());
        return;
    }
    if (_snwprintf(Item, ARRAYSIZE(Item), L"%ls\\item.txt", Base) < 0 ||
        _snwprintf(ItemStream, ARRAYSIZE(ItemStream), L"%ls\\item.txt:s", Base) < 0)
    {
        ok(0, "The item path is too long\n");
        RemoveDirectoryW(Base);
        return;
    }
    Item[ARRAYSIZE(Item) - 1] = UNICODE_NULL;
    ItemStream[ARRAYSIZE(ItemStream) - 1] = UNICODE_NULL;
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        WIN32_FILE_ATTRIBUTE_DATA Data;
        HANDLE Handle;
        DWORD Error;

        if (!MakeItem(Tests[Index].Existing, Tests[Index].Stream))
            break;
        SetLastError(0xdeadbeef);
        Handle = CreateFileW(Item, Tests[Index].Access, 0, NULL, TRUNCATE_EXISTING, Tests[Index].Requested, NULL);
        Error = GetLastError();
        if (Handle == INVALID_HANDLE_VALUE)
        {
            ok(Error == Tests[Index].Error, "%lu: error %lu\n", Index, Error);
        }
        else
        {
            ok(Tests[Index].Error == ERROR_SUCCESS, "%lu: error %lu\n", Index, (ULONG)ERROR_SUCCESS);
            ok(Error == 0xdeadbeef || Error == ERROR_SUCCESS, "%lu: last error %lu after success\n", Index, Error);
            CloseHandle(Handle);
        }
        if (!GetFileAttributesExW(Item, GetFileExInfoStandard, &Data))
        {
            ok(Tests[Index].After == INVALID_FILE_ATTRIBUTES, "%lu: attributes 0x%lx\n", Index,
               INVALID_FILE_ATTRIBUTES);
            ok(Tests[Index].Size == 0, "%lu: size %lu\n", Index, 0UL);
            ok(Tests[Index].StreamKept == FALSE, "%lu: stream kept %d\n", Index, FALSE);
            continue;
        }
        ok(Data.dwFileAttributes == Tests[Index].After, "%lu: attributes 0x%lx\n", Index, Data.dwFileAttributes);
        ok(Data.nFileSizeLow == Tests[Index].Size, "%lu: size %lu\n", Index, Data.nFileSizeLow);
        ok((GetFileAttributesW(ItemStream) != INVALID_FILE_ATTRIBUTES) == Tests[Index].StreamKept,
           "%lu: stream kept %d\n", Index, GetFileAttributesW(ItemStream) != INVALID_FILE_ATTRIBUTES);
    }
    SetFileAttributesW(Item, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Item);
    ok(RemoveDirectoryW(Base), "%ls was not removed: %lu\n", Base, GetLastError());
}
