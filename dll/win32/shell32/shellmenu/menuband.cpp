/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a menu band shows, where it stands and what its owner hears of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellmenu.h"
#include <new>
#include <shlwapi_undoc.h>
#include "CMenuBand.h"
#include "CMenuToolbars.h"
#include "CMenuFocusManager.h"

/* The flags that say in which direction the entries of a menu go */
#define SMINIT_DIRECTION 0x70000000

/* The commands of the group CGID_MenuBand */
#define MENUBAND_SELECT 5
#define MENUBAND_ISVERTICAL 11
#define MENUBAND_ICONSIZE 16
#define MENUBAND_HASOPENMENU 19
#define MENUBAND_REFRESH 0x10000000

CMenuBand::CMenuBand() :
    m_FocusManager(CMenuFocusManager::AcquireManager()),
    m_Entries(NULL),
    m_Items(NULL),
    m_OwnerData(NULL),
    m_Id(0),
    m_Ancestor(ANCESTORDEFAULT),
    m_Flags(0),
    m_Window(NULL),
    m_TopLevel(NULL),
    m_BigIcons(FALSE),
    m_Shown(FALSE),
    m_Filled(FALSE),
    m_HotBar(NULL),
    m_HotItem(-1),
    m_PopupBar(NULL),
    m_PopupItem(-1),
    m_TrackedMenu(NULL),
    m_TrackedOwner(NULL),
    m_InContextMenu(FALSE)
{
}

CMenuBand::~CMenuBand()
{
    delete m_Entries;
    delete m_Items;
    CMenuFocusManager::ReleaseManager(m_FocusManager);
}

STDMETHODIMP CMenuBand::Initialize(IShellMenuCallback *Owner, UINT Id, UINT Ancestor, DWORD Flags)
{
    if (!(Flags & SMINIT_DIRECTION))
        Flags |= SMINIT_VERTICAL;
    if (m_Id != ANCESTORDEFAULT)
        m_Id = Id;
    if (Ancestor != ANCESTORDEFAULT)
        m_Ancestor = Ancestor;
    m_Flags = Flags;
    if (Owner && m_Owner != Owner)
    {
        m_Owner = Owner;
        CallOwner(SMC_CREATE, 0, reinterpret_cast<LPARAM>(&m_OwnerData));
    }
    return S_OK;
}

STDMETHODIMP CMenuBand::GetMenuInfo(IShellMenuCallback **Owner, UINT *Id, UINT *Ancestor, DWORD *Flags)
{
    if (Owner)
    {
        *Owner = m_Owner;
        if (*Owner)
            (*Owner)->AddRef();
    }
    if (Id)
        *Id = m_Id;
    if (Ancestor)
        *Ancestor = m_Ancestor;
    if (Flags)
        *Flags = m_Flags;
    return S_OK;
}

/* S_FALSE says that nobody wanted to know */
HRESULT CMenuBand::CallOwner(UINT Message, WPARAM wParam, LPARAM lParam, DWORD Mask, UINT Id, LPITEMIDLIST Item)
{
    CComPtr<IShellMenuCallback> Owner = m_Owner;
    SMDATA Data = {};
    HRESULT hr;

    if (!Owner)
        return S_FALSE;
    Data.dwMask = Mask;
    Data.hwnd = GetOwnerWindow();
    Data.uId = Id;
    Data.uIdParent = m_Id;
    Data.uIdAncestor = m_Ancestor;
    Data.punk = static_cast<IShellMenu2 *>(this);
    Data.pidlItem = Item;
    Data.pvUserData = m_OwnerData;
    if (m_Entries)
        m_Entries->GetMenu(&Data.hmenu, NULL, NULL);
    if (m_Items)
        m_Items->GetShellFolder(NULL, &Data.pidlFolder, IID_PPV_ARG(IShellFolder, &Data.psf));
    hr = Owner->CallbackSM(&Data, Message, wParam, lParam);
    ILFree(Data.pidlFolder);
    if (Data.psf)
        Data.psf->Release();
    return hr;
}

