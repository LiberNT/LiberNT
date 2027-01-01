/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     HFILE access, sharing, seek and truncation semantics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(Hfile)
{
    CHAR Path[MAX_PATH], Buffer[8] = {0};
    static const INT Modes[] = { OF_READWRITE, 3, OF_CREATE | OF_READWRITE, 0xffff };
    HFILE File;
    HANDLE Other;
    ULONG Index;
    DWORD Error;

    if (!GetTempFileNameA(".", "hfl", 0, Path))
    {
        ok(FALSE, "Cannot create test path, error %lu\n", GetLastError());
        return;
    }

    File = _lcreat(Path, 0);
    ok(File != HFILE_ERROR, "_lcreat failed, error %lu\n", GetLastError());
    if (File == HFILE_ERROR)
        goto Cleanup;
    ok_eq_long(_hwrite(File, "abcdef", 6), 6);
    ok_eq_long(_llseek(File, -2, FILE_END), 4);
    ok_eq_long(_hwrite(File, NULL, 0), 0);
    ok_eq_long(_llseek(File, 0, FILE_END), 4);
    ok_eq_long(_lclose(File), 0);

    for (Index = 0; Index < ARRAYSIZE(Modes); ++Index)
    {
        File = _lopen(Path, Modes[Index]);
        ok(File != HFILE_ERROR, "Mode %#x failed, error %lu\n", Modes[Index], GetLastError());
        if (File == HFILE_ERROR)
            continue;
        RtlZeroMemory(Buffer, sizeof(Buffer));
        ok_eq_long(_hread(File, Buffer, sizeof(Buffer)), 4);
        ok(!memcmp(Buffer, "abcd", 4), "Mode %#x lost data\n", Modes[Index]);
        ok_eq_long(_llseek(File, 0, FILE_BEGIN), 0);
        ok_eq_long(_hwrite(File, "abcd", 4), 4);
        ok_eq_long(_lclose(File), 0);
    }

    File = _lopen(Path, OF_READ | OF_SHARE_DENY_WRITE);
    ok(File != HFILE_ERROR, "Cannot open for reading\n");
    if (File != HFILE_ERROR)
    {
        Other = CreateFileA(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        Error = GetLastError();
        ok_eq_pointer(Other, INVALID_HANDLE_VALUE);
        ok_eq_ulong(Error, ERROR_SHARING_VIOLATION);
        if (Other != INVALID_HANDLE_VALUE)
            CloseHandle(Other);
        ok_eq_long(_lclose(File), 0);
    }

    ok(DeleteFileA(Path), "Delete failed, error %lu\n", GetLastError());
    File = _lopen(Path, OF_CREATE | OF_READWRITE);
    Error = GetLastError();
    ok_eq_long(File, HFILE_ERROR);
    ok_eq_ulong(Error, ERROR_FILE_NOT_FOUND);
    if (File != HFILE_ERROR)
        _lclose(File);

Cleanup:
    DeleteFileA(Path);
}
