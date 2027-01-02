/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window with the entries of one source
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include "menuband.h"

#define CHILD_STYLE (WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN)
#define SIDE_SPACE 4
#define BUTTONS_STYLE (CCS_TOP | CCS_NORESIZE | CCS_NOPARENTALIGN | CCS_NODIVIDER | TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_REGISTERDROP)

CMenuPane::CMenuPane(CShellMenuBand *Band, CMenuSource *Source) :
    m_Band(Band), m_Source(Source), m_Rows(TRUE), m_Scroller(NULL), m_Window(NULL), m_Size()
{
}

CMenuPane::~CMenuPane()
{
    TearDown();
    delete m_Source;
}

HRESULT CMenuPane::Open(HWND Parent, BOOL Rows)
{
    const HINSTANCE Module = _AtlBaseModule.GetModuleInstance();
    HRESULT hr;

    if (m_Window && GetParent(m_Scroller ? m_Scroller : m_Window) == Parent)
    {
        Clear();
        return S_OK;
    }
    TearDown();

    m_Rows = Rows;
    if (m_Source->IsLong())
    {
        m_Scroller = CreateWindowExW(0, WC_PAGESCROLLERW, NULL, CHILD_STYLE | WS_TABSTOP | PGS_AUTOSCROLL | PGS_DRAGNDROP | (Rows ? PGS_VERT : PGS_HORZ),
                                  0, 0, 0, 0, Parent, NULL, Module, NULL);
        Parent = m_Scroller;
    }
    /* FIXME: only CCS_VERT and a break after every button make our button bar put them below one another */
    if (Parent)
    {
        m_Window = CreateWindowExW(WS_EX_TOOLWINDOW, TOOLBARCLASSNAMEW, NULL,
                                   CHILD_STYLE | BUTTONS_STYLE | (Rows ? TBSTYLE_CUSTOMERASE | CCS_VERT : TBSTYLE_TRANSPARENT),
                                   0, 0, 0, 0, Parent, NULL, Module, NULL);
    }
    if (!m_Window || !SetWindowSubclass(m_Window, Procedure, 0, reinterpret_cast<DWORD_PTR>(this)))
    {
        hr = AtlHresultFromLastError();
        TearDown();
        return FAILED(hr) ? hr : E_FAIL;
    }
    SendMessageW(m_Window, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageW(m_Window, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_DOUBLEBUFFER);
    if (m_Scroller)
        SendMessageW(m_Scroller, PGM_SETCHILD, 0, reinterpret_cast<LPARAM>(m_Window));
    return S_OK;
}

VOID CMenuPane::TearDown()
{
    const HWND Outer = m_Scroller ? m_Scroller : m_Window;

    if (Outer)
        DestroyWindow(Outer);
    m_Scroller = m_Window = NULL;
    m_Entries.RemoveAll();
    m_Size.cx = m_Size.cy = 0;
}

VOID CMenuPane::Show(BOOL Visible)
{
    if (m_Window)
        ShowWindow(m_Window, Visible ? SW_SHOW : SW_HIDE);
}

/* Takes over what the user and the owner have set for all entries */
VOID CMenuPane::TakeLook()
{
    const CMenuLook &Look = m_Band->Look();

    if (!m_Window)
        return;
    SendMessageW(m_Window, WM_SETFONT, reinterpret_cast<WPARAM>(Look.Font()), FALSE);
    SendMessageW(m_Window, TB_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(Look.Pictures()));
    if (m_Rows)
        SendMessageW(m_Window, TB_SETPADDING, 0, MAKELPARAM(SIDE_SPACE, Look.Space()));
    Measure();
    Redraw();
}

/* Adds up what the entries need. In a menu bar each one has a width of its own, in a menu the widest one counts */
VOID CMenuPane::Measure()
{
    TBBUTTONINFOW Width = { sizeof(Width), TBIF_BYINDEX | TBIF_SIZE };

    m_Size.cx = m_Size.cy = 0;
    for (INT i = 0; i < Count(); i++)
    {
        const SIZE Entry = m_Band->Look().Measure(m_Entries[i]);

        if (m_Entries[i]->IsHidden())
            continue;
        if (m_Rows)
        {
            m_Size.cx = m_Size.cx > Entry.cx ? m_Size.cx : Entry.cx;
            m_Size.cy += Entry.cy;
            continue;
        }
        m_Size.cx += Entry.cx;
        m_Size.cy = Entry.cy;
        Width.cx = static_cast<WORD>(Entry.cx);
        SendMessageW(m_Window, TB_SETBUTTONINFOW, i, reinterpret_cast<LPARAM>(&Width));
    }
    SetRows(m_Size.cx);
}

VOID CMenuPane::SetRows(LONG Width)
{
    if (Count())
        SendMessageW(m_Window, TB_SETBUTTONSIZE, 0, MAKELPARAM(Width, m_Band->Look().Height()));
}

/* A long source is as high as all its entries, and the window around it shows a part of them */
VOID CMenuPane::Place(LONG Left, LONG Top, LONG Width, LONG Height)
{
    const UINT Flags = SWP_NOZORDER | SWP_NOACTIVATE;

    if (!m_Window)
        return;
    if (!m_Scroller)
        SetWindowPos(m_Window, NULL, Left, Top, Width, Height, Flags);
    else
        SetWindowPos(m_Window, NULL, 0, 0, Width, m_Rows ? m_Size.cy : Height, Flags | SWP_NOMOVE);
    if (m_Rows)
        SetRows(Width);
    if (m_Scroller)
        SetWindowPos(m_Scroller, NULL, Left, Top, Width, Height, Flags);
}

TBBUTTON CMenuPane::ButtonOf(const CMenuEntry *Entry) const
{
    TBBUTTON Button = {};

    Button.idCommand = Entry->Number();
    Button.iString = reinterpret_cast<INT_PTR>(Entry->Text());
    Button.dwData = reinterpret_cast<DWORD_PTR>(Entry);
    Button.fsStyle = BTNS_DROPDOWN | (m_Rows ? 0 : BTNS_AUTOSIZE) | (Entry->HasSigns() ? 0 : BTNS_NOPREFIX);
    Button.fsState = (Entry->CanChoose() ? TBSTATE_ENABLED : 0) | (Entry->IsHidden() ? TBSTATE_HIDDEN : 0) | (m_Rows ? TBSTATE_WRAP : 0);
    Button.iBitmap = Entry->Image();
    if (Entry->IsLine())
    {
        const SIZE Line = m_Band->Look().Measure(Entry);

        Button.fsStyle = BTNS_DROPDOWN | BTNS_SEP | (m_Rows ? 0 : BTNS_AUTOSIZE);
        Button.iBitmap = m_Rows ? Line.cy : Line.cx;
    }
    return Button;
}

/* The source asks the owner about its entries, who can change the menu while it does. So they come into the pane when all are there */
HRESULT CMenuPane::Fill()
{
    CEntryList<CMenuEntry> Found;
    CComHeapPtr<TBBUTTON> Buttons;
    HRESULT hr;

    if (!m_Window)
        return S_FALSE;
    hr = m_Source->Collect(m_Band, m_Window, &Found);
    if (!m_Window)
        return E_ABORT;
    Clear();
    if (Found.Count() && !Buttons.Allocate(Found.Count()))
        return E_OUTOFMEMORY;
    for (INT i = 0; i < Found.Count(); i++)
    {
        if (!m_Entries.Insert(i, Found[i]))
            break;
        Buttons.m_pData[i] = ButtonOf(Found[i]);
    }
    if (Count() && !SendMessageW(m_Window, TB_ADDBUTTONSW, Count(), reinterpret_cast<LPARAM>(Buttons.m_pData)))
    {
        m_Entries.RemoveAll();
        hr = E_OUTOFMEMORY;
    }
    Measure();
    return hr;
}

VOID CMenuPane::Clear()
{
    for (INT Last = Count() - 1; m_Window && Last >= 0; Last--)
        SendMessageW(m_Window, TB_DELETEBUTTON, Last, 0);
    m_Entries.RemoveAll();
    m_Size.cx = m_Size.cy = 0;
}

/* Without an entry the place goes as well */
VOID CMenuPane::Replace(INT Index, CMenuEntry *Entry)
{
    TBBUTTON Button;

    SendMessageW(m_Window, TB_DELETEBUTTON, Index, 0);
    m_Entries.Remove(Index);
    if (Entry && m_Entries.Insert(Index, Entry))
    {
        Button = ButtonOf(Entry);
        if (!SendMessageW(m_Window, TB_INSERTBUTTONW, Index, reinterpret_cast<LPARAM>(&Button)))
            m_Entries.Remove(Index);
    }
    Measure();
}

/* None on a line and outside */
CMenuEntry *CMenuPane::EntryAt(POINT Point) const
{
    const INT Index = static_cast<INT>(SendMessageW(m_Window, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&Point)));

    return Index >= 0 && Index < Count() && !m_Entries[Index]->IsLine() ? m_Entries[Index] : NULL;
}

