/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wcsncat_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_wstring_copy_append.h"

typedef errno_t (__cdecl *AppendFn)(wchar_t *, size_t, const wchar_t *, size_t);
static AppendFn Append;

static void CheckCountedAppend(const char *Name,
                               int NullDestination,
                               size_t Size,
                               int NullSource,
                               const wchar_t *Source,
                               size_t Count,
                               int NoTerminator,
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
    Destination[0] = L'a';
    Destination[1] = L'b';
    if (!NoTerminator)
        Destination[2] = 0;

    InvalidParameters = 0;
    errno = 7;
    Result = Append(NullDestination ? NULL : Destination,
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

START_TEST(wcsncat_s)
{
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    _invalid_parameter_handler Previous;

    Append = (AppendFn)GetProcAddress(Module, "wcsncat_s");
    ok(Append != NULL, "wcsncat_s export is missing\n");
    if (!Append)
        return;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CheckCountedAppend("counted", 0, 7, 0, L"cdef", 2, 0, 0, 7, 0, "00610062006300640000555555555555");
    CheckCountedAppend("count0-null", 1, 4, 1, L"cdef", 0, 0, EINVAL, EINVAL, 1, "00610062000055555555555555555555");
    CheckCountedAppend("nulldest", 1, 6, 0, L"cdef", 1, 0, EINVAL, EINVAL, 1, "00610062000055555555555555555555");
    CheckCountedAppend("nullsrc", 0, 6, 1, L"cdef", 2, 0, EINVAL, EINVAL, 1, "00000062000055555555555555555555");
    CheckCountedAppend("size0", 0, ZeroSize, 0, L"cdef", 1, 0, EINVAL, EINVAL, 1, "00610062000055555555555555555555");
    CheckCountedAppend("noterm", 0, 4, 0, L"cdef", 2, 1, EINVAL, EINVAL, 1, "00000062555555555555555555555555");
    CheckCountedAppend("tight", 0, 4, 0, L"cdef", 2, 0, ERANGE, ERANGE, 1, "00000062006300645555555555555555");
    CheckCountedAppend("truncate", 0, 5, 0, L"cdef", _TRUNCATE, 0, STRUNCATE, 7, 0, "00610062006300640000555555555555");
    CheckCountedAppend("longcount", 0, 8, 0, L"cd", 5, 0, 0, 7, 0, "00610062006300640000555555555555");
    _set_thread_local_invalid_parameter_handler(Previous);
}
