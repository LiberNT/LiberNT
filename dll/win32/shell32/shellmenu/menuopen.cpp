/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The menus that open from a menu
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include "menuband.h"
#include "menutracker.h"

/* The numbers that the entries of a context menu can have. TODO: number 1 is for an entry that sorts the menu by name */
#define FIRST_COMMAND 2
#define LAST_COMMAND 0x7FFF

/* FALSE says that no menu belongs to the entry, or that it cannot open. The menu of another entry closes first */
BOOL CShellMenuBand::OpenEntry(CMenuEntry *Entry, BOOL ByKey)
{
    CComPtr<CShellMenuBand> Self = this;
    CComPtr<CMenuEntry> Chosen = Entry;
    CComPtr<IShellMenu> Menu;
    CMenuPane *Pane;
    RECT Place;

    if (m_Open == Entry)
        return TRUE;
    if (!Entry->CanChoose() || !Entry->HasMenu())
        return FALSE;
    if (CMenuTracker::IsInSystemMenu())
    {
        OpenLater(Entry);
        return TRUE;
    }
    CloseOpenMenu();
    if (!IsVertical())
    {
        EnterBar();
        SetMark(Entry);
    }
    if (!Entry->SystemMenu() && Entry->GetMenu(this, &Menu) != S_OK)
        return FALSE;
    Pane = PaneOfEntry(Entry);
    if (!Pane || !Pane->GetPlace(Entry, &Place))
        return FALSE;
    m_Open = Entry;
    m_OpensNext = TRUE;
    Pane->ShowOpen(Entry, TRUE);
    if (Menu)
        ShowMenu(Menu, Place, ByKey);
    else
        ShowSystemMenu(Entry->SystemMenu(), Place, ByKey);
    return TRUE;
}

/* The mark is at another entry now, so the menu that was open goes even if nothing takes its place */
VOID CShellMenuBand::OpenMark()
{
    if (!OpenEntry(m_Mark, FALSE))
        CloseOpenMenu();
}

/* The open menu is in the middle of a message of its own, or even in a loop of its own. It has to end first */
VOID CShellMenuBand::OpenLater(CMenuEntry *Entry)
{
    CMenuTracker::OpenWhenFree(this, Entry);
    CloseOpenMenu();
}

VOID CShellMenuBand::PostOpen(CMenuEntry *Entry)
{
    CMenuPane *Pane = PaneOfEntry(Entry);

    if (Pane)
        PostMessageW(Pane->Window(), WM_OPEN_ENTRY, IndexOf(Entry), 0);
}

VOID CShellMenuBand::OnOpenEntry(INT Index)
{
    CMenuEntry *Entry = EntryOf(Index);

    if (!Entry || !Entry->CanChoose())
        return;
    m_OpensNext = TRUE;
    SetMark(Entry);
    OpenMark();
}

/* A menu stands beside its entry, or below it if the entries stand side by side. How far the two lie on each other, the window decides */
VOID CShellMenuBand::ShowMenu(IShellMenu *Menu, const RECT &Place, BOOL ByKey)
{
    POINTL Corner = { IsVertical() ? Place.right : Place.left, IsVertical() ? Place.top : Place.bottom };
    RECTL Around = { Place.left, Place.top, Place.right, Place.bottom };
    CComPtr<IMenuPopup> Window;
    HRESULT hr = PutMenuIntoWindow(Menu, &Window);

    if (SUCCEEDED(hr))
    {
        m_Below = Window;
        IUnknown_SetSite(Window, m_Around ? static_cast<IUnknown *>(m_Around.p) : m_Host.p);
        CMenuTracker::ExpectMenu(this);
        hr = Window->Popup(&Corner, &Around, (IsVertical() ? MPPF_RIGHT : MPPF_BOTTOM) | (ByKey ? MPPF_INITIALSELECT : 0));
        CMenuTracker::ExpectMenu(NULL);
    }
    if (FAILED(hr))
        ForgetOpenMenu();
}

