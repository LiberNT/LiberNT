/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain current-time formatting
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

static void CheckTimeShape8(const char *Name, const char *Text)
{
    int Hour;
    int Minute;
    int Second;

    ok(Text[8] == '\0', "%s terminator\n", Name);
    ok(Digit8(Text[0]) && Digit8(Text[1]), "%s hour digits\n", Name);
    ok(Text[2] == ':', "%s first separator\n", Name);
    ok(Digit8(Text[3]) && Digit8(Text[4]), "%s minute digits\n", Name);
    ok(Text[5] == ':', "%s second separator\n", Name);
    ok(Digit8(Text[6]) && Digit8(Text[7]), "%s second digits\n", Name);
    Hour = (Text[0] - '0') * 10 + Text[1] - '0';
    Minute = (Text[3] - '0') * 10 + Text[4] - '0';
    Second = (Text[6] - '0') * 10 + Text[7] - '0';
    ok(Hour <= 23, "%s hour range\n", Name);
    ok(Minute <= 59, "%s minute range\n", Name);
    ok(Second <= 59, "%s second range\n", Name);
}

static void CheckTimeShapeW(const wchar_t *Text)
{
    int Hour;
    int Minute;
    int Second;

    ok(Text[8] == L'\0', "wide terminator\n");
    ok(DigitW(Text[0]) && DigitW(Text[1]), "wide hour digits\n");
    ok(Text[2] == L':', "wide first separator\n");
    ok(DigitW(Text[3]) && DigitW(Text[4]), "wide minute digits\n");
    ok(Text[5] == L':', "wide second separator\n");
    ok(DigitW(Text[6]) && DigitW(Text[7]), "wide second digits\n");
    Hour = (Text[0] - L'0') * 10 + Text[1] - L'0';
    Minute = (Text[3] - L'0') * 10 + Text[4] - L'0';
    Second = (Text[6] - L'0') * 10 + Text[7] - L'0';
    ok(Hour <= 23, "wide hour range\n");
    ok(Minute <= 59, "wide minute range\n");
    ok(Second <= 59, "wide second range\n");
}

START_TEST(time_strtime)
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
    Result = _strtime(Buffer);
    ok(Result == Buffer, "narrow result pointer\n");
    ok(errno == 7, "narrow errno %d\n", errno);
    ok(InvalidParameters == 0, "narrow handlers %u\n", InvalidParameters);
    ok(Buffer[9] == 'X', "narrow tail overwritten\n");
    CheckTimeShape8("narrow", Buffer);

    for (i = 0; i < 16; ++i)
        WideBuffer[i] = L'X';
    errno = 7;
    InvalidParameters = 0;
    WideResult = _wstrtime(WideBuffer);
    ok(WideResult == WideBuffer, "wide result pointer\n");
    ok(errno == 7, "wide errno %d\n", errno);
    ok(InvalidParameters == 0, "wide handlers %u\n", InvalidParameters);
    ok(WideBuffer[9] == L'X', "wide tail overwritten\n");
    CheckTimeShapeW(WideBuffer);

    errno = 7;
    InvalidParameters = 0;
    ok(_strtime(NULL) == NULL, "narrow null result\n");
    ok(errno == EINVAL, "narrow null errno %d\n", errno);
    ok(InvalidParameters == 1, "narrow null handlers %u\n", InvalidParameters);

    errno = 7;
    InvalidParameters = 0;
    ok(_wstrtime(NULL) == NULL, "wide null result\n");
    ok(errno == EINVAL, "wide null errno %d\n", errno);
    ok(InvalidParameters == 1, "wide null handlers %u\n", InvalidParameters);

    _set_thread_local_invalid_parameter_handler(OldHandler);
}
