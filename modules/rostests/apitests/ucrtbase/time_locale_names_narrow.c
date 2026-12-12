/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow locale day and month name accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

static void RunCase(char *(*Function)(void), const char *Expected, const char *Name)
{
    char *First;
    char *Second;
    int Error;
    int SameAllocation;

    errno = 7;
    First = Function();
    Error = errno;
    ok(First != NULL, "%s first result is NULL\n", Name);
    ok(Error == 7, "%s first errno %d expected 7\n", Name, Error);
    if (First != NULL)
        ok(strcmp(First, Expected) == 0, "%s first string '%s' expected '%s'\n", Name, First, Expected);

    errno = 7;
    Second = Function();
    Error = errno;
    ok(Second != NULL, "%s second result is NULL\n", Name);
    ok(Error == 7, "%s second errno %d expected 7\n", Name, Error);
    if (Second != NULL)
    {
        ok(strcmp(Second, Expected) == 0, "%s second string '%s' expected '%s'\n", Name, Second, Expected);
        if (First != NULL)
            ok(Second != First, "%s repeated call returned the same allocation\n", Name);
    }

    SameAllocation = Second == First;
    free(First);
    if (!SameAllocation)
        free(Second);
}

START_TEST(time_locale_names_narrow)
{
    static const char ExpectedDays[] =
        ":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday";
    static const char ExpectedMonths[] =
        ":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December";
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

    RunCase(_Getdays, ExpectedDays, "narrow-days");
    RunCase(_Getmonths, ExpectedMonths, "narrow-months");

    Restore = setlocale(LC_TIME, IncomingLocale);
    ok(Restore != NULL, "incoming LC_TIME restore failed\n");
}
