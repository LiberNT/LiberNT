/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the mouse, the keys and the menus around do to a menu
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include "menuband.h"
#include "menutracker.h"

/* THE ENTRIES ****************************************************************/

INT CShellMenuBand::CountEntries() const
{
    INT Count = 0;

    for (INT i = 0; i < m_Panes.GetSize(); i++)
        Count += m_Panes[i]->Count();
    return Count;
}

CMenuEntry *CShellMenuBand::EntryOf(INT Index) const
{
    for (INT i = 0; Index >= 0 && i < m_Panes.GetSize(); i++)
    {
        if (Index < m_Panes[i]->Count())
            return (*m_Panes[i])[Index];
        Index -= m_Panes[i]->Count();
    }
    return NULL;
}

INT CShellMenuBand::IndexOf(const CMenuEntry *Entry) const
{
    INT First = 0, Index;

    for (INT i = 0; Entry && i < m_Panes.GetSize(); i++)
    {
        Index = m_Panes[i]->Find(Entry);
        if (Index >= 0)
            return First + Index;
        First += m_Panes[i]->Count();
    }
    return -1;
}

/* The first entry that the keys can reach, among Count places from Index on. After the last place comes the first one */
CMenuEntry *CShellMenuBand::FindChoice(INT Index, INT Step, INT Count) const
{
    const INT All = CountEntries();

    for (; Count > 0; Count--, Index += Step)
    {
        CMenuEntry *Entry = EntryOf((Index + All) % All);

        if (Entry->CanChoose() && !Entry->IsHidden())
            return Entry;
    }
    return NULL;
}

/* THE MARK *******************************************************************/

/* A grey entry can have the mark as well, but does not show it. FALSE says that nothing changed */
BOOL CShellMenuBand::SetMark(CMenuEntry *Entry)
{
    CComPtr<CShellMenuBand> Opener = m_Opener;
    CComPtr<IMenuPopup> Around = m_Around;
    CComPtr<CMenuEntry> Marked = Entry;

    if (m_Mark == Entry)
        return FALSE;
    StopTimer();
    m_Mark = Entry;
    for (INT i = 0; i < m_Panes.GetSize(); i++)
    {
        m_Panes[i]->ShowMark(Entry);
        /* Without a mark, the entry with the open menu is the one that stands out */
        if (m_Open)
            m_Panes[i]->Redraw();
    }
    if (!Entry)
        return TRUE;
    if (Opener)
        Opener->ReturnMark();
    Marked->OnMark(this);
    if (Around)
        Around->OnSelect(MPOS_CHILDTRACKING);
    return TRUE;
}

/* The user is in the menu of this entry, whatever the mouse touched on the way there */
VOID CShellMenuBand::ReturnMark()
{
    if (IsVertical() && m_Open)
        SetMark(m_Open);
}

/* A menu bar with an open menu opens that of the entry, once the one that is open has gone */
VOID CShellMenuBand::MarkByKey(CMenuEntry *Entry)
{
    if (IsVertical() || !m_OpensNext)
        SetMark(Entry);
    else if (m_Mark != Entry)
        OpenLater(Entry);
}

/* An index from the start, or a negative one for the last entry. -1 takes the mark away */
VOID CShellMenuBand::MarkByIndex(INT Index)
{
    const INT Count = CountEntries();
    CMenuEntry *Entry = NULL;

    if (Index >= 0)
        Entry = FindChoice(Index, 1, Count - Index);
    else if (Index != -1)
        Entry = FindChoice(Count - 1, -1, Count);
    if (Entry)
        MarkByKey(Entry);
    else if (Index == -1)
        SetMark(NULL);
}

/* From a grey entry below the mouse, the keys start at the end like without a mark */
BOOL CShellMenuBand::MoveMark(INT Step)
{
    const INT Count = CountEntries(), Mark = m_Mark && m_Mark->CanChoose() ? IndexOf(m_Mark) : -1;
    CMenuEntry *Entry = FindChoice(Mark >= 0 ? Mark + Step : Step > 0 ? 0 : Count - 1, Step, Count);

    if (Entry)
        MarkByKey(Entry);
    return Entry != NULL;
}

/* FALSE says that no timer ran */
BOOL CShellMenuBand::StopTimer()
{
    const HWND Window = m_TimerWindow;

    m_TimerWindow = NULL;
    return Window && KillTimer(Window, HOVER_TIMER);
}

/* THE MOUSE ******************************************************************/

