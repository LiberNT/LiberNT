/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for operating-system environment snapshot copying
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef wchar_t *(__cdecl *GET_WIDE_ENVIRONMENT_FN)(void);
typedef void (__cdecl *FREE_FN)(void *);

static size_t EnvironmentBlockLength(const wchar_t *Block)
{
    const wchar_t *Cursor = Block;

    while (*Cursor != L'\0')
    {
        while (*Cursor != L'\0')
            ++Cursor;
        ++Cursor;
    }

    return (size_t)(Cursor - Block) + 1;
}

START_TEST(runtime_os_environment)
{
    GET_WIDE_ENVIRONMENT_FN GetWideEnvironment;
    FREE_FN FreeFn;
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    wchar_t *Copy;
    wchar_t *CopyAgain;
    wchar_t *WindowsBlock;
    size_t CopyLength;
    size_t CopyAgainLength;
    size_t WindowsLength;
    int Error;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    GetWideEnvironment = (GET_WIDE_ENVIRONMENT_FN)GetProcAddress(Ucrtbase, "__dcrt_get_wide_environment_from_os");
    FreeFn = (FREE_FN)GetProcAddress(Ucrtbase, "free");
    ok(GetWideEnvironment != NULL, "__dcrt_get_wide_environment_from_os is not exported\n");
    ok(FreeFn != NULL, "free is not exported\n");
    if (GetWideEnvironment == NULL || FreeFn == NULL)
        return;

    errno = 7;
    Copy = GetWideEnvironment();
    Error = errno;
    ok(Copy != NULL, "wide environment copy is null\n");
    ok_eq_int(Error, 7);
    if (Copy == NULL)
        return;

    WindowsBlock = GetEnvironmentStringsW();
    ok(WindowsBlock != NULL, "GetEnvironmentStringsW failed with error %lu\n", GetLastError());
    if (WindowsBlock == NULL)
    {
        FreeFn(Copy);
        return;
    }

    CopyLength = EnvironmentBlockLength(Copy);
    WindowsLength = EnvironmentBlockLength(WindowsBlock);
    ok(CopyLength == WindowsLength,
       "wide environment copy length %u expected %u\n",
       (unsigned)CopyLength, (unsigned)WindowsLength);
    ok(CopyLength > 1, "wide environment copy is empty\n");
    ok(Copy[CopyLength - 1] == L'\0', "wide environment copy lacks final terminator\n");
    ok(CopyLength < 2 || Copy[CopyLength - 2] == L'\0',
       "wide environment copy lacks double terminator\n");
    if (CopyLength == WindowsLength)
        ok(memcmp(Copy, WindowsBlock, WindowsLength * sizeof(wchar_t)) == 0,
           "wide environment copy differs from the operating-system block\n");

    errno = 7;
    CopyAgain = GetWideEnvironment();
    Error = errno;
    ok(CopyAgain != NULL, "second wide environment copy is null\n");
    ok_eq_int(Error, 7);
    if (CopyAgain != NULL)
    {
        CopyAgainLength = EnvironmentBlockLength(CopyAgain);
        ok(CopyAgain != Copy, "second wide environment copy reuses the first allocation\n");
        ok(CopyAgainLength == CopyLength,
           "second wide environment copy length %u expected %u\n",
           (unsigned)CopyAgainLength, (unsigned)CopyLength);
        if (CopyAgainLength == CopyLength)
            ok(memcmp(CopyAgain, Copy, CopyLength * sizeof(wchar_t)) == 0,
               "second wide environment copy differs from the first\n");
        if (CopyAgain != Copy)
            FreeFn(CopyAgain);
    }

    FreeEnvironmentStringsW(WindowsBlock);
    FreeFn(Copy);
}
