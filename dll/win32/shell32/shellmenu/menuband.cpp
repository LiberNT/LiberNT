/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a menu shows, where it stands and what its owner hears of it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include <new>
#include "menuband.h"
#include "menutracker.h"

/* The flags that say in which direction the entries of a menu go */
#define SMINIT_DIRECTION 0x70000000

/* Notifications to the owner that the headers do not name. The first one says that the menu is gone for good */
#define SMC_PRIVATE_2B 0x2B
#define SMC_PRIVATE_31 0x31
#define SMC_PRIVATE_38 0x38

/* The commands of the group CGID_MenuBand */
#define MENUBAND_SELECT 5
#define MENUBAND_NEW_CHILD 10
#define MENUBAND_ISVERTICAL 11
#define MENUBAND_ICONSIZE 16
#define MENUBAND_HASOPENMENU 19
#define MENUBAND_REFRESH 0x10000000

/* A menu bar is two pixels higher than its entries */
#define BAR_EDGES 2

/* The commands of the group CGID_MenuDeskBar, for the window around the menu */
#define AROUND_NEW_SIZE 2
#define AROUND_SHOWN 3
#define AROUND_FLAT_FRAME 4

CShellMenuBand::CShellMenuBand() :
    m_Traits(0), m_Self(), m_System(NULL), m_Folder(NULL), m_BigPictures(FALSE), m_Filled(FALSE),
    m_IsVisible(FALSE), m_Window(NULL), m_FrameWindow(NULL), m_TimerWindow(NULL), m_OpensNext(FALSE), m_PressCloses(FALSE)
{
    IShellMenu *const Menu = this;

    m_Self.punk = Menu;
    m_Self.uIdAncestor = ANCESTORDEFAULT;
}

/* The windows hold the menu while they go, which must not release it once more */
VOID CShellMenuBand::FinalRelease()
{
    InternalAddRef();
    AskOwner(SMC_PRIVATE_2B);
    for (INT i = 0; i < m_Panes.GetSize(); i++)
        delete m_Panes[i];
    m_Panes.RemoveAll();
    /* The program let go of an open menu */
    if (m_IsVisible && IsVertical())
        CMenuTracker::MenuClosed(this);
    CMenuTracker::BarLeft(this);
}

/* THE OWNER ******************************************************************/

STDMETHODIMP CShellMenuBand::Initialize(IShellMenuCallback *Owner, UINT Id, UINT Ancestor, DWORD Flags)
{
    m_Traits = Flags & SMINIT_DIRECTION ? Flags : Flags | SMINIT_VERTICAL;
    if (m_Self.uIdParent != ANCESTORDEFAULT)
        m_Self.uIdParent = Id;
    if (Ancestor != ANCESTORDEFAULT)
        m_Self.uIdAncestor = Ancestor;
    if (Owner && m_Owner != Owner)
    {
        m_Owner = Owner;
        AskOwner(SMC_CREATE, 0, reinterpret_cast<LPARAM>(&m_Self.pvUserData));
    }
    return S_OK;
}

STDMETHODIMP CShellMenuBand::GetMenuInfo(IShellMenuCallback **Owner, UINT *Id, UINT *Ancestor, DWORD *Flags)
{
    if (Flags)
        *Flags = m_Traits;
    if (Ancestor)
        *Ancestor = m_Self.uIdAncestor;
    if (Id)
        *Id = m_Self.uIdParent;
    if (Owner)
    {
        *Owner = m_Owner;
        if (m_Owner)
            m_Owner.p->AddRef();
    }
    return S_OK;
}

HWND CShellMenuBand::OwnerWindow()
{
    if (m_System && m_System->Owner())
        return m_System->Owner();
    if (!m_FrameWindow)
        FindFrameWindow(SID_STopLevelBrowser);
    return m_FrameWindow;
}

/* About starts as what the menu says of itself, and has what the message is about by now. The folder is that of the menu if it has none */
HRESULT CShellMenuBand::CallOwner(SMDATA &About, UINT Message, WPARAM wParam, LPARAM lParam)
{
    CComPtr<IShellMenuCallback> Owner = m_Owner;
    CComPtr<IShellFolder> Folder = About.psf;
    CComHeapPtr<ITEMIDLIST> Location;

    if (!Owner)
        return S_FALSE;
    About.hwnd = OwnerWindow();
    About.hmenu = m_System ? m_System->Menu() : NULL;
    if (m_Folder && !Folder)
    {
        m_Folder->GetFolder(&Location, IID_PPV_ARGS(&Folder));
        About.pidlFolder = Location;
        About.psf = Folder;
    }
    return Owner->CallbackSM(&About, Message, wParam, lParam);
}