HRESULT CMenuBand::_CallCBWithItemId(UINT Id, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return CallOwner(Message, wParam, lParam, SMDM_HMENU, Id);
}

HRESULT CMenuBand::_CallCBWithItemPidl(LPITEMIDLIST Item, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return CallOwner(Message, wParam, lParam, SMDM_SHELLFOLDER, 0, Item);
}

HWND CMenuBand::GetOwnerWindow()
{
    HWND Window = NULL;

    if (m_Entries)
        m_Entries->GetMenu(NULL, &Window, NULL);
    return Window ? Window : m_TopLevel;
}

VOID CMenuBand::AskForOrder()
{
    CComPtr<IStream> Stream;

    /* TODO: read the order of the items from the stream that the owner hands out */
    CallOwner(SMC_GETSFOBJECT, reinterpret_cast<WPARAM>(&IID_IStream), reinterpret_cast<LPARAM>(&Stream), SMDM_SHELLFOLDER);
}

/* A new part takes the place that it asks for, and the one that is there takes the other */
static VOID PlaceBar(CMenuToolbarBase *Bar, CMenuToolbarBase *Other, DWORD Flags)
{
    const BOOL Bottom = (Flags & SMSET_BOTTOM) != 0;

    Bar->SetPlace(!Bottom);
    if (Other)
        Other->SetPlace(Bottom);
}

/* The entries of a bar come when the menu is first shown or measured, or at once if that is over */
VOID CMenuBand::OpenBar(CMenuToolbarBase *Bar)
{
    if (m_Window && SUCCEEDED(Bar->CreateToolbar(m_Window, m_Flags)) && m_Filled)
        Bar->FillToolbar();
}

/* The window and the flags of the first call stay. A later one only brings other entries */
STDMETHODIMP CMenuBand::SetMenu(HMENU Menu, HWND Window, DWORD Flags)
{
    ULONG_PTR First = 0, Second = 0;

    if (!m_Entries)
    {
        if (!Menu)
            return E_FAIL;
        m_Entries = new (std::nothrow) CMenuStaticToolbar(this, Window, Flags);
        if (!m_Entries)
            return E_OUTOFMEMORY;
        PlaceBar(m_Entries, m_Items, Flags);
    }
    m_Entries->SetMenu(Menu);
    OpenBar(m_Entries);
    /* FIXME: what the owner writes into the two values is not used */
    if (Menu)
        CallOwner(SMC_PRIVATE_31, reinterpret_cast<WPARAM>(&First), reinterpret_cast<LPARAM>(&Second), SMDM_HMENU);
    return S_OK;
}

STDMETHODIMP CMenuBand::GetMenu(HMENU *Menu, HWND *Window, DWORD *Flags)
{
    return m_Entries ? m_Entries->GetMenu(Menu, Window, Flags) : E_FAIL;
}

/* The first call counts even without a folder: its key and its flags stay. Who gets a failure still has the key */
STDMETHODIMP CMenuBand::SetShellFolder(IShellFolder *Folder, LPCITEMIDLIST Location, HKEY Key, DWORD Flags)
{
    CMenuSFToolbar *Items = m_Items;
    HRESULT hr;

    if (!Items)
        Items = new (std::nothrow) CMenuSFToolbar(this);
    else if (!Folder)
        return E_INVALIDARG;
    if (!Items)
        return E_OUTOFMEMORY;
    hr = Items->SetShellFolder(Folder, Location);
    if (FAILED(hr))
    {
        if (!m_Items)
            delete Items;
        return hr;
    }
    if (!m_Items)
    {
        m_Items = Items;
        m_Items->SetKey(Key, Flags);
        PlaceBar(m_Items, m_Entries, Flags);
    }
    AskForOrder();
    OpenBar(m_Items);
    return S_OK;
}

STDMETHODIMP CMenuBand::GetShellFolder(DWORD *Flags, LPITEMIDLIST *Location, REFIID Interface, void **Object)
{
    return m_Items ? m_Items->GetShellFolder(Flags, Location, Interface, Object) : E_FAIL;
}