/* The mark follows the mouse at once. The menu below the entry waits a while in a menu, and not at all in a menu bar with an open one */
VOID CShellMenuBand::OnMouseAt(CMenuPane *Pane, CMenuEntry *Entry)
{
    UINT Delay = 0;

    if (!Entry)
    {
        /* On a line of a menu everything stays as it is. A menu of the system takes the mouse away, but the user is still at its entry */
        if (!IsVertical() && !CMenuTracker::IsInSystemMenu() && PaneOfEntry(m_Mark) == Pane)
            SetMark(NULL);
        return;
    }
    m_OpensNext = HasOpenMenu();
    if (!SetMark(Entry))
        return;
    if (!IsVertical())
    {
        if (m_OpensNext)
            OpenMark();
        return;
    }
    SystemParametersInfoW(SPI_GETMENUSHOWDELAY, 0, &Delay, 0);
    if (SetTimer(Pane->Window(), HOVER_TIMER, Delay, NULL))
        m_TimerWindow = Pane->Window();
}

VOID CShellMenuBand::OnTimer()
{
    if (StopTimer() && m_Mark)
        OpenMark();
}

/* A menu opens when the button goes down, except when the same press has just closed it */
VOID CShellMenuBand::OnPress(CMenuEntry *Entry, BOOL Left)
{
    const BOOL Opens = Left && !m_PressCloses;

    m_PressCloses = FALSE;
    m_Pressed = Entry && Entry->CanChoose() ? Entry : NULL;
    if (m_Pressed && Opens)
        OpenEntry(Entry, FALSE);
}

/* Everything else happens when the button comes up, if it is still at the same entry */
VOID CShellMenuBand::OnClick(CMenuEntry *Entry)
{
    CComPtr<CMenuEntry> Pressed;

    Pressed.Attach(m_Pressed.Detach());
    if (!Entry || Entry != Pressed || !Entry->TakesClicks())
        return;
    if (Entry->HasMenu() && !IsVertical())
        return;
    SetMark(Entry);
    if (Entry->HasMenu())
        OpenEntry(Entry, FALSE);
    else
        RunMark();
}

/* THE KEYS *******************************************************************/

BOOL CShellMenuBand::TakeKey(UINT Key)
{
    const UINT Next = IsVertical() ? VK_DOWN : VK_RIGHT, Last = IsVertical() ? VK_UP : VK_LEFT;

    if (Key == Next || Key == Last)
        return MoveMark(Key == Next ? 1 : -1);
    switch (Key)
    {
        case VK_RETURN:
            return RunMark();
        case VK_UP:
        case VK_DOWN:
            return m_Mark && OpenEntry(m_Mark, TRUE);
        case VK_LEFT:
            return GoLeft();
        case VK_RIGHT:
            return GoRight();
    }
    return FALSE;
}

/* TODO: ask the owner first which entry the letter is for */
/* The only entry with the letter is chosen at once. Several are marked one after the other */
BOOL CShellMenuBand::TakeLetter(WCHAR Typed)
{
    const WCHAR Letter = UpperLetter(Typed);
    const INT Count = CountEntries(), Mark = IndexOf(m_Mark);
    CComPtr<IMenuPopup> Around = m_Around;
    CMenuEntry *First = NULL;
    INT Found = 0;

    for (INT i = 1; i <= Count; i++)
    {
        CMenuEntry *Entry = EntryOf((Mark + i) % Count);

        if (!Entry->CanChoose() || !Letter || Entry->Letter() != Letter)
            continue;
        First = First ? First : Entry;
        Found++;
    }
    if (!First)
        return FALSE;
    /* The windows around the menu hear about a letter even if the mark was there before */
    if (!SetMark(First) && Around)
        Around->OnSelect(MPOS_CHILDTRACKING);
    if (Found == 1)
        RunMark();
    return TRUE;
}

/* Out of the menu that is open below the entry, or to the one on the left. That is the one that this menu came from, or its neighbour in a menu bar */
BOOL CShellMenuBand::GoLeft()
{
    CComPtr<CShellMenuBand> Opener = m_Opener;
    CComPtr<IMenuPopup> Around = m_Around;

    if (m_Open)
    {
        CloseOpenMenu();
        return TRUE;
    }
    if (Opener && !Opener->IsVertical())
        return Opener->MoveMark(-1);
    /* The first menu stays, and the window that it came from can do something else */
    if (Around)
        Around->OnSelect(Opener ? MPOS_CANCELLEVEL : MPOS_SELECTLEFT);
    return TRUE;
}

/* Into the menu below the entry, or from the last menu on to the neighbour in the menu bar */
BOOL CShellMenuBand::GoRight()
{
    CComPtr<CShellMenuBand> First = this;
    CComPtr<IMenuPopup> Around = m_Around;

    if (m_Mark && m_Mark != m_Open && m_Mark->CanChoose() && m_Mark->HasMenu())
    {
        OpenEntry(m_Mark, TRUE);
        return TRUE;
    }
    while (First->IsVertical() && First->m_Opener)
        First = First->m_Opener;
    if (!First->IsVertical())
        return First->MoveMark(1);
    if (Around)
        Around->OnSelect(MPOS_SELECTRIGHT);
    return TRUE;
}