HRESULT CShellMenuBand::AskOwner(UINT Message, WPARAM wParam, LPARAM lParam)
{
    SMDATA About = m_Self;

    return CallOwner(About, Message, wParam, lParam);
}

HRESULT CShellMenuBand::AskOwnerAbout(const CMenuEntry *Entry, UINT Message, WPARAM wParam, LPARAM lParam)
{
    SMDATA About = m_Self;

    Entry->Describe(&About);
    return CallOwner(About, Message, wParam, lParam);
}

/* The folder of the menu is an item of the one around it here. Nobody knows that one without the location of the folder */
HRESULT CShellMenuBand::AskOwnerAboutFolder(UINT Message, WPARAM wParam, LPARAM lParam)
{
    CComHeapPtr<ITEMIDLIST> Above, Item;
    CComPtr<IShellFolder> Around;
    SMDATA About = m_Self;

    About.dwMask = SMDM_SHELLFOLDER;
    if (SUCCEEDED(m_Folder->GetFolderAround(&Above, &Item, &Around)))
    {
        About.pidlFolder = Above;
        About.pidlItem = Item;
        About.psf = Around;
    }
    return CallOwner(About, Message, wParam, lParam);
}

/* THE PANES ******************************************************************/

CMenuPane *CShellMenuBand::PaneOfSource(const CMenuSource *Source) const
{
    for (INT i = 0; i < m_Panes.GetSize(); i++)
    {
        if (m_Panes[i]->Source() == Source)
            return m_Panes[i];
    }
    return NULL;
}

CMenuPane *CShellMenuBand::PaneOfWindow(HWND Window) const
{
    for (INT i = 0; i < m_Panes.GetSize(); i++)
    {
        if (m_Panes[i]->HasWindow(Window))
            return m_Panes[i];
    }
    return NULL;
}

CMenuPane *CShellMenuBand::PaneOfEntry(const CMenuEntry *Entry) const
{
    for (INT i = 0; i < m_Panes.GetSize(); i++)
    {
        if (m_Panes[i]->Find(Entry) >= 0)
            return m_Panes[i];
    }
    return NULL;
}

/* A new pane takes the place that it asks for, and the one that is there takes the other. Without memory the source goes */
HRESULT CShellMenuBand::AddPane(CMenuSource *Source, DWORD Flags)
{
    const BOOL Bottom = (Flags & SMSET_BOTTOM) != 0;
    CMenuPane *Pane = new (std::nothrow) CMenuPane(this, Source), *Other;

    if (!Pane || !m_Panes.Add(Pane))
    {
        if (Pane)
            delete Pane;
        else
            delete Source;
        return E_OUTOFMEMORY;
    }
    Source->SetBottom(Bottom);
    if (m_Panes.GetSize() == 1)
        return S_OK;
    Other = m_Panes[0];
    Other->Source()->SetBottom(!Bottom);
    m_Panes[0] = Bottom ? Other : Pane;
    m_Panes[1] = Bottom ? Pane : Other;
    return S_OK;
}

/* An entry that goes is not open, marked or pressed any more. Without an entry, all of the pane go */
VOID CShellMenuBand::LetGoOf(const CMenuPane *Pane, const CMenuEntry *Entry)
{
    if (m_Open && PaneOfEntry(m_Open) == Pane && (!Entry || m_Open == Entry))
        CloseOpenMenu();
    if (m_Mark && PaneOfEntry(m_Mark) == Pane && (!Entry || m_Mark == Entry))
        SetMark(NULL);
    if (m_Pressed && PaneOfEntry(m_Pressed) == Pane && (!Entry || m_Pressed == Entry))
        m_Pressed.Release();
}

