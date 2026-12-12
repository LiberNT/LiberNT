/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared multibyte locale validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_MBSTRING_LOCALE_TESTLIB_H
#define UCRTBASE_MBSTRING_LOCALE_TESTLIB_H

#include <locale.h>
#include <stdlib.h>
#include <string.h>

static inline char *SaveCTypeLocale(void)
{
    const char *Current = setlocale(LC_CTYPE, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static inline int RestoreCTypeLocale(const char *Saved)
{
    return setlocale(LC_CTYPE, Saved) != NULL;
}

#endif
