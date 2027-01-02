/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Time zone names and offsets that _tzset takes from TZ and from the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>
#include <ndk/rtlfuncs.h>
#include <stdlib.h>
#include <string.h>

#ifndef SE_TIME_ZONE_PRIVILEGE
#define SE_TIME_ZONE_PRIVILEGE 34
#endif

typedef void (__cdecl *PTZSET)(void);
typedef int (__cdecl *PPUTENV)(const char *);

static PTZSET TzSet;
static PPUTENV PutEnv;
static char **Names;
static long *Zone;
static long *Bias;
static int *Daylight;

static const struct
{
    const char *Value;
    const char *Standard;
    const char *Summer;
    long Zone;
    BOOL Daylight;
} Variables[] =
{
    { "TZ=PST8PDT", "PST", "PDT", 28800, TRUE },
    { "TZ=EST5", "EST", "", 18000, FALSE },
    { "TZ=CET-1CEST", "CET", "CES", -3600, TRUE },
    { "TZ=IST-5:30", "IST", "", -19800, FALSE },
    { "TZ=ABC+3:15:20DEF", "ABC", "DEF", 11720, TRUE },
    { "TZ=ABC", "ABC", "", 0, FALSE },
    { "TZ=AB", "AB", "", 0, FALSE },
    { "TZ=A", "A", "", 0, FALSE },
};

static void Test_Variable(void)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Variables); i++)
    {
        strcpy(Names[0], "old standard");
        strcpy(Names[1], "old summer");
        PutEnv(Variables[i].Value);
        TzSet();
        ok(!strcmp(Names[0], Variables[i].Standard), "%s: standard name '%s'\n", Variables[i].Value, Names[0]);
        ok(!strcmp(Names[1], Variables[i].Summer), "%s: summer name '%s'\n", Variables[i].Value, Names[1]);
        ok(*Zone == Variables[i].Zone, "%s: zone %ld\n", Variables[i].Value, *Zone);
        ok(!!*Daylight == Variables[i].Daylight, "%s: daylight %d\n", Variables[i].Value, *Daylight);
    }
    PutEnv("TZ=");
}

static void Test_System(const WCHAR *Standard, const WCHAR *Summer, const char *StandardName, const char *SummerName)
{
    TIME_ZONE_INFORMATION Information = { 0 };

    Information.Bias = -60;
    Information.DaylightBias = -60;
    Information.StandardDate.wMonth = 10;
    Information.StandardDate.wDay = 5;
    Information.StandardDate.wHour = 3;
    Information.DaylightDate.wMonth = 3;
    Information.DaylightDate.wDay = 5;
    Information.DaylightDate.wHour = 2;
    wcscpy(Information.StandardName, Standard);
    wcscpy(Information.DaylightName, Summer);
    if (!SetTimeZoneInformation(&Information))
    {
        skip("The time zone cannot be set, error %lu\n", GetLastError());
        return;
    }
    strcpy(Names[0], "old standard");
    strcpy(Names[1], "old summer");
    TzSet();
    ok(!strcmp(Names[0], StandardName), "%ls, %ls: standard name '%s'\n", Standard, Summer, Names[0]);
    ok(!strcmp(Names[1], SummerName), "%ls, %ls: summer name '%s'\n", Standard, Summer, Names[1]);
    ok(*Zone == -3600, "zone %ld\n", *Zone);
    ok(*Bias == -3600, "bias %ld\n", *Bias);
    ok(*Daylight == 1, "daylight %d\n", *Daylight);
}

static VOID
Test_Systems(VOID)
{
    static const WCHAR Foreign[] = { 0x0E01, 0x65E5, 0x05D0, 0 };
    DYNAMIC_TIME_ZONE_INFORMATION Saved;
    BOOL Lost = FALSE;
    char Buffer[32];

    if (GetDynamicTimeZoneInformation(&Saved) == TIME_ZONE_ID_INVALID)
    {
        skip("The time zone cannot be read\n");
        return;
    }
    Test_System(L"Winter time", L"Summer time", "Winter time", "Summer time");
    if (WideCharToMultiByte(CP_ACP, 0, Foreign, -1, Buffer, sizeof(Buffer), NULL, &Lost) && !Lost)
    {
        skip("The code page has every character\n");
    }
    else
    {
        Test_System(L"Winter time", Foreign, "Winter time", "");
        Test_System(Foreign, L"Summer time", "", "Summer time");
        Test_System(Foreign, Foreign, "", "");
    }
    ok(SetDynamicTimeZoneInformation(&Saved), "The time zone is not restored, error %lu\n", GetLastError());
}

START_TEST(TimeZoneNames)
{
    HMODULE Crt = GetModuleHandleW(L"msvcrt.dll");
    BOOLEAN Enabled, Ignored;
    NTSTATUS Status;

    TzSet = (PTZSET)GetProcAddress(Crt, "_tzset");
    PutEnv = (PPUTENV)GetProcAddress(Crt, "_putenv");
    Names = (char **)GetProcAddress(Crt, "_tzname");
    Zone = (long *)GetProcAddress(Crt, "_timezone");
    Bias = (long *)GetProcAddress(Crt, "_dstbias");
    Daylight = (int *)GetProcAddress(Crt, "_daylight");
    ok(TzSet && PutEnv && Names && Zone && Bias && Daylight, "An export is missing\n");
    if (!TzSet || !PutEnv || !Names || !Zone || !Bias || !Daylight)
        return;

    Test_Variable();

    Status = RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("The time zone may not be changed, status 0x%lx\n", Status);
        return;
    }
    Test_Systems();
    Status = RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, Enabled, FALSE, &Ignored);
    ok(NT_SUCCESS(Status), "The privilege is not restored, status 0x%lx\n", Status);
}
