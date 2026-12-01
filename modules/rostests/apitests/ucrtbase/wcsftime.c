/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover exact-fit wide time formatting
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

START_TEST(wcsftime)
{
    const struct tm Input = {58, 59, 23, 29, 1, 100, 2, 59, 0};
    const wchar_t Format[] = L"%Y-%m-%dT%H:%M:%S";
    const wchar_t Expected[] = L"2000-02-29T23:59:58";
    wchar_t Output[_countof(Expected) + 1];
    Output[_countof(Expected)] = L'#';

    size_t Count = wcsftime(Output, _countof(Expected), Format, &Input);
    ok(Count == _countof(Expected) - 1, "Exact-fit buffer returned %Iu\n", Count);
    if (Count == _countof(Expected) - 1)
        ok(memcmp(Output, Expected, sizeof(Expected)) == 0, "Exact-fit buffer contained the wrong date string\n");
    ok(Output[_countof(Expected)] == L'#', "Exact-fit formatting changed the adjacent sentinel\n");

    Output[_countof(Expected) - 1] = L'#';
    Count = wcsftime(Output, _countof(Expected) - 1, Format, &Input);
    ok(Count == 0, "One-element-short buffer returned %Iu\n", Count);
    ok(Output[_countof(Expected) - 1] == L'#', "Short-buffer formatting changed the adjacent sentinel\n");
}
