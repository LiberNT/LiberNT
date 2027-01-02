/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bluetooth page of the Plasma system tray pop-up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <bthdef.h>
#include "plasmapopup.h"
#include "../../../drivers/bluetooth/include/radiolink.h"

enum PBHIT
{
    PBH_NONE,
    PBH_SWITCH,
    PBH_BUTTON,
    PBH_ITEM,
    PBH_ACTION,
    PBH_SCROLLBAR
};

enum
{
    PBC_PAIR = 1,
    PB_MAX_DEVICES = 16
};

static PCWSTR
PbIcon(ULONG ulClass)
{
    switch (GET_COD_MAJOR(ulClass))
    {
        case COD_MAJOR_COMPUTER:
            return L"laptop";
        case COD_MAJOR_PHONE:
            return L"phone";
        case COD_MAJOR_AUDIO:
            return GET_COD_MINOR(ulClass) == COD_AUDIO_MINOR_HEADSET ? L"headset" : L"headphones";
        case COD_MAJOR_PERIPHERAL:
            return (GET_COD_MINOR(ulClass) & COD_PERIPHERAL_MINOR_KEYBOARD_MASK) ? L"keyboard" : L"bluetooth";
        case COD_MAJOR_IMAGING:
            return L"print";
        default:
            return L"bluetooth";
    }
}

static UINT
PbType(ULONG ulClass)
{
    ULONG Minor = GET_COD_MINOR(ulClass);

    switch (GET_COD_MAJOR(ulClass))
    {
        case COD_MAJOR_AUDIO:
            if (Minor == COD_AUDIO_MINOR_HEADSET)
                return IDS_PB_HEADSET;
            if (Minor == COD_AUDIO_MINOR_HEADPHONES)
                return IDS_PB_HEADPHONES;
            return IDS_PB_AUDIO;
        case COD_MAJOR_PERIPHERAL:
            if (Minor & COD_PERIPHERAL_MINOR_KEYBOARD_MASK)
                return IDS_PB_KEYBOARD;
            if (Minor & COD_PERIPHERAL_MINOR_POINTER_MASK)
                return IDS_PB_MOUSE;
            if ((Minor & ~(COD_PERIPHERAL_MINOR_KEYBOARD_MASK | COD_PERIPHERAL_MINOR_POINTER_MASK)) ==
                    COD_PERIPHERAL_MINOR_JOYSTICK ||
                (Minor & ~(COD_PERIPHERAL_MINOR_KEYBOARD_MASK | COD_PERIPHERAL_MINOR_POINTER_MASK)) ==
                    COD_PERIPHERAL_MINOR_GAMEPAD)
            {
                return IDS_PB_JOYPAD;
            }
            return IDS_PB_OTHER;
        case COD_MAJOR_PHONE:
            return IDS_PB_PHONE;
        case COD_MAJOR_IMAGING:
            if (Minor & COD_IMAGING_MINOR_CAMERA_MASK)
                return IDS_PB_CAMERA;
            if (Minor & COD_IMAGING_MINOR_PRINTER_MASK)
                return IDS_PB_PRINTER;
            return IDS_PB_OTHER;
        default:
            return IDS_PB_OTHER;
    }
}

struct PBROW
{
    TRAY_BT_DEVICE Device;
    INT Y;
    BOOL bSection;
};

class CPlasmaBluetooth : public CPlasmaApplet
{
public:
    PBROW m_Rows[PB_MAX_DEVICES];
    BTH_RADIO_WATCH m_Watch;
    UINT m_cRows;
    UINT m_cRadios;
    BOOL m_bOn;
    BOOL m_bToggling;
    RECT m_rcHeader;
    RECT m_rcView;
    RECT m_rcSwitch;
    RECT m_rcButton;
    INT m_ItemH;
    INT m_SectionH;
    INT m_ContentH;
    INT m_Scroll;
    PBHIT m_HotKind;
    INT m_HotIndex;
    PBHIT m_PressKind;
    INT m_PressIndex;

    CPlasmaBluetooth() :
        m_cRows(0), m_cRadios(0), m_bOn(FALSE), m_bToggling(FALSE), m_ItemH(0), m_SectionH(0), m_ContentH(0), m_Scroll(0),
        m_HotKind(PBH_NONE), m_HotIndex(-1), m_PressKind(PBH_NONE), m_PressIndex(-1)
    {
        ZeroMemory(m_Rows, sizeof(m_Rows));
        ZeroMemory(&m_Watch, sizeof(m_Watch));
        SetRectEmpty(&m_rcHeader);
        SetRectEmpty(&m_rcView);
        SetRectEmpty(&m_rcSwitch);
        SetRectEmpty(&m_rcButton);
    }

