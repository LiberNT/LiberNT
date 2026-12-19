/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System tray pop-up laid out like the expanded Plasma system tray, drawn from the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <windowsx.h>
#include <libernt/dwmframe.h>
#include "plasmapopup.h"

enum PTHIT
{
    PTH_NONE,
    PTH_SWITCH,
    PTH_CONFIGURE,
    PTH_PIN,
    PTH_ITEM,
    PTH_BACK,
    PTH_ACTION,
    PTH_APPLET
};

enum
{
    PT_TIMER_ANIM = 1,
    PT_TIMER_PAGE = 2,
    PT_MAX_ACTIONS = 4,
    PT_WM_REFRESH = WM_APP + 0x61
};

enum PTPART
{
    PT_PART_ALL,
    PT_PART_CHROME,
    PT_PART_PAGE
};

typedef CPlasmaApplet *(*PFN_PT_CREATE)(VOID);

struct PTITEM
{
    UINT Label;
    PCWSTR Glyph;
    PFN_PT_CREATE Create;
    BOOL (*Present)(VOID);
};

static const PTITEM g_PtItems[] = {
    { IDS_KO_NOTIFICATIONS, L"alert", PlasmaNotifications_Create, NULL },
    { IDS_KO_AUDIO, L"speaker_2", PlasmaAudio_Create, NULL },
    { IDS_KO_BLUETOOTH, L"bluetooth", PlasmaBluetooth_Create, NULL },
    { IDS_KO_NETWORKS, L"wifi_1", PlasmaNetworks_Create, NULL },
    { IDS_KO_POWER, L"battery_10", PlasmaPower_Create, NULL },
    { IDS_KO_MEDIA, L"play", PlasmaMedia_Create, PlasmaMedia_Present },
};

C_ASSERT(PLASMA_TRAY_NOTIFICATIONS == 0 && PLASMA_TRAY_AUDIO == 1 && PLASMA_TRAY_BLUETOOTH == 2 &&
         PLASMA_TRAY_NETWORKS == 3 && PLASMA_TRAY_POWER == 4 && PLASMA_TRAY_MEDIA == 5 && _countof(g_PtItems) == 6);

typedef CWinTraits<WS_POPUP | WS_CLIPCHILDREN, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED> CPlasmaTrayTraits;

