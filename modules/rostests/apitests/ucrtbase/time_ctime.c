/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain timestamp time formatting
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int IsDigit(char C)
{
    return C >= '0' && C <= '9';
}

static int ValidName(const char *Text, const char *const *Names, int Count)
{
    int i;

    for (i = 0; i < Count; ++i)
        if (memcmp(Text, Names[i], 3) == 0)
            return 1;
    return 0;
}

static void CheckShape(const char *Name, const char *Text)
{
    static const char *const Days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *const Months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

    ok(Text[25] == '\0', "%s terminator\n", Name);
    ok(ValidName(Text, Days, 7), "%s day name\n", Name);
    ok(Text[3] == ' ', "%s day separator\n", Name);
    ok(ValidName(Text + 4, Months, 12), "%s month name\n", Name);
    ok(Text[7] == ' ', "%s month separator\n", Name);
    ok(Text[8] == ' ' || IsDigit(Text[8]), "%s day tens\n", Name);
    ok(IsDigit(Text[9]), "%s day units\n", Name);
    ok(Text[10] == ' ', "%s time separator\n", Name);
    ok(IsDigit(Text[11]) && IsDigit(Text[12]), "%s hour digits\n", Name);
    ok(Text[13] == ':', "%s hour separator\n", Name);
    ok(IsDigit(Text[14]) && IsDigit(Text[15]), "%s minute digits\n", Name);
    ok(Text[16] == ':', "%s minute separator\n", Name);
    ok(IsDigit(Text[17]) && IsDigit(Text[18]), "%s second digits\n", Name);
    ok(Text[19] == ' ', "%s year separator\n", Name);
    ok(IsDigit(Text[20]) && IsDigit(Text[21]) && IsDigit(Text[22]) && IsDigit(Text[23]), "%s year digits\n", Name);
    ok(Text[24] == '\n', "%s newline\n", Name);
}

START_TEST(time_ctime)
{
    __time32_t Time32 = 1672628645;
    __time64_t Time64 = 1672628645;
    __time32_t Negative32 = -1;
    __time64_t Negative64 = -1;
    struct tm TmValue;
    char *Result32;
    char *Result64;
    char *AsctimeResult;
    char Copy32[32];
    wchar_t *WideResult;
    wchar_t *WideRepeated;
    _invalid_parameter_handler OldHandler;

    memset(&TmValue, 0, sizeof(TmValue));
    TmValue.tm_year = 123;
    TmValue.tm_mon = 0;
    TmValue.tm_mday = 2;
    TmValue.tm_hour = 3;
    TmValue.tm_min = 4;
    TmValue.tm_sec = 5;
    TmValue.tm_wday = 1;
    TmValue.tm_yday = 1;
    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    errno = 7;
    _doserrno = 0;
    InvalidParameters = 0;
    Result32 = _ctime32(&Time32);
    ok(Result32 != NULL, "time32 result null\n");
    ok(errno == 7, "time32 errno %d\n", errno);
    ok(_doserrno == 0, "time32 doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "time32 handlers %u\n", InvalidParameters);
    if (Result32 != NULL)
    {
        CheckShape("time32", Result32);
        memcpy(Copy32, Result32, 26);
    }

    errno = 7;
    Result64 = _ctime64(&Time64);
    ok(Result64 != NULL, "time64 result null\n");
    ok(errno == 7, "time64 errno %d\n", errno);
    ok(Result64 == Result32, "time32/time64 buffer mismatch\n");
    if (Result64 != NULL)
    {
        CheckShape("time64", Result64);
        ok(Result32 != NULL && memcmp(Result64, Copy32, 26) == 0, "time32/time64 strings differ\n");
    }

    AsctimeResult = asctime(&TmValue);
    Result64 = _ctime64(&Time64);
    ok(Result64 == AsctimeResult, "ctime/asctime buffer mismatch\n");

    errno = 7;
    WideResult = _wctime64(&Time64);
    ok(WideResult != NULL, "wide result null\n");
    ok(errno == 7, "wide errno %d\n", errno);
    if (WideResult != NULL)
    {
        char Narrow[32];
        int i;
        for (i = 0; i < 26; ++i)
            Narrow[i] = (char)WideResult[i];
        CheckShape("wide-time64", Narrow);
    }
    WideRepeated = _wctime64(&Time64);
    ok(WideRepeated == WideResult, "wide repeat buffer mismatch\n");

    errno = 7;
    InvalidParameters = 0;
    ok(_ctime32(&Negative32) == NULL, "negative time32 result\n");
    ok(errno == EINVAL, "negative time32 errno %d\n", errno);
    ok(_doserrno == 0, "negative time32 doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "negative time32 handlers %u\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    ok(_ctime64(&Negative64) == NULL, "negative time64 result\n");
    ok(errno == EINVAL, "negative time64 errno %d\n", errno);
    ok(InvalidParameters == 0, "negative time64 handlers %u\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    ok(_ctime64(NULL) == NULL, "null time64 result\n");
    ok(errno == EINVAL, "null time64 errno %d\n", errno);
    ok(InvalidParameters == 1, "null time64 handlers %u\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    ok(_wctime64(&Negative64) == NULL, "negative wide result\n");
    ok(errno == EINVAL, "negative wide errno %d\n", errno);
    ok(InvalidParameters == 0, "negative wide handlers %u\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    ok(_wctime64(NULL) == NULL, "null wide result\n");
    ok(errno == EINVAL, "null wide errno %d\n", errno);
    ok(InvalidParameters == 1, "null wide handlers %u\n", InvalidParameters);

    _set_thread_local_invalid_parameter_handler(OldHandler);
}
