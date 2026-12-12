/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate copied locale time-name structures
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

static void FreeNames(void *NarrowNames, void *WideNames, void *SecondNames)
{
    int WideIsNarrow = WideNames == NarrowNames;
    int SecondIsNarrow = SecondNames == NarrowNames;
    int SecondIsWide = SecondNames == WideNames;

    free(NarrowNames);
    if (!WideIsNarrow)
        free(WideNames);
    if (!SecondIsNarrow && !SecondIsWide)
        free(SecondNames);
}

START_TEST(time_locale_names_struct)
{
    static const char ExpectedNarrow[] = "Sun|Sunday|Jan|January|PM|03:04:03";
    static const wchar_t ExpectedWide[] = L"Sun|Sunday|Jan|January|PM|03:04:03";
    char IncomingLocale[128];
    const char *CurrentLocale;
    const char *Restore;
    struct tm When;
    void *NarrowNames;
    void *WideNames;
    void *SecondNames;
    char Narrow[128];
    wchar_t Wide[128];
    size_t Result;
    int Error;

    CurrentLocale = setlocale(LC_TIME, NULL);
    ok(CurrentLocale != NULL, "incoming LC_TIME query failed\n");
    if (!CurrentLocale)
        return;
    ok(strlen(CurrentLocale) < sizeof(IncomingLocale), "incoming LC_TIME is too long\n");
    if (strlen(CurrentLocale) >= sizeof(IncomingLocale))
        return;
    strcpy(IncomingLocale, CurrentLocale);
    Restore = setlocale(LC_TIME, "C");
    ok(Restore != NULL, "C LC_TIME setup failed\n");
    if (!Restore)
        return;

    memset(&When, 0, sizeof(When));
    When.tm_year = 100;
    When.tm_mon = 0;
    When.tm_mday = 2;
    When.tm_hour = 15;
    When.tm_min = 4;
    When.tm_sec = 3;
    When.tm_isdst = 0;

    errno = 7;
    NarrowNames = _Gettnames();
    Error = errno;
    ok(NarrowNames != NULL, "_Gettnames result is NULL\n");
    ok(Error == 7, "_Gettnames errno %d expected 7\n", Error);

    errno = 7;
    WideNames = _W_Gettnames();
    Error = errno;
    ok(WideNames != NULL, "_W_Gettnames result is NULL\n");
    ok(Error == 7, "_W_Gettnames errno %d expected 7\n", Error);

    errno = 7;
    SecondNames = _Gettnames();
    Error = errno;
    ok(SecondNames != NULL, "_Gettnames second result is NULL\n");
    ok(Error == 7, "_Gettnames second errno %d expected 7\n", Error);
    if (NarrowNames != NULL && SecondNames != NULL)
        ok(SecondNames != NarrowNames, "_Gettnames repeated call returned the same allocation\n");

    if (NarrowNames != NULL)
    {
        memset(Narrow, 0x55, sizeof(Narrow));
        errno = 7;
        Result = _Strftime(Narrow, sizeof(Narrow), "%a|%A|%b|%B|%p|%I:%M:%S", &When, NarrowNames);
        Error = errno;
        ok(Result == strlen(ExpectedNarrow), "_Strftime result %Iu expected %Iu\n", Result, strlen(ExpectedNarrow));
        if (Result < sizeof(Narrow))
            ok(Narrow[Result] == '\0', "_Strftime terminator %d expected 0\n", Narrow[Result]);
        else
            ok(FALSE, "_Strftime result %Iu outside output buffer\n", Result);
        if (Result == strlen(ExpectedNarrow) && Result < sizeof(Narrow) && Narrow[Result] == '\0')
            ok(strcmp(Narrow, ExpectedNarrow) == 0, "_Strftime string '%s' expected '%s'\n", Narrow, ExpectedNarrow);
        ok(Error == 7, "_Strftime errno %d expected 7\n", Error);
    }

    if (WideNames != NULL)
    {
        memset(Wide, 0x55, sizeof(Wide));
        errno = 7;
        Result = _Wcsftime(Wide, _countof(Wide), L"%a|%A|%b|%B|%p|%I:%M:%S", &When, WideNames);
        Error = errno;
        ok(Result == wcslen(ExpectedWide), "_Wcsftime result %Iu expected %Iu\n", Result, wcslen(ExpectedWide));
        if (Result < _countof(Wide))
            ok(Wide[Result] == L'\0', "_Wcsftime terminator %d expected 0\n", Wide[Result]);
        else
            ok(FALSE, "_Wcsftime result %Iu outside output buffer\n", Result);
        if (Result == wcslen(ExpectedWide) && Result < _countof(Wide) && Wide[Result] == L'\0')
            ok(wcscmp(Wide, ExpectedWide) == 0, "_Wcsftime string '%ls' expected '%ls'\n", Wide, ExpectedWide);
        ok(Error == 7, "_Wcsftime errno %d expected 7\n", Error);
    }

    FreeNames(NarrowNames, WideNames, SecondNames);
    Restore = setlocale(LC_TIME, IncomingLocale);
    ok(Restore != NULL, "incoming LC_TIME restore failed\n");
}
