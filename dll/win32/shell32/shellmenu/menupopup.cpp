/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window in which a menu pops up
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include "menupopup.h"

/* The commands of CGID_MenuDeskBar */
#define BAR_GET_SIDE 1
#define BAR_RESIZE 2
#define BAR_THIN_FRAME 3
#define BAR_FLAT_FRAME 4
#define BAR_NO_FRAME 5

/* The commands of CGID_MenuBand that a menu gets from its bar */
#define BAND_SELECT 5
#define BAND_ICON_SIZE 16
#define BAND_OPENED 19
#define BAND_BY_KEYBOARD 21

#define BAND_FIRST_ITEM 0
#define BAND_LAST_ITEM static_cast<DWORD>(-2)
#define BAND_NO_ITEM static_cast<DWORD>(-1)

#define ANIMATION_TIME 120

static const WCHAR BarClass[] = L"BaseBar";

CMenuPopupBar::CMenuPopupBar() :
    m_Window(NULL), m_IsOpen(FALSE), m_IsThin(FALSE), m_IsFlat(FALSE), m_Frameless(FALSE), m_Picture(NULL), m_Icons(BMICON_SMALL), m_Side(SideRight),
    m_AlignRight(FALSE), m_HasArea(FALSE), m_Point(), m_Area()
{
}

CMenuPopupBar::~CMenuPopupBar()
{
    if (m_Window)
        DestroyWindow(m_Window);
}

/* THE WINDOW *****************************************************************/

LRESULT CALLBACK CMenuPopupBar::WindowProcedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    CMenuPopupBar *Bar;

    if (Message == WM_NCCREATE)
    {
        Bar = static_cast<CMenuPopupBar *>(reinterpret_cast<const CREATESTRUCTW *>(lParam)->lpCreateParams);
        Bar->m_Window = Window;
        SetWindowLongPtrW(Window, 0, reinterpret_cast<LONG_PTR>(Bar));
    }
    Bar = reinterpret_cast<CMenuPopupBar *>(GetWindowLongPtrW(Window, 0));
    if (Bar && Message == WM_NCDESTROY)
    {
        Bar->m_Window = NULL;
        SetWindowLongPtrW(Window, 0, 0);
        Bar = NULL;
    }
    return Bar ? Bar->OnMessage(Message, wParam, lParam) : DefWindowProcW(Window, Message, wParam, lParam);
}

void CMenuPopupBar::OpenWindow()
{
    const HINSTANCE Module = _AtlBaseModule.GetModuleInstance();
    WNDCLASSEXW Class = { sizeof(Class) };

    if (m_Window)
        return;
    if (!GetClassInfoExW(Module, BarClass, &Class))
    {
        Class.cbSize = sizeof(Class);
        Class.style = CS_SAVEBITS | CS_DROPSHADOW;
        Class.lpfnWndProc = WindowProcedure;
        Class.cbWndExtra = sizeof(LONG_PTR);
        Class.hInstance = Module;
        Class.hCursor = LoadCursorW(NULL, IDC_ARROW);
        Class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_3DFACE + 1);
        Class.lpszClassName = BarClass;
        RegisterClassExW(&Class);
    }
    if (CreateWindowExW(WS_EX_TOOLWINDOW, BarClass, NULL, WS_POPUP, 0, 0, 100, 100, NULL, NULL, Module, this))
        UpdateFrame();
}

/* The client handles what comes from its windows, and what concerns the whole menu */
BOOL CMenuPopupBar::AskClient(HWND Target, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    CComPtr<IWinEventHandler> Handler = m_Inside.Events;

    *Result = 0;
    if (!Target || !Handler || Handler->IsWindowOwner(Target) != S_OK)
        return FALSE;
    Handler->OnWinEvent(m_Window, Message, wParam, lParam, Result);
    return TRUE;
}

