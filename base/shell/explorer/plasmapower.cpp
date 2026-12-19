/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power and Battery page of the Plasma system tray pop-up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "plasmapopup.h"

enum PPHIT
{
    PPH_NONE,
    PPH_SLIDER,
    PPH_SWITCH
};

static HANDLE g_hPpBlock = NULL;

static BOOL
PpBlocked(VOID)
{
    return g_hPpBlock != NULL;
}

static BOOL
PpSetBlocked(BOOL bBlock)
{
    if (bBlock && !g_hPpBlock)
    {
        REASON_CONTEXT Reason = { POWER_REQUEST_CONTEXT_VERSION, POWER_REQUEST_CONTEXT_SIMPLE_STRING };
        HANDLE hRequest;
        WCHAR szReason[96];

        LoadStringW(hExplorerInstance, IDS_PP_BLOCK, szReason, _countof(szReason));
        Reason.Reason.SimpleReasonString = szReason;
        hRequest = PowerCreateRequest(&Reason);
        if (hRequest == INVALID_HANDLE_VALUE)
            return FALSE;
        if (!PowerSetRequest(hRequest, PowerRequestDisplayRequired) ||
            !PowerSetRequest(hRequest, PowerRequestSystemRequired))
        {
            CloseHandle(hRequest);
            return FALSE;
        }
        g_hPpBlock = hRequest;
    }
    else if (!bBlock && g_hPpBlock)
    {
        PowerClearRequest(g_hPpBlock, PowerRequestDisplayRequired);
        PowerClearRequest(g_hPpBlock, PowerRequestSystemRequired);
        CloseHandle(g_hPpBlock);
        g_hPpBlock = NULL;
    }
    return TRUE;
}

class CPlasmaPower : public CPlasmaApplet
{
public:
    SYSTEM_POWER_STATUS m_Status;
    INT m_Mode;
    RECT m_rcView;
    RECT m_rcProfile;
    RECT m_rcBattery;
    RECT m_rcInhibit;
    RECT m_rcSlider;
    RECT m_rcSwitch;
    INT m_ExplainH;
    INT m_DetailRows;
    PPHIT m_HotKind;
    PPHIT m_PressKind;

    CPlasmaPower() : m_Mode(-1), m_ExplainH(0), m_DetailRows(0), m_HotKind(PPH_NONE), m_PressKind(PPH_NONE)
    {
        ZeroMemory(&m_Status, sizeof(m_Status));
        SetRectEmpty(&m_rcView);
        SetRectEmpty(&m_rcProfile);
        SetRectEmpty(&m_rcBattery);
        SetRectEmpty(&m_rcInhibit);
        SetRectEmpty(&m_rcSlider);
        SetRectEmpty(&m_rcSwitch);
    }

    BOOL HasBattery()
    {
        return !(m_Status.BatteryFlag & 128) && m_Status.BatteryFlag != 255;
    }

    UINT TitleId() override
    {
        return HasBattery() ? IDS_PP_TITLEBATTERY : IDS_PP_TITLE;
    }

    PCWSTR ConfigureCommand() override
    {
        return L"ms-settings:powersleep";
    }

    UINT ConfigureTooltip() override
    {
        return IDS_PP_CONFIGURE;
    }

    VOID Load()
    {
        if (!GetSystemPowerStatus(&m_Status))
        {
            ZeroMemory(&m_Status, sizeof(m_Status));
            m_Status.BatteryFlag = 128;
        }
        m_Mode = TrayPower_GetMode();
    }

    VOID Open() override
    {
        m_HotKind = m_PressKind = PPH_NONE;
        Load();
    }

