/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain current-date formatting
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

static int Digit8(char C)
{
    return C >= '0' && C <= '9';
}

static int DigitW(wchar_t C)
{
    return C >= L'0' && C <= L'9';
}

static void CheckDateShape8(const char *Name, const char *Text)
{
    int Month;
    int Day;

    ok(Text[8] == '\0', "%s terminator\n", Name);
    ok(Digit8(Text[0]) && Digit8(Text[1]), "%s month digits\n", Name);
    ok(Text[2] == '/', "%s first separator\n", Name);
    ok(Digit8(Text[3]) && Digit8(Text[4]), "%s day digits\n", Name);
    ok(Text[5] == '/', "%s second separator\n", Name);
    ok(Digit8(Text[6]) && Digit8(Text[7]), "%s year digits\n", Name);
    Month = (Text[0] - '0') * 10 + Text[1] - '0';
    Day = (Text[3] - '0') * 10 + Text[4] - '0';
    ok(Month >= 1 && Month <= 12, "%s month range\n", Name);
    ok(Day >= 1 && Day <= 31, "%s day range\n", Name);
}

static void CheckDateShapeW(const wchar_t *Text)
{
    int Month;
    int Day;

    ok(Text[8] == L'\0', "wide terminator\n");
    ok(DigitW(Text[0]) && DigitW(Text[1]), "wide month digits\n");
    ok(Text[2] == L'/', "wide first separator\n");
    ok(DigitW(Text[3]) && DigitW(Text[4]), "wide day digits\n");
    ok(Text[5] == L'/', "wide second separator\n");
    ok(DigitW(Text[6]) && DigitW(Text[7]), "wide year digits\n");
    Month = (Text[0] - L'0') * 10 + Text[1] - L'0';
    Day = (Text[3] - L'0') * 10 + Text[4] - L'0';
    ok(Month >= 1 && Month <= 12, "wide month range\n");
    ok(Day >= 1 && Day <= 31, "wide day range\n");
}

START_TEST(time_strdate)
{
    char Buffer[16];
    wchar_t WideBuffer[16];
    char *Result;
    wchar_t *WideResult;
    _invalid_parameter_handler OldHandler;
    int i;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    memset(Buffer, 'X', sizeof(Buffer));
    errno = 7;
    InvalidParameters = 0;
    Result = _strdate(Buffer);
    ok(Result == Buffer, "narrow result pointer\n");
    ok(errno == 7, "narrow errno %d\n", errno);
    ok(InvalidParameters == 0, "narrow handlers %u\n", InvalidParameters);
    ok(Buffer[9] == 'X', "narrow tail overwritten\n");
    CheckDateShape8("narrow", Buffer);

    for (i = 0; i < 16; ++i)
        WideBuffer[i] = L'X';
    errno = 7;
    InvalidParameters = 0;
    WideResult = _wstrdate(WideBuffer);
    ok(WideResult == WideBuffer, "wide result pointer\n");
    ok(errno == 7, "wide errno %d\n", errno);
    ok(InvalidParameters == 0, "wide handlers %u\n", InvalidParameters);
    ok(WideBuffer[9] == L'X', "wide tail overwritten\n");
    CheckDateShapeW(WideBuffer);

    errno = 7;
    InvalidParameters = 0;
    ok(_strdate(NULL) == NULL, "narrow null result\n");
    ok(errno == EINVAL, "narrow null errno %d\n", errno);
    ok(InvalidParameters == 1, "narrow null handlers %u\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    ok(_wstrdate(NULL) == NULL, "wide null result\n");
    ok(errno == EINVAL, "wide null errno %d\n", errno);
    ok(InvalidParameters == 1, "wide null handlers %u\n", InvalidParameters);

    _set_thread_local_invalid_parameter_handler(OldHandler);
}