    ~CPlasmaBluetooth()
    {
        BthWatchStop(&m_Watch);
    }

    UINT TitleId() override
    {
        return IDS_KO_BLUETOOTH;
    }

    PCWSTR ConfigureCommand() override
    {
        return L"ms-settings:bluetooth";
    }

    UINT ConfigureTooltip() override
    {
        return IDS_PB_CONFIGURE;
    }

    UINT Actions(PLASMA_APPLET_ACTION *Actions, UINT Max) override
    {
        if (!Max || !m_cRadios || !m_bOn)
            return 0;
        Actions[0].Command = PBC_PAIR;
        Actions[0].Icon = L"add";
        Actions[0].Tooltip = IDS_PB_PAIR;
        Actions[0].bChecked = FALSE;
        /* TODO: the More actions menu with the connected-devices badge of the panel icon */
        return 1;
    }

    VOID Pair()
    {
        m_Host->AppletHidePopup();
        ShellExecuteW(NULL, NULL, L"ms-settings:bluetooth", NULL, NULL, SW_SHOWNORMAL);
    }

    VOID OnAction(INT Command, const RECT &rcButton) override
    {
        if (Command == PBC_PAIR)
            Pair();
    }

    VOID Load()
    {
        TRAY_BT_DEVICE Devices[PB_MAX_DEVICES];
        UINT cDevices;

        m_cRadios = TrayBluetooth_RadioCount(&m_bOn);
        if (m_cRadios && m_bOn)
            BthWatchStart(&m_Watch, m_Host->AppletWindow(), TRAY_WM_DEVICESCHANGED);
        cDevices = m_cRadios && m_bOn ? TrayBluetooth_GetDevices(Devices, _countof(Devices)) : 0;
        m_cRows = 0;
        for (INT Pass = 0; Pass < 2; Pass++)
        {
            UINT First = m_cRows;

            for (UINT i = 0; i < cDevices; i++)
            {
                if (!Devices[i].bConnected != (Pass == 1))
                    continue;
                ZeroMemory(&m_Rows[m_cRows], sizeof(m_Rows[m_cRows]));
                m_Rows[m_cRows].Device = Devices[i];
                m_Rows[m_cRows].bSection = m_cRows == First;
                for (UINT j = m_cRows; j > First && lstrcmpiW(m_Rows[j - 1].Device.szName, m_Rows[j].Device.szName) > 0; j--)
                {
                    PBROW Swap = m_Rows[j - 1];

                    m_Rows[j - 1] = m_Rows[j];
                    m_Rows[j] = Swap;
                }
                m_cRows++;
            }
            for (UINT j = First; j < m_cRows; j++)
                m_Rows[j].bSection = j == First;
        }
    }

    VOID Open() override
    {
        m_Scroll = 0;
        m_HotKind = m_PressKind = PBH_NONE;
        m_HotIndex = m_PressIndex = -1;
        Load();
    }

    VOID Close() override
    {
        BthWatchStop(&m_Watch);
    }

    VOID Refresh() override
    {
        m_bToggling = FALSE;
        Load();
    }

    INT HeaderHeight(HDC hdc) override
    {
        return m_cRadios ? Sc(22) + Sc(4) : 0;
    }

    VOID Layout(HDC hdc, const RECT &rcHeader, const RECT &rcView, const RECT &rcFooter) override
    {
        WCHAR szText[64];
        SIZE Size;
        INT Y = 0;

        m_rcHeader = rcHeader;
        m_rcView = rcView;
        LoadStringW(hExplorerInstance, IDS_PB_ENABLE, szText, _countof(szText));
        Size = m_P->SwitchSize(hdc, m_F->Normal, L"bluetooth", szText);
        SetRectEmpty(&m_rcSwitch);
        if (m_cRadios)
            SetRect(&m_rcSwitch, rcHeader.left + Sc(4), rcHeader.top, rcHeader.left + Sc(4) + Size.cx, rcHeader.top + Size.cy);
        m_ItemH = Sc(4) + max(max(Sc(32), Sc(30)), m_F->NormalH + m_F->SmallH) + Sc(4);
        m_SectionH = Sc(12) + m_F->NormalH;
        for (UINT i = 0; i < m_cRows; i++)
        {
            if (i)
                Y += Sc(4);
            if (m_Rows[i].bSection)
                Y += m_SectionH;
            m_Rows[i].Y = Y;
            Y += m_ItemH;
        }
        m_ContentH = m_cRows ? Y + Sc(8) : 0;
        SetScroll(m_Scroll);
    }