    VOID Refresh() override
    {
        if (m_PressKind != PPH_SLIDER)
            Load();
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        INT Y = rcView.top, Column = rcView.left + Sc(6) + Sc(32) + Sc(18), Height;
        WCHAR szText[160];
        SIZE Size;

        m_rcView = rcView;
        if (m_Mode >= 0)
        {
            m_ExplainH = 0;
            Height = Sc(6) + m_F->NormalH + Sc(4) + Sc(20) + Sc(4) + Sc(22) + Sc(4) + Sc(6);
        }
        else
        {
            LoadStringW(hExplorerInstance, IDS_PP_NOPROFILES, szText, _countof(szText));
            m_ExplainH = m_P->WrappedHeight(hdc, m_F->Small, szText, rcView.right - Sc(6) - Column, 0, m_F->SmallH);
            Height = Sc(6) + m_F->NormalH + Sc(4) + m_ExplainH + Sc(4) + Sc(6);
        }
        SetRect(&m_rcProfile, rcView.left, Y, rcView.right, Y + Height);
        SetRect(&m_rcSlider, Column, Y + Sc(6) + m_F->NormalH + Sc(4), rcView.right - Sc(6),
                Y + Sc(6) + m_F->NormalH + Sc(4) + Sc(20));
        if (m_Mode < 0)
            SetRectEmpty(&m_rcSlider);
        Y = m_rcProfile.bottom;
        SetRectEmpty(&m_rcBattery);
        if (HasBattery())
        {
            m_DetailRows = 1;
            Height = Sc(6) + max(Sc(32), m_F->NormalH + Sc(20) + Sc(4) + m_DetailRows * m_F->SmallH) + Sc(6);
            SetRect(&m_rcBattery, rcView.left, Y, rcView.right, Y + Height);
            Y = m_rcBattery.bottom;
        }
        LoadStringW(hExplorerInstance, IDS_PP_BLOCK, szText, _countof(szText));
        Size = m_P->SwitchSize(hdc, m_F->Normal, NULL, szText);
        Height = Sc(22) + (PpBlocked() ? Sc(4) + max(Sc(16), m_F->SmallH) : 0);
        SetRect(&m_rcInhibit, rcView.left, Y, rcView.right, Y + Sc(6) + max(Sc(32), Height) + Sc(6));
        Y = m_rcInhibit.top + Sc(6) + (max(Sc(32), Height) - Height) / 2;
        SetRect(&m_rcSwitch, Column, Y, min(Column + Size.cx, (LONG)(rcView.right - Sc(6))), Y + Sc(22));
    }

    VOID ModeName(PWSTR Text, INT Length)
    {
        static const UINT Names[] = { IDS_PP_POWERSAVE, IDS_PP_BALANCED, IDS_PP_PERFORMANCE };

        LoadStringW(hExplorerInstance, m_Mode >= 0 && m_Mode < 3 ? Names[m_Mode] : IDS_PP_NOTAVAILABLE, Text, Length);
    }

