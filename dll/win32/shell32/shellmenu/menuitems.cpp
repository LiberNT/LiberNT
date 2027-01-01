/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A menu of the system as part of a menu band
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellmenu.h"
#include <new>
#include "CMenuBand.h"
#include "CMenuToolbars.h"

/* What a button knows about its entry. Not every entry has a button, so the two are counted apart */
struct MENU_ENTRY
{
    SMINFO Info;
    INT Position;
};

CMenuStaticToolbar::CMenuStaticToolbar(CMenuBand *Band, HWND Owner, DWORD Flags) :
    CMenuToolbarBase(Band, FALSE),
    m_Menu(NULL),
    m_Owner(Owner)
{
    m_MenuFlags = Flags;
}

CMenuStaticToolbar::~CMenuStaticToolbar()
{
    Close();
    SetMenu(NULL);
}

VOID CMenuStaticToolbar::SetMenu(HMENU Menu)
{
    ClearToolbar();
    if (m_Menu && m_Menu != Menu && !(m_MenuFlags & SMSET_DONTOWN))
        DestroyMenu(m_Menu);
    m_Menu = Menu;
}

HRESULT CMenuStaticToolbar::GetMenu(HMENU *Menu, HWND *Owner, DWORD *Flags)
{
    if (Menu)
        *Menu = m_Menu;
    if (Owner)
        *Owner = m_Owner;
    if (Flags)
        *Flags = m_MenuFlags;
    return S_OK;
}

HRESULT CMenuStaticToolbar::AddMenuEntry(INT Position, BOOL Last)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_FTYPE | MIIM_STRING | MIIM_ID | MIIM_SUBMENU };
    CComHeapPtr<WCHAR> Text;
    MENU_ENTRY *Entry;
    HRESULT hr;

    if (!GetMenuItemInfoW(m_Menu, Position, TRUE, &Item))
        return S_FALSE;
    if (Item.fType & MFT_SEPARATOR)
        return AddSeparator(Last);
    if (Item.fType & MFT_BITMAP)
        return S_FALSE;
    if (!Text.Allocate(++Item.cch))
        return E_OUTOFMEMORY;
    Text[0] = UNICODE_NULL;
    Item.fMask = MIIM_STRING;
    Item.dwTypeData = Text;
    if (!GetMenuItemInfoW(m_Menu, Position, TRUE, &Item))
        return S_FALSE;

    Entry = new (std::nothrow) MENU_ENTRY();
    if (!Entry)
        return E_OUTOFMEMORY;
    Entry->Position = Position;
    Entry->Info.dwMask = SMIM_ICON | SMIM_FLAGS;
    hr = m_Band->_CallCBWithItemId(Item.wID, SMC_GETINFO, 0, reinterpret_cast<LPARAM>(&Entry->Info));
    if (SUCCEEDED(hr))
        hr = AddEntry(Item.wID, Text, Item.hSubMenu != NULL, Entry->Info.iIcon, reinterpret_cast<DWORD_PTR>(Entry), Last);
    if (FAILED(hr))
        delete Entry;
    return hr;
}

HRESULT CMenuStaticToolbar::FillToolbar(BOOL ClearFirst)
{
    const INT Count = GetMenuItemCount(m_Menu);
    HRESULT hr;

    if (ClearFirst)
        ClearToolbar();
    for (INT i = 0; i < Count; i++)
    {
        hr = AddMenuEntry(i, i + 1 == Count);
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

VOID CMenuStaticToolbar::FreeData(DWORD_PTR Data)
{
    delete reinterpret_cast<MENU_ENTRY *>(Data);
}

HRESULT CMenuStaticToolbar::HasSubMenu(DWORD_PTR Data)
{
    const MENU_ENTRY *Entry = reinterpret_cast<MENU_ENTRY *>(Data);

    return Entry && GetSubMenu(m_Menu, Entry->Position) ? S_OK : S_FALSE;
}

/* The entries stay with this menu */
HRESULT CMenuStaticToolbar::CreateSubMenu(INT Item, HMENU Entries, IShellMenu **Menu)
{
    CComPtr<IShellMenuCallback> Owner;
    CComPtr<IShellMenu> Band;
    UINT Ancestor;
    HRESULT hr;

    m_Band->GetMenuInfo(&Owner, NULL, &Ancestor, NULL);
    hr = CMenuBand_CreateInstance(IID_PPV_ARG(IShellMenu, &Band));
    if (SUCCEEDED(hr))
        hr = Band->Initialize(Owner, Item, Ancestor == ANCESTORDEFAULT ? Item : Ancestor, SMINIT_VERTICAL);
    if (SUCCEEDED(hr))
        hr = Band->SetMenu(Entries, m_Owner, SMSET_TOP | SMSET_DONTOWN);
    if (SUCCEEDED(hr))
        *Menu = Band.Detach();
    return hr;
}

HRESULT CMenuStaticToolbar::OpenSubMenu(INT Item, INT Index, DWORD_PTR Data, BOOL ByKey)
{
    const MENU_ENTRY *Entry = reinterpret_cast<MENU_ENTRY *>(Data);
    const HMENU Entries = GetSubMenu(m_Menu, Entry->Position);
    CComPtr<IShellMenu> Menu;
    HRESULT hr;

    if (Entry->Info.dwFlags & SMIF_TRACKPOPUP)
        return ShowSubMenu(Item, Index, Entries);
    hr = m_Band->_CallCBWithItemId(Item, SMC_GETOBJECT, reinterpret_cast<WPARAM>(&IID_IShellMenu), reinterpret_cast<LPARAM>(&Menu));
    /* An owner without a menu of its own leaves it at the entries that are there */
    if (hr != S_OK)
    {
        Menu.Release();
        hr = CreateSubMenu(Item, Entries, &Menu);
    }
    return Menu ? ShowSubMenu(Item, Index, Menu, ByKey) : hr;
}

HRESULT CMenuStaticToolbar::OpenContextMenu(INT Item, DWORD_PTR Data, POINT Point)
{
    CComPtr<IContextMenu> Menu;
    HRESULT hr = m_Band->_CallCBWithItemId(Item, SMC_GETOBJECT, reinterpret_cast<WPARAM>(&IID_IContextMenu),
                                           reinterpret_cast<LPARAM>(&Menu));

    return hr == S_OK && Menu ? ShowContextMenu(Menu, Point) : hr;
}

HRESULT CMenuStaticToolbar::Prepare(DWORD_PTR Data)
{
    return S_OK;
}

HRESULT CMenuStaticToolbar::Execute(INT Item)
{
    return m_Band->_CallCBWithItemId(Item, SMC_EXEC, 0, 0);
}