BOOL CMenuPane::GetPlace(const CMenuEntry *Entry, RECT *Screen) const
{
    const INT Index = Find(Entry);

    if (Index < 0 || !SendMessageW(m_Window, TB_GETITEMRECT, Index, reinterpret_cast<LPARAM>(Screen)))
        return FALSE;
    MapWindowPoints(m_Window, NULL, reinterpret_cast<POINT *>(Screen), 2);
    return TRUE;
}

VOID CMenuPane::ShowMark(const CMenuEntry *Entry)
{
    if (m_Window)
        SendMessageW(m_Window, TB_SETHOTITEM, Entry && Entry->CanChoose() ? Find(Entry) : -1, 0);
}

/* In a menu bar, the button of an open menu is down */
VOID CMenuPane::ShowOpen(const CMenuEntry *Entry, BOOL Open)
{
    TBBUTTONINFOW State = { sizeof(State), TBIF_BYINDEX | TBIF_STATE };
    const INT Index = Find(Entry);

    if (!m_Rows && Index >= 0)
    {
        State.fsState = ButtonOf(Entry).fsState | (Open ? TBSTATE_PRESSED : 0);
        SendMessageW(m_Window, TB_SETBUTTONINFOW, Index, reinterpret_cast<LPARAM>(&State));
    }
    Redraw();
}