    VOID PaintProfile(HDC hdc)
    {
        COLORREF Back = m_P->Color(LntColorSetWindow, LntBackgroundNormal), Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        INT Column = m_rcProfile.left + Sc(6) + Sc(32) + Sc(18), Top = m_rcProfile.top + Sc(6);
        RECT rc = { m_rcProfile.left + Sc(6), Top, m_rcProfile.left + Sc(6) + Sc(32), Top + Sc(32) };
        WCHAR szText[160];
        INT NameW;

        m_P->DrawIcon(hdc, L"gauge", rc, Ink);
        ModeName(szText, _countof(szText));
        NameW = CPlasmaPainter::TextWidth(hdc, m_F->Normal, szText);
        SetRect(&rc, m_rcProfile.right - Sc(6) - NameW, Top, m_rcProfile.right - Sc(6), Top + m_F->NormalH);
        CPlasmaPainter::DrawText2(hdc, szText, rc, m_Mode >= 0 ? Ink : CPlasmaPainter::Mix(Ink, Back, 128), m_F->Normal,
                                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        LoadStringW(hExplorerInstance, IDS_PP_PROFILE, szText, _countof(szText));
        SetRect(&rc, Column, Top, rc.left - Sc(4), Top + m_F->NormalH);
        CPlasmaPainter::DrawText2(hdc, szText, rc, Ink, m_F->Normal, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (m_Mode >= 0)
        {
            m_P->DrawSlider(hdc, m_rcSlider, m_Mode, 2, m_HotKind == PPH_SLIDER, m_PressKind == PPH_SLIDER, 3);
            /* TODO: the power-save and performance icons under the slider: the Fluent set has no drawing of them */
            return;
        }
        LoadStringW(hExplorerInstance, IDS_PP_NOPROFILES, szText, _countof(szText));
        SetRect(&rc, Column, Top + m_F->NormalH + Sc(4), m_rcProfile.right - Sc(6), Top + m_F->NormalH + Sc(4) + m_ExplainH);
        CPlasmaPainter::DrawText2(hdc, szText, rc, CPlasmaPainter::Mix(Ink, Back, 191), m_F->Small,
                                  DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
    }

    VOID PaintBattery(HDC hdc)
    {
        COLORREF Back = m_P->Color(LntColorSetWindow, LntBackgroundNormal), Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        COLORREF Faded = CPlasmaPainter::Mix(Ink, Back, 191);
        INT Column = m_rcBattery.left + Sc(6) + Sc(32) + Sc(18), Top = m_rcBattery.top + Sc(6), Right = m_rcBattery.right - Sc(6);
        BOOL bCharging = (m_Status.BatteryFlag & 8) != 0, bKnown = m_Status.BatteryLifePercent <= 100;
        RECT rc = { m_rcBattery.left + Sc(6), Top, m_rcBattery.left + Sc(6) + Sc(32), Top + Sc(32) };
        WCHAR szIcon[32], szText[96], szState[64];
        UINT State;
        INT Width;

        if (bCharging)
            StringCchCopyW(szIcon, _countof(szIcon), L"battery_charge");
        else
            StringCchPrintfW(szIcon, _countof(szIcon), L"battery_%u", bKnown ? (m_Status.BatteryLifePercent + 5) / 10 : 0);
        m_P->DrawIcon(hdc, szIcon, rc, Ink);
        if (bKnown)
            StringCchPrintfW(szText, _countof(szText), L"%u%%", m_Status.BatteryLifePercent);
        else
            LoadStringW(hExplorerInstance, IDS_PP_UNKNOWN, szText, _countof(szText));
        Width = CPlasmaPainter::TextWidth(hdc, m_F->Normal, szText);
        SetRect(&rc, Right - Width, Top, Right, Top + m_F->NormalH);
        CPlasmaPainter::DrawText2(hdc, szText, rc, Ink, m_F->Normal, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        if (bCharging)
            State = IDS_PP_CHARGING;
        else if (m_Status.ACLineStatus == 0)
            State = IDS_PP_DISCHARGING;
        else if (bKnown && m_Status.BatteryLifePercent == 100)
            State = IDS_PP_FULL;
        else
            State = IDS_PP_NOTCHARGING;
        LoadStringW(hExplorerInstance, State, szState, _countof(szState));
        Width = CPlasmaPainter::TextWidth(hdc, m_F->Normal, szState);
        SetRect(&rc, rc.left - Sc(4) - Width, Top, rc.left - Sc(4), Top + m_F->NormalH);
        CPlasmaPainter::DrawText2(hdc, szState, rc, Faded, m_F->Normal, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        LoadStringW(hExplorerInstance, IDS_PP_BATTERY, szText, _countof(szText));
        SetRect(&rc, Column, Top, rc.left - Sc(4), Top + m_F->NormalH);
        CPlasmaPainter::DrawText2(hdc, szText, rc, Ink, m_F->Normal, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        Top += m_F->NormalH;
        if (bKnown)
        {
            SetRect(&rc, Column, Top, Right, Top + Sc(20));
            m_P->DrawProgress(hdc, rc, m_Status.BatteryLifePercent, 100);
        }
        Top += Sc(20) + Sc(4);
        LoadStringW(hExplorerInstance, bCharging ? IDS_PP_TOFULL : IDS_PP_REMAINING, szText, _countof(szText));
        SetRect(&rc, Column, Top, Right, Top + m_F->SmallH);
        CPlasmaPainter::DrawText2(hdc, szText, rc, Faded, m_F->Small, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (!bCharging && m_Status.BatteryLifeTime != (DWORD)-1)
        {
            StringCchPrintfW(szText, _countof(szText), L"%lu:%02lu", m_Status.BatteryLifeTime / 3600,
                             (m_Status.BatteryLifeTime / 60) % 60);
        }
        else
            LoadStringW(hExplorerInstance, IDS_PP_ESTIMATING, szText, _countof(szText));
        CPlasmaPainter::DrawText2(hdc, szText, rc, Faded, m_F->Small, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        /* TODO: the battery health row and one item per battery: they need the battery device information */
    }

    VOID PaintInhibit(HDC hdc)
    {
        COLORREF Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        RECT rc = { m_rcInhibit.left + Sc(6), m_rcInhibit.top + Sc(6), m_rcInhibit.left + Sc(6) + Sc(32),
                    m_rcInhibit.top + Sc(6) + Sc(32) };
        WCHAR szText[160];

        m_P->DrawIcon(hdc, PpBlocked() ? L"weather_moon_off" : L"weather_moon", rc, Ink);
        LoadStringW(hExplorerInstance, IDS_PP_BLOCK, szText, _countof(szText));
        m_P->DrawSwitch(hdc, m_rcSwitch.left, m_rcSwitch.top, PpBlocked(), m_HotKind == PPH_SWITCH, TRUE, NULL, szText,
                        m_F->Normal);
        if (PpBlocked())
        {
            INT Y = m_rcSwitch.bottom + Sc(4);

            SetRect(&rc, m_rcSwitch.left, Y, m_rcSwitch.left + Sc(16), Y + Sc(16));
            m_P->DrawIcon(hdc, L"warning", rc, Ink);
            LoadStringW(hExplorerInstance, IDS_PP_BLOCKHINT, szText, _countof(szText));
            SetRect(&rc, m_rcSwitch.left + Sc(16) + Sc(4), Y, m_rcInhibit.right - Sc(6), Y + max(Sc(16), m_F->SmallH));
            CPlasmaPainter::DrawText2(hdc, szText, rc, Ink, m_F->Small, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    VOID Paint(HDC hdc) override
    {
        PaintProfile(hdc);
        if (!IsRectEmpty(&m_rcBattery))
            PaintBattery(hdc);
        PaintInhibit(hdc);
    }

    PPHIT HitTest(POINT pt)
    {
        RECT rc = m_rcSlider;

        InflateRect(&rc, 0, Sc(2));
        if (!IsRectEmpty(&m_rcSlider) && PtInRect(&rc, pt))
            return PPH_SLIDER;
        if (PtInRect(&m_rcSwitch, pt))
            return PPH_SWITCH;
        return PPH_NONE;
    }

    VOID SetMode(INT Mode)
    {
        Mode = max(0, min(2, Mode));
        if (Mode == m_Mode)
            return;
        if (TrayPower_SetMode(Mode))
            m_Mode = Mode;
        m_Host->AppletChanged(FALSE);
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        PPHIT Kind;

        if (bPressed && m_PressKind == PPH_SLIDER)
        {
            SetMode(m_P->SliderValue(m_rcSlider, pt.x, 2));
            return;
        }
        Kind = HitTest(pt);
        if (Kind != m_HotKind)
        {
            m_HotKind = Kind;
            m_Host->AppletChanged(FALSE);
        }
    }

    VOID MouseLeave() override
    {
        m_HotKind = PPH_NONE;
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        m_PressKind = m_HotKind = HitTest(pt);
        if (m_PressKind == PPH_SLIDER)
            SetMode(m_P->SliderValue(m_rcSlider, pt.x, 2));
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonUp(POINT pt) override
    {
        PPHIT Pressed = m_PressKind;

        m_PressKind = PPH_NONE;
        if (Pressed == PPH_SWITCH && HitTest(pt) == PPH_SWITCH)
        {
            PpSetBlocked(!PpBlocked());
            m_Host->AppletChanged(TRUE);
            return;
        }
        m_Host->AppletChanged(FALSE);
    }

    VOID Wheel(POINT pt, INT Delta) override
    {
        if (HitTest(pt) == PPH_SLIDER)
            SetMode(m_Mode + (Delta > 0 ? 1 : -1));
    }
};

/* The flat panel: one row for each power mode */
class CFlatPower : public CPlasmaPower
{
public:
    INT m_HotRow;
    INT m_PressRow;

    CFlatPower() : m_HotRow(-1), m_PressRow(-1)
    {
    }

    UINT FlatTitleId() override
    {
        return IDS_FP_POWER;
    }

    UINT FlatLinkId() override
    {
        return IDS_FP_POWERSETTINGS;
    }

    INT ContentHeight() override
    {
        return m_Mode >= 0 ? 3 * Sc(44) : 0;
    }

    VOID FlatStatus(PWSTR Text, INT Length) override
    {
        WCHAR szState[64];

        Text[0] = 0;
        if (!HasBattery() || m_Status.BatteryLifePercent > 100)
            return;
        if (m_Status.BatteryFlag & 8)
        {
            LoadStringW(hExplorerInstance, IDS_PP_CHARGING, szState, _countof(szState));
            StringCchPrintfW(Text, Length, L"%u%% \x00B7 %s", m_Status.BatteryLifePercent, szState);
        }
        else if (m_Status.BatteryLifeTime != (DWORD)-1)
        {
            StringCchPrintfW(Text, Length, L"%u%% \x00B7 %lu:%02lu", m_Status.BatteryLifePercent,
                             m_Status.BatteryLifeTime / 3600, (m_Status.BatteryLifeTime / 60) % 60);
        }
        else
            StringCchPrintfW(Text, Length, L"%u%%", m_Status.BatteryLifePercent);
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        m_rcView = rcView;
    }

    RECT RowRect(INT i)
    {
        RECT rc = { m_rcView.left + Sc(12), m_rcView.top + i * Sc(44), m_rcView.right - Sc(12), m_rcView.top + (i + 1) * Sc(44) };

        return rc;
    }

    INT RowAt(POINT pt)
    {
        for (INT i = 0; m_Mode >= 0 && i < 3; i++)
        {
            RECT rc = RowRect(i);

            if (PtInRect(&rc, pt))
                return i;
        }
        return -1;
    }

    VOID Paint(HDC hdc) override
    {
        static const UINT Names[] = { IDS_PP_POWERSAVE, IDS_PP_BALANCED, IDS_PP_PERFORMANCE };
        static const PCWSTR Icons[] = { L"panel-saver", L"panel-balanced", L"panel-performance" };
        WCHAR szText[160];

        if (m_Mode < 0)
        {
            LoadStringW(hExplorerInstance, IDS_PP_NOPROFILES, szText, _countof(szText));
            m_P->DrawPlaceholder(hdc, m_rcView, m_rcView.right - m_rcView.left - 4 * Sc(12), NULL, szText, NULL, NULL, NULL,
                                 FALSE, m_F->Heading1Demi, m_F->Heading1H, m_F->Normal, m_F->NormalH, NULL);
            return;
        }
        for (INT i = 0; i < 3; i++)
        {
            LoadStringW(hExplorerInstance, Names[i], szText, _countof(szText));
            m_P->FlatRow(hdc, RowRect(i), m_HotRow == i, m_Mode == i, Icons[i], szText, NULL, m_F->Normal, m_F->Small);
        }
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        INT Row = RowAt(pt);

        if (Row != m_HotRow)
        {
            m_HotRow = Row;
            m_Host->AppletChanged(FALSE);
        }
    }

    VOID MouseLeave() override
    {
        m_HotRow = -1;
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        m_PressRow = RowAt(pt);
    }

    VOID LButtonUp(POINT pt) override
    {
        if (m_PressRow >= 0 && RowAt(pt) == m_PressRow)
            SetMode(m_PressRow);
        m_PressRow = -1;
    }

    VOID Wheel(POINT pt, INT Delta) override
    {
    }
};

CPlasmaApplet *PlasmaPower_Create(VOID)
{
    if (ShellThemeIsFlat())
        return new CFlatPower();
    /* TODO: the "Show Energy Information" and battery percentage actions of the title row */
    return new CPlasmaPower();
}
