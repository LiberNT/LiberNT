/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Notifications page of the Plasma system tray pop-up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "plasmapopup.h"

enum PNHIT
{
    PNH_NONE,
    PNH_SWITCH,
    PNH_CLOSE,
    PNH_ITEM,
    PNH_SCROLLBAR
};

enum PNCMD
{
    PNC_CLEAR = 1
};

enum PNDND
{
    PND_HOUR = 1,
    PND_FOUR_HOURS,
    PND_EVENING,
    PND_MORNING,
    PND_MONDAY,
    PND_MANUAL
};

static ULONGLONG
PnFileTime(const SYSTEMTIME *Time)
{
    FILETIME File;
    ULARGE_INTEGER Value;

    SystemTimeToFileTime(Time, &File);
    Value.LowPart = File.dwLowDateTime;
    Value.HighPart = File.dwHighDateTime;
    return Value.QuadPart;
}

static SYSTEMTIME
PnAddSeconds(const SYSTEMTIME *Time, LONGLONG Seconds)
{
    ULARGE_INTEGER Value;
    FILETIME File;
    SYSTEMTIME Result;

    Value.QuadPart = PnFileTime(Time) + Seconds * 10000000LL;
    File.dwLowDateTime = Value.LowPart;
    File.dwHighDateTime = Value.HighPart;
    FileTimeToSystemTime(&File, &Result);
    return Result;
}

static LONGLONG
PnDayNumber(const SYSTEMTIME *Time)
{
    SYSTEMTIME Day = *Time;

    Day.wHour = Day.wMinute = Day.wSecond = Day.wMilliseconds = 0;
    return (LONGLONG)(PnFileTime(&Day) / (86400ULL * 10000000ULL));
}

static VOID
PnFormatTime(const SYSTEMTIME *Time, PWSTR Text, INT Length)
{
    if (!GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, Time, NULL, Text, Length))
        StringCchPrintfW(Text, Length, L"%02u:%02u", Time->wHour, Time->wMinute);
}

static VOID
PnFormatDate(const SYSTEMTIME *Time, const SYSTEMTIME *Now, PWSTR Text, INT Length)
{
    LONGLONG Days = PnDayNumber(Now) - PnDayNumber(Time);
    UINT Id = Days == 0 ? IDS_PN_TODAY : Days == 1 ? IDS_PN_YESTERDAY : Days == -1 ? IDS_PN_TOMORROW : 0;

    if (Id)
        LoadStringW(hExplorerInstance, Id, Text, Length);
    else if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, Time, NULL, Text, Length, NULL))
        StringCchPrintfW(Text, Length, L"%u-%02u-%02u", Time->wYear, Time->wMonth, Time->wDay);
}

static VOID
PnRelativeDateTime(const SYSTEMTIME *Time, PWSTR Text, INT Length)
{
    SYSTEMTIME Now;
    LONGLONG Seconds;
    WCHAR Format[64], Date[64], Clock[32];

    GetLocalTime(&Now);
    Seconds = ((LONGLONG)PnFileTime(&Now) - (LONGLONG)PnFileTime(Time)) / 10000000LL;
    if (Seconds >= 0 && Seconds < 3600)
    {
        if (Seconds / 60 <= 1)
            LoadStringW(hExplorerInstance, IDS_PN_JUSTNOW, Text, Length);
        else
        {
            LoadStringW(hExplorerInstance, IDS_PN_MINUTESAGO, Format, _countof(Format));
            StringCchPrintfW(Text, Length, Format, (INT)(Seconds / 60));
        }
        return;
    }
    if (Seconds <= 0 && -Seconds < 3600)
    {
        if (-Seconds / 60 < 1)
            LoadStringW(hExplorerInstance, IDS_PN_NOW, Text, Length);
        else
        {
            LoadStringW(hExplorerInstance, IDS_PN_INMINUTES, Format, _countof(Format));
            StringCchPrintfW(Text, Length, Format, (INT)(-Seconds / 60));
        }
        return;
    }
    PnFormatDate(Time, &Now, Date, _countof(Date));
    PnFormatTime(Time, Clock, _countof(Clock));
    LoadStringW(hExplorerInstance, IDS_PN_DATEAT, Format, _countof(Format));
    StringCchPrintfW(Text, Length, Format, Date, Clock);
}