/* The entries come when the menu is first shown or measured, or at once if that is over */
VOID CShellMenuBand::OpenPane(const CMenuSource *Source)
{
    CMenuPane *Pane = PaneOfSource(Source);

    if (!m_Window)
        return;
    LetGoOf(Pane, NULL);
    if (FAILED(Pane->Open(m_Window, IsVertical())))
        return;
    TakeLook();
    if (!m_Filled)
        return;
    Pane->Fill();
    TellSize();
}

VOID CShellMenuBand::TakeLook()
{
    m_Look.Load(IsVertical(), m_BigPictures);
    for (INT i = 0; i < m_Panes.GetSize(); i++)
        m_Panes[i]->TakeLook();
}

/* Tells one of the menus around this one what happened here */
VOID CShellMenuBand::TellService(REFGUID Service, const GUID &Group, DWORD Command, DWORD Option)
{
    CComPtr<IOleCommandTarget> Target;

    if (m_Host && SUCCEEDED(IUnknown_QueryService(m_Host, Service, IID_PPV_ARGS(&Target))))
        Target->Exec(&Group, Command, Option, NULL, NULL);
}

/* What is around the menu makes room for the entries that are there now */
VOID CShellMenuBand::TellSize()
{
    if (IsVertical())
        TellService(SID_SMenuPopup, CGID_MenuDeskBar, AROUND_NEW_SIZE, 0);
    else if (m_Host)
        IUnknown_Exec(m_Host, CGID_DeskBand, DBID_BANDINFOCHANGED, 0, NULL, NULL);
}

/* A menu for what belongs to an entry. Every menu knows the first entry on the way to it */
HRESULT CShellMenuBand::MakeMenuBelow(const CMenuEntry *Entry, IShellMenuCallback *Owner, UINT Number, IShellMenu **Menu)
{
    const UINT Ancestor = m_Self.uIdAncestor == static_cast<UINT>(ANCESTORDEFAULT) ? Entry->Number() : m_Self.uIdAncestor;
    HRESULT hr = MakePart<CShellMenuBand>(Menu);

    if (SUCCEEDED(hr))
        hr = (*Menu)->Initialize(Owner, Number, Ancestor, SMINIT_VERTICAL);
    return hr;
}

/* The window and the flags of the first call stay. A later one only brings other entries */
STDMETHODIMP CShellMenuBand::SetMenu(HMENU Menu, HWND Window, DWORD Flags)
{
    SMDATA About = m_Self;
    ULONG_PTR First = 0, Second = 0;
    CSystemSource *Source;
    HRESULT hr;

    if (!m_System)
    {
        if (!Menu)
            return E_FAIL;
        Source = new (std::nothrow) CSystemSource(Window, Flags);
        hr = Source ? AddPane(Source, Flags) : E_OUTOFMEMORY;
        if (FAILED(hr))
            return hr;
        m_System = Source;
    }
    PaneOfSource(m_System)->Clear();
    m_System->SetMenu(Menu);
    OpenPane(m_System);
    /* FIXME: what the owner writes into the two values is not used */
    About.dwMask = SMDM_HMENU;
    if (Menu)
        CallOwner(About, SMC_PRIVATE_31, reinterpret_cast<WPARAM>(&First), reinterpret_cast<LPARAM>(&Second));
    return S_OK;
}

STDMETHODIMP CShellMenuBand::GetMenu(HMENU *Menu, HWND *Window, DWORD *Flags)
{
    if (!m_System)
        return E_FAIL;
    if (Flags)
        *Flags = m_System->Flags();
    if (Window)
        *Window = m_System->Owner();
    if (Menu)
        *Menu = m_System->Menu();
    return S_OK;
}

/* The first call counts even without a folder: its key and its flags stay. Who gets a failure still has the key */
STDMETHODIMP CShellMenuBand::SetShellFolder(IShellFolder *Folder, LPCITEMIDLIST Location, HKEY Key, DWORD Flags)
{
    CFolderSource *Source;
    HRESULT hr;

    if (m_Folder)
    {
        if (!Folder)
            return E_INVALIDARG;
        hr = m_Folder->SetFolder(Folder, Location);
        if (FAILED(hr))
            return hr;
        PaneOfSource(m_Folder)->Clear();
    }
    else
    {
        Source = new (std::nothrow) CFolderSource(Flags);
        if (!Source)
            return E_OUTOFMEMORY;
        hr = Source->SetFolder(Folder, Location);
        if (FAILED(hr))
        {
            delete Source;
            return hr;
        }
        hr = AddPane(Source, Flags);
        if (FAILED(hr))
            return hr;
        Source->TakeKey(Key);
        m_Folder = Source;
    }
    m_Folder->AskForOrder(this);
    OpenPane(m_Folder);
    return S_OK;
}

