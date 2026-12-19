/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Networks page of the Plasma system tray pop-up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <netioapi.h>
#include "plasmapopup.h"

enum PWHIT
{
    PWH_NONE,
    PWH_WIFI,
    PWH_AIRPLANE,
    PWH_ACTION,
    PWH_ITEM
};

enum
{
    PW_MAX_ROWS = 48,
    PW_MAX_TRAFFIC = 8,
    PW_TIMER_REFRESH = 0x70,
    PW_REFRESH_MS = 2000,
    PW_ID_SEARCH = 0x7101,
    PW_ID_KEY = 0x7102
};

struct PWROW
{
    TRAY_NET_ROW Net;
    INT Section;
    BOOL bSectionStart;
    INT Y;
    INT Height;
};

struct PWTRAFFIC
{
    GUID Interface;
    ULONG64 In;
    ULONG64 Out;
    ULONGLONG Tick;
    ULONG64 InRate;
    ULONG64 OutRate;
};

static VOID
PwByteSize(ULONG64 Bytes, PWSTR Text, INT Length)
{
    static const PCWSTR Units[] = { L"KiB", L"MiB", L"GiB", L"TiB" };
    double Value = (double)Bytes;
    INT Unit = -1;

    if (Bytes < 1024)
    {
        StringCchPrintfW(Text, Length, L"%I64u B", Bytes);
        return;
    }
    while (Value >= 1024.0 && Unit < (INT)_countof(Units) - 1)
    {
        Value /= 1024.0;
        Unit++;
    }
    StringCchPrintfW(Text, Length, L"%.1f %s", Value, Units[Unit]);
}

static LRESULT CALLBACK
PwEditProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    if (uMsg == WM_KEYDOWN && (wParam == VK_ESCAPE || wParam == VK_RETURN))
    {
        SendMessageW(GetParent(hwnd), WM_KEYDOWN, wParam, lParam);
        return 0;
    }
    if (uMsg == WM_CHAR && (wParam == L'\r' || wParam == 27))
        return 0;
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

class CPlasmaNetworks : public CPlasmaApplet
{
public:
    PWROW m_Rows[PW_MAX_ROWS];
    UINT m_cRows;
    TRAY_NET_ROW m_All[PW_MAX_ROWS];
    UINT m_cAll;
    PWTRAFFIC m_Traffic[PW_MAX_TRAFFIC];
    UINT m_cTraffic;
    BOOL m_bWifiOn;
    BOOL m_bAirplane;
    INT m_nWlan;
    HWND m_hwndSearch;
    HWND m_hwndKey;
    HBRUSH m_hbrView;
    RECT m_rcHeader;
    RECT m_rcView;
    RECT m_rcWifi;
    RECT m_rcAirplane;
    RECT m_rcHotspot;
    RECT m_rcSearch;
    RECT m_rcQr;
    INT m_MainH;
    INT m_SectionH;
    INT m_ContentH;
    INT m_Scroll;
    PWHIT m_HotKind;
    INT m_HotIndex;
    PWHIT m_PressKind;
    INT m_PressIndex;
    WCHAR m_szQuery[128];
    WCHAR m_szExpanded[128];
    WCHAR m_szConnecting[128];

    CPlasmaNetworks() :
        m_cRows(0), m_cAll(0), m_cTraffic(0), m_bWifiOn(FALSE), m_bAirplane(FALSE), m_nWlan(0), m_hwndSearch(NULL),
        m_hwndKey(NULL), m_hbrView(NULL), m_MainH(0), m_SectionH(0), m_ContentH(0), m_Scroll(0), m_HotKind(PWH_NONE),
        m_HotIndex(-1), m_PressKind(PWH_NONE), m_PressIndex(-1)
    {
        ZeroMemory(m_Rows, sizeof(m_Rows));
        ZeroMemory(m_All, sizeof(m_All));
        ZeroMemory(m_Traffic, sizeof(m_Traffic));
        SetRectEmpty(&m_rcHeader);
        SetRectEmpty(&m_rcView);
        SetRectEmpty(&m_rcWifi);
        SetRectEmpty(&m_rcAirplane);
        SetRectEmpty(&m_rcHotspot);
        SetRectEmpty(&m_rcSearch);
        SetRectEmpty(&m_rcQr);
        m_szQuery[0] = m_szExpanded[0] = m_szConnecting[0] = 0;
    }