VOID CMenuBand::FillItems()
{
    ULONG Info[0x60 / sizeof(ULONG)] = { 0x60 };
    LONG Order[4] = { 0, -1, 0, 1 };

    /* FIXME: the answers of the owner to these notifications are not used */
    CallOwner(SMC_PRIVATE_35, 0, 0, SMDM_SHELLFOLDER);
    CallOwner(SMC_PRIVATE_13, reinterpret_cast<WPARAM>(Info), 0, SMDM_SHELLFOLDER);
    m_Items->FillToolbar(TRUE);
    CallOwner(SMC_PRIVATE_14, 0, 0, SMDM_SHELLFOLDER);
    CallOwner(SMC_PRIVATE_13, 0, 0, SMDM_SHELLFOLDER);
    CallOwner(SMC_PRIVATE_14, 0, 0, SMDM_SHELLFOLDER);
    AskForOrder();
    CallOwner(SMC_PRIVATE_18, 0, reinterpret_cast<LPARAM>(Order), SMDM_SHELLFOLDER);
}

VOID CMenuBand::FillAgain()
{
    if (m_Items)
        FillItems();
    if (m_Entries)
        m_Entries->FillToolbar(TRUE);
}

VOID CMenuBand::FillBars()
{
    COLORREF Background = GetSysColor(COLOR_MENU);
    ULONG_PTR Second = 0;

    if (m_Filled || !m_Window)
        return;
    m_Filled = TRUE;
    /* FIXME: the menu does not take the colour that the owner answers with */
    CallOwner(SMC_PRIVATE_38, reinterpret_cast<WPARAM>(&Background), reinterpret_cast<LPARAM>(&Second));
    FillAgain();
}

STDMETHODIMP CMenuBand::InvalidateItem(LPSMDATA Data, DWORD Flags)
{
    /* TODO: update the one entry that the data names */
    if (Data)
        return S_FALSE;
    CallOwner(SMC_REFRESH, 0, 0);
    if (m_Filled)
        FillAgain();
    return S_FALSE;
}

/* The window that owns what the menu opens: that of a service, or else that of the site */
BOOL CMenuBand::FindTopLevel(REFGUID Service)
{
    CComPtr<IOleWindow> Object;
    HWND Window = NULL;
    BOOL Found = FALSE;

    if (m_Site && SUCCEEDED(IUnknown_QueryService(m_Site, Service, IID_PPV_ARG(IOleWindow, &Object))) && Object)
        Found = SUCCEEDED(Object->GetWindow(&Window)) && Window;
    m_TopLevel = Found ? Window : m_Window;
    return Found;
}

/* A site without a window is a site all the same. The menu has nothing to show there */
STDMETHODIMP CMenuBand::SetSite(IUnknown *Site)
{
    CComPtr<IOleWindow> Object;

    m_Site = Site;
    m_Parent.Release();
    m_Window = m_TopLevel = NULL;
    m_Filled = FALSE;
    if (!Site)
        return S_OK;

    if (FAILED(Site->QueryInterface(IID_PPV_ARG(IOleWindow, &Object))) || FAILED(Object->GetWindow(&m_Window)) || !::IsWindow(m_Window))
        m_Window = NULL;
    if (m_Entries)
        OpenBar(m_Entries);
    if (m_Items)
        OpenBar(m_Items);
    IUnknown_QueryService(Site, SID_SMenuPopup, IID_PPV_ARG(IMenuPopup, &m_Parent));
    FindTopLevel(SID_STopLevelBrowser);
    if (m_Shown)
        FillBars();
    return S_OK;
}

STDMETHODIMP CMenuBand::GetSite(REFIID Interface, void **Site)
{
    *Site = NULL;
    return m_Site ? m_Site->QueryInterface(Interface, Site) : E_FAIL;
}

STDMETHODIMP CMenuBand::GetWindow(HWND *Window)
{
    if (m_Entries)
        return m_Entries->GetWindow(Window);
    if (m_Items)
        return m_Items->GetWindow(Window);
    if (Window)
        *Window = NULL;
    return E_FAIL;
}

