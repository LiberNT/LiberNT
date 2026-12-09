/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calendar pop-up of the clock laid out like the Plasma digital clock, drawn from the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <windowsx.h>
#include <libernt/dwmframe.h>
#include "plasmapopup.h"

enum PCHIT
{
    PCH_NONE,
    PCH_CONFIGURE,
    PCH_PIN,
    PCH_TAB,
    PCH_PREVIOUS,
    PCH_TODAY,
    PCH_NEXT,
    PCH_CELL
};

enum PCVIEW
{
    PCV_DAYS,
    PCV_MONTHS,
    PCV_YEARS
};

enum
{
    PC_TIMER_ANIM = 1,
    PC_DAY_CELLS = 42
};

static INT
PcDaysInMonth(INT Year, INT Month)
{
    static const INT Days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    if (Month == 2 && ((Year % 4 == 0 && Year % 100 != 0) || Year % 400 == 0))
        return 29;
    return Days[Month - 1];
}

static INT
PcDayOfWeek(INT Year, INT Month, INT Day)
{
    static const INT Offsets[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };

    if (Month < 3)
        Year--;
    return (Year + Year / 4 - Year / 100 + Year / 400 + Offsets[Month - 1] + Day) % 7;
}

static INT
PcRoundedIconSize(INT Size)
{
    if (Size < 16)
        return Size;
    if (Size < 22)
        return 16;
    if (Size < 32)
        return 22;
    if (Size < 48)
        return 32;
    if (Size < 64)
        return 48;
    return Size;
}

struct PCCELL
{
    INT Year;
    INT Month;
    INT Day;
    BOOL Enabled;
};

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED> CPlasmaClockTraits;

