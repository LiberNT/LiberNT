/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wcsncpy_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_wstring_copy_append.h"

typedef errno_t (__cdecl *CopyFn)(wchar_t *, size_t, const wchar_t *, size_t);
static CopyFn Copy;

static void CheckCountedCopy(const char *Name,
                             int NullDestination,
                             size_t Size,
                             int NullSource,
                             const wchar_t *Source,
                             size_t Count,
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
                  NullSource ? NULL : Source,
                  Count);
    Error = errno;

    ok_int(Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno=%d expected=%d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedInvalidParameters,
       "%s invalid parameter count=%u expected=%u\n",
       Name, InvalidParameters, ExpectedInvalidParameters);
    CheckWords(Name, Destination, ExpectedHex);
}

START_TEST(wcsncpy_s)
{
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    _invalid_parameter_handler Previous;

    Copy = (CopyFn)GetProcAddress(Module, "wcsncpy_s");
    ok(Copy != NULL, "wcsncpy_s export is missing\n");
    if (!Copy)
        return;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CheckCountedCopy("counted", 0, 6, 0, L"abcdef", 3, 0, 7, 0, "00610062006300005555555555555555");
    CheckCountedCopy("count0-null", 1, 4, 1, L"abcdef", 0, EINVAL, EINVAL, 1, "55555555555555555555555555555555");
    CheckCountedCopy("nulldest", 1, 4, 0, L"abcdef", 1, EINVAL, EINVAL, 1, "55555555555555555555555555555555");
    CheckCountedCopy("nullsrc", 0, 4, 1, L"abcdef", 3, EINVAL, EINVAL, 1, "00005555555555555555555555555555");
    CheckCountedCopy("size0", 0, ZeroSize, 0, L"abcdef", 1, EINVAL, EINVAL, 1, "55555555555555555555555555555555");
    CheckCountedCopy("tight", 0, 3, 0, L"abcdef", 4, ERANGE, ERANGE, 1, "00000062006355555555555555555555");
    CheckCountedCopy("truncate", 0, 4, 0, L"abcdef", _TRUNCATE, STRUNCATE, 7, 0, "00610062006300005555555555555555");
    CheckCountedCopy("longcount", 0, 6, 0, L"abc", 5, 0, 7, 0, "00610062006300005555555555555555");
    CheckCountedCopy("exact", 0, 4, 0, L"abc", _TRUNCATE, 0, 7, 0, "00610062006300005555555555555555");
    _set_thread_local_invalid_parameter_handler(Previous);
}
