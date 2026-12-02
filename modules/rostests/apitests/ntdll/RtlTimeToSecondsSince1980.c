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
        {-10000000LL, 0u, FALSE},
        {0LL, 0u, TRUE},
        {9999999LL, 0u, TRUE},
        {10000000LL, 1u, TRUE},
        {864000000000LL, 86400u, TRUE},
        {21474836480000000LL, 0x80000000u, TRUE},
        {42949672940000000LL, 0xfffffffeu, TRUE},
        {42949672950000000LL, 0xffffffffu, TRUE},
        {42949672959999999LL, 0xffffffffu, TRUE},
        {42949672960000000LL, 0u, FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;
        ULONG ElapsedSeconds = 0xdeadbeef;
        BOOLEAN Success;

        Time.QuadPart = Epoch + Cases[Index].Offset;
        Success = RtlTimeToSecondsSince1980(&Time, &ElapsedSeconds);
        ok(Success == Cases[Index].Success && (!Success || ElapsedSeconds == Cases[Index].Seconds),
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
        {-10000000LL, 0u, FALSE},
        {0LL, 0u, TRUE},
        {9999999LL, 0u, TRUE},
        {10000000LL, 1u, TRUE},
        {864000000000LL, 86400u, TRUE},
        {21474836480000000LL, 0x80000000u, TRUE},
        {42949672940000000LL, 0xfffffffeu, TRUE},
        {42949672950000000LL, 0xffffffffu, TRUE},
        {42949672959999999LL, 0xffffffffu, TRUE},
        {42949672960000000LL, 0u, FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        LARGE_INTEGER Time;
        ULONG ElapsedSeconds = 0xdeadbeef;
        BOOLEAN Success;

        Time.QuadPart = Epoch + Cases[Index].Offset;
        Success = RtlTimeToSecondsSince1970(&Time, &ElapsedSeconds);
        ok(Success == Cases[Index].Success && (!Success || ElapsedSeconds == Cases[Index].Seconds),
           "Case %u: expected %u and %#lx seconds, got %u and %#lx seconds\n",
           Index, (unsigned int)Cases[Index].Success, Cases[Index].Seconds,
           (unsigned int)Success, ElapsedSeconds);
    }
}
