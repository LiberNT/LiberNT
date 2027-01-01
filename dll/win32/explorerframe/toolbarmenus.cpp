/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The menu band, the context menu and the menus under the buttons of the internet toolbar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* Commands of the browser */
#define BROWSER_HISTORY 0x1D
#define BROWSER_GETMENU 0x35

#define TRAVEL_FIRST 1
#define TRAVEL_LAST 9

HRESULT CInternetToolbar::CreateMenuBand(IUnknown **Band)
{
    CComPtr<IShellMenu> Menu;
    CComObject<CToolbarMenuCallback> *Callback;
    VARIANT Answer;
    HRESULT hr;

    VariantInit(&Answer);
    hr = IUnknown_Exec(m_Site, CGID_Explorer, BROWSER_GETMENU, 0, NULL, &Answer);
    if (FAILED(hr))
        return hr;
    if (V_VT(&Answer) != VT_BYREF || !V_BYREF(&Answer))
    {
        VariantClear(&Answer);
        return E_FAIL;
    }

    if (!m_MenuCallback)
    {
        hr = CComObject<CToolbarMenuCallback>::CreateInstance(&Callback);
        if (FAILED(hr))
            return hr;
        m_MenuCallback = Callback;
    }
    hr = CMenuBand_CreateInstance(IID_PPV_ARG(IShellMenu, &Menu));
    if (SUCCEEDED(hr))
        hr = Menu->Initialize(m_MenuCallback, -1, ANCESTORDEFAULT, SMINIT_TOPLEVEL | SMINIT_HORIZONTAL);
    if (SUCCEEDED(hr))
        hr = Menu->SetMenu((HMENU)V_BYREF(&Answer), GetParent(), SMSET_DONTOWN);
    if (SUCCEEDED(hr))
        *Band = Menu.Detach();
    return hr;
}

void CInternetToolbar::ShowTravelMenu(const RECT &Button, BOOL Forward)
{
    CComPtr<IBrowserService> Browser;
    CComPtr<ITravelLog> Log;
    OLECMD History = { BROWSER_HISTORY };
    TPMPARAMS Exclude = { sizeof(Exclude), Button };
    WCHAR Text[200];
    VARIANT Show;
    HMENU Menu;
    int Choice;

    if (FAILED(IUnknown_QueryService(m_Site, SID_SShellBrowser, IID_PPV_ARG(IBrowserService, &Browser))) ||
        FAILED(Browser->GetTravelLog(&Log)))
        return;
    Menu = CreatePopupMenu();
    if (!Menu)
        return;

    Log->InsertMenuEntries(Browser, Menu, 0, TRAVEL_FIRST, TRAVEL_LAST, Forward ? TLMENUF_FORE : TLMENUF_BACK);
    IUnknown_QueryStatus(Browser, CGID_Explorer, 1, &History, NULL);
    if ((History.cmdf & (OLECMDF_ENABLED | OLECMDF_LATCHED)) == OLECMDF_ENABLED && Log->CountEntries(Browser) > 1 &&
        LoadStringW(_AtlBaseModule.GetResourceInstance(), IDS_HISTORYTEXT, Text, _countof(Text)))
    {
        AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(Menu, MF_STRING, IDM_EXPLORERBAR_HISTORY, Text);
    }

    Choice = TrackPopupMenuEx(Menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, Button.left, Button.bottom, m_hWnd,
                              &Exclude);
    DestroyMenu(Menu);
    if (Choice == IDM_EXPLORERBAR_HISTORY)
    {
        V_VT(&Show) = VT_I4;
        V_I4(&Show) = 1;
        IUnknown_Exec(m_Site, CGID_Explorer, BROWSER_HISTORY, OLECMDEXECOPT_DONTPROMPTUSER, &Show, NULL);
    }
    else if (Choice)
    {
        Log->Travel(Browser, Forward ? Choice : -Choice);
    }
}

void CInternetToolbar::ShowViewsMenu(RECT *Button)
{
    CComPtr<IOleCommandTarget> Target = m_CommandTarget;
    CComVariant Answer;
    VARIANT Exclude;

    if (!Target)
        return;
    V_VT(&Exclude) = VT_INT_PTR;
    V_INTREF(&Exclude) = reinterpret_cast<INT *>(Button);
    Target->Exec(&m_CommandGroup, gViewsCommandID, OLECMDEXECOPT_PROMPTUSER, &Exclude, &Answer);
}