    VOID SetScroll(INT Scroll)
    {
        Scroll = max(0, min(Scroll, max(0, m_ContentH - (INT)(m_rcView.bottom - m_rcView.top))));
        if (Scroll != m_Scroll)
        {
            m_Scroll = Scroll;
            m_Host->AppletChanged(FALSE);
        }
    }

    RECT ItemRect(UINT i)
    {
        RECT rc = { m_rcView.left + Sc(8), m_rcView.top + m_Rows[i].Y - m_Scroll, m_rcView.right - Sc(8),
                    m_rcView.top + m_Rows[i].Y - m_Scroll + m_ItemH };

        return rc;
    }

    PCWSTR ActionText(UINT i, PWSTR Text, INT Length, PCWSTR *Icon)
    {
        if (!m_Rows[i].Device.bAuthenticated || TrayBluetooth_Changing())
            return NULL;
        LoadStringW(hExplorerInstance, m_Rows[i].Device.bConnected ? IDS_PW_DISCONNECT : IDS_PW_CONNECT, Text, Length);
        *Icon = m_Rows[i].Device.bConnected ? L"plug_disconnected" : L"plug_connected";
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
        Size = m_P->TextButtonSize(hdc, m_F->Normal, Icon, szText, FALSE);
        SetRect(&rcAction, rc.right - Sc(4) - Size.cx, rc.top + (m_ItemH - Size.cy) / 2, rc.right - Sc(4),
                rc.top + (m_ItemH - Size.cy) / 2 + Size.cy);
        return rcAction;
    }

    VOID Paint(HDC hdc) override
    {
        WCHAR szText[96], szType[64];
        HRGN hClip;

        if (m_cRadios)
        {
            LoadStringW(hExplorerInstance, IDS_PB_ENABLE, szText, _countof(szText));
            m_P->DrawSwitch(hdc, m_rcSwitch.left, m_rcSwitch.top, m_bOn, m_HotKind == PBH_SWITCH, !m_bToggling,
                            L"bluetooth", szText, m_F->Normal);
        }
        hClip = CreateRectRgnIndirect(&m_rcView);
        ExtSelectClipRgn(hdc, hClip, RGN_AND);
        SetRectEmpty(&m_rcButton);
        if (!m_cRows)
        {
            UINT Text = !m_cRadios ? IDS_PB_NOADAPTERS : !m_bOn ? IDS_PB_DISABLED : IDS_PB_NODEVICES;
            WCHAR szButton[64];
            PCWSTR Button = NULL, ButtonIcon = NULL;

            LoadStringW(hExplorerInstance, Text, szText, _countof(szText));
            if (m_cRadios)
            {
                LoadStringW(hExplorerInstance, m_bOn ? IDS_PB_PAIR : IDS_PB_ENABLEBUTTON, szButton, _countof(szButton));
                Button = szButton;
                ButtonIcon = m_bOn ? L"add" : L"bluetooth";
            }
            m_P->DrawPlaceholder(hdc, m_rcView, m_rcView.right - m_rcView.left - 4 * Sc(18),
                                 m_cRadios && m_bOn ? L"bluetooth_connected" : L"bluetooth", szText, NULL, Button,
                                 ButtonIcon, m_PressKind == PBH_BUTTON && m_HotKind == PBH_BUTTON, m_F->Heading1Demi,
                                 m_F->Heading1H, m_F->Normal, m_F->NormalH, &m_rcButton);
        }
        for (UINT i = 0; i < m_cRows; i++)
        {
            RECT rc = ItemRect(i), rcAction;
            PCWSTR Icon = NULL;

            if (rc.bottom < m_rcView.top || rc.top - m_SectionH > m_rcView.bottom)
                continue;
            if (m_Rows[i].bSection)
            {
                LoadStringW(hExplorerInstance, m_Rows[i].Device.bConnected ? IDS_PB_CONNECTED : IDS_PB_AVAILABLE, szText,
                            _countof(szText));
                m_P->DrawSectionHeader(hdc, rc.left, rc.top - m_F->NormalH, rc.right, szText, m_F->Bold, m_F->NormalH);
            }
            if ((m_HotKind == PBH_ITEM || m_HotKind == PBH_ACTION) && m_HotIndex == (INT)i)
                m_P->DrawFrame(hdc, rc, L"widgets/viewitem", L"hover", LntColorSetWindow);
            LoadStringW(hExplorerInstance,
                        !m_Rows[i].Device.bConnected && TrayBluetooth_Changing() == m_Rows[i].Device.ullAddress ?
                        IDS_PW_CONNECTING : PbType(m_Rows[i].Device.ulClass), szType, _countof(szType));
            rcAction = ActionRect(hdc, i);
            /* TODO: the expanded details of a device */
            m_P->DrawListItem(hdc, rc, PbIcon(m_Rows[i].Device.ulClass), NULL, m_Rows[i].Device.szName, szType, m_F->Normal,
                              m_F->Small, m_F->NormalH, m_F->SmallH,
                              IsRectEmpty(&rcAction) ? rc.right - Sc(4) : rcAction.left - Sc(5));
            if (ActionText(i, szText, _countof(szText), &Icon))
            {
                m_P->DrawTextButton(hdc, rcAction, m_F->Normal, Icon, szText, FALSE,
                                    m_HotKind == PBH_ACTION && m_HotIndex == (INT)i,
                                    m_PressKind == PBH_ACTION && m_PressIndex == (INT)i && m_HotKind == PBH_ACTION &&
                                        m_HotIndex == (INT)i);
            }
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);
    }

