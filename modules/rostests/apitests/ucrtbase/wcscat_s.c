/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wcscat_s capacity handling
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

START_TEST(wcscat_s)
{
    typedef errno_t (__cdecl *AppendFn)(wchar_t *, size_t, const wchar_t *);
    typedef _invalid_parameter_handler (__cdecl *SetHandlerFn)(_invalid_parameter_handler);
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    AppendFn Append = (AppendFn)GetProcAddress(Module, "wcscat_s");
    SetHandlerFn SetHandler = (SetHandlerFn)GetProcAddress(Module, "_set_thread_local_invalid_parameter_handler");
    wchar_t Exact[] = { L'A', 0, L'!', L'!', L'!' };
    wchar_t Empty[] = { 0, L'!', L'!', L'!' };
    wchar_t Small[] = { L'A', 0, L'!', L'!' };
    const wchar_t Suffix[] = { 0x03b2, 0x03b3, 0 };
    _invalid_parameter_handler Previous;
    errno_t Result;
    int Error;

    ok(Append != NULL, "wcscat_s export is missing\n");
    ok(SetHandler != NULL, "thread-local invalid parameter handler export is missing\n");
    if (!Append || !SetHandler)
        return;

    ok_int(Append(Exact, ARRAYSIZE(Exact) - 1, Suffix), 0);
    ok_int(Exact[0], L'A');
    ok_int(Exact[1], Suffix[0]);
    ok_int(Exact[2], Suffix[1]);
    ok_int(Exact[3], 0);
    ok_int(Exact[4], L'!');
    ok_int(Append(Exact, ARRAYSIZE(Exact) - 1, L""), 0);
    ok_int(Exact[3], 0);

    ok_int(Append(Empty, ARRAYSIZE(Empty) - 1, Suffix), 0);
    ok_int(Empty[0], Suffix[0]);
    ok_int(Empty[1], Suffix[1]);
    ok_int(Empty[2], 0);
    ok_int(Empty[3], L'!');

    Previous = SetHandler(CountInvalidParameter);
    errno = 0;
    Result = Append(Small, ARRAYSIZE(Small) - 1, Suffix);
    Error = errno;
    SetHandler(Previous);

    ok_int(Result, ERANGE);
    ok_int(Error, ERANGE);
    ok_int(InvalidParameters, 1);
    ok_int(Small[0], 0);
    ok_int(Small[3], L'!');
}
