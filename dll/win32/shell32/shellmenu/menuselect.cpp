/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The marked entry of a menu band, and the menus that open from it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellmenu.h"
#include "CMenuBand.h"
#include "CMenuToolbars.h"
#include "CMenuFocusManager.h"

/* The commands that the entries of a context menu can have */
#define FIRST_COMMAND 100
#define LAST_COMMAND 0xFFFF

/* The bar at one end of the menu. A single bar is at both */
CMenuToolbarBase *CMenuBand::GetBar(BOOL Top)
{
    if (!m_Entries)
        return m_Items;
    return !m_Items || m_Entries->IsOnTop() == Top ? static_cast<CMenuToolbarBase *>(m_Entries) : m_Items;
}

CMenuToolbarBase *CMenuBand::GetWindowBar(HWND Window)
{
    if (m_Entries && m_Entries->IsWindowOwner(Window) == S_OK)
        return m_Entries;
    return m_Items && m_Items->IsWindowOwner(Window) == S_OK ? m_Items : NULL;
}

STDMETHODIMP CMenuBand::IsWindowOwner(HWND Window)
{
    return GetWindowBar(Window) ? S_OK : S_FALSE;
}

STDMETHODIMP CMenuBand::OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    CMenuToolbarBase *Bar = GetWindowBar(Window);
    BOOL Flat = FALSE;

    if (Result)
        *Result = 0;
    if (Message != WM_WININICHANGE || wParam != SPI_SETFLATMENU)
        return Bar ? Bar->OnWinEvent(Window, Message, wParam, lParam, Result) : S_FALSE;

    SystemParametersInfoW(SPI_GETFLATMENU, 0, &Flat, 0);
    AdjustForTheme(Flat);
    if (m_Entries)
        m_Entries->OnWinEvent(Window, Message, wParam, lParam, Result);
    if (m_Items)
        m_Items->OnWinEvent(Window, Message, wParam, lParam, Result);
    return S_OK;
}

/* TODO: take the keys and the mouse from here, as a part of the message loop. The hooks of the focus manager do that now */
STDMETHODIMP CMenuBand::IsMenuMessage(MSG *Message)
{
    return E_FAIL;
}

/* The text of a menu bar is grey while its window is not in front */
STDMETHODIMP CMenuBand::TranslateMenuMessage(MSG *Message, LRESULT *Result)
{
    if (Message->message == WM_ACTIVATE && !IsVertical())
    {
        if (m_Entries && m_Entries->m_hWnd)
            m_Entries->Invalidate();
        if (m_Items && m_Items->m_hWnd)
            m_Items->Invalidate();
    }
    return S_FALSE;
}

STDMETHODIMP CMenuBand::UIActivateIO(BOOL Activate, MSG *Message)
{
    CComPtr<IMenuPopup> Parent = m_Parent;

    if (Parent)
        Parent->SetSubMenu(this, Activate);
    if (!Activate || !FindTopLevel(SID_SMenuPopup))
        FindTopLevel(SID_STopLevelBrowser);
    return S_FALSE;
}

STDMETHODIMP CMenuBand::HasFocusIO()
{
    return _HasSubMenu();
}

STDMETHODIMP CMenuBand::TranslateAcceleratorIO(MSG *Message)
{
    return S_FALSE;
}

STDMETHODIMP CMenuBand::SetSubMenu(IMenuPopup *Menu, BOOL Set)
{
    return S_OK;
}

/* From the windows around this menu and around the one that it opened. What concerns the others goes on to them */
STDMETHODIMP CMenuBand::OnSelect(DWORD Type)
{
    CComPtr<CMenuBand> Self = this;
    CComPtr<IMenuPopup> Child = m_Child;
    CComPtr<IMenuPopup> Parent = m_Parent;

    switch (Type)
    {
        case MPOS_CANCELLEVEL:
            if (Child)
                Child->OnSelect(Type);
            _ChangeHotItem(NULL, -1, 0);
            return S_OK;

        case MPOS_EXECUTE:
        case MPOS_FULLCANCEL:
            if (Child)
                Child->OnSelect(Type);
            break;

        case MPOS_SELECTLEFT:
            if (Child)
                Child->OnSelect(MPOS_CANCELLEVEL);
            break;

        case MPOS_SELECTRIGHT:
        case MPOS_CHILDTRACKING:
            break;

        default:
            return S_OK;
    }
    if (Parent)
        Parent->OnSelect(Type);
    return S_OK;
}

