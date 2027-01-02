#include "precomp.h"

NTSYSAPI BOOLEAN NTAPI RtlTimeToSecondsSince1980(PLARGE_INTEGER Time, PULONG ElapsedSeconds);

START_TEST(RtlTimeToSecondsSince1980)
{
    static const LONGLONG Epoch = 119600064000000000LL;
    static const struct
    {
        LONGLONG Offset;
        ULONG Seconds;
        BOOLEAN Success;
    } Cases[] =
    {
        {-10000000LL, 0xdeadbeef, FALSE},
        {-1LL, 0xdeadbeef, FALSE},
        {0LL, 0u, TRUE},
        {9999999LL, 0u, TRUE},
        {10000000LL, 1u, TRUE},
        {864000000000LL, 86400u, TRUE},
        {21474836480000000LL, 0x80000000u, TRUE},
        {42949672940000000LL, 0xfffffffeu, TRUE},
        {42949672950000000LL, 0xffffffffu, TRUE},
        {42949672959999999LL, 0xffffffffu, TRUE},
        {42949672960000000LL, 0xdeadbeef, FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;
        ULONG ElapsedSeconds = 0xdeadbeef;
        BOOLEAN Success;

        Time.QuadPart = Epoch + Cases[Index].Offset;
        Success = RtlTimeToSecondsSince1980(&Time, &ElapsedSeconds);
        ok(Success == Cases[Index].Success && ElapsedSeconds == Cases[Index].Seconds,
           "Case %u: expected %u and %#lx seconds, got %u and %#lx seconds\n",
           Index, (unsigned int)Cases[Index].Success, Cases[Index].Seconds,
           (unsigned int)Success, ElapsedSeconds);
    }
}

NTSYSAPI BOOLEAN NTAPI RtlTimeToSecondsSince1970(PLARGE_INTEGER Time, PULONG ElapsedSeconds);

START_TEST(RtlTimeToSecondsSince1970)
{
    static const LONGLONG Epoch = 116444736000000000LL;
    static const struct
    {
        LONGLONG Offset;
        ULONG Seconds;
        BOOLEAN Success;
    } Cases[] =
    {
        {-10000000LL, 0xdeadbeef, FALSE},
        {-1LL, 0xdeadbeef, FALSE},
        {0LL, 0u, TRUE},
        {9999999LL, 0u, TRUE},
        {10000000LL, 1u, TRUE},
        {864000000000LL, 86400u, TRUE},
        {21474836480000000LL, 0x80000000u, TRUE},
        {42949672940000000LL, 0xfffffffeu, TRUE},
        {42949672950000000LL, 0xffffffffu, TRUE},
        {42949672959999999LL, 0xffffffffu, TRUE},
        {42949672960000000LL, 0xdeadbeef, FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;
        ULONG ElapsedSeconds = 0xdeadbeef;
        BOOLEAN Success;

        Time.QuadPart = Epoch + Cases[Index].Offset;
        Success = RtlTimeToSecondsSince1970(&Time, &ElapsedSeconds);
        ok(Success == Cases[Index].Success && ElapsedSeconds == Cases[Index].Seconds,
           "Case %u: expected %u and %#lx seconds, got %u and %#lx seconds\n",
           Index, (unsigned int)Cases[Index].Success, Cases[Index].Seconds,
           (unsigned int)Success, ElapsedSeconds);
    }
}

NTSYSAPI VOID NTAPI RtlTimeToElapsedTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS TimeFields);

START_TEST(RtlTimeToElapsedTimeFields)
{
    static const struct
    {
        LONGLONG Ticks;
        SHORT Day;
        SHORT Hour;
        SHORT Minute;
        SHORT Second;
        SHORT Millisecond;
    } Cases[] =
    {
        {0, 0, 0, 0, 0, 0},
        {-10000, 0, 1193, 2, 47, 295},
        {-864000000000LL, -1, 0, 0, 0, 0},
        {9999, 0, 0, 0, 0, 0},
        {10000, 0, 0, 0, 0, 1},
        {(2 * 86400 + 3 * 3600 + 4 * 60 + 5) * 10000000LL + 69999, 2, 3, 4, 5, 6},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;
        TIME_FIELDS Fields = {-1, -1, -1, -1, -1, -1, -1, -1};

        Time.QuadPart = Cases[Index].Ticks;
        RtlTimeToElapsedTimeFields(&Time, &Fields);
        ok(Fields.Year == 0 && Fields.Month == 0 && Fields.Weekday == -1,
           "Case %u: year %d, month %d, weekday %d\n", Index, Fields.Year, Fields.Month, Fields.Weekday);
        ok(Fields.Day == Cases[Index].Day && Fields.Hour == Cases[Index].Hour &&
           Fields.Minute == Cases[Index].Minute && Fields.Second == Cases[Index].Second &&
           Fields.Milliseconds == Cases[Index].Millisecond,
           "Case %u: got %d day(s) %d:%d:%d.%d, expected %d day(s) %d:%d:%d.%d\n",
           Index, Fields.Day, Fields.Hour, Fields.Minute, Fields.Second, Fields.Milliseconds,
           Cases[Index].Day, Cases[Index].Hour, Cases[Index].Minute, Cases[Index].Second,
           Cases[Index].Millisecond);
    }
}

START_TEST(RtlTimeFieldsToTime)
{
    static const struct
    {
        TIME_FIELDS Fields;
        BOOLEAN Success;
        LONGLONG Ticks;
    } Cases[] =
    {
        {{1601, 1, 1, 0, 0, 0, 0, 6}, TRUE, 0},
        {{1601, 1, 2, 1, 2, 3, 4, 5}, TRUE, 901230040000LL},
        {{2000, 2, 29, 0, 0, 0, 0, 0}, TRUE, 125962560000000000LL},
        {{30827, 12, 31, 23, 59, 59, 999, 0}, TRUE, 9223149887999990000LL},
        {{30828, 1, 1, 0, 0, 0, 0, 0}, FALSE, -1},
        {{1900, 2, 29, 0, 0, 0, 0, 0}, FALSE, -1},
        {{1601, 13, 1, 0, 0, 0, 0, 0}, FALSE, -1},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        TIME_FIELDS Fields = Cases[Index].Fields;
        LARGE_INTEGER Time;
        BOOLEAN Success;

        Time.QuadPart = -1;
        Success = RtlTimeFieldsToTime(&Fields, &Time);
        ok(Success == Cases[Index].Success && Time.QuadPart == Cases[Index].Ticks,
           "Case %u: returned %u and %lld ticks, expected %u and %lld ticks\n",
           Index, (unsigned int)Success, Time.QuadPart, (unsigned int)Cases[Index].Success,
           Cases[Index].Ticks);
    }
}

START_TEST(RtlTimeToTimeFields)
{
    static const struct
    {
        LONGLONG Ticks;
        TIME_FIELDS Fields;
    } Cases[] =
    {
        {-1, {1601, 1, 1, 0, 0, 0, 0, 1}},
        {-10000, {1601, 1, 1, 1193, 2, 47, 295, 1}},
        {-864000000000LL, {29878, 1, 20, 0, 0, 0, 0, 0}},
        {0x7fffffffffffffffLL, {30828, 9, 14, 2, 48, 5, 477, 4}},
        {0, {1601, 1, 1, 0, 0, 0, 0, 1}},
        {125963423999999999LL, {2000, 2, 29, 23, 59, 59, 999, 2}},
        {125963424000000000LL, {2000, 3, 1, 0, 0, 0, 0, 3}},
        {133536877451279876LL, {2024, 2, 29, 13, 42, 25, 127, 4}},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        const TIME_FIELDS *Expected = &Cases[Index].Fields;
        TIME_FIELDS Actual = {0};
        LARGE_INTEGER Time;

        Time.QuadPart = Cases[Index].Ticks;
        RtlTimeToTimeFields(&Time, &Actual);
        ok(Actual.Year == Expected->Year && Actual.Month == Expected->Month &&
           Actual.Day == Expected->Day && Actual.Hour == Expected->Hour &&
           Actual.Minute == Expected->Minute && Actual.Second == Expected->Second &&
           Actual.Milliseconds == Expected->Milliseconds && Actual.Weekday == Expected->Weekday,
           "Case %u: got %04d-%02d-%02d %02d:%02d:%02d.%03d, weekday %d, "
           "expected %04d-%02d-%02d %02d:%02d:%02d.%03d, weekday %d\n",
           Index, Actual.Year, Actual.Month, Actual.Day, Actual.Hour,
           Actual.Minute, Actual.Second, Actual.Milliseconds, Actual.Weekday,
           Expected->Year, Expected->Month, Expected->Day, Expected->Hour,
           Expected->Minute, Expected->Second, Expected->Milliseconds, Expected->Weekday);
    }
}