/* The answer is that of the owner, who cannot keep the menu from opening or closing */
STDMETHODIMP CMenuBand::ShowDW(BOOL Show)
{
    CComPtr<CMenuBand> Self = this;
    CComPtr<CMenuBand> Parent;
    HRESULT hr;

    if (!m_Shown == !Show)
        return S_OK;
    m_Shown = Show;
    hr = CallOwner(Show ? SMC_INITMENU : SMC_EXITMENU, 0, 0);
    if (Show)
        FillBars();
    if (m_Entries)
        m_Entries->ShowDW(Show);
    if (m_Items)
        m_Items->ShowDW(Show);

    Parent = m_ParentBand;
    if (!Show && Parent)
        Parent->_ForgetSubMenu();
    if (IsVertical())
        Show ? m_FocusManager->PushMenuPopup(this) : m_FocusManager->PopMenuPopup(this);
    else
        Show ? m_FocusManager->PushMenuBar(this) : m_FocusManager->PopMenuBar(this);
    /* FIXME: a failure of the owner goes out as S_FALSE, because the window around the menu would stop half open */
    return FAILED(hr) ? S_FALSE : hr;
}

/* TODO: a menu with SMINIT_CACHED keeps its windows and its entries */
STDMETHODIMP CMenuBand::CloseDW(DWORD Reserved)
{
    CComPtr<IMenuPopup> Child = m_Child;

    if (Child)
        Child->OnSelect(MPOS_CANCELLEVEL);
    ShowDW(FALSE);
    if (m_Entries)
        m_Entries->Close();
    if (m_Items)
        m_Items->Close();
    m_Filled = FALSE;
    m_Window = m_TopLevel = NULL;
    m_Site.Release();
    m_Child.Release();
    m_Parent.Release();
    m_ParentBand.Release();
    return S_OK;
}

/* The headers of the C++ library take the macro max away */
static LONG Larger(LONG First, LONG Second)
{
    return First > Second ? First : Second;
}

STDMETHODIMP CMenuBand::GetBandInfo(DWORD Id, DWORD Mode, DESKBANDINFO *Info)
{
    SIZE Entries = {}, Items = {}, Entry = {}, Item = {};

    /* A menu that is measured before it is shown needs its entries now */
    FillBars();
    if (m_Entries)
        m_Entries->GetSizes(NULL, &Entries, &Entry);
    if (m_Items)
        m_Items->GetSizes(NULL, &Items, &Item);

    /* FIXME: the least size is that of the first entry, but the windows around the menu take the full size from here */
    if (IsVertical())
    {
        Info->ptMinSize.x = Larger(Entries.cx, Items.cx) + 20;
        Info->ptMinSize.y = Entries.cy + Items.cy;
        Info->dwModeFlags = DBIMF_VARIABLEHEIGHT;
    }
    else
    {
        Info->ptMinSize.x = Entries.cx + Items.cx;
        Info->ptMinSize.y = Larger(Entries.cy, Items.cy);
    }
    Info->ptMaxSize = Info->ptActual = Info->ptMinSize;
    Info->ptIntegral.x = Larger(Entry.cx, Item.cx);
    Info->ptIntegral.y = Larger(Entry.cy, Item.cy);
    Info->dwMask &= ~DBIM_TITLE;
    return S_OK;
}

/* The entries have their full height as long as there is room, and the folder scrolls in the rest */
STDMETHODIMP CMenuBand::OnPosRectChangeDB(RECT *Room)
{
    const LONG Width = Room->right - Room->left;
    const LONG Height = Larger(Room->bottom - Room->top, 0);
    const BOOL ItemsOnTop = m_Items && GetBar(TRUE) == m_Items;
    SIZE Entries = {};

    if (m_Entries)
        m_Entries->GetSizes(NULL, &Entries, NULL);
    if (Entries.cy > Height)
        Entries.cy = Height;
    if (m_Entries)
        m_Entries->SetPosSize(Room->left, m_Entries->IsOnTop() ? Room->top : Room->top + Height - Entries.cy, Width, Entries.cy);
    if (m_Items)
        m_Items->SetPosSize(Room->left, ItemsOnTop ? Room->top : Room->top + Entries.cy, Width, Height - Entries.cy);
    return S_OK;
}