/* The system marks no entry by itself, so a menu that a key has opened gets another key. The character of the first one is not for it */
VOID CShellMenuBand::ShowSystemMenu(HMENU Menu, const RECT &Place, BOOL ByKey)
{
    const POINT Right = { Place.right, Place.top }, Below = { Place.left, Place.bottom };
    TPMPARAMS Around = { sizeof(Around), Place };
    UINT Flags = TPM_VERTICAL | TPM_VERPOSANIMATION;
    BOOL OthersStay = FALSE;
    MSG Character;

    if (ByKey)
    {
        PeekMessageW(&Character, NULL, WM_CHAR, WM_CHAR, PM_REMOVE);
        PostMessageW(OwnerWindow(), WM_KEYDOWN, VK_DOWN, 1);
    }
    if (IsVertical())
        Flags = TPM_HORIZONTAL | TPM_HORPOSANIMATION;
    CMenuTracker::RunSystemMenu(this, Menu, Flags, IsVertical() ? Right : Below, OwnerWindow(), &Around, &OthersStay);
    ForgetOpenMenu();
    /* A command of the menu and a press elsewhere end all menus */
    if (!OthersStay && IsVertical())
        Cancel(TRUE);
}

VOID CShellMenuBand::CloseOpenMenu()
{
    CComPtr<IMenuPopup> Below = m_Below;

    if (Below)
        Below->OnSelect(MPOS_CANCELLEVEL);
    else if (m_Open)
        CMenuTracker::EndSystemMenu(OwnerWindow());
}

/* The window around the menu takes it apart when it loses its site */
VOID CShellMenuBand::ForgetOpenMenu()
{
    CMenuPane *Pane = PaneOfEntry(m_Open);
    CComPtr<CMenuEntry> Last;
    CComPtr<IMenuPopup> Below;

    Last.Attach(m_Open.Detach());
    m_OpensNext = FALSE;
    Below.Attach(m_Below.Detach());
    if (Below)
        IUnknown_SetSite(Below, NULL);
    if (Pane)
        Pane->ShowOpen(Last, FALSE);
}

/* All menus are closed by now */
VOID CShellMenuBand::RunItem(IShellFolder *Folder, LPCITEMIDLIST Item)
{
    SHInvokeCommandWithFlagsAndSite(OwnerWindow(), m_Host, Folder, Item, 0, NULL);
}

/* The menu stays open while the user chooses a command, and after it. The command gets a window of the menu for what it has to show */
VOID CShellMenuBand::OnContextClick(CMenuEntry *Entry, HWND Window, POINT Place)
{
    CMINVOKECOMMANDINFO Info = { sizeof(Info) };
    CComPtr<IContextMenu> Context;
    CComPtr<CMenuEntry> Pressed;
    UINT Command = 0;
    HMENU Menu;

    Pressed.Attach(m_Pressed.Detach());
    if (!Entry || Entry != Pressed || Entry->GetContextMenu(this, Window, &Context) != S_OK || !Context)
        return;
    StopTimer();
    CloseOpenMenu();
    Menu = CreatePopupMenu();
    if (!Menu)
        return;
    if (SUCCEEDED(Context->QueryContextMenu(Menu, 0, FIRST_COMMAND, LAST_COMMAND, CMF_NORMAL)))
    {
        m_ContextMenu = Context;
        Command = CMenuTracker::RunSystemMenu(NULL, Menu, TPM_RETURNCMD, Place, Window, NULL, NULL);
        m_ContextMenu.Release();
    }
    if (Command >= FIRST_COMMAND)
    {
        Info.hwnd = Window;
        Info.nShow = SW_SHOWNORMAL;
        Info.lpVerb = MAKEINTRESOURCEA(Command - FIRST_COMMAND);
        Info.fMask = (GetKeyState(VK_SHIFT) < 0 ? CMIC_MASK_SHIFT_DOWN : 0) | (GetKeyState(VK_CONTROL) < 0 ? CMIC_MASK_CONTROL_DOWN : 0);
        Context->InvokeCommand(&Info);
    }
    DestroyMenu(Menu);
}

/* A context menu can draw its entries itself, and fill its menus when they open */
BOOL CShellMenuBand::TellContextMenu(UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    CComPtr<IContextMenu> Context = m_ContextMenu;

    *Result = 0;
    return Context && SUCCEEDED(SHForwardContextMenuMsg(Context, Message, wParam, lParam, Result, TRUE));
}