LRESULT CInternetToolbar::OnDropDown(UINT Id, NMHDR *Header, BOOL &Handled)
{
    NMTOOLBARW *Toolbar = reinterpret_cast<NMTOOLBARW *>(Header);
    HWND Tools = GetBandWindow(ITBBID_TOOLSBAND);
    RECT Button = {};

    if (!Tools || Header->hwndFrom != Tools)
    {
        Handled = FALSE;
        return 0;
    }

    ::SendMessageW(Tools, TB_GETRECT, Toolbar->iItem, (LPARAM)&Button);
    ::MapWindowPoints(Tools, NULL, reinterpret_cast<POINT *>(&Button), 2);
    if (Toolbar->iItem == IDM_GOTO_BACK || Toolbar->iItem == IDM_GOTO_FORWARD)
        ShowTravelMenu(Button, Toolbar->iItem == IDM_GOTO_FORWARD);
    else if (Toolbar->iItem == gViewsCommandID)
        ShowViewsMenu(&Button);
    return TBDDRET_DEFAULT;
}

void CInternetToolbar::RunContextMenuCommand(UINT Command)
{
    switch (Command)
    {
        case IDM_TOOLBARS_STANDARDBUTTONS:
            ToggleBand(ITBBID_TOOLSBAND);
            break;
        case IDM_TOOLBARS_ADDRESSBAR:
            ToggleBand(ITBBID_ADDRESSBAND);
            break;
        case IDM_TOOLBARS_LOCKTOOLBARS:
            SetLocked(!m_Locked);
            break;
        case IDM_TOOLBARS_CUSTOMIZE:
            ::SendMessageW(GetBandWindow(ITBBID_TOOLSBAND), TB_CUSTOMIZE, 0, 0);
            break;
        case IDM_TOOLBARS_GOBUTTON:
            ::SendMessageW(GetBandWindow(ITBBID_ADDRESSBAND), WM_COMMAND, IDM_TOOLBARS_GOBUTTON, 0);
            break;
        default:
            break;
    }
}

LRESULT CInternetToolbar::OnContextMenu(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    POINT Position = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    RBHITTESTINFO Hit = {};
    REBARBANDINFOW Info = { sizeof(Info) };
    HMENU Bar, Menu;
    RECT Window;
    UINT Command;

    /* The keyboard gives no position: the menu belongs to the window with the focus */
    if (Position.x == -1 && Position.y == -1 && ::GetWindowRect((HWND)wParam, &Window))
        Position = { Window.left, Window.top };

    /* TODO: a band has no menu of its own */
    Hit.pt = Position;
    ::ScreenToClient(m_Rebar, &Hit.pt);
    if ((int)::SendMessageW(m_Rebar, RB_HITTEST, 0, (LPARAM)&Hit) < 0)
        return 0;
    Info.fMask = RBBIM_ID;
    if (!::SendMessageW(m_Rebar, RB_GETBANDINFOW, Hit.iBand, (LPARAM)&Info))
        return 0;

    Bar = LoadMenuW(_AtlBaseModule.GetResourceInstance(), MAKEINTRESOURCEW(IDM_CABINET_CONTEXTMENU));
    if (!Bar)
        return 0;
    Menu = GetSubMenu(Bar, 0);
    /* TODO: the buttons cannot show their names, and there is no band for the links */
    DeleteMenu(Menu, IDM_TOOLBARS_TEXTLABELS, MF_BYCOMMAND);
    SHEnableMenuItem(Menu, IDM_TOOLBARS_LINKSBAR, FALSE);
    if (Info.wID != ITBBID_TOOLSBAND)
        DeleteMenu(Menu, IDM_TOOLBARS_CUSTOMIZE, MF_BYCOMMAND);
    if (Info.wID != ITBBID_ADDRESSBAND || !m_Bands[ITBBID_ADDRESSBAND])
        DeleteMenu(Menu, IDM_TOOLBARS_GOBUTTON, MF_BYCOMMAND);
    else
        SHCheckMenuItem(Menu, IDM_TOOLBARS_GOBUTTON, CAddressBand::IsGoButtonVisible(m_Bands[ITBBID_ADDRESSBAND]->GetBand()));
    SHCheckMenuItem(Menu, IDM_TOOLBARS_STANDARDBUTTONS, IsBandVisible(ITBBID_TOOLSBAND));
    SHCheckMenuItem(Menu, IDM_TOOLBARS_ADDRESSBAR, IsBandVisible(ITBBID_ADDRESSBAND));
    SHCheckMenuItem(Menu, IDM_TOOLBARS_LOCKTOOLBARS, m_Locked);

    Command = TrackPopupMenuEx(Menu, TPM_RETURNCMD | TPM_RIGHTBUTTON |
                               (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN),
                               Position.x, Position.y, m_hWnd, NULL);
    DestroyMenu(Bar);
    RunContextMenuCommand(Command);
    return 0;
}
