/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate time-zone global accessor state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>
#include "time_tz_testlib.h"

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

static void CheckInitialStateInChild(void)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH * 2];
    STARTUPINFOA Startup;
    PROCESS_INFORMATION Process;
    DWORD Length;
    DWORD Wait = WAIT_FAILED;
    DWORD ExitCode = 1;
    BOOL Created;
    int Written;

    Length = GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    ok(Length != 0 && Length < ARRAY_SIZE(ExePath),
       "timezone child: executable path length %lu\n", Length);
    if (Length == 0 || Length >= ARRAY_SIZE(ExePath))
        return;

    Written = snprintf(CommandLine, sizeof(CommandLine), "\"%s\" time_tz_globals_child", ExePath);
    ok(Written >= 0 && (size_t)Written < sizeof(CommandLine),
       "timezone child: command line length %d\n", Written);
    if (Written < 0 || (size_t)Written >= sizeof(CommandLine))
        return;

    memset(&Startup, 0, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    memset(&Process, 0, sizeof(Process));
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Created, "timezone child: CreateProcess failed\n");
    if (!Created)
        return;

    Wait = WaitForSingleObject(Process.hProcess, 5000);
    ok(Wait == WAIT_OBJECT_0, "timezone child: process wait result %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    if (!GetExitCodeProcess(Process.hProcess, &ExitCode))
        ExitCode = 1;
    ok(Wait == WAIT_OBJECT_0 && ExitCode == 0,
       "timezone child: process exit %lu after wait %lu\n", ExitCode, Wait);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(time_tz_globals_child)
{
    CheckState(28800, 1, -3600, "PST", "PDT", "initial-child");
}

START_TEST(time_tz_globals)
{
    char *SavedTimeZone;
    int Saved;
    int Restored;

    CheckInitialStateInChild();

    Saved = SaveTimeZone(&SavedTimeZone);
    ok(Saved, "save TZ allocation failed\n");
    if (!Saved)
        return;

    if (SetTimeZone("UTC0"))
        CheckState(0, 0, -3600, "UTC", "", "utc");
    else
        ok(0, "set UTC TZ failed\n");
    if (SetTimeZone("ABC5DEF"))
        CheckState(18000, 1, -3600, "ABC", "DEF", "abc-dst");
    else
        ok(0, "set ABC TZ failed\n");
    if (SetTimeZone("XYZ-3:30:15"))
        CheckState(-12615, 0, -3600, "XYZ", "", "xyz-negative");
    else
        ok(0, "set XYZ TZ failed\n");

    Restored = RestoreTimeZone(SavedTimeZone);
    ok(Restored, "restore TZ failed\n");
    free(SavedTimeZone);
}
