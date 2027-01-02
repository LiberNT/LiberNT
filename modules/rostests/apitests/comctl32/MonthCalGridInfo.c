/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests MCM_GETCALENDARGRIDINFO validation, calendar math and hit-test date sanity
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"
#include <stdio.h>
#include <windows.h>
#include <commctrl.h>

static HWND MonthCal;
static HINSTANCE Instance;

static BOOL
DaysInMonth(INT year, INT month)
{
    static const INT days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0))
        return 29;
    return days[month - 1];
}

/* A valid Gregorian date: the hit-test sign bug produced impossible dates like April 31 */
static BOOL
DateIsValid(const SYSTEMTIME *st)
{
    if (st->wMonth < 1 || st->wMonth > 12)
        return FALSE;
    if (st->wDay < 1 || st->wDay > DaysInMonth(st->wYear, st->wMonth))
        return FALSE;
    return TRUE;
}

/* Day of week consistency: the hit-test rollover left a stale wDayOfWeek from the first of the month */
static LONG
DateOrdinal(INT year, INT month, INT day)
{
    LONG ordinal = day;
    INT y, m;

    for (y = 1; y < year; y++)
        ordinal += 365 + ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0);
    for (m = 1; m < month; m++)
        ordinal += DaysInMonth(year, m);
    return ordinal;
}

static INT
CalcDayOfWeek(INT year, INT month, INT day)
{
    /* 2020-01-01 was a Wednesday (3 with Sunday = 0) */
    LONG delta = DateOrdinal(year, month, day) - DateOrdinal(2020, 1, 1);
    return (INT)((3 + delta) % 7 + 7) % 7;
}

static VOID
FillGridInfo(MCGRIDINFO *info, DWORD part, DWORD flags)
{
    ZeroMemory(info, sizeof(*info));
    info->cbSize = sizeof(*info);
    info->dwPart = part;
    info->dwFlags = flags;
}

