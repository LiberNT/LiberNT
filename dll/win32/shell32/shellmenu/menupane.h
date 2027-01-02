/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window with the entries of one source
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include "menusource.h"

class CMenuLook;

/* wParam is the place of an entry in the menu. Its own menu opens when that of another one is gone */
#define WM_OPEN_ENTRY (WM_APP + 0x100)

/* Runs while the mouse stays at an entry */
#define HOVER_TIMER 0x20

/*
 * A button bar that holds the entries but leaves it to the menu to draw them and to follow the mouse. A source that can have more entries
 * than the screen has room for stands in a window that scrolls.
 */
class CMenuPane
{
public:
    /* The pane owns the source */
    CMenuPane(CShellMenuBand *Band, CMenuSource *Source);
    ~CMenuPane();

    CMenuSource *Source() const { return m_Source; }
    HWND Window() const { return m_Window; }
    BOOL HasWindow(HWND Window) const { return Window && (Window == m_Window || Window == m_Scroller); }

    /* Gives a window without entries. The one that is in the same place already stays */
    HRESULT Open(HWND Parent, BOOL Rows);
    VOID TearDown();
    VOID Show(BOOL Visible);
    VOID Place(LONG Left, LONG Top, LONG Width, LONG Height);

    HRESULT Fill();
    VOID Clear();
    VOID Replace(INT Index, CMenuEntry *Entry);
    VOID TakeLook();

    INT Count() const { return m_Entries.Count(); }
    CMenuEntry *operator[](INT Index) const { return m_Entries[Index]; }
    INT Find(const CMenuEntry *Entry) const { return m_Entries.Find(Entry); }
    CMenuEntry *EntryAt(POINT Point) const;
    BOOL GetPlace(const CMenuEntry *Entry, RECT *Screen) const;
    SIZE Size() const { return m_Size; }

    VOID ShowMark(const CMenuEntry *Entry);
    VOID ShowOpen(const CMenuEntry *Entry, BOOL Open);
    VOID Redraw();
    LRESULT OnNotify(NMHDR *Header);

private:
    static LRESULT CALLBACK Procedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR Context);
    LRESULT OnMessage(UINT Message, WPARAM wParam, LPARAM lParam);
    LRESULT Draw(const NMCUSTOMDRAW *Stage) const;
    VOID DrawLines(HDC Target) const;
    TBBUTTON ButtonOf(const CMenuEntry *Entry) const;
    VOID Measure();
    VOID SetRows(LONG Width);

    CShellMenuBand *m_Band;
    CMenuSource *m_Source;
    BOOL m_Rows;
    HWND m_Scroller;
    HWND m_Window;
    CEntryList<CMenuEntry> m_Entries;
    SIZE m_Size;
};
