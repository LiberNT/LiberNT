/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _tzset takes the zone names whole from TZ and from the system, and stays inside a short TZ
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <hostcheck.h>
#include <string.h>

#define TIME_LOCK 11

/* What the C runtime exports from dll/win32/msvcrt/time.c */
extern int MSVCRT___daylight, MSVCRT___timezone, MSVCRT__dstbias;
extern char *MSVCRT__tzname[2];
void _tzset(void);

static int Locks;
static TIME_ZONE_INFORMATION SystemZone;
static char Variable[64];
static BOOL HaveVariable;

char *getenv(const char *Name)
{
    HOST_CHECK(!strcmp(Name, "TZ"));
    return HaveVariable ? Variable : NULL;
}

void _lock(int Lock)
{
    HOST_CHECK(Lock == TIME_LOCK);
    Locks++;
}

void _unlock(int Lock)
{
    HOST_CHECK(Lock == TIME_LOCK);
    Locks--;
}

LPSTR WINAPI lstrcpynA(LPSTR Target, LPCSTR Source, INT Size)
{
    snprintf(Target, Size, "%s", Source);
    return Target;
}

DWORD WINAPI GetTimeZoneInformation(LPTIME_ZONE_INFORMATION Information)
{
    *Information = SystemZone;
    return TIME_ZONE_ID_STANDARD;
}

INT WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWCH Source, INT Length, LPSTR Target, INT Size, LPCCH Default,
                               LPBOOL Lost)
{
    int i;

    HOST_CHECK(Page == CP_ACP && Length == -1 && Size == 64);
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

static void CheckVariable(const char *Value, const char *Standard, const char *Summer, int Zone, BOOL Daylight)
{
    /* What stands behind the value looks like the rest of one */
    memset(Variable, '7', sizeof(Variable) - 1);
    strcpy(Variable, Value);
    HaveVariable = TRUE;
    strcpy(MSVCRT__tzname[0], "old standard");
    strcpy(MSVCRT__tzname[1], "old summer");
    _tzset();
    HOST_CHECK_MSG(!strcmp(MSVCRT__tzname[0], Standard), "%s gives '%s'", Value, MSVCRT__tzname[0]);
    HOST_CHECK_MSG(!strcmp(MSVCRT__tzname[1], Summer), "%s gives '%s'", Value, MSVCRT__tzname[1]);
    HOST_CHECK_MSG(MSVCRT___timezone == Zone, "%s gives %d", Value, MSVCRT___timezone);
    HOST_CHECK_MSG(!!MSVCRT___daylight == Daylight, "%s gives %d", Value, MSVCRT___daylight);
    HOST_CHECK(!Locks);
}

static void CheckSystem(const WCHAR *Standard, const WCHAR *Summer, const char *StandardName, const char *SummerName)
{
    HaveVariable = FALSE;
    memset(&SystemZone, 0, sizeof(SystemZone));
    SystemZone.Bias = -60;
    SystemZone.DaylightBias = -60;
    SystemZone.StandardDate.wMonth = 10;
    SystemZone.DaylightDate.wMonth = 3;
    memcpy(SystemZone.StandardName, Standard, 6 * sizeof(WCHAR));
    memcpy(SystemZone.DaylightName, Summer, 6 * sizeof(WCHAR));
    strcpy(MSVCRT__tzname[0], "old standard");
    strcpy(MSVCRT__tzname[1], "old summer");
    _tzset();
    HOST_CHECK_MSG(!strcmp(MSVCRT__tzname[0], StandardName), "the standard name is '%s'", MSVCRT__tzname[0]);
    HOST_CHECK_MSG(!strcmp(MSVCRT__tzname[1], SummerName), "the summer name is '%s'", MSVCRT__tzname[1]);
    HOST_CHECK(MSVCRT___timezone == -3600);
    HOST_CHECK(MSVCRT__dstbias == -3600);
    HOST_CHECK(MSVCRT___daylight == 1);
    HOST_CHECK(!Locks);
}

int main(void)
{
    static const WCHAR Winter[6] = { 'W', 'i', 'n', 't' };
    static const WCHAR Summer[6] = { 'S', 'u', 'm', 'm' };
    static const WCHAR Foreign[6] = { 0x0E01, 0x65E5, 0x05D0 };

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
