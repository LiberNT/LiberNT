/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wcscpy_s destination capacity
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

START_TEST(wcscpy_s)
{
    typedef errno_t (__cdecl *CopyFn)(wchar_t *, size_t, const wchar_t *);
    typedef _invalid_parameter_handler (__cdecl *SetHandlerFn)(_invalid_parameter_handler);
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    CopyFn Copy = (CopyFn)GetProcAddress(Module, "wcscpy_s");
    SetHandlerFn SetHandler = (SetHandlerFn)GetProcAddress(Module, "_set_thread_local_invalid_parameter_handler");
    const wchar_t Source[] = { 0x03b1, 0x03b2, 0 };
    wchar_t Exact[] = { L'!', L'!', L'!', L'!' };
    wchar_t Empty[] = { L'A', L'!' };
    wchar_t Small[] = { L'A', L'A', L'!' };
    _invalid_parameter_handler Previous;
    errno_t Result;
    int Error;

    ok(Copy != NULL, "wcscpy_s export is missing\n");
    ok(SetHandler != NULL, "thread-local invalid parameter handler export is missing\n");
    if (!Copy || !SetHandler)
        return;

    ok_int(Copy(Exact, ARRAYSIZE(Exact) - 1, Source), 0);
    ok_int(Exact[0], Source[0]);
    ok_int(Exact[1], Source[1]);
    ok_int(Exact[2], 0);
    ok_int(Exact[3], L'!');

    ok_int(Copy(Empty, ARRAYSIZE(Empty) - 1, L""), 0);
    ok_int(Empty[0], 0);
    ok_int(Empty[1], L'!');

    Previous = SetHandler(CountInvalidParameter);
    errno = 0;
    Result = Copy(Small, ARRAYSIZE(Small) - 1, Source);
    Error = errno;
    SetHandler(Previous);

    ok_int(Result, ERANGE);
    ok_int(Error, ERANGE);
    ok_int(InvalidParameters, 1);
    ok_int(Small[0], 0);
    ok_int(Small[2], L'!');
}
