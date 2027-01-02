/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests every kind of trigger of the task scheduler: defaults, values, reading and writing as XML
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <initguid.h>
#include <stdarg.h>
#include <stdio.h>
#include <taskschd.h>

static const char *const Expected[] =
{
    "Event 00000000 1 1 1 1 0 0 0 0 0 0 0 0 0 0",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "queries 00000000 1 0",
    "Event.Type 0",
    "Event.Id (null)",
    "Event.Id = '' 00000000 ''",
    "Event.Id = 'MyId' 00000000 'MyId'",
    "Event.Id = null 00000000 (null)",
    "Event.ExecutionTimeLimit (null)",
    "Event.ExecutionTimeLimit = '' 00000000 ''",
    "Event.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Event.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Event.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Event.StartBoundary (null)",
    "Event.StartBoundary = '' 00000000 ''",
    "Event.StartBoundary = 'bad' 00000000 'bad'",
    "Event.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Event.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Event.EndBoundary (null)",
    "Event.EndBoundary = 'bad' 00000000 'bad'",
    "Event.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Event.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Event.Enabled -1",
    "Event.Enabled = '0' 00000000 0",
    "Event.Enabled = '1' 00000000 1",
    "Event.Enabled = '-1' 00000000 -1",
    "Event.Enabled = '0' 00000000 0",
    "Event.Subscription (null)",
    "Event.Subscription = '' 00000000 ''",
    "Event.Subscription = 'bad' 00000000 'bad'",
    "Event.Subscription = '<QueryList><Query Id='1'><Select Path='System'>*[System/Level=2]</Select></Query></QueryList>' 00000000 '<QueryList><Query Id='1'><Select Path='System'>*[System/Level=2]</Select></Query></QueryList>'",
    "Event.Delay (null)",
    "Event.Delay = '' 00000000 ''",
    "Event.Delay = 'bad' 00000000 'bad'",
    "Event.Delay = 'PT5M' 00000000 'PT5M'",
    "add query 00000000",
    "no queries 00000000",
    "queries 00000000 1 0",
    "Event.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <EventTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <Subscription>&lt;QueryList&gt;&lt;Query Id='1'&gt;&lt;Select Path='System'&gt;*[System/Level=2]&lt;/Select&gt;&lt;/Query&gt;&lt;/QueryList&gt;</Subscription>",
    "xml       <Delay>PT5M</Delay>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "Event.Repetition = null 00000000",
    "Time 00000000 1 1 1 0 1 0 0 0 0 0 0 0 0 0",
    "xml <Triggers>",
    "xml     <TimeTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </TimeTrigger>",
    "xml   </Triggers>",
    "Time.Type 1",
    "Time.Id (null)",
    "Time.Id = '' 00000000 ''",
    "Time.Id = 'MyId' 00000000 'MyId'",
    "Time.Id = null 00000000 (null)",
    "Time.ExecutionTimeLimit (null)",
    "Time.ExecutionTimeLimit = '' 00000000 ''",
    "Time.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Time.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Time.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Time.StartBoundary (null)",
    "Time.StartBoundary = '' 00000000 ''",
    "Time.StartBoundary = 'bad' 00000000 'bad'",
    "Time.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Time.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Time.EndBoundary (null)",
    "Time.EndBoundary = 'bad' 00000000 'bad'",
    "Time.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Time.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Time.Enabled -1",
    "Time.Enabled = '0' 00000000 0",
    "Time.Enabled = '1' 00000000 1",
    "Time.Enabled = '-1' 00000000 -1",
    "Time.Enabled = '0' 00000000 0",
    "Time.RandomDelay (null)",
    "Time.RandomDelay = '' 00000000 ''",
    "Time.RandomDelay = 'bad' 00000000 'bad'",
    "Time.RandomDelay = 'PT5M' 00000000 'PT5M'",
    "Time.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <TimeTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <RandomDelay>PT5M</RandomDelay>",
    "xml     </TimeTrigger>",
    "xml   </Triggers>",
    "Time.Repetition = null 00000000",
    "Daily 00000000 1 1 1 0 0 1 0 0 0 0 0 0 0 0",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByDay>",
    "xml         <DaysInterval>1</DaysInterval>",
    "xml       </ScheduleByDay>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "Daily.Type 2",
    "Daily.Id (null)",
    "Daily.Id = '' 00000000 ''",
    "Daily.Id = 'MyId' 00000000 'MyId'",
    "Daily.Id = null 00000000 (null)",
    "Daily.ExecutionTimeLimit (null)",
    "Daily.ExecutionTimeLimit = '' 00000000 ''",
    "Daily.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Daily.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Daily.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Daily.StartBoundary (null)",
    "Daily.StartBoundary = '' 00000000 ''",
    "Daily.StartBoundary = 'bad' 00000000 'bad'",
    "Daily.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Daily.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Daily.EndBoundary (null)",
    "Daily.EndBoundary = 'bad' 00000000 'bad'",
    "Daily.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Daily.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Daily.Enabled -1",
    "Daily.Enabled = '0' 00000000 0",
    "Daily.Enabled = '1' 00000000 1",
    "Daily.Enabled = '-1' 00000000 -1",
    "Daily.Enabled = '0' 00000000 0",
    "Daily.DaysInterval 1",
    "Daily.DaysInterval = '0' 80070057 1",
    "Daily.DaysInterval = '-1' 80070057 1",
    "Daily.DaysInterval = '366' 00000000 366",
    "Daily.DaysInterval = '2' 00000000 2",
    "Daily.RandomDelay (null)",
    "Daily.RandomDelay = '' 00000000 ''",
    "Daily.RandomDelay = 'bad' 00000000 'bad'",
    "Daily.RandomDelay = 'PT5M' 00000000 'PT5M'",
    "Daily.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <CalendarTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <RandomDelay>PT5M</RandomDelay>",
    "xml       <ScheduleByDay>",
    "xml         <DaysInterval>2</DaysInterval>",
    "xml       </ScheduleByDay>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "Daily.Repetition = null 00000000",
    "Weekly 00000000 1 1 1 0 0 0 1 0 0 0 0 0 0 0",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByWeek>",
    "xml         <DaysOfWeek />",
    "xml         <WeeksInterval>1</WeeksInterval>",
    "xml       </ScheduleByWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "Weekly.Type 3",
    "Weekly.Id (null)",
    "Weekly.Id = '' 00000000 ''",
    "Weekly.Id = 'MyId' 00000000 'MyId'",
    "Weekly.Id = null 00000000 (null)",
    "Weekly.ExecutionTimeLimit (null)",
    "Weekly.ExecutionTimeLimit = '' 00000000 ''",
    "Weekly.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Weekly.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Weekly.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Weekly.StartBoundary (null)",
    "Weekly.StartBoundary = '' 00000000 ''",
    "Weekly.StartBoundary = 'bad' 00000000 'bad'",
    "Weekly.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Weekly.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Weekly.EndBoundary (null)",
    "Weekly.EndBoundary = 'bad' 00000000 'bad'",
    "Weekly.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Weekly.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Weekly.Enabled -1",
    "Weekly.Enabled = '0' 00000000 0",
    "Weekly.Enabled = '1' 00000000 1",
    "Weekly.Enabled = '-1' 00000000 -1",
    "Weekly.Enabled = '0' 00000000 0",
    "Weekly.DaysOfWeek 0",
    "Weekly.DaysOfWeek = '0' 80070057 0",
    "Weekly.DaysOfWeek = '128' 80070057 0",
    "Weekly.DaysOfWeek = '255' 80070057 0",
    "Weekly.DaysOfWeek = '-1' 80070057 0",
    "Weekly.DaysOfWeek = '127' 00000000 127",
    "Weekly.DaysOfWeek = '42' 00000000 42",
    "Weekly.WeeksInterval 1",
    "Weekly.WeeksInterval = '0' 80070057 1",
    "Weekly.WeeksInterval = '-1' 80070057 1",
    "Weekly.WeeksInterval = '53' 00000000 53",
    "Weekly.WeeksInterval = '2' 00000000 2",
    "Weekly.RandomDelay (null)",
    "Weekly.RandomDelay = '' 00000000 ''",
    "Weekly.RandomDelay = 'bad' 00000000 'bad'",
    "Weekly.RandomDelay = 'PT5M' 00000000 'PT5M'",
    "Weekly.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <CalendarTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <RandomDelay>PT5M</RandomDelay>",
    "xml       <ScheduleByWeek>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml           <Wednesday />",
    "xml           <Friday />",
    "xml         </DaysOfWeek>",
    "xml         <WeeksInterval>2</WeeksInterval>",
    "xml       </ScheduleByWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "Weekly.Repetition = null 00000000",
    "Monthly 00000000 1 1 1 0 0 0 0 1 0 0 0 0 0 0",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonth>",
    "xml         <DaysOfMonth />",
    "xml         <Months>",
    "xml           <January />",
    "xml           <February />",
    "xml           <March />",
    "xml           <April />",
    "xml           <May />",
    "xml           <June />",
    "xml           <July />",
    "xml           <August />",
    "xml           <September />",
    "xml           <October />",
    "xml           <November />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonth>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "Monthly.Type 4",
    "Monthly.Id (null)",
    "Monthly.Id = '' 00000000 ''",
    "Monthly.Id = 'MyId' 00000000 'MyId'",
    "Monthly.Id = null 00000000 (null)",
    "Monthly.ExecutionTimeLimit (null)",
    "Monthly.ExecutionTimeLimit = '' 00000000 ''",
    "Monthly.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Monthly.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Monthly.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Monthly.StartBoundary (null)",
    "Monthly.StartBoundary = '' 00000000 ''",
    "Monthly.StartBoundary = 'bad' 00000000 'bad'",
    "Monthly.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Monthly.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Monthly.EndBoundary (null)",
    "Monthly.EndBoundary = 'bad' 00000000 'bad'",
    "Monthly.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Monthly.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Monthly.Enabled -1",
    "Monthly.Enabled = '0' 00000000 0",
    "Monthly.Enabled = '1' 00000000 1",
    "Monthly.Enabled = '-1' 00000000 -1",
    "Monthly.Enabled = '0' 00000000 0",
    "Monthly.DaysOfMonth 0",
    "Monthly.DaysOfMonth = '0' 00000000 0",
    "Monthly.DaysOfMonth = '-1' 80070057 0",
    "Monthly.DaysOfMonth = '2147483647' 00000000 2147483647",
    "Monthly.DaysOfMonth = '-2147483648' 80070057 2147483647",
    "Monthly.DaysOfMonth = '1073741829' 00000000 1073741829",
    "Monthly.MonthsOfYear 4095",
    "Monthly.MonthsOfYear = '0' 00000000 0",
    "Monthly.MonthsOfYear = '4096' 80070057 0",
    "Monthly.MonthsOfYear = '-1' 80070057 0",
    "Monthly.MonthsOfYear = '4095' 00000000 4095",
    "Monthly.MonthsOfYear = '2049' 00000000 2049",
    "Monthly.RunOnLastDayOfMonth 0",
    "Monthly.RunOnLastDayOfMonth = '0' 00000000 0",
    "Monthly.RunOnLastDayOfMonth = '1' 00000000 1",
    "Monthly.RunOnLastDayOfMonth = '-1' 00000000 -1",
    "Monthly.RandomDelay (null)",
    "Monthly.RandomDelay = '' 00000000 ''",
    "Monthly.RandomDelay = 'bad' 00000000 'bad'",
    "Monthly.RandomDelay = 'PT5M' 00000000 'PT5M'",
    "Monthly.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <CalendarTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <RandomDelay>PT5M</RandomDelay>",
    "xml       <ScheduleByMonth>",
    "xml         <DaysOfMonth>",
    "xml           <Day>1</Day>",
    "xml           <Day>3</Day>",
    "xml           <Day>31</Day>",
    "xml           <Day>Last</Day>",
    "xml         </DaysOfMonth>",
    "xml         <Months>",
    "xml           <January />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonth>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "Monthly.Repetition = null 00000000",
    "MonthlyDOW 00000000 1 1 1 0 0 0 0 0 1 0 0 0 0 0",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonthDayOfWeek>",
    "xml         <Weeks>",
    "xml           <Week>1</Week>",
    "xml         </Weeks>",
    "xml         <DaysOfWeek>",
    "xml           <Sunday />",
    "xml         </DaysOfWeek>",
    "xml         <Months>",
    "xml           <January />",
    "xml         </Months>",
    "xml       </ScheduleByMonthDayOfWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "MonthlyDOW.Type 5",
    "MonthlyDOW.Id (null)",
    "MonthlyDOW.Id = '' 00000000 ''",
    "MonthlyDOW.Id = 'MyId' 00000000 'MyId'",
    "MonthlyDOW.Id = null 00000000 (null)",
    "MonthlyDOW.ExecutionTimeLimit (null)",
    "MonthlyDOW.ExecutionTimeLimit = '' 00000000 ''",
    "MonthlyDOW.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "MonthlyDOW.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "MonthlyDOW.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "MonthlyDOW.StartBoundary (null)",
    "MonthlyDOW.StartBoundary = '' 00000000 ''",
    "MonthlyDOW.StartBoundary = 'bad' 00000000 'bad'",
    "MonthlyDOW.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "MonthlyDOW.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "MonthlyDOW.EndBoundary (null)",
    "MonthlyDOW.EndBoundary = 'bad' 00000000 'bad'",
    "MonthlyDOW.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "MonthlyDOW.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "MonthlyDOW.Enabled -1",
    "MonthlyDOW.Enabled = '0' 00000000 0",
    "MonthlyDOW.Enabled = '1' 00000000 1",
    "MonthlyDOW.Enabled = '-1' 00000000 -1",
    "MonthlyDOW.Enabled = '0' 00000000 0",
    "MonthlyDOW.DaysOfWeek 1",
    "MonthlyDOW.DaysOfWeek = '0' 00000000 0",
    "MonthlyDOW.DaysOfWeek = '128' 80070057 0",
    "MonthlyDOW.DaysOfWeek = '-1' 80070057 0",
    "MonthlyDOW.DaysOfWeek = '127' 00000000 127",
    "MonthlyDOW.DaysOfWeek = '42' 00000000 42",
    "MonthlyDOW.WeeksOfMonth 1",
    "MonthlyDOW.WeeksOfMonth = '0' 00000000 0",
    "MonthlyDOW.WeeksOfMonth = '16' 00000000 0",
    "MonthlyDOW.WeeksOfMonth = '32' 80070057 0",
    "MonthlyDOW.WeeksOfMonth = '-1' 80070057 0",
    "MonthlyDOW.WeeksOfMonth = '15' 00000000 15",
    "MonthlyDOW.WeeksOfMonth = '5' 00000000 5",
    "MonthlyDOW.MonthsOfYear 1",
    "MonthlyDOW.MonthsOfYear = '0' 00000000 0",
    "MonthlyDOW.MonthsOfYear = '4096' 80070057 0",
    "MonthlyDOW.MonthsOfYear = '-1' 80070057 0",
    "MonthlyDOW.MonthsOfYear = '4095' 00000000 4095",
    "MonthlyDOW.MonthsOfYear = '2049' 00000000 2049",
    "MonthlyDOW.RunOnLastWeekOfMonth 0",
    "MonthlyDOW.RunOnLastWeekOfMonth = '0' 00000000 0",
    "MonthlyDOW.RunOnLastWeekOfMonth = '1' 00000000 1",
    "MonthlyDOW.RunOnLastWeekOfMonth = '-1' 00000000 -1",
    "MonthlyDOW.RandomDelay (null)",
    "MonthlyDOW.RandomDelay = '' 00000000 ''",
    "MonthlyDOW.RandomDelay = 'bad' 00000000 'bad'",
    "MonthlyDOW.RandomDelay = 'PT5M' 00000000 'PT5M'",
    "MonthlyDOW.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <CalendarTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <RandomDelay>PT5M</RandomDelay>",
    "xml       <ScheduleByMonthDayOfWeek>",
    "xml         <Weeks>",
    "xml           <Week>1</Week>",
    "xml           <Week>3</Week>",
    "xml           <Week>Last</Week>",
    "xml         </Weeks>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml           <Wednesday />",
    "xml           <Friday />",
    "xml         </DaysOfWeek>",
    "xml         <Months>",
    "xml           <January />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonthDayOfWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "MonthlyDOW.Repetition = null 00000000",
    "Idle 00000000 1 1 1 0 0 0 0 0 0 1 0 0 0 0",
    "xml <Triggers>",
    "xml     <IdleTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </IdleTrigger>",
    "xml   </Triggers>",
    "Idle.Type 6",
    "Idle.Id (null)",
    "Idle.Id = '' 00000000 ''",
    "Idle.Id = 'MyId' 00000000 'MyId'",
    "Idle.Id = null 00000000 (null)",
    "Idle.ExecutionTimeLimit (null)",
    "Idle.ExecutionTimeLimit = '' 00000000 ''",
    "Idle.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Idle.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Idle.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Idle.StartBoundary (null)",
    "Idle.StartBoundary = '' 00000000 ''",
    "Idle.StartBoundary = 'bad' 00000000 'bad'",
    "Idle.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Idle.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Idle.EndBoundary (null)",
    "Idle.EndBoundary = 'bad' 00000000 'bad'",
    "Idle.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Idle.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Idle.Enabled -1",
    "Idle.Enabled = '0' 00000000 0",
    "Idle.Enabled = '1' 00000000 1",
    "Idle.Enabled = '-1' 00000000 -1",
    "Idle.Enabled = '0' 00000000 0",
    "Idle.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <IdleTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml     </IdleTrigger>",
    "xml   </Triggers>",
    "Idle.Repetition = null 00000000",
    "Registration 00000000 1 1 1 0 0 0 0 0 0 0 1 0 0 0",
    "xml <Triggers>",
    "xml     <RegistrationTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </RegistrationTrigger>",
    "xml   </Triggers>",
    "Registration.Type 7",
    "Registration.Id (null)",
    "Registration.Id = '' 00000000 ''",
    "Registration.Id = 'MyId' 00000000 'MyId'",
    "Registration.Id = null 00000000 (null)",
    "Registration.ExecutionTimeLimit (null)",
    "Registration.ExecutionTimeLimit = '' 00000000 ''",
    "Registration.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Registration.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Registration.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Registration.StartBoundary (null)",
    "Registration.StartBoundary = '' 00000000 ''",
    "Registration.StartBoundary = 'bad' 00000000 'bad'",
    "Registration.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Registration.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Registration.EndBoundary (null)",
    "Registration.EndBoundary = 'bad' 00000000 'bad'",
    "Registration.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Registration.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Registration.Enabled -1",
    "Registration.Enabled = '0' 00000000 0",
    "Registration.Enabled = '1' 00000000 1",
    "Registration.Enabled = '-1' 00000000 -1",
    "Registration.Enabled = '0' 00000000 0",
    "Registration.Delay (null)",
    "Registration.Delay = '' 00000000 ''",
    "Registration.Delay = 'bad' 00000000 'bad'",
    "Registration.Delay = 'PT5M' 00000000 'PT5M'",
    "Registration.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <RegistrationTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <Delay>PT5M</Delay>",
    "xml     </RegistrationTrigger>",
    "xml   </Triggers>",
    "Registration.Repetition = null 00000000",
    "Boot 00000000 1 1 1 0 0 0 0 0 0 0 0 1 0 0",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "Boot.Type 8",
    "Boot.Id (null)",
    "Boot.Id = '' 00000000 ''",
    "Boot.Id = 'MyId' 00000000 'MyId'",
    "Boot.Id = null 00000000 (null)",
    "Boot.ExecutionTimeLimit (null)",
    "Boot.ExecutionTimeLimit = '' 00000000 ''",
    "Boot.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Boot.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Boot.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Boot.StartBoundary (null)",
    "Boot.StartBoundary = '' 00000000 ''",
    "Boot.StartBoundary = 'bad' 00000000 'bad'",
    "Boot.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Boot.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Boot.EndBoundary (null)",
    "Boot.EndBoundary = 'bad' 00000000 'bad'",
    "Boot.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Boot.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Boot.Enabled -1",
    "Boot.Enabled = '0' 00000000 0",
    "Boot.Enabled = '1' 00000000 1",
    "Boot.Enabled = '-1' 00000000 -1",
    "Boot.Enabled = '0' 00000000 0",
    "Boot.Delay (null)",
    "Boot.Delay = '' 00000000 ''",
    "Boot.Delay = 'bad' 00000000 'bad'",
    "Boot.Delay = 'PT5M' 00000000 'PT5M'",
    "Boot.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <BootTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <Delay>PT5M</Delay>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "Boot.Repetition = null 00000000",
    "Logon 00000000 1 1 1 0 0 0 0 0 0 0 0 0 1 0",
    "xml <Triggers>",
    "xml     <LogonTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </LogonTrigger>",
    "xml   </Triggers>",
    "Logon.Type 9",
    "Logon.Id (null)",
    "Logon.Id = '' 00000000 ''",
    "Logon.Id = 'MyId' 00000000 'MyId'",
    "Logon.Id = null 00000000 (null)",
    "Logon.ExecutionTimeLimit (null)",
    "Logon.ExecutionTimeLimit = '' 00000000 ''",
    "Logon.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "Logon.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "Logon.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "Logon.StartBoundary (null)",
    "Logon.StartBoundary = '' 00000000 ''",
    "Logon.StartBoundary = 'bad' 00000000 'bad'",
    "Logon.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "Logon.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "Logon.EndBoundary (null)",
    "Logon.EndBoundary = 'bad' 00000000 'bad'",
    "Logon.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "Logon.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "Logon.Enabled -1",
    "Logon.Enabled = '0' 00000000 0",
    "Logon.Enabled = '1' 00000000 1",
    "Logon.Enabled = '-1' 00000000 -1",
    "Logon.Enabled = '0' 00000000 0",
    "Logon.Delay (null)",
    "Logon.Delay = '' 00000000 ''",
    "Logon.Delay = 'bad' 00000000 'bad'",
    "Logon.Delay = 'PT5M' 00000000 'PT5M'",
    "Logon.UserId (null)",
    "Logon.UserId = '' 00000000 ''",
    "Logon.UserId = 'nobody\\here' 00000000 'nobody\\here'",
    "Logon.UserId = 'S-1-5-18' 00000000 'SYSTEM'",
    "Logon.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <LogonTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <UserId>S-1-5-18</UserId>",
    "xml       <Delay>PT5M</Delay>",
    "xml     </LogonTrigger>",
    "xml   </Triggers>",
    "Logon.Repetition = null 00000000",
    "SessionStateChange 00000000 1 1 1 0 0 0 0 0 0 0 0 0 0 1",
    "xml <Triggers>",
    "xml     <SessionStateChangeTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <StateChange>ConsoleConnect</StateChange>",
    "xml     </SessionStateChangeTrigger>",
    "xml   </Triggers>",
    "SessionStateChange.Type 11",
    "SessionStateChange.Id (null)",
    "SessionStateChange.Id = '' 00000000 ''",
    "SessionStateChange.Id = 'MyId' 00000000 'MyId'",
    "SessionStateChange.Id = null 00000000 (null)",
    "SessionStateChange.ExecutionTimeLimit (null)",
    "SessionStateChange.ExecutionTimeLimit = '' 00000000 ''",
    "SessionStateChange.ExecutionTimeLimit = 'bad' 00000000 'bad'",
    "SessionStateChange.ExecutionTimeLimit = 'PT0S' 00000000 'PT0S'",
    "SessionStateChange.ExecutionTimeLimit = 'PT30M' 00000000 'PT30M'",
    "SessionStateChange.StartBoundary (null)",
    "SessionStateChange.StartBoundary = '' 00000000 ''",
    "SessionStateChange.StartBoundary = 'bad' 00000000 'bad'",
    "SessionStateChange.StartBoundary = '2030-01-02T03:04:05Z' 00000000 '2030-01-02T03:04:05Z'",
    "SessionStateChange.StartBoundary = '2030-01-02T03:04:05' 00000000 '2030-01-02T03:04:05'",
    "SessionStateChange.EndBoundary (null)",
    "SessionStateChange.EndBoundary = 'bad' 00000000 'bad'",
    "SessionStateChange.EndBoundary = '2020-01-02T03:04:05' 00000000 '2020-01-02T03:04:05'",
    "SessionStateChange.EndBoundary = '2031-01-02T03:04:05' 00000000 '2031-01-02T03:04:05'",
    "SessionStateChange.Enabled -1",
    "SessionStateChange.Enabled = '0' 00000000 0",
    "SessionStateChange.Enabled = '1' 00000000 1",
    "SessionStateChange.Enabled = '-1' 00000000 -1",
    "SessionStateChange.Enabled = '0' 00000000 0",
    "SessionStateChange.Delay (null)",
    "SessionStateChange.Delay = '' 00000000 ''",
    "SessionStateChange.Delay = 'bad' 00000000 'bad'",
    "SessionStateChange.Delay = 'PT5M' 00000000 'PT5M'",
    "SessionStateChange.UserId (null)",
    "SessionStateChange.UserId = '' 00000000 ''",
    "SessionStateChange.UserId = 'nobody\\here' 00000000 'nobody\\here'",
    "SessionStateChange.UserId = 'S-1-5-18' 00000000 'SYSTEM'",
    "SessionStateChange.StateChange 1",
    "SessionStateChange.StateChange = '0' 80070057 1",
    "SessionStateChange.StateChange = '5' 80070057 1",
    "SessionStateChange.StateChange = '6' 80070057 1",
    "SessionStateChange.StateChange = '9' 80070057 1",
    "SessionStateChange.StateChange = '-1' 80070057 1",
    "SessionStateChange.StateChange = '1' 00000000 1",
    "SessionStateChange.StateChange = '2' 00000000 2",
    "SessionStateChange.StateChange = '3' 00000000 3",
    "SessionStateChange.StateChange = '4' 00000000 4",
    "SessionStateChange.StateChange = '7' 00000000 7",
    "SessionStateChange.StateChange = '8' 00000000 8",
    "SessionStateChange.Repetition 00000000 1 00000000 put 00000000",
    "xml <Triggers>",
    "xml     <SessionStateChangeTrigger id=\"MyId\">",
    "xml       <Repetition>",
    "xml         <Interval>PT10M</Interval>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <EndBoundary>2031-01-02T03:04:05</EndBoundary>",
    "xml       <ExecutionTimeLimit>PT30M</ExecutionTimeLimit>",
    "xml       <Enabled>false</Enabled>",
    "xml       <StateChange>SessionUnlock</StateChange>",
    "xml       <UserId>SYSTEM</UserId>",
    "xml       <Delay>PT5M</Delay>",
    "xml     </SessionStateChangeTrigger>",
    "xml   </Triggers>",
    "SessionStateChange.Repetition = null 00000000",
    "weeks 16 last -2: 00000000 0 -1",
    "weeks 5 last -2: 00000000 5 0",
    "weeks -2 last 1: 00000000 5 1",
    "weeks 3 last -2: 00000000 3 0",
    "weeks -2 last 0: 00000000 3 0",
    "weeks 31 last -2: 00000000 15 -1",
    "weeks 16 last -2: 00000000 0 -1",
    "weeks 0 last -2: 00000000 0 0",
    "weeks -2 last -1: 00000000 0 -1",
    "weeks 16 last -2: 00000000 0 -1",
    "weeks -2 last 0: 00000000 0 0",
    "query 'c' 00000000",
    "query 'a' 00000000",
    "query 'b' 00000000",
    "query 'a' 00000000",
    "query 'B' 00000000",
    "query '' 00000000",
    "queries 00000000 1 6 c=1 a=2 b=3 a=4 B=5 =6",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ValueQueries>",
    "xml         <Value name=\"c\">1</Value>",
    "xml         <Value name=\"a\">2</Value>",
    "xml         <Value name=\"b\">3</Value>",
    "xml         <Value name=\"a\">4</Value>",
    "xml         <Value name=\"B\">5</Value>",
    "xml         <Value name=\"\">6</Value>",
    "xml       </ValueQueries>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "remove 80070057 00000000 80070057",
    "queries 00000000 1 5 a=2 b=3 a=4 B=5 =6",
    "enumerate queries 00000000 1 00000000",
    "next 1 00000000 1 9",
    "clone 00000000 1",
    "next 3 00000001 2 9 9 0",
    "next past the end 00000001 0 0",
    "next of the clone 00000000 1 9",
    "reset 00000000 skip 1 00000000 skip 1 00000000 skip 9 00000001",
    "all 3",
    "enumerate triggers 00000000 1 00000000",
    "next 1 00000000 1 9",
    "clone 00000000 1",
    "next 3 00000001 2 9 9 0",
    "next past the end 00000001 0 0",
    "next of the clone 00000000 1 9",
    "reset 00000000 skip 1 00000000 skip 1 00000000 skip 9 00000001",
    "all 3",
    "enumerate actions 00000000 1 00000000",
    "next 1 00000000 1 9",
    "clone 00000000 1",
    "next 3 00000001 2 9 9 0",
    "next past the end 00000001 0 0",
    "next of the clone 00000000 1 9",
    "reset 00000000 skip 1 00000000 skip 1 00000000 skip 9 00000001",
    "all 3",
    "read <EventTrigger/> 80041319 0",
    "read <TimeTrigger/> 80041319 0",
    "read <IdleTrigger/> 00000000 1",
    "Idle (null) (null) (null) (null) -1",
    "xml <Triggers>",
    "xml     <IdleTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </IdleTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger/> 00000000 1",
    "Boot (null) (null) (null) (null) -1 (null)",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <SessionStateChangeTrigger/> 80041319 0",
    "read <LogonTrigger/> 00000000 1",
    "Logon (null) (null) (null) (null) -1 (null) (null)",
    "xml <Triggers>",
    "xml     <LogonTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </LogonTrigger>",
    "xml   </Triggers>",
    "read <RegistrationTrigger/> 00000000 1",
    "Registration (null) (null) (null) (null) -1 (null)",
    "xml <Triggers>",
    "xml     <RegistrationTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </RegistrationTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger/> 80041319 0",
    "read <UnknownTrigger/> 80041316 0",
    "read <EventTrigger id='a'><Subscription>text &lt;b&gt;</Subscription><Delay>PT1M</Delay></EventTrigger> 00000000 1",
    "Event 'a' (null) (null) (null) -1 'text <b>' 'PT1M'",
    "queries 00000000 1 0",
    "xml <Triggers>",
    "xml     <EventTrigger id=\"a\">",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>text &lt;b&gt;</Subscription>",
    "xml       <Delay>PT1M</Delay>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='n'>v</Value><Value name='m'>w</Value></ValueQueries></EventTrigger> 00000000 1",
    "Event (null) (null) (null) (null) -1 's' (null)",
    "queries 00000000 1 2 m=w n=v",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>s</Subscription>",
    "xml       <ValueQueries>",
    "xml         <Value name=\"m\">w</Value>",
    "xml         <Value name=\"n\">v</Value>",
    "xml       </ValueQueries>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>PT1M</RandomDelay></TimeTrigger> 00000000 1",
    "Time (null) (null) '2030-01-02T03:04:05' (null) -1 'PT1M'",
    "xml <Triggers>",
    "xml     <TimeTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <RandomDelay>PT1M</RandomDelay>",
    "xml     </TimeTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger><Enabled>false</Enabled><Delay>PT1M</Delay></BootTrigger> 00000000 1",
    "Boot (null) (null) (null) (null) 0 'PT1M'",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <Enabled>false</Enabled>",
    "xml       <Delay>PT1M</Delay>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <IdleTrigger><Repetition><Interval>PT5M</Interval><Duration>P1D</Duration></Repetition></IdleTrigger> 00000000 1",
    "Idle (null) (null) (null) (null) -1",
    "xml <Triggers>",
    "xml     <IdleTrigger>",
    "xml       <Repetition>",
    "xml         <Interval>PT5M</Interval>",
    "xml         <Duration>P1D</Duration>",
    "xml         <StopAtDurationEnd>false</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <Enabled>true</Enabled>",
    "xml     </IdleTrigger>",
    "xml   </Triggers>",
    "read <SessionStateChangeTrigger><StateChange>SessionLock</StateChange></SessionStateChangeTrigger> 00000000 1",
    "SessionStateChange (null) (null) (null) (null) -1 (null) (null) 7",
    "xml <Triggers>",
    "xml     <SessionStateChangeTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <StateChange>SessionLock</StateChange>",
    "xml     </SessionStateChangeTrigger>",
    "xml   </Triggers>",
    "read <SessionStateChangeTrigger><UserId>S-1-5-18</UserId><Delay>PT1M</Delay><StateChange>RemoteDisconnect</StateChange></SessionStateChangeTrigger> 00000000 1",
    "SessionStateChange (null) (null) (null) (null) -1 'PT1M' 'SYSTEM' 4",
    "xml <Triggers>",
    "xml     <SessionStateChangeTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <StateChange>RemoteDisconnect</StateChange>",
    "xml       <UserId>SYSTEM</UserId>",
    "xml       <Delay>PT1M</Delay>",
    "xml     </SessionStateChangeTrigger>",
    "xml   </Triggers>",
    "read <SessionStateChangeTrigger><StateChange>Other</StateChange></SessionStateChangeTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay/></CalendarTrigger> 00000000 1",
    "Daily (null) (null) '2030-01-02T03:04:05' (null) -1 1 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByDay>",
    "xml         <DaysInterval>1</DaysInterval>",
    "xml       </ScheduleByDay>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek/></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><WeeksInterval>3</WeeksInterval><DaysOfWeek><Sunday/><Friday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger> 00000000 1",
    "Weekly (null) (null) '2030-01-02T03:04:05' (null) -1 33 3 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByWeek>",
    "xml         <DaysOfWeek>",
    "xml           <Sunday />",
    "xml           <Friday />",
    "xml         </DaysOfWeek>",
    "xml         <WeeksInterval>3</WeeksInterval>",
    "xml       </ScheduleByWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth/></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>1</Day><Day>31</Day><Day>Last</Day></DaysOfMonth><Months><January/><December/></Months></ScheduleByMonth></CalendarTrigger> 00000000 1",
    "Monthly (null) (null) '2030-01-02T03:04:05' (null) -1 1073741825 2049 -1 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonth>",
    "xml         <DaysOfMonth>",
    "xml           <Day>1</Day>",
    "xml           <Day>31</Day>",
    "xml           <Day>Last</Day>",
    "xml         </DaysOfMonth>",
    "xml         <Months>",
    "xml           <January />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonth>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>32</Day></DaysOfMonth><Months><January/></Months></ScheduleByMonth></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek/></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>1</Week><Week>Last</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek><Months><March/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger> 00000000 1",
    "MonthlyDOW (null) (null) '2030-01-02T03:04:05' (null) -1 2 1 4 -1 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonthDayOfWeek>",
    "xml         <Weeks>",
    "xml           <Week>1</Week>",
    "xml           <Week>Last</Week>",
    "xml         </Weeks>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml         </DaysOfWeek>",
    "xml         <Months>",
    "xml           <March />",
    "xml         </Months>",
    "xml       </ScheduleByMonthDayOfWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByMonthDayOfWeek></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger> 80041319 0",
    "read <BootTrigger id='1'/><IdleTrigger id='2'/><BootTrigger id='3'/> 00000000 3",
    "xml <Triggers>",
    "xml     <BootTrigger id=\"1\">",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml     <IdleTrigger id=\"2\">",
    "xml       <Enabled>true</Enabled>",
    "xml     </IdleTrigger>",
    "xml     <BootTrigger id=\"3\">",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <EventTrigger><Enabled>true</Enabled></EventTrigger> 80041319 0",
    "read <EventTrigger><Subscription/></EventTrigger> 80041318 0",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='c'>1</Value><Value name='a'>2</Value><Value name='b'>3</Value></ValueQueries></EventTrigger> 00000000 1",
    "Event (null) (null) (null) (null) -1 's' (null)",
    "queries 00000000 1 3 a=2 b=3 c=1",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>s</Subscription>",
    "xml       <ValueQueries>",
    "xml         <Value name=\"a\">2</Value>",
    "xml         <Value name=\"b\">3</Value>",
    "xml         <Value name=\"c\">1</Value>",
    "xml       </ValueQueries>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries/></EventTrigger> 80041319 0",
    "read <EventTrigger><Subscription>s</Subscription><PeriodOfOccurrence>PT1M</PeriodOfOccurrence><NumberOfOccurrences>3</NumberOfOccurrences><MatchingElement>m</MatchingElement></EventTrigger> 00000000 1",
    "Event (null) (null) (null) (null) -1 's' (null)",
    "queries 00000000 1 0",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>s</Subscription>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <TimeTrigger><StartBoundary/></TimeTrigger> 80041318 0",
    "read <TimeTrigger><StartBoundary>bad</StartBoundary></TimeTrigger> 80041318 0",
    "read <TimeTrigger><RandomDelay>PT1M</RandomDelay><StartBoundary>2030-01-02T03:04:05</StartBoundary></TimeTrigger> 00000000 1",
    "Time (null) (null) '2030-01-02T03:04:05' (null) -1 'PT1M'",
    "xml <Triggers>",
    "xml     <TimeTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <RandomDelay>PT1M</RandomDelay>",
    "xml     </TimeTrigger>",
    "xml   </Triggers>",
    "read <TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>bad</RandomDelay></TimeTrigger> 80041318 0",
    "read <TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><Delay>PT1M</Delay></TimeTrigger> 80041316 0",
    "read <IdleTrigger><Delay>PT1M</Delay></IdleTrigger> 80041316 0",
    "read <BootTrigger><Unknown/></BootTrigger> 80041316 0",
    "read <BootTrigger><Enabled>maybe</Enabled></BootTrigger> 80041318 0",
    "read <LogonTrigger><UserId>nobody\\here</UserId></LogonTrigger> 00000000 1",
    "Logon (null) (null) (null) (null) -1 (null) 'nobody\\here'",
    "xml <Triggers>",
    "xml     <LogonTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <UserId>nobody\\here</UserId>",
    "xml     </LogonTrigger>",
    "xml   </Triggers>",
    "read <SessionStateChangeTrigger><StateChange>sessionlock</StateChange></SessionStateChangeTrigger> 80041318 0",
    "read <SessionStateChangeTrigger><StateChange>ConsoleConnect</StateChange></SessionStateChangeTrigger> 00000000 1",
    "SessionStateChange (null) (null) (null) (null) -1 (null) (null) 1",
    "xml <Triggers>",
    "xml     <SessionStateChangeTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <StateChange>ConsoleConnect</StateChange>",
    "xml     </SessionStateChangeTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>0</DaysInterval></ScheduleByDay></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>366</DaysInterval></ScheduleByDay></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay/><RandomDelay>PT1M</RandomDelay></CalendarTrigger> 00000000 1",
    "Daily (null) (null) '2030-01-02T03:04:05' (null) -1 1 'PT1M'",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <RandomDelay>PT1M</RandomDelay>",
    "xml       <ScheduleByDay>",
    "xml         <DaysInterval>1</DaysInterval>",
    "xml       </ScheduleByDay>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>PT1M</RandomDelay><ScheduleByDay/></CalendarTrigger> 00000000 1",
    "Daily (null) (null) '2030-01-02T03:04:05' (null) -1 1 'PT1M'",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <RandomDelay>PT1M</RandomDelay>",
    "xml       <ScheduleByDay>",
    "xml         <DaysInterval>1</DaysInterval>",
    "xml       </ScheduleByDay>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay/><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger> 80041316 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><WeeksInterval>2</WeeksInterval></ScheduleByWeek></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek/></ScheduleByWeek></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Someday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger> 80041316 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger> 8004131d 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek><WeeksInterval>0</WeeksInterval></ScheduleByWeek></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger> 00000000 1",
    "Monthly (null) (null) '2030-01-02T03:04:05' (null) -1 2 4095 0 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonth>",
    "xml         <DaysOfMonth>",
    "xml           <Day>2</Day>",
    "xml         </DaysOfMonth>",
    "xml         <Months>",
    "xml           <January />",
    "xml           <February />",
    "xml           <March />",
    "xml           <April />",
    "xml           <May />",
    "xml           <June />",
    "xml           <July />",
    "xml           <August />",
    "xml           <September />",
    "xml           <October />",
    "xml           <November />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonth>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><Months><May/></Months></ScheduleByMonth></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth/><Months/></ScheduleByMonth></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>0</Day></DaysOfMonth><Months><May/></Months></ScheduleByMonth></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>4</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByMonthDayOfWeek></CalendarTrigger> 00000000 1",
    "MonthlyDOW (null) (null) '2030-01-02T03:04:05' (null) -1 2 8 4095 0 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonthDayOfWeek>",
    "xml         <Weeks>",
    "xml           <Week>4</Week>",
    "xml         </Weeks>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml         </DaysOfWeek>",
    "xml         <Months>",
    "xml           <January />",
    "xml           <February />",
    "xml           <March />",
    "xml           <April />",
    "xml           <May />",
    "xml           <June />",
    "xml           <July />",
    "xml           <August />",
    "xml           <September />",
    "xml           <October />",
    "xml           <November />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonthDayOfWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><DaysOfWeek><Monday/></DaysOfWeek><Months><May/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>4</Week></Weeks><Months><May/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks/><DaysOfWeek/><Months/></ScheduleByMonthDayOfWeek></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>5</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek><Months><May/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Months><May/></Months><DaysOfWeek><Monday/></DaysOfWeek><Weeks><Week>Last</Week></Weeks></ScheduleByMonthDayOfWeek></CalendarTrigger> 00000000 1",
    "MonthlyDOW (null) (null) '2030-01-02T03:04:05' (null) -1 2 0 16 -1 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonthDayOfWeek>",
    "xml         <Weeks>",
    "xml           <Week>Last</Week>",
    "xml         </Weeks>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml         </DaysOfWeek>",
    "xml         <Months>",
    "xml           <May />",
    "xml         </Months>",
    "xml       </ScheduleByMonthDayOfWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries><Value>1</Value></ValueQueries></EventTrigger> 80041319 0",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='a'>1</Value><Value name='a'>2</Value></ValueQueries></EventTrigger> 00000000 1",
    "Event (null) (null) (null) (null) -1 's' (null)",
    "queries 00000000 1 1 a=1",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>s</Subscription>",
    "xml       <ValueQueries>",
    "xml         <Value name=\"a\">1</Value>",
    "xml       </ValueQueries>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='b'>1</Value><Value name='B'>2</Value><Value name='a'/></ValueQueries></EventTrigger> 80041319 0",
    "read <EventTrigger><Subscription>s</Subscription><ValueQueries><Other/></ValueQueries></EventTrigger> 80041316 0",
    "read <EventTrigger><Subscription>a &amp; b &quot;c&quot; &apos;d&apos;</Subscription></EventTrigger> 00000000 1",
    "Event (null) (null) (null) (null) -1 'a & b \"c\" 'd'' (null)",
    "queries 00000000 1 0",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>a &amp; b \"c\" 'd'</Subscription>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <EventTrigger><Subscription> s </Subscription></EventTrigger> 00000000 1",
    "Event (null) (null) (null) (null) -1 's' (null)",
    "queries 00000000 1 0",
    "xml <Triggers>",
    "xml     <EventTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <Subscription>s</Subscription>",
    "xml     </EventTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger><Enabled>true</Enabled><Enabled>false</Enabled></BootTrigger> 8004131d 0",
    "read <BootTrigger><Enabled>1</Enabled></BootTrigger> 00000000 1",
    "Boot (null) (null) (null) (null) -1 (null)",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger><Enabled/></BootTrigger> 80041318 0",
    "read <BootTrigger><Delay>PT1M</Delay><Delay>PT2M</Delay></BootTrigger> 8004131d 0",
    "read <BootTrigger><Delay/></BootTrigger> 80041318 0",
    "read <BootTrigger><EndBoundary>bad</EndBoundary></BootTrigger> 80041318 0",
    "read <BootTrigger><EndBoundary>2030-01-02</EndBoundary></BootTrigger> 80041318 0",
    "read <BootTrigger><EndBoundary>2030-01-02T03:04:05Z</EndBoundary></BootTrigger> 00000000 1",
    "Boot (null) (null) (null) '2030-01-02T03:04:05Z' -1 (null)",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <EndBoundary>2030-01-02T03:04:05Z</EndBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger><EndBoundary>2030-01-02T03:04:05.123+02:00</EndBoundary></BootTrigger> 00000000 1",
    "Boot (null) (null) (null) '2030-01-02T03:04:05.123+02:00' -1 (null)",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <EndBoundary>2030-01-02T03:04:05.123+02:00</EndBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger><EndBoundary>2030-13-02T03:04:05</EndBoundary></BootTrigger> 80041318 0",
    "read <BootTrigger><EndBoundary>2030-02-30T03:04:05</EndBoundary></BootTrigger> 80041318 0",
    "read <BootTrigger><ExecutionTimeLimit>bad</ExecutionTimeLimit></BootTrigger> 80041318 0",
    "read <BootTrigger><ExecutionTimeLimit>PT</ExecutionTimeLimit></BootTrigger> 80041318 0",
    "read <BootTrigger><ExecutionTimeLimit>P1Y2M3DT4H5M6S</ExecutionTimeLimit></BootTrigger> 80041318 0",
    "read <BootTrigger><ExecutionTimeLimit>P1W</ExecutionTimeLimit></BootTrigger> 00000000 1",
    "Boot (null) 'P1W' (null) (null) -1 (null)",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <ExecutionTimeLimit>P1W</ExecutionTimeLimit>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <BootTrigger><ExecutionTimeLimit>-PT1M</ExecutionTimeLimit></BootTrigger> 80041318 0",
    "read <BootTrigger><ExecutionTimeLimit>PT1.5S</ExecutionTimeLimit></BootTrigger> 80041318 0",
    "read <BootTrigger><Repetition/></BootTrigger> 80041319 0",
    "read <BootTrigger><Repetition><Duration>P1D</Duration></Repetition></BootTrigger> 80041319 0",
    "read <BootTrigger><Repetition><Interval>bad</Interval></Repetition></BootTrigger> 80041318 0",
    "read <BootTrigger><Repetition><Interval>PT5M</Interval><Duration>bad</Duration></Repetition></BootTrigger> 80041318 0",
    "read <BootTrigger><Repetition><Interval>PT5M</Interval><Unknown/></Repetition></BootTrigger> 80041316 0",
    "read <BootTrigger><Repetition><Interval>PT5M</Interval><StopAtDurationEnd>true</StopAtDurationEnd></Repetition></BootTrigger> 00000000 1",
    "Boot (null) (null) (null) (null) -1 (null)",
    "xml <Triggers>",
    "xml     <BootTrigger>",
    "xml       <Repetition>",
    "xml         <Interval>PT5M</Interval>",
    "xml         <StopAtDurationEnd>true</StopAtDurationEnd>",
    "xml       </Repetition>",
    "xml       <Enabled>true</Enabled>",
    "xml     </BootTrigger>",
    "xml   </Triggers>",
    "read <LogonTrigger><UserId>S-1-5-18</UserId></LogonTrigger> 00000000 1",
    "Logon (null) (null) (null) (null) -1 (null) 'SYSTEM'",
    "xml <Triggers>",
    "xml     <LogonTrigger>",
    "xml       <Enabled>true</Enabled>",
    "xml       <UserId>S-1-5-18</UserId>",
    "xml     </LogonTrigger>",
    "xml   </Triggers>",
    "read <LogonTrigger><UserId/></LogonTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>365</DaysInterval></ScheduleByDay></CalendarTrigger> 00000000 1",
    "Daily (null) (null) '2030-01-02T03:04:05' (null) -1 365 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByDay>",
    "xml         <DaysInterval>365</DaysInterval>",
    "xml       </ScheduleByDay>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>2x</DaysInterval></ScheduleByDay></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><Unknown/></ScheduleByDay></CalendarTrigger> 80041316 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger> 00000000 1",
    "Weekly (null) (null) '2030-01-02T03:04:05' (null) -1 2 1 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByWeek>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml         </DaysOfWeek>",
    "xml         <WeeksInterval>1</WeeksInterval>",
    "xml       </ScheduleByWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek><WeeksInterval>52</WeeksInterval></ScheduleByWeek></CalendarTrigger> 00000000 1",
    "Weekly (null) (null) '2030-01-02T03:04:05' (null) -1 2 52 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByWeek>",
    "xml         <DaysOfWeek>",
    "xml           <Monday />",
    "xml         </DaysOfWeek>",
    "xml         <WeeksInterval>52</WeeksInterval>",
    "xml       </ScheduleByWeek>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek><WeeksInterval>53</WeeksInterval></ScheduleByWeek></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day></DaysOfMonth><Months/></ScheduleByMonth></CalendarTrigger> 80041319 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day><Day>2</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger> 00000000 1",
    "Monthly (null) (null) '2030-01-02T03:04:05' (null) -1 2 4095 0 (null)",
    "xml <Triggers>",
    "xml     <CalendarTrigger>",
    "xml       <StartBoundary>2030-01-02T03:04:05</StartBoundary>",
    "xml       <Enabled>true</Enabled>",
    "xml       <ScheduleByMonth>",
    "xml         <DaysOfMonth>",
    "xml           <Day>2</Day>",
    "xml         </DaysOfMonth>",
    "xml         <Months>",
    "xml           <January />",
    "xml           <February />",
    "xml           <March />",
    "xml           <April />",
    "xml           <May />",
    "xml           <June />",
    "xml           <July />",
    "xml           <August />",
    "xml           <September />",
    "xml           <October />",
    "xml           <November />",
    "xml           <December />",
    "xml         </Months>",
    "xml       </ScheduleByMonth>",
    "xml     </CalendarTrigger>",
    "xml   </Triggers>",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>last</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day/></DaysOfMonth></ScheduleByMonth></CalendarTrigger> 80041318 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Other/></DaysOfMonth></ScheduleByMonth></CalendarTrigger> 80041316 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day></DaysOfMonth><DaysOfMonth><Day>3</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger> 8004131d 0",
    "read <CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>0</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByMonthDayOfWeek></CalendarTrigger> 80041318 0",
    "limit 'P1Y' 80041318",
    "limit 'P1M' 80041318",
    "limit 'P1D' 00000000",
    "limit 'P31D' 00000000",
    "limit 'P32D' 00000000",
    "limit 'P365D' 00000000",
    "limit 'P1000D' 00000000",
    "limit 'P9999D' 00000000",
    "limit 'P24855D' 00000000",
    "limit 'P24856D' 80041318",
    "limit 'P49710D' 80041318",
    "limit 'P99999D' 80041318",
    "limit 'PT2147483647S' 00000000",
    "limit 'PT2147483648S' 80041318",
    "limit 'PT4294967295S' 80041318",
    "limit 'PT1H' 00000000",
    "limit 'PT25H' 00000000",
    "limit 'PT1000H' 00000000",
    "limit 'PT1M' 00000000",
    "limit 'PT59M' 00000000",
    "limit 'PT61M' 00000000",
    "limit 'PT60S' 00000000",
    "limit 'PT59S' 00000000",
    "limit 'PT1S' 00000000",
    "limit 'PT0S' 00000000",
    "limit 'P0D' 00000000",
    "limit 'PT0M' 00000000",
    "limit 'P1Y2M' 80041318",
    "limit 'P1M4DT2H5M' 80041318",
    "limit 'P1DT1H' 00000000",
    "limit 'P1DT4H5M6S' 00000000",
    "limit 'P2M3D' 80041318",
    "limit 'P12M' 80041318",
    "limit 'P11M' 80041318",
    "limit 'P1W' 00000000",
    "limit 'P5W' 00000000",
    "limit 'P1W1D' 00000000",
    "limit 'P1WT1H' 00000000",
    "limit 'P1' 80041318",
    "limit 'P' 80041318",
    "limit '1D' 80041318",
    "limit 'P1DT' 80041318",
    "limit 'P1H' 80041318",
    "limit 'PT1D' 80041318",
    "limit 'PT1S1M' 80041318",
    "limit 'p1d' 80041318",
    "limit ' P1D ' 00000000",
    "limit 'P01D' 00000000",
    "limit 'P+1D' 80041318",
    "limit 'PT1.0S' 80041318",
    "delay 'P1Y' 80041318",
    "delay 'P1M' 80041318",
    "delay 'P1D' 00000000",
    "delay 'P31D' 00000000",
    "delay 'P32D' 00000000",
    "delay 'P365D' 00000000",
    "delay 'P1000D' 00000000",
    "delay 'P9999D' 00000000",
    "delay 'P24855D' 00000000",
    "delay 'P24856D' 80041318",
    "delay 'P49710D' 80041318",
    "delay 'P99999D' 80041318",
    "delay 'PT2147483647S' 00000000",
    "delay 'PT2147483648S' 80041318",
    "delay 'PT4294967295S' 80041318",
    "delay 'PT1H' 00000000",
    "delay 'PT25H' 00000000",
    "delay 'PT1000H' 00000000",
    "delay 'PT1M' 00000000",
    "delay 'PT59M' 00000000",
    "delay 'PT61M' 00000000",
    "delay 'PT60S' 00000000",
    "delay 'PT59S' 00000000",
    "delay 'PT1S' 00000000",
    "delay 'PT0S' 00000000",
    "delay 'P0D' 00000000",
    "delay 'PT0M' 00000000",
    "delay 'P1Y2M' 80041318",
    "delay 'P1M4DT2H5M' 80041318",
    "delay 'P1DT1H' 00000000",
    "delay 'P1DT4H5M6S' 00000000",
    "delay 'P2M3D' 80041318",
    "delay 'P12M' 80041318",
    "delay 'P11M' 80041318",
    "delay 'P1W' 00000000",
    "delay 'P5W' 00000000",
    "delay 'P1W1D' 00000000",
    "delay 'P1WT1H' 00000000",
    "delay 'P1' 80041318",
    "delay 'P' 80041318",
    "delay '1D' 80041318",
    "delay 'P1DT' 80041318",
    "delay 'P1H' 80041318",
    "delay 'PT1D' 80041318",
    "delay 'PT1S1M' 80041318",
    "delay 'p1d' 80041318",
    "delay ' P1D ' 00000000",
    "delay 'P01D' 00000000",
    "delay 'P+1D' 80041318",
    "delay 'PT1.0S' 80041318",
    "random delay 'P1Y' 80041318",
    "random delay 'P1M' 80041318",
    "random delay 'P1D' 00000000",
    "random delay 'P31D' 00000000",
    "random delay 'P32D' 80041318",
    "random delay 'P365D' 80041318",
    "random delay 'P1000D' 80041318",
    "random delay 'P9999D' 80041318",
    "random delay 'P24855D' 80041318",
    "random delay 'P24856D' 80041318",
    "random delay 'P49710D' 80041318",
    "random delay 'P99999D' 80041318",
    "random delay 'PT2147483647S' 80041318",
    "random delay 'PT2147483648S' 80041318",
    "random delay 'PT4294967295S' 80041318",
    "random delay 'PT1H' 00000000",
    "random delay 'PT25H' 00000000",
    "random delay 'PT1000H' 80041318",
    "random delay 'PT1M' 00000000",
    "random delay 'PT59M' 00000000",
    "random delay 'PT61M' 00000000",
    "random delay 'PT60S' 00000000",
    "random delay 'PT59S' 00000000",
    "random delay 'PT1S' 00000000",
    "random delay 'PT0S' 00000000",
    "random delay 'P0D' 00000000",
    "random delay 'PT0M' 00000000",
    "random delay 'P1Y2M' 80041318",
    "random delay 'P1M4DT2H5M' 80041318",
    "random delay 'P1DT1H' 00000000",
    "random delay 'P1DT4H5M6S' 00000000",
    "random delay 'P2M3D' 80041318",
    "random delay 'P12M' 80041318",
    "random delay 'P11M' 80041318",
    "random delay 'P1W' 00000000",
    "random delay 'P5W' 80041318",
    "random delay 'P1W1D' 00000000",
    "random delay 'P1WT1H' 00000000",
    "random delay 'P1' 80041318",
    "random delay 'P' 80041318",
    "random delay '1D' 80041318",
    "random delay 'P1DT' 80041318",
    "random delay 'P1H' 80041318",
    "random delay 'PT1D' 80041318",
    "random delay 'PT1S1M' 80041318",
    "random delay 'p1d' 80041318",
    "random delay ' P1D ' 00000000",
    "random delay 'P01D' 00000000",
    "random delay 'P+1D' 80041318",
    "random delay 'PT1.0S' 80041318",
    "interval 'P1Y' 80041318",
    "interval 'P1M' 80041318",
    "interval 'P1D' 00000000",
    "interval 'P31D' 00000000",
    "interval 'P32D' 80041318",
    "interval 'P365D' 80041318",
    "interval 'P1000D' 80041318",
    "interval 'P9999D' 80041318",
    "interval 'P24855D' 80041318",
    "interval 'P24856D' 80041318",
    "interval 'P49710D' 80041318",
    "interval 'P99999D' 80041318",
    "interval 'PT2147483647S' 80041318",
    "interval 'PT2147483648S' 80041318",
    "interval 'PT4294967295S' 80041318",
    "interval 'PT1H' 00000000",
    "interval 'PT25H' 00000000",
    "interval 'PT1000H' 80041318",
    "interval 'PT1M' 00000000",
    "interval 'PT59M' 00000000",
    "interval 'PT61M' 00000000",
    "interval 'PT60S' 00000000",
    "interval 'PT59S' 80041318",
    "interval 'PT1S' 80041318",
    "interval 'PT0S' 80041318",
    "interval 'P0D' 80041318",
    "interval 'PT0M' 80041318",
    "interval 'P1Y2M' 80041318",
    "interval 'P1M4DT2H5M' 80041318",
    "interval 'P1DT1H' 00000000",
    "interval 'P1DT4H5M6S' 00000000",
    "interval 'P2M3D' 80041318",
    "interval 'P12M' 80041318",
    "interval 'P11M' 80041318",
    "interval 'P1W' 00000000",
    "interval 'P5W' 80041318",
    "interval 'P1W1D' 00000000",
    "interval 'P1WT1H' 00000000",
    "interval 'P1' 80041318",
    "interval 'P' 80041318",
    "interval '1D' 80041318",
    "interval 'P1DT' 80041318",
    "interval 'P1H' 80041318",
    "interval 'PT1D' 80041318",
    "interval 'PT1S1M' 80041318",
    "interval 'p1d' 80041318",
    "interval ' P1D ' 00000000",
    "interval 'P01D' 00000000",
    "interval 'P+1D' 80041318",
    "interval 'PT1.0S' 80041318",
    "duration 'P1Y' 80041318",
    "duration 'P1M' 80041318",
    "duration 'P1D' 00000000",
    "duration 'P31D' 00000000",
    "duration 'P32D' 00000000",
    "duration 'P365D' 00000000",
    "duration 'P1000D' 00000000",
    "duration 'P9999D' 00000000",
    "duration 'P24855D' 00000000",
    "duration 'P24856D' 80041318",
    "duration 'P49710D' 80041318",
    "duration 'P99999D' 80041318",
    "duration 'PT2147483647S' 00000000",
    "duration 'PT2147483648S' 80041318",
    "duration 'PT4294967295S' 80041318",
    "duration 'PT1H' 00000000",
    "duration 'PT25H' 00000000",
    "duration 'PT1000H' 00000000",
    "duration 'PT1M' 00000000",
    "duration 'PT59M' 00000000",
    "duration 'PT61M' 00000000",
    "duration 'PT60S' 00000000",
    "duration 'PT59S' 80041318",
    "duration 'PT1S' 80041318",
    "duration 'PT0S' 80041318",
    "duration 'P0D' 80041318",
    "duration 'PT0M' 80041318",
    "duration 'P1Y2M' 80041318",
    "duration 'P1M4DT2H5M' 80041318",
    "duration 'P1DT1H' 00000000",
    "duration 'P1DT4H5M6S' 00000000",
    "duration 'P2M3D' 80041318",
    "duration 'P12M' 80041318",
    "duration 'P11M' 80041318",
    "duration 'P1W' 00000000",
    "duration 'P5W' 00000000",
    "duration 'P1W1D' 00000000",
    "duration 'P1WT1H' 00000000",
    "duration 'P1' 80041318",
    "duration 'P' 80041318",
    "duration '1D' 80041318",
    "duration 'P1DT' 80041318",
    "duration 'P1H' 80041318",
    "duration 'PT1D' 80041318",
    "duration 'PT1S1M' 80041318",
    "duration 'p1d' 80041318",
    "duration ' P1D ' 00000000",
    "duration 'P01D' 00000000",
    "duration 'P+1D' 80041318",
    "duration 'PT1.0S' 80041318",
    "enabled 'true' 00000000",
    "enabled 'false' 00000000",
    "enabled '1' 00000000",
    "enabled '0' 00000000",
    "enabled 'TRUE' 80041318",
    "enabled '2' 80041318",
    "enabled ' true ' 00000000",
    "enabled '-1' 80041318",
    "end '2030-01-02T24:00:00' 80041318",
    "end '2030-01-02T23:59:60' 80041318",
    "end '2030-01-02t03:04:05' 80041318",
    "end '2030-01-02T03:04' 00000000",
    "end '2030-01-02T03:04Z' 00000000",
    "end '2030-01-02T03' 80041318",
    "end '2030-01-02T03:04:05-14:00' 00000000",
    "end '2030-01-02T03:04:05+14:01' 00000000",
    "end '2030-01-02T03:04:05z' 80041318",
    "end '2030-01-02T03:04:05+14:00' 00000000",
    "end '2030-01-02T03:04:05+15:00' 80041318",
    "end '2030-01-02T03:04:05-02' 80041318",
    "end '2030-01-02T03:04:05.' 80041318",
    "end '2030-01-02T03:04:05.1234567890' 00000000",
    "end ' 2030-01-02T03:04:05 ' 00000000",
    "end '1500-01-02T03:04:05' 80041318",
    "end '1601-01-01T00:00:00' 00000000",
    "end '9999-12-31T23:59:59' 00000000",
    "end '0000-01-01T00:00:00' 80041318",
    "end '30-01-02T03:04:05' 80041318",
    "end '-2030-01-02T03:04:05' 80041318",
    "day '1' 00000000",
    "day ' 1 ' 00000000",
    "day '01' 00000000",
    "day '+1' 80041318",
    "day '1.0' 80041318",
    "day '' 80041318",
    "day '0x1' 80041318",
    "day '99999999999' 80041318",
    "query '<Value name=\"A\">2</Value>' 00000000",
    "query '<Value name=\"\">2</Value>' 80041318",
    "query '<Value name=\"b\"> 2 </Value>' 00000000",
    "query '<Value name=\"b\" x=\"1\">2</Value>' 80041316",
};