HRESULT CMenuBand::_GetTopLevelWindow(HWND *Window)
{
    *Window = m_TopLevel;
    return S_OK;
}

HRESULT CMenuBand::_ChangeHotItem(CMenuToolbarBase *Bar, INT Item, DWORD Flags)
{
    CComPtr<IMenuPopup> Parent = m_Parent;

    if (m_HotBar == Bar && m_HotItem == Item)
        return S_FALSE;
    _KillPopupTimers();
    m_HotBar = Bar;
    m_HotItem = Item;
    if (m_Entries)
        m_Entries->ChangeHotItem(Bar, Item, Flags);
    if (m_Items)
        m_Items->ChangeHotItem(Bar, Item, Flags);
    if (Parent)
        Parent->OnSelect(MPOS_CHILDTRACKING);
    return S_OK;
}

HRESULT CMenuBand::_ChangePopupItem(CMenuToolbarBase *Bar, INT Item)
{
    m_PopupBar = Bar;
    m_PopupItem = Item;
    if (m_Entries)
        m_Entries->ChangePopupItem(Bar, Item);
    if (m_Items)
        m_Items->ChangePopupItem(Bar, Item);
    return S_OK;
}

/* From one bar the keys go on to the other, and in a single one to its other end */
HRESULT CMenuBand::SelectByKey(DWORD Key)
{
    const BOOL Up = Key == VK_UP || Key == VK_END;
    CMenuToolbarBase *Bar = m_HotBar ? m_HotBar : GetBar(!Up);
    HRESULT hr;

    if (!Bar)
        return S_FALSE;
    hr = Bar->KeyboardItemChange(Key);
    if (hr != S_FALSE)
        return hr;
    Bar = GetBar(Bar != GetBar(TRUE));
    return Bar->KeyboardItemChange(Up ? VK_END : VK_HOME);
}

/* An index in the upper bar, or a negative one for the last entry of the lower bar. -1 takes the mark away */
VOID CMenuBand::SelectByIndex(INT Index)
{
    CMenuToolbarBase *Bar = GetBar(Index >= 0);

    if (Index == -1)
        _ChangeHotItem(NULL, -1, 0);
    else if (Bar && Index < 0)
        Bar->KeyboardItemChange(VK_END);
    else if (Bar)
        Bar->SelectIndex(Index);
}

/* Without a marked entry there is nothing to do, and the menu stays open. An entry with a menu opens it */
HRESULT CMenuBand::ExecuteHotItem()
{
    CComPtr<IMenuPopup> Parent = m_Parent;
    CMenuToolbarBase *Bar = m_HotBar;

    if (!Bar || m_HotItem < 0)
        return S_FALSE;
    if (Bar->PopupItem(m_HotItem, TRUE) == S_OK)
        return S_OK;
    /* The menu closes before the entry starts */
    Bar->PrepareExecuteItem(m_HotItem);
    if (Parent)
        Parent->OnSelect(MPOS_EXECUTE);
    Bar->ExecuteItem();
    return S_OK;
}

HRESULT CMenuBand::SelectLeft()
{
    CComPtr<CMenuBand> Band = m_ParentBand;
    CComPtr<IMenuPopup> Menu = m_Child ? m_Child : m_Parent;

    if (Band && !Band->IsVertical())
        return Band->_MenuItemSelect(VK_LEFT);
    return Menu ? Menu->OnSelect(MPOS_CANCELLEVEL) : S_OK;
}

