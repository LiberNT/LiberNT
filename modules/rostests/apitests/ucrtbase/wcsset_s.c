/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide string replacement with _wcsset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_wstring_set.h"

static void FillInitial(wchar_t *Destination, const wchar_t *Initial, int Terminate)
{
    size_t Index;

    for (Index = 0; Index < 12; ++Index)
        Destination[Index] = 0x5555;
    for (Index = 0; Initial[Index] != L'\0'; ++Index)
        Destination[Index] = Initial[Index];
    if (Terminate)
        Destination[Index] = L'\0';
}

static void RunCase(const char *Name,
                    int NullDestination,
                    const wchar_t *Initial,
                    size_t Size,
                    wchar_t Value,
                    int Terminate,
                    errno_t ExpectedResult,
                    int ExpectedErrno,
                    unsigned ExpectedHandlers,
                    const char *ExpectedHex)
{
    wchar_t Destination[12];
    errno_t Result;
    int Error;

    FillInitial(Destination, Initial, Terminate);
    InvalidParameters = 0;
    errno = 7;
    Result = _wcsset_s(NullDestination ? NULL : Destination, Size, Value);
    Error = errno;

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckWords(Name, Destination, ExpectedHex);
}

START_TEST(wcsset_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunCase("basic", 0, L"abc", 6, L'z', 1, 0, 7, 0,
            "007a007a007a00005555555555555555");
    RunCase("exact", 0, L"abc", 4, L'z', 1, 0, 7, 0,
            "007a007a007a00005555555555555555");
    RunCase("unicode", 0, L"xy", 5, L'\x03a9', 1, 0, 7, 0,
            "03a903a9000055555555555555555555");
    RunCase("noterm", 0, L"abc", 3, L'z', 1, EINVAL, EINVAL, 1,
            "0000007a006300005555555555555555");
    RunCase("rawnoterm", 0, L"abc", 3, L'z', 0, EINVAL, EINVAL, 1,
            "0000007a006355555555555555555555");
    RunCase("size0", 0, L"abc", ZeroSize, L'z', 1, EINVAL, EINVAL, 1,
            "00610062006300005555555555555555");
    RunCase("nulldest", 1, L"abc", 4, L'z', 1, EINVAL, EINVAL, 1,
            "00610062006300005555555555555555");
    RunCase("empty", 0, L"", 4, L'z', 1, 0, 7, 0,
            "00005555555555555555555555555555");
    RunCase("zero", 0, L"abc", 6, 0, 1, 0, 7, 0,
            "00000000000000005555555555555555");

    _set_thread_local_invalid_parameter_handler(Previous);
}
