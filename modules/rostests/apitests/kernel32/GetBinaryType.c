/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the binary type of the running executable and a system DLL.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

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