HRESULT CMenuBand::SelectRight()
{
    CComPtr<CMenuBand> Band = m_ParentBand;
    CComPtr<IMenuPopup> Parent = m_Parent;

    if (m_HotBar && m_HotItem >= 0 && m_HotBar->PopupItem(m_HotItem, TRUE) == S_OK)
        return S_FALSE;
    if (Band)
        return Band->_MenuItemSelect(VK_RIGHT);
    return Parent ? Parent->OnSelect(MPOS_SELECTRIGHT) : S_OK;
}

/* A key, or what the menu has to do with the marked entry */
HRESULT CMenuBand::_MenuItemSelect(DWORD Type)
{
    CComPtr<CMenuBand> Self = this;
    CComPtr<IMenuPopup> Parent = m_Parent;

    switch (Type)
    {
        /* TODO: these two open the menu of the marked entry of a menu bar */
        case VK_UP:
        case VK_DOWN:
            return IsVertical() ? SelectByKey(Type) : S_FALSE;
        case VK_LEFT:
            return IsVertical() ? SelectLeft() : SelectByKey(VK_UP);
        case VK_RIGHT:
            return IsVertical() ? SelectRight() : SelectByKey(VK_DOWN);
        case MPOS_SELECTLEFT:
            return SelectLeft();
        case MPOS_SELECTRIGHT:
            return SelectRight();
        case MPOS_EXECUTE:
            return ExecuteHotItem();
    }
    return Parent ? Parent->OnSelect(Type) : S_OK;
}

HRESULT CMenuBand::_CancelCurrentPopup()
{
    CComPtr<IMenuPopup> Child = m_Child;

    if (Child)
        return Child->OnSelect(MPOS_CANCELLEVEL);
    if (!m_TrackedMenu)
        return S_FALSE;
    ::SendMessageW(m_TrackedOwner, WM_CANCELMODE, 0, 0);
    return S_OK;
}

/* The window around the menu takes it apart when it loses its site */
VOID CMenuBand::_ForgetSubMenu()
{
    CComPtr<IMenuPopup> Child;

    Child.Attach(m_Child.Detach());
    if (Child)
        IUnknown_SetSite(Child, NULL);
}

HRESULT CMenuBand::_OnPopupSubMenu(IShellMenu *Menu, POINTL *Point, RECTL *Exclude, BOOL ByKey)
{
    CComPtr<IBandSite> Site;
    CComPtr<IDeskBar> Bar;
    CComPtr<IMenuPopup> Child;
    HRESULT hr = CMenuSite_CreateInstance(IID_PPV_ARG(IBandSite, &Site));

    if (SUCCEEDED(hr))
        hr = CMenuDeskBar_CreateInstance(IID_PPV_ARG(IDeskBar, &Bar));
    if (SUCCEEDED(hr))
        hr = Bar->SetClient(Site);
    if (SUCCEEDED(hr))
        hr = Site->AddBand(Menu);
    if (SUCCEEDED(hr))
        hr = Bar->QueryInterface(IID_PPV_ARG(IMenuPopup, &Child));
    if (FAILED(hr))
    {
        if (Bar)
            Bar->SetClient(NULL);
        _ChangePopupItem(NULL, -1);
        return hr;
    }
    m_Child = Child;
    IUnknown_SetSite(Child, m_Parent ? static_cast<IUnknown *>(m_Parent.p) : m_Site.p);
    Child->Popup(Point, Exclude, MPPF_RIGHT | (ByKey && IsVertical() ? MPPF_INITIALSELECT : 0));
    return S_OK;
}

HRESULT CMenuBand::_TrackSubMenu(HMENU Menu, INT x, INT y, RECT &Exclude)
{
    TPMPARAMS Parameters = { sizeof(Parameters), Exclude };

    m_TrackedMenu = Menu;
    m_TrackedOwner = GetOwnerWindow();
    m_FocusManager->PushTrackedPopup(Menu);
    TrackPopupMenuEx(Menu, TPM_VERPOSANIMATION | TPM_VERTICAL | TPM_LEFTALIGN, x, y, m_TrackedOwner, &Parameters);
    m_FocusManager->PopTrackedPopup(Menu);
    m_TrackedMenu = NULL;
    m_TrackedOwner = NULL;
    _DisableMouseTrack(FALSE);
    return S_OK;
}

