/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate _get_tzname copying and sizing
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "time_tz_testlib.h"

static void IgnoreInvalidParameter(const wchar_t *Expression, const wchar_t *Function, const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression; (void)Function; (void)File; (void)Line; (void)Reserved;
}

static void CheckGet(int Index, char *Buffer, size_t Size, int ExpectedResult, size_t ExpectedLength, const char *ExpectedText, const char *Name)
{
    size_t Length = 999;
    errno_t Result;
    int Error;

    if (Buffer != NULL)
        memset(Buffer, 'x', 16);
    errno = 7;
    Result = _get_tzname(&Length, Buffer, Size, Index);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Length == ExpectedLength, "%s length %lu expected %lu\n", Name, (unsigned long)Length, (unsigned long)ExpectedLength);
    if (Buffer != NULL && ExpectedResult == 0)
    {
        int Terminated = memchr(Buffer, '\0', Size) != NULL;

        ok(Terminated, "%s text is not terminated\n", Name);
        if (Terminated)
            ok(strcmp(Buffer, ExpectedText) == 0, "%s text %s expected %s\n", Name, Buffer, ExpectedText);
    }
    if (Buffer != NULL && ExpectedResult == ERANGE)
        ok(Buffer[0] == '\0', "%s cleared\n", Name);
    ok(Error == 0 || Error == 7, "%s errno %d\n", Name, Error);
}

START_TEST(time_tzname_get)
{
    char Buffer[16];
    char *SavedTimeZone;
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(IgnoreInvalidParameter);
    int Saved = SaveTimeZone(&SavedTimeZone);
    int Restored = FALSE;

    ok(Saved, "save TZ allocation failed\n");
    if (!Saved)
    {
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    if (SetTimeZone("ABC5DEF"))
    {
        CheckGet(0, NULL, 0, 0, 4, NULL, "query-standard");
        CheckGet(1, NULL, 0, 0, 4, NULL, "query-daylight");
        CheckGet(0, Buffer, sizeof(Buffer), 0, 4, "ABC", "copy-standard");
        CheckGet(1, Buffer, sizeof(Buffer), 0, 4, "DEF", "copy-daylight");
        CheckGet(0, Buffer, 4, 0, 4, "ABC", "copy-exact");
        CheckGet(0, Buffer, 3, ERANGE, 4, NULL, "copy-short");
    }
    else
    {
        ok(0, "set ABC TZ failed\n");
    }

    Restored = RestoreTimeZone(SavedTimeZone);
    ok(Restored, "restore TZ failed\n");
    free(SavedTimeZone);

    errno = 7;
    memset(Buffer, 'x', sizeof(Buffer));
    ok(_get_tzname(NULL, Buffer, sizeof(Buffer), 0) == EINVAL, "null length result\n");
    ok(errno == EINVAL, "null length errno %d\n", errno);
    ok(Buffer[0] == '\0', "null length clears buffer\n");

    errno = 7;
    memset(Buffer, 'x', sizeof(Buffer));
    ok(_get_tzname((size_t[]){999}, Buffer, sizeof(Buffer), 2) == EINVAL, "bad index result\n");
    ok(errno == EINVAL, "bad index errno %d\n", errno);
    ok(Buffer[0] == '\0', "bad index clears buffer\n");

    errno = 7;
    memset(Buffer, 'x', sizeof(Buffer));
    ok(_get_tzname((size_t[]){999}, NULL, 1, 0) == EINVAL, "null buffer nonzero size\n");
    ok(errno == EINVAL, "null buffer nonzero errno %d\n", errno);
    _set_invalid_parameter_handler(OldHandler);
}