STDMETHODIMP CShellMenuBand::GetShellFolder(DWORD *Flags, LPITEMIDLIST *Location, REFIID Interface, void **Folder)
{
    if (!m_Folder)
        return E_FAIL;
    if (Flags)
        *Flags = m_Folder->Flags();
    return m_Folder->GetFolder(Location, Interface, Folder);
}

/* The items of a folder come first */
VOID CShellMenuBand::FillAgain()
{
    for (INT i = 0; i < m_Panes.GetSize(); i++)
        LetGoOf(m_Panes[i], NULL);
    if (m_Folder)
        PaneOfSource(m_Folder)->Fill();
    if (m_System)
        PaneOfSource(m_System)->Fill();
    TellSize();
}

/* FIXME: the menu does not take the colour that the owner answers with */
VOID CShellMenuBand::AskForColour()
{
    COLORREF Background = GetSysColor(COLOR_MENU);
    ULONG_PTR Second = 0;

    if (m_Traits & SMINIT_TOPLEVEL)
        AskOwner(SMC_PRIVATE_38, reinterpret_cast<WPARAM>(&Background), reinterpret_cast<LPARAM>(&Second));
}

VOID CShellMenuBand::FillOnce()
{
    if (m_Filled || !m_Window)
        return;
    m_Filled = TRUE;
    AskForColour();
    TellService(SID_SMenuPopup, CGID_MenuDeskBar, AROUND_FLAT_FRAME, m_Look.IsFlat());
    FillAgain();
}

/* The owner says anew what the entry is. S_FALSE without such an entry */
HRESULT CShellMenuBand::RenewEntry(UINT Number)
{
    CMenuPane *Pane = PaneOfSource(m_System);
    CComPtr<CMenuEntry> Last, Next;
    HRESULT hr;

    for (INT i = 0; Pane && !Last && i < Pane->Count(); i++)
    {
        if (!(*Pane)[i]->IsLine() && (*Pane)[i]->Number() == Number)
            Last = (*Pane)[i];
    }
    if (!m_Filled || !Last)
        return S_FALSE;
    LetGoOf(Pane, Last);
    hr = m_System->Renew(this, Last, &Next);
    if (Pane->Find(Last) >= 0)
        Pane->Replace(Pane->Find(Last), Next);
    return FAILED(hr) ? hr : S_OK;
}

STDMETHODIMP CShellMenuBand::InvalidateItem(LPSMDATA About, DWORD Flags)
{
    if (!About)
        StartOver();
    else if ((Flags & (SMINV_REFRESH | SMINV_ID)) == SMINV_REFRESH && m_Filled)
        FillAgain();
    /* TODO: update the one item of a folder that the data names */
    else if ((Flags & SMINV_REFRESH) && (Flags & SMINV_ID) && (About->dwMask & SMDM_HMENU))
        return RenewEntry(About->uId);
    return S_FALSE;
}

/* The owner hears of it also while there is nothing to fill again */
VOID CShellMenuBand::StartOver()
{
    AskOwner(SMC_REFRESH);
    if (m_Filled)
        FillAgain();
}

/* THE SITE *******************************************************************/

/* The window that owns what the menu opens: that of a service, or else that of the site */
BOOL CShellMenuBand::FindFrameWindow(REFGUID Service)
{
    CComPtr<IOleWindow> Frame;
    HWND Window = NULL;

    if (m_Host)
        IUnknown_QueryService(m_Host, Service, IID_PPV_ARGS(&Frame));
    if (Frame && FAILED(Frame->GetWindow(&Window)))
        Window = NULL;
    m_FrameWindow = Window ? Window : m_Window;
    return Window != NULL;
}

