/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover bounded narrow string replacement with _strnset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_string_set.h"

static void RunCase(const char *Name,
                    int NullDestination,
                    const char *Initial,
                    size_t Size,
                    int Value,
                    size_t Count,
                    int Terminate,
                    errno_t ExpectedResult,
                    int ExpectedErrno,
                    unsigned ExpectedHandlers,
                    const char *ExpectedHex)
{
    unsigned char Destination[SECURE_STRING_SET_BUFFER_SIZE];
    errno_t Result;
    int Error;

    FillInitial(Destination, Initial, Terminate);
    InvalidParameters = 0;
    errno = 7;
    Result = _strnset_s(NullDestination ? NULL : (char *)Destination, Size, Value, Count);
    Error = errno;

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckBytes(Name, Destination, ExpectedHex);
}

START_TEST(strnset_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunCase("counted", 0, "abc", 6, 'z', 2, 1, 0, 7, 0,
            "7a7a63005555555555555555");
    RunCase("count0", 0, "abc", 6, 'z', 0, 1, 0, 7, 0,
            "616263005555555555555555");
    RunCase("count0-nullzero", 1, "abc", ZeroSize, 'z', 0, 1, 0, 7, 0,
            "616263005555555555555555");
    RunCase("count0-nullsize", 1, "abc", 4, 'z', 0, 1, EINVAL, EINVAL, 1,
            "616263005555555555555555");
    RunCase("nulldest", 1, "abc", 6, 'z', 1, 1, EINVAL, EINVAL, 1,
            "616263005555555555555555");
    RunCase("size0", 0, "abc", ZeroSize, 'z', 1, 1, EINVAL, EINVAL, 1,
            "616263005555555555555555");
    RunCase("noterm", 0, "abc", 3, 'z', 2, 1, EINVAL, EINVAL, 1,
            "007a63005555555555555555");
    RunCase("longcount", 0, "abc", 6, 'z', 5, 1, 0, 7, 0,
            "7a7a7a005555555555555555");
    RunCase("exact", 0, "abc", 6, 'z', 3, 1, 0, 7, 0,
            "7a7a7a005555555555555555");
    RunCase("highbit", 0, "abcd", 6, 0x80, 2, 1, 0, 7, 0,
            "808063640055555555555555");

    _set_thread_local_invalid_parameter_handler(Previous);
}