typedef struct _PROPERTY
{
    PCWSTR Name;
    VARTYPE Type;
    PCWSTR Values; /* separated by |, the last one stays */
} PROPERTY;

typedef struct _KIND
{
    TASK_TRIGGER_TYPE2 Type;
    PCWSTR Name;
    const IID *Interface;
    PROPERTY Properties[5];
} KIND;

static const PROPERTY Common[] =
{
    { L"Type", VT_EMPTY },
    { L"Id", VT_BSTR, L"|MyId" },
    { L"ExecutionTimeLimit", VT_BSTR, L"|bad|PT0S|PT30M" },
    { L"StartBoundary", VT_BSTR, L"|bad|2030-01-02T03:04:05Z|2030-01-02T03:04:05" },
    { L"EndBoundary", VT_BSTR, L"bad|2020-01-02T03:04:05|2031-01-02T03:04:05" },
    { L"Enabled", VT_BOOL, L"0|1|-1|0" },
};

static const KIND Kinds[] =
{
    { TASK_TRIGGER_EVENT, L"Event", &IID_IEventTrigger, {
        { L"Subscription", VT_BSTR, L"|bad|<QueryList><Query Id='1'><Select Path='System'>*[System/Level=2]</Select></Query></QueryList>" },
        { L"Delay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_TIME, L"Time", &IID_ITimeTrigger, { { L"RandomDelay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_DAILY, L"Daily", &IID_IDailyTrigger, {
        { L"DaysInterval", VT_I2, L"0|-1|366|2" }, { L"RandomDelay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_WEEKLY, L"Weekly", &IID_IWeeklyTrigger, {
        { L"DaysOfWeek", VT_I2, L"0|128|255|-1|127|42" }, { L"WeeksInterval", VT_I2, L"0|-1|53|2" },
        { L"RandomDelay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_MONTHLY, L"Monthly", &IID_IMonthlyTrigger, {
        { L"DaysOfMonth", VT_I4, L"0|-1|2147483647|-2147483648|1073741829" }, { L"MonthsOfYear", VT_I2, L"0|4096|-1|4095|2049" },
        { L"RunOnLastDayOfMonth", VT_BOOL, L"0|1|-1" }, { L"RandomDelay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_MONTHLYDOW, L"MonthlyDOW", &IID_IMonthlyDOWTrigger, {
        { L"DaysOfWeek", VT_I2, L"0|128|-1|127|42" }, { L"WeeksOfMonth", VT_I2, L"0|16|32|-1|15|5" },
        { L"MonthsOfYear", VT_I2, L"0|4096|-1|4095|2049" }, { L"RunOnLastWeekOfMonth", VT_BOOL, L"0|1|-1" },
        { L"RandomDelay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_IDLE, L"Idle", &IID_IIdleTrigger },
    { TASK_TRIGGER_REGISTRATION, L"Registration", &IID_IRegistrationTrigger, { { L"Delay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_BOOT, L"Boot", &IID_IBootTrigger, { { L"Delay", VT_BSTR, L"|bad|PT5M" } } },
    { TASK_TRIGGER_LOGON, L"Logon", &IID_ILogonTrigger, {
        { L"Delay", VT_BSTR, L"|bad|PT5M" }, { L"UserId", VT_BSTR, L"|nobody\\here|S-1-5-18" } } },
    { TASK_TRIGGER_SESSION_STATE_CHANGE, L"SessionStateChange", &IID_ISessionStateChangeTrigger, {
        { L"Delay", VT_BSTR, L"|bad|PT5M" }, { L"UserId", VT_BSTR, L"|nobody\\here|S-1-5-18" },
        { L"StateChange", VT_I4, L"0|5|6|9|-1|1|2|3|4|7|8" } } },
};

static const PCWSTR Documents[] =
{
    L"<EventTrigger/>", L"<TimeTrigger/>", L"<IdleTrigger/>", L"<BootTrigger/>", L"<SessionStateChangeTrigger/>",
    L"<LogonTrigger/>", L"<RegistrationTrigger/>", L"<CalendarTrigger/>", L"<UnknownTrigger/>",
    L"<EventTrigger id='a'><Subscription>text &lt;b&gt;</Subscription><Delay>PT1M</Delay></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='n'>v</Value><Value name='m'>w</Value></ValueQueries></EventTrigger>",
    L"<TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>PT1M</RandomDelay></TimeTrigger>",
    L"<BootTrigger><Enabled>false</Enabled><Delay>PT1M</Delay></BootTrigger>",
    L"<IdleTrigger><Repetition><Interval>PT5M</Interval><Duration>P1D</Duration></Repetition></IdleTrigger>",
    L"<SessionStateChangeTrigger><StateChange>SessionLock</StateChange></SessionStateChangeTrigger>",
    L"<SessionStateChangeTrigger><UserId>S-1-5-18</UserId><Delay>PT1M</Delay><StateChange>RemoteDisconnect</StateChange></SessionStateChangeTrigger>",
    L"<SessionStateChangeTrigger><StateChange>Other</StateChange></SessionStateChangeTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay/></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek/></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><WeeksInterval>3</WeeksInterval><DaysOfWeek><Sunday/><Friday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth/></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>1</Day><Day>31</Day><Day>Last</Day></DaysOfMonth><Months><January/><December/></Months></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>32</Day></DaysOfMonth><Months><January/></Months></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek/></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>1</Week><Week>Last</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek><Months><March/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>",
    L"<BootTrigger id='1'/><IdleTrigger id='2'/><BootTrigger id='3'/>",
    L"<EventTrigger><Enabled>true</Enabled></EventTrigger>",
    L"<EventTrigger><Subscription/></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='c'>1</Value><Value name='a'>2</Value><Value name='b'>3</Value></ValueQueries></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries/></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><PeriodOfOccurrence>PT1M</PeriodOfOccurrence><NumberOfOccurrences>3</NumberOfOccurrences><MatchingElement>m</MatchingElement></EventTrigger>",
    L"<TimeTrigger><StartBoundary/></TimeTrigger>",
    L"<TimeTrigger><StartBoundary>bad</StartBoundary></TimeTrigger>",
    L"<TimeTrigger><RandomDelay>PT1M</RandomDelay><StartBoundary>2030-01-02T03:04:05</StartBoundary></TimeTrigger>",
    L"<TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>bad</RandomDelay></TimeTrigger>",
    L"<TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><Delay>PT1M</Delay></TimeTrigger>",
    L"<IdleTrigger><Delay>PT1M</Delay></IdleTrigger>",
    L"<BootTrigger><Unknown/></BootTrigger>",
    L"<BootTrigger><Enabled>maybe</Enabled></BootTrigger>",
    L"<LogonTrigger><UserId>nobody\\here</UserId></LogonTrigger>",
    L"<SessionStateChangeTrigger><StateChange>sessionlock</StateChange></SessionStateChangeTrigger>",
    L"<SessionStateChangeTrigger><StateChange>ConsoleConnect</StateChange></SessionStateChangeTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>0</DaysInterval></ScheduleByDay></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>366</DaysInterval></ScheduleByDay></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay/><RandomDelay>PT1M</RandomDelay></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>PT1M</RandomDelay><ScheduleByDay/></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay/><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><WeeksInterval>2</WeeksInterval></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek/></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Someday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek><WeeksInterval>0</WeeksInterval></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><Months><May/></Months></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth/><Months/></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>0</Day></DaysOfMonth><Months><May/></Months></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>4</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><DaysOfWeek><Monday/></DaysOfWeek><Months><May/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>4</Week></Weeks><Months><May/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks/><DaysOfWeek/><Months/></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>5</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek><Months><May/></Months></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Months><May/></Months><DaysOfWeek><Monday/></DaysOfWeek><Weeks><Week>Last</Week></Weeks></ScheduleByMonthDayOfWeek></CalendarTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Value>1</Value></ValueQueries></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='a'>1</Value><Value name='a'>2</Value></ValueQueries></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Value name='b'>1</Value><Value name='B'>2</Value><Value name='a'/></ValueQueries></EventTrigger>",
    L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Other/></ValueQueries></EventTrigger>",
    L"<EventTrigger><Subscription>a &amp; b &quot;c&quot; &apos;d&apos;</Subscription></EventTrigger>",
    L"<EventTrigger><Subscription> s </Subscription></EventTrigger>",
    L"<BootTrigger><Enabled>true</Enabled><Enabled>false</Enabled></BootTrigger>",
    L"<BootTrigger><Enabled>1</Enabled></BootTrigger>",
    L"<BootTrigger><Enabled/></BootTrigger>",
    L"<BootTrigger><Delay>PT1M</Delay><Delay>PT2M</Delay></BootTrigger>",
    L"<BootTrigger><Delay/></BootTrigger>",
    L"<BootTrigger><EndBoundary>bad</EndBoundary></BootTrigger>",
    L"<BootTrigger><EndBoundary>2030-01-02</EndBoundary></BootTrigger>",
    L"<BootTrigger><EndBoundary>2030-01-02T03:04:05Z</EndBoundary></BootTrigger>",
    L"<BootTrigger><EndBoundary>2030-01-02T03:04:05.123+02:00</EndBoundary></BootTrigger>",
    L"<BootTrigger><EndBoundary>2030-13-02T03:04:05</EndBoundary></BootTrigger>",
    L"<BootTrigger><EndBoundary>2030-02-30T03:04:05</EndBoundary></BootTrigger>",
    L"<BootTrigger><ExecutionTimeLimit>bad</ExecutionTimeLimit></BootTrigger>",
    L"<BootTrigger><ExecutionTimeLimit>PT</ExecutionTimeLimit></BootTrigger>",
    L"<BootTrigger><ExecutionTimeLimit>P1Y2M3DT4H5M6S</ExecutionTimeLimit></BootTrigger>",
    L"<BootTrigger><ExecutionTimeLimit>P1W</ExecutionTimeLimit></BootTrigger>",
    L"<BootTrigger><ExecutionTimeLimit>-PT1M</ExecutionTimeLimit></BootTrigger>",
    L"<BootTrigger><ExecutionTimeLimit>PT1.5S</ExecutionTimeLimit></BootTrigger>",
    L"<BootTrigger><Repetition/></BootTrigger>",
    L"<BootTrigger><Repetition><Duration>P1D</Duration></Repetition></BootTrigger>",
    L"<BootTrigger><Repetition><Interval>bad</Interval></Repetition></BootTrigger>",
    L"<BootTrigger><Repetition><Interval>PT5M</Interval><Duration>bad</Duration></Repetition></BootTrigger>",
    L"<BootTrigger><Repetition><Interval>PT5M</Interval><Unknown/></Repetition></BootTrigger>",
    L"<BootTrigger><Repetition><Interval>PT5M</Interval><StopAtDurationEnd>true</StopAtDurationEnd></Repetition></BootTrigger>",
    L"<LogonTrigger><UserId>S-1-5-18</UserId></LogonTrigger>",
    L"<LogonTrigger><UserId/></LogonTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>365</DaysInterval></ScheduleByDay></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>2x</DaysInterval></ScheduleByDay></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><Unknown/></ScheduleByDay></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek><WeeksInterval>52</WeeksInterval></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByWeek><DaysOfWeek><Monday/></DaysOfWeek><WeeksInterval>53</WeeksInterval></ScheduleByWeek></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day></DaysOfMonth><Months/></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day><Day>2</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>last</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day/></DaysOfMonth></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Other/></DaysOfMonth></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonth><DaysOfMonth><Day>2</Day></DaysOfMonth><DaysOfMonth><Day>3</Day></DaysOfMonth></ScheduleByMonth></CalendarTrigger>",
    L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByMonthDayOfWeek><Weeks><Week>0</Week></Weeks><DaysOfWeek><Monday/></DaysOfWeek></ScheduleByMonthDayOfWeek></CalendarTrigger>",
};

static char Text[4096];
static ULONG Line;

static void Add(const char *Format, ...)
{
    size_t Length = strlen(Text);
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Text + Length, sizeof(Text) - Length - 1, Format, Args);
    va_end(Args);
}

static void Check(void)
{
    const char *Want = Line < _countof(Expected) ? Expected[Line] : "(nothing)";

    ok(!strcmp(Text, Want), "line %lu:\n    got  %s\n    want %s\n", Line, Text, Want);
    Line++;
    Text[0] = 0;
}

static HRESULT Invoke(IDispatch *Object, PCWSTR Name, WORD Flags, VARIANT *Argument, VARIANT *Result)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    DISPPARAMS Parameters = { Argument, &Put, Argument ? 1 : 0, Argument ? 1 : 0 };
    EXCEPINFO Exception = { 0 };
    LPOLESTR Names[1] = { (LPOLESTR)Name };
    HRESULT Status;

    Status = IDispatch_GetIDsOfNames(Object, &IID_NULL, Names, 1, 0, &Id);
    if (FAILED(Status)) return Status;
    if (Result) VariantInit(Result);
    Status = IDispatch_Invoke(Object, Id, &IID_NULL, 0, Flags, &Parameters, Result, &Exception, NULL);
    if (Status == DISP_E_EXCEPTION)
    {
        Status = Exception.scode;
        SysFreeString(Exception.bstrSource);
        SysFreeString(Exception.bstrDescription);
        SysFreeString(Exception.bstrHelpFile);
    }
    return Status;
}

static void AddValue(IDispatch *Object, PCWSTR Name)
{
    VARIANT Value;
    HRESULT Status = Invoke(Object, Name, DISPATCH_PROPERTYGET, NULL, &Value);

    if (FAILED(Status)) Add(" get %08lx", Status);
    else if (V_VT(&Value) == VT_BSTR) Add(V_BSTR(&Value) ? " '%ls'" : " (null)%ls", V_BSTR(&Value) ? V_BSTR(&Value) : L"");
    else if (V_VT(&Value) == VT_I2 || V_VT(&Value) == VT_BOOL) Add(" %d", V_I2(&Value));
    else if (V_VT(&Value) == VT_I4) Add(" %ld", V_I4(&Value));
    else Add(" type %d", V_VT(&Value));
    if (SUCCEEDED(Status)) VariantClear(&Value);
}

static void CheckProperty(const KIND *Kind, IDispatch *Trigger, const PROPERTY *Property)
{
    WCHAR Part[256];
    PCWSTR Next = Property->Values, End;
    VARIANT Value;
    HRESULT Status;

    Add("%ls.%ls", Kind->Name, Property->Name);
    AddValue(Trigger, Property->Name);
    Check();
    while (Next)
    {
        End = wcschr(Next, L'|');
        lstrcpynW(Part, Next, End ? (int)(End - Next) + 1 : _countof(Part));
        Next = End ? End + 1 : NULL;
        VariantInit(&Value);
        V_VT(&Value) = Property->Type;
        if (Property->Type == VT_BSTR) V_BSTR(&Value) = SysAllocString(Part);
        else if (Property->Type == VT_I4) V_I4(&Value) = _wtol(Part);
        else V_I2(&Value) = (SHORT)_wtol(Part);
        Status = Invoke(Trigger, Property->Name, DISPATCH_PROPERTYPUT, &Value, NULL);
        Add("%ls.%ls = '%ls' %08lx", Kind->Name, Property->Name, Part, Status);
        AddValue(Trigger, Property->Name);
        Check();
        VariantClear(&Value);
    }
    if (!wcscmp(Property->Name, L"Id"))
    {
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = NULL;
        Status = Invoke(Trigger, L"Id", DISPATCH_PROPERTYPUT, &Value, NULL);
        Add("%ls.Id = null %08lx", Kind->Name, Status);
        AddValue(Trigger, L"Id");
        Check();
        V_BSTR(&Value) = SysAllocString(L"MyId");
        Invoke(Trigger, L"Id", DISPATCH_PROPERTYPUT, &Value, NULL);
        VariantClear(&Value);
    }
}

static void CheckXml(ITaskDefinition *Definition)
{
    PWSTR Start, End, Next;
    HRESULT Status;
    BSTR Xml = NULL;

    Status = ITaskDefinition_get_XmlText(Definition, &Xml);
    if (Status != S_OK || !Xml)
    {
        Add("xml %08lx", Status);
        Check();
        return;
    }
    Start = wcsstr(Xml, L"<Triggers");
    End = wcsstr(Xml, L"</Triggers>");
    ok(Start != NULL, "no triggers in %ls\n", Xml);
    for (; Start && End && Start < End; Start = Next)
    {
        Next = wcschr(Start, L'\n');
        if (!Next) break;
        *Next++ = 0;
        if (Next[-2] == L'\r') Next[-2] = 0;
        Add("xml %ls", Start);
        Check();
    }
    SysFreeString(Xml);
}

static void CheckQueries(ITrigger *Trigger)
{
    ITaskNamedValueCollection *Queries = NULL;
    ITaskNamedValuePair *Pair;
    IEventTrigger *Event;
    LONG Count = -1, i;
    BSTR Name, Value;
    HRESULT Status;

    if (ITrigger_QueryInterface(Trigger, &IID_IEventTrigger, (void **)&Event) != S_OK) return;
    Status = IEventTrigger_get_ValueQueries(Event, &Queries);
    Add("queries %08lx %d", Status, Queries != NULL);
    if (Status == S_OK && Queries)
    {
        ITaskNamedValueCollection_get_Count(Queries, &Count);
        Add(" %ld", Count);
        for (i = 1; i <= Count; i++)
        {
            Name = Value = NULL;
            if (ITaskNamedValueCollection_get_Item(Queries, i, &Pair) != S_OK) break;
            ITaskNamedValuePair_get_Name(Pair, &Name);
            ITaskNamedValuePair_get_Value(Pair, &Value);
            Add(" %ls=%ls", Name, Value);
            SysFreeString(Name);
            SysFreeString(Value);
            ITaskNamedValuePair_Release(Pair);
        }
        ITaskNamedValueCollection_Release(Queries);
    }
    Check();
    IEventTrigger_Release(Event);
}

static void CheckKind(ITaskDefinition *Definition, const KIND *Kind)
{
    static const IID *const Interfaces[] = { &IID_IUnknown, &IID_IDispatch, &IID_ITrigger, &IID_IEventTrigger, &IID_ITimeTrigger,
        &IID_IDailyTrigger, &IID_IWeeklyTrigger, &IID_IMonthlyTrigger, &IID_IMonthlyDOWTrigger, &IID_IIdleTrigger,
        &IID_IRegistrationTrigger, &IID_IBootTrigger, &IID_ILogonTrigger, &IID_ISessionStateChangeTrigger };
    IRepetitionPattern *Repetition, *Again;
    ITaskNamedValueCollection *Queries;
    ITriggerCollection *Triggers;
    IEventTrigger *Event;
    ITrigger *Trigger = NULL;
    IUnknown *Unknown;
    HRESULT Status;
    BSTR Value;
    ULONG i;

    ok(ITaskDefinition_get_Triggers(Definition, &Triggers) == S_OK, "no triggers\n");
    ITriggerCollection_Clear(Triggers);
    Status = ITriggerCollection_Create(Triggers, Kind->Type, &Trigger);
    Add("%ls %08lx", Kind->Name, Status);
    for (i = 0; Status == S_OK && i < _countof(Interfaces); i++)
    {
        BOOL Has = ITrigger_QueryInterface(Trigger, Interfaces[i], (void **)&Unknown) == S_OK;
        Add(" %d", Has);
        if (Has) IUnknown_Release(Unknown);
    }
    Check();
    if (Status != S_OK || !Trigger)
    {
        ITriggerCollection_Release(Triggers);
        return;
    }
    CheckXml(Definition);
    CheckQueries(Trigger);

    for (i = 0; i < _countof(Common); i++)
        CheckProperty(Kind, (IDispatch *)Trigger, &Common[i]);
    for (i = 0; i < _countof(Kind->Properties) && Kind->Properties[i].Name; i++)
        CheckProperty(Kind, (IDispatch *)Trigger, &Kind->Properties[i]);

    if (ITrigger_QueryInterface(Trigger, &IID_IEventTrigger, (void **)&Event) == S_OK)
    {
        if (IEventTrigger_get_ValueQueries(Event, &Queries) == S_OK && Queries)
        {
            BSTR Name = SysAllocString(L"q");

            Value = SysAllocString(L"Event/System/EventRecordID");
            Add("add query %08lx", ITaskNamedValueCollection_Create(Queries, Name, Value, NULL));
            Check();
            SysFreeString(Name);
            SysFreeString(Value);
            ITaskNamedValueCollection_Release(Queries);
        }
        Add("no queries %08lx", IEventTrigger_put_ValueQueries(Event, NULL));
        Check();
        CheckQueries(Trigger);
        IEventTrigger_Release(Event);
    }

    Repetition = Again = NULL;
    Status = ITrigger_get_Repetition(Trigger, &Repetition);
    ITrigger_get_Repetition(Trigger, &Again);
    Add("%ls.Repetition %08lx %d", Kind->Name, Status, Repetition == Again);
    if (Again) IRepetitionPattern_Release(Again);
    if (Repetition)
    {
        Value = SysAllocString(L"PT10M");
        Add(" %08lx", IRepetitionPattern_put_Interval(Repetition, Value));
        SysFreeString(Value);
        Add(" put %08lx", ITrigger_put_Repetition(Trigger, Repetition));
        IRepetitionPattern_Release(Repetition);
    }
    Check();
    CheckXml(Definition);
    Add("%ls.Repetition = null %08lx", Kind->Name, ITrigger_put_Repetition(Trigger, NULL));
    Check();
    ITrigger_Release(Trigger);
    ITriggerCollection_Release(Triggers);
}

static const WCHAR Head[] = L"<?xml version=\"1.0\"?><Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\"><Triggers>";
static const WCHAR Tail[] = L"</Triggers><Actions><Exec><Command>a</Command></Exec></Actions></Task>";

static void CheckDocument(ITaskService *Service, PCWSTR Document)
{
    ITaskDefinition *Definition;
    ITriggerCollection *Triggers;
    TASK_TRIGGER_TYPE2 Type;
    ITrigger *Trigger;
    WCHAR Xml[2048];
    LONG Count = -1;
    HRESULT Status;
    BSTR String;
    ULONG i, k;

    _snwprintf(Xml, _countof(Xml), L"%ls%ls%ls", Head, Document, Tail);
    ok(ITaskService_NewTask(Service, 0, &Definition) == S_OK, "NewTask failed\n");
    String = SysAllocString(Xml);
    Status = ITaskDefinition_put_XmlText(Definition, String);
    SysFreeString(String);
    ITaskDefinition_get_Triggers(Definition, &Triggers);
    ITriggerCollection_get_Count(Triggers, &Count);
    Add("read %ls %08lx %ld", Document, Status, Count);
    Check();
    if (Status == S_OK && Count == 1 && ITriggerCollection_get_Item(Triggers, 1, &Trigger) == S_OK)
    {
        ITrigger_get_Type(Trigger, &Type);
        for (k = 0; k < _countof(Kinds) && Kinds[k].Type != Type; k++);
        Add("%ls", k < _countof(Kinds) ? Kinds[k].Name : L"?");
        for (i = 1; i < _countof(Common); i++)
            AddValue((IDispatch *)Trigger, Common[i].Name);
        for (i = 0; k < _countof(Kinds) && i < _countof(Kinds[k].Properties) && Kinds[k].Properties[i].Name; i++)
            AddValue((IDispatch *)Trigger, Kinds[k].Properties[i].Name);
        Check();
        CheckQueries(Trigger);
        CheckXml(Definition);
        ITrigger_Release(Trigger);
    }
    else if (Count > 1) CheckXml(Definition);
    ITriggerCollection_Release(Triggers);
    ITaskDefinition_Release(Definition);
}

static void CheckLastWeek(ITaskDefinition *Definition)
{
    static const struct { SHORT Weeks; SHORT Last; } Steps[] =
        { { 16, -2 }, { 5, -2 }, { -2, 1 }, { 3, -2 }, { -2, 0 }, { 31, -2 }, { 16, -2 }, { 0, -2 }, { -2, -1 }, { 16, -2 }, { -2, 0 } };
    IMonthlyDOWTrigger *Monthly;
    ITriggerCollection *Triggers;
    ITrigger *Trigger;
    VARIANT_BOOL Last;
    HRESULT Status;
    SHORT Weeks;
    ULONG i;

    ITaskDefinition_get_Triggers(Definition, &Triggers);
    ITriggerCollection_Clear(Triggers);
    if (ITriggerCollection_Create(Triggers, TASK_TRIGGER_MONTHLYDOW, &Trigger) == S_OK)
    {
        ITrigger_QueryInterface(Trigger, &IID_IMonthlyDOWTrigger, (void **)&Monthly);
        for (i = 0; i < _countof(Steps); i++)
        {
            Status = Steps[i].Weeks != -2 ? IMonthlyDOWTrigger_put_WeeksOfMonth(Monthly, Steps[i].Weeks)
                                          : IMonthlyDOWTrigger_put_RunOnLastWeekOfMonth(Monthly, Steps[i].Last);
            Weeks = -3;
            Last = -3;
            IMonthlyDOWTrigger_get_WeeksOfMonth(Monthly, &Weeks);
            IMonthlyDOWTrigger_get_RunOnLastWeekOfMonth(Monthly, &Last);
            Add("weeks %d last %d: %08lx %d %d", Steps[i].Weeks, Steps[i].Last, Status, Weeks, Last);
            Check();
        }
        IMonthlyDOWTrigger_Release(Monthly);
        ITrigger_Release(Trigger);
    }
    ITriggerCollection_Release(Triggers);
}

static void CheckQueryOrder(ITaskDefinition *Definition)
{
    static const PCWSTR Names[] = { L"c", L"a", L"b", L"a", L"B", L"" };
    ITaskNamedValueCollection *Queries;
    ITriggerCollection *Triggers;
    IEventTrigger *Event;
    ITrigger *Trigger;
    BSTR Name, Value;
    ULONG i;

    ITaskDefinition_get_Triggers(Definition, &Triggers);
    ITriggerCollection_Clear(Triggers);
    if (ITriggerCollection_Create(Triggers, TASK_TRIGGER_EVENT, &Trigger) == S_OK)
    {
        ITrigger_QueryInterface(Trigger, &IID_IEventTrigger, (void **)&Event);
        IEventTrigger_get_ValueQueries(Event, &Queries);
        for (i = 0; i < _countof(Names); i++)
        {
            Name = SysAllocString(Names[i]);
            Value = SysAllocStringLen(NULL, 1);
            Value[0] = (WCHAR)(L'1' + i);
            Add("query '%ls' %08lx", Names[i], ITaskNamedValueCollection_Create(Queries, Name, Value, NULL));
            Check();
            SysFreeString(Name);
            SysFreeString(Value);
        }
        CheckQueries(Trigger);
        CheckXml(Definition);
        Add("remove %08lx %08lx %08lx", ITaskNamedValueCollection_Remove(Queries, 0), ITaskNamedValueCollection_Remove(Queries, 1),
            ITaskNamedValueCollection_Remove(Queries, 99));
        Check();
        CheckQueries(Trigger);
        ITaskNamedValueCollection_Release(Queries);
        IEventTrigger_Release(Event);
        ITrigger_Release(Trigger);
    }
    ITriggerCollection_Release(Triggers);
}

static void CheckEnumerator(PCSTR Name, IUnknown *Enumerator, HRESULT Status)
{
    IEnumVARIANT *Enum = NULL, *Clone = NULL;
    VARIANT Values[3];
    ULONG Fetched, i, Total;

    Add("enumerate %s %08lx %d", Name, Status, Enumerator != NULL);
    if (Enumerator)
    {
        Add(" %08lx", IUnknown_QueryInterface(Enumerator, &IID_IEnumVARIANT, (void **)&Enum));
        IUnknown_Release(Enumerator);
    }
    Check();
    if (!Enum) return;
    Fetched = 77;
    for (i = 0; i < _countof(Values); i++) VariantInit(&Values[i]);
    Status = IEnumVARIANT_Next(Enum, 1, Values, &Fetched);
    Add("next 1 %08lx %lu %d", Status, Fetched, V_VT(&Values[0]));
    Check();
    VariantClear(&Values[0]);
    Status = IEnumVARIANT_Clone(Enum, &Clone);
    Add("clone %08lx %d", Status, Clone != NULL);
    Check();
    Fetched = 77;
    Status = IEnumVARIANT_Next(Enum, 3, Values, &Fetched);
    Add("next 3 %08lx %lu %d %d %d", Status, Fetched, V_VT(&Values[0]), V_VT(&Values[1]), V_VT(&Values[2]));
    Check();
    for (i = 0; i < _countof(Values); i++) VariantClear(&Values[i]);
    Fetched = 77;
    Status = IEnumVARIANT_Next(Enum, 1, Values, &Fetched);
    Add("next past the end %08lx %lu %d", Status, Fetched, V_VT(&Values[0]));
    Check();
    VariantClear(&Values[0]);
    if (Clone)
    {
        Fetched = 77;
        Status = IEnumVARIANT_Next(Clone, 1, Values, &Fetched);
        Add("next of the clone %08lx %lu %d", Status, Fetched, V_VT(&Values[0]));
        Check();
        VariantClear(&Values[0]);
        IEnumVARIANT_Release(Clone);
    }
    Status = IEnumVARIANT_Reset(Enum);
    Add("reset %08lx", Status);
    Add(" skip 1 %08lx", IEnumVARIANT_Skip(Enum, 1));
    Add(" skip 1 %08lx", IEnumVARIANT_Skip(Enum, 1));
    Add(" skip 9 %08lx", IEnumVARIANT_Skip(Enum, 9));
    Check();
    IEnumVARIANT_Reset(Enum);
    for (Total = 0; Total < 20 && IEnumVARIANT_Next(Enum, 1, Values, NULL) == S_OK; Total++) VariantClear(&Values[0]);
    Add("all %lu", Total);
    Check();
    IEnumVARIANT_Release(Enum);
}

static void CheckEnumerators(ITaskDefinition *Definition)
{
    ITaskNamedValueCollection *Queries;
    ITriggerCollection *Triggers;
    IActionCollection *Actions;
    IEventTrigger *Event;
    IUnknown *Enumerator;
    ITrigger *Trigger;
    IAction *Action;
    BSTR Text2 = SysAllocString(L"t");
    HRESULT Status;
    ULONG i;

    ITaskDefinition_get_Triggers(Definition, &Triggers);
    ITriggerCollection_Clear(Triggers);
    if (ITriggerCollection_Create(Triggers, TASK_TRIGGER_EVENT, &Trigger) == S_OK)
    {
        ITrigger_QueryInterface(Trigger, &IID_IEventTrigger, (void **)&Event);
        IEventTrigger_get_ValueQueries(Event, &Queries);
        for (i = 0; i < 3; i++) ITaskNamedValueCollection_Create(Queries, Text2, Text2, NULL);
        Enumerator = NULL;
        Status = ITaskNamedValueCollection_get__NewEnum(Queries, &Enumerator);
        CheckEnumerator("queries", Enumerator, Status);
        ITaskNamedValueCollection_Release(Queries);
        IEventTrigger_Release(Event);
        ITrigger_Release(Trigger);
    }
    for (i = 0; i < 2; i++) ITriggerCollection_Create(Triggers, TASK_TRIGGER_BOOT, NULL);
    Enumerator = NULL;
    Status = ITriggerCollection_get__NewEnum(Triggers, &Enumerator);
    CheckEnumerator("triggers", Enumerator, Status);
    ITriggerCollection_Release(Triggers);

    ITaskDefinition_get_Actions(Definition, &Actions);
    for (i = 0; i < 3; i++)
        if (IActionCollection_Create(Actions, TASK_ACTION_EXEC, &Action) == S_OK) IAction_Release(Action);
    Enumerator = NULL;
    Status = IActionCollection_get__NewEnum(Actions, &Enumerator);
    CheckEnumerator("actions", Enumerator, Status);
    IActionCollection_Release(Actions);
    SysFreeString(Text2);
}

static void CheckValues(ITaskService *Service)
{
#define DURATIONS L"P1Y|P1M|P1D|P31D|P32D|P365D|P1000D|P9999D|P24855D|P24856D|P49710D|P99999D|PT2147483647S|PT2147483648S|PT4294967295S|" \
                  L"PT1H|PT25H|PT1000H|PT1M|PT59M|PT61M|PT60S|PT59S|PT1S|PT0S|P0D|PT0M|P1Y2M|P1M4DT2H5M|" \
                  L"P1DT1H|P1DT4H5M6S|P2M3D|P12M|P11M|P1W|P5W|P1W1D|P1WT1H|P1|P|1D|P1DT|P1H|PT1D|PT1S1M|p1d| P1D |P01D|P+1D|PT1.0S"
    static const struct { PCWSTR Name, Before, After, Values; } Rows[] =
    {
        { L"limit", L"<BootTrigger><ExecutionTimeLimit>", L"</ExecutionTimeLimit></BootTrigger>", DURATIONS },
        { L"delay", L"<BootTrigger><Delay>", L"</Delay></BootTrigger>", DURATIONS },
        { L"random delay", L"<TimeTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><RandomDelay>", L"</RandomDelay></TimeTrigger>", DURATIONS },
        { L"interval", L"<BootTrigger><Repetition><Interval>", L"</Interval></Repetition></BootTrigger>", DURATIONS },
        { L"duration", L"<BootTrigger><Repetition><Interval>PT1M</Interval><Duration>", L"</Duration></Repetition></BootTrigger>", DURATIONS },
        { L"enabled", L"<BootTrigger><Enabled>", L"</Enabled></BootTrigger>", L"true|false|1|0|TRUE|2| true |-1" },
        { L"end", L"<BootTrigger><EndBoundary>", L"</EndBoundary></BootTrigger>",
          L"2030-01-02T24:00:00|2030-01-02T23:59:60|2030-01-02t03:04:05|2030-01-02T03:04|2030-01-02T03:04Z|2030-01-02T03|2030-01-02T03:04:05-14:00|2030-01-02T03:04:05+14:01|2030-01-02T03:04:05z|2030-01-02T03:04:05+14:00|"
          L"2030-01-02T03:04:05+15:00|2030-01-02T03:04:05-02|2030-01-02T03:04:05.|2030-01-02T03:04:05.1234567890| 2030-01-02T03:04:05 |"
          L"1500-01-02T03:04:05|1601-01-01T00:00:00|9999-12-31T23:59:59|0000-01-01T00:00:00|30-01-02T03:04:05|-2030-01-02T03:04:05" },
        { L"day", L"<CalendarTrigger><StartBoundary>2030-01-02T03:04:05</StartBoundary><ScheduleByDay><DaysInterval>",
          L"</DaysInterval></ScheduleByDay></CalendarTrigger>", L"1| 1 |01|+1|1.0||0x1|99999999999" },
        { L"query", L"<EventTrigger><Subscription>s</Subscription><ValueQueries><Value name=\"a\">1</Value>", L"</ValueQueries></EventTrigger>",
          L"<Value name=\"A\">2</Value>|<Value name=\"\">2</Value>|<Value name=\"b\"> 2 </Value>|<Value name=\"b\" x=\"1\">2</Value>" },
    };
    ITaskDefinition *Definition;
    WCHAR Xml[2048], Part[128];
    PCWSTR Next, End;
    HRESULT Status;
    BSTR String;
    ULONG i;

    for (i = 0; i < _countof(Rows); i++)
    {
        for (Next = Rows[i].Values; Next; Next = End ? End + 1 : NULL)
        {
            End = wcschr(Next, L'|');
            lstrcpynW(Part, Next, End ? (int)(End - Next) + 1 : _countof(Part));
            _snwprintf(Xml, _countof(Xml), L"%ls%ls%ls%ls%ls", Head, Rows[i].Before, Part, Rows[i].After, Tail);
            ok(ITaskService_NewTask(Service, 0, &Definition) == S_OK, "NewTask failed\n");
            String = SysAllocString(Xml);
            Status = ITaskDefinition_put_XmlText(Definition, String);
            SysFreeString(String);
            Add("%ls '%ls' %08lx", Rows[i].Name, Part, Status);
            Check();
            ITaskDefinition_Release(Definition);
        }
    }
}

START_TEST(Triggers)
{
    VARIANT Empty = { { { VT_EMPTY } } };
    ITaskDefinition *Definition;
    ITaskService *Service;
    HRESULT Status;
    ULONG i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Status = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&Service);
    ok(Status == S_OK, "CoCreateInstance returned %08lx\n", Status);
    if (Status != S_OK) return;
    Status = ITaskService_Connect(Service, Empty, Empty, Empty, Empty);
    ok(Status == S_OK, "Connect returned %08lx\n", Status);
    ok(ITaskService_NewTask(Service, 0, &Definition) == S_OK, "NewTask failed\n");
    for (i = 0; i < _countof(Kinds); i++)
        CheckKind(Definition, &Kinds[i]);
    CheckLastWeek(Definition);
    CheckQueryOrder(Definition);
    CheckEnumerators(Definition);
    ITaskDefinition_Release(Definition);
    for (i = 0; i < _countof(Documents); i++)
        CheckDocument(Service, Documents[i]);
    CheckValues(Service);
    ok(Line == _countof(Expected), "%lu lines, expected %u\n", Line, (UINT)_countof(Expected));
    ITaskService_Release(Service);
    CoUninitialize();
}