/* Without a mark there is nothing to do, and the menu stays open. An entry with a menu opens it */
BOOL CShellMenuBand::RunMark()
{
    CComPtr<CShellMenuBand> Self = this;
    CComPtr<CMenuEntry> Entry = m_Mark;
    CComPtr<IMenuPopup> Around = m_Around;
    CEntryList<CShellMenuBand> Menus;
    CEntryList<CMenuEntry> Way;

    if (!Entry || !Entry->CanChoose())
        return FALSE;
    if (Entry->HasMenu())
    {
        OpenEntry(Entry, TRUE);
        return TRUE;
    }
    for (CShellMenuBand *Menu = this; Menu; Menu = Menu->m_Opener)
    {
        if (!Menus.Insert(Menus.Count(), Menu) || !Way.Insert(Way.Count(), Menu == this ? Entry.p : Menu->m_Open.p))
            break;
    }
    /* All menus close before the entry starts */
    StopTimer();
    CMenuTracker::EndBar();
    if (Around)
        Around->OnSelect(MPOS_EXECUTE);
    for (INT i = 0; i < Way.Count(); i++)
        Way[i]->OnChosen(Menus[i]);
    Entry->Run(this);
    return TRUE;
}

/* The user is through with this menu, or with all of them */
VOID CShellMenuBand::Cancel(BOOL All)
{
    CComPtr<IMenuPopup> Around = m_Around;

    if (All)
        CMenuTracker::EndBar();
    if (Around)
        Around->OnSelect(All ? MPOS_FULLCANCEL : MPOS_CANCELLEVEL);
}

/* THE MENUS AROUND ***********************************************************/

/* From the windows around this menu and around the one that it opened */
STDMETHODIMP CShellMenuBand::OnSelect(DWORD Type)
{
    /* What the menu below gets to hear, and whether the one around this one gets to hear it as well */
    static const struct { BYTE Type, TellsBelow, Below, TellsAround; } Rules[] =
    {
        { MPOS_EXECUTE,       TRUE,  MPOS_EXECUTE,     TRUE },
        { MPOS_FULLCANCEL,    TRUE,  MPOS_FULLCANCEL,  TRUE },
        { MPOS_CANCELLEVEL,   TRUE,  MPOS_CANCELLEVEL, FALSE },
        { MPOS_SELECTLEFT,    TRUE,  MPOS_CANCELLEVEL, TRUE },
        { MPOS_SELECTRIGHT,   FALSE, 0,                TRUE },
        { MPOS_CHILDTRACKING, FALSE, 0,                TRUE },
    };
    CComPtr<CShellMenuBand> Self = this;
    CComPtr<IMenuPopup> Below = m_Below;
    CComPtr<IMenuPopup> Around = m_Around;

    for (UINT i = 0; i < _countof(Rules); i++)
    {
        if (Rules[i].Type != Type)
            continue;
        if (Below && Rules[i].TellsBelow)
            Below->OnSelect(Rules[i].Below);
        if (Around && Rules[i].TellsAround)
            Around->OnSelect(Type);
    }
    if (Type == MPOS_CANCELLEVEL)
        SetMark(NULL);
    return S_OK;
}

STDMETHODIMP CShellMenuBand::UIActivateIO(BOOL Activate, MSG *Message)
{
    CComPtr<IMenuPopup> Around = m_Around;

    if (Around)
        Around->SetSubMenu(this, Activate);
    if (Activate && !FindFrameWindow(SID_SMenuPopup))
        FindFrameWindow(SID_STopLevelBrowser);
    if (IsVertical())
        return S_FALSE;
    if (Activate)
    {
        CMenuTracker::BarEntered(this);
        return S_FALSE;
    }
    CloseOpenMenu();
    LeaveBar();
    return S_FALSE;
}

/* From now on the keys are for the bar */
VOID CShellMenuBand::EnterBar()
{
    if (!CMenuTracker::IsActive(this))
        UIActivateIO(TRUE, NULL);
}

VOID CShellMenuBand::LeaveBar()
{
    CMenuTracker::BarLeft(this);
    SetMark(NULL);
}

STDMETHODIMP CShellMenuBand::HasFocusIO()
{
    return HasOpenMenu() || (!IsVertical() && CMenuTracker::IsActive(this)) ? S_OK : S_FALSE;
}

STDMETHODIMP CShellMenuBand::IsMenuMessage(MSG *Message)
{
    return CMenuTracker::TakeKey(this, Message);
}

/* No menu stays open when its window goes to the back */
STDMETHODIMP CShellMenuBand::TranslateMenuMessage(MSG *Message, LRESULT *Result)
{
    if (Message->message == WM_SYSCHAR && CMenuTracker::TakeKey(this, Message) == S_OK)
        return S_OK;
    if (Message->message == WM_ACTIVATE && LOWORD(Message->wParam) == WA_INACTIVE)
        CMenuTracker::CloseAll(this);
    return S_FALSE;
}