static VOID
PnAge(const SYSTEMTIME *Time, PWSTR Text, INT Length)
{
    SYSTEMTIME Now;
    LONGLONG Seconds;
    WCHAR Format[64];

    GetLocalTime(&Now);
    Seconds = ((LONGLONG)PnFileTime(&Now) - (LONGLONG)PnFileTime(Time)) / 10000000LL;
    if (Seconds < 60)
        LoadStringW(hExplorerInstance, IDS_PN_JUSTNOW, Text, Length);
    else if (Seconds < 3600)
    {
        LoadStringW(hExplorerInstance, IDS_PN_MINAGO, Format, _countof(Format));
        StringCchPrintfW(Text, Length, Format, (INT)(Seconds / 60));
    }
    else if (Seconds < 22 * 3600)
        PnFormatTime(Time, Text, Length);
    else
        PnFormatDate(Time, &Now, Text, Length);
}

struct PNROW
{
    TRAY_NOTIFICATION Item;
    INT Y;
    INT Height;
    INT SummaryH;
    INT BodyH;
    BOOL bSection;
};

class CPlasmaNotifications : public CPlasmaApplet
{
public:
    CAtlArray<PNROW> m_Rows;
    RECT m_rcHeader;
    RECT m_rcView;
    RECT m_rcList;
    RECT m_rcSwitch;
    RECT m_rcStatus;
    RECT m_rcBar;
    INT m_StatusH;
    INT m_ContentH;
    INT m_Scroll;
    INT m_BarW;
    LNT_FRAME_MARGINS m_SliderInset;
    PNHIT m_HotKind;
    INT m_HotIndex;
    PNHIT m_PressKind;
    INT m_PressIndex;
    INT m_DragOffset;
    WCHAR m_szStatus[160];

    CPlasmaNotifications() :
        m_StatusH(0), m_ContentH(0), m_Scroll(0), m_BarW(0), m_HotKind(PNH_NONE), m_HotIndex(-1), m_PressKind(PNH_NONE),
        m_PressIndex(-1), m_DragOffset(0)
    {
        SetRectEmpty(&m_rcHeader);
        SetRectEmpty(&m_rcView);
        SetRectEmpty(&m_rcList);
        SetRectEmpty(&m_rcSwitch);
        SetRectEmpty(&m_rcStatus);
        SetRectEmpty(&m_rcBar);
        ZeroMemory(&m_SliderInset, sizeof(m_SliderInset));
        m_szStatus[0] = 0;
    }

    UINT TitleId() override
    {
        return IDS_KO_NOTIFICATIONS;
    }

    PCWSTR ConfigureCommand() override
    {
        return L"ms-settings:notifications";
    }

    UINT ConfigureTooltip() override
    {
        return IDS_PN_CONFIGURE;
    }

    UINT Actions(PLASMA_APPLET_ACTION *Actions, UINT Max) override
    {
        if (!Max || !m_Rows.GetCount())
            return 0;
        Actions[0].Command = PNC_CLEAR;
        Actions[0].Icon = L"history_dismiss";
        Actions[0].Tooltip = IDS_PN_CLEARALL;
        Actions[0].bChecked = FALSE;
        return 1;
    }

    VOID OnAction(INT Command, const RECT &rcButton) override
    {
        if (Command == PNC_CLEAR)
            TrayNotifications_RemoveAll();
    }

    BOOL Silenced()
    {
        return TrayNotifications_GetHideUntil() != 0;
    }

    VOID LoadRows()
    {
        TRAY_NOTIFICATION Item;

        m_Rows.SetCount(0);
        for (UINT i = 0; TrayNotifications_GetItem(i, &Item); i++)
        {
            PNROW Row;

            ZeroMemory(&Row, sizeof(Row));
            Row.Item = Item;
            m_Rows.Add(Row);
        }
    }

    VOID StatusText()
    {
        ULONGLONG Until = TrayNotifications_GetHideUntil(), Now = GetTickCount64();
        WCHAR Format[64], When[96];
        SYSTEMTIME Local, End;

        m_szStatus[0] = 0;
        if (!Until || Until <= Now || Until - Now >= 100ULL * 24 * 3600 * 1000)
            return;
        GetLocalTime(&Local);
        End = PnAddSeconds(&Local, (LONGLONG)((Until - Now + 999) / 1000));
        PnRelativeDateTime(&End, When, _countof(When));
        LoadStringW(hExplorerInstance, IDS_PN_AUTOEND, Format, _countof(Format));
        StringCchPrintfW(m_szStatus, _countof(m_szStatus), Format, When);
    }

