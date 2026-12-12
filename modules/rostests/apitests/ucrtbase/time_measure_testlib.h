/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared time measurement reference helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_TIME_MEASURE_TESTLIB_H
#define UCRTBASE_TIME_MEASURE_TESTLIB_H

#include <windows.h>

#define TIME_MEASURE_EPOCH_OFFSET_100NS 116444736000000000ULL

typedef struct _TIME_MEASURE_BRACKET
{
    unsigned long long Before100ns;
    unsigned long long After100ns;
} TIME_MEASURE_BRACKET;

static inline unsigned long long
TimeMeasureNow100ns(void)
{
    FILETIME FileTime;
    ULARGE_INTEGER Value;

    GetSystemTimePreciseAsFileTime(&FileTime);
    Value.LowPart = FileTime.dwLowDateTime;
    Value.HighPart = FileTime.dwHighDateTime;
    return Value.QuadPart;
}

static inline void
TimeMeasureBegin(TIME_MEASURE_BRACKET *Bracket)
{
    Bracket->Before100ns = TimeMeasureNow100ns();
    Bracket->After100ns = Bracket->Before100ns;
}

static inline void
TimeMeasureEnd(TIME_MEASURE_BRACKET *Bracket)
{
    Bracket->After100ns = TimeMeasureNow100ns();
}

static inline unsigned long long
TimeMeasureUnixSeconds100ns(unsigned long long Value100ns)
{
    return (Value100ns - TIME_MEASURE_EPOCH_OFFSET_100NS) / 10000000ULL;
}

static inline unsigned long long
TimeMeasureUnixMilliseconds100ns(unsigned long long Value100ns)
{
    return (Value100ns - TIME_MEASURE_EPOCH_OFFSET_100NS) / 10000ULL;
}


static inline int
TimeMeasureSecondsInBracket(unsigned long long Value, const TIME_MEASURE_BRACKET *Bracket)
{
    unsigned long long Before = TimeMeasureUnixSeconds100ns(Bracket->Before100ns);
    unsigned long long After = TimeMeasureUnixSeconds100ns(Bracket->After100ns);

    return Value + 1 >= Before && Value <= After + 1;
}

static inline int
TimeMeasureMillisecondsInBracket(unsigned long long Value, const TIME_MEASURE_BRACKET *Bracket)
{
    unsigned long long Before = TimeMeasureUnixMilliseconds100ns(Bracket->Before100ns);
    unsigned long long After = TimeMeasureUnixMilliseconds100ns(Bracket->After100ns);

    return Value + 1 >= Before && Value <= After + 1;
}

static inline int
TimeMeasureDiscontinuous(const TIME_MEASURE_BRACKET *Bracket)
{
    return Bracket->After100ns < Bracket->Before100ns;
}

static inline void
TimeMeasureCheckSeconds(unsigned long long Value, const TIME_MEASURE_BRACKET *Bracket, const char *Label)
{
    if (TimeMeasureDiscontinuous(Bracket))
        skip("%s wall-clock reference stepped backward\n", Label);
    else
        ok(TimeMeasureSecondsInBracket(Value, Bracket),
           "%s outside reference bracket %llu\n", Label, Value);
}

static inline void
TimeMeasureCheckMilliseconds(unsigned long long Value, const TIME_MEASURE_BRACKET *Bracket, const char *Label)
{
    if (TimeMeasureDiscontinuous(Bracket))
        skip("%s wall-clock reference stepped backward\n", Label);
    else
        ok(TimeMeasureMillisecondsInBracket(Value, Bracket),
           "%s outside reference bracket %llu\n", Label, Value);
}


#endif
