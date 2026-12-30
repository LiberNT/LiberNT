/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A filter that continues the same __try block more than once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <pseh/pseh2.h>

static int CountAndContinue(int *Count)
{
    volatile char Buffer[512];
    int i;

    for (i = 0; i < (int)sizeof(Buffer); i++)
        Buffer[i] = (char)i;

    *Count += Buffer[1];
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void RaiseRepeatedly(int Raises)
{
    static int Count;
    volatile BOOL Finished = FALSE, Handled = FALSE;
    int i;

    Count = 0;

    _SEH2_TRY
    {
        for (i = 0; i < Raises; i++)
            RaiseException(0xE00DEAD0, 0, 0, NULL);
        Finished = TRUE;
    }
    _SEH2_EXCEPT(CountAndContinue(&Count))
    {
        Handled = TRUE;
    }
    _SEH2_END;

    ok(Finished, "%d raises: the block did not finish\n", Raises);
    ok(!Handled, "%d raises: the handler ran\n", Raises);
    ok(Count == Raises, "%d raises: the filter ran %d times\n", Raises, Count);
}

#ifdef __cplusplus
START_TEST(pseh_repeat_cpp)
#else
START_TEST(pseh_repeat)
#endif
{
    static const int Raises[] = { 0, 1, 2, 4, 16 };
    UINT i;

    for (i = 0; i < _countof(Raises); i++)
        RaiseRepeatedly(Raises[i]);
}