class CPlasmaTrayWnd : public CWindowImpl<CPlasmaTrayWnd, CWindow, CPlasmaTrayTraits>,
                       public CPlasmaPainter,
                       public CPlasmaAppletHost
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaSystemTray", 0, COLOR_WINDOW)

    HWND m_hwndPanel;
    RECT m_rcAnchor;
    HFONT m_hFont;
    HFONT m_hTitle;
    PLASMA_FONTS m_Fonts;
    CPlasmaApplet *m_Applets[_countof(g_PtItems)];
    INT m_Page;
    PLASMA_APPLET_ACTION m_Actions[PT_MAX_ACTIONS];
    RECT m_rcActions[PT_MAX_ACTIONS];
    UINT m_cActions;
    RECT m_rcBack;
    RECT m_rcAppletHeader;
    RECT m_rcView;
    RECT m_rcFooter;
    INT m_FontH;
    INT m_TitleH;
    LNT_FRAME_MARGINS m_Dialog;
    LNT_FRAME_MARGINS m_Tool;
    PCWSTR m_ToolHover;
    PCWSTR m_ToolPressed;
    DWORD m_Borders;
    SIZE m_Size;
    INT m_RowH;
    INT m_ToolW;
    INT m_ToolH;
    INT m_CellW;
    INT m_CellH;
    RECT m_rcHeading;
    RECT m_rcTitle;
    RECT m_rcConfigure;
    RECT m_rcPin;
    RECT m_rcGrid;
    INT m_Current;
    INT m_Items[_countof(g_PtItems)];
    INT m_cItems;
    PTHIT m_HotKind;
    INT m_HotIndex;
    PTHIT m_PressKind;
    INT m_PressIndex;
    BOOL m_bPinned;
    BOOL m_bFromGrid;
    RECT m_rcSwitch;
    HFONT m_hFontLink;
    BOOL m_bTracking;
    UINT m_uEdge;
    POINT m_ptFinal;
    INT m_SlideLen;
    ULONGLONG m_AnimT0;
    ULONGLONG m_LastDismiss;
    HBITMAP m_hbmFrame;
    double m_SlideValue;
    PTPART m_Part;
    LONG m_VisualIndex;
    SHELL_PLASMA_LAYER m_PageOld;
    SHELL_PLASMA_LAYER m_PageNew;
    BOOL m_bPagePush;
    LONG m_HeadingFrom;
    ULONGLONG m_PageT0;
    ULONGLONG m_PageElapsed;

    CPlasmaTrayWnd() :
        m_hwndPanel(NULL), m_hFont(NULL), m_hTitle(NULL),
        m_FontH(0), m_TitleH(0), m_ToolHover(NULL), m_ToolPressed(NULL), m_Borders(LNT_FRAME_BORDER_ALL), m_RowH(0),
        m_ToolW(0), m_ToolH(0), m_CellW(0), m_CellH(0), m_Current(0), m_cItems(0), m_HotKind(PTH_NONE), m_HotIndex(-1),
        m_PressKind(PTH_NONE), m_PressIndex(-1), m_bPinned(FALSE), m_bFromGrid(FALSE), m_hFontLink(NULL), m_bTracking(FALSE), m_uEdge(ABE_BOTTOM),
        m_SlideLen(0), m_AnimT0(0), m_LastDismiss(0), m_hbmFrame(NULL), m_SlideValue(1.0), m_Part(PT_PART_ALL),
        m_VisualIndex(-1), m_bPagePush(TRUE), m_HeadingFrom(0), m_PageT0(0),
        m_PageElapsed(0)
    {
        ZeroMemory(&m_rcAnchor, sizeof(m_rcAnchor));
        ZeroMemory(&m_PageOld, sizeof(m_PageOld));
        ZeroMemory(&m_PageNew, sizeof(m_PageNew));
        ZeroMemory(&m_Dialog, sizeof(m_Dialog));
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        ZeroMemory(&m_Size, sizeof(m_Size));
        ZeroMemory(&m_ptFinal, sizeof(m_ptFinal));
        SetRectEmpty(&m_rcHeading);
        SetRectEmpty(&m_rcTitle);
        SetRectEmpty(&m_rcConfigure);
        SetRectEmpty(&m_rcPin);
        SetRectEmpty(&m_rcGrid);
        SetRectEmpty(&m_rcBack);
        SetRectEmpty(&m_rcSwitch);
        SetRectEmpty(&m_rcAppletHeader);
        SetRectEmpty(&m_rcView);
        SetRectEmpty(&m_rcFooter);
        ZeroMemory(&m_Fonts, sizeof(m_Fonts));
        ZeroMemory(m_Applets, sizeof(m_Applets));
        ZeroMemory(m_Actions, sizeof(m_Actions));
        ZeroMemory(m_rcActions, sizeof(m_rcActions));
        m_Page = -1;
        m_cActions = 0;
    }

    CPlasmaTrayWnd(const CPlasmaTrayWnd &) = delete;
    CPlasmaTrayWnd &operator=(const CPlasmaTrayWnd &) = delete;

    ~CPlasmaTrayWnd()
    {
        for (UINT i = 0; i < _countof(m_Applets); i++)
            delete m_Applets[i];
        DeleteFonts();
        if (m_hbmFrame)
            DeleteObject(m_hbmFrame);
        ShellFreePlasmaLayer(&m_PageOld);
        ShellFreePlasmaLayer(&m_PageNew);
    }

    HWND AppletWindow() override
    {
        return m_hWnd;
    }

    CPlasmaPainter *AppletPainter() override
    {
        return this;
    }

    const PLASMA_FONTS *AppletFonts() override
    {
        return &m_Fonts;
    }

    VOID AppletChanged(BOOL bRelayout) override
    {
        if (bRelayout)
            Layout();
        InvalidateRect(NULL, FALSE);
    }

    VOID AppletHidePopup() override
    {
        Hide();
    }

    CPlasmaApplet *Applet()
    {
        return m_Page >= 0 ? m_Applets[m_Page] : NULL;
    }

    VOID DeleteFonts()
    {
        HFONT *Fonts[] = { &m_Fonts.Normal, &m_Fonts.Small, &m_Fonts.Bold, &m_Fonts.Heading1, &m_Fonts.Heading1Demi,
                           &m_Fonts.Heading4Demi };

        for (UINT i = 0; i < _countof(Fonts); i++)
        {
            if (*Fonts[i])
                DeleteObject(*Fonts[i]);
            *Fonts[i] = NULL;
        }
        if (m_hFontLink)
            DeleteObject(m_hFontLink);
        m_hFont = m_hTitle = m_hFontLink = NULL;
    }

    static HFONT ScaledFont(const LOGFONTW &Base, INT Percent, LONG Weight)
    {
        LOGFONTW Font = Base;

        Font.lfHeight = MulDiv(Base.lfHeight, Percent, 100);
        Font.lfWeight = Weight;
        return CreateFontIndirectW(&Font);
    }

    VOID CreateFonts()
    {
        LOGFONTW Base;

        DeleteFonts();
        MessageFont(&Base);
        if (m_bFlat)
            Base.lfHeight = -Sc(14);
        m_Fonts.Normal = CreateFontIndirectW(&Base);
        m_Fonts.Small = ScaledFont(Base, 80, Base.lfWeight);
        m_Fonts.Bold = ScaledFont(Base, 100, FW_BOLD);
        m_Fonts.Heading1 = ScaledFont(Base, 135, FW_NORMAL);
        m_Fonts.Heading1Demi = ScaledFont(Base, 135, FW_SEMIBOLD);
        m_Fonts.Heading4Demi = ScaledFont(Base, 110, FW_SEMIBOLD);
        if (m_bFlat)
        {
            HFONT *Titles[] = { &m_Fonts.Bold, &m_Fonts.Heading1, &m_Fonts.Heading1Demi, &m_Fonts.Heading4Demi };

            for (UINT i = 0; i < _countof(Titles); i++)
            {
                DeleteObject(*Titles[i]);
                *Titles[i] = ScaledFont(Base, 100, FW_SEMIBOLD);
            }
            DeleteObject(m_Fonts.Small);
            Base.lfHeight = -Sc(12);
            m_Fonts.Small = CreateFontIndirectW(&Base);
            Base.lfHeight = -Sc(13);
            m_hFontLink = CreateFontIndirectW(&Base);
        }
        m_Fonts.NormalH = LineHeight(m_Fonts.Normal);
        m_Fonts.SmallH = LineHeight(m_Fonts.Small);
        m_Fonts.Heading1H = LineHeight(m_Fonts.Heading1);
        m_Fonts.Heading4H = LineHeight(m_Fonts.Heading4Demi);
        m_hFont = m_Fonts.Normal;
        m_hTitle = m_Fonts.Heading1;
        m_FontH = m_Fonts.NormalH;
        m_TitleH = m_Fonts.Heading1H;
    }

    VOID Layout()
    {
        INT Content = Sc(18) * 24, Grid = Sc(18), IconSm = Sc(22), Spacing = Sc(5), X0, Top, HeaderH = 0, FooterH = 0;
        INT Right, BandTop;
        CPlasmaApplet *pApplet = Applet();
        HDC hdc;

        FrameMargins(L"dialogs/background", NULL, &m_Dialog);
        m_ToolHover = FirstPrefix(L"widgets/button", L"toolbutton-hover", L"normal");
        m_ToolPressed = FirstPrefix(L"widgets/button", L"toolbutton-pressed", L"pressed");
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        if (m_ToolHover)
            FrameMargins(L"widgets/button", m_ToolHover, &m_Tool);
        m_ToolW = max(Grid, IconSm) + m_Tool.Left + m_Tool.Right;
        m_ToolH = max(Grid, IconSm) + m_Tool.Top + m_Tool.Bottom;
        if (m_bFlat)
        {
            LayoutFlat();
            return;
        }
        m_RowH = max(m_ToolH, m_TitleH);
        m_Size.cx = Content + m_Dialog.Left + m_Dialog.Right;
        m_Size.cy = Content + m_Dialog.Top + m_Dialog.Bottom;

        X0 = m_Dialog.Left;
        Top = m_Dialog.Top;
        BandTop = Top + m_RowH + m_Dialog.Bottom;
        hdc = GetDC();
        if (pApplet)
        {
            HeaderH = pApplet->HeaderHeight(hdc);
            FooterH = pApplet->FooterHeight(hdc);
        }
        SetRect(&m_rcHeading, 0, 0, m_Size.cx, BandTop + HeaderH);
        SetRect(&m_rcPin, X0 + Content - m_ToolW, Top + (m_RowH - m_ToolH) / 2, X0 + Content,
                Top + (m_RowH - m_ToolH) / 2 + m_ToolH);
        SetRect(&m_rcConfigure, m_rcPin.left - Spacing - m_ToolW, m_rcPin.top, m_rcPin.left - Spacing, m_rcPin.bottom);
        Right = m_rcConfigure.left;
        if (pApplet && !pApplet->ConfigureCommand())
        {
            SetRectEmpty(&m_rcConfigure);
            Right = m_rcPin.left;
        }
        m_cActions = pApplet ? pApplet->Actions(m_Actions, PT_MAX_ACTIONS) : 0;
        for (UINT i = m_cActions; i-- > 0;)
        {
            SetRect(&m_rcActions[i], Right - Spacing - m_ToolW, m_rcPin.top, Right - Spacing, m_rcPin.bottom);
            Right = m_rcActions[i].left;
        }
        if (pApplet)
        {
            SetRect(&m_rcBack, X0, m_rcPin.top, X0 + m_ToolW, m_rcPin.bottom);
            SetRect(&m_rcTitle, m_rcBack.right + Spacing, Top, Right - Spacing, Top + m_RowH);
        }
        else
        {
            SetRectEmpty(&m_rcBack);
            SetRect(&m_rcTitle, X0 + Sc(8), Top, Right - Spacing, Top + m_RowH);
        }
        SetRect(&m_rcGrid, X0, BandTop + Sc(4), X0 + Content, Top + Content);
        m_CellW = (m_rcGrid.right - m_rcGrid.left) / 2;
        m_CellH = 2 * m_FontH + 2 * Sc(4);
        SetRect(&m_rcAppletHeader, X0, BandTop, X0 + Content, BandTop + HeaderH);
        SetRect(&m_rcView, 0, m_rcHeading.bottom, m_Size.cx, m_Size.cy);
        SetRectEmpty(&m_rcFooter);
        if (FooterH)
        {
            SetRect(&m_rcFooter, 0, m_Size.cy - m_Dialog.Bottom - FooterH, m_Size.cx, m_Size.cy);
            m_rcView.bottom = m_rcFooter.top;
        }
        if (pApplet)
            pApplet->Layout(hdc, m_rcAppletHeader, m_rcView, m_rcFooter);
        ReleaseDC(hdc);
    }

    /* A panel of 360 px, as high as its list: a title row, the list and a link to the settings */
    VOID LayoutFlat()
    {
        CPlasmaApplet *pApplet = Applet();
        INT X0 = m_Dialog.Left, Content = Sc(360) - m_Dialog.Left - m_Dialog.Right, Right = X0 + Content;
        INT Top = m_Dialog.Top, HeaderH, FooterH, LinkH, View = Sc(352), Title = X0 + Sc(4), Height;
        SIZE Old = m_Size;
        HDC hdc = GetDC();

        m_RowH = Sc(32);
        HeaderH = pApplet ? pApplet->HeaderHeight(hdc) : 0;
        FooterH = pApplet ? pApplet->FooterHeight(hdc) : 0;
        LinkH = pApplet && pApplet->FlatLinkId() ? Sc(8) + Sc(35) : 0;
        SetRect(&m_rcHeading, 0, 0, Sc(360), Top + m_RowH + Sc(8) + HeaderH);
        SetRectEmpty(&m_rcPin);
        SetRectEmpty(&m_rcBack);
        SetRectEmpty(&m_rcSwitch);
        if (pApplet && m_bFromGrid)
        {
            SetRect(&m_rcBack, X0, Top, X0 + m_RowH, Top + m_RowH);
            Title = m_rcBack.right + Sc(8);
        }
        if (pApplet && pApplet->FlatSwitch() >= 0)
        {
            SetRect(&m_rcSwitch, Right - Sc(38), Top + Sc(5), Right, Top + Sc(5) + Sc(22));
            Right = m_rcSwitch.left - Sc(8);
        }
        m_cActions = pApplet ? pApplet->Actions(m_Actions, PT_MAX_ACTIONS) : 0;
        for (UINT i = m_cActions; i-- > 0; Right = m_rcActions[i].left - Sc(4))
            SetRect(&m_rcActions[i], Right - m_RowH, Top, Right, Top + m_RowH);
        SetRect(&m_rcTitle, Title, Top, Right, Top + m_RowH);
        SetRect(&m_rcAppletHeader, X0, Top + m_RowH + Sc(8), X0 + Content, m_rcHeading.bottom);
        m_CellW = Content / 2;
        m_CellH = Sc(44);
        for (INT Pass = 0; Pass < 2; Pass++)
        {
            SetRect(&m_rcView, 0, m_rcHeading.bottom, Sc(360), m_rcHeading.bottom + View);
            SetRect(&m_rcGrid, X0, m_rcView.top, X0 + Content, m_rcView.bottom);
            SetRectEmpty(&m_rcFooter);
            if (FooterH)
                SetRect(&m_rcFooter, 0, m_rcView.bottom, Sc(360), m_rcView.bottom + FooterH);
            if (pApplet)
                pApplet->Layout(hdc, m_rcAppletHeader, m_rcView, m_rcFooter);
            else
                ListItems();
            Height = pApplet ? pApplet->ContentHeight() : (m_cItems + 1) / 2 * m_CellH;
            if (Height < 0 || Height >= View)
                break;
            View = Height ? Height : Sc(96);
        }
        ReleaseDC(hdc);
        m_Size.cx = Sc(360);
        m_Size.cy = m_rcView.bottom + FooterH + LinkH + m_Dialog.Bottom;
        SetRectEmpty(&m_rcConfigure);
        if (LinkH)
            SetRect(&m_rcConfigure, X0, m_Size.cy - m_Dialog.Bottom - Sc(34), X0 + Content, m_Size.cy - m_Dialog.Bottom);
        if (IsWindowVisible() && (Old.cx != m_Size.cx || Old.cy != m_Size.cy))
        {
            Place();
            ShellPlasmaShadow(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders);
            ShellPlasmaBlurBehind(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders);
        }
    }

    VOID PaintFlatChrome(HDC hdc)
    {
        CPlasmaApplet *pApplet = Applet();
        RECT rcText = m_rcTitle, rcLine;
        WCHAR szText[96];
        HBRUSH hbr;

        if (pApplet)
        {
            pApplet->FlatStatus(szText, _countof(szText));
            if (szText[0])
            {
                DrawText2(hdc, szText, rcText, m_Flat.Text2, m_Fonts.Small, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                rcText.right -= TextWidth(hdc, m_Fonts.Small, szText) + Sc(8);
            }
            if (!IsRectEmpty(&m_rcBack))
                DrawToolButton(hdc, m_rcBack, PTH_BACK, L"arrow_left", FALSE, m_Flat.Text1);
            if (!IsRectEmpty(&m_rcSwitch))
            {
                DrawSwitch(hdc, m_rcSwitch.left, m_rcSwitch.top, pApplet->FlatSwitch() > 0, m_HotKind == PTH_SWITCH, TRUE,
                           NULL, NULL, m_hFont);
            }
            for (UINT i = 0; i < m_cActions; i++)
            {
                BOOL bHot = m_HotKind == PTH_ACTION && m_HotIndex == (INT)i;

                DrawToolIcon(hdc, m_rcActions[i], m_Actions[i].Icon, bHot, bHot && m_PressKind == PTH_ACTION,
                             m_Actions[i].bChecked, Sc(20));
            }
        }
        LoadStringW(hExplorerInstance, pApplet ? pApplet->FlatTitleId() : IDS_KO_STATUS, szText, _countof(szText));
        DrawText2(hdc, szText, rcText, m_Flat.Text1, m_hTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (!pApplet || IsRectEmpty(&m_rcConfigure))
            return;
        SetRect(&rcLine, m_rcConfigure.left, m_rcConfigure.top - max(1, Sc(1)), m_rcConfigure.right, m_rcConfigure.top);
        hbr = CreateSolidBrush(m_Flat.Line);
        FillRect(hdc, &rcLine, hbr);
        DeleteObject(hbr);
        rcText = m_rcConfigure;
        if (m_HotKind == PTH_CONFIGURE)
        {
            rcText.top += Sc(4);
            FlatFill(hdc, rcText, Sc(4), m_Flat.Hover);
            rcText.top -= Sc(4);
        }
        rcText.left += Sc(12);
        rcText.top += Sc(8);
        LoadStringW(hExplorerInstance, pApplet->FlatLinkId(), szText, _countof(szText));
        DrawText2(hdc, szText, rcText, Color(LntColorSetView, LntForegroundLink), m_hFontLink,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    LONG PageWidth()
    {
        return m_Size.cx - m_Dialog.Left - m_Dialog.Right;
    }

    LONG HeadingBottom()
    {
        SHELL_PLASMA_PAGE_FRAME Frame;

        if (!m_PageNew.hbmBlack)
            return m_rcHeading.bottom;
        ShellPlasmaPageFrame(m_PageElapsed, m_bPagePush, PageWidth(), m_HeadingFrom, m_rcHeading.bottom, &Frame);
        return Frame.Heading;
    }

    BOOL RenderPart(PTPART Part, SHELL_PLASMA_LAYER *Layer)
    {
        PTPART Saved = m_Part;
        BOOL bRendered;

        m_Part = Part;
        bRendered = ShellRenderPlasmaLayer(m_Size.cx, m_Size.cy, PaintContent, this, Layer);
        m_Part = Saved;
        return bRendered;
    }

    VOID EndPageTransition()
    {
        if (IsWindow())
            KillTimer(PT_TIMER_PAGE);
        ShellFreePlasmaLayer(&m_PageOld);
        ShellFreePlasmaLayer(&m_PageNew);
    }

    LONG VisualIndex(INT Page)
    {
        static const INT Kinds[] = { TRAYICON_APP, TRAYICON_VOLUME, TRAYICON_BLUETOOTH, TRAYICON_NETWORK, TRAYICON_POWER, -1 };
        HWND hwndNotify = m_hwndPanel ? ShellTrayNotifyWindow(m_hwndPanel) : NULL;
        HWND hwndPager = hwndNotify ? FindWindowExW(hwndNotify, NULL, L"SysPager", NULL) : NULL;
        LONG Row;

        C_ASSERT(_countof(Kinds) == _countof(g_PtItems));
        if (Page < 0 || Page >= (INT)_countof(Kinds) || Kinds[Page] < 0 || !hwndPager)
            return Page;
        Row = (LONG)::SendMessageW(hwndPager, TNWM_GETPANELROW, Kinds[Page], 0);
        return Row >= 0 ? Row : Page;
    }

    VOID EnterPage(INT Page, LONG VisualIndex)
    {
        BOOL bAnimate = !m_bFlat && Page >= 0 && IsWindowVisible() && m_Style && m_Engine && ShellPlasmaAnimations();
        SHELL_PLASMA_LAYER Old = {};
        LONG HeadingFrom = HeadingBottom();
        /* TODO: reverse the page direction for right-to-left layouts */
        BOOL bPush = m_VisualIndex < VisualIndex;

        if (bAnimate && Applet())
            RenderPart(PT_PART_PAGE, &Old);
        EndPageTransition();
        if (m_Page >= 0 && m_Applets[m_Page])
            m_Applets[m_Page]->Close();
        m_Page = Page;
        if (Page >= 0)
        {
            if (!m_Applets[Page])
            {
                m_Applets[Page] = g_PtItems[Page].Create();
                if (m_Applets[Page])
                    m_Applets[Page]->Attach(this);
            }
            if (!m_Applets[Page])
                m_Page = -1;
            else
                m_Applets[Page]->Open();
        }
        m_VisualIndex = m_Page >= 0 ? VisualIndex : -1;
        m_HotKind = m_PressKind = PTH_NONE;
        m_HotIndex = m_PressIndex = -1;
        Layout();
        if (bAnimate && m_Page >= 0 && RenderPart(PT_PART_PAGE, &m_PageNew))
        {
            m_PageOld = Old;
            ZeroMemory(&Old, sizeof(Old));
            m_bPagePush = bPush;
            m_HeadingFrom = HeadingFrom;
            m_PageElapsed = 0;
            m_PageT0 = GetTickCount64();
            SetTimer(PT_TIMER_PAGE, 10, NULL);
        }
        ShellFreePlasmaLayer(&Old);
        InvalidateRect(NULL, FALSE);
        UpdateWindow();
        if (Applet())
            Applet()->Focus();
        else
            ::SetFocus(m_hWnd);
    }

    VOID ListItems()
    {
        m_cItems = 0;
        for (INT i = 0; i < (INT)_countof(g_PtItems); i++)
        {
            if (!g_PtItems[i].Present || g_PtItems[i].Present())
                m_Items[m_cItems++] = i;
        }
        if (m_Current >= m_cItems)
            m_Current = max(0, m_cItems - 1);
    }

    RECT CellRect(INT i)
    {
        RECT rc;

        rc.left = m_rcGrid.left + (i % 2) * m_CellW;
        rc.top = m_rcGrid.top + (i / 2) * m_CellH;
        rc.right = rc.left + m_CellW;
        rc.bottom = rc.top + m_CellH;
        return rc;
    }

    VOID DrawToolButton(HDC hdc, const RECT &rc, PTHIT Kind, PCWSTR Glyph, BOOL bChecked, COLORREF Ink)
    {
        INT IconSm = Sc(22);
        RECT rcIcon = { (rc.left + rc.right - IconSm) / 2, (rc.top + rc.bottom - IconSm) / 2,
                        (rc.left + rc.right - IconSm) / 2 + IconSm, (rc.top + rc.bottom - IconSm) / 2 + IconSm };

        if (m_HotKind == Kind && m_ToolHover)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolHover, LntColorSetButton);
        if ((bChecked || (m_PressKind == Kind && m_HotKind == Kind)) && m_ToolPressed)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolPressed, LntColorSetButton);
        DrawIcon(hdc, Glyph, rcIcon, Ink);
    }

    VOID Paint(HDC hdc)
    {
        COLORREF Ink = Color(LntColorSetWindow, LntForegroundNormal);
        WCHAR szText[96];
        INT Icon = Sc(32), Inner = Sc(4);

        SetBkMode(hdc, TRANSPARENT);
        if (m_bFlat)
            PaintFlatChrome(hdc);
        else if (m_Part != PT_PART_PAGE)
        {
            RECT rcHeading = m_rcHeading;

            rcHeading.bottom = HeadingBottom();
            if (m_Engine->HasFrame(m_Style, L"widgets/plasmoidheading", L"header") == S_OK)
            {
                DrawFrame(hdc, rcHeading, L"widgets/plasmoidheading", L"header", LntColorSetHeader, 255,
                          LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_BOTTOM |
                              (m_Borders & (LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT)));
            }
            LoadStringW(hExplorerInstance, Applet() ? Applet()->TitleId() : IDS_KO_STATUS, szText, _countof(szText));
            DrawText2(hdc, szText, m_rcTitle, Ink, m_hTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (Applet())
                DrawToolButton(hdc, m_rcBack, PTH_BACK, L"arrow_left", FALSE, Ink);
            for (UINT i = 0; i < m_cActions; i++)
            {
                DrawToolIcon(hdc, m_rcActions[i], m_Actions[i].Icon, m_HotKind == PTH_ACTION && m_HotIndex == (INT)i,
                             m_PressKind == PTH_ACTION && m_PressIndex == (INT)i && m_HotKind == PTH_ACTION &&
                                 m_HotIndex == (INT)i,
                             m_Actions[i].bChecked, Sc(22));
            }
            if (!IsRectEmpty(&m_rcConfigure))
                DrawToolButton(hdc, m_rcConfigure, PTH_CONFIGURE, L"settings", FALSE, Ink);
            DrawToolButton(hdc, m_rcPin, PTH_PIN, L"pin", m_bPinned, Ink);
            if (Applet() && !IsRectEmpty(&m_rcFooter) && HasPrefix(L"widgets/plasmoidheading", L"footer"))
            {
                DrawFrame(hdc, m_rcFooter, L"widgets/plasmoidheading", L"footer", LntColorSetWindow, 255,
                          LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_BOTTOM |
                              (m_Borders & (LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT)));
            }
        }
        if (m_Part == PT_PART_CHROME)
            return;
        if (Applet())
        {
            Applet()->Paint(hdc);
            ShellPlasmaPrintChildren(m_hWnd, hdc, Color(LntColorSetView, LntForegroundNormal));
            return;
        }
        ListItems();
        for (INT i = 0; i < m_cItems; i++)
        {
            RECT rc = CellRect(i), rcText, rcIcon;
            const PTITEM &Item = g_PtItems[m_Items[i]];

            if (i == m_Current)
                DrawFrame(hdc, rc, L"widgets/viewitem", L"hover", LntColorSetWindow);
            SetRect(&rcIcon, rc.left + Inner, rc.top + (m_CellH - Icon) / 2, rc.left + Inner + Icon,
                    rc.top + (m_CellH - Icon) / 2 + Icon);
            DrawIcon(hdc, Item.Glyph, rcIcon, Ink);
            LoadStringW(hExplorerInstance, Item.Label, szText, _countof(szText));
            SetRect(&rcText, rc.left + Inner + Icon + Inner, rc.top + Inner, rc.right - Inner, rc.bottom - Inner);
            {
                RECT rcMeasure = rcText;
                HGDIOBJ hOld = SelectObject(hdc, m_hFont);
                INT Height = DrawTextW(hdc, szText, -1, &rcMeasure, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);

                SelectObject(hdc, hOld);
                Height = min(Height, 2 * m_FontH);
                rcText.top += (rcText.bottom - rcText.top - Height) / 2;
                rcText.bottom = rcText.top + Height;
            }
            DrawText2(hdc, szText, rcText, Ink, m_hFont, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
        }
    }

    static VOID PaintContent(PVOID Context, HDC hdc)
    {
        ((CPlasmaTrayWnd *)Context)->Paint(hdc);
    }

    VOID Redraw()
    {
        SHELL_PLASMA_PAGE_FRAME Frame;

        if (m_hbmFrame)
            DeleteObject(m_hbmFrame);
        m_hbmFrame = NULL;
        if (m_Style && m_Engine)
        {
            m_Part = m_PageNew.hbmBlack ? PT_PART_CHROME : PT_PART_ALL;
            m_hbmFrame = ShellComposePlasmaDialog(m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders, PaintContent, this);
            m_Part = PT_PART_ALL;
            if (m_hbmFrame && m_PageNew.hbmBlack)
            {
                ShellPlasmaPageFrame(m_PageElapsed, m_bPagePush, PageWidth(), m_HeadingFrom, m_rcHeading.bottom, &Frame);
                ShellBlendPlasmaLayer(m_hbmFrame, &m_PageOld, Frame.OldX, Frame.OldAlpha);
                ShellBlendPlasmaLayer(m_hbmFrame, &m_PageNew, Frame.NewX, Frame.NewAlpha);
            }
        }
        if (m_hbmFrame)
            ShellPlasmaSlideLayered(m_hWnd, m_hbmFrame, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
                                    m_SlideValue);
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;

        BeginPaint(&ps);
        EndPaint(&ps);
        Redraw();
        return 0;
    }

    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        HDC hdcMem;
        HGDIOBJ hOld;

        if (!m_hbmFrame)
            return 0;
        hdcMem = CreateCompatibleDC((HDC)wParam);
        if (!hdcMem)
            return 0;
        hOld = SelectObject(hdcMem, m_hbmFrame);
        BitBlt((HDC)wParam, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    VOID HitTest(POINT pt, PTHIT *Kind, INT *Index)
    {
        *Kind = PTH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcConfigure, pt))
            *Kind = PTH_CONFIGURE;
        else if (PtInRect(&m_rcPin, pt))
            *Kind = PTH_PIN;
        else if (PtInRect(&m_rcSwitch, pt))
            *Kind = PTH_SWITCH;
        else if (PtInRect(&m_rcBack, pt))
            *Kind = PTH_BACK;
        else if (Applet())
        {
            for (UINT i = 0; i < m_cActions; i++)
            {
                if (PtInRect(&m_rcActions[i], pt))
                {
                    *Kind = PTH_ACTION;
                    *Index = (INT)i;
                    return;
                }
            }
            *Kind = PTH_APPLET;
        }
        else
        {
            ListItems();
            for (INT i = 0; i < m_cItems; i++)
            {
                RECT rc = CellRect(i);

                if (PtInRect(&rc, pt))
                {
                    *Kind = PTH_ITEM;
                    *Index = i;
                    return;
                }
            }
        }
    }

    VOID Trigger(PTHIT Kind, INT Index)
    {
        switch (Kind)
        {
            case PTH_CONFIGURE:
            {
                PCWSTR Command = Applet() ? Applet()->ConfigureCommand() : L"ms-settings:taskbar";

                Hide();
                ShellExecuteW(NULL, NULL, Command, NULL, NULL, SW_SHOWNORMAL);
                break;
            }
            case PTH_PIN:
                m_bPinned = !m_bPinned;
                InvalidateRect(NULL, FALSE);
                break;
            case PTH_SWITCH:
                if (Applet())
                    Applet()->OnFlatSwitch();
                break;
            case PTH_BACK:
                if (!Applet() || !Applet()->Back())
                    EnterPage(-1, -1);
                break;
            case PTH_ACTION:
                if (Applet() && Index >= 0 && Index < (INT)m_cActions)
                {
                    Applet()->OnAction(m_Actions[Index].Command, m_rcActions[Index]);
                    Layout();
                    InvalidateRect(NULL, FALSE);
                }
                break;
            case PTH_ITEM:
                m_bFromGrid = TRUE;
                if (Index >= 0 && Index < m_cItems)
                    EnterPage(m_Items[Index], Index);
                break;
            default:
                break;
        }
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PTHIT Kind;
        INT Index;

        if (!m_bTracking)
        {
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, m_hWnd, 0 };

            m_bTracking = TrackMouseEvent(&Track);
        }
        if (Applet() && m_PressKind == PTH_APPLET && GetCapture() == m_hWnd)
        {
            Applet()->MouseMove(pt, TRUE);
            return 0;
        }
        HitTest(pt, &Kind, &Index);
        if (Kind == PTH_ITEM)
            m_Current = Index;
        if (Kind != m_HotKind || Index != m_HotIndex)
        {
            if (m_HotKind == PTH_APPLET && Applet())
                Applet()->MouseLeave();
            m_HotKind = Kind;
            m_HotIndex = Index;
            InvalidateRect(NULL, FALSE);
        }
        if (Kind == PTH_APPLET)
            Applet()->MouseMove(pt, FALSE);
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_bTracking = FALSE;
        if (m_HotKind == PTH_APPLET && Applet())
            Applet()->MouseLeave();
        m_HotKind = PTH_NONE;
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
        if (m_PressKind == PTH_ITEM)
            m_Current = m_PressIndex;
        if (m_PressKind != PTH_NONE)
            SetCapture();
        if (m_PressKind == PTH_APPLET)
            Applet()->LButtonDown(pt);
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PTHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        if (GetCapture() == m_hWnd)
            ReleaseCapture();
        HitTest(pt, &Kind, &Index);
        m_PressKind = PTH_NONE;
        m_PressIndex = -1;
        InvalidateRect(NULL, FALSE);
        if (Pressed == PTH_APPLET && Applet())
            Applet()->LButtonUp(pt);
        else if (Kind != PTH_NONE && Kind == Pressed && Index == PressedIndex)
            Trigger(Kind, Index);
        return 0;
    }

    LRESULT OnRButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PTHIT Kind;
        INT Index;

        HitTest(pt, &Kind, &Index);
        if (Kind == PTH_APPLET)
            Applet()->RButtonUp(pt);
        return 0;
    }

    LRESULT OnMouseWheel(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        ScreenToClient(&pt);
        if (Applet())
            Applet()->Wheel(pt, GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;
    }

    LRESULT OnCaptureChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if ((HWND)lParam != m_hWnd && m_PressKind != PTH_NONE)
        {
            m_PressKind = PTH_NONE;
            m_PressIndex = -1;
            if (Applet())
                Applet()->MouseLeave();
            InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (!Applet() || !Applet()->Command(wParam, lParam))
            bHandled = FALSE;
        return 0;
    }

    LRESULT OnCtlColorEdit(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        HBRUSH hbr = Applet() ? Applet()->CtlColor((HDC)wParam, (HWND)lParam) : NULL;

        if (!hbr)
            bHandled = FALSE;
        return (LRESULT)hbr;
    }

    LRESULT OnPowerBroadcast(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PostMessage(PT_WM_REFRESH);
        return TRUE;
    }

    LRESULT OnRefresh(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (Applet() && IsWindowVisible())
        {
            Applet()->Refresh();
            Layout();
            InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT OnKeyDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        INT Next = m_Current;

        if (Applet())
        {
            if (Applet()->KeyDown(wParam))
                return 0;
            if (wParam == VK_ESCAPE)
                Hide();
            else if (wParam == VK_BACK)
                Trigger(PTH_BACK, -1);
            else
                bHandled = FALSE;
            return 0;
        }
        switch (wParam)
        {
            case VK_ESCAPE:
                Hide();
                return 0;
            case VK_RETURN:
            case VK_SPACE:
                Trigger(PTH_ITEM, m_Current);
                return 0;
            case VK_LEFT:
                Next -= m_Current % 2 ? 1 : 0;
                break;
            case VK_RIGHT:
                Next += m_Current % 2 ? 0 : 1;
                break;
            case VK_UP:
                Next -= 2;
                break;
            case VK_DOWN:
                Next += 2;
                break;
            default:
                bHandled = FALSE;
                return 0;
        }
        if (Next >= 0 && Next < m_cItems)
        {
            m_Current = Next;
            InvalidateRect(NULL, FALSE);
        }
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

        if (wParam == PT_TIMER_PAGE)
        {
            m_PageElapsed = GetTickCount64() - m_PageT0;
            if (m_PageElapsed >= SHELL_PLASMA_PAGE_MS)
                EndPageTransition();
            Redraw();
            return 0;
        }
        if (wParam != PT_TIMER_ANIM)
        {
            if (Applet())
                Applet()->Timer(wParam);
            return 0;
        }
        m_SlideValue = ShellPlasmaSlideValue(Elapsed, FALSE);
        ShellPlasmaSlideLayered(m_hWnd, NULL, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen, m_SlideValue);
        if (Elapsed >= SHELL_PLASMA_SLIDE_MS)
            KillTimer(PT_TIMER_ANIM);
        return 0;
    }

    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        KillTimer(PT_TIMER_ANIM);
        EndPageTransition();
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
        if (m_bFlat)
        {
            INT Gap = Sc(12);

            /* Beside the clock, apart from the bar and from the edge of the display */
            x = m_uEdge == ABE_LEFT ? rcPanel.right + Gap :
                (m_uEdge == ABE_RIGHT ? rcPanel.left : Monitor.rcMonitor.right) - Gap - m_Size.cx;
            y = m_uEdge == ABE_TOP ? rcPanel.bottom + Gap :
                (m_uEdge == ABE_BOTTOM ? rcPanel.top : Monitor.rcMonitor.bottom) - Gap - m_Size.cy;
        }
        x = max(Monitor.rcMonitor.left, min(x, Monitor.rcMonitor.right - m_Size.cx));
        y = max(Monitor.rcMonitor.top, min(y, Monitor.rcMonitor.bottom - m_Size.cy));
        m_ptFinal.x = x;
        m_ptFinal.y = y;
        SetRect(&rcFinal, x, y, x + m_Size.cx, y + m_Size.cy);
        m_Borders = ShellPlasmaDialogBorders(NULL, &rcFinal);
    }

    HRESULT Popup(HLNTSTYLE Style, const RECT *prcAnchor, INT Page)
    {
        BOOL bFlat;

        if (IsWindowVisible())
        {
            ShellClosePlasmaStyle(&Style);
            if (Page >= 0 && Page != m_Page)
                EnterPage(Page, VisualIndex(Page));
            else
                Hide();
            return S_FALSE;
        }
        if (ShellClosedByPress(m_LastDismiss, 300))
        {
            ShellClosePlasmaStyle(&Style);
            return S_FALSE;
        }
        TakeStyle(Style);
        m_hwndPanel = FindWindowW(L"Shell_TrayWnd", NULL);
        m_rcAnchor = *prcAnchor;
        if (m_Page >= 0 && m_Applets[m_Page])
            m_Applets[m_Page]->Close();
        bFlat = m_bFlat;
        TakeFlatPalette();
        if (m_bFlat != bFlat)
        {
            /* The flat panels have applets of their own */
            for (UINT i = 0; i < _countof(m_Applets); i++)
            {
                delete m_Applets[i];
                m_Applets[i] = NULL;
            }
        }
        m_bFromGrid = FALSE;
        SetRectEmpty(&m_rcSwitch);
        CreateFonts();
        m_Page = -1;
        m_VisualIndex = -1;
        Layout();
        if (Page >= 0)
            EnterPage(Page, VisualIndex(Page));
        m_uEdge = ShellPlasmaPanelEdge(m_hwndPanel);
        Place();
        m_Current = 0;
        m_HotKind = m_PressKind = PTH_NONE;
        m_HotIndex = m_PressIndex = -1;
        m_SlideLen = 8 * m_FontH;
        m_AnimT0 = GetTickCount64();
        ShellClearBackdrop(m_hWnd);
        SetWindowPos(HWND_TOPMOST, m_ptFinal.x, m_ptFinal.y, m_Size.cx, m_Size.cy, SWP_NOACTIVATE);
        ShellPlasmaShadow(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders);
        m_SlideValue = ShellPlasmaAnimations() ? 0.0 : 1.0;
        Redraw();
        ShellPlasmaBlurBehind(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders);
        ShowWindow(SW_SHOWNOACTIVATE);
        ::SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hWnd);
        ShellPlasmaSlideLayered(m_hWnd, NULL, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen, m_SlideValue);
        if (m_SlideValue < 1.0)
            SetTimer(PT_TIMER_ANIM, 10, NULL);
        PlasmaToast_DialogChanged();
        return S_OK;
    }

    VOID Hide()
    {
        if (!IsWindow() || !IsWindowVisible())
            return;
        KillTimer(PT_TIMER_ANIM);
        EndPageTransition();
        if (m_hbmFrame)
        {
            ShellPlasmaSlideOutLayered(m_hbmFrame, m_Style, m_Dpi, m_Borders, m_hwndPanel, m_uEdge, m_ptFinal, m_Size,
                                       m_SlideLen);
            m_hbmFrame = NULL;
        }
        ShowWindow(SW_HIDE);
        PlasmaToast_DialogChanged();
    }

    BEGIN_MSG_MAP(CPlasmaTrayWnd)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_RBUTTONUP, OnRButtonUp)
        MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
        MESSAGE_HANDLER(PT_WM_REFRESH, OnRefresh)
        MESSAGE_HANDLER(TRAY_WM_DEVICESCHANGED, OnRefresh)
        MESSAGE_HANDLER(TRAY_WM_NETREFRESH, OnRefresh)
        MESSAGE_HANDLER(WM_COMMAND, OnCommand)
        MESSAGE_HANDLER(WM_CTLCOLOREDIT, OnCtlColorEdit)
        MESSAGE_HANDLER(WM_POWERBROADCAST, OnPowerBroadcast)
        MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    END_MSG_MAP()
};