/* S_FALSE says that the user chose nothing */
HRESULT CMenuBand::_TrackContextMenu(IContextMenu *Menu, INT x, INT y)
{
    CComPtr<CMenuBand> Self = this;
    CComPtr<IContextMenu> Context = Menu;
    CMINVOKECOMMANDINFO Info = { sizeof(Info) };
    const HMENU Entries = CreatePopupMenu();
    UINT Command = 0;
    HRESULT hr;

    if (!Entries)
        return E_OUTOFMEMORY;
    hr = Context->QueryContextMenu(Entries, 0, FIRST_COMMAND, LAST_COMMAND, GetKeyState(VK_SHIFT) < 0 ? CMF_EXTENDEDVERBS : CMF_NORMAL);
    if (SUCCEEDED(hr))
    {
        m_FocusManager->PushTrackedPopup(Entries);
        m_InContextMenu = TRUE;
        Command = TrackPopupMenuEx(Entries, TPM_RETURNCMD, x, y, GetOwnerWindow(), NULL);
        m_InContextMenu = FALSE;
        m_FocusManager->PopTrackedPopup(Entries);
        hr = S_FALSE;
    }
    if (Command >= FIRST_COMMAND)
    {
        /* All menus close first, so there is no window for the command */
        _MenuItemSelect(MPOS_FULLCANCEL);
        Info.lpVerb = MAKEINTRESOURCEA(Command - FIRST_COMMAND);
        Info.nShow = SW_SHOW;
        if (GetKeyState(VK_SHIFT) < 0)
            Info.fMask |= CMIC_MASK_SHIFT_DOWN;
        if (GetKeyState(VK_CONTROL) < 0)
            Info.fMask |= CMIC_MASK_CONTROL_DOWN;
        hr = Context->InvokeCommand(&Info);
    }
    DestroyMenu(Entries);
    return hr;
}

HRESULT CMenuBand::_BeforeCancelPopup()
{
    if (m_Entries)
        m_Entries->BeforeCancelPopup();
    if (m_Items)
        m_Items->BeforeCancelPopup();
    return S_OK;
}

HRESULT CMenuBand::_DisableMouseTrack(BOOL Disable)
{
    if (m_Entries)
        m_Entries->DisableMouseTrack(Disable);
    if (m_Items)
        m_Items->DisableMouseTrack(Disable);
    return S_OK;
}

/* S_FALSE says that no timer ran */
HRESULT CMenuBand::_KillPopupTimers()
{
    const BOOL Entries = m_Entries && m_Entries->KillPopupTimer() == S_OK;
    const BOOL Items = m_Items && m_Items->KillPopupTimer() == S_OK;

    return Entries || Items ? S_OK : S_FALSE;
}

HRESULT CMenuBand::_MenuBarMouseDown(HWND Window, INT Index, BOOL Left)
{
    CMenuToolbarBase *Bar = GetWindowBar(Window);

    if (Bar)
        Bar->MenuBarMouseDown(Index, Left);
    return S_OK;
}

HRESULT CMenuBand::_MenuBarMouseUp(HWND Window, INT Index, BOOL Left)
{
    CMenuToolbarBase *Bar = GetWindowBar(Window);

    if (Bar)
        Bar->MenuBarMouseUp(Index, Left);
    return S_OK;
}

HRESULT CMenuBand::_SetChildBand(CMenuBand *Child)
{
    return Child ? S_OK : _ChangePopupItem(NULL, -1);
}

HRESULT CMenuBand::_SetParentBand(CMenuBand *Parent)
{
    m_ParentBand = Parent;
    return S_OK;
}

/* S_OK for a menu, S_FALSE for a menu bar */
HRESULT CMenuBand::_IsPopup()
{
    return IsVertical() ? S_OK : S_FALSE;
}

/* A BOOL: is a menu open from here */
HRESULT CMenuBand::_IsTracking()
{
    return m_PopupBar != NULL;
}

HRESULT CMenuBand::_HasSubMenu()
{
    return m_PopupBar ? S_OK : S_FALSE;
}