    ~CPlasmaNetworks()
    {
        Close();
    }

    UINT TitleId() override
    {
        return IDS_KO_NETWORKS;
    }

    PCWSTR ConfigureCommand() override
    {
        return L"ms-settings:network-status";
    }

    UINT ConfigureTooltip() override
    {
        return IDS_PW_CONFIGURE;
    }

    HWND CreateEdit(UINT Id, DWORD Style)
    {
        HWND hwnd = CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | ES_AUTOHSCROLL | Style, 0, 0, 0, 0,
                                    m_Host->AppletWindow(), (HMENU)(UINT_PTR)Id, hExplorerInstance, NULL);

        if (hwnd)
        {
            SendMessageW(hwnd, WM_SETFONT, (WPARAM)m_F->Normal, FALSE);
            SetWindowSubclass(hwnd, PwEditProc, Id, 0);
            ShellPlasmaAttachChild(hwnd, m_Host->AppletWindow());
        }
        return hwnd;
    }

    VOID Open() override
    {
        WCHAR szCue[64];

        m_Scroll = 0;
        m_HotKind = m_PressKind = PWH_NONE;
        m_HotIndex = m_PressIndex = -1;
        m_szQuery[0] = m_szExpanded[0] = m_szConnecting[0] = 0;
        m_cTraffic = 0;
        if (m_hbrView)
            DeleteObject(m_hbrView);
        m_hbrView = CreateSolidBrush(m_P->Color(LntColorSetView, LntBackgroundNormal));
        m_hwndSearch = m_P->m_bFlat ? NULL : CreateEdit(PW_ID_SEARCH, 0);
        LoadStringW(hExplorerInstance, IDS_PW_SEARCH, szCue, _countof(szCue));
        SendMessageW(m_hwndSearch, EM_SETCUEBANNER, TRUE, (LPARAM)szCue);
        Load();
        TrayNetwork_Refresh(m_Host->AppletWindow(), TRUE);
        SetTimer(m_Host->AppletWindow(), PW_TIMER_REFRESH, PW_REFRESH_MS, NULL);
    }

    VOID Close() override
    {
        if (m_Host && IsWindow(m_Host->AppletWindow()))
            KillTimer(m_Host->AppletWindow(), PW_TIMER_REFRESH);
        if (m_hwndSearch)
            DestroyWindow(m_hwndSearch);
        if (m_hwndKey)
            DestroyWindow(m_hwndKey);
        m_hwndSearch = m_hwndKey = NULL;
        if (m_hbrView)
            DeleteObject(m_hbrView);
        m_hbrView = NULL;
    }

    VOID Refresh() override
    {
        Load();
    }

    VOID Timer(UINT_PTR Id) override
    {
        if (Id != PW_TIMER_REFRESH)
            return;
        TrayNetwork_Refresh(m_Host->AppletWindow(), FALSE);
        SampleTraffic();
        m_Host->AppletChanged(FALSE);
    }

    PWTRAFFIC *Traffic(const GUID &Interface)
    {
        for (UINT i = 0; i < m_cTraffic; i++)
        {
            if (IsEqualGUID(m_Traffic[i].Interface, Interface))
                return &m_Traffic[i];
        }
        return NULL;
    }

    VOID SampleTraffic()
    {
        ULONGLONG Now = GetTickCount64();

        for (UINT i = 0; i < m_cAll; i++)
        {
            MIB_IF_ROW2 Row;
            PWTRAFFIC *Entry;

            if (!m_All[i].bConnected)
                continue;
            ZeroMemory(&Row, sizeof(Row));
            if (ConvertInterfaceGuidToLuid(&m_All[i].ifGuid, &Row.InterfaceLuid) != NO_ERROR || GetIfEntry2(&Row) != NO_ERROR)
                continue;
            Entry = Traffic(m_All[i].ifGuid);
            if (!Entry)
            {
                if (m_cTraffic >= PW_MAX_TRAFFIC)
                    continue;
                Entry = &m_Traffic[m_cTraffic++];
                ZeroMemory(Entry, sizeof(*Entry));
                Entry->Interface = m_All[i].ifGuid;
            }
            else if (Now > Entry->Tick)
            {
                Entry->InRate = (Row.InOctets - Entry->In) * 1000 / (Now - Entry->Tick);
                Entry->OutRate = (Row.OutOctets - Entry->Out) * 1000 / (Now - Entry->Tick);
            }
            Entry->In = Row.InOctets;
            Entry->Out = Row.OutOctets;
            Entry->Tick = Now;
        }
    }

    BOOL Matches(const TRAY_NET_ROW &Net)
    {
        return !m_szQuery[0] || StrStrIW(Net.szName, m_szQuery) != NULL;
    }

    INT SectionOf(const TRAY_NET_ROW &Net)
    {
        if (Net.bConnected || (m_szConnecting[0] && !wcscmp(Net.szName, m_szConnecting)))
            return 0;
        if (Net.nType == 2 && Net.bConnectable && m_bWifiOn && !m_bAirplane)
            return 1;
        return 2;
    }

    static BOOL Before(const PWROW &Left, const PWROW &Right)
    {
        if (Left.Section != Right.Section)
            return Left.Section < Right.Section;
        if (Left.Net.bHasProfile != Right.Net.bHasProfile)
            return Left.Net.bHasProfile;
        if (Left.Net.nType != Right.Net.nType)
            return Left.Net.nType < Right.Net.nType;
        return Left.Net.nSignal > Right.Net.nSignal;
    }

    VOID Load()
    {
        BOOL bFound = FALSE;

        m_cAll = TrayNetwork_GetRows(m_All, _countof(m_All), &m_bWifiOn, &m_nWlan);
        m_bAirplane = TrayNetwork_GetAirplane();
        m_cRows = 0;
        for (UINT i = 0; i < m_cAll; i++)
        {
            if (m_All[i].bConnected && m_szConnecting[0] && !wcscmp(m_All[i].szName, m_szConnecting))
                m_szConnecting[0] = 0;
            if (m_All[i].nType == 2 && (!m_bWifiOn || m_bAirplane))
                continue;
            if (!Matches(m_All[i]))
                continue;
            ZeroMemory(&m_Rows[m_cRows], sizeof(m_Rows[m_cRows]));
            m_Rows[m_cRows].Net = m_All[i];
            m_Rows[m_cRows].Section = SectionOf(m_All[i]);
            for (UINT j = m_cRows; j > 0 && Before(m_Rows[j], m_Rows[j - 1]); j--)
            {
                PWROW Swap = m_Rows[j - 1];

                m_Rows[j - 1] = m_Rows[j];
                m_Rows[j] = Swap;
            }
            m_cRows++;
        }
        for (UINT i = 0; i < m_cRows; i++)
        {
            m_Rows[i].bSectionStart = !i || m_Rows[i].Section != m_Rows[i - 1].Section;
            bFound |= m_szExpanded[0] && !wcscmp(m_Rows[i].Net.szName, m_szExpanded);
        }
        if (m_szExpanded[0] && !bFound)
            Collapse();
    }

    INT HeaderHeight(HDC hdc) override
    {
        return m_P->m_bFlat ? 0 : Sc(30) + Sc(4);
    }

    INT ContentHeight() override
    {
        return m_ContentH;
    }

    UINT FlatTitleId() override
    {
        return m_nWlan > 0 ? IDS_FP_WIFI : IDS_FP_NETWORK;
    }

    UINT FlatLinkId() override
    {
        return IDS_FP_NETWORKSETTINGS;
    }

    INT FlatSwitch() override
    {
        return m_nWlan > 0 ? m_bWifiOn && !m_bAirplane : -1;
    }

    VOID OnFlatSwitch() override
    {
        if (!m_bAirplane)
            ToggleWifi();
    }

    VOID ToggleWifi()
    {
        TrayNetwork_SetWifi(!m_bWifiOn);
        m_bWifiOn = !m_bWifiOn;
        TrayNetwork_Refresh(m_Host->AppletWindow(), m_bWifiOn);
        Load();
        m_Host->AppletChanged(TRUE);
    }

    BOOL Expanded(UINT i)
    {
        return m_szExpanded[0] && !wcscmp(m_Rows[i].Net.szName, m_szExpanded);
    }

    BOOL HasSubtitle(UINT i)
    {
        return m_Rows[i].Net.bConnected || (m_szConnecting[0] && !wcscmp(m_Rows[i].Net.szName, m_szConnecting));
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        INT X = rcHeader.left, Y = rcHeader.top, Right = rcHeader.right;
        WCHAR szText[64];
        INT ListY = 0;

        m_rcHeader = rcHeader;
        m_rcView = rcView;
        SetRectEmpty(&m_rcWifi);
        SetRectEmpty(&m_rcAirplane);
        SetRectEmpty(&m_rcHotspot);
        SetRectEmpty(&m_rcQr);
        if (m_P->m_bFlat)
            SetRectEmpty(&m_rcSearch);
        else if (m_nWlan > 0)
        {
            SetRect(&m_rcWifi, X + Sc(4), Y + Sc(4), X + Sc(4) + Sc(58), Y + Sc(4) + Sc(22));
            SetRect(&m_rcAirplane, m_rcWifi.right + Sc(16), m_rcWifi.top, m_rcWifi.right + Sc(16) + Sc(58), m_rcWifi.bottom);
            LoadStringW(hExplorerInstance, IDS_PW_HOTSPOT, szText, _countof(szText));
            SetRect(&m_rcHotspot, m_rcAirplane.right + Sc(12) + Sc(4), Y,
                    m_rcAirplane.right + Sc(16) + Sc(34) + CPlasmaPainter::TextWidth(hdc, m_F->Normal, szText), Y + Sc(30));
            SetRect(&m_rcQr, Right - Sc(30), Y, Right, Y + Sc(30));
            SetRect(&m_rcSearch, m_rcHotspot.right + Sc(4), Y, m_rcQr.left - Sc(4), Y + Sc(30));
        }
        else
            SetRect(&m_rcSearch, X, Y, Right, Y + Sc(30));
        if (m_hwndSearch)
        {
            SetWindowPos(m_hwndSearch, NULL, m_rcSearch.left + Sc(30), m_rcSearch.top + Sc(6),
                         m_rcSearch.right - m_rcSearch.left - Sc(30) - Sc(6), Sc(30) - Sc(12),
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        m_MainH = Sc(4) + max(max(Sc(32), Sc(30)), m_F->NormalH + m_F->SmallH) + Sc(4);
        m_SectionH = Sc(12) + m_F->NormalH;
        if (m_P->m_bFlat)
        {
            m_MainH = Sc(44);
            m_SectionH = 0;
        }
        for (UINT i = 0; i < m_cRows; i++)
        {
            if (i && !m_P->m_bFlat)
                ListY += Sc(4);
            if (m_Rows[i].bSectionStart)
                ListY += m_SectionH;
            m_Rows[i].Y = ListY;
            m_Rows[i].Height = m_MainH + (Expanded(i) ? Sc(4) + Sc(30) + Sc(4) : 0);
            ListY += m_Rows[i].Height;
        }
        m_ContentH = m_cRows ? ListY + (m_P->m_bFlat ? 0 : Sc(8)) : 0;
        SetScroll(m_Scroll);
        PlaceKey();
    }

    VOID SetScroll(INT Scroll)
    {
        Scroll = max(0, min(Scroll, max(0, m_ContentH - (INT)(m_rcView.bottom - m_rcView.top))));
        if (Scroll != m_Scroll)
        {
            m_Scroll = Scroll;
            PlaceKey();
            m_Host->AppletChanged(FALSE);
        }
    }

    RECT ItemRect(UINT i)
    {
        INT Side = Sc(m_P->m_bFlat ? 12 : 8);
        RECT rc = { m_rcView.left + Side, m_rcView.top + m_Rows[i].Y - m_Scroll, m_rcView.right - Side,
                    m_rcView.top + m_Rows[i].Y - m_Scroll + m_Rows[i].Height };

        return rc;
    }

    RECT KeyRect(UINT i)
    {
        RECT rc = ItemRect(i);

        SetRect(&rc, rc.left + Sc(18), rc.top + m_MainH + Sc(4), rc.right - Sc(18), rc.top + m_MainH + Sc(4) + Sc(30));
        return rc;
    }

    PCWSTR ActionText(UINT i, PWSTR Text, INT Length, PCWSTR *Icon)
    {
        if (m_Rows[i].Net.nType != 2)
            return NULL;
        LoadStringW(hExplorerInstance, m_Rows[i].Net.bConnected ? IDS_PW_DISCONNECT : IDS_PW_CONNECT, Text, Length);
        *Icon = m_Rows[i].Net.bConnected ? L"plug_disconnected" : L"plug_connected";
        return Text;
    }

    RECT ActionRect(HDC hdc, UINT i)
    {
        RECT rc = ItemRect(i), rcAction;
        WCHAR szText[64];
        PCWSTR Icon = NULL;
        SIZE Size;

        SetRectEmpty(&rcAction);
        if (!ActionText(i, szText, _countof(szText), &Icon))
            return rcAction;
        if (m_P->m_bFlat)
        {
            /* The row itself connects and disconnects */
            rc.bottom = rc.top + m_MainH;
            return rc;
        }
        Size = m_P->TextButtonSize(hdc, m_F->Normal, Icon, szText, FALSE);
        /* TODO: the expand button and the Speed and Details views of a connection */
        SetRect(&rcAction, rc.right - Sc(4) - Size.cx, rc.top + (m_MainH - Size.cy) / 2, rc.right - Sc(4),
                rc.top + (m_MainH - Size.cy) / 2 + Size.cy);
        return rcAction;
    }

    VOID PlaceKey()
    {
        for (UINT i = 0; m_hwndKey && i < m_cRows; i++)
        {
            if (Expanded(i))
            {
                RECT rc = KeyRect(i);
                BOOL bShow = rc.top >= m_rcView.top && rc.bottom <= m_rcView.bottom;

                SetWindowPos(m_hwndKey, NULL, rc.left + Sc(6), rc.top + Sc(6), rc.right - rc.left - Sc(12),
                             rc.bottom - rc.top - Sc(12),
                             SWP_NOZORDER | SWP_NOACTIVATE | (bShow ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
                return;
            }
        }
    }

    PCWSTR RowIcon(const TRAY_NET_ROW &Net)
    {
        if (Net.nType != 2)
            return NULL;
        if (Net.nSignal >= 75)
            return L"wifi_1";
        if (Net.nSignal >= 50)
            return L"wifi_2";
        if (Net.nSignal >= 25)
            return L"wifi_3";
        return L"wifi_4";
    }

    VOID Subtitle(UINT i, PWSTR Text, INT Length)
    {
        PWTRAFFIC *Entry;
        WCHAR szFormat[64], szIn[32], szOut[32];

        Text[0] = 0;
        if (m_szConnecting[0] && !wcscmp(m_Rows[i].Net.szName, m_szConnecting) && !m_Rows[i].Net.bConnected)
        {
            LoadStringW(hExplorerInstance, IDS_PW_CONNECTING, Text, Length);
            return;
        }
        if (!m_Rows[i].Net.bConnected)
            return;
        Entry = Traffic(m_Rows[i].Net.ifGuid);
        PwByteSize(Entry ? Entry->InRate : 0, szIn, _countof(szIn));
        PwByteSize(Entry ? Entry->OutRate : 0, szOut, _countof(szOut));
        LoadStringW(hExplorerInstance, IDS_PW_TRAFFIC, szFormat, _countof(szFormat));
        StringCchPrintfW(Text, Length, szFormat, szIn, szOut);
    }

    /* A drawing of the theme for the flat panel */
    PCWSTR FlatIcon(const TRAY_NET_ROW &Net)
    {
        if (Net.nType != 2)
            return Net.bConnected ? L"tray-wired" : L"tray-wired-off";
        return Net.nSignal >= 75 ? L"tray-wifi-4" : Net.nSignal >= 50 ? L"tray-wifi-3" :
               Net.nSignal >= 25 ? L"tray-wifi-2" : L"tray-wifi-1";
    }

    UINT FlatState(UINT i)
    {
        const TRAY_NET_ROW &Net = m_Rows[i].Net;

        if (Net.bConnected)
            return Net.nType == 2 && Net.bSecure ? IDS_FP_CONNECTEDSECURED : IDS_PW_CONNECTED;
        if (m_szConnecting[0] && !wcscmp(Net.szName, m_szConnecting))
            return IDS_PW_CONNECTING;
        if (Net.nType == 2 && Net.bConnectable)
            return Net.bSecure ? IDS_FP_SECURED : IDS_FP_OPEN;
        return IDS_PP_NOTAVAILABLE;
    }

    VOID PaintHeader(HDC hdc)
    {
        COLORREF Ink = m_P->Color(LntColorSetWindow, LntForegroundNormal);
        RECT rc;

        if (m_nWlan > 0)
        {
            WCHAR szText[64];
            HBITMAP hbm = NULL;
            HDC hdcLayer;

            m_P->DrawSwitch(hdc, m_rcWifi.left, m_rcWifi.top, m_bWifiOn && !m_bAirplane, m_HotKind == PWH_WIFI, !m_bAirplane,
                            m_bWifiOn ? L"wifi_1" : L"wifi_off", NULL, m_F->Normal);
            m_P->DrawSwitch(hdc, m_rcAirplane.left, m_rcAirplane.top, m_bAirplane, m_HotKind == PWH_AIRPLANE, TRUE,
                            L"airplane", NULL, m_F->Normal);
            LoadStringW(hExplorerInstance, IDS_PW_HOTSPOT, szText, _countof(szText));
            hdcLayer = m_P->BeginLayer(hdc, m_rcHotspot, &hbm);
            /* TODO: the mobile hotspot behind the Hotspot button */
            m_P->DrawTextButton(hdcLayer ? hdcLayer : hdc, m_rcHotspot, m_F->Normal, NULL, szText, FALSE, FALSE, FALSE);
            if (hdcLayer)
                CPlasmaPainter::EndLayer(hdc, hdcLayer, hbm, m_rcHotspot, 128);
            hdcLayer = m_P->BeginLayer(hdc, m_rcQr, &hbm);
            m_P->DrawToolIcon(hdcLayer ? hdcLayer : hdc, m_rcQr, L"qr_code", FALSE, FALSE, FALSE, Sc(22));
            if (hdcLayer)
                CPlasmaPainter::EndLayer(hdc, hdcLayer, hbm, m_rcQr, 128);
        }
        m_P->DrawFrame(hdc, m_rcSearch, L"widgets/lineedit", L"base", LntColorSetView);
        SetRect(&rc, m_rcSearch.left + Sc(8), (m_rcSearch.top + m_rcSearch.bottom - Sc(16)) / 2, m_rcSearch.left + Sc(8) + Sc(16),
                (m_rcSearch.top + m_rcSearch.bottom - Sc(16)) / 2 + Sc(16));
        m_P->DrawIcon(hdc, L"search", rc, Ink);
    }

    VOID PaintEmpty(HDC hdc)
    {
        UINT Text, Explanation = 0;
        PCWSTR Icon = NULL;
        WCHAR szText[96], szExplanation[128];

        if (m_bAirplane && m_nWlan > 0)
        {
            Icon = L"airplane";
            Text = IDS_PW_AIRPLANE;
            Explanation = m_szQuery[0] ? IDS_PW_AIRPLANEHINT : 0;
        }
        else if (!m_bWifiOn && m_nWlan > 0)
        {
            Icon = L"wifi_off";
            Text = IDS_PW_WIFIOFF;
            Explanation = m_szQuery[0] ? IDS_PW_WIFIHINT : 0;
        }
        else if (m_nWlan > 0 && !m_szQuery[0])
        {
            Icon = L"arrow_sync";
            Text = IDS_PW_LOOKING;
        }
        else if (m_szQuery[0])
            Text = IDS_PW_NOMATCHES;
        else
            Text = IDS_PW_NOCONNECTIONS;
        LoadStringW(hExplorerInstance, Text, szText, _countof(szText));
        szExplanation[0] = 0;
        if (Explanation)
            LoadStringW(hExplorerInstance, Explanation, szExplanation, _countof(szExplanation));
        m_P->DrawPlaceholder(hdc, m_rcView, m_rcView.right - m_rcView.left - 4 * Sc(8), Icon, szText, szExplanation, NULL,
                             NULL, FALSE, m_F->Heading1Demi, m_F->Heading1H, m_F->Normal, m_F->NormalH, NULL);
    }

    VOID Paint(HDC hdc) override
    {
        static const UINT Sections[] = { IDS_PW_CONNECTED, IDS_PW_AVAILABLE, IDS_PW_UNAVAILABLE };
        WCHAR szText[96], szSubtitle[96];
        HRGN hClip;

        if (!m_P->m_bFlat)
            PaintHeader(hdc);
        hClip = CreateRectRgnIndirect(&m_rcView);
        ExtSelectClipRgn(hdc, hClip, RGN_AND);
        if (!m_cRows)
            PaintEmpty(hdc);
        for (UINT i = 0; i < m_cRows; i++)
        {
            RECT rc = ItemRect(i), rcAction, rcMain;
            PCWSTR Icon = NULL;

            if (rc.bottom < m_rcView.top || rc.top - m_SectionH > m_rcView.bottom)
                continue;
            if (m_P->m_bFlat)
            {
                rcMain = rc;
                rcMain.bottom = rc.top + m_MainH;
                LoadStringW(hExplorerInstance, FlatState(i), szSubtitle, _countof(szSubtitle));
                m_P->FlatRow(hdc, rcMain, m_HotIndex == (INT)i && (m_HotKind == PWH_ITEM || m_HotKind == PWH_ACTION),
                             m_Rows[i].Net.bConnected, FlatIcon(m_Rows[i].Net), m_Rows[i].Net.szName, szSubtitle,
                             m_F->Normal, m_F->Small);
                if (Expanded(i))
                    m_P->DrawFrame(hdc, KeyRect(i), L"widgets/lineedit", L"base", LntColorSetView);
                continue;
            }
            if (m_Rows[i].bSectionStart)
            {
                LoadStringW(hExplorerInstance, Sections[m_Rows[i].Section], szText, _countof(szText));
                m_P->DrawSectionHeader(hdc, rc.left, rc.top - m_F->NormalH, rc.right, szText, m_F->Bold, m_F->NormalH);
            }
            if (m_HotIndex == (INT)i && (m_HotKind == PWH_ITEM || m_HotKind == PWH_ACTION))
                m_P->DrawFrame(hdc, rc, L"widgets/viewitem", L"hover", LntColorSetWindow);
            rcAction = ActionRect(hdc, i);
            rcMain = rc;
            rcMain.bottom = rc.top + m_MainH;
            Subtitle(i, szSubtitle, _countof(szSubtitle));
            /* TODO: the wired connection icon: the Fluent set has no drawing of an Ethernet connection */
            m_P->DrawListItem(hdc, rcMain, RowIcon(m_Rows[i].Net), NULL, m_Rows[i].Net.szName, szSubtitle, m_F->Normal,
                              m_F->Small, m_F->NormalH, m_F->SmallH,
                              IsRectEmpty(&rcAction) ? rc.right - Sc(4) : rcAction.left - Sc(5));
            if (ActionText(i, szText, _countof(szText), &Icon))
            {
                m_P->DrawTextButton(hdc, rcAction, m_F->Normal, Icon, szText, FALSE,
                                    m_HotKind == PWH_ACTION && m_HotIndex == (INT)i,
                                    m_PressKind == PWH_ACTION && m_PressIndex == (INT)i && m_HotKind == PWH_ACTION &&
                                        m_HotIndex == (INT)i);
            }
            if (Expanded(i))
                m_P->DrawFrame(hdc, KeyRect(i), L"widgets/lineedit", L"base", LntColorSetView);
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);
    }

    VOID HitTest(POINT pt, PWHIT *Kind, INT *Index)
    {
        HDC hdc;

        *Kind = PWH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcWifi, pt))
            *Kind = m_bAirplane ? PWH_NONE : PWH_WIFI;
        else if (PtInRect(&m_rcAirplane, pt))
            *Kind = PWH_AIRPLANE;
        if (*Kind != PWH_NONE || !PtInRect(&m_rcView, pt))
            return;
        hdc = GetDC(m_Host->AppletWindow());
        for (UINT i = 0; i < m_cRows; i++)
        {
            RECT rc = ItemRect(i), rcAction = ActionRect(hdc, i);

            if (PtInRect(&rcAction, pt))
                *Kind = PWH_ACTION;
            else if (PtInRect(&rc, pt))
                *Kind = PWH_ITEM;
            else
                continue;
            *Index = (INT)i;
            break;
        }
        ReleaseDC(m_Host->AppletWindow(), hdc);
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        PWHIT Kind;
        INT Index;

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
        m_HotKind = PWH_NONE;
        m_HotIndex = -1;
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_Host->AppletChanged(FALSE);
    }

    VOID Collapse()
    {
        m_szExpanded[0] = 0;
        if (m_hwndKey)
            DestroyWindow(m_hwndKey);
        m_hwndKey = NULL;
    }

    VOID Expand(UINT i)
    {
        WCHAR szCue[64];

        Collapse();
        StringCchCopyW(m_szExpanded, _countof(m_szExpanded), m_Rows[i].Net.szName);
        m_hwndKey = CreateEdit(PW_ID_KEY, ES_PASSWORD);
        LoadStringW(hExplorerInstance, IDS_PW_PASSWORD, szCue, _countof(szCue));
        SendMessageW(m_hwndKey, EM_SETCUEBANNER, TRUE, (LPARAM)szCue);
        m_Host->AppletChanged(TRUE);
        if (m_hwndKey)
            SetFocus(m_hwndKey);
    }

    VOID Connect(UINT i, PCWSTR Key)
    {
        if (TrayNetwork_Connect(&m_Rows[i].Net, Key) == ERROR_SUCCESS)
            StringCchCopyW(m_szConnecting, _countof(m_szConnecting), m_Rows[i].Net.szName);
        Collapse();
        Load();
        m_Host->AppletChanged(TRUE);
        TrayNetwork_Refresh(m_Host->AppletWindow(), FALSE);
    }

    VOID Activate(UINT i)
    {
        if (m_Rows[i].Net.bConnected)
        {
            TrayNetwork_Disconnect(&m_Rows[i].Net);
            TrayNetwork_Refresh(m_Host->AppletWindow(), FALSE);
        }
        else if (TrayNetwork_NeedsKey(&m_Rows[i].Net))
            Expand(i);
        else
            Connect(i, NULL);
    }

    VOID LButtonUp(POINT pt) override
    {
        PWHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        HitTest(pt, &Kind, &Index);
        m_PressKind = PWH_NONE;
        m_PressIndex = -1;
        m_Host->AppletChanged(FALSE);
        if (Kind != Pressed || Index != PressedIndex)
            return;
        switch (Kind)
        {
            case PWH_WIFI:
                ToggleWifi();
                break;
            case PWH_AIRPLANE:
                TrayNetwork_SetAirplane(!m_bAirplane);
                TrayNetwork_Refresh(m_Host->AppletWindow(), FALSE);
                Load();
                m_Host->AppletChanged(TRUE);
                break;
            case PWH_ACTION:
                Activate(Index);
                break;
            case PWH_ITEM:
                if (Expanded(Index))
                {
                    Collapse();
                    m_Host->AppletChanged(TRUE);
                }
                break;
            default:
                break;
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
        HWND hwndFocus = GetFocus();

        if (Key == VK_ESCAPE && m_szExpanded[0])
        {
            Collapse();
            m_Host->AppletChanged(TRUE);
            SetFocus(m_hwndSearch);
            return TRUE;
        }
        if (Key == VK_RETURN && m_hwndKey && hwndFocus == m_hwndKey)
        {
            WCHAR szKey[128];

            GetWindowTextW(m_hwndKey, szKey, _countof(szKey));
            for (UINT i = 0; i < m_cRows; i++)
            {
                if (Expanded(i) && wcslen(szKey) >= 8)
                {
                    Connect(i, szKey);
                    break;
                }
            }
            SecureZeroMemory(szKey, sizeof(szKey));
            return TRUE;
        }
        if (Key == 'F' && (GetKeyState(VK_CONTROL) & 0x8000) && m_hwndSearch)
        {
            SetFocus(m_hwndSearch);
            return TRUE;
        }
        return FALSE;
    }

    BOOL Command(WPARAM wParam, LPARAM lParam) override
    {
        if (LOWORD(wParam) == PW_ID_SEARCH && HIWORD(wParam) == EN_CHANGE)
        {
            GetWindowTextW(m_hwndSearch, m_szQuery, _countof(m_szQuery));
            m_Scroll = 0;
            Load();
            m_Host->AppletChanged(TRUE);
            return TRUE;
        }
        return FALSE;
    }

    HBRUSH CtlColor(HDC hdc, HWND hwndChild) override
    {
        if (hwndChild != m_hwndSearch && hwndChild != m_hwndKey)
            return NULL;
        SetTextColor(hdc, m_P->Color(LntColorSetView, LntForegroundNormal));
        SetBkColor(hdc, m_P->Color(LntColorSetView, LntBackgroundNormal));
        return m_hbrView;
    }

    VOID Focus() override
    {
        if (m_hwndSearch)
            SetFocus(m_hwndSearch);
    }
};

CPlasmaApplet *PlasmaNetworks_Create(VOID)
{
    return new CPlasmaNetworks();
}
