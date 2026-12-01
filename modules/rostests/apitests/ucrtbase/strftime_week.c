/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover ISO week dates at year boundaries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void __cdecl IgnoreInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                                           const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    UNREFERENCED_PARAMETER(Expression);
    UNREFERENCED_PARAMETER(Function);
    UNREFERENCED_PARAMETER(File);
    UNREFERENCED_PARAMETER(Line);
    UNREFERENCED_PARAMETER(Reserved);
}

START_TEST(strftime_week)
{
    static const struct
    {
        struct tm Date;
        const char *Expected;
    } Cases[] =
    {
        {{0, 0, 0, 31, 11, 115, 4, 364, 0}, "2015-W53-4|2015-365"},
        {{0, 0, 0, 1, 0, 116, 5, 0, 0}, "2015-W53-5|2016-001"},
        {{0, 0, 0, 1, 0, 117, 0, 0, 0}, "2016-W52-7|2017-001"},
        {{0, 0, 0, 31, 11, 118, 1, 364, 0}, "2019-W01-1|2018-365"},
        {{0, 0, 0, 30, 11, 124, 1, 364, 0}, "2025-W01-1|2024-365"},
    };
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(IgnoreInvalidParameter);

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        char Output[32] = {0};
        size_t ExpectedLength = strlen(Cases[i].Expected);
        size_t Count = strftime(Output, sizeof(Output), "%G-W%V-%u|%Y-%j", &Cases[i].Date);
        ok(Count == ExpectedLength, "Case %u: returned %Iu characters\n", i, Count);
        ok(memcmp(Output, Cases[i].Expected, ExpectedLength + 1) == 0,
           "Case %u: got %.31s, expected %s\n", i, Output, Cases[i].Expected);
    }

    _set_thread_local_invalid_parameter_handler(Previous);
}