    VOID HitTest(POINT pt, PBHIT *Kind, INT *Index)
    {
        *Kind = PBH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcSwitch, pt))
            *Kind = PBH_SWITCH;
        else if (PtInRect(&m_rcButton, pt))
            *Kind = PBH_BUTTON;
        else if (PtInRect(&m_rcView, pt))
        {
            HDC hdc = GetDC(m_Host->AppletWindow());

            for (UINT i = 0; i < m_cRows; i++)
            {
                RECT rc = ItemRect(i), rcAction = ActionRect(hdc, i);

                if (PtInRect(&rc, pt))
                {
                    *Kind = PtInRect(&rcAction, pt) ? PBH_ACTION : PBH_ITEM;
                    *Index = (INT)i;
                    break;
                }
            }
            ReleaseDC(m_Host->AppletWindow(), hdc);
        }
    }

    VOID MouseMove(POINT pt, BOOL bPressed) override
    {
        PBHIT Kind;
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
        m_HotKind = PBH_NONE;
        m_HotIndex = -1;
        m_Host->AppletChanged(FALSE);
    }

    VOID LButtonDown(POINT pt) override
    {
        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_Host->AppletChanged(FALSE);
    }

    VOID SetRadio(BOOL bOn)
    {
        if (m_bToggling || !TrayBluetooth_SetRadio(m_Host->AppletWindow(), bOn))
            return;
        m_bToggling = TRUE;
        m_bOn = bOn;
        if (!bOn)
            m_cRows = 0;
        m_Host->AppletChanged(TRUE);
    }

    VOID LButtonUp(POINT pt) override
    {
        PBHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        HitTest(pt, &Kind, &Index);
        m_PressKind = PBH_NONE;
        m_PressIndex = -1;
        m_Host->AppletChanged(FALSE);
        if (Kind != Pressed || Index != PressedIndex)
            return;
        if (Kind == PBH_SWITCH)
            SetRadio(!m_bOn);
        else if (Kind == PBH_ACTION)
        {
            TrayBluetooth_SetConnection(m_Host->AppletWindow(), m_Rows[Index].Device.ullAddress,
                                        !m_Rows[Index].Device.bConnected);
        }
        else if (Kind == PBH_BUTTON)
        {
            if (m_bOn)
                Pair();
            else
                SetRadio(TRUE);
        }
    }

    VOID Wheel(POINT pt, INT Delta) override
    {
        UINT Lines = 3;

        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
        SetScroll(m_Scroll - Delta * Sc(20) * (INT)Lines / WHEEL_DELTA);
    }
};

CPlasmaApplet *PlasmaBluetooth_Create(VOID)
{
    return new CPlasmaBluetooth();
}
