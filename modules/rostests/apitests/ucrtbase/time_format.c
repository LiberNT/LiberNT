/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate calendar time formatting behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

#define TM(sec, min, hour, mday, mon, year, wday) {sec, min, hour, mday, mon, year, wday, 0, 0}

typedef char *(__cdecl *AscTimeFn)(const struct tm *);

typedef struct
{
    int NarrowNull;
    int NarrowError;
    unsigned int NarrowHandlers;
    const char *NarrowText;
    int WideNull;
    int WideError;
    unsigned int WideHandlers;
    const wchar_t *WideText;
} FORMAT_EXPECTED;

static void CheckResult(const char *Prefix, unsigned int Index,
                        const char *Narrow, const wchar_t *Wide,
                        int NarrowError, int WideError,
                        unsigned int NarrowHandlers, unsigned int WideHandlers,
                        const FORMAT_EXPECTED *Expected)
{
    ok((Narrow == NULL) == Expected->NarrowNull, "%s%u narrow null %d expected %d\n", Prefix, Index, Narrow == NULL, Expected->NarrowNull);
    ok(NarrowError == Expected->NarrowError, "%s%u narrow errno %d expected %d\n", Prefix, Index, NarrowError, Expected->NarrowError);
    ok(NarrowHandlers == Expected->NarrowHandlers, "%s%u narrow handlers %u expected %u\n", Prefix, Index, NarrowHandlers, Expected->NarrowHandlers);
    if (Narrow)
        ok(!strcmp(Narrow, Expected->NarrowText), "%s%u narrow text %s\n", Prefix, Index, Narrow);
    ok((Wide == NULL) == Expected->WideNull, "%s%u wide null %d expected %d\n", Prefix, Index, Wide == NULL, Expected->WideNull);
    ok(WideError == Expected->WideError, "%s%u wide errno %d expected %d\n", Prefix, Index, WideError, Expected->WideError);
    ok(WideHandlers == Expected->WideHandlers, "%s%u wide handlers %u expected %u\n", Prefix, Index, WideHandlers, Expected->WideHandlers);
    if (Wide)
        ok(!wcscmp(Wide, Expected->WideText), "%s%u wide text mismatch\n", Prefix, Index);
}

static const struct tm AsciiInputs[] =
{
    TM(0, 0, 0, 1, 0, 70, 4),
    TM(0, 0, 0, 29, 1, 120, 6),
    TM(60, 59, 23, 31, 11, 99, 5),
    TM(5, 4, 3, 2, 0, 0, 2),
    TM(0, 0, 0, 1, -1, 100, 6),
    TM(0, 0, 0, 1, 12, 100, 6),
    TM(0, 0, 24, 1, 0, 100, 6),
    TM(0, 60, 0, 1, 0, 100, 6),
    TM(61, 0, 0, 1, 0, 100, 6),
    TM(0, 0, 0, 1, 0, 100, -1),
    TM(0, 0, 0, 1, 0, 100, 7),
    TM(0, 0, 0, 0, 0, 100, 6),
    TM(0, 0, 0, 32, 0, 100, 6),
    TM(0, 0, 0, 29, 1, 119, 5),
    TM(0, 0, 0, 1, 0, -1, 6)
};

static const FORMAT_EXPECTED AsciiExpected[] =
{
        {0,7,0,"Thu Jan  1 00:00:00 1970\n",0,7,0,L"Thu Jan  1 00:00:00 1970\n"},
        {0,7,0,"Sat Feb 29 00:00:00 2020\n",0,7,0,L"Sat Feb 29 00:00:00 2020\n"},
        {0,7,0,"Fri Dec 31 23:59:60 1999\n",0,7,0,L"Fri Dec 31 23:59:60 1999\n"},
        {0,7,0,"Tue Jan  2 03:04:05 1900\n",0,7,0,L"Tue Jan  2 03:04:05 1900\n"},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
        {1,22,1,"",1,22,1,L""},
};

static const __time32_t Inputs32[] =
{
    -1, 0, 1, 951782400, 2147483647
};

static const FORMAT_EXPECTED Expected32[] =
{
        {1,22,0,"",1,22,0,L""},
        {0,7,0,"Thu Jan  1 00:00:00 1970\n",0,7,0,L"Thu Jan  1 00:00:00 1970\n"},
        {0,7,0,"Thu Jan  1 00:00:01 1970\n",0,7,0,L"Thu Jan  1 00:00:01 1970\n"},
        {0,7,0,"Tue Feb 29 00:00:00 2000\n",0,7,0,L"Tue Feb 29 00:00:00 2000\n"},
        {1,22,0,"",1,22,0,L""},
        {1,22,1,"",1,22,1,L""},
};

static const __time64_t Inputs64[] =
{
    -1, 0, 1, 951782400, 2147483647, 2147483648LL,
    32536850399LL, 32536850400LL
};

static const FORMAT_EXPECTED Expected64[] =
{
        {1,22,0,"",1,22,0,L""},
        {0,7,0,"Thu Jan  1 00:00:00 1970\n",0,7,0,L"Thu Jan  1 00:00:00 1970\n"},
        {0,7,0,"Thu Jan  1 00:00:01 1970\n",0,7,0,L"Thu Jan  1 00:00:01 1970\n"},
        {0,7,0,"Tue Feb 29 00:00:00 2000\n",0,7,0,L"Tue Feb 29 00:00:00 2000\n"},
        {0,7,0,"Tue Jan 19 03:14:07 2038\n",0,7,0,L"Tue Jan 19 03:14:07 2038\n"},
        {0,7,0,"Tue Jan 19 03:14:08 2038\n",0,7,0,L"Tue Jan 19 03:14:08 2038\n"},
        {1,22,0,"",1,22,0,L""},
        {1,22,0,"",1,22,0,L""},
        {1,22,1,"",1,22,1,L""},
};

