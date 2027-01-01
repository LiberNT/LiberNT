/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the tray clock across midnight with the Plasma calendar open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "traywndhost.h"
#include "base/shell/explorer/plasmaclock.cpp"
#include "base/shell/explorer/trayclock.cpp"
#include <hostcheck.h>

static SYSTEMTIME Now;
static BOOL Visible;
static UINT Redraws;

HBITMAP ShellComposePlasmaDialog(HLNTSTYLE, INT, INT, UINT, DWORD, PFN_SHELL_PLASMA_CONTENT, PVOID)
{
    Redraws++;
    return NULL;
}

UINT TrayNotifications_GetUnread(VOID) { return 0; }

extern "C"
{
VOID WINAPI GetLocalTime(LPSYSTEMTIME Time) { *Time = Now; }
int WINAPI GetTimeFormatW(LCID, DWORD, const SYSTEMTIME *, LPCWSTR, LPWSTR, int) { return 0; }
int WINAPI GetDateFormatW(LCID, DWORD, const SYSTEMTIME *, LPCWSTR, LPWSTR, int) { return 0; }
BOOL WINAPI IsWindow(HWND) { return TRUE; }
BOOL WINAPI IsWindowVisible(HWND Window) { return Window == (HWND)2 && Visible; }
HDC WINAPI GetDC(HWND) { return NULL; }
BOOL WINAPI GetClientRect(HWND, LPRECT) { return FALSE; }
HWND WINAPI GetParent(HWND) { return NULL; }
BOOL WINAPI IsThemeActive(void) { return FALSE; }
BOOL WINAPI InvalidateRect(HWND, const RECT *, BOOL) { return TRUE; }
LRESULT WINAPI SendMessageW(HWND, UINT, WPARAM, LPARAM) { return 0; }
}

static void Tick(CTrayClockWnd &Clock, WORD Year, WORD Month, WORD Day)
{
    Now.wYear = Year;
    Now.wMonth = Month;
    Now.wDay = Day;
    Clock.Update();
}

int main()
{
    /* Never destroyed: their windows are not real */
    CTrayClockWnd &Clock = *new CComObject<CTrayClockWnd>;
    CPlasmaClockWnd &Calendar = *new CPlasmaClockWnd;

    Clock.m_hWnd = (HWND)1;
    Tick(Clock, 2026, 12, 31);
    HOST_CHECK(Clock.LocalTime.wYear == 2026 && Clock.LocalTime.wDay == 31);

    Calendar.m_hWnd = (HWND)2;
    Calendar.m_Style = (HLNTSTYLE)1;
    Calendar.m_Engine = (const SHELL_THEME_ENGINE *)1;
    Calendar.m_Now = Now;
    Calendar.m_Selected = Now;
    Calendar.m_Selected.wDay = 30;
    Calendar.m_Year = 2026;
    Calendar.m_Month = 12;
    Calendar.m_Cells[0] = {2026, 12, 30, TRUE};
    Calendar.m_Cells[1] = {2026, 12, 31, TRUE};
    Calendar.m_Cells[2] = {2027, 1, 1, FALSE};
    g_pPlasmaClock = &Calendar;
    Visible = TRUE;
    Clock.Update();
    HOST_CHECK(Redraws == 0 && Calendar.CellHighlight(1) == 255);

    Tick(Clock, 2027, 1, 1);
    HOST_CHECK(Calendar.CellHighlight(1) == 0);
    HOST_CHECK(Calendar.CellHighlight(2) == 255);
    HOST_CHECK(Calendar.CellHighlight(0) == 153);
    HOST_CHECK(Calendar.m_View == PCV_DAYS && Calendar.m_Year == 2026 && Calendar.m_Month == 12);
    Clock.Update();
    HOST_CHECK(Redraws == 1);

    Calendar.m_View = PCV_MONTHS;
    Tick(Clock, 2026, 2, 28);
    HOST_CHECK(Calendar.m_View == PCV_MONTHS && Calendar.CellHighlight(1) == 255);
    Tick(Clock, 2026, 3, 28);
    HOST_CHECK(Calendar.CellHighlight(2) == 255 && Calendar.CellHighlight(11) == 153);

    Calendar.m_View = PCV_YEARS;
    Tick(Clock, 2025, 3, 28);
    HOST_CHECK(Calendar.m_View == PCV_YEARS && Calendar.CellHighlight(6) == 255);
    HOST_CHECK(Calendar.CellHighlight(7) == 153 && Redraws == 4);
    Visible = FALSE;
    Tick(Clock, 2025, 3, 29);
    HOST_CHECK(Redraws == 4 && Calendar.m_Now.wDay == 28);
    return HOST_CHECK_DONE();
}