    VOID Open() override
    {
        TrayNotifications_MarkRead();
        LoadRows();
        m_Scroll = 0;
        m_HotKind = m_PressKind = PNH_NONE;
        m_HotIndex = m_PressIndex = -1;
    }

    VOID Refresh() override
    {
        LoadRows();
    }

    INT HeaderHeight(HDC hdc) override
    {
        RECT rcAll;

        StatusText();
        GetClientRect(m_Host->AppletWindow(), &rcAll);
        m_StatusH = m_szStatus[0] ? m_P->WrappedHeight(hdc, m_F->Normal, m_szStatus,
                                                         rcAll.right - Sc(8) - Sc(72), 0, m_F->NormalH)
                                  : 0;
        return Sc(22) + m_StatusH + Sc(4);
    }

    VOID MeasureScrollBar()
    {
        SIZE Hint = { 0, 0 };
        LNT_FRAME_MARGINS Slider, Track, TrackInset;

        m_BarW = 0;
        ZeroMemory(&m_SliderInset, sizeof(m_SliderInset));
        if (!m_P->FrameMargins(L"widgets/scrollbar", L"slider", &Slider))
            return;
        m_P->FrameMargins(L"widgets/scrollbar", L"background-vertical", &Track);
        if (m_P->m_Engine->ElementSize(m_P->m_Style, L"widgets/scrollbar", L"hint-scrollbar-size", m_P->m_Dpi, &Hint) != S_OK)
            Hint.cx = 0;
        ZeroMemory(&TrackInset, sizeof(TrackInset));
        m_P->m_Engine->FrameInsets(m_P->m_Style, L"widgets/scrollbar", L"slider", m_P->m_Dpi, &m_SliderInset);
        m_P->m_Engine->FrameInsets(m_P->m_Style, L"widgets/scrollbar", L"background-vertical", m_P->m_Dpi, &TrackInset);
        m_BarW = max(max(Hint.cx, Track.Left + Track.Right) + TrackInset.Left + TrackInset.Right,
                     max(Hint.cx, Slider.Left + Slider.Right) + m_SliderInset.Left + m_SliderInset.Right);
    }

    VOID MeasureRows(HDC hdc, INT Width)
    {
        INT Y = Sc(8);

        for (SIZE_T i = 0; i < m_Rows.GetCount(); i++)
        {
            PNROW &Row = m_Rows[i];

            Row.bSection = i > 0 && wcscmp(Row.Item.szApp, m_Rows[i - 1].Item.szApp) != 0;
            if (i > 0)
                Y += Sc(4) + (Row.bSection ? Sc(8) : 0);
            Row.SummaryH = m_P->WrappedHeight(hdc, m_F->Heading4Demi, Row.Item.szTitle, Width, 3, m_F->Heading4H);
            Row.BodyH = m_P->WrappedHeight(hdc, m_F->Normal, Row.Item.szText, Width, 0, m_F->NormalH);
            Row.Y = Y;
            Row.Height = Sc(30) + Row.SummaryH + Row.BodyH;
            Y += Row.Height;
        }
        m_ContentH = m_Rows.GetCount() ? Y + Sc(8) : 0;
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        SIZE Size;
        WCHAR szText[64];

        m_rcHeader = rcHeader;
        m_rcView = rcView;
        LoadStringW(hExplorerInstance, IDS_PN_DND, szText, _countof(szText));
        Size = m_P->SwitchSize(hdc, m_F->Normal, L"alert_off", szText);
        SetRect(&m_rcSwitch, rcHeader.left + Sc(4), rcHeader.top, rcHeader.left + Sc(4) + Size.cx, rcHeader.top + Size.cy);
        SetRect(&m_rcStatus, rcHeader.left + Sc(4) + Sc(68), m_rcSwitch.bottom, rcHeader.right, m_rcSwitch.bottom + m_StatusH);
        MeasureScrollBar();
        m_rcList = rcView;
        MeasureRows(hdc, rcView.right - rcView.left - Sc(16));
        SetRectEmpty(&m_rcBar);
        if (m_BarW && m_ContentH > rcView.bottom - rcView.top)
        {
            m_rcList.right -= m_BarW;
            MeasureRows(hdc, m_rcList.right - m_rcList.left - Sc(16));
            SetRect(&m_rcBar, rcView.right - m_BarW, rcView.top, rcView.right, rcView.bottom);
        }
        SetScroll(m_Scroll);
    }

