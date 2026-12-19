#include "precomp.h"

NTSYSAPI VOID NTAPI RtlSecondsSince1980ToTime(ULONG ElapsedSeconds, PLARGE_INTEGER Time);

START_TEST(RtlSecondsSince1980ToTime)
{
    static const struct
    {
        ULONG Seconds;
        LONGLONG Time;
    } Cases[] =
    {
        {0u, 119600064000000000LL},
        {1u, 119600064010000000LL},
        {59u, 119600064590000000LL},
        {60u, 119600064600000000LL},
        {86400u, 119600928000000000LL},
        {315619200u, 122756256000000000LL},
        {0x7fffffffu, 141074900470000000LL},
        {0x80000000u, 141074900480000000LL},
        {0xfffffffeu, 162549736940000000LL},
        {0xffffffffu, 162549736950000000LL},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;

        Time.QuadPart = -1;
        RtlSecondsSince1980ToTime(Cases[Index].Seconds, &Time);
        ok(Time.QuadPart == Cases[Index].Time,
           "Case %u for %#lx seconds: expected %I64d, got %I64d\n",
           Index, Cases[Index].Seconds, Cases[Index].Time, Time.QuadPart);
    }
}

NTSYSAPI VOID NTAPI RtlSecondsSince1970ToTime(ULONG ElapsedSeconds, PLARGE_INTEGER Time);

START_TEST(RtlSecondsSince1970ToTime)
{
    static const struct
    {
        ULONG Seconds;
        LONGLONG Time;
    } Cases[] =
    {
        {0u, 116444736000000000LL},
        {1u, 116444736010000000LL},
        {59u, 116444736590000000LL},
        {60u, 116444736600000000LL},
        {86400u, 116445600000000000LL},
        {315619200u, 119600928000000000LL},
        {0x7fffffffu, 137919572470000000LL},
        {0x80000000u, 137919572480000000LL},
        {0xfffffffeu, 159394408940000000LL},
        {0xffffffffu, 159394408950000000LL},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;

        Time.QuadPart = -1;
        RtlSecondsSince1970ToTime(Cases[Index].Seconds, &Time);
        ok(Time.QuadPart == Cases[Index].Time,
           "Case %u for %#lx seconds: expected %I64d, got %I64d\n",
           Index, Cases[Index].Seconds, Cases[Index].Time, Time.QuadPart);
    }
}
