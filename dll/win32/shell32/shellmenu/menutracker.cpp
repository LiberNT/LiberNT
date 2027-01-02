/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bring the keys and the mouse of a thread to its open menus
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include <new>
#include "menuband.h"
#include "menutracker.h"

static INIT_ONCE SlotOnce = INIT_ONCE_STATIC_INIT;
static DWORD Slot = TLS_OUT_OF_INDEXES;

static BOOL CALLBACK AllocateSlot(PINIT_ONCE Once, PVOID Parameter, PVOID *Context)
{
    Slot = TlsAlloc();
    return Slot != TLS_OUT_OF_INDEXES;
}

static BOOL IsPress(UINT Message)
{
    switch (Message)
    {
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDBLCLK:
        case WM_NCLBUTTONDOWN:
        case WM_NCRBUTTONDOWN:
        case WM_NCMBUTTONDOWN:
            return TRUE;
    }
    return FALSE;
}

/* As if nobody had captured the mouse */
static VOID SendToWindow(MSG *Message, HWND Window)
{
    const LPARAM Screen = MAKELPARAM(Message->pt.x, Message->pt.y);
    const LRESULT Part = SendMessageW(Window, WM_NCHITTEST, 0, Screen);
    const BOOL Client = Message->message >= WM_MOUSEFIRST;
    const UINT Action = Message->message - (Client ? WM_MOUSEMOVE : WM_NCMOUSEMOVE);
    POINT Point = Message->pt;

    Message->hwnd = Window;
    if (Part == HTCLIENT)
    {
        ScreenToClient(Window, &Point);
        Message->message = WM_MOUSEMOVE + Action;
        Message->lParam = MAKELPARAM(Point.x, Point.y);
        return;
    }
    Message->message = WM_NCMOUSEMOVE + Action;
    Message->wParam = Part;
    Message->lParam = Screen;
}

static INT FindLit(HMENU Menu)
{
    for (INT i = GetMenuItemCount(Menu) - 1; i >= 0; i--)
    {
        /* With a menu below it, the state has the number of its entries in the high byte */
        if (GetMenuState(Menu, i, MF_BYPOSITION) & MF_HILITE)
            return i;
    }
    return -1;
}

/* Whether another menu belongs to the entry of a menu of the system that the user is at, as far down as menus are open */
static BOOL LeadsFurther(HMENU Menu)
{
    HMENU Below = NULL;

    for (INT Lit = FindLit(Menu); Lit >= 0; Lit = FindLit(Below))
    {
        Below = GetSubMenu(Below ? Below : Menu, Lit);
        if (!Below)
            return FALSE;
    }
    return Below != NULL;
}

static BOOL CALLBACK CountSystemMenus(HWND Window, LPARAM Count)
{
    WCHAR Class[8];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpiW(Class, L"#32768"))
        ++*reinterpret_cast<INT *>(Count);
    return TRUE;
}

CMenuTracker::CMenuTracker() :
    m_BelowMouse(NULL), m_Bar(NULL), m_SystemMenu(NULL), m_OnlyOneCloses(FALSE), m_MessageHook(NULL), m_SystemMenuHook(NULL), m_MouseWindow(NULL),
    m_Mouse(), m_Busy(0)
{
}

CMenuTracker *CMenuTracker::OfThread(BOOL Create)
{
    CMenuTracker *Tracker;

    if (!InitOnceExecuteOnce(&SlotOnce, AllocateSlot, NULL, NULL))
        return NULL;
    Tracker = static_cast<CMenuTracker *>(TlsGetValue(Slot));
    if (!Tracker && Create)
    {
        Tracker = new (std::nothrow) CMenuTracker();
        /* A tracker that the thread does not find again could never see the end of a menu */
        if (Tracker && !TlsSetValue(Slot, Tracker))
        {
            delete Tracker;
            return NULL;
        }
    }
    return Tracker;
}

VOID CMenuTracker::SetHook(HHOOK *Hook, INT Kind, HOOKPROC Procedure, BOOL Wanted)
{
    if (Wanted && !*Hook)
        *Hook = SetWindowsHookExW(Kind, Procedure, NULL, GetCurrentThreadId());
    if (!Wanted && *Hook)
    {
        UnhookWindowsHookEx(*Hook);
        *Hook = NULL;
    }
}

