/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wcscpy_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_wstring_copy_append.h"

typedef errno_t (__cdecl *CopyFn)(wchar_t *, size_t, const wchar_t *);
static CopyFn Copy;

static void CheckCopy(const char *Name,
                      int NullDestination,
                      size_t Size,
                      int NullSource,
                      const wchar_t *Source,
                      int ExpectedResult,
                      int ExpectedErrno,
                      unsigned ExpectedInvalidParameters,
                      const char *ExpectedHex)
{
    wchar_t Destination[12];
    size_t Index;
    int Result;
    int Error;

    for (Index = 0; Index < ARRAYSIZE(Destination); ++Index)
        Destination[Index] = 0x5555;
    InvalidParameters = 0;
    errno = 7;
    Result = Copy(NullDestination ? NULL : Destination,
                  Size,
                  NullSource ? NULL : Source);
    Error = errno;

    ok_int(Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno=%d expected=%d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedInvalidParameters,
       "%s invalid parameter count=%u expected=%u\n",
       Name, InvalidParameters, ExpectedInvalidParameters);
    CheckWords(Name, Destination, ExpectedHex);
}

START_TEST(wcscpy_s)
{
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    _invalid_parameter_handler Previous;

    Copy = (CopyFn)GetProcAddress(Module, "wcscpy_s");
    ok(Copy != NULL, "wcscpy_s export is missing\n");
    if (!Copy)
        return;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CheckCopy("basic", 0, 6, 0, L"abc", 0, 7, 0, "00610062006300005555555555555555");
    CheckCopy("exact", 0, 4, 0, L"abc", 0, 7, 0, "00610062006300005555555555555555");
    CheckCopy("tight", 0, 3, 0, L"abc", ERANGE, ERANGE, 1, "00000062006355555555555555555555");
    CheckCopy("size0", 0, ZeroSize, 0, L"abc", EINVAL, EINVAL, 1, "55555555555555555555555555555555");
    CheckCopy("nulldest", 1, 4, 0, L"abc", EINVAL, EINVAL, 1, "55555555555555555555555555555555");
    CheckCopy("nullsrc", 0, 4, 1, L"abc", EINVAL, EINVAL, 1, "00005555555555555555555555555555");
    CheckCopy("empty", 0, 4, 0, L"", 0, 7, 0, "00005555555555555555555555555555");
    CheckCopy("bothnull", 1, 4, 1, L"abc", EINVAL, EINVAL, 1, "55555555555555555555555555555555");
    _set_thread_local_invalid_parameter_handler(Previous);
}