START_TEST(MonthCalGridInfo)
{
    MCGRIDINFO info;
    MCHITTESTINFO hit;
    SYSTEMTIME range[2];
    WCHAR name[80];
    RECT cell;
    BOOL ret;

    Instance = GetModuleHandleW(NULL);
    InitCommonControls();

    MonthCal = CreateWindowExW(0, MONTHCAL_CLASSW, L"", WS_POPUP | WS_VISIBLE,
                               0, 0, 300, 250, NULL, NULL, Instance, NULL);
    ok(MonthCal != NULL, "The month calendar could not be created: %lu\n", GetLastError());
    if (!MonthCal)
    {
        skip("No month calendar control\n");
        return;
    }

    /* The control validates the structure size */
    FillGridInfo(&info, MCGIP_CALENDARCONTROL, MCGIF_RECT);
    info.cbSize = sizeof(info) - 1;
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret == FALSE, "MCM_GETCALENDARGRIDINFO accepted a wrong cbSize\n");

    /* A name request without a buffer is rejected */
    FillGridInfo(&info, MCGIP_CALENDARCONTROL, MCGIF_NAME);
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret == FALSE, "MCM_GETCALENDARGRIDINFO accepted MCGIF_NAME without a buffer\n");

    /* Calendar parts validate the calendar index */
    FillGridInfo(&info, MCGIP_CALENDAR, MCGIF_RECT);
    info.iCalendar = 5;
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret == FALSE, "MCM_GETCALENDARGRIDINFO accepted out-of-range iCalendar\n");

    /* The control part reports the visible month range starting at midnight */
    FillGridInfo(&info, MCGIP_CALENDARCONTROL, MCGIF_DATE | MCGIF_RECT);
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret != FALSE, "MCGIP_CALENDARCONTROL was rejected\n");
    if (ret)
    {
        ok(info.stStart.wHour == 0 && info.stStart.wMinute == 0 && info.stStart.wSecond == 0,
           "the visible range does not start at midnight (%02d:%02d)\n", info.stStart.wHour, info.stStart.wMinute);
        ok(DateIsValid(&info.stStart), "the visible range start is not a valid date\n");
        ok(DateIsValid(&info.stEnd), "the visible range end is not a valid date\n");
        ok(info.rc.right > info.rc.left && info.rc.bottom > info.rc.top,
           "the control rectangle is empty\n");
    }

    /* Row zero of the first calendar starts on the first of the month and spans exactly a week */
    FillGridInfo(&info, MCGIP_CALENDARROW, MCGIF_DATE | MCGIF_RECT);
    info.iCalendar = 0;
    info.iRow = 0;
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret != FALSE, "MCGIP_CALENDARROW row 0 was rejected\n");
    if (ret)
    {
        ok(info.stStart.wDay == 1, "row 0 starts on day %d instead of the first of the month\n", info.stStart.wDay);
        ok(info.stEnd.wDay == 7, "row 0 ends on day %d instead of the seventh\n", info.stEnd.wDay);
        ok(info.stStart.wMonth == info.stEnd.wMonth && info.stStart.wYear == info.stEnd.wYear,
           "row 0 crosses a month boundary\n");
    }

    /* The footer carries today's date; it does not exist with MCS_NOTODAY */
    FillGridInfo(&info, MCGIP_FOOTER, MCGIF_DATE);
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret != FALSE, "MCGIP_FOOTER was rejected although the control shows today\n");
    if (ret)
    {
        SYSTEMTIME today;
        GetLocalTime(&today);
        ok(info.stStart.wYear == today.wYear && info.stStart.wMonth == today.wMonth &&
           info.stStart.wDay == today.wDay, "the footer does not carry today's date\n");
    }

    /* The calendar header names the month */
    FillGridInfo(&info, MCGIP_CALENDARHEADER, MCGIF_NAME);
    info.iCalendar = 0;
    info.pszName = name;
    info.cchName = ARRAYSIZE(name);
    name[0] = 0;
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret != FALSE, "MCGIP_CALENDARHEADER name request was rejected\n");
    if (ret)
        ok(name[0] != 0, "the calendar header name is empty\n");

    /* Hit-testing the center of every grid cell must produce valid dates with consistent weekdays */
    FillGridInfo(&info, MCGIP_CALENDARBODY, MCGIF_RECT);
    info.iCalendar = 0;
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    ok(ret != FALSE, "MCGIP_CALENDARBODY was rejected\n");

    cell = info.rc;
    if (ret && cell.right > cell.left && cell.bottom > cell.top)
    {
        INT bad_dates = 0, bad_dows = 0, hits = 0;
        INT row, col;

        for (row = 0; row < 6; row++)
        {
            for (col = 0; col < 7; col++)
            {
                ZeroMemory(&hit, sizeof(hit));
                hit.cbSize = sizeof(hit);
                hit.pt.x = cell.left + (cell.right - cell.left) * (2 * col + 1) / 14;
                hit.pt.y = cell.top + (cell.bottom - cell.top) * (2 * row + 1) / 12;
                SendMessageW(MonthCal, MCM_HITTEST, 0, (LPARAM)&hit);
                /* MCHT_CALENDARDAY (weekday row) and MCHT_CALENDARDATE both carry a date:
                   the weekday-row conversion had the sign error that produced impossible dates */
                if ((hit.uHit & (MCHT_CALENDARDATE | MCHT_CALENDARDAY)) == MCHT_CALENDARDATE ||
                    (hit.uHit & (MCHT_CALENDARDATE | MCHT_CALENDARDAY)) == MCHT_CALENDARDAY)
                {
                    hits++;
                    if (!DateIsValid(&hit.st))
                        bad_dates++;
                    else if (CalcDayOfWeek(hit.st.wYear, hit.st.wMonth, hit.st.wDay) != hit.st.wDayOfWeek)
                        bad_dows++;
                }
            }
        }
        ok(hits > 20, "only %d calendar areas answered the hit test\n", hits);
        ok(bad_dates == 0, "%d hit-test results are impossible dates (the prev-month sign error)\n", bad_dates);
        ok(bad_dows == 0, "%d hit-test results carry a stale day of week\n", bad_dows);
    }
    else
    {
        skip("No calendar body geometry\n");
    }

    /* The first visible month range of GetMonthRange must be valid dates too */
    ret = (BOOL)SendMessageW(MonthCal, MCM_GETMONTHRANGE, GMR_VISIBLE, (LPARAM)range);
    ok(ret != 0, "MCM_GETMONTHRANGE failed\n");
    if (ret)
    {
        ok(DateIsValid(&range[0]), "the first visible date is invalid\n");
        ok(DateIsValid(&range[1]), "the last visible date is invalid\n");
    }

    DestroyWindow(MonthCal);
}
