/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate absolute path resolution
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "path_testlib.h"

START_TEST(fullpath)
{
    static const struct { int NullPath; const char *Path; size_t Count; int NullBuffer; int Kind; int Errno; unsigned Handler; const char *Expected; } Cases[] =
    {
        { 1, NULL, MAX_PATH, 0, 1, 7, 0, "<CWD>" },
        { 0, "", MAX_PATH, 0, 1, 7, 0, "<CWD>" },
        { 0, "file.txt", MAX_PATH, 0, 1, 7, 0, "<CWD>\\file.txt" },
        { 0, ".\\file.txt", MAX_PATH, 0, 1, 7, 0, "<CWD>\\file.txt" },
        { 0, "sub\\..\\file.txt", MAX_PATH, 0, 1, 7, 0, "<CWD>\\file.txt" },
        { 0, "\\file.txt", MAX_PATH, 0, 1, 7, 0, "<CDRIVE>\\file.txt" },
        { 0, "/file.txt", MAX_PATH, 0, 1, 7, 0, "<CDRIVE>\\file.txt" },
        { 0, "C:\\foo", MAX_PATH, 0, 1, 7, 0, "<CDRIVE>\\foo" },
        { 0, "C:foo", MAX_PATH, 0, 1, 7, 0, "<CWD>\\foo" },
        { 0, "..", MAX_PATH, 0, 1, 7, 0, "<CWPARENT>" },
        { 0, ".", MAX_PATH, 0, 1, 7, 0, "<CWD>" },
        { 0, "C:\\foo", 0, 0, 0, ERANGE, 0, NULL },
        { 0, "C:\\foo", 1, 0, 0, ERANGE, 0, NULL },
        { 0, "C:\\foo", 6, 0, 0, ERANGE, 0, NULL },
        { 0, "C:\\foo", 7, 0, 1, 7, 0, "<CDRIVE>\\foo" },
        { 0, "C:\\foo", 8, 0, 1, 7, 0, "<CDRIVE>\\foo" },
        { 0, "file.txt", MAX_PATH, 1, 2, 7, 0, "<CWD>\\file.txt" },
    };
    char Original[MAX_PATH];
    unsigned int Index;

    if (!StartPathDirectoryA(Original, ARRAYSIZE(Original)))
    {
        ok(0, "failed to create a test directory\n");
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        char Buffer[1024], Normalized[2048], *Result;
        int Kind;
        memset(Buffer, 'X', sizeof(Buffer));
        ResetPathState();
        Result = _fullpath(Cases[Index].NullBuffer ? NULL : Buffer, Cases[Index].NullPath ? NULL : Cases[Index].Path, Cases[Index].Count);
        Kind = !Result ? 0 : (Result == Buffer ? 1 : 2);
        ok_int(Kind, Cases[Index].Kind);
        ok_int(errno, Cases[Index].Errno);
        ok_int(PathHandlerCalls, Cases[Index].Handler);
        if (Result)
        {
            NormalizePathA(Result, Normalized, ARRAYSIZE(Normalized));
            ok_str(Normalized, Cases[Index].Expected);
        }
        else
            ok_ptr(Result, NULL);
        if (Result && Result != Buffer)
            free(Result);
    }
    EndPathDirectoryA(Original);
}

START_TEST(wfullpath)
{
    static const struct { int NullPath; const wchar_t *Path; size_t Count; int NullBuffer; int Kind; int Errno; unsigned Handler; const wchar_t *Expected; } Cases[] =
    {
        { 1, NULL, MAX_PATH, 0, 1, 7, 0, L"<CWD>" },
        { 0, L"", MAX_PATH, 0, 1, 7, 0, L"<CWD>" },
        { 0, L"file.txt", MAX_PATH, 0, 1, 7, 0, L"<CWD>\\file.txt" },
        { 0, L".\\file.txt", MAX_PATH, 0, 1, 7, 0, L"<CWD>\\file.txt" },
        { 0, L"sub\\..\\file.txt", MAX_PATH, 0, 1, 7, 0, L"<CWD>\\file.txt" },
        { 0, L"\\file.txt", MAX_PATH, 0, 1, 7, 0, L"<CDRIVE>\\file.txt" },
        { 0, L"/file.txt", MAX_PATH, 0, 1, 7, 0, L"<CDRIVE>\\file.txt" },
        { 0, L"C:\\foo", MAX_PATH, 0, 1, 7, 0, L"<CDRIVE>\\foo" },
        { 0, L"C:foo", MAX_PATH, 0, 1, 7, 0, L"<CWD>\\foo" },
        { 0, L"..", MAX_PATH, 0, 1, 7, 0, L"<CWPARENT>" },
        { 0, L".", MAX_PATH, 0, 1, 7, 0, L"<CWD>" },
        { 0, L"C:\\foo", 0, 0, 0, ERANGE, 0, NULL },
        { 0, L"C:\\foo", 1, 0, 0, ERANGE, 0, NULL },
        { 0, L"C:\\foo", 6, 0, 0, ERANGE, 0, NULL },
        { 0, L"C:\\foo", 7, 0, 1, 7, 0, L"<CDRIVE>\\foo" },
        { 0, L"C:\\foo", 8, 0, 1, 7, 0, L"<CDRIVE>\\foo" },
        { 0, L"file.txt", MAX_PATH, 1, 2, 7, 0, L"<CWD>\\file.txt" },
    };
    char Original[MAX_PATH];
    unsigned int Index;

    if (!StartPathDirectoryA(Original, ARRAYSIZE(Original)))
    {
        ok(0, "failed to create a test directory\n");
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        wchar_t Buffer[1024], Normalized[2048], *Result;
        int Kind;
        memset(Buffer, 'X', sizeof(Buffer));
        ResetPathState();
        Result = _wfullpath(Cases[Index].NullBuffer ? NULL : Buffer, Cases[Index].NullPath ? NULL : Cases[Index].Path, Cases[Index].Count);
        Kind = !Result ? 0 : (Result == Buffer ? 1 : 2);
        ok_int(Kind, Cases[Index].Kind);
        ok_int(errno, Cases[Index].Errno);
        ok_int(PathHandlerCalls, Cases[Index].Handler);
        if (Result)
        {
            NormalizePathW(Result, Normalized, ARRAYSIZE(Normalized));
            ok_wstr(Normalized, Cases[Index].Expected);
        }
        else
            ok_ptr(Result, NULL);
        if (Result && Result != Buffer)
            free(Result);
    }
    EndPathDirectoryA(Original);
}
