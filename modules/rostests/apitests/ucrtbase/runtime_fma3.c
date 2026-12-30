/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows-11-pinned FMA3 runtime switch behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(runtime_fma3)
{
#ifdef _M_X64
    static const int Flags[] = { 0, 1, 2, -1, 0x7fffffff, -2147483647 - 1 };
    int Initial;
    int Available;
    int Result;
    int Error;
    size_t i;

    errno = 7;
    Initial = _get_FMA3_enable();
    Error = errno;
    ok(Initial == 0 || Initial == 1, "initial state %d\n", Initial);
    ok(Error == 7, "initial errno %d\n", Error);
    Available = Initial;

    for (i = 0; i < sizeof(Flags) / sizeof(Flags[0]); i++)
    {
        int Expected = Flags[i] == 0 ? 0 : Available;

        errno = 7;
        Result = _set_FMA3_enable(Flags[i]);
        Error = errno;
        ok(Result == Expected, "set %d returned %d expected %d\n", Flags[i], Result, Expected);
        ok(Error == 7, "set %d errno %d\n", Flags[i], Error);

        errno = 7;
        Result = _get_FMA3_enable();
        Error = errno;
        ok(Result == Expected, "get after %d returned %d expected %d\n", Flags[i], Result, Expected);
        ok(Error == 7, "get after %d errno %d\n", Flags[i], Error);
    }

    _set_FMA3_enable(Initial);
    errno = 7;
    Result = _get_FMA3_enable();
    Error = errno;
    ok(Result == Initial, "restored state %d expected %d\n", Result, Initial);
    ok(Error == 7, "restore errno %d\n", Error);
#endif
}
