/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mouse and keyboard in a menu, and the menus that open from it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellmenu.h"
#include "CMenuBand.h"
#include "CMenuToolbars.h"

#define HOVER_TIMER 1

/* Asks to take the mark away */
#define NO_KEY 0xFFFFFFFF

BOOL CMenuToolbarBase::GetEntry(INT Item, INT *Index, DWORD_PTR *Data)
{
    TBBUTTONINFOW Info = { sizeof(Info), TBIF_LPARAM };

    *Index = m_hWnd && Item >= 0 ? static_cast<INT>(GetButtonInfo(Item, &Info)) : -1;
    *Data = Info.lParam;
    return *Index >= 0;
}

/* Lines and the text of an empty menu cannot be chosen */
BOOL CMenuToolbarBase::GetEnabledButton(INT Index, TBBUTTON *Button)
{
    return m_hWnd && Index >= 0 && GetButton(Index, Button) && (Button->fsState & TBSTATE_ENABLED) && !(Button->fsStyle & BTNS_SEP);
}

BOOL CMenuToolbarBase::GetScreenRect(INT Index, RECT *Rect)
{
    return GetItemRect(Index, Rect) && ClientToScreen(Rect);
}

HRESULT CMenuToolbarBase::DisableMouseTrack(BOOL Disable)
{
    m_IgnoreMouse = Disable;
    return S_OK;
}

HRESULT CMenuToolbarBase::KillPopupTimer()
{
    if (!m_TimerRuns)
        return S_FALSE;
    m_TimerRuns = FALSE;
    KillTimer(HOVER_TIMER);
    return S_OK;
}

HRESULT CMenuToolbarBase::BeforeCancelPopup()
{
    m_CancelingPopup = TRUE;
    return S_OK;
}

/* The mark is on the item at once. Its menu opens at once in a menu bar with an open menu, and after a while under the mouse */
VOID CMenuToolbarBase::FollowHotItem(DWORD Flags)
{
    TBBUTTONINFOW Info = { sizeof(Info) };
    DWORD Delay = 0;

    if (m_TrackingPopup && !IsVertical())
    {
        PopupItem(m_HotItem, FALSE);
    }
    else if (!(Flags & HICF_MOUSE))
    {
        SetHotItem(GetButtonInfo(m_HotItem, &Info));
    }
    else if (IsVertical())
    {
        SystemParametersInfoW(SPI_GETMENUSHOWDELAY, 0, &Delay, 0);
        m_TimerRuns = SetTimer(HOVER_TIMER, Delay) != 0;
    }
}

HRESULT CMenuToolbarBase::ChangeHotItem(CMenuToolbarBase *Bar, INT Item, DWORD Flags)
{
    const BOOL WasHere = m_HotBar == this;

    if (m_HotBar == Bar && m_HotItem == Item)
        return S_FALSE;
    if (m_IgnoreMouse && (Flags & HICF_MOUSE))
        return S_OK;
    m_HotBar = Bar;
    m_HotItem = Item;
    if (!m_hWnd)
        return S_OK;
    if (Bar == this)
        FollowHotItem(Flags);
    else if (WasHere)
        SetHotItem(-1);
    InvalidateRect(NULL, FALSE);
    return S_OK;
}

HRESULT CMenuToolbarBase::ChangePopupItem(CMenuToolbarBase *Bar, INT Item)
{
    const BOOL WasHere = m_PopupBar == this;
    const INT Last = m_PopupItem;

    if (m_PopupBar == Bar && m_PopupItem == Item)
        return S_FALSE;
    m_PopupBar = Bar;
    m_PopupItem = Item;
    if (WasHere && Bar != this)
        m_TrackingPopup = FALSE;
    if (!m_hWnd)
        return S_OK;
    if (WasHere)
        CheckButton(Last, FALSE);
    if (Bar == this)
        CheckButton(Item, TRUE);
    InvalidateRect(NULL, FALSE);
    return S_OK;
}

