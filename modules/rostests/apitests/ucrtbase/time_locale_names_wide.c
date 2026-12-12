/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide locale day and month name accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void RunCase(wchar_t *(*Function)(void), const wchar_t *Expected, const char *Name)
{
    wchar_t *First;
    wchar_t *Second;
    int Error;
    int SameAllocation;

    errno = 7;
    First = Function();
    Error = errno;
    ok(First != NULL, "%s first result is NULL\n", Name);
    ok(Error == 7, "%s first errno %d expected 7\n", Name, Error);
    if (First != NULL)
        ok(wcscmp(First, Expected) == 0, "%s first string '%ls' expected '%ls'\n", Name, First, Expected);

    errno = 7;
    Second = Function();
    Error = errno;
    ok(Second != NULL, "%s second result is NULL\n", Name);
    ok(Error == 7, "%s second errno %d expected 7\n", Name, Error);
    if (Second != NULL)
    {
        ok(wcscmp(Second, Expected) == 0, "%s second string '%ls' expected '%ls'\n", Name, Second, Expected);
        if (First != NULL)
            ok(Second != First, "%s repeated call returned the same allocation\n", Name);
    }

    SameAllocation = Second == First;
    free(First);
    if (!SameAllocation)
        free(Second);
}

START_TEST(time_locale_names_wide)
{
    static const wchar_t ExpectedDays[] =
        L":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday";
    static const wchar_t ExpectedMonths[] =
        L":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December";
    char IncomingLocale[128];
    const char *CurrentLocale;
    const char *Restore;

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

    RunCase(_W_Getdays, ExpectedDays, "wide-days");
    RunCase(_W_Getmonths, ExpectedMonths, "wide-months");

    Restore = setlocale(LC_TIME, IncomingLocale);
    ok(Restore != NULL, "incoming LC_TIME restore failed\n");
}
