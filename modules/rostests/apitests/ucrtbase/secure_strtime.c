/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure date and time string validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

typedef int (CDECL *STIME8)(char *, size_t);
typedef int (CDECL *STIMEW)(wchar_t *, size_t);
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int digit8(char c)
{
    return c >= '0' && c <= '9';
}

static int digitw(wchar_t c)
{
    return c >= L'0' && c <= L'9';
}

static int shape8(const char *b, int date)
{
    int i, v;

    if (b[8] != 0 || b[2] != (date ? '/' : ':') || b[5] != (date ? '/' : ':'))
        return 0;
    for (i = 0; i < 8; ++i)
        if (i != 2 && i != 5 && !digit8(b[i]))
            return 0;
    if (date)
    {
        v = (b[0] - '0') * 10 + b[1] - '0';
        if (v < 1 || v > 12)
            return 0;
        v = (b[3] - '0') * 10 + b[4] - '0';
        return v >= 1 && v <= 31;
    }
    v = (b[0] - '0') * 10 + b[1] - '0';
    if (v > 23)
        return 0;
    v = (b[3] - '0') * 10 + b[4] - '0';
    if (v > 59)
        return 0;
    v = (b[6] - '0') * 10 + b[7] - '0';
    return v <= 59;
}

static int shapew(const wchar_t *b, int date)
{
    int i, v;

    if (b[8] != 0 || b[2] != (date ? L'/' : L':') || b[5] != (date ? L'/' : L':'))
        return 0;
    for (i = 0; i < 8; ++i)
        if (i != 2 && i != 5 && !digitw(b[i]))
            return 0;
    if (date)
    {
        v = (b[0] - L'0') * 10 + b[1] - L'0';
        if (v < 1 || v > 12)
            return 0;
        v = (b[3] - L'0') * 10 + b[4] - L'0';
        return v >= 1 && v <= 31;
    }
    v = (b[0] - L'0') * 10 + b[1] - L'0';
    if (v > 23)
        return 0;
    v = (b[3] - L'0') * 10 + b[4] - L'0';
    if (v > 59)
        return 0;
    v = (b[6] - L'0') * 10 + b[7] - L'0';
    return v <= 59;
}

static void success8(const char *Label, STIME8 Function, int Date, size_t Size)
{
    char b[12];
    int Result, Error;

    memset(b, 0x5a, sizeof(b));
    InvalidParameters = 0;
    errno = 7;
    Result = Function(b, Size);
    Error = errno;
    ok(Result == 0, "%s result %d\n", Label, Result);
    ok(Error == 7, "%s errno %d\n", Label, Error);
    ok(InvalidParameters == 0, "%s handler count %u\n", Label, InvalidParameters);
    ok(shape8(b, Date), "%s shape differs\n", Label);
    ok((unsigned char)b[9] == 0x5a, "%s sentinel9 %02x\n", Label, (unsigned char)b[9]);
    ok((unsigned char)b[10] == 0x5a, "%s sentinel10 %02x\n", Label, (unsigned char)b[10]);
    ok((unsigned char)b[11] == 0x5a, "%s sentinel11 %02x\n", Label, (unsigned char)b[11]);
}

static void successw(const char *Label, STIMEW Function, int Date, size_t Size)
{
    wchar_t b[12];
    int Result, Error;

    memset(b, 0x5a, sizeof(b));
    InvalidParameters = 0;
    errno = 7;
    Result = Function(b, Size);
    Error = errno;
    ok(Result == 0, "%s result %d\n", Label, Result);
    ok(Error == 7, "%s errno %d\n", Label, Error);
    ok(InvalidParameters == 0, "%s handler count %u\n", Label, InvalidParameters);
    ok(shapew(b, Date), "%s shape differs\n", Label);
    ok((unsigned)b[9] == 0x5a5a, "%s sentinel9 %04x\n", Label, (unsigned)b[9]);
    ok((unsigned)b[10] == 0x5a5a, "%s sentinel10 %04x\n", Label, (unsigned)b[10]);
    ok((unsigned)b[11] == 0x5a5a, "%s sentinel11 %04x\n", Label, (unsigned)b[11]);
}