/* After every change. The last menu that closes takes the tracker with it */
VOID CMenuTracker::Update()
{
    const BOOL Open = m_Menus.GetSize() != 0;

    SetHook(&m_MessageHook, WH_GETMESSAGE, MessageHook, Open || (m_Bar && !m_SystemMenu));
    SetHook(&m_SystemMenuHook, WH_MSGFILTER, SystemMenuHook, m_SystemMenuOpener.p != NULL);
    if (Open && !m_SystemMenu && !GetCapture())
    {
        m_MouseWindow = GetAncestor(m_Menus[0]->SiteWindow(), GA_ROOT);
        SetCapture(m_MouseWindow);
    }
    if (!Open)
    {
        m_BelowMouse = NULL;
        if (m_MouseWindow && HasMouse())
            ReleaseCapture();
        m_MouseWindow = NULL;
    }
    if (!Open && !m_Bar && !m_SystemMenu && !m_Opener && !m_Busy)
    {
        TlsSetValue(Slot, NULL);
        delete this;
    }
}

/* Names the menu or the menu bar from which the next menu opens. NULL after that */
VOID CMenuTracker::ExpectMenu(CShellMenuBand *Opener)
{
    CMenuTracker *Tracker = OfThread(Opener != NULL);

    if (!Tracker)
        return;
    Tracker->m_Opener = Opener;
    Tracker->Update();
}

VOID CMenuTracker::MenuOpened(CShellMenuBand *Menu)
{
    CMenuTracker *Tracker = OfThread(TRUE);

    if (!Tracker)
        return;
    Menu->SetOpener(Tracker->m_Opener);
    if (!Tracker->m_Menus.GetSize() && Tracker->m_Opener && !Tracker->m_Opener->IsVertical())
        Tracker->m_Bar = Tracker->m_Opener;
    Tracker->m_Opener.Release();
    Tracker->m_Menus.Add(Menu);
    /* A menu that opens below the mouse marks nothing until the mouse moves */
    GetCursorPos(&Tracker->m_Mouse);
    Tracker->Update();
}

VOID CMenuTracker::MenuClosed(CShellMenuBand *Menu)
{
    CMenuTracker *Tracker = OfThread(FALSE);
    INT Index = 0;

    if (!Tracker)
        return;
    while (Index < Tracker->m_Menus.GetSize() && Tracker->m_Menus[Index] != Menu)
        Index++;
    while (Tracker->m_Menus.GetSize() > Index)
    {
        if (Tracker->m_BelowMouse == Tracker->GetInnermost())
            Tracker->m_BelowMouse = NULL;
        Tracker->m_Menus.RemoveAt(Tracker->m_Menus.GetSize() - 1);
    }
    Tracker->Update();
}

VOID CMenuTracker::BarEntered(CShellMenuBand *Bar)
{
    CMenuTracker *Tracker = OfThread(TRUE);

    if (!Tracker)
        return;
    Tracker->m_Bar = Bar;
    Tracker->Update();
}

VOID CMenuTracker::BarLeft(CShellMenuBand *Bar)
{
    CMenuTracker *Tracker = OfThread(FALSE);

    if (!Tracker || Tracker->m_Bar != Bar)
        return;
    if (Tracker->m_BelowMouse == Bar)
        Tracker->m_BelowMouse = NULL;
    Tracker->m_Bar = NULL;
    Tracker->Update();
}

/* The user is through with all menus */
VOID CMenuTracker::EndBar()
{
    CMenuTracker *Tracker = OfThread(FALSE);
    CComPtr<CShellMenuBand> Bar = Tracker ? Tracker->m_Bar : NULL;

    if (Bar)
        Bar->LeaveBar();
}

BOOL CMenuTracker::IsActive(CShellMenuBand *Band)
{
    CMenuTracker *Tracker = OfThread(FALSE);

    return Tracker && (Tracker->m_Bar == Band || Tracker->m_Menus.Find(Band) >= 0);
}

/* Everything that belongs to the band, which can be any of the open menus or the bar */
VOID CMenuTracker::CloseAll(CShellMenuBand *Band)
{
    if (IsActive(Band))
        OfThread(FALSE)->GetInnermost()->Cancel(TRUE);
}

VOID CMenuTracker::SystemMenuOpened(CShellMenuBand *Opener, HMENU Menu)
{
    CMenuTracker *Tracker = OfThread(TRUE);

    if (!Tracker)
        return;
    Tracker->m_SystemMenuOpener = Opener;
    Tracker->m_SystemMenu = Menu;
    Tracker->m_OnlyOneCloses = FALSE;
    GetCursorPos(&Tracker->m_Mouse);
    Tracker->Update();
}

