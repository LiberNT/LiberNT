/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared time-zone test fixture helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef TIME_TZ_TESTLIB_H
#define TIME_TZ_TESTLIB_H

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static inline int SaveTimeZone(char **Saved)
{
    const char *Value = getenv("TZ");

    *Saved = NULL;
    if (!Value)
        return 1;
    *Saved = malloc(strlen(Value) + 1);
    if (!*Saved)
        return 0;
    strcpy(*Saved, Value);
    return 1;
}

static inline int SetTimeZone(const char *Value)
{
    errno_t Result = _putenv_s("TZ", Value);

    if (Result == 0)
        _tzset();
    return Result == 0;
}

static inline int RestoreTimeZone(const char *Saved)
{
    errno_t Result = _putenv_s("TZ", Saved ? Saved : "");

    _tzset();
    return Result == 0;
}

#endif /* TIME_TZ_TESTLIB_H */