static CPlasmaTrayWnd *g_pPlasmaTray;

static BOOL
PtShow(const RECT *prcAnchor, INT Page)
{
    HLNTSTYLE Style = ShellOpenPlasmaDialogStyle(LNT_STYLE_TRANSLUCENT);

    if (!Style)
        return FALSE;
    if (!g_pPlasmaTray)
    {
        g_pPlasmaTray = new CPlasmaTrayWnd();
        if (!g_pPlasmaTray)
        {
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
        if (!g_pPlasmaTray->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete g_pPlasmaTray;
            g_pPlasmaTray = NULL;
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
    }
    g_pPlasmaTray->Popup(Style, prcAnchor, Page);
    return TRUE;
}

BOOL PlasmaTray_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor)
{
    UNREFERENCED_PARAMETER(hwndOwner);
    return PtShow(prcAnchor, -1);
}

BOOL PlasmaTray_ShowApplet(IN HWND hwndOwner, IN const RECT *prcAnchor, IN PLASMA_TRAY_APPLET Applet)
{
    UNREFERENCED_PARAMETER(hwndOwner);
    return PtShow(prcAnchor, Applet);
}

VOID PlasmaTray_Refresh(VOID)
{
    if (!g_pPlasmaTray || !g_pPlasmaTray->IsWindow())
        return;
    if (GetWindowThreadProcessId(g_pPlasmaTray->m_hWnd, NULL) == GetCurrentThreadId())
        g_pPlasmaTray->SendMessage(PT_WM_REFRESH);
    else
        g_pPlasmaTray->PostMessage(PT_WM_REFRESH);
}

BOOL PlasmaTray_IsOpen(VOID)
{
    return g_pPlasmaTray && g_pPlasmaTray->IsWindow() && g_pPlasmaTray->IsWindowVisible();
}

VOID PlasmaTray_Destroy(VOID)
{
    if (g_pPlasmaTray)
    {
        if (g_pPlasmaTray->IsWindow())
            g_pPlasmaTray->DestroyWindow();
        delete g_pPlasmaTray;
        g_pPlasmaTray = NULL;
    }
}