BOOL CMenuTracker::SystemMenuClosed()
{
    CMenuTracker *Tracker = OfThread(FALSE);
    CComPtr<CShellMenuBand> Next;
    CComPtr<CMenuEntry> Entry;
    BOOL OthersStay;

    if (!Tracker)
        return FALSE;
    OthersStay = Tracker->m_OnlyOneCloses;
    Next.Attach(Tracker->m_NextBand.Detach());
    Entry.Attach(Tracker->m_NextEntry.Detach());
    if (!Next && Tracker->m_Bar == Tracker->m_SystemMenuOpener.p)
        Tracker->m_Bar = NULL;
    Tracker->m_SystemMenuOpener.Release();
    Tracker->m_SystemMenu = NULL;
    Tracker->Update();
    if (Next)
        Next->PostOpen(Entry);
    return OthersStay;
}

UINT CMenuTracker::RunSystemMenu(CShellMenuBand *Opener, HMENU Menu, UINT Flags, POINT Place, HWND Owner, TPMPARAMS *Around, BOOL *OthersStay)
{
    UINT Command;
    BOOL Stay;

    SystemMenuOpened(Opener, Menu);
    Command = TrackPopupMenuEx(Menu, Flags, Place.x, Place.y, Owner, Around);
    Stay = SystemMenuClosed();
    if (OthersStay)
        *OthersStay = Stay;
    return Command;
}

BOOL CMenuTracker::IsInSystemMenu()
{
    CMenuTracker *Tracker = OfThread(FALSE);

    return Tracker && Tracker->m_SystemMenu;
}

/* The loop of the menu only comes to its end after this */
VOID CMenuTracker::EndSystemMenu(HWND Owner)
{
    CMenuTracker *Tracker = OfThread(FALSE);

    if (Tracker)
        Tracker->m_OnlyOneCloses = TRUE;
    SendMessageW(Owner, WM_CANCELMODE, 0, 0);
}

VOID CMenuTracker::OpenWhenFree(CShellMenuBand *Band, CMenuEntry *Entry)
{
    CMenuTracker *Tracker = OfThread(FALSE);

    if (!Tracker || !Tracker->m_SystemMenu)
    {
        Band->PostOpen(Entry);
        return;
    }
    Tracker->m_NextBand = Band;
    Tracker->m_NextEntry = Entry;
}

CShellMenuBand *CMenuTracker::FindMenu(HWND Window)
{
    for (INT i = m_Menus.GetSize(); i-- > 0;)
    {
        if (m_Menus[i]->IsWindowOwner(Window) == S_OK)
            return m_Menus[i];
    }
    return m_Bar && m_Bar->IsWindowOwner(Window) == S_OK ? m_Bar : NULL;
}

/* The keys of another window are not for the bar */
BOOL CMenuTracker::IsBarInFront()
{
    HWND Window;

    return SUCCEEDED(m_Bar->GetWindow(&Window)) && GetAncestor(Window, GA_ROOT) == GetForegroundWindow();
}

/* Another window that has the mouse for itself, like a button that is down, keeps it */
BOOL CMenuTracker::HasMouse() const
{
    const HWND Owner = GetCapture();

    return !Owner || Owner == m_MouseWindow;
}

VOID CMenuTracker::OnKey(MSG *Message)
{
    CComPtr<CShellMenuBand> Menu = GetInnermost();
    const BOOL Down = Message->message == WM_KEYDOWN || Message->message == WM_SYSKEYDOWN, IsBar = !m_Menus.GetSize();
    HWND Window;

    if (IsBar && !IsBarInFront())
    {
        Menu->LeaveBar();
    }
    else if (Down && (Message->wParam == VK_ESCAPE || Message->wParam == VK_MENU))
    {
        Message->message = WM_NULL;
        Menu->Cancel(Message->wParam == VK_MENU);
        if (IsBar)
            Menu->LeaveBar();
    }
    else if (SUCCEEDED(Menu->GetWindow(&Window)) && Window)
    {
        Message->hwnd = Window;
    }
}

VOID CMenuTracker::OnMouse(MSG *Message)
{
    const HWND Window = WindowFromPoint(Message->pt);
    CComPtr<CShellMenuBand> Menu = FindMenu(Window);

    if (!m_Menus.GetSize())
    {
        if (IsPress(Message->message) && !Menu)
            CComPtr<CShellMenuBand>(m_Bar)->LeaveBar();
        return;
    }
    if (!HasMouse())
        return;
    if (Message->message == WM_MOUSEMOVE || Message->message == WM_NCMOUSEMOVE)
    {
        /* Windows that come and go below the mouse send this as well */
        if (Message->pt.x == m_Mouse.x && Message->pt.y == m_Mouse.y)
        {
            Message->message = WM_NULL;
            return;
        }
        m_Mouse = Message->pt;
        /* On the way to another menu the mark stays, and so does that of an entry whose menu is open */
        if (m_BelowMouse && !Menu && !m_BelowMouse->HasOpenMenu())
            m_BelowMouse->LoseMark();
        m_BelowMouse = Menu;
    }
    else if (IsPress(Message->message) && (!Menu || !Menu->IsVertical()))
    {
        /* In the menu bar this only closes the menu, and does not open it again */
        if (Menu)
        {
            Message->message = WM_NULL;
            Menu->CloseOpenMenu();
            return;
        }
        GetInnermost()->Cancel(TRUE);
        return;
    }
    if (Menu)
        SendToWindow(Message, Window);
}

