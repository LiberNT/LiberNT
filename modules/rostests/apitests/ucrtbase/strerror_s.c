/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover secure error message validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

#define BUFFER_SIZE 64

static unsigned InvalidParameters;
static volatile size_t ZeroSize;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void FillNarrow(char *Buffer)
{
    memset(Buffer, 0x55, BUFFER_SIZE);
}

static void FillWide(wchar_t *Buffer)
{
    memset(Buffer, 0x55, BUFFER_SIZE * sizeof(*Buffer));
}

static void CheckNarrowResult(const char *Name,
                              errno_t Result,
                              int Error,
                              const char *Buffer,
                              size_t Count,
                              int ExpectedError,
                              const char *Expected)
{
    size_t Length = strlen(Expected);

    ok(Result == 0, "%s result %d expected 0\n", Name, Result);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(InvalidParameters == 0, "%s handlers %u expected 0\n", Name, InvalidParameters);
    ok(strcmp(Buffer, Expected) == 0, "%s got %s expected %s\n", Name, Buffer, Expected);
    ok((unsigned char)Buffer[Length + 1] == 0x55,
       "%s trailing byte %02x\n", Name, (unsigned char)Buffer[Length + 1]);
    ok(Count >= BUFFER_SIZE || (unsigned char)Buffer[Count] == 0x55,
       "%s capacity neighbor %02x\n", Name, Count < BUFFER_SIZE ? (unsigned char)Buffer[Count] : 0);
}

static void CheckWideResult(const char *Name,
                            errno_t Result,
                            int Error,
                            const wchar_t *Buffer,
                            size_t Count,
                            int ExpectedError,
                            const wchar_t *Expected)
{
    size_t Length = wcslen(Expected);

    ok(Result == 0, "%s result %d expected 0\n", Name, Result);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(InvalidParameters == 0, "%s handlers %u expected 0\n", Name, InvalidParameters);
    ok(wcscmp(Buffer, Expected) == 0, "%s wide result differs\n", Name);
    ok((unsigned int)Buffer[Length + 1] == 0x5555,
       "%s trailing word %04x\n", Name, (unsigned int)Buffer[Length + 1]);
    ok(Count >= BUFFER_SIZE || (unsigned int)Buffer[Count] == 0x5555,
       "%s capacity neighbor %04x\n", Name, Count < BUFFER_SIZE ? (unsigned int)Buffer[Count] : 0);
}

