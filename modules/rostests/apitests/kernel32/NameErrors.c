/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the errors of names that name nothing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

#define ok_fails(Call, Failure, Error) \
    do \
    { \
        SetLastError(KEPT); \
        ok((Call) == (Failure), #Call " worked\n"); \
        ok(GetLastError() == (Error), #Call ": error %lu\n", GetLastError()); \
    } while (0)

static void
TestMailslots(void)
{
    HANDLE Slot;

    ok_fails(CreateMailslotW(NULL, 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_PATH_NOT_FOUND);
    ok_fails(CreateMailslotW(L"", 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_PATH_NOT_FOUND);
    ok_fails(CreateMailslotA(NULL, 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_PATH_NOT_FOUND);
    ok_fails(CreateMailslotW(L"k32names", 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_INVALID_NAME);
    ok_fails(CreateMailslotW(L"\\\\.\\pipe\\k32names", 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_INVALID_NAME);
    ok_fails(CreateMailslotW(L"NUL", 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_INVALID_NAME);
    ok_fails(CreateMailslotW(L"\\\\.\\k32none", 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND);

    SetLastError(KEPT);
    Slot = CreateMailslotW(L"\\\\?\\MAILSLOT\\k32names", 0, 0, NULL);
    ok(Slot != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok_long(GetLastError(), KEPT);
    CloseHandle(Slot);
}

static void
TestPipes(void)
{
    DWORD Read;

    ok_fails(WaitNamedPipeA(NULL, 1), FALSE, ERROR_BAD_PATHNAME);
    ok_fails(WaitNamedPipeA("", 1), FALSE, ERROR_BAD_PATHNAME);
    ok_fails(WaitNamedPipeW(L"", 1), FALSE, ERROR_BAD_PATHNAME);
    ok_fails(CallNamedPipeA(NULL, NULL, 0, NULL, 0, &Read, 1), FALSE, ERROR_PATH_NOT_FOUND);
    ok_fails(CallNamedPipeA("", NULL, 0, NULL, 0, &Read, 1), FALSE, ERROR_PATH_NOT_FOUND);
    ok_fails(CallNamedPipeW(NULL, NULL, 0, NULL, 0, &Read, 1), FALSE, ERROR_PATH_NOT_FOUND);
}

/* The full path has MAX_PATH characters at most, with the NUL */
static void
TestLongFiles(void)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH + 60];
    WIN32_FILE_ATTRIBUTE_DATA Data;
    ULONG Length;

    GetTempPathW(MAX_PATH, Folder);
    for (Length = MAX_PATH; Length < MAX_PATH + 50; Length += 49)
    {
        ULONG i, Start;

        wcscpy(Path, Folder);
        Start = (ULONG)wcslen(Path);
        for (i = Start; i < Length; i++)
            Path[i] = (i - Start) % 50 == 49 ? L'\\' : L'n';
        Path[Length - 1] = L'n';
        Path[Length] = UNICODE_NULL;
        ok_fails(GetFileAttributesW(Path), INVALID_FILE_ATTRIBUTES, ERROR_PATH_NOT_FOUND);
        ok_fails(GetFileAttributesExW(Path, GetFileExInfoStandard, &Data), FALSE, ERROR_PATH_NOT_FOUND);
        ok_fails(SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL), FALSE, ERROR_PATH_NOT_FOUND);
        ok_fails(DeleteFileW(Path), FALSE, ERROR_PATH_NOT_FOUND);
    }

    /* One component of 300 characters */
    for (Length = 0; Length < 300; Length++)
        Path[Length] = L'n';
    Path[Length] = UNICODE_NULL;
    ok_fails(GetFileAttributesW(Path), INVALID_FILE_ATTRIBUTES, ERROR_PATH_NOT_FOUND);
    ok_fails(GetFileAttributesExW(Path, GetFileExInfoStandard, &Data), FALSE, ERROR_PATH_NOT_FOUND);
    ok_fails(CreateMailslotW(Path, 0, 0, NULL), INVALID_HANDLE_VALUE, ERROR_PATH_NOT_FOUND);
}

START_TEST(NameErrors)
{
    TestMailslots();
    TestPipes();
    TestLongFiles();
}