VOID CMenuPane::Redraw()
{
    if (m_Window)
        InvalidateRect(m_Window, NULL, TRUE);
}

LRESULT CMenuPane::OnNotify(NMHDR *Header)
{
    NMPGCALCSIZE *Wanted = reinterpret_cast<NMPGCALCSIZE *>(Header);

    switch (Header->code)
    {
        case NM_CUSTOMDRAW:
            return Header->hwndFrom == m_Window ? Draw(reinterpret_cast<const NMCUSTOMDRAW *>(Header)) : CDRF_DODEFAULT;
        case PGN_CALCSIZE:
            (Wanted->dwFlag == PGF_CALCWIDTH ? Wanted->iWidth : Wanted->iHeight) = Wanted->dwFlag == PGF_CALCWIDTH ? m_Size.cx : m_Size.cy;
            break;
        case TBN_GETINFOTIPW:
            /* TODO: show the text that the owner or the folder has for the entry */
            return TRUE;
    }
    return 0;
}

/* The button bar says nothing about lines, so they come after everything else */
LRESULT CMenuPane::Draw(const NMCUSTOMDRAW *Stage) const
{
    const CMenuEntry *Entry;
    DWORD State;
    RECT Room;

    switch (Stage->dwDrawStage)
    {
        case CDDS_PREERASE:
            GetClientRect(m_Window, &Room);
            m_Band->Look().PaintBackground(Stage->hdc, Room);
            return CDRF_SKIPDEFAULT;

        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;

        case CDDS_ITEMPREPAINT:
            Entry = reinterpret_cast<const CMenuEntry *>(Stage->lItemlParam);
            if (!Entry)
                break;
            State = (m_Band->IsLit(Entry) ? ENTRY_LIT : 0) | (m_Band->IsOpen(Entry) ? ENTRY_OPEN : 0);
            if (SendMessageW(m_Window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEACCEL)
                State |= ENTRY_HIDES_SIGNS;
            m_Band->Look().PaintEntry(Stage->hdc, Stage->rc, Entry, State);
            return CDRF_SKIPDEFAULT;

        case CDDS_POSTPAINT:
            DrawLines(Stage->hdc);
            break;
    }
    return CDRF_DODEFAULT;
}

VOID CMenuPane::DrawLines(HDC Target) const
{
    RECT Room, Place;

    GetClientRect(m_Window, &Room);
    for (INT i = 0; i < Count(); i++)
    {
        if (!m_Entries[i]->IsLine() || !SendMessageW(m_Window, TB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&Place)))
            continue;
        if (m_Rows)
            Place.right = Room.right;
        m_Band->Look().PaintLine(Target, Place);
    }
}

