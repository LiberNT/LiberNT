/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DwmFlush waits for a slow compositor and gives up on a stuck one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include "../../../../subsystems/win/win32k/user/ntuser/flushwait.h"

START_TEST(flush_wait)
{
    DWM_FLUSH_CLOCK Clock;
    ULONGLONG Now;

    /* Frame 10 is being drawn when the caller asks for frame 11 */
    DwmFlushClockStart(&Clock, 11, 9, 0);
    ok(!DwmFlushClockExpired(&Clock, 10, 9, DWM_FLUSH_WAIT - 1), "The wait ended before its time\n");
    ok(!DwmFlushClockExpired(&Clock, 10, 9, DWM_FLUSH_WAIT), "The wait ended while the compositor was drawing\n");
    ok(!DwmFlushClockExpired(&Clock, 10, 10, 2 * DWM_FLUSH_WAIT), "The wait ended as the frame before was presented\n");
    ok(!DwmFlushClockExpired(&Clock, 11, 10, 3 * DWM_FLUSH_WAIT), "The wait ended while the awaited frame was drawn\n");
    ok(!DwmFlushClockExpired(&Clock, 11, 11, 3 * DWM_FLUSH_WAIT + 1), "The wait ended as the awaited frame came\n");
    ok(DwmFlushClockExpired(&Clock, 12, 11, 4 * DWM_FLUSH_WAIT + 1),
       "The wait goes on after the awaited frame left its windows out\n");

    /* A compositor that fetches no frame is stuck */
    DwmFlushClockStart(&Clock, 11, 10, 0);
    ok(!DwmFlushClockExpired(&Clock, 10, 10, DWM_FLUSH_WAIT - 1), "The wait for an idle compositor ended too early\n");
    ok(DwmFlushClockExpired(&Clock, 10, 10, DWM_FLUSH_WAIT), "The wait for a stuck compositor goes on\n");

    /* A compositor that never finishes the frame it draws is stuck too */
    DwmFlushClockStart(&Clock, 11, 9, 0);
    for (Now = DWM_FLUSH_WAIT; Now < 6 * DWM_FLUSH_WAIT; Now += DWM_FLUSH_WAIT)
        ok(!DwmFlushClockExpired(&Clock, 10, 9, Now), "The wait ended after %I64u of drawing\n", Now);
    ok(Clock.Deadline == 6 * DWM_FLUSH_WAIT, "The wait goes on until %I64u\n", Clock.Deadline);
    ok(DwmFlushClockExpired(&Clock, 10, 9, 6 * DWM_FLUSH_WAIT), "The wait for a frame that never ends goes on\n");

    /* Each presented frame gives the next one its full time */
    DwmFlushClockStart(&Clock, 11, 9, 0);
    ok(!DwmFlushClockExpired(&Clock, 11, 10, 5 * DWM_FLUSH_WAIT), "The wait ended as the frame before was presented\n");
    ok(!DwmFlushClockExpired(&Clock, 11, 10, 10 * DWM_FLUSH_WAIT), "The wait ended while the awaited frame was drawn\n");
    ok(DwmFlushClockExpired(&Clock, 11, 10, 11 * DWM_FLUSH_WAIT), "The wait for an awaited frame that never ends goes on\n");

    /* Other frames do not stretch the wait once the awaited one was presented */
    DwmFlushClockStart(&Clock, 11, 11, 0);
    ok(!DwmFlushClockExpired(&Clock, 12, 12, DWM_FLUSH_WAIT - 1), "The wait ended before its time\n");
    ok(DwmFlushClockExpired(&Clock, 14, 13, DWM_FLUSH_WAIT), "Later frames stretched the wait\n");
}
