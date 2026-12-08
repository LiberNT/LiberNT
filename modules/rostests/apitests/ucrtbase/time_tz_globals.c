/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate time-zone global accessor state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void CheckState(long TimeZone, int Daylight, long DstBias, const char *Standard, const char *DaylightName, const char *Name)
{
    int *DaylightPointer;
    long *DstBiasPointer;
    long *TimeZonePointer;
    char **Names;

    errno = 7;
    TimeZonePointer = __timezone();
    DaylightPointer = __daylight();
    DstBiasPointer = __dstbias();
    Names = __tzname();
    ok(TimeZonePointer != NULL && *TimeZonePointer == TimeZone, "%s timezone %ld expected %ld\n", Name, TimeZonePointer ? *TimeZonePointer : -999999L, TimeZone);
    ok(DaylightPointer != NULL && *DaylightPointer == Daylight, "%s daylight %d expected %d\n", Name, DaylightPointer ? *DaylightPointer : -1, Daylight);
    ok(DstBiasPointer != NULL && *DstBiasPointer == DstBias, "%s dstbias %ld expected %ld\n", Name, DstBiasPointer ? *DstBiasPointer : -999999L, DstBias);
    ok(Names != NULL && Names[0] != NULL && strcmp(Names[0], Standard) == 0, "%s standard name\n", Name);
    ok(Names != NULL && Names[1] != NULL && strcmp(Names[1], DaylightName) == 0, "%s daylight name\n", Name);
    ok(errno == 7, "%s errno %d expected 7\n", Name, errno);
    ok(__timezone() == TimeZonePointer, "%s timezone pointer stable\n", Name);
    ok(__daylight() == DaylightPointer, "%s daylight pointer stable\n", Name);
    ok(__dstbias() == DstBiasPointer, "%s dstbias pointer stable\n", Name);
    ok(__tzname() == Names, "%s tzname pointer stable\n", Name);
}

START_TEST(time_tz_globals)
{
    CheckState(28800, 1, -3600, "PST", "PDT", "initial");
    ok(_putenv("TZ=UTC0") == 0, "set UTC TZ\n");
    _tzset();
    CheckState(0, 0, -3600, "UTC", "", "utc");
    ok(_putenv("TZ=ABC5DEF") == 0, "set ABC TZ\n");
    _tzset();
    CheckState(18000, 1, -3600, "ABC", "DEF", "abc-dst");
    ok(_putenv("TZ=XYZ-3:30:15") == 0, "set XYZ TZ\n");
    _tzset();
    CheckState(-12615, 0, -3600, "XYZ", "", "xyz-negative");
}
