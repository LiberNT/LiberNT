/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate bounded string length edge values
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#define _UNICODE
#include <tchar.h>

START_TEST(strncnt_edges)
{
    static const char Narrow[] = "boundary";
    static const wchar_t Wide[] = L"boundary";
    size_t Result;
    int Error;

    errno = 7;
    Result = __strncnt(Narrow, 0);
    Error = errno;
    ok(Result == 0, "narrow count-zero result %Iu expected 0\n", Result);
    ok(Error == 7, "narrow count-zero errno %d expected 7\n", Error);

    errno = 7;
    Result = __strncnt(Narrow, sizeof(Narrow) - 2);
    Error = errno;
    ok(Result == sizeof(Narrow) - 2, "narrow one-short result %Iu expected %Iu\n", Result, sizeof(Narrow) - 2);
    ok(Error == 7, "narrow one-short errno %d expected 7\n", Error);

    errno = 7;
    Result = __strncnt(Narrow, sizeof(Narrow) - 1);
    Error = errno;
    ok(Result == sizeof(Narrow) - 1, "narrow length result %Iu expected %Iu\n", Result, sizeof(Narrow) - 1);
    ok(Error == 7, "narrow length errno %d expected 7\n", Error);

    errno = 7;
    Result = __strncnt(Narrow, sizeof(Narrow));
    Error = errno;
    ok(Result == sizeof(Narrow) - 1, "narrow with-nul result %Iu expected %Iu\n", Result, sizeof(Narrow) - 1);
    ok(Error == 7, "narrow with-nul errno %d expected 7\n", Error);

    errno = 7;
    Result = __wcsncnt(Wide, 0);
    Error = errno;
    ok(Result == 0, "wide count-zero result %Iu expected 0\n", Result);
    ok(Error == 7, "wide count-zero errno %d expected 7\n", Error);

    errno = 7;
    Result = __wcsncnt(Wide, _countof(Wide) - 2);
    Error = errno;
    ok(Result == _countof(Wide) - 2, "wide one-short result %Iu expected %Iu\n", Result, _countof(Wide) - 2);
    ok(Error == 7, "wide one-short errno %d expected 7\n", Error);

    errno = 7;
    Result = __wcsncnt(Wide, _countof(Wide) - 1);
    Error = errno;
    ok(Result == _countof(Wide) - 1, "wide length result %Iu expected %Iu\n", Result, _countof(Wide) - 1);
    ok(Error == 7, "wide length errno %d expected 7\n", Error);

    errno = 7;
    Result = __wcsncnt(Wide, _countof(Wide));
    Error = errno;
    ok(Result == _countof(Wide) - 1, "wide with-nul result %Iu expected %Iu\n", Result, _countof(Wide) - 1);
    ok(Error == 7, "wide with-nul errno %d expected 7\n", Error);
}
