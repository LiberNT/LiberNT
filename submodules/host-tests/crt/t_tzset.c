/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _tzset takes the zone names whole from TZ and from the system, and stays inside a short TZ
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <string.h>

#define CDECL
#define FALSE 0
#define TRUE 1
#define CP_ACP 0
#define TIME_ZONE_ID_INVALID 0xffffffffu
#define _TIME_LOCK 11

typedef int BOOL;
typedef unsigned short TESTCHAR;
typedef struct { unsigned short wYear, wMonth; } TESTDATE;
typedef struct
{
    int Bias;
    TESTCHAR StandardName[32];
    TESTDATE StandardDate;
    int StandardBias;
    TESTCHAR DaylightName[32];
    TESTDATE DaylightDate;
    int DaylightBias;
} TIME_ZONE_INFORMATION;

static int MSVCRT___daylight, MSVCRT___timezone, MSVCRT__dstbias, Locks;
static char tzname_std[64], tzname_dst[64];
static char *MSVCRT__tzname[2] = { tzname_std, tzname_dst };
static TIME_ZONE_INFORMATION tzi, SystemZone;
static char Variable[64];
static BOOL HaveVariable;

static char *TestGetEnv(const char *Name)
{
    HOST_CHECK(!strcmp(Name, "TZ"));
    return HaveVariable ? Variable : NULL;
}

static void _lock(int Lock)
{
    HOST_CHECK(Lock == _TIME_LOCK);
    Locks++;
}

static void _unlock(int Lock)
{
    HOST_CHECK(Lock == _TIME_LOCK);
    Locks--;
}

static char *lstrcpynA(char *Target, const char *Source, int Size)
{
    snprintf(Target, Size, "%s", Source);
    return Target;
}

static unsigned int GetTimeZoneInformation(TIME_ZONE_INFORMATION *Information)
{
    *Information = SystemZone;
    return 1;
}

static int WideCharToMultiByte(unsigned int Page, unsigned int Flags, const TESTCHAR *Source, int Length,
                               char *Target, int Size, const char *Default, BOOL *Lost)
{
    int i;

    (void)Page, (void)Flags, (void)Length, (void)Default;
    *Lost = FALSE;
    for (i = 0; i < Size; i++)
    {
        Target[i] = Source[i] < 0x80 ? (char)Source[i] : '?';
        *Lost |= Source[i] >= 0x80;
        if (!Source[i])
            return i + 1;
    }
    return 0;
}

#define getenv TestGetEnv
#include "crt_tzset.h"

static void CheckVariable(const char *Value, const char *Standard, const char *Summer, int Zone, BOOL Daylight)
{
    /* What stands behind the value looks like the rest of one */
    memset(Variable, '7', sizeof(Variable) - 1);
    strcpy(Variable, Value);
    HaveVariable = TRUE;
    strcpy(tzname_std, "old standard");
    strcpy(tzname_dst, "old summer");
    _tzset();
    HOST_CHECK_MSG(!strcmp(tzname_std, Standard), "%s gives '%s'", Value, tzname_std);
    HOST_CHECK_MSG(!strcmp(tzname_dst, Summer), "%s gives '%s'", Value, tzname_dst);
    HOST_CHECK_MSG(MSVCRT___timezone == Zone, "%s gives %d", Value, MSVCRT___timezone);
    HOST_CHECK_MSG(!!MSVCRT___daylight == Daylight, "%s gives %d", Value, MSVCRT___daylight);
    HOST_CHECK(!Locks);
}

static void CheckSystem(const TESTCHAR *Standard, const TESTCHAR *Summer, const char *StandardName, const char *SummerName)
{
    HaveVariable = FALSE;
    memset(&SystemZone, 0, sizeof(SystemZone));
    SystemZone.Bias = -60;
    SystemZone.DaylightBias = -60;
    SystemZone.StandardDate.wMonth = 10;
    SystemZone.DaylightDate.wMonth = 3;
    memcpy(SystemZone.StandardName, Standard, 6 * sizeof(TESTCHAR));
    memcpy(SystemZone.DaylightName, Summer, 6 * sizeof(TESTCHAR));
    strcpy(tzname_std, "old standard");
    strcpy(tzname_dst, "old summer");
    _tzset();
    HOST_CHECK_MSG(!strcmp(tzname_std, StandardName), "the standard name is '%s'", tzname_std);
    HOST_CHECK_MSG(!strcmp(tzname_dst, SummerName), "the summer name is '%s'", tzname_dst);
    HOST_CHECK(MSVCRT___timezone == -3600);
    HOST_CHECK(MSVCRT__dstbias == -3600);
    HOST_CHECK(MSVCRT___daylight == 1);
    HOST_CHECK(!Locks);
}

int main(void)
{
    static const TESTCHAR Winter[6] = { 'W', 'i', 'n', 't' };
    static const TESTCHAR Summer[6] = { 'S', 'u', 'm', 'm' };
    static const TESTCHAR Foreign[6] = { 0x0E01, 0x65E5, 0x05D0 };

    CheckVariable("PST8PDT", "PST", "PDT", 28800, TRUE);
    CheckVariable("EST5", "EST", "", 18000, FALSE);
    CheckVariable("CET-1CEST", "CET", "CES", -3600, TRUE);
    CheckVariable("IST-5:30", "IST", "", -19800, FALSE);
    CheckVariable("ABC+3:15:20DEF", "ABC", "DEF", 11720, TRUE);
    CheckVariable("ABC", "ABC", "", 0, FALSE);
    CheckVariable("AB", "AB", "", 0, FALSE);
    CheckVariable("A", "A", "", 0, FALSE);
    CheckSystem(Winter, Summer, "Wint", "Summ");
    CheckSystem(Winter, Foreign, "Wint", "");
    CheckSystem(Foreign, Summer, "", "Summ");
    CheckSystem(Foreign, Foreign, "", "");
    return HOST_CHECK_DONE();
}
