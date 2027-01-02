/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the entries of a menu come from
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include "menuentry.h"

class CMenuSource
{
public:
    virtual ~CMenuSource() {}

    /* All entries in their order. A failure ends the list, and what came before it stays */
    virtual HRESULT Collect(CShellMenuBand *Band, HWND Window, CEntryList<CMenuEntry> *Entries) = 0;
    virtual BOOL IsLong() const = 0;

    DWORD Flags() const { return m_SetFlags; }
    VOID SetBottom(BOOL Bottom) { m_SetFlags = (m_SetFlags & ~(SMSET_TOP | SMSET_BOTTOM)) | (Bottom ? SMSET_BOTTOM : SMSET_TOP); }

protected:
    CMenuSource(DWORD Flags) : m_SetFlags(Flags) {}

private:
    DWORD m_SetFlags;
};

/* A menu of the system. It goes with the source, unless the flags say SMSET_DONTOWN */
class CSystemSource : public CMenuSource
{
public:
    CSystemSource(HWND Owner, DWORD Flags) : CMenuSource(Flags), m_Owner(Owner), m_Menu(NULL) {}
    ~CSystemSource() override { SetMenu(NULL); }

    HRESULT Collect(CShellMenuBand *Band, HWND Window, CEntryList<CMenuEntry> *Entries) override;
    BOOL IsLong() const override { return FALSE; }

    VOID SetMenu(HMENU Menu);
    HMENU Menu() const { return m_Menu; }
    HWND Owner() const { return m_Owner; }

    /* The entry that now stands where the last one came from, or none */
    HRESULT Renew(CShellMenuBand *Band, const CMenuEntry *Last, CMenuEntry **Entry);

private:
    HRESULT MakeEntry(CShellMenuBand *Band, INT Position, CMenuEntry **Made);

    const HWND m_Owner;
    HMENU m_Menu;
};

class CFolderEntry;

/* A folder. The source closes the key that came with it */
class CFolderSource : public CMenuSource
{
public:
    CFolderSource(DWORD Flags) : CMenuSource(Flags), m_Key(NULL) {}
    ~CFolderSource() override;

    HRESULT Collect(CShellMenuBand *Band, HWND Window, CEntryList<CMenuEntry> *Entries) override;
    BOOL IsLong() const override { return TRUE; }

    HRESULT SetFolder(IShellFolder *Folder, LPCITEMIDLIST Location);
    HRESULT GetFolder(LPITEMIDLIST *Location, REFIID Interface, void **Folder);
    VOID TakeKey(HKEY Key) { m_Key = Key; }

    /* The folder around this one, its location, and which of its items this one is */
    HRESULT GetFolderAround(LPITEMIDLIST *Location, LPITEMIDLIST *Item, IShellFolder **Folder);
    VOID AskForOrder(CShellMenuBand *Band);

private:
    HRESULT FindItems(CShellMenuBand *Band, HWND Window, CEntryList<CFolderEntry> *Items);

    CComPtr<IShellFolder> m_Folder;
    CComPtr<IShellFolder> m_Around;
    CComHeapPtr<ITEMIDLIST> m_Location;
    HKEY m_Key;
};