LRESULT CALLBACK CMenuTracker::MessageHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    CMenuTracker *Tracker = OfThread(FALSE);
    MSG *Message = reinterpret_cast<MSG *>(lParam);

    /* A loop that only looks at the message gets it again */
    if (Code == HC_ACTION && (wParam & PM_REMOVE) && Tracker && !Tracker->m_SystemMenu)
    {
        Tracker->m_Busy++;
        if (Message->message >= WM_KEYFIRST && Message->message <= WM_KEYLAST)
            Tracker->OnKey(Message);
        else if ((Message->message >= WM_MOUSEFIRST && Message->message <= WM_MBUTTONDBLCLK) ||
                 (Message->message >= WM_NCMOUSEMOVE && Message->message <= WM_NCMBUTTONDBLCLK))
            Tracker->OnMouse(Message);
        Tracker->m_Busy--;
        Tracker->Update();
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

/* The entries around a menu of the system still feel the mouse, and the arrow keys lead out of it. TRUE takes the message from the menu */
BOOL CMenuTracker::OnSystemMenu(const MSG *Message)
{
    CComPtr<CShellMenuBand> Opener = m_SystemMenuOpener;
    const HWND Window = WindowFromPoint(Message->pt);
    MSG Copy = *Message;
    INT Open = 0;

    if (Message->message == WM_KEYDOWN)
    {
        m_OnlyOneCloses = Message->wParam == VK_ESCAPE;
        if (Message->wParam == VK_LEFT)
            EnumThreadWindows(GetCurrentThreadId(), CountSystemMenus, reinterpret_cast<LPARAM>(&Open));
        if ((Message->wParam == VK_LEFT && Open < 2) || (Message->wParam == VK_RIGHT && !LeadsFurther(m_SystemMenu)))
            return Opener->TakeKey(static_cast<UINT>(Message->wParam));
    }
    else if (IsPress(Message->message))
    {
        m_OnlyOneCloses = FALSE;
        /* The press that ends the menu comes to the bar as well */
        if (!Opener->IsVertical() && Opener->IsWindowOwner(Window) == S_OK)
            Opener->ExpectClosingPress();
    }
    else if (Message->message == WM_MOUSEMOVE && (Message->pt.x != m_Mouse.x || Message->pt.y != m_Mouse.y))
    {
        m_Mouse = Message->pt;
        m_OnlyOneCloses = FALSE;
        if (!FindMenu(Window))
            return FALSE;
        SendToWindow(&Copy, Window);
        SendMessageW(Copy.hwnd, Copy.message, Copy.wParam, Copy.lParam);
        return m_OnlyOneCloses;
    }
    return FALSE;
}

LRESULT CALLBACK CMenuTracker::SystemMenuHook(INT Code, WPARAM wParam, LPARAM lParam)
{
    CMenuTracker *Tracker = OfThread(FALSE);

    if (Code == MSGF_MENU && Tracker && Tracker->m_SystemMenuOpener && Tracker->OnSystemMenu(reinterpret_cast<const MSG *>(lParam)))
        return TRUE;
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

/* For a loop that asks the menu before it translates and dispatches. The hook has already found the window for the keys */
HRESULT CMenuTracker::TakeKey(CShellMenuBand *Band, MSG *Message)
{
    const UINT Kind = Message->message;

    if (IsActive(Band) && !OfThread(FALSE)->m_SystemMenu)
    {
        /* Alt and F10 go on to the program */
        if (Kind < WM_KEYFIRST || Kind > WM_SYSCHAR || Kind == WM_DEADCHAR || Kind == WM_SYSKEYDOWN)
            return S_FALSE;
        TranslateMessage(Message);
        DispatchMessageW(Message);
        return S_OK;
    }
    /* The letter of an entry opens the menu bar, even if it did not have the keys before */
    return Kind == WM_SYSCHAR && !Band->IsVertical() && Band->TakeLetter(static_cast<WCHAR>(Message->wParam)) ? S_OK : E_FAIL;
}