    INT MaxScroll()
    {
        return max(0, m_ContentH - (INT)(m_rcView.bottom - m_rcView.top));
    }

    VOID SetScroll(INT Scroll)
    {
        Scroll = max(0, min(Scroll, MaxScroll()));
        if (Scroll != m_Scroll)
        {
            m_Scroll = Scroll;
            m_Host->AppletChanged(FALSE);
        }
    }

    RECT RowRect(SIZE_T i)
    {
        RECT rc = { m_rcList.left + Sc(8), m_rcList.top + m_Rows[i].Y - m_Scroll, m_rcList.right - Sc(8),
                    m_rcList.top + m_Rows[i].Y - m_Scroll + m_Rows[i].Height };

        return rc;
    }

    RECT CloseRect(SIZE_T i)
    {
        RECT rc = RowRect(i);

        rc.left = rc.right - Sc(30);
        rc.bottom = rc.top + Sc(30);
        return rc;
    }

    RECT SliderRect()
    {
        RECT rc = { m_rcBar.left + m_SliderInset.Left, m_rcBar.top + m_SliderInset.Top, m_rcBar.right - m_SliderInset.Right,
                    m_rcBar.bottom - m_SliderInset.Bottom };
        INT ViewH = m_rcView.bottom - m_rcView.top, Area = rc.bottom - rc.top, Range = MaxScroll();
        INT Length = min(Area, max(MulDiv(Area, ViewH, max(1, m_ContentH)), (INT)(m_rcBar.right - m_rcBar.left)));

        rc.top += Range > 0 ? MulDiv(Area - Length, m_Scroll, Range) : 0;
        rc.bottom = rc.top + Length;
        return rc;
    }