LRESULT CMenuPopupBar::OnMessage(UINT Message, WPARAM wParam, LPARAM lParam)
{
    CComPtr<IMenuPopup> Self = this;
    const HWND Window = m_Window;
    LRESULT Result;
    PAINTSTRUCT Paint;

    switch (Message)
    {
        case WM_SIZE:
            ArrangeClient();
            return 0;
        case WM_PAINT:
            PaintBanner(BeginPaint(Window, &Paint));
            EndPaint(Window, &Paint);
            return 0;
        case WM_NCCALCSIZE:
            if (!m_Frameless)
                break;
            return 0;
        case WM_NCPAINT:
            if (!m_Frameless && GetFrame() == FrameRaised)
                break;
            if (!m_Frameless)
                PaintFrame();
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE)
                OnFocusLost(reinterpret_cast<HWND>(lParam));
            break;
        case WM_NOTIFY:
            AskClient(reinterpret_cast<const NMHDR *>(lParam)->hwndFrom, Message, wParam, lParam, &Result);
            return Result;
        case WM_COMMAND:
            AskClient(reinterpret_cast<HWND>(lParam), Message, wParam, lParam, &Result);
            return Result;
        case WM_DRAWITEM:
        case WM_MEASUREITEM:
        case WM_INITMENUPOPUP:
        case WM_MENUCHAR:
        case WM_CONTEXTMENU:
        case WM_SETTINGCHANGE:
        case WM_SYSCOLORCHANGE:
        case WM_PALETTECHANGED:
            if (AskClient(ClientWindow(), Message, wParam, lParam, &Result))
                return Result;
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

void CMenuPopupBar::UpdateFrame()
{
    const Frame NewFrame = GetFrame();
    LONG Style = WS_POPUP | WS_CLIPSIBLINGS, Extended = WS_EX_TOOLWINDOW | WS_EX_TOPMOST;

    if (!m_Window)
        return;
    Style |= NewFrame == FrameRaised ? WS_DLGFRAME : WS_BORDER;
    Style |= NewFrame == FrameFlat ? 0 : WS_CLIPCHILDREN;
    Extended |= NewFrame == FrameRaised ? WS_EX_WINDOWEDGE : 0;
    SetWindowLongW(m_Window, GWL_STYLE, Style | (GetWindowLongW(m_Window, GWL_STYLE) & WS_VISIBLE));
    SetWindowLongW(m_Window, GWL_EXSTYLE, Extended);
    SetWindowPos(m_Window, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void CMenuPopupBar::PaintFrame()
{
    const HDC Target = GetDCEx(m_Window, NULL, DCX_WINDOW | DCX_CACHE | DCX_CLIPSIBLINGS);
    WINDOWINFO Info = { sizeof(Info) };
    RECT Outline;

    if (!Target)
        return;
    GetWindowInfo(m_Window, &Info);
    SetRect(&Outline, 0, 0, Info.rcWindow.right - Info.rcWindow.left, Info.rcWindow.bottom - Info.rcWindow.top);
    DrawEdge(Target, &Outline, BDR_RAISEDOUTER, GetFrame() == FrameThin ? BF_RECT : BF_RECT | BF_FLAT);
    ReleaseDC(m_Window, Target);
}

/* THE BANNER *****************************************************************/

/* Large icons come with the picture at the side of the menu */
SIZE CMenuPopupBar::BannerSize()
{
    SIZE Size = {};
    UINT Dpi;
    BITMAP Info;

    if (m_Icons == BMICON_LARGE && m_Picture && m_Window && GetObjectW(m_Picture, sizeof(Info), &Info))
    {
        Dpi = GetDpiForWindow(m_Window);
        Size.cx = MulDiv(Info.bmWidth, Dpi, USER_DEFAULT_SCREEN_DPI);
        Size.cy = MulDiv(Info.bmHeight, Dpi, USER_DEFAULT_SCREEN_DPI);
    }
    return Size;
}

/* The picture stands at the bottom. Above it, its upper edge goes on to the top of the menu */
void CMenuPopupBar::PaintBanner(HDC Target)
{
    const SIZE Size = BannerSize();
    HGDIOBJ Old;
    BITMAP Info;
    RECT Inside;
    HDC Source;
    LONG Above;

    if (!Size.cx || !Target)
        return;
    Source = CreateCompatibleDC(Target);
    if (!Source)
        return;
    GetObjectW(m_Picture, sizeof(Info), &Info);
    GetClientRect(m_Window, &Inside);
    Above = Inside.bottom - Size.cy;
    Old = SelectObject(Source, m_Picture);
    SetStretchBltMode(Target, COLORONCOLOR);
    StretchBlt(Target, 0, Above, Size.cx, Size.cy, Source, 0, 0, Info.bmWidth, Info.bmHeight, SRCCOPY);
    while (Above-- > 0)
        BitBlt(Target, 0, Above, Size.cx, 1, Target, 0, Above + 1, SRCCOPY);
    SelectObject(Source, Old);
    DeleteDC(Source);
}

void CMenuPopupBar::ArrangeClient()
{
    const HWND Window = ClientWindow();
    const LONG Left = BannerSize().cx;
    RECT Inside;

    if (!Window)
        return;
    GetClientRect(m_Window, &Inside);
    SetWindowPos(Window, NULL, Left, 0, Larger(Inside.right - Left, 0L), Inside.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
}

STDMETHODIMP CMenuPopupBar::SetIconSize(DWORD Size)
{
    m_Icons = Size;
    return TellBand(BAND_ICON_SIZE, Size == BMICON_SMALL ? ISFBVIEWMODE_SMALLICONS : ISFBVIEWMODE_LARGEICONS);
}

STDMETHODIMP CMenuPopupBar::GetIconSize(DWORD *Size)
{
    *Size = m_Icons;
    return S_OK;
}

/* The bitmap stays with the caller */
STDMETHODIMP CMenuPopupBar::SetBitmap(HBITMAP Bitmap)
{
    m_Picture = Bitmap;
    return S_OK;
}

STDMETHODIMP CMenuPopupBar::GetBitmap(HBITMAP *Bitmap)
{
    *Bitmap = m_Picture;
    return S_OK;
}

/* THE PLACE ******************************************************************/

/* A submenu opens to the same side as the menu that it belongs to */
LONG CMenuPopupBar::SideOfParent()
{
    VARIANT Side;

    VariantInit(&Side);
    IUnknown_Exec(m_Parent, CGID_MenuDeskBar, BAR_GET_SIDE, 0, NULL, &Side);
    return V_VT(&Side) == VT_I4 ? V_I4(&Side) : m_Side;
}

void CMenuPopupBar::TakePlace(const POINTL *Point, const RECTL *Area, DWORD Flags)
{
    static const RECTL Nothing = {};
    const LONG Inherited = Flags & MPPF_REPOSITION ? m_Side : SideOfParent();

    if (Point)
        m_Point = *Point;
    if (Area || !(Flags & MPPF_REPOSITION))
    {
        m_HasArea = Area != NULL;
        m_Area = Area ? *Area : Nothing;
    }
    if (Flags & (MPPF_ALIGN_LEFT | MPPF_ALIGN_RIGHT))
        m_AlignRight = !(Flags & MPPF_ALIGN_LEFT);

    switch (Flags & MPPF_POS_MASK)
    {
        case MPPF_LEFT:
            m_Side = SideLeft;
            break;
        case MPPF_TOP:
            m_Side = SideTop;
            break;
        case MPPF_RIGHT:
            m_Side = SideRight;
            break;
        case MPPF_BOTTOM:
            m_Side = SideBottom;
            break;
        case 0:
            m_Side = Inherited;
            break;
    }
}

/* To the left or the right. The first item of the menu stands beside the area, or its last one when there is not enough room below */
void CMenuPopupBar::PlaceBeside(const RECT &Screen, LONG Border, SIZE Size, RECT *Place)
{
    const BOOL FitsLeft = m_Area.left - Size.cx >= Screen.left, FitsRight = m_Area.right + Size.cx <= Screen.right;
    const LONG Middle = (m_Area.left + m_Area.right) / 2 - Screen.left;
    LONG Top = Larger(m_Area.top - Border, Screen.top);

    if (!FitsLeft && !FitsRight)
        m_Side = Middle <= Size.cx / 2 ? SideRight : SideLeft;
    else if (m_Side == SideLeft ? !FitsLeft : !FitsRight)
        m_Side = m_Side == SideLeft ? SideRight : SideLeft;
    Place->left = Larger(m_Side == SideLeft ? m_Area.left - Size.cx - 1 : m_Area.right - Border, Screen.left);

    if (Top + Size.cy >= Screen.bottom)
    {
        Top = m_Area.bottom + Border - Size.cy;
        if (Top < Screen.top)
            Top = Larger(Screen.bottom - 1 - Size.cy, Screen.top);
        else if (Top + Size.cy > Screen.bottom)
            Top = Screen.bottom - 2 - Size.cy;
    }
    Place->top = Top;
    Place->bottom = Top + Size.cy;
    Place->right = Place->left + Size.cx;
}

/* A menu that fits neither above nor below gets the larger of the two spaces */
void CMenuPopupBar::PlaceAboveOrBelow(const RECT &Screen, LONG Border, SIZE Size, RECT *Place)
{
    const LONG Above = m_Area.top - Screen.top, Below = Screen.bottom - m_Area.bottom;
    LONG Left = !m_HasArea ? m_Point.x : m_AlignRight ? m_Area.right - Size.cx + Border : m_Area.left;

    if (Size.cy > Above && Size.cy > Below)
    {
        if (Above != Below)
            m_Side = Above > Below ? SideTop : SideBottom;
        Size.cy = Larger(m_Side == SideTop ? Above : Below, 2L) - 2;
    }
    else if (Size.cy > (m_Side == SideTop ? Above : Below))
    {
        m_Side = m_Side == SideTop ? SideBottom : SideTop;
    }

    Left = Larger(Smaller(Left, Screen.right - 1 - Size.cx), Screen.left);
    Place->left = Left;
    Place->right = Left + Size.cx;
    Place->top = m_Side == SideTop ? m_Area.top - Size.cy : m_Area.bottom;
    Place->bottom = Place->top + Size.cy;
}

/* Size is that of the inside of the window */
RECT CMenuPopupBar::FindPlace(SIZE Size)
{
    const POINT Point = { m_Point.x, m_Point.y };
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Place = {}, Frame = { 0, 0, Size.cx, Size.cy };
    LONG Border;

    if (!m_Frameless)
        AdjustWindowRectEx(&Frame, GetWindowLongW(m_Window, GWL_STYLE), FALSE, GetWindowLongW(m_Window, GWL_EXSTYLE));
    GetMonitorInfoW(MonitorFromPoint(Point, MONITOR_DEFAULTTONEAREST), &Monitor);
    Border = -Frame.left;
    Size.cx = Smaller(Frame.right - Frame.left, Monitor.rcMonitor.right - Monitor.rcMonitor.left);
    Size.cy = Smaller(Frame.bottom - Frame.top, Monitor.rcMonitor.bottom - Monitor.rcMonitor.top);

    switch (m_Side)
    {
        case SideLeft:
        case SideRight:
            PlaceBeside(Monitor.rcMonitor, Border, Size, &Place);
            break;
        case SideTop:
        case SideBottom:
            PlaceAboveOrBelow(Monitor.rcMonitor, Border, Size, &Place);
            break;
        default:
            SetRect(&Place, Point.x, Point.y, Point.x + Size.cx, Point.y + Size.cy);
            break;
    }
    return Place;
}

void CMenuPopupBar::ShowAt(const RECT &Place, DWORD Flags)
{
    static const DWORD Directions[] = { AW_HOR_NEGATIVE, AW_VER_NEGATIVE, AW_HOR_POSITIVE, AW_VER_POSITIVE };
    const BOOL Visible = IsWindowVisible(m_Window);
    BOOL Animate = FALSE, Fade = FALSE;

    SetWindowPos(m_Window, HWND_TOPMOST, Place.left, Place.top, Place.right - Place.left, Place.bottom - Place.top, SWP_NOACTIVATE);
    if (!Visible && !(Flags & MPPF_NOANIMATE) && m_Side >= 0 && m_Side < static_cast<LONG>(_countof(Directions)))
    {
        SystemParametersInfoW(SPI_GETMENUANIMATION, 0, &Animate, 0);
        SystemParametersInfoW(SPI_GETMENUFADE, 0, &Fade, 0);
    }
    if (!Animate || !AnimateWindow(m_Window, ANIMATION_TIME, Fade ? AW_BLEND : AW_SLIDE | Directions[m_Side]))
        ShowWindow(m_Window, SW_SHOWNOACTIVATE);
}

/* THE MENU *******************************************************************/

STDMETHODIMP CMenuPopupBar::GetWindow(HWND *Window)
{
    if (!Window)
        return E_INVALIDARG;
    *Window = m_Window;
    return m_Window ? S_OK : E_FAIL;
}

HWND CMenuPopupBar::ClientWindow()
{
    HWND Window = NULL;

    return m_Inside.Object && SUCCEEDED(IUnknown_GetWindow(m_Inside.Object, &Window)) ? Window : NULL;
}

/* Commands go to the band inside the client */
HRESULT CMenuPopupBar::TellBand(DWORD Command, DWORD Option)
{
    CComPtr<IOleCommandTarget> Band;
    HRESULT Result = E_NOTIMPL;

    if (m_Inside.Object)
        Result = IUnknown_QueryService(m_Inside.Object, SID_SMenuBandChild, IID_PPV_ARGS(&Band));
    return SUCCEEDED(Result) ? Band->Exec(&CGID_MenuBand, Command, Option, NULL, NULL) : Result;
}

void CMenuPopupBar::ReleaseClient()
{
    const CLIENT Last = m_Inside;

    m_Inside = CLIENT();
    if (Last.Bar.p)
        Last.Bar.p->SetDeskBarSite(NULL);
}

STDMETHODIMP CMenuPopupBar::SetClient(IUnknown *Client)
{
    CLIENT Next;

    Next.Object = Client;
    ReleaseClient();
    if (!Client)
        return S_OK;
    OpenWindow();
    Client->QueryInterface(IID_IDeskBarClient, reinterpret_cast<void **>(&Next.Bar));
    Client->QueryInterface(IID_PPV_ARGS(&Next.Input));
    Client->QueryInterface(IID_IWinEventHandler, reinterpret_cast<void **>(&Next.Events));
    m_Inside = Next;
    return Next.Bar ? Next.Bar->SetDeskBarSite(static_cast<IMenuPopup *>(this)) : E_NOINTERFACE;
}

STDMETHODIMP CMenuPopupBar::GetClient(IUnknown **Client)
{
    CComPtr<IUnknown> Object = m_Inside.Object;

    if (!Client)
        return E_POINTER;
    *Client = Object.Detach();
    return *Client ? S_OK : E_FAIL;
}

/* No menu stays open while it moves from one site to another. Without a site, the window and what is in it go */
STDMETHODIMP CMenuPopupBar::SetSite(IUnknown *Site)
{
    CComPtr<IUnknown> Self = static_cast<IMenuPopup *>(this), Next = Site;
    CComPtr<IMenuPopup> Above;

    if (Next)
        IUnknown_QueryService(Next, SID_SMenuPopup, IID_PPV_ARGS(&Above));
    if (m_IsOpen)
        Close();
    m_Parent = Above;
    m_Around = Next;
    if (!Next)
    {
        ReleaseClient();
        if (m_Window)
            DestroyWindow(m_Window);
    }
    return S_OK;
}

STDMETHODIMP CMenuPopupBar::GetSite(REFIID Interface, void **Site)
{
    if (!Site)
        return E_POINTER;
    *Site = NULL;
    return m_Around ? m_Around->QueryInterface(Interface, Site) : E_FAIL;
}

STDMETHODIMP CMenuPopupBar::SetSubMenu(IMenuPopup *Child, BOOL Set)
{
    if (!Child)
        return E_INVALIDARG;
    if (Set)
        m_Child = Child;
    else if (m_Child && SHIsSameObject(Child, m_Child))
        m_Child.Release();
    return S_OK;
}

STDMETHODIMP CMenuPopupBar::Popup(POINTL *Point, RECTL *Exclude, MP_POPUPFLAGS Flags)
{
    CComPtr<IMenuPopup> Self = this;
    CComPtr<IDeskBarClient> Client = m_Inside.Bar;
    CComPtr<IOleCommandTarget> Band;
    const DWORD Choice = Flags & MPPF_INITIALSELECT ? BAND_FIRST_ITEM : Flags & MPPF_FINALSELECT ? BAND_LAST_ITEM : BAND_NO_ITEM;
    RECT Inside = {};
    SIZE Size;
    HRESULT Result = S_OK;

    if (!Client)
        return E_UNEXPECTED;
    if (!(Flags & MPPF_REPOSITION))
    {
        if (m_Parent)
            m_Parent->SetSubMenu(this, TRUE);
        IUnknown_QueryService(Client, SID_SMenuBandChild, IID_PPV_ARGS(&Band));
        if (Band && (Flags & MPPF_KEYBOARD))
            Band->Exec(&CGID_MenuBand, BAND_BY_KEYBOARD, 0, NULL, NULL);
        Client->SetModeDBC(DBIF_VIEWMODE_VERTICAL);
        if (!m_IsOpen)
        {
            /* A client that refuses still gets to hear that the menu closes */
            m_IsOpen = TRUE;
            Result = Client->UIActivateDBC(DBC_SHOW);
            if (FAILED(Result))
                return Result;
        }
    }
    TakePlace(Point, Exclude, Flags);

    Client->GetSize(DBC_GS_IDEAL, &Inside);
    Size.cx = Inside.right - Inside.left + BannerSize().cx;
    Size.cy = Inside.bottom - Inside.top;
    ShowAt(FindPlace(Size), Flags);
    if (!(Flags & MPPF_FORCEZORDER))
        TellBand(BAND_OPENED, 0);
    if (Flags & MPPF_REPOSITION)
        return S_OK;

    if (Flags & MPPF_SETFOCUS)
        SetForegroundWindow(m_Window);
    UIActivateIO(TRUE, NULL);
    if (Band && Choice != BAND_NO_ITEM)
        Band->Exec(&CGID_MenuBand, BAND_SELECT, Choice, NULL, NULL);
    return Result;
}

/* Closes the menu with all that came out of it. The menu that it came from does not hear why, and it can let go of this one */
void CMenuPopupBar::Close()
{
    CComPtr<IMenuPopup> Parent = m_Parent, Child = m_Child, Closing = this;
    CComPtr<IDeskBarClient> Client;

    if (Child)
        Child->OnSelect(MPOS_CANCELLEVEL);
    /* While the client closes, the menu can be told to close once more */
    if (m_IsOpen)
        Client = m_Inside.Bar;
    m_IsOpen = FALSE;
    /* Nobody sees the menu any more when the owner hears that it ends */
    if (m_Window)
        SetWindowPos(m_Window, NULL, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (Client)
        Client->UIActivateDBC(DBC_HIDE);
    if (Parent)
        Parent->SetSubMenu(this, FALSE);
    UIActivateIO(FALSE, NULL);
}

enum { Closes = 1, GoesOn = 2 };

/* What closes the menu, and what the menu that it came from hears as well */
STDMETHODIMP CMenuPopupBar::OnSelect(DWORD Type)
{
    static const BYTE Effects[] =
    {
        /* MPOS_EXECUTE */ Closes | GoesOn, /* MPOS_FULLCANCEL */ Closes | GoesOn, /* MPOS_CANCELLEVEL */ Closes,
        /* MPOS_SELECTLEFT */ GoesOn, /* MPOS_SELECTRIGHT */ GoesOn, /* MPOS_CHILDTRACKING */ GoesOn
    };
    const BYTE Effect = Type < _countof(Effects) ? Effects[Type] : 0;
    CComPtr<IMenuPopup> Above = Effect & GoesOn ? m_Parent.p : NULL;

    if (Effect & Closes)
        Close();
    if (Above)
        Above->OnSelect(Type);
    return S_OK;
}

static CComPtr<IMenuPopup> MenuBefore(IMenuPopup *Menu)
{
    CComPtr<IMenuPopup> Before;
    CComPtr<IUnknown> Site;

    if (SUCCEEDED(IUnknown_GetSite(Menu, IID_PPV_ARGS(&Site))))
        IUnknown_QueryService(Site, SID_SMenuPopup, IID_PPV_ARGS(&Before));
    return Before;
}

/* A menu stays open when the focus goes to one of the menus that it came from, or as long as another one is open below it */
void CMenuPopupBar::OnFocusLost(HWND Next)
{
    CComPtr<IMenuPopup> Menu = Next ? m_Parent.p : NULL;
    HWND Window = NULL;

    if (!m_IsOpen || m_Child)
        return;
    while (Menu && (FAILED(IUnknown_GetWindow(Menu, &Window)) || Window != Next))
        Menu = MenuBefore(Menu);
    if (!Menu)
        OnSelect(MPOS_FULLCANCEL);
}

/* THE REST *******************************************************************/

STDMETHODIMP CMenuPopupBar::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    if (!IsEqualGUID(Service, SID_SMenuPopup))
        return IUnknown_QueryService(IsServiceBelow(Service) ? m_Inside.Object : m_Around, Service, Interface, Object);
    return QueryInterface(Interface, Object);
}

STDMETHODIMP CMenuPopupBar::QueryStatus(const GUID *Group, ULONG, OLECMD *, OLECMDTEXT *)
{
    return Group && IsEqualGUID(*Group, CGID_Explorer) ? OLECMDERR_E_NOTSUPPORTED : OLECMDERR_E_UNKNOWNGROUP;
}

STDMETHODIMP CMenuPopupBar::Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out)
{
    if (Group && IsEqualGUID(*Group, CGID_MenuDeskBar))
    {
        switch (Command)
        {
            case BAR_GET_SIDE:
                if (!Out)
                    return E_INVALIDARG;
                V_VT(Out) = VT_I4;
                V_I4(Out) = m_Side;
                return S_OK;
            case BAR_RESIZE:
                /* TODO: a menu that changes its size while it is open */
                return S_OK;
            case BAR_THIN_FRAME:
                if (m_IsFlat)
                    return S_OK;
                m_IsThin = Option & 1;
                UpdateFrame();
                return S_OK;
            case BAR_FLAT_FRAME:
                m_IsFlat = Option != 0;
                /* A thin frame keeps the look of the flat one */
                if (m_IsFlat || !m_IsThin)
                    UpdateFrame();
                return OLECMDERR_E_UNKNOWNGROUP;
            case BAR_NO_FRAME:
                m_Frameless = Option != 0;
                UpdateFrame();
                return OLECMDERR_E_UNKNOWNGROUP;
        }
        return OLECMDERR_E_NOTSUPPORTED;
    }
    if (Group && IsEqualGUID(*Group, CGID_Explorer))
    {
        switch (Command)
        {
            case 17:
            case 42:
            case 43:
            case 44:
                return IUnknown_Exec(m_Inside.Object, *Group, Command, Option, In, Out);
        }
        return OLECMDERR_E_NOTSUPPORTED;
    }
    if (Group && IsEqualGUID(*Group, IID_IDeskBarClient))
    {
        if (Command)
            return OLECMDERR_E_NOTSUPPORTED;
        return OnSelect(MPOS_FULLCANCEL);
    }
    return OLECMDERR_E_UNKNOWNGROUP;
}

STDMETHODIMP CMenuPopupBar::UIActivateIO(BOOL Activate, LPMSG Message)
{
    CComPtr<IInputObject> Input = m_Inside.Input;

    return Input ? Input->UIActivateIO(Activate, Message) : NoInput();
}

STDMETHODIMP CMenuPopupBar::HasFocusIO()
{
    CComPtr<IInputObject> Input = m_Inside.Input;

    return Input ? Input->HasFocusIO() : NoInput();
}

STDMETHODIMP CMenuPopupBar::TranslateAcceleratorIO(LPMSG Message)
{
    CComPtr<IInputObject> Input = m_Inside.Input;

    return Input ? Input->TranslateAcceleratorIO(Message) : NoInput();
}