/* A site without a window is a site all the same. The menu has nothing to show there */
STDMETHODIMP CShellMenuBand::SetSite(IUnknown *Site)
{
    CComPtr<IOleWindow> Around;

    m_Filled = FALSE;
    m_Window = m_FrameWindow = NULL;
    m_Around.Release();
    m_Host = Site;
    if (!Site)
        return S_OK;

    if (SUCCEEDED(Site->QueryInterface(IID_PPV_ARGS(&Around))) && FAILED(Around->GetWindow(&m_Window)))
        m_Window = NULL;
    if (!::IsWindow(m_Window))
        m_Window = NULL;
    for (INT i = 0; i < m_Panes.GetSize(); i++)
        OpenPane(m_Panes[i]->Source());
    TellService(SID_SMenuBandParent, CGID_MenuBand, MENUBAND_NEW_CHILD, 0);
    /* The frame is that of the time before until the menu has its entries */
    if (SUCCEEDED(IUnknown_QueryService(Site, SID_SMenuPopup, IID_PPV_ARGS(&m_Around))))
        IUnknown_Exec(m_Around, CGID_MenuDeskBar, AROUND_FLAT_FRAME, FALSE, NULL, NULL);
    if (m_IsVisible)
        FillOnce();
    return S_OK;
}

STDMETHODIMP CShellMenuBand::GetSite(REFIID Interface, void **Site)
{
    *Site = NULL;
    return m_Host ? m_Host->QueryInterface(Interface, Site) : E_FAIL;
}

STDMETHODIMP CShellMenuBand::GetWindow(HWND *Window)
{
    const CMenuPane *Pane = PaneOfSource(m_System ? static_cast<CMenuSource *>(m_System) : m_Folder);

    if (!Window)
        return E_FAIL;
    *Window = Pane ? Pane->Window() : NULL;
    return Pane ? S_OK : E_FAIL;
}

/* The answer is that of the owner, who cannot keep the menu from opening or closing */
STDMETHODIMP CShellMenuBand::ShowDW(BOOL Show)
{
    CComPtr<CShellMenuBand> Self = this;
    CComPtr<CShellMenuBand> Opener;
    HRESULT hr;

    if (!Show == !m_IsVisible)
        return S_OK;
    m_IsVisible = Show;
    hr = AskOwner(Show ? SMC_INITMENU : SMC_EXITMENU);
    if (Show && m_Filled)
        AskForColour();
    if (Show)
        FillOnce();
    for (INT i = 0; i < m_Panes.GetSize(); i++)
        m_Panes[i]->Show(Show);
    if (Show)
    {
        TellService(SID_SMenuPopup, CGID_MenuDeskBar, AROUND_SHOWN, 0);
        if (IsVertical())
            CMenuTracker::MenuOpened(this);
        return hr;
    }

    SetMark(NULL);
    Opener.Attach(m_Opener.Detach());
    if (Opener)
        Opener->ForgetOpenMenu();
    if (IsVertical())
        CMenuTracker::MenuClosed(this);
    else
        LeaveBar();
    return hr;
}

/* TODO: a menu with SMINIT_CACHED keeps its windows and its entries */
STDMETHODIMP CShellMenuBand::CloseDW(DWORD Reserved)
{
    CComPtr<CShellMenuBand> Self = this;

    CloseOpenMenu();
    ShowDW(FALSE);
    for (INT i = 0; i < m_Panes.GetSize(); i++)
        m_Panes[i]->TearDown();
    SetSite(NULL);
    m_Pressed.Release();
    m_Below.Release();
    m_Opener.Release();
    return S_OK;
}

/* THE PLACE ******************************************************************/

/* The lower one of two panes has a free pixel. A menu bar does not count a folder that is there beside a menu of the system */
SIZE CShellMenuBand::FullSize() const
{
    const INT Count = m_Panes.GetSize();
    SIZE Full = {};

    for (INT i = 0; i < Count; i++)
    {
        const SIZE Pane = m_Panes[i]->Size();

        if (!IsVertical() && Count > 1 && m_Panes[i]->Source() != m_System)
            continue;
        Full.cx = Larger(Full.cx, Pane.cx);
        Full.cy += Pane.cy + i;
    }
    if (!IsVertical() && Count == 1)
        Full.cy += BAR_EDGES;
    return Full;
}

