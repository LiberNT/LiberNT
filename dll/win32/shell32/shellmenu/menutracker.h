/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bring the keys and the mouse of a thread to its open menus
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

class CShellMenuBand;

/*
 * The menus of the shell are windows without the focus, and the message loop is that of the program. While one is open, what the loop
 * fetches goes to the menu below the mouse or, for a key, to the one that opened last. A menu bar keeps the keys when its menu is closed
 * with Escape, until the user does something else. Every thread has menus of its own.
 */
class CMenuTracker
{
public:
    static VOID ExpectMenu(CShellMenuBand *Opener);
    static VOID MenuOpened(CShellMenuBand *Menu);
    static VOID MenuClosed(CShellMenuBand *Menu);

    /* Shows a menu of the system, without an opener if it is a context menu, and gives its command. The menus around it can stay after it */
    static UINT RunSystemMenu(CShellMenuBand *Opener, HMENU Menu, UINT Flags, POINT Place, HWND Owner, TPMPARAMS *Around, BOOL *OthersStay);
    static BOOL IsInSystemMenu();
    static VOID EndSystemMenu(HWND Owner);
    static VOID OpenWhenFree(CShellMenuBand *Band, CMenuEntry *Entry);

    static VOID BarEntered(CShellMenuBand *Bar);
    static VOID BarLeft(CShellMenuBand *Bar);
    static VOID EndBar();
    static BOOL IsActive(CShellMenuBand *Band);
    static HRESULT TakeKey(CShellMenuBand *Band, MSG *Message);
    static VOID CloseAll(CShellMenuBand *Band);

private:
    CMenuTracker();

    static CMenuTracker *OfThread(BOOL Create);
    static LRESULT CALLBACK MessageHook(INT Code, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK SystemMenuHook(INT Code, WPARAM wParam, LPARAM lParam);

    static VOID SystemMenuOpened(CShellMenuBand *Opener, HMENU Menu);
    static BOOL SystemMenuClosed();
    static VOID SetHook(HHOOK *Hook, INT Kind, HOOKPROC Procedure, BOOL Wanted);
    VOID Update();
    VOID OnKey(MSG *Message);
    VOID OnMouse(MSG *Message);
    BOOL OnSystemMenu(const MSG *Message);
    CShellMenuBand *FindMenu(HWND Window);
    CShellMenuBand *GetInnermost() { return m_Menus.GetSize() ? m_Menus[m_Menus.GetSize() - 1] : m_Bar; }
    BOOL IsBarInFront();
    BOOL HasMouse() const;

    /* From the first menu to the innermost one. A menu says when it goes, so there are no references to it */
    CSimpleArray<CShellMenuBand *> m_Menus;
    CShellMenuBand *m_BelowMouse;

    /* The menu bar that has the keys, with an open menu or without one */
    CShellMenuBand *m_Bar;
    CComPtr<CShellMenuBand> m_Opener;

    /* A menu of the system, which has a loop of its own. What opens next waits for the end of that loop */
    CComPtr<CShellMenuBand> m_SystemMenuOpener;
    HMENU m_SystemMenu;
    BOOL m_OnlyOneCloses;
    CComPtr<CShellMenuBand> m_NextBand;
    CComPtr<CMenuEntry> m_NextEntry;

    HHOOK m_MessageHook;
    HHOOK m_SystemMenuHook;
    HWND m_MouseWindow;
    POINT m_Mouse;
    UINT m_Busy;
};
