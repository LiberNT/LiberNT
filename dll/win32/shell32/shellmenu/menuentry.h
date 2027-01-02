/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One entry of a menu
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

class CShellMenuBand;

/* An entry belongs to the thread of its menu. It lives on while it runs, even if the menu is gone by then */
class CMenuEntry
{
public:
    VOID AddRef() { m_References++; }
    VOID Release();

    UINT Number() const { return m_Number; }
    LPCWSTR Text() const { return m_Text.m_pData ? m_Text.m_pData : L""; }
    INT Image() const { return m_Image; }
    WCHAR Letter() const { return m_Letter; }
    BOOL HasSigns() const { return m_HasSigns; }
    BOOL IsHidden() const { return (m_ItemFlags & SMIF_HIDDEN) != 0; }
    BOOL IsNew() const { return (m_ItemFlags & SMIF_NEW) != 0; }
    BOOL IsChecked() const { return (m_ItemFlags & SMIF_CHECKED) != 0; }
    BOOL HasMenu() const { return (m_ItemFlags & SMIF_SUBMENU) != 0; }
    BOOL CanChoose() const { return !IsLine() && !(m_ItemFlags & SMIF_DISABLED); }

    virtual BOOL IsLine() const { return FALSE; }
    virtual BOOL TakesClicks() const { return TRUE; }

    /* A menu of the system that opens instead of one of the shell */
    virtual HMENU SystemMenu() const { return NULL; }

    /* Names the entry in a call to the owner of the menu */
    virtual VOID Describe(SMDATA *About) const {}
    virtual HRESULT GetContextMenu(CShellMenuBand *Band, HWND Window, IContextMenu **Menu) { return S_FALSE; }
    virtual VOID Run(CShellMenuBand *Band) {}

    /* The owner hears where the user is, and through which entries the way to the one that runs went */
    virtual VOID OnMark(CShellMenuBand *Band) {}
    virtual VOID OnChosen(CShellMenuBand *Band) {}

    /* The menu below the entry stays with it once it was open */
    HRESULT GetMenu(CShellMenuBand *Band, IShellMenu **Menu);

protected:
    CMenuEntry(UINT Number) : m_References(0), m_Number(Number), m_Image(-1), m_ItemFlags(0), m_Letter(UNICODE_NULL), m_HasSigns(FALSE) {}
    virtual ~CMenuEntry() {}

    virtual HRESULT CreateMenu(CShellMenuBand *Band, IShellMenu **Menu) { return E_NOTIMPL; }

    DWORD Flags() const { return m_ItemFlags; }
    VOID SetNumber(UINT Number) { m_Number = Number; }
    VOID SetLook(INT Image, DWORD Flags);
    VOID TakeText(CComHeapPtr<WCHAR> &Text, BOOL HasSigns);

private:
    LONG m_References;
    UINT m_Number;
    CComHeapPtr<WCHAR> m_Text;
    INT m_Image;
    DWORD m_ItemFlags;
    WCHAR m_Letter;
    BOOL m_HasSigns;
    CComPtr<IShellMenu> m_Menu;
};

WCHAR UpperLetter(WCHAR Letter);

/* Entries from the first to the last. The list holds them */
template<class ENTRY> class CEntryList
{
public:
    CEntryList() {}
    ~CEntryList() { RemoveAll(); }

    INT Count() const { return m_Entries.GetSize(); }
    ENTRY *operator[](INT Index) const { return m_Entries[Index]; }

    INT Find(const CMenuEntry *Entry) const
    {
        INT Index = Count();

        while (Index-- > 0 && m_Entries[Index] != Entry)
            continue;
        return Index;
    }

    BOOL Insert(INT Index, ENTRY *Entry)
    {
        if (!m_Entries.Add(Entry))
            return FALSE;
        Entry->AddRef();
        for (INT i = Count() - 1; i > Index; i--)
            m_Entries[i] = m_Entries[i - 1];
        m_Entries[Index] = Entry;
        return TRUE;
    }

    VOID Remove(INT Index)
    {
        ENTRY *Entry = m_Entries[Index];

        m_Entries.RemoveAt(Index);
        Entry->Release();
    }

    VOID RemoveAll()
    {
        while (Count())
            Remove(Count() - 1);
    }

private:
    CEntryList(const CEntryList &);
    CEntryList &operator=(const CEntryList &);

    CSimpleArray<ENTRY *> m_Entries;
};