/* A message can close the menu, and then nobody else may hold it any more. The pane needs it until the message is done */
LRESULT CALLBACK CMenuPane::Procedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR Context)
{
    CMenuPane *Pane = reinterpret_cast<CMenuPane *>(Context);
    const CComPtr<CShellMenuBand> Band(Pane->m_Band);

    if (Message != WM_NCDESTROY)
        return Pane->OnMessage(Message, wParam, lParam);
    RemoveWindowSubclass(Window, Procedure, Id);
    Pane->m_Window = Pane->m_Scroller = NULL;
    Pane->m_Entries.RemoveAll();
    return DefSubclassProc(Window, Message, wParam, lParam);
}

/* The button bar does not see the mouse and the keys */
LRESULT CMenuPane::OnMessage(UINT Message, WPARAM wParam, LPARAM lParam)
{
    const HWND Window = m_Window;
    TRACKMOUSEEVENT Leave = { sizeof(Leave), TME_LEAVE, Window, 0 };
    POINT Point = { static_cast<SHORT>(LOWORD(lParam)), static_cast<SHORT>(HIWORD(lParam)) };
    CComPtr<CMenuEntry> Entry;
    LRESULT Result;

    switch (Message)
    {
        case WM_MOUSEMOVE:
            /* A menu has the mouse as long as it is open. A menu bar has to ask when it goes */
            if (!m_Rows)
                TrackMouseEvent(&Leave);
            m_Band->OnMouseAt(this, EntryAt(Point));
            return 0;

        case WM_MOUSELEAVE:
            m_Band->OnMouseAt(this, NULL);
            return 0;

        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
            m_Band->OnPress(EntryAt(Point), Message == WM_LBUTTONDOWN || Message == WM_LBUTTONDBLCLK);
            return 0;

        case WM_LBUTTONUP:
            m_Band->OnClick(EntryAt(Point));
            return 0;

        case WM_RBUTTONUP:
            Entry = EntryAt(Point);
            ClientToScreen(Window, &Point);
            m_Band->OnContextClick(Entry, Window, Point);
            return 0;

        case WM_KEYDOWN:
            m_Band->TakeKey(static_cast<UINT>(wParam));
            return 0;

        case WM_CHAR:
        case WM_SYSCHAR:
            m_Band->TakeLetter(static_cast<WCHAR>(wParam));
            return 0;

        case WM_TIMER:
            m_Band->OnTimer();
            return 0;

        case WM_OPEN_ENTRY:
            m_Band->OnOpenEntry(static_cast<INT>(wParam));
            return 0;

        case WM_INITMENUPOPUP:
        case WM_MEASUREITEM:
        case WM_DRAWITEM:
        case WM_MENUCHAR:
            if (m_Band->TellContextMenu(Message, wParam, lParam, &Result))
                return Result;
            break;
    }
    if (Message >= WM_KEYFIRST && Message <= WM_KEYLAST)
        return 0;
    return DefSubclassProc(Window, Message, wParam, lParam);
}
