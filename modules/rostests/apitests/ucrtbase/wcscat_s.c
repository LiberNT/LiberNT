/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wcscat_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_wstring_copy_append.h"

typedef errno_t (__cdecl *AppendFn)(wchar_t *, size_t, const wchar_t *);
static AppendFn Append;

static void CheckAppend(const char *Name,
                        int NullDestination,
                        size_t Size,
                        int NullSource,
                        const wchar_t *Source,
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
                    NullSource ? NULL : Source);
    Error = errno;

    ok_int(Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno=%d expected=%d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedInvalidParameters,
       "%s invalid parameter count=%u expected=%u\n",
       Name, InvalidParameters, ExpectedInvalidParameters);
    CheckWords(Name, Destination, ExpectedHex);
}

START_TEST(wcscat_s)
{
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    _invalid_parameter_handler Previous;

    Append = (AppendFn)GetProcAddress(Module, "wcscat_s");
    ok(Append != NULL, "wcscat_s export is missing\n");
    if (!Append)
        return;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CheckAppend("basic", 0, 7, 0, L"cd", 0, 0, 7, 0, "00610062006300640000555555555555");
    CheckAppend("exact", 0, 5, 0, L"cd", 0, 0, 7, 0, "00610062006300640000555555555555");
    CheckAppend("tight", 0, 4, 0, L"cd", 0, ERANGE, ERANGE, 1, "00000062006300645555555555555555");
    CheckAppend("noterm", 0, 4, 0, L"cd", 1, EINVAL, EINVAL, 1, "00000062555555555555555555555555");
    CheckAppend("size0", 0, ZeroSize, 0, L"cd", 0, EINVAL, EINVAL, 1, "00610062000055555555555555555555");
    CheckAppend("nulldest", 1, 6, 0, L"cd", 0, EINVAL, EINVAL, 1, "00610062000055555555555555555555");
    CheckAppend("nullsrc", 0, 6, 1, L"cd", 0, EINVAL, EINVAL, 1, "00000062000055555555555555555555");
    CheckAppend("empty", 0, 6, 0, L"", 0, 0, 7, 0, "00610062000055555555555555555555");
    _set_thread_local_invalid_parameter_handler(Previous);
}
