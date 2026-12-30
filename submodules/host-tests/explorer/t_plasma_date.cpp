/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the tray clock across midnight with the Plasma calendar open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <cassert>

using INT = int;
using BOOL = int;
using BYTE = unsigned char;
using VOID = void;
enum { FALSE, TRUE };
enum { PCV_DAYS, PCV_MONTHS, PCV_YEARS };
enum { PCH_NONE, PCH_CELL };
struct SYSTEMTIME { int wYear, wMonth, wDay; };
struct PCCELL { int Year, Month, Day; BOOL Enabled; };

struct CPlasmaClockWnd
{
    SYSTEMTIME m_Now, m_Selected;
    INT m_Year, m_Month, m_View, m_HotKind, m_HotIndex;
    PCCELL m_Cells[3];
    int Redraws;
    void Redraw() { ++Redraws; }

#include "plasma_cells.h"
};

static SYSTEMTIME Now;
static CPlasmaClockWnd *g_pPlasmaClock;
static BOOL Visible;
static BOOL PlasmaClock_IsOpen() { return g_pPlasmaClock && Visible; }
static void GetLocalTime(SYSTEMTIME *Time) { *Time = Now; }

#include "plasma_update.h"

struct CTrayClockWnd
{
    SYSTEMTIME LocalTime;
    void UpdateWnd() {}
    void Update();
};

#include "tray_update.h"

int main()
{
    CTrayClockWnd Clock = {};
    CPlasmaClockWnd Calendar = {};
    Now = {2026, 12, 31};
    Clock.Update();
    Calendar.m_Now = Now;
    Calendar.m_Selected = {2026, 12, 30};
    Calendar.m_Year = 2026;
    Calendar.m_Month = 12;
    Calendar.m_Cells[0] = {2026, 12, 30, TRUE};
    Calendar.m_Cells[1] = {2026, 12, 31, TRUE};
    Calendar.m_Cells[2] = {2027, 1, 1, FALSE};
    g_pPlasmaClock = &Calendar;
    Visible = TRUE;
    Clock.Update();
    assert(Calendar.Redraws == 0 && Calendar.CellHighlight(1) == 255);

    Now = {2027, 1, 1};
    Clock.Update();
    assert(Calendar.CellHighlight(1) == 0);
    assert(Calendar.CellHighlight(2) == 255);
    assert(Calendar.CellHighlight(0) == 153);
    assert(Calendar.m_View == PCV_DAYS && Calendar.m_Year == 2026 && Calendar.m_Month == 12);
    Clock.Update();
    assert(Calendar.Redraws == 1);

    Calendar.m_View = PCV_MONTHS;
    Now = {2026, 2, 28};
    Clock.Update();
    assert(Calendar.m_View == PCV_MONTHS && Calendar.CellHighlight(1) == 255);
    Now = {2026, 3, 28};
    Clock.Update();
    assert(Calendar.CellHighlight(2) == 255 && Calendar.CellHighlight(11) == 153);

    Calendar.m_View = PCV_YEARS;
    Now = {2025, 3, 28};
    Clock.Update();
    assert(Calendar.m_View == PCV_YEARS && Calendar.CellHighlight(6) == 255);
    assert(Calendar.CellHighlight(7) == 153 && Calendar.Redraws == 4);
    Visible = FALSE;
    Now = {2025, 3, 29};
    Clock.Update();
    assert(Calendar.Redraws == 4);
    return 0;
}
