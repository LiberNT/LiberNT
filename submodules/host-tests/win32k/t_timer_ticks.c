/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window timer fires on a tick of the clock, never before its time and never a whole tick after it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <ntifs.h>
#undef KeQueryInterruptTime
#undef KeQueryInterruptTimePrecise
static ULONGLONG Clock;
#define KeQueryInterruptTime() Clock
#define KeQueryInterruptTimePrecise(Performance) (*(Performance) = Clock)
#include "subsystems/win/win32k/win32kfull/message.c"
#include <hostrt.h>

#define MILLISECOND 10000ULL

BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }

/* A thread sleeps until a timer fires that its wait can take, and never wakes for one that stays in the queue */
static VOID TestDelay(ULONGLONG Start)
{
    W32K_QUEUE Queue = { 0 };
    W32K_TIMER Late = { 0 }, Soon = { 0 };
    W32K_MESSAGE_FILTER Filter = { 0 };

    Clock = Start;
    InitializeListHead(&Queue.Timers);
    HOST_CHECK(W32kNextTimerDelay(&Queue, NULL) == -1);
    Soon.Message = WM_TIMER;
    Soon.Due = Start - 1;
    Late.Message = WM_SYSTIMER;
    Late.Due = Start + 50 * MILLISECOND;
    InsertTailList(&Queue.Timers, &Soon.Link);
    InsertTailList(&Queue.Timers, &Late.Link);
    HOST_CHECK(W32kNextTimerDelay(&Queue, NULL) == 1);
    Queue.WakeBits = QS_TIMER;
    HOST_CHECK(W32kNextTimerDelay(&Queue, NULL) == (LONGLONG)(50 * MILLISECOND));
    Filter.First = Filter.Last = WM_TIMER;
    HOST_CHECK(W32kNextTimerDelay(&Queue, &Filter) == 1);
    Filter.First = Filter.Last = WM_SYSTIMER;
    HOST_CHECK(W32kNextTimerDelay(&Queue, &Filter) == (LONGLONG)(50 * MILLISECOND));
    Filter.First = Filter.Last = WM_USER;
    HOST_CHECK(W32kNextTimerDelay(&Queue, &Filter) == -1);
}

int main(void)
{
    static const ULONG Rates[] = { W32K_USER_TIMER_MINIMUM, 15, 16, 31, 32, 50, 1000, W32K_USER_TIMER_MAXIMUM };
    static const ULONGLONG Phases[] = { 0, 1, MILLISECOND, 9 * MILLISECOND, W32K_USER_TIMER_TICK - 1 };
    const ULONGLONG Start = 1000ULL * W32K_USER_TIMER_TICK;
    W32K_QUEUE Queue = { 0 };
    W32K_TIMER Timer = { 0 };
    ULONG Rate, Phase, Fired;
    ULONGLONG Due, First = 0;

    HOST_CHECK(W32K_USER_TIMER_TICK == 156250);
    for (Rate = 0; Rate < RTL_NUMBER_OF(Rates); Rate++)
        for (Phase = 0; Phase < RTL_NUMBER_OF(Phases); Phase++)
        {
            Clock = Start + Phases[Phase];
            Due = W32kTimerDue(Rates[Rate]);
            HOST_CHECK_MSG(Due % W32K_USER_TIMER_TICK == 0, "rate %u, phase %u: not on a tick", Rates[Rate], Phase);
            HOST_CHECK_MSG(Due >= Start + Rates[Rate] * MILLISECOND, "rate %u, phase %u: early", Rates[Rate], Phase);
            HOST_CHECK_MSG(Due < Start + Rates[Rate] * MILLISECOND + W32K_USER_TIMER_TICK, "rate %u, phase %u: late", Rates[Rate], Phase);
            if (Phase == 0)
                First = Due;
            HOST_CHECK_MSG(Due == First, "rate %u: the phase %u inside a tick changes the time", Rates[Rate], Phase);
        }

    /* A program that works for 10 ms each time a 10 ms timer fires still finds its queue empty in between */
    InitializeListHead(&Queue.Timers);
    Clock = Start;
    Timer.Rate = 10;
    Timer.Due = W32kTimerDue(Timer.Rate);
    InsertTailList(&Queue.Timers, &Timer.Link);
    for (Fired = 0; Fired < 64; Fired++)
    {
        Clock = Timer.Due;
        HOST_CHECK_MSG(W32kTimerExpired(&Queue, Clock), "timer %u does not fire", Fired);
        Timer.Due = W32kTimerDue(Timer.Rate);
        Clock += 10 * MILLISECOND;
        HOST_CHECK_MSG(!W32kTimerExpired(&Queue, Clock), "timer %u is due again as soon as its work is done", Fired + 1);
    }
    TestDelay(Start);
    return HOST_CHECK_DONE();
}