static void RunSystemNarrow(const char *Name, int Number, size_t Count, const char *Expected)
{
    char Buffer[BUFFER_SIZE];
    errno_t Result;
    int Error;

    FillNarrow(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = strerror_s(Buffer, Count, Number);
    Error = errno;
    CheckNarrowResult(Name, Result, Error, Buffer, Count, 7, Expected);
}

static void RunSystemWide(const char *Name, int Number, size_t Count, const wchar_t *Expected)
{
    wchar_t Buffer[BUFFER_SIZE];
    errno_t Result;
    int Error;

    FillWide(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = _wcserror_s(Buffer, Count, Number);
    Error = errno;
    CheckWideResult(Name, Result, Error, Buffer, Count, 7, Expected);
}

static void RunCustomNarrow(const char *Name,
                            int Number,
                            const char *Message,
                            size_t Count,
                            const char *Expected)
{
    char Buffer[BUFFER_SIZE];
    errno_t Result;
    int Error;

    FillNarrow(Buffer);
    InvalidParameters = 0;
    errno = Number;
    Result = _strerror_s(Buffer, Count, Message);
    Error = errno;
    CheckNarrowResult(Name, Result, Error, Buffer, Count, Number, Expected);
}

static void RunCustomWide(const char *Name,
                          int Number,
                          const wchar_t *Message,
                          size_t Count,
                          const wchar_t *Expected)
{
    wchar_t Buffer[BUFFER_SIZE];
    errno_t Result;
    int Error;

    FillWide(Buffer);
    InvalidParameters = 0;
    errno = Number;
    Result = __wcserror_s(Buffer, Count, Message);
    Error = errno;
    CheckWideResult(Name, Result, Error, Buffer, Count, Number, Expected);
}

static void RunSize0Narrow(const char *Name, int Custom)
{
    char Buffer[BUFFER_SIZE];
    size_t Index;
    int Unchanged = 1;
    errno_t Result;
    int Error;

    FillNarrow(Buffer);
    InvalidParameters = 0;
    errno = Custom ? EDOM : 7;
    Result = Custom ? _strerror_s(Buffer, ZeroSize, "prefix") : strerror_s(Buffer, ZeroSize, EDOM);
    Error = errno;

    for (Index = 0; Index < 8; ++Index)
        if ((unsigned char)Buffer[Index] != 0x55)
            Unchanged = 0;

    ok(Result == EINVAL, "%s result %d expected %d\n", Name, Result, EINVAL);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
    ok(Unchanged, "%s first bytes %02x %02x %02x %02x\n",
       Name, (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2], (unsigned char)Buffer[3]);
}

static void RunSize0Wide(const char *Name, int Custom)
{
    wchar_t Buffer[BUFFER_SIZE];
    size_t Index;
    int Unchanged = 1;
    errno_t Result;
    int Error;

    FillWide(Buffer);
    InvalidParameters = 0;
    errno = Custom ? EDOM : 7;
    Result = Custom ? __wcserror_s(Buffer, ZeroSize, L"prefix") : _wcserror_s(Buffer, ZeroSize, EDOM);
    Error = errno;

    for (Index = 0; Index < 8; ++Index)
        if ((unsigned int)Buffer[Index] != 0x5555)
            Unchanged = 0;

    ok(Result == EINVAL, "%s result %d expected %d\n", Name, Result, EINVAL);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
    ok(Unchanged, "%s first words %04x %04x %04x %04x\n",
       Name, (unsigned int)Buffer[0], (unsigned int)Buffer[1], (unsigned int)Buffer[2], (unsigned int)Buffer[3]);
}

static void CheckNull(const char *Name, errno_t Result, int Error)
{
    ok(Result == EINVAL, "%s result %d expected %d\n", Name, Result, EINVAL);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
}

static void RunNulls(void)
{
    errno_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = strerror_s(NULL, 8, EDOM);
    Error = errno;
    CheckNull("null-system-n", Result, Error);

    InvalidParameters = 0;
    errno = 7;
    Result = _wcserror_s(NULL, 8, EDOM);
    Error = errno;
    CheckNull("null-system-w", Result, Error);

    InvalidParameters = 0;
    errno = EDOM;
    Result = _strerror_s(NULL, 8, "prefix");
    Error = errno;
    CheckNull("null-custom-n", Result, Error);

    InvalidParameters = 0;
    errno = EDOM;
    Result = __wcserror_s(NULL, 8, L"prefix");
    Error = errno;
    CheckNull("null-custom-w", Result, Error);
}

START_TEST(strerror_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunSystemNarrow("n-edom", EDOM, BUFFER_SIZE, "Domain error");
    RunSystemNarrow("n-zero", 0, BUFFER_SIZE, "No error");
    RunSystemNarrow("n-unknown", 9999, BUFFER_SIZE, "Unknown error");
    RunSystemNarrow("n-trunc3", EDOM, 3, "Do");
    RunSystemNarrow("n-trunc1", EDOM, 1, "");
    RunSystemWide("w-edom", EDOM, BUFFER_SIZE, L"Domain error");
    RunSystemWide("w-zero", 0, BUFFER_SIZE, L"No error");
    RunSystemWide("w-unknown", 9999, BUFFER_SIZE, L"Unknown error");
    RunSystemWide("w-trunc3", EDOM, 3, L"Do");
    RunSystemWide("w-trunc1", EDOM, 1, L"");

    RunCustomNarrow("cn-edom-msg", EDOM, "prefix", BUFFER_SIZE, "prefix: Domain error");
    RunCustomNarrow("cn-edom-empty", EDOM, "", BUFFER_SIZE, "Domain error");
    RunCustomNarrow("cn-edom-null", EDOM, NULL, BUFFER_SIZE, "Domain error");
    RunCustomNarrow("cn-unknown-msg", 9999, "prefix", BUFFER_SIZE, "prefix: Unknown error");
    RunCustomNarrow("cn-prefix12", EDOM, "abcdefghijkl", 20, "abcdefghijkl: Domai");
    RunCustomNarrow("cn-prefix13", EDOM, "abcdefghijklm", 20, "Domain error");
    RunCustomNarrow("cn-trunc20", EDOM, "prefix", 20, "prefix: Domain erro");
    RunCustomNarrow("cn-trunc8", EDOM, "prefix", 8, "Domain ");
    RunCustomWide("cw-edom-msg", EDOM, L"prefix", BUFFER_SIZE, L"prefix: Domain error");
    RunCustomWide("cw-edom-empty", EDOM, L"", BUFFER_SIZE, L"Domain error");
    RunCustomWide("cw-edom-null", EDOM, NULL, BUFFER_SIZE, L"Domain error");
    RunCustomWide("cw-unknown-msg", 9999, L"prefix", BUFFER_SIZE, L"prefix: Unknown error");
    RunCustomWide("cw-prefix12", EDOM, L"abcdefghijkl", 20, L"abcdefghijkl: Domai");
    RunCustomWide("cw-prefix13", EDOM, L"abcdefghijklm", 20, L"Domain error");
    RunCustomWide("cw-trunc20", EDOM, L"prefix", 20, L"prefix: Domain erro");
    RunCustomWide("cw-trunc8", EDOM, L"prefix", 8, L"Domain ");

    RunSize0Narrow("n-size0", 0);
    RunSize0Wide("w-size0", 0);
    RunSize0Narrow("cn-size0", 1);
    RunSize0Wide("cw-size0", 1);
    RunNulls();

    _set_thread_local_invalid_parameter_handler(Previous);
}
