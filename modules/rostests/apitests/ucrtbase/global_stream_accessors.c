/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT standard stream accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

START_TEST(global_stream_accessors)
{
    FILE *In = __acrt_iob_func(0);
    FILE *Out = __acrt_iob_func(1);
    FILE *Err = __acrt_iob_func(2);
    _invalid_parameter_handler OldHandler;
    char **Base = (char **)(uintptr_t)1;
    char **Ptr = (char **)(uintptr_t)1;
    int *Count = (int *)(uintptr_t)1;
    errno_t Result;
    int Error;

    ok(In != NULL && Out != NULL && Err != NULL, "standard stream accessor returned null\n");
    ok(In == stdin, "iob zero is not stdin\n");
    ok(Out == stdout, "iob one is not stdout\n");
    ok(Err == stderr, "iob two is not stderr\n");
    ok(In != Out && In != Err && Out != Err, "standard stream pointers are not distinct\n");
    errno = 7;
    ok(__acrt_iob_func(0) == In, "stdin accessor is unstable\n");
    ok(__acrt_iob_func(1) == Out, "stdout accessor is unstable\n");
    ok(__acrt_iob_func(2) == Err, "stderr accessor is unstable\n");
    Error = errno;
    ok(Error == 7, "stream accessor errno %d\n", Error);

    if (Out)
    {
        errno = 7;
        Result = _get_stream_buffer_pointers(Out, NULL, NULL, NULL);
        Error = errno;
        ok(Result == 0, "null-output stream buffer query result %d\n", Result);
        ok(Error == 7, "null-output stream buffer query errno %d\n", Error);

        errno = 7;
        Result = _get_stream_buffer_pointers(Out, &Base, &Ptr, &Count);
        Error = errno;
        ok(Result == 0, "stream buffer query result %d\n", Result);
        ok(Error == 7, "stream buffer query errno %d\n", Error);
        if (Result == 0)
        {
            ok(Base != NULL && Base != (char **)(uintptr_t)1, "stream base pointer not returned\n");
            ok(Ptr != NULL && Ptr != (char **)(uintptr_t)1, "stream position pointer not returned\n");
            ok(Count != NULL && Count != (int *)(uintptr_t)1, "stream count pointer not returned\n");
        }
    }

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    Base = (char **)(uintptr_t)1;
    Ptr = (char **)(uintptr_t)1;
    Count = (int *)(uintptr_t)1;
    errno = 7;
    Result = _get_stream_buffer_pointers(NULL, &Base, &Ptr, &Count);
    Error = errno;
    ok(Result == EINVAL, "null stream query result %d\n", Result);
    ok(Error == EINVAL, "null stream query errno %d\n", Error);
    ok(InvalidParameters == 1, "null stream handlers %u expected 1\n", InvalidParameters);
    ok(Base == (char **)(uintptr_t)1, "null stream changed base output\n");
    ok(Ptr == (char **)(uintptr_t)1, "null stream changed pointer output\n");
    ok(Count == (int *)(uintptr_t)1, "null stream changed count output\n");
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
