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
        ok(Second != First, "%s repeated call returned the same allocation\n", Name);
    }

    free(First);
    free(Second);
}

START_TEST(time_locale_names_narrow)
{
    static const char ExpectedDays[] =
        ":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday";
    static const char ExpectedMonths[] =
        ":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December";

    RunCase(_Getdays, ExpectedDays, "narrow-days");
    RunCase(_Getmonths, ExpectedMonths, "narrow-months");
}