    VOID PaintRow(HDC hdc, SIZE_T i)
    {
        const PNROW &Row = m_Rows[i];
        RECT rc = RowRect(i), rcIcon, rcText, rcClose = CloseRect(i);
        COLORREF Back = m_P->Color(LntColorSetWindow, LntBackgroundNormal), Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        COLORREF Name = CPlasmaPainter::Mix(Ink, Back, 230);
        WCHAR szAge[64];
        INT AgeW, X = rc.left;

        if (Row.bSection)
            m_P->DrawLine(hdc, m_rcList.left + Sc(8), m_rcList.right - Sc(8), rc.top - Sc(4) - Sc(4));
        if (Row.Item.hIcon)
        {
            SetRect(&rcIcon, X, rc.top + Sc(7), X + Sc(16), rc.top + Sc(7) + Sc(16));
            CPlasmaPainter::DrawHIcon(hdc, Row.Item.hIcon, rcIcon);
            X += Sc(16) + Sc(4);
        }
        PnAge(&Row.Item.stTime, szAge, _countof(szAge));
        AgeW = CPlasmaPainter::TextWidth(hdc, m_F->Normal, szAge);
        SetRect(&rcText, rcClose.left - Sc(4) - AgeW, rc.top, rcClose.left - Sc(4), rc.top + Sc(30));
        CPlasmaPainter::DrawText2(hdc, szAge, rcText, Name, m_F->Normal, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        SetRect(&rcText, X, rc.top, rcText.left - Sc(4), rc.top + Sc(30));
        CPlasmaPainter::DrawText2(hdc, Row.Item.szApp, rcText, Name, m_F->Normal,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS);
        m_P->DrawToolIcon(hdc, rcClose, L"dismiss", m_HotKind == PNH_CLOSE && m_HotIndex == (INT)i,
                          m_PressKind == PNH_CLOSE && m_PressIndex == (INT)i && m_HotKind == PNH_CLOSE &&
                              m_HotIndex == (INT)i,
                          FALSE, Sc(22));
        SetRect(&rcText, rc.left, rc.top + Sc(30), rc.right, rc.top + Sc(30) + Row.SummaryH);
        CPlasmaPainter::DrawText2(hdc, Row.Item.szTitle, rcText, Ink, m_F->Heading4Demi,
                                  DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
        SetRect(&rcText, rc.left, rcText.bottom, rc.right, rcText.bottom + Row.BodyH);
        CPlasmaPainter::DrawText2(hdc, Row.Item.szText, rcText, Ink, m_F->Normal, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
    }

    VOID Paint(HDC hdc) override
    {
        WCHAR szText[160];
        HRGN hClip;

        LoadStringW(hExplorerInstance, IDS_PN_DND, szText, _countof(szText));
        m_P->DrawSwitch(hdc, m_rcSwitch.left, m_rcSwitch.top, Silenced(), m_HotKind == PNH_SWITCH, TRUE, L"alert_off", szText,
                        m_F->Normal);
        if (m_szStatus[0])
        {
            COLORREF Ink = m_P->Color(LntColorSetHeader, LntForegroundNormal);

            CPlasmaPainter::DrawText2(hdc, m_szStatus, m_rcStatus,
                                      CPlasmaPainter::Mix(Ink, m_P->Color(LntColorSetHeader, LntBackgroundNormal), 191),
                                      m_F->Normal, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
        }
        hClip = CreateRectRgnIndirect(&m_rcView);
        ExtSelectClipRgn(hdc, hClip, RGN_AND);
        if (!m_Rows.GetCount())
        {
            LoadStringW(hExplorerInstance, IDS_PN_EMPTY, szText, _countof(szText));
            m_P->DrawPlaceholder(hdc, m_rcList, m_rcList.right - m_rcList.left - 4 * Sc(18), L"checkmark", szText, NULL,
                                 NULL, NULL, FALSE, m_F->Heading1Demi, m_F->Heading1H, m_F->Normal, m_F->NormalH, NULL);
        }
        for (SIZE_T i = 0; i < m_Rows.GetCount(); i++)
        {
            RECT rc = RowRect(i);

            if (rc.bottom + Sc(8) >= m_rcView.top && rc.top - Sc(12) <= m_rcView.bottom)
                PaintRow(hdc, i);
        }
        if (!IsRectEmpty(&m_rcBar))
        {
            BOOL bHot = m_HotKind == PNH_SCROLLBAR || m_PressKind == PNH_SCROLLBAR;

            m_P->DrawFrame(hdc, SliderRect(), L"widgets/scrollbar",
                           bHot && m_P->HasPrefix(L"widgets/scrollbar", L"mouseover-slider") ? L"mouseover-slider" : L"slider",
                           LntColorSetWindow);
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);
    }

    VOID HitTest(POINT pt, PNHIT *Kind, INT *Index)
    {
        *Kind = PNH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcSwitch, pt))
            *Kind = PNH_SWITCH;
        else if (PtInRect(&m_rcBar, pt))
            *Kind = PNH_SCROLLBAR;
        else if (PtInRect(&m_rcList, pt))
        {
            for (SIZE_T i = 0; i < m_Rows.GetCount(); i++)
            {
                RECT rc = RowRect(i), rcClose = CloseRect(i);

                if (PtInRect(&rcClose, pt))
                {
                    *Kind = PNH_CLOSE;
                    *Index = (INT)i;
                    return;
                }
                if (PtInRect(&rc, pt))
                {
                    *Kind = PNH_ITEM;
                    *Index = (INT)i;
                    return;
                }
            }
        }
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        PNHIT Kind;
        INT Index;

        if (bPressed && m_PressKind == PNH_SCROLLBAR)
        {
            RECT rc = SliderRect();
            INT Area = (m_rcBar.bottom - m_SliderInset.Bottom) - (m_rcBar.top + m_SliderInset.Top) - (rc.bottom - rc.top);

            if (Area > 0)
                SetScroll(MulDiv(pt.y - m_DragOffset - (m_rcBar.top + m_SliderInset.Top), MaxScroll(), Area));
            return;
        }
        HitTest(pt, &Kind, &Index);
        if (Kind != m_HotKind || Index != m_HotIndex)
        {
            m_HotKind = Kind;
            m_HotIndex = Index;
            m_Host->AppletChanged(FALSE);
        }
    }

    VOID MouseLeave() override
    {
        m_HotKind = PNH_NONE;
        m_HotIndex = -1;
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_HotKind = m_PressKind;
        m_HotIndex = m_PressIndex;
        if (m_PressKind == PNH_SCROLLBAR)
        {
            RECT rc = SliderRect();

            if (!PtInRect(&rc, pt))
            {
                SetScroll(m_Scroll + (pt.y < rc.top ? -1 : 1) * (INT)(m_rcView.bottom - m_rcView.top));
                rc = SliderRect();
            }
            m_DragOffset = pt.y - rc.top;
        }
        else if (m_PressKind == PNH_SWITCH)
            ToggleSilence();
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonUp(POINT pt) override
    {
        PNHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        HitTest(pt, &Kind, &Index);
        m_PressKind = PNH_NONE;
        m_PressIndex = -1;
        m_Host->AppletChanged(FALSE);
        if (Kind != Pressed || Index != PressedIndex || Index < 0)
            return;
        if (Kind == PNH_CLOSE)
            TrayNotifications_Remove(Index, FALSE);
        else if (Kind == PNH_ITEM)
        {
            TrayNotifications_Remove(Index, TRUE);
            m_Host->AppletHidePopup();
        }
    }

    VOID Wheel(POINT pt, INT Delta) override
    {
        UINT Lines = 3;

        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
        SetScroll(m_Scroll - Delta * Sc(20) * (INT)Lines / WHEEL_DELTA);
    }

    BOOL KeyDown(WPARAM Key) override
    {
        if (Key == VK_DELETE && m_Rows.GetCount())
        {
            TrayNotifications_Remove(0, FALSE);
            return TRUE;
        }
        return FALSE;
    }

    VOID ToggleSilence()
    {
        static const UINT Labels[] = { IDS_PN_HOUR, IDS_PN_FOURHOURS, IDS_PN_EVENING, IDS_PN_MORNING, IDS_PN_MONDAY, IDS_PN_MANUAL };
        HWND hwnd = m_Host->AppletWindow();
        SYSTEMTIME Now, Until;
        HMENU hMenu;
        POINT pt = { m_rcSwitch.left, m_rcSwitch.top };
        WCHAR szText[96];
        UINT Command;
        LONGLONG Seconds = 0;

        if (Silenced())
        {
            TrayNotifications_SetHideUntil(0);
            return;
        }
        GetLocalTime(&Now);
        hMenu = CreatePopupMenu();
        if (!hMenu)
            return;
        for (UINT i = 0; i < _countof(Labels); i++)
        {
            if (Labels[i] == IDS_PN_EVENING && Now.wHour >= 20)
                continue;
            if (Labels[i] == IDS_PN_MORNING && Now.wHour <= 6)
                continue;
            if (Labels[i] == IDS_PN_MONDAY && Now.wDayOfWeek < 5)
                continue;
            LoadStringW(hExplorerInstance, Labels[i], szText, _countof(szText));
            AppendMenuW(hMenu, MF_STRING, PND_HOUR + i, szText);
        }
        ClientToScreen(hwnd, &pt);
        RECT rcButton = m_rcSwitch;
        MapWindowPoints(hwnd, NULL, (POINT *)&rcButton, 2);
        Command = (UINT)LntTrackButtonMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y,
                                           hwnd, NULL, &rcButton);
        DestroyMenu(hMenu);
        Until = Now;
        Until.wSecond = Until.wMilliseconds = 0;
        switch (Command)
        {
            case PND_HOUR:
                Until = PnAddSeconds(&Until, 3600);
                break;
            case PND_FOUR_HOURS:
                Until = PnAddSeconds(&Until, 4 * 3600);
                break;
            case PND_EVENING:
                Until.wHour = 20;
                Until.wMinute = 0;
                break;
            case PND_MORNING:
                Until = PnAddSeconds(&Until, 86400);
                Until.wHour = 6;
                Until.wMinute = 0;
                break;
            case PND_MONDAY:
                Until = PnAddSeconds(&Until, (LONGLONG)(7 - Until.wDayOfWeek + 1) * 86400);
                Until.wHour = 6;
                Until.wMinute = 0;
                break;
            case PND_MANUAL:
                Until = PnAddSeconds(&Until, 366LL * 86400);
                break;
            default:
                return;
        }
        Seconds = ((LONGLONG)PnFileTime(&Until) - (LONGLONG)PnFileTime(&Now)) / 10000000LL;
        if (Seconds > 0)
            TrayNotifications_SetHideUntil(GetTickCount64() + (ULONGLONG)Seconds * 1000);
    }
};

CPlasmaApplet *PlasmaNotifications_Create(VOID)
{
    return new CPlasmaNotifications();
}
