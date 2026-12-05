/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check fixed-width narrow and wide asctime output
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

START_TEST(asctime_s)
{
    const struct tm Input = {58, 59, 23, 29, 1, 100, 2, 59, 0};
    const char Expected[] = "Tue Feb 29 23:59:58 2000\n";
    const wchar_t ExpectedWide[] = L"Tue Feb 29 23:59:58 2000\n";
    char Output[_countof(Expected) + 1];
    wchar_t OutputWide[_countof(ExpectedWide) + 1];
    Output[_countof(Expected)] = '#';
    OutputWide[_countof(ExpectedWide)] = L'#';

    errno_t Status = asctime_s(Output, _countof(Expected), &Input);
    ok(Status == 0, "asctime_s returned %d\n", Status);
    if (Status == 0)
        ok(memcmp(Output, Expected, sizeof(Expected)) == 0, "asctime_s produced the wrong date string\n");
    ok(Output[_countof(Expected)] == '#', "asctime_s changed the adjacent sentinel\n");

    Status = _wasctime_s(OutputWide, _countof(ExpectedWide), &Input);
    ok(Status == 0, "_wasctime_s returned %d\n", Status);
    if (Status == 0)
        ok(memcmp(OutputWide, ExpectedWide, sizeof(ExpectedWide)) == 0, "_wasctime_s produced the wrong date string\n");
    ok(OutputWide[_countof(ExpectedWide)] == L'#', "_wasctime_s changed the adjacent sentinel\n");
}