static void failure8(const char *Label, STIME8 Function, int NullBuffer,
                     size_t Size, int ErrorValue, int First)
{
    char b[12];
    int Result, Error;

    memset(b, 0x5a, sizeof(b));
    InvalidParameters = 0;
    errno = 7;
    Result = Function(NullBuffer ? NULL : b, Size);
    Error = errno;
    ok(Result == ErrorValue, "%s result %d expected %d\n", Label, Result, ErrorValue);
    ok(Error == ErrorValue, "%s errno %d expected %d\n", Label, Error, ErrorValue);
    ok(InvalidParameters == 1, "%s handler count %u\n", Label, InvalidParameters);
    ok((unsigned char)b[0] == First, "%s first %02x expected %02x\n",
       Label, (unsigned char)b[0], First);
    ok((unsigned char)b[1] == 0x5a, "%s residue %02x\n", Label, (unsigned char)b[1]);
}

static void failurew(const char *Label, STIMEW Function, int NullBuffer,
                     size_t Size, int ErrorValue, int First)
{
    wchar_t b[12];
    int Result, Error;

    memset(b, 0x5a, sizeof(b));
    InvalidParameters = 0;
    errno = 7;
    Result = Function(NullBuffer ? NULL : b, Size);
    Error = errno;
    ok(Result == ErrorValue, "%s result %d expected %d\n", Label, Result, ErrorValue);
    ok(Error == ErrorValue, "%s errno %d expected %d\n", Label, Error, ErrorValue);
    ok(InvalidParameters == 1, "%s handler count %u\n", Label, InvalidParameters);
    ok((unsigned)b[0] == First, "%s first %04x expected %02x\n",
       Label, (unsigned)b[0], First);
    ok((unsigned)b[1] == 0x5a5a, "%s residue %04x\n", Label, (unsigned)b[1]);
}

static void one8(const char *Name, STIME8 Function, int Date)
{
    char Label[48];

#define CASE8(suffix, nullbuf, size, error, first) \
    do { strcpy(Label, Name); strcat(Label, suffix); failure8(Label, Function, nullbuf, size, error, first); } while (0)
#define GOOD8(suffix, size) \
    do { strcpy(Label, Name); strcat(Label, suffix); success8(Label, Function, Date, size); } while (0)
    CASE8("-size0", 0, 0, EINVAL, 0x5a);
    CASE8("-size1", 0, 1, ERANGE, 0);
    CASE8("-size8", 0, 8, ERANGE, 0);
    GOOD8("-size9", 9);
    GOOD8("-size10", 10);
    CASE8("-nullout", 1, 9, EINVAL, 0x5a);
#undef CASE8
#undef GOOD8
}

static void onew(const char *Name, STIMEW Function, int Date)
{
    char Label[48];

#define CASEW(suffix, nullbuf, size, error, first) \
    do { strcpy(Label, Name); strcat(Label, suffix); failurew(Label, Function, nullbuf, size, error, first); } while (0)
#define GOODW(suffix, size) \
    do { strcpy(Label, Name); strcat(Label, suffix); successw(Label, Function, Date, size); } while (0)
    CASEW("-size0", 0, 0, EINVAL, 0x5a5a);
    CASEW("-size1", 0, 1, ERANGE, 0);
    CASEW("-size8", 0, 8, ERANGE, 0);
    GOODW("-size9", 9);
    GOODW("-size10", 10);
    CASEW("-nullout", 1, 9, EINVAL, 0x5a5a);
#undef CASEW
#undef GOODW
}

START_TEST(secure_strtime)
{
    _invalid_parameter_handler Previous;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    one8("date", _strdate_s, 1);
    one8("time", _strtime_s, 0);
    onew("wdate", _wstrdate_s, 1);
    onew("wtime", _wstrtime_s, 0);
    _set_thread_local_invalid_parameter_handler(Previous);
}