STDMETHODIMP CShellMenuBand::GetBandInfo(DWORD Id, DWORD Mode, DESKBANDINFO *Info)
{
    const CMenuEntry *First;
    SIZE Full;

    /* A menu that is measured before it is shown needs its entries now */
    FillOnce();
    Full = FullSize();
    Info->dwModeFlags = DBIMF_USECHEVRON;
    Info->dwMask &= ~DBIM_TITLE;
    if (IsVertical())
    {
        Info->ptMinSize.x = Info->ptMaxSize.x = Full.cx;
        Info->ptMinSize.y = Info->ptMaxSize.y = Full.cy;
        return S_OK;
    }
    First = EntryOf(0);
    Info->ptMinSize.x = First ? m_Look.Measure(First).cx : 0;
    Info->ptMinSize.y = Full.cy;
    Info->ptActual.x = Full.cx;
    Info->ptActual.y = Full.cy;
    return S_OK;
}

/* The entries of a menu of the system reach to the edges of the window, and have the height that they need as long as there is some.
   What is left is for the folder, which scrolls */
STDMETHODIMP CShellMenuBand::OnPosRectChangeDB(RECT *Room)
{
    const LONG Width = Room->right - Room->left, Height = Room->bottom - Room->top;
    const BOOL IsUpper = m_System && m_Panes[0]->Source() == m_System;
    LONG Need = 0, Used;

    if (m_System)
        Need = PaneOfSource(m_System)->Size().cy + (!IsVertical() && !m_Folder ? BAR_EDGES : 0);
    Used = Smaller(Need, Height);
    if (m_System)
        PaneOfSource(m_System)->Place(0, IsUpper ? 0 : Room->bottom - Need, Room->right, Used);
    if (m_Folder)
        PaneOfSource(m_Folder)->Place(Room->left, Room->top + (IsUpper ? Used : 0), Width, Height - Used);
    return S_OK;
}

/* THE REST *******************************************************************/

STDMETHODIMP CShellMenuBand::Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out)
{
    if (!Group || !IsEqualGUID(*Group, CGID_MenuBand))
        return OLECMDERR_E_UNKNOWNGROUP;
    switch (Command)
    {
        case MENUBAND_SELECT:
            MarkByIndex(static_cast<INT>(Option));
            break;
        case MENUBAND_ISVERTICAL:
            if (Out)
            {
                V_VT(Out) = VT_BOOL;
                V_BOOL(Out) = IsVertical() ? VARIANT_TRUE : VARIANT_FALSE;
            }
            break;
        case MENUBAND_ICONSIZE:
            m_BigPictures = Option == ISFBVIEWMODE_LARGEICONS;
            if (m_Window)
                TakeLook();
            break;
        case MENUBAND_HASOPENMENU:
            return m_ContextMenu || HasOpenMenu() ? S_OK : S_FALSE;
        case MENUBAND_REFRESH:
            StartOver();
            break;
    }
    return S_OK;
}

STDMETHODIMP CShellMenuBand::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Service, SID_SMenuBandBottomSelected) && !m_Mark)
        return E_FAIL;
    if (IsServiceBelow(Service) || IsEqualGUID(Service, SID_SMenuBandParent) || IsEqualGUID(Service, SID_SMenuPopup))
        return QueryInterface(Interface, Object);
    /* TODO: The services with which the owner changes a context menu */
    return m_Host ? IUnknown_QueryService(m_Host, Service, Interface, Object) : E_NOTIMPL;
}

/* What the user changes reaches the menu by way of the window around it. Everything else is only for the windows of the panes */
STDMETHODIMP CShellMenuBand::OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    CMenuPane *Pane = PaneOfWindow(Window);
    LRESULT Answer = 0;

    switch (Message)
    {
        case WM_SETTINGCHANGE:
            if (m_Window && (wParam == SPI_SETFLATMENU || wParam == SPI_SETNONCLIENTMETRICS))
                TakeLook();
            return S_OK;
        case WM_SYSCOLORCHANGE:
        case WM_PALETTECHANGED:
            return S_OK;
    }
    if (!Pane)
        return S_OK;
    if (Message == WM_NOTIFY)
        Answer = Pane->OnNotify(reinterpret_cast<NMHDR *>(lParam));
    else if (Message != WM_CONTEXTMENU)
        return S_FALSE;
    if (Result)
        *Result = Answer;
    return S_OK;
}