STDMETHODIMP CMenuBand::Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out)
{
    if (!Group || !IsEqualGUID(*Group, CGID_MenuBand))
        return OLECMDERR_E_UNKNOWNGROUP;
    switch (Command)
    {
        case MENUBAND_SELECT:
            SelectByIndex(static_cast<INT>(Option));
            break;
        case MENUBAND_ISVERTICAL:
            if (Out)
            {
                V_VT(Out) = VT_BOOL;
                V_BOOL(Out) = IsVertical() ? VARIANT_TRUE : VARIANT_FALSE;
            }
            break;
        case MENUBAND_ICONSIZE:
            m_BigIcons = Option == 2;
            break;
        case MENUBAND_HASOPENMENU:
            return m_InContextMenu ? S_OK : _HasSubMenu();
        case MENUBAND_REFRESH:
            InvalidateItem(NULL, SMINV_REFRESH);
            break;
    }
    return S_OK;
}

STDMETHODIMP CMenuBand::QueryStatus(const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text)
{
    return OLECMDERR_E_UNKNOWNGROUP;
}

STDMETHODIMP CMenuBand::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    *Object = NULL;
    if (IsEqualGUID(Service, SID_SMenuBandBottomSelected) && !m_HotBar)
        return E_FAIL;
    if (IsEqualGUID(Service, SID_SMenuPopup) || IsEqualGUID(Service, SID_SMenuBandChild) || IsEqualGUID(Service, SID_SMenuBandParent) ||
        IsEqualGUID(Service, SID_SMenuBandBottom) || IsEqualGUID(Service, SID_SMenuBandBottomSelected))
        return QueryInterface(Interface, Object);
    /* TODO: The services with which the owner changes a context menu */
    return m_Site ? IUnknown_QueryService(m_Site, Service, Interface, Object) : E_NOTIMPL;
}

HRESULT CMenuBand::AdjustForTheme(BOOL Flat)
{
    return IUnknown_QueryServiceExec(m_Site, SID_SMenuPopup, &CGID_MenuDeskBar, 4, Flat, NULL, NULL);
}

STDMETHODIMP CMenuBand::ContextSensitiveHelp(BOOL Enter)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::ResizeBorderDW(LPCRECT Border, IUnknown *Site, BOOL Reserved)
{
    return S_OK;
}

STDMETHODIMP CMenuBand::GetClassID(CLSID *Class)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::IsDirty()
{
    return S_FALSE;
}

STDMETHODIMP CMenuBand::Load(IStream *Stream)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::Save(IStream *Stream, BOOL ClearDirty)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::GetSizeMax(ULARGE_INTEGER *Size)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::SetClient(IUnknown *Client)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::GetClient(IUnknown **Client)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::Popup(POINTL *Point, RECTL *Exclude, MP_POPUPFLAGS Flags)
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::GetState(LPSMDATA Data)
{
    /* TODO: describe the entry that is marked */
    return E_FAIL;
}

STDMETHODIMP CMenuBand::SetMenuToolbar(IUnknown *Toolbar, DWORD Flags)
{
    /* TODO: show a button bar of the owner as a part of the menu */
    return E_INVALIDARG;
}

/* TODO: IShellMenu2 declares the next five methods without their arguments, so none of them can do its work */
STDMETHODIMP CMenuBand::GetSubMenu()
{
    return E_NOTIMPL;
}

STDMETHODIMP CMenuBand::SetToolbar()
{
    return S_OK;
}

STDMETHODIMP CMenuBand::SetMinWidth()
{
    return m_Entries ? S_OK : E_FAIL;
}

STDMETHODIMP CMenuBand::SetNoBorder()
{
    return S_OK;
}

STDMETHODIMP CMenuBand::SetTheme()
{
    return S_OK;
}

EXTERN_C HRESULT WINAPI RSHELL_CMenuBand_CreateInstance(REFIID Interface, void **Object)
{
    return ShellObjectCreator<CMenuBand>(Interface, Object);
}
