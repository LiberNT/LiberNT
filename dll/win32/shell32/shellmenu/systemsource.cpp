/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A menu of the system as a source of entries
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include <new>
#include "menuband.h"

/* Tells the owner which entry has the mark */
#define SMC_PRIVATE_0B 0x0B

class CSystemEntry : public CMenuEntry
{
public:
    CSystemEntry(HMENU Menu, INT Position, const MENUITEMINFOW &Item) :
        CMenuEntry(Item.wID), m_Menu(Menu), m_Position(Position), m_IsLine((Item.fType & MFT_SEPARATOR) != 0) {}

    HRESULT LoadText(UINT Length);
    VOID LoadLook(CShellMenuBand *Band, UINT State);
    INT Position() const { return m_Position; }

    BOOL IsLine() const override { return m_IsLine; }
    HMENU SystemMenu() const override { return Flags() & SMIF_TRACKPOPUP ? Below() : NULL; }
    VOID Describe(SMDATA *About) const override;
    HRESULT GetContextMenu(CShellMenuBand *Band, HWND Window, IContextMenu **Menu) override;
    VOID Run(CShellMenuBand *Band) override { Band->AskOwnerAbout(this, SMC_EXEC); }
    VOID OnMark(CShellMenuBand *Band) override { Band->AskOwnerAbout(this, SMC_PRIVATE_0B); }

protected:
    HRESULT CreateMenu(CShellMenuBand *Band, IShellMenu **Menu) override;

private:
    HMENU Below() const { return GetSubMenu(m_Menu, m_Position); }

    HMENU m_Menu;
    INT m_Position;
    BOOL m_IsLine;
};

/* S_FALSE says that the menu of the system has changed meanwhile */
HRESULT CSystemEntry::LoadText(UINT Length)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_STRING };
    CComHeapPtr<WCHAR> Text;

    Item.cch = Length + 1;
    if (!Text.Allocate(Item.cch))
        return E_OUTOFMEMORY;
    *Text.m_pData = UNICODE_NULL;
    Item.dwTypeData = Text;
    if (!GetMenuItemInfoW(m_Menu, m_Position, TRUE, &Item))
        return S_FALSE;
    TakeText(Text, TRUE);
    return S_OK;
}

/* The owner can change what the menu of the system says about the entry. Only a picture needs its consent */
VOID CSystemEntry::LoadLook(CShellMenuBand *Band, UINT State)
{
    SMINFO Info = { SMIM_TYPE | SMIM_FLAGS | SMIM_ICON, static_cast<DWORD>(m_IsLine ? SMIT_SEPARATOR : SMIT_STRING) };
    HRESULT hr;

    Info.dwFlags = (Below() ? SMIF_SUBMENU : 0) | (State & MFS_CHECKED ? SMIF_CHECKED : 0) | (m_IsLine || (State & MFS_DISABLED) ? SMIF_DISABLED : 0);
    hr = Band->AskOwnerAbout(this, SMC_GETINFO, 0, reinterpret_cast<LPARAM>(&Info));
    SetLook(hr == S_OK && !m_IsLine ? Info.iIcon : -1, Info.dwFlags);
}

VOID CSystemEntry::Describe(SMDATA *About) const
{
    About->dwMask = SMDM_HMENU;
    About->uId = Number();
}

HRESULT CSystemEntry::GetContextMenu(CShellMenuBand *Band, HWND Window, IContextMenu **Menu)
{
    return Band->AskOwnerAbout(this, SMC_GETOBJECT, reinterpret_cast<WPARAM>(&IID_IContextMenu), reinterpret_cast<LPARAM>(Menu));
}

/* The owner can have a menu of its own for the entry. Otherwise it is made of the entries that are there, which stay with this menu */
HRESULT CSystemEntry::CreateMenu(CShellMenuBand *Band, IShellMenu **Menu)
{
    CComPtr<IShellMenuCallback> Owner;
    CComPtr<IShellMenu> Created;
    HWND Window = NULL;
    HRESULT hr;

    hr = Band->AskOwnerAbout(this, SMC_GETOBJECT, reinterpret_cast<WPARAM>(&IID_IShellMenu), reinterpret_cast<LPARAM>(Menu));
    if (hr == S_OK || !Below())
        return hr == S_OK ? S_OK : S_FALSE;

    Band->GetMenu(NULL, &Window, NULL);
    Band->GetMenuInfo(&Owner, NULL, NULL, NULL);
    hr = Band->MakeMenuBelow(this, Owner, Number(), &Created);
    if (SUCCEEDED(hr))
        hr = Created->SetMenu(Below(), Window, SMSET_TOP | SMSET_DONTOWN);
    *Menu = SUCCEEDED(hr) ? Created.Detach() : NULL;
    return hr;
}

VOID CSystemSource::SetMenu(HMENU Menu)
{
    const HMENU Last = m_Menu;

    if (Last == Menu)
        return;
    m_Menu = Menu;
    if (Last && !(Flags() & SMSET_DONTOWN))
        DestroyMenu(Last);
}

/* S_FALSE says that the shell shows nothing for this place */
HRESULT CSystemSource::MakeEntry(CShellMenuBand *Band, INT Position, CMenuEntry **Made)
{
    MENUITEMINFOW Item = { sizeof(Item), MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_STRING };
    CComPtr<CSystemEntry> Entry;
    HRESULT hr = S_OK;

    if (!GetMenuItemInfoW(m_Menu, Position, TRUE, &Item) || (Item.fType & MFT_BITMAP))
        return S_FALSE;
    Entry = new (std::nothrow) CSystemEntry(m_Menu, Position, Item);
    if (!Entry)
        return E_OUTOFMEMORY;
    if (!Entry->IsLine())
        hr = Entry->LoadText(Item.cch);
    if (hr != S_OK)
        return hr;
    Entry->LoadLook(Band, Item.fState);
    *Made = Entry.Detach();
    return S_OK;
}

HRESULT CSystemSource::Collect(CShellMenuBand *Band, HWND Window, CEntryList<CMenuEntry> *Entries)
{
    const INT Count = GetMenuItemCount(m_Menu);

    for (INT Position = 0; Position < Count; Position++)
    {
        CComPtr<CMenuEntry> Entry;
        const HRESULT hr = MakeEntry(Band, Position, &Entry);

        if (FAILED(hr))
            return hr;
        if (Entry && !Entries->Insert(Entries->Count(), Entry))
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

/* Only the entries of this source have a place in the menu, and the band asks for no others */
HRESULT CSystemSource::Renew(CShellMenuBand *Band, const CMenuEntry *Last, CMenuEntry **Entry)
{
    return MakeEntry(Band, static_cast<const CSystemEntry *>(Last)->Position(), Entry);
}