LRESULT CMenuToolbarBase::OnIsTrackedItem(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    const INT Index = static_cast<INT>(wParam);
    TBBUTTON Button;

    if (m_HotBar != this || Index < 0)
        return S_FALSE;
    if (!GetButton(Index, &Button))
        return E_FAIL;
    return Button.idCommand == m_HotItem || (m_PopupBar == this && Button.idCommand == m_PopupItem) ? S_OK : S_FALSE;
}

LRESULT CMenuToolbarBase::OnChangeTrackedItem(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    const INT Index = static_cast<INT>(wParam);
    TBBUTTON Button;

    if (Index < 0)
    {
        m_TrackingPopup = FALSE;
        return m_Band->_ChangeHotItem(NULL, -1, HICF_MOUSE);
    }
    if (!GetButton(Index, &Button))
        return E_FAIL;
    m_TrackingPopup = LOWORD(lParam);
    return m_Band->_ChangeHotItem(this, Button.idCommand, HIWORD(lParam) ? HICF_MOUSE : 0);
}

/* The mouse stayed on an item: its menu opens, and that of another item closes */
LRESULT CMenuToolbarBase::OnTimer(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    if (wParam != HOVER_TIMER)
    {
        Handled = FALSE;
        return 0;
    }
    if (KillPopupTimer() == S_OK && m_HotItem >= 0 && PopupItem(m_HotItem, FALSE) == S_FALSE && m_PopupBar)
        m_Band->_CancelCurrentPopup();
    return 0;
}

/* S_FALSE says that the item has no menu */
HRESULT CMenuToolbarBase::PopupItem(INT Item, BOOL ByKey)
{
    DWORD_PTR Data;
    INT Index;
    HRESULT hr;

    if (Item < 0 || (m_PopupBar == this && m_PopupItem == Item))
        return S_OK;
    if (!GetEntry(Item, &Index, &Data))
        return E_FAIL;
    hr = HasSubMenu(Data);
    if (hr != S_OK)
        return hr;
    if (m_PopupBar)
    {
        hr = m_Band->_CancelCurrentPopup();
        if (FAILED(hr))
            return hr;
    }
    if (!IsVertical())
        m_Band->_ChangeHotItem(this, Item, 0);
    return OpenSubMenu(Item, Index, Data, ByKey);
}

/* A menu stands beside its item, or below it if the items stand side by side */
HRESULT CMenuToolbarBase::ShowSubMenu(INT Item, INT Index, IShellMenu *Menu, BOOL ByKey)
{
    LONG Overlap;
    POINTL Point;
    RECT Rect;
    RECTL Exclude;

    if (!GetScreenRect(Index, &Rect))
        return E_FAIL;
    Point = { Rect.left, Rect.bottom };
    Exclude = { Rect.left, Rect.top, Rect.right, Rect.bottom };
    if (IsVertical())
    {
        /* The borders of the two menus lie on each other */
        Overlap = IsAppThemed() ? 1 : 3;
        Point = { Rect.right - Overlap, Rect.top - Overlap };
    }
    m_TrackingPopup = TRUE;
    m_Band->_ChangePopupItem(this, Item);
    m_Band->_OnPopupSubMenu(Menu, &Point, &Exclude, ByKey);
    return S_OK;
}

HRESULT CMenuToolbarBase::ShowSubMenu(INT Item, INT Index, HMENU Menu)
{
    CComPtr<CMenuBand> Band = m_Band;
    RECT Rect;

    if (!GetScreenRect(Index, &Rect))
        return E_FAIL;
    m_TrackingPopup = TRUE;
    Band->_ChangePopupItem(this, Item);
    if (IsVertical())
        Band->_TrackSubMenu(Menu, Rect.right, Rect.top, Rect);
    else
        Band->_TrackSubMenu(Menu, Rect.left, Rect.bottom, Rect);
    Band->_ChangePopupItem(NULL, -1);
    m_TrackingPopup = FALSE;
    return S_OK;
}

HRESULT CMenuToolbarBase::ShowContextMenu(IContextMenu *Menu, POINT Point)
{
    m_Band->_KillPopupTimers();
    if (m_PopupBar)
        m_Band->_CancelCurrentPopup();
    return m_Band->_TrackContextMenu(Menu, Point.x, Point.y);
}

