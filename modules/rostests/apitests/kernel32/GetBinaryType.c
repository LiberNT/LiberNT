/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the binary type of the running executable, a system DLL and truncated headers.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void TestTruncatedCopy(PCWSTR Source, PCSTR What, DWORD Length)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    BYTE *Data;
    DWORD Read, Written, Type = 0xdeadbeef;
    BOOL Result;

    Data = HeapAlloc(GetProcessHeap(), 0, Length);
    ok(Data != NULL, "%s: no memory\n", What);
    if (!Data)
        return;
    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: cannot open the executable, %lu\n", What, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        HeapFree(GetProcessHeap(), 0, Data);
        return;
    }
    Result = ReadFile(File, Data, Length, &Read, NULL) && Read == Length;
    CloseHandle(File);
    ok(Result, "%s: cannot read %lu bytes of the executable\n", What, Length);
    if (!Result || !GetTempPathW(ARRAYSIZE(Folder), Folder) || !GetTempFileNameW(Folder, L"gbt", 0, Path))
    {
        HeapFree(GetProcessHeap(), 0, Data);
        return;
    }

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: cannot create the copy, %lu\n", What, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Result = WriteFile(File, Data, Length, &Written, NULL) && Written == Length;
        CloseHandle(File);
        ok(Result, "%s: cannot write the copy\n", What);

        Result = GetBinaryTypeW(Path, &Type);
        ok(Result, "%s: GetBinaryTypeW failed with %lu\n", What, GetLastError());
        ok(Type == SCS_DOS_BINARY, "%s: type %lu, expected SCS_DOS_BINARY\n", What, Type);
    }
    DeleteFileW(Path);
    HeapFree(GetProcessHeap(), 0, Data);
}

static void TestTruncatedHeaders(PCWSTR Source)
{
    IMAGE_DOS_HEADER *Dos = (IMAGE_DOS_HEADER *)GetModuleHandleW(NULL);
    DWORD FileHeaderEnd = Dos->e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);

    TestTruncatedCopy(Source, "no optional header", FileHeaderEnd);
    TestTruncatedCopy(Source, "optional header magic only", FileHeaderEnd + sizeof(WORD));
}

START_TEST(GetBinaryType)
{
    WCHAR Path[MAX_PATH];
    DWORD Type = 0xdeadbeef, Length, Error;
    DWORD Expected = sizeof(void *) == 8 ? SCS_64BIT_BINARY : SCS_32BIT_BINARY;
    BOOL Result;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path), "GetModuleFileNameW returned %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(Path))
        return;

    Result = GetBinaryTypeW(Path, &Type);
    ok(Result, "GetBinaryTypeW failed for the test executable with %lu\n", GetLastError());
    ok(Type == Expected, "Executable type %lu, expected %lu\n", Type, Expected);

    TestTruncatedHeaders(Path);

    Length = GetModuleFileNameW(GetModuleHandleW(L"kernel32.dll"), Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path), "GetModuleFileNameW returned %lu for kernel32\n", Length);
    if (!Length || Length >= ARRAYSIZE(Path))
        return;

    Type = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = GetBinaryTypeW(Path, &Type);
    Error = GetLastError();
    ok(!Result, "GetBinaryTypeW accepted a DLL as type %lu\n", Type);
    ok(Error == ERROR_BAD_EXE_FORMAT, "DLL error %lu, expected ERROR_BAD_EXE_FORMAT\n", Error);
    ok(Type == 0xdeadbeef, "Failure changed the binary type to %lu\n", Type);
}