class CPlasmaClockWnd : public CWindowImpl<CPlasmaClockWnd, CWindow, CPlasmaClockTraits>, public CPlasmaPainter
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaDigitalClock", 0, COLOR_WINDOW)

    HWND m_hwndPanel;
    RECT m_rcAnchor;
    HFONT m_hFont;
    HFONT m_hTitle;
    HFONT m_hWeekday;
    HFONT m_hDay;
    HFONT m_hMonth;
    INT m_FontH;
    INT m_TitleH;
    LNT_FRAME_MARGINS m_Dialog;
    LNT_FRAME_MARGINS m_Tool;
    LNT_FRAME_MARGINS m_Tab;
    PCWSTR m_ToolHover;
    PCWSTR m_ToolPressed;
    SIZE m_HLine;
    SIZE m_VLine;
    DWORD m_Borders;
    UINT m_uEdge;
    SIZE m_Size;
    RECT m_rcBox;
    RECT m_rcHeading;
    RECT m_rcTitle;
    RECT m_rcConfigure;
    RECT m_rcPin;
    RECT m_rcTabs;
    RECT m_rcPrevious;
    RECT m_rcToday;
    RECT m_rcNext;
    RECT m_rcSwipe;
    INT m_ToolW;
    INT m_ToolH;
    PCVIEW m_View;
    INT m_Year;
    INT m_Month;
    SYSTEMTIME m_Selected;
    SYSTEMTIME m_Now;
    INT m_FirstDay;
    PCCELL m_Cells[PC_DAY_CELLS];
    PCHIT m_HotKind;
    INT m_HotIndex;
    PCHIT m_PressKind;
    INT m_PressIndex;
    BOOL m_bPinned;
    BOOL m_bTracking;
    INT m_WheelRest;
    POINT m_ptFinal;
    INT m_SlideLen;
    ULONGLONG m_AnimT0;
    ULONGLONG m_LastDismiss;

    CPlasmaClockWnd() :
        m_hwndPanel(NULL), m_hFont(NULL), m_hTitle(NULL), m_hWeekday(NULL), m_hDay(NULL), m_hMonth(NULL), m_FontH(0),
        m_TitleH(0), m_ToolHover(NULL), m_ToolPressed(NULL), m_Borders(LNT_FRAME_BORDER_ALL), m_uEdge(ABE_BOTTOM),
        m_ToolW(0), m_ToolH(0), m_View(PCV_DAYS), m_Year(0), m_Month(1), m_FirstDay(0), m_HotKind(PCH_NONE),
        m_HotIndex(-1), m_PressKind(PCH_NONE), m_PressIndex(-1), m_bPinned(FALSE), m_bTracking(FALSE), m_WheelRest(0),
        m_SlideLen(0), m_AnimT0(0), m_LastDismiss(0)
    {
        ZeroMemory(&m_rcAnchor, sizeof(m_rcAnchor));
        ZeroMemory(&m_Dialog, sizeof(m_Dialog));
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        ZeroMemory(&m_Tab, sizeof(m_Tab));
        ZeroMemory(&m_HLine, sizeof(m_HLine));
        ZeroMemory(&m_VLine, sizeof(m_VLine));
        ZeroMemory(&m_Size, sizeof(m_Size));
        ZeroMemory(&m_Selected, sizeof(m_Selected));
        ZeroMemory(&m_Now, sizeof(m_Now));
        ZeroMemory(m_Cells, sizeof(m_Cells));
        ZeroMemory(&m_ptFinal, sizeof(m_ptFinal));
        SetRectEmpty(&m_rcBox);
        SetRectEmpty(&m_rcHeading);
        SetRectEmpty(&m_rcTitle);
        SetRectEmpty(&m_rcConfigure);
        SetRectEmpty(&m_rcPin);
        SetRectEmpty(&m_rcTabs);
        SetRectEmpty(&m_rcPrevious);
        SetRectEmpty(&m_rcToday);
        SetRectEmpty(&m_rcNext);
        SetRectEmpty(&m_rcSwipe);
    }

    ~CPlasmaClockWnd()
    {
        DeleteFonts();
    }

    VOID DeleteFonts()
    {
        HFONT *Fonts[] = { &m_hFont, &m_hTitle, &m_hWeekday, &m_hDay, &m_hMonth };

        for (UINT i = 0; i < _countof(Fonts); i++)
        {
            if (*Fonts[i])
                DeleteObject(*Fonts[i]);
            *Fonts[i] = NULL;
        }
    }

    HFONT ScaledFont(const LOGFONTW &Base, INT Percent, LONG Weight)
    {
        LOGFONTW Font = Base;

        Font.lfHeight = MulDiv(Base.lfHeight, Percent, 100);
        Font.lfWeight = Weight;
        return CreateFontIndirectW(&Font);
    }

    HFONT PixelFont(const LOGFONTW &Base, INT Pixels)
    {
        LOGFONTW Font = Base;

        Font.lfHeight = -Pixels;
        Font.lfWeight = FW_NORMAL;
        return CreateFontIndirectW(&Font);
    }

    INT LabelPixels(const LOGFONTW &Base, INT CellH, INT Divisor)
    {
        double Heading = abs(Base.lfHeight) * 1.35;

        return (INT)(max(Heading, (double)CellH / Divisor) + 0.5);
    }

    VOID Layout()
    {
        LOGFONTW Base;
        INT Grid = Sc(18), IconSm = Sc(22), Spacing = Sc(5), Labels, Content, ContentH, TitleRow, ViewRow, TabH;
        INT TodayW, Header, CellH;
        HDC hdc;
        WCHAR szToday[32];

        DeleteFonts();
        MessageFont(&Base);
        m_hFont = CreateFontIndirectW(&Base);
        m_hTitle = ScaledFont(Base, 135, FW_NORMAL);
        m_hWeekday = ScaledFont(Base, 120, FW_SEMIBOLD);
        m_FontH = LineHeight(m_hFont);
        m_TitleH = LineHeight(m_hTitle);

        FrameMargins(L"dialogs/background", NULL, &m_Dialog);
        m_ToolHover = FirstPrefix(L"widgets/button", L"toolbutton-hover", L"normal");
        m_ToolPressed = FirstPrefix(L"widgets/button", L"toolbutton-pressed", L"pressed");
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        if (m_ToolHover)
            FrameMargins(L"widgets/button", m_ToolHover, &m_Tool);
        FrameMargins(L"widgets/tabbar", L"north-active-tab", &m_Tab);
        if (m_Engine->ElementSize(m_Style, L"widgets/line", L"horizontal-line", m_Dpi, &m_HLine) != S_OK)
            m_HLine.cy = 0;
        if (m_Engine->ElementSize(m_Style, L"widgets/line", L"vertical-line", m_Dpi, &m_VLine) != S_OK)
            m_VLine.cx = 0;
        m_ToolW = max(Grid, IconSm) + m_Tool.Left + m_Tool.Right;
        m_ToolH = max(Grid, IconSm) + m_Tool.Top + m_Tool.Bottom;

        Labels = PcRoundedIconSize(m_FontH);
        Content = Labels * 35;
        ContentH = max(Grid * 25, Labels * 25);
        if (m_uEdge == ABE_LEFT || m_uEdge == ABE_RIGHT)
            Content += 1;
        else
            ContentH += 1;
        m_Size.cx = Content + m_Dialog.Left + m_Dialog.Right;
        m_Size.cy = ContentH + m_Dialog.Top + m_Dialog.Bottom;
        SetRect(&m_rcBox, m_Dialog.Left + (m_uEdge == ABE_LEFT ? 1 : 0), m_Dialog.Top + (m_uEdge == ABE_TOP ? 1 : 0),
                m_Dialog.Left + Content - (m_uEdge == ABE_RIGHT ? 1 : 0),
                m_Dialog.Top + ContentH - (m_uEdge == ABE_BOTTOM ? 1 : 0));

        TitleRow = max(m_ToolH, m_TitleH);
        TabH = m_FontH + m_Tab.Top + m_Tab.Bottom;
        ViewRow = max(TabH, m_ToolH);
        Header = TitleRow + Sc(4) + ViewRow;
        SetRect(&m_rcHeading, 0, 0, m_Size.cx, m_rcBox.top + Header);
        SetRect(&m_rcPin, m_rcBox.right - m_ToolW, m_rcBox.top + (TitleRow - m_ToolH) / 2, m_rcBox.right,
                m_rcBox.top + (TitleRow - m_ToolH) / 2 + m_ToolH);
        SetRect(&m_rcConfigure, m_rcPin.left - Spacing - m_ToolW, m_rcPin.top, m_rcPin.left - Spacing, m_rcPin.bottom);
        SetRect(&m_rcTitle, m_rcBox.left + Sc(8), m_rcBox.top, m_rcConfigure.left, m_rcBox.top + TitleRow);

        LoadStringW(hExplorerInstance, IDS_PC_TODAY, szToday, _countof(szToday));
        hdc = GetDC();
        TodayW = TextWidth(hdc, m_hFont, szToday) + m_Tool.Left + m_Tool.Right;
        ReleaseDC(hdc);
        {
            INT RowTop = m_rcBox.top + TitleRow + Sc(4);
            INT ToolTop = RowTop + (ViewRow - m_ToolH) / 2;
            INT TodayH = max(Grid, m_FontH) + m_Tool.Top + m_Tool.Bottom;
            INT TodayTop = RowTop + (ViewRow - TodayH) / 2;

            SetRect(&m_rcNext, m_rcBox.right - m_ToolW, ToolTop, m_rcBox.right, ToolTop + m_ToolH);
            SetRect(&m_rcToday, m_rcNext.left - TodayW, TodayTop, m_rcNext.left, TodayTop + TodayH);
            SetRect(&m_rcPrevious, m_rcToday.left - m_ToolW, ToolTop, m_rcToday.left, ToolTop + m_ToolH);
            SetRect(&m_rcTabs, m_rcBox.left, RowTop + ViewRow - TabH, m_rcPrevious.left, RowTop + ViewRow);
        }
        SetRect(&m_rcSwipe, m_rcBox.left, m_rcBox.top + Header, m_rcBox.right, m_rcBox.bottom);

        CellH = (m_rcSwipe.bottom - m_rcSwipe.top - m_TitleH - 7) / 7;
        m_hDay = PixelFont(Base, LabelPixels(Base, CellH, 3));
        CellH = (m_rcSwipe.bottom - m_rcSwipe.top - m_TitleH - 4) / 4;
        m_hMonth = PixelFont(Base, LabelPixels(Base, CellH, 6));
    }

    RECT TabRect(INT i)
    {
        RECT rc = m_rcTabs;
        INT Width = m_rcTabs.right - m_rcTabs.left;

        rc.left = m_rcTabs.left + MulDiv(Width, i, 3);
        rc.right = m_rcTabs.left + MulDiv(Width, i + 1, 3);
        return rc;
    }

    INT Columns() const
    {
        return m_View == PCV_DAYS ? 7 : 3;
    }

    INT Rows() const
    {
        return m_View == PCV_DAYS ? 7 : 4;
    }

    INT CellWidth() const
    {
        INT Columns2 = Columns();

        return (m_rcSwipe.right - m_rcSwipe.left - (Columns2 + 1)) / Columns2;
    }

    INT CellHeight() const
    {
        INT Rows2 = Rows();

        return (m_rcSwipe.bottom - m_rcSwipe.top - m_TitleH - Rows2) / Rows2;
    }

    RECT GridCell(INT Row, INT Column)
    {
        INT CellW = CellWidth(), CellH = CellHeight(), Columns2 = Columns();
        INT Left = m_rcSwipe.right - 1 - (Columns2 * CellW + (Columns2 - 1));
        RECT rc;

        rc.left = Left + Column * (CellW + 1);
        rc.top = m_rcSwipe.top + Row * (CellH + 1);
        rc.right = rc.left + CellW;
        rc.bottom = rc.top + CellH;
        return rc;
    }

    RECT CellRect(INT i)
    {
        if (m_View == PCV_DAYS)
            return GridCell(1 + i / 7, i % 7);
        return GridCell(i / 3, i % 3);
    }

    INT CellCount() const
    {
        return m_View == PCV_DAYS ? PC_DAY_CELLS : 12;
    }

    VOID BuildDays()
    {
        INT Leading = (PcDayOfWeek(m_Year, m_Month, 1) + 7 - m_FirstDay) % 7, PrevYear = m_Year, PrevMonth = m_Month - 1;
        INT NextYear = m_Year, NextMonth = m_Month + 1, Days = PcDaysInMonth(m_Year, m_Month), PrevDays;

        if (Leading == 0)
            Leading = 7;
        if (PrevMonth < 1)
        {
            PrevMonth = 12;
            PrevYear--;
        }
        if (NextMonth > 12)
        {
            NextMonth = 1;
            NextYear++;
        }
        PrevDays = PcDaysInMonth(PrevYear, PrevMonth);
        for (INT i = 0; i < PC_DAY_CELLS; i++)
        {
            PCCELL *Cell = &m_Cells[i];

            if (i < Leading)
            {
                Cell->Year = PrevYear;
                Cell->Month = PrevMonth;
                Cell->Day = PrevDays - Leading + 1 + i;
                Cell->Enabled = FALSE;
            }
            else if (i - Leading < Days)
            {
                Cell->Year = m_Year;
                Cell->Month = m_Month;
                Cell->Day = i - Leading + 1;
                Cell->Enabled = TRUE;
            }
            else
            {
                Cell->Year = NextYear;
                Cell->Month = NextMonth;
                Cell->Day = i - Leading - Days + 1;
                Cell->Enabled = FALSE;
            }
        }
    }

    BOOL CellEnabled(INT i)
    {
        if (m_View == PCV_DAYS)
            return m_Cells[i].Enabled;
        if (m_View == PCV_YEARS)
            return i != 0 && i != 11;
        return TRUE;
    }

    INT DecadeYear(INT i) const
    {
        return m_Year - m_Year % 10 - 1 + i;
    }

    BYTE CellHighlight(INT i)
    {
        BOOL bToday, bSelected;

        if (m_View == PCV_DAYS)
        {
            const PCCELL *Cell = &m_Cells[i];

            bToday = Cell->Year == m_Now.wYear && Cell->Month == m_Now.wMonth && Cell->Day == m_Now.wDay;
            bSelected = Cell->Year == m_Selected.wYear && Cell->Month == m_Selected.wMonth &&
                        Cell->Day == m_Selected.wDay;
        }
        else if (m_View == PCV_MONTHS)
        {
            bToday = m_Year == m_Now.wYear && i + 1 == m_Now.wMonth;
            bSelected = m_Year == m_Selected.wYear && i + 1 == m_Selected.wMonth;
        }
        else
        {
            bToday = DecadeYear(i) == m_Now.wYear;
            bSelected = DecadeYear(i) == m_Selected.wYear;
        }
        if (bToday)
            return 255;
        if (bSelected)
            return 153;
        if (m_HotKind == PCH_CELL && m_HotIndex == i && CellEnabled(i))
            return 77;
        return 0;
    }

    VOID ResetToToday()
    {
        GetLocalTime(&m_Now);
        m_Selected = m_Now;
        m_Year = m_Now.wYear;
        m_Month = m_Now.wMonth;
        m_View = PCV_DAYS;
        BuildDays();
    }

    VOID Step(INT Direction)
    {
        if (m_View == PCV_DAYS)
        {
            m_Month += Direction;
            if (m_Month < 1)
            {
                m_Month = 12;
                m_Year--;
            }
            else if (m_Month > 12)
            {
                m_Month = 1;
                m_Year++;
            }
            BuildDays();
        }
        else
            m_Year += Direction * (m_View == PCV_YEARS ? 10 : 1);
        /* TODO: slide the grid like the Plasma calendar when the month, year or decade changes */
        InvalidateRect(NULL, FALSE);
    }

    VOID MonthName(INT Month, PWSTR Text, INT Length)
    {
        if (!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SMONTHNAME1 + Month - 1, Text, Length))
            StringCchPrintfW(Text, Length, L"%d", Month);
        if (Text[0])
            Text[0] = (WCHAR)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)Text[0]);
    }

    VOID TitleText(PWSTR Text, INT Length)
    {
        WCHAR szMonth[64];

        MonthName(m_Month, szMonth, _countof(szMonth));
        if (m_View == PCV_DAYS && m_Year == m_Now.wYear)
            StringCchCopyW(Text, Length, szMonth);
        else
            StringCchPrintfW(Text, Length, L"%s %d", szMonth, m_Year);
    }

    VOID DrawToolButton(HDC hdc, const RECT &rc, PCHIT Kind, PCWSTR Glyph, PCWSTR Text, BOOL bChecked, COLORREF Ink)
    {
        INT IconSm = Sc(22);

        if (m_HotKind == Kind && m_ToolHover)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolHover, LntColorSetButton);
        if ((bChecked || (m_PressKind == Kind && m_HotKind == Kind)) && m_ToolPressed)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolPressed, LntColorSetButton);
        if (Glyph)
            DrawGlyph(hdc, Glyph, (rc.left + rc.right - IconSm) / 2, (rc.top + rc.bottom - IconSm) / 2, IconSm, Ink);
        else
            DrawText2(hdc, Text, rc, Ink, m_hFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    VOID Paint(HDC hdc)
    {
        static const UINT Tabs[3] = { IDS_PC_DAYS, IDS_PC_MONTHS, IDS_PC_YEARS };
        RECT rcAll = { 0, 0, m_Size.cx, m_Size.cy };
        COLORREF Back = Color(LntColorSetWindow, LntBackgroundNormal), Ink = Color(LntColorSetWindow, LntForegroundNormal);
        COLORREF Inactive = Color(LntColorSetWindow, LntForegroundInactive);
        HBRUSH hbr = CreateSolidBrush(Back);
        WCHAR szText[64];
        HRGN hClip;

        FillRect(hdc, &rcAll, hbr);
        DeleteObject(hbr);
        SetBkMode(hdc, TRANSPARENT);
        m_Engine->DrawFrame(m_Style, hdc, &rcAll, L"dialogs/background", NULL, m_Borders, m_Dpi, LntColorSetWindow,
                            LntSvgStatusNormal);
        if (m_Engine->HasFrame(m_Style, L"widgets/plasmoidheading", L"header") == S_OK)
        {
            DrawFrame(hdc, m_rcHeading, L"widgets/plasmoidheading", L"header", LntColorSetHeader, 255,
                      LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_BOTTOM |
                          (m_Borders & (LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT)));
        }
        TitleText(szText, _countof(szText));
        DrawText2(hdc, szText, m_rcTitle, Ink, m_hTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        DrawToolButton(hdc, m_rcConfigure, PCH_CONFIGURE, L"settings_20_regular", NULL, FALSE, Ink);
        DrawToolButton(hdc, m_rcPin, PCH_PIN, L"pin_20_regular", NULL, m_bPinned, Ink);
        DrawFrame(hdc, TabRect(m_View), L"widgets/tabbar", L"north-active-tab", LntColorSetWindow);
        for (INT i = 0; i < 3; i++)
        {
            RECT rc = TabRect(i);

            rc.top += m_Tab.Top;
            rc.bottom -= m_Tab.Bottom;
            rc.left += m_Tab.Left;
            rc.right -= m_Tab.Right;
            LoadStringW(hExplorerInstance, Tabs[i], szText, _countof(szText));
            DrawText2(hdc, szText, rc, Ink, m_hFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        DrawToolButton(hdc, m_rcPrevious, PCH_PREVIOUS, L"chevron_left_20_regular", NULL, FALSE, Ink);
        LoadStringW(hExplorerInstance, IDS_PC_TODAY, szText, _countof(szText));
        DrawToolButton(hdc, m_rcToday, PCH_TODAY, NULL, szText, FALSE, Ink);
        DrawToolButton(hdc, m_rcNext, PCH_NEXT, L"chevron_right_20_regular", NULL, FALSE, Ink);

        hClip = CreateRectRgnIndirect(&m_rcSwipe);
        SelectClipRgn(hdc, hClip);
        if (m_View == PCV_DAYS)
        {
            for (INT c = 0; c < 7; c++)
            {
                RECT rc = GridCell(0, c);

                if (!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SABBREVDAYNAME1 + ((m_FirstDay + c) % 7 + 6) % 7, szText,
                                     _countof(szText)))
                {
                    szText[0] = 0;
                }
                DrawText2(hdc, szText, rc, Mix(Ink, Back, 191), m_hWeekday,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }
        for (INT i = 0; i < CellCount(); i++)
        {
            RECT rc = CellRect(i);
            BYTE Alpha = CellHighlight(i);
            BOOL bEnabled = CellEnabled(i);

            if (Alpha)
                DrawFrame(hdc, rc, L"widgets/viewitem", L"hover", LntColorSetWindow, Alpha);
            if (m_View == PCV_DAYS)
                StringCchPrintfW(szText, _countof(szText), L"%d", m_Cells[i].Day);
            else if (m_View == PCV_MONTHS)
                MonthName(i + 1, szText, _countof(szText));
            else
                StringCchPrintfW(szText, _countof(szText), L"%d", DecadeYear(i));
            DrawText2(hdc, szText, rc, bEnabled ? Ink : Mix(Inactive, Back, 128),
                      m_View == PCV_DAYS ? m_hDay : m_hMonth, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);

        if (m_uEdge == ABE_BOTTOM && m_HLine.cy)
        {
            RECT rcLine = { 0, m_Size.cy - m_HLine.cy, m_Size.cx, m_Size.cy };
            m_Engine->DrawElement(m_Style, hdc, &rcLine, L"widgets/line", L"horizontal-line", LntColorSetWindow,
                                  LntSvgStatusNormal);
        }
        else if (m_uEdge == ABE_TOP && m_HLine.cy)
        {
            RECT rcLine = { 0, 0, m_Size.cx, m_HLine.cy };
            m_Engine->DrawElement(m_Style, hdc, &rcLine, L"widgets/line", L"horizontal-line", LntColorSetWindow,
                                  LntSvgStatusNormal);
        }
        else if (m_uEdge == ABE_LEFT && m_VLine.cx)
        {
            RECT rcLine = { 0, 0, m_VLine.cx, m_Size.cy };
            m_Engine->DrawElement(m_Style, hdc, &rcLine, L"widgets/line", L"vertical-line", LntColorSetWindow,
                                  LntSvgStatusNormal);
        }
        else if (m_uEdge == ABE_RIGHT && m_VLine.cx)
        {
            RECT rcLine = { m_Size.cx - m_VLine.cx, 0, m_Size.cx, m_Size.cy };
            m_Engine->DrawElement(m_Style, hdc, &rcLine, L"widgets/line", L"vertical-line", LntColorSetWindow,
                                  LntSvgStatusNormal);
        }
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(&ps), hdcMem;
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), m_Size.cx, -m_Size.cy, 1, 32, BI_RGB } };
        PVOID Bits = NULL;
        HBITMAP hbm;
        HGDIOBJ hOld;

        if (m_Size.cx > 0 && m_Size.cy > 0 && m_Style && m_Engine)
        {
            hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
            hdcMem = CreateCompatibleDC(hdc);
            if (hbm && hdcMem)
            {
                hOld = SelectObject(hdcMem, hbm);
                Paint(hdcMem);
                BitBlt(hdc, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
                SelectObject(hdcMem, hOld);
            }
            if (hdcMem)
                DeleteDC(hdcMem);
            if (hbm)
                DeleteObject(hbm);
        }
        EndPaint(&ps);
        return 0;
    }

    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (m_Style && m_Engine)
            Paint((HDC)wParam);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    VOID HitTest(POINT pt, PCHIT *Kind, INT *Index)
    {
        *Kind = PCH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcConfigure, pt))
            *Kind = PCH_CONFIGURE;
        else if (PtInRect(&m_rcPin, pt))
            *Kind = PCH_PIN;
        else if (PtInRect(&m_rcPrevious, pt))
            *Kind = PCH_PREVIOUS;
        else if (PtInRect(&m_rcToday, pt))
            *Kind = PCH_TODAY;
        else if (PtInRect(&m_rcNext, pt))
            *Kind = PCH_NEXT;
        else if (PtInRect(&m_rcTabs, pt))
        {
            for (INT i = 0; i < 3; i++)
            {
                RECT rc = TabRect(i);

                if (PtInRect(&rc, pt))
                {
                    *Kind = PCH_TAB;
                    *Index = i;
                    return;
                }
            }
        }
        else if (PtInRect(&m_rcSwipe, pt))
        {
            for (INT i = 0; i < CellCount(); i++)
            {
                RECT rc = CellRect(i);

                if (PtInRect(&rc, pt) && CellEnabled(i))
                {
                    *Kind = PCH_CELL;
                    *Index = i;
                    return;
                }
            }
        }
    }

    VOID Trigger(PCHIT Kind, INT Index)
    {
        switch (Kind)
        {
            case PCH_CONFIGURE:
                Hide();
                ShellExecuteW(NULL, NULL, L"ms-settings:dateandtime", NULL, NULL, SW_SHOWNORMAL);
                return;
            case PCH_PIN:
                m_bPinned = !m_bPinned;
                break;
            case PCH_TAB:
                m_View = (PCVIEW)Index;
                if (m_View == PCV_DAYS)
                    BuildDays();
                break;
            case PCH_PREVIOUS:
                Step(-1);
                return;
            case PCH_NEXT:
                Step(1);
                return;
            case PCH_TODAY:
                ResetToToday();
                break;
            case PCH_CELL:
                if (m_View == PCV_DAYS)
                {
                    m_Selected.wYear = (WORD)m_Cells[Index].Year;
                    m_Selected.wMonth = (WORD)m_Cells[Index].Month;
                    m_Selected.wDay = (WORD)m_Cells[Index].Day;
                }
                else if (m_View == PCV_MONTHS)
                {
                    m_Month = Index + 1;
                    m_View = PCV_DAYS;
                    BuildDays();
                }
                else
                {
                    m_Year = DecadeYear(Index);
                    m_View = PCV_MONTHS;
                }
                break;
            default:
                return;
        }
        InvalidateRect(NULL, FALSE);
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PCHIT Kind;
        INT Index;

        if (!m_bTracking)
        {
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, m_hWnd, 0 };

            m_bTracking = TrackMouseEvent(&Track);
        }
        HitTest(pt, &Kind, &Index);
        if (Kind != m_HotKind || Index != m_HotIndex)
        {
            m_HotKind = Kind;
            m_HotIndex = Index;
            InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_bTracking = FALSE;
        m_HotKind = PCH_NONE;
        m_HotIndex = -1;
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_HotKind = m_PressKind;
        m_HotIndex = m_PressIndex;
        if (m_PressKind != PCH_NONE)
            SetCapture();
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PCHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        if (GetCapture() == m_hWnd)
            ReleaseCapture();
        HitTest(pt, &Kind, &Index);
        m_PressKind = PCH_NONE;
        m_PressIndex = -1;
        InvalidateRect(NULL, FALSE);
        if (Kind != PCH_NONE && Kind == Pressed && Index == PressedIndex)
            Trigger(Kind, Index);
        return 0;
    }

    LRESULT OnMouseWheel(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_WheelRest += GET_WHEEL_DELTA_WPARAM(wParam);
        while (m_WheelRest >= WHEEL_DELTA)
        {
            m_WheelRest -= WHEEL_DELTA;
            Step(-1);
        }
        while (m_WheelRest <= -WHEEL_DELTA)
        {
            m_WheelRest += WHEEL_DELTA;
            Step(1);
        }
        return 0;
    }

    LRESULT OnKeyDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (wParam == VK_ESCAPE)
            Hide();
        else
            bHandled = FALSE;
        return 0;
    }

    LRESULT OnActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (LOWORD(wParam) == WA_INACTIVE && !m_bPinned && IsWindowVisible())
        {
            m_LastDismiss = GetTickCount64();
            Hide();
        }
        return 0;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        ULONGLONG Elapsed = GetTickCount64() - m_AnimT0;

        if (wParam != PC_TIMER_ANIM)
            return 0;
        ShellPlasmaSlideFrame(m_hWnd, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
                              ShellPlasmaSlideValue(Elapsed, FALSE));
        if (Elapsed >= SHELL_PLASMA_SLIDE_MS)
            KillTimer(PC_TIMER_ANIM);
        return 0;
    }

    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        KillTimer(PC_TIMER_ANIM);
        return 0;
    }

    VOID Place()
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        RECT rcPanel = { 0, 0, 0, 0 }, rcFinal;
        INT x, y;

        GetMonitorInfoW(MonitorFromRect(&m_rcAnchor, MONITOR_DEFAULTTONEAREST), &Monitor);
        if (m_hwndPanel)
            ::GetWindowRect(m_hwndPanel, &rcPanel);
        switch (m_uEdge)
        {
            case ABE_TOP:
                x = (m_rcAnchor.left + m_rcAnchor.right - m_Size.cx) / 2;
                y = rcPanel.bottom;
                break;
            case ABE_LEFT:
                x = rcPanel.right;
                y = (m_rcAnchor.top + m_rcAnchor.bottom - m_Size.cy) / 2;
                break;
            case ABE_RIGHT:
                x = rcPanel.left - m_Size.cx;
                y = (m_rcAnchor.top + m_rcAnchor.bottom - m_Size.cy) / 2;
                break;
            default:
                x = (m_rcAnchor.left + m_rcAnchor.right - m_Size.cx) / 2;
                y = rcPanel.top - m_Size.cy;
                break;
        }
        x = max(Monitor.rcMonitor.left, min(x, Monitor.rcMonitor.right - m_Size.cx));
        y = max(Monitor.rcMonitor.top, min(y, Monitor.rcMonitor.bottom - m_Size.cy));
        m_ptFinal.x = x;
        m_ptFinal.y = y;
        SetRect(&rcFinal, x, y, x + m_Size.cx, y + m_Size.cy);
        m_Borders = ShellPlasmaDialogBorders(NULL, &rcFinal);
    }

    VOID Popup(HLNTSTYLE Style, const RECT *prcAnchor)
    {
        WCHAR szFirst[4];

        if (IsWindowVisible())
        {
            ShellClosePlasmaStyle(&Style);
            Hide();
            return;
        }
        if (GetTickCount64() - m_LastDismiss < 300)
        {
            ShellClosePlasmaStyle(&Style);
            return;
        }
        TakeStyle(Style);
        m_hwndPanel = FindWindowW(L"Shell_TrayWnd", NULL);
        m_rcAnchor = *prcAnchor;
        m_uEdge = ShellPlasmaPanelEdge(m_hwndPanel);
        m_FirstDay = 0;
        if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, szFirst, _countof(szFirst)))
            m_FirstDay = (szFirst[0] - L'0' + 1) % 7;
        Layout();
        Place();
        ResetToToday();
        m_HotKind = m_PressKind = PCH_NONE;
        m_HotIndex = m_PressIndex = -1;
        m_WheelRest = 0;
        m_SlideLen = 8 * m_FontH;
        m_AnimT0 = GetTickCount64();
        ShellClearBackdrop(m_hWnd);
        SetWindowPos(HWND_TOPMOST, m_ptFinal.x, m_ptFinal.y, m_Size.cx, m_Size.cy, SWP_NOACTIVATE);
        ShellPlasmaSlideFrame(m_hWnd, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen, 0.0);
        ShowWindow(SW_SHOWNOACTIVATE);
        ::SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hWnd);
        InvalidateRect(NULL, FALSE);
        UpdateWindow();
        SetTimer(PC_TIMER_ANIM, 10, NULL);
    }

    VOID Hide()
    {
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), m_Size.cx, -m_Size.cy, 1, 32, BI_RGB } };
        PVOID Bits = NULL;
        HBITMAP hbm;
        HDC hdcMem;

        if (!IsWindow() || !IsWindowVisible())
            return;
        KillTimer(PC_TIMER_ANIM);
        hbm = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
        hdcMem = CreateCompatibleDC(NULL);
        if (hbm && hdcMem)
        {
            HGDIOBJ hOld = SelectObject(hdcMem, hbm);

            Paint(hdcMem);
            SelectObject(hdcMem, hOld);
            ShellPlasmaSlideOut(hbm, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen);
            hbm = NULL;
        }
        if (hdcMem)
            DeleteDC(hdcMem);
        if (hbm)
            DeleteObject(hbm);
        ShowWindow(SW_HIDE);
    }

    BEGIN_MSG_MAP(CPlasmaClockWnd)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
        MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    END_MSG_MAP()
};

static CPlasmaClockWnd *g_pPlasmaClock;

BOOL PlasmaClock_Toggle(IN const RECT *prcAnchor)
{
    HLNTSTYLE Style = ShellOpenPlasmaDialogStyle(0);

    if (!Style)
        return FALSE;
    if (!g_pPlasmaClock)
    {
        g_pPlasmaClock = new CPlasmaClockWnd();
        if (!g_pPlasmaClock)
        {
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
        if (!g_pPlasmaClock->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete g_pPlasmaClock;
            g_pPlasmaClock = NULL;
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
    }
    g_pPlasmaClock->Popup(Style, prcAnchor);
    return TRUE;
}

BOOL PlasmaClock_IsOpen(VOID)
{
    return g_pPlasmaClock && g_pPlasmaClock->IsWindow() && g_pPlasmaClock->IsWindowVisible();
}

VOID PlasmaClock_Destroy(VOID)
{
    if (g_pPlasmaClock)
    {
        if (g_pPlasmaClock->IsWindow())
            g_pPlasmaClock->DestroyWindow();
        delete g_pPlasmaClock;
        g_pPlasmaClock = NULL;
    }
}