HRESULT CMenuToolbarBase::ProcessClick(INT Item)
{
    if (m_IgnoreMouse)
        return S_OK;
    if (m_TrackingPopup && !IsVertical())
        return S_FALSE;
    if (PopupItem(Item, FALSE) == S_OK)
        return S_FALSE;
    /* The band executes the hot item */
    m_Band->_ChangeHotItem(this, Item, 0);
    return m_Band->_MenuItemSelect(MPOS_EXECUTE);
}

/* A menu bar opens its menus when the button goes down, a menu does everything when it comes up */
HRESULT CMenuToolbarBase::MenuBarMouseDown(INT Index, BOOL Left)
{
    TBBUTTON Button;

    if (!GetEnabledButton(Index, &Button))
        return S_OK;
    if (IsVertical() || m_PopupBar || m_CancelingPopup)
    {
        m_CancelingPopup = FALSE;
        return S_OK;
    }
    return ProcessClick(Button.idCommand);
}

HRESULT CMenuToolbarBase::MenuBarMouseUp(INT Index, BOOL Left)
{
    const DWORD Position = GetMessagePos();
    const POINT Point = { GET_X_LPARAM(Position), GET_Y_LPARAM(Position) };
    TBBUTTON Button;

    m_CancelingPopup = FALSE;
    if (!IsVertical() || !GetEnabledButton(Index, &Button))
        return S_OK;
    return Left ? ProcessClick(Button.idCommand) : OpenContextMenu(Button.idCommand, Button.dwData, Point);
}

/* The menu closes between the two calls, and its buttons go with it */
HRESULT CMenuToolbarBase::PrepareExecuteItem(INT Item)
{
    DWORD_PTR Data;
    INT Index;
    HRESULT hr;

    m_Band->_KillPopupTimers();
    m_ExecuteItem = -1;
    if (!GetEntry(Item, &Index, &Data))
        return E_FAIL;
    hr = Prepare(Data);
    if (SUCCEEDED(hr))
        m_ExecuteItem = Item;
    return hr;
}

HRESULT CMenuToolbarBase::ExecuteItem()
{
    const INT Item = m_ExecuteItem;

    m_ExecuteItem = -1;
    return Item < 0 ? E_FAIL : Execute(Item);
}

/* Where the search for the next item starts */
INT CMenuToolbarBase::FirstIndex(DWORD Key, INT Count)
{
    TBBUTTONINFOW Info = { sizeof(Info) };
    INT Index = -1;

    if (Key != VK_HOME && Key != VK_END && m_HotItem >= 0)
        Index = GetButtonInfo(m_HotItem, &Info);
    if (Key == VK_UP || Key == VK_END)
        return Index < 0 ? Count - 1 : Index - 1;
    return Index + 1;
}

VOID CMenuToolbarBase::SelectByKey(INT Index, INT Item)
{
    HWND Window;

    if (m_HotBar == this && m_HotItem == Item)
        return;
    if (IsVertical() || !m_TrackingPopup)
    {
        m_Band->_ChangeHotItem(this, Item, 0);
        return;
    }
    /* The open menu ends first. The next one opens when it is gone */
    m_Band->_GetTopLevelWindow(&Window);
    ::SendMessageW(Window, WM_CANCELMODE, 0, 0);
    PostMessageW(WM_USER_CHANGETRACKEDITEM, Index, MAKELPARAM(m_TrackingPopup, FALSE));
}

/* S_FALSE says that the bar has no item in this direction */
HRESULT CMenuToolbarBase::KeyboardItemChange(DWORD Key)
{
    const INT Step = Key == VK_UP || Key == VK_END ? -1 : 1;
    const INT Count = m_hWnd ? GetButtonCount() : 0;
    TBBUTTON Button;

    if (Key == NO_KEY)
    {
        if (m_HotItem != -1)
            m_Band->_ChangeHotItem(NULL, -1, 0);
        return S_FALSE;
    }
    for (INT Index = FirstIndex(Key, Count); Index >= 0 && Index < Count; Index += Step)
    {
        if (!GetButton(Index, &Button))
            return E_FAIL;
        if (Button.dwData)
        {
            SelectByKey(Index, Button.idCommand);
            return S_OK;
        }
    }
    return S_FALSE;
}