START_TEST(time_format)
{
    unsigned int Index;
    AscTimeFn AscTime = (AscTimeFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "asctime");

    ok(AscTime != NULL, "asctime export is missing\n");
    if (!AscTime)
        return;

    _putenv("TZ=UTC0");
    _tzset();
    _set_invalid_parameter_handler(CountInvalidParameter);

    for (Index = 0; Index < ARRAYSIZE(AsciiInputs); ++Index)
    {
        const char *Narrow;
        const wchar_t *Wide;
        int NarrowError;
        int WideError;
        unsigned int NarrowHandlers;
        unsigned int WideHandlers;

        errno = 7;
        InvalidParameters = 0;
        Narrow = AscTime(&AsciiInputs[Index]);
        NarrowError = errno;
        NarrowHandlers = InvalidParameters;

        errno = 7;
        InvalidParameters = 0;
        Wide = _wasctime(&AsciiInputs[Index]);
        WideError = errno;
        WideHandlers = InvalidParameters;
        CheckResult("af", Index, Narrow, Wide, NarrowError, WideError,
                    NarrowHandlers, WideHandlers, &AsciiExpected[Index]);
    }

    {
        const FORMAT_EXPECTED *Expected = &AsciiExpected[ARRAYSIZE(AsciiExpected) - 1];
        const char *Narrow;
        const wchar_t *Wide;
        int NarrowError;
        int WideError;
        unsigned int NarrowHandlers;
        unsigned int WideHandlers;

        errno = 7;
        InvalidParameters = 0;
        Narrow = AscTime(NULL);
        NarrowError = errno;
        NarrowHandlers = InvalidParameters;
        errno = 7;
        InvalidParameters = 0;
        Wide = _wasctime(NULL);
        WideError = errno;
        WideHandlers = InvalidParameters;
        CheckResult("afnull", 0, Narrow, Wide, NarrowError, WideError,
                    NarrowHandlers, WideHandlers, Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(Inputs32); ++Index)
    {
        const char *Narrow;
        const wchar_t *Wide;
        int NarrowError;
        int WideError;
        unsigned int NarrowHandlers;
        unsigned int WideHandlers;

        errno = 7;
        InvalidParameters = 0;
        Narrow = _ctime32(&Inputs32[Index]);
        NarrowError = errno;
        NarrowHandlers = InvalidParameters;
        errno = 7;
        InvalidParameters = 0;
        Wide = _wctime32(&Inputs32[Index]);
        WideError = errno;
        WideHandlers = InvalidParameters;
        CheckResult("c32", Index, Narrow, Wide, NarrowError, WideError,
                    NarrowHandlers, WideHandlers, &Expected32[Index]);
    }

    {
        const FORMAT_EXPECTED *Expected = &Expected32[ARRAYSIZE(Expected32) - 1];
        const char *Narrow;
        const wchar_t *Wide;
        int NarrowError;
        int WideError;
        unsigned int NarrowHandlers;
        unsigned int WideHandlers;

        errno = 7;
        InvalidParameters = 0;
        Narrow = _ctime32(NULL);
        NarrowError = errno;
        NarrowHandlers = InvalidParameters;
        errno = 7;
        InvalidParameters = 0;
        Wide = _wctime32(NULL);
        WideError = errno;
        WideHandlers = InvalidParameters;
        CheckResult("c32null", 0, Narrow, Wide, NarrowError, WideError,
                    NarrowHandlers, WideHandlers, Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(Inputs64); ++Index)
    {
        const char *Narrow;
        const wchar_t *Wide;
        int NarrowError;
        int WideError;
        unsigned int NarrowHandlers;
        unsigned int WideHandlers;

        errno = 7;
        InvalidParameters = 0;
        Narrow = _ctime64(&Inputs64[Index]);
        NarrowError = errno;
        NarrowHandlers = InvalidParameters;
        errno = 7;
        InvalidParameters = 0;
        Wide = _wctime64(&Inputs64[Index]);
        WideError = errno;
        WideHandlers = InvalidParameters;
        CheckResult("c64", Index, Narrow, Wide, NarrowError, WideError,
                    NarrowHandlers, WideHandlers, &Expected64[Index]);
    }

    {
        const FORMAT_EXPECTED *Expected = &Expected64[ARRAYSIZE(Expected64) - 1];
        const char *Narrow;
        const wchar_t *Wide;
        int NarrowError;
        int WideError;
        unsigned int NarrowHandlers;
        unsigned int WideHandlers;

        errno = 7;
        InvalidParameters = 0;
        Narrow = _ctime64(NULL);
        NarrowError = errno;
        NarrowHandlers = InvalidParameters;
        errno = 7;
        InvalidParameters = 0;
        Wide = _wctime64(NULL);
        WideError = errno;
        WideHandlers = InvalidParameters;
        CheckResult("c64null", 0, Narrow, Wide, NarrowError, WideError,
                    NarrowHandlers, WideHandlers, Expected);
    }
}
