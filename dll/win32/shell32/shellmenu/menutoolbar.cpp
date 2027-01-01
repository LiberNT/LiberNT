/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window, the buttons and the look of a menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellmenu.h"
#include "CMenuBand.h"
#include "CMenuToolbars.h"

#define IDS_MENU_EMPTY 34561

static HRESULT GetFailure()
{
    const DWORD Error = GetLastError();

    return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
}

CMenuToolbarBase::CMenuToolbarBase(CMenuBand *Band, BOOL Paged) :
    m_Band(Band),
    m_MenuFlags(0),
    m_Pager(WC_PAGESCROLLER, this, 1),
    m_Flags(0),
    m_Paged(Paged),
    m_FlatMenus(FALSE),
    m_Clearing(FALSE),
    m_HasSizes(FALSE),
    m_IdealSize(),
    m_ItemSize(),
    m_HotBar(NULL),
    m_HotItem(-1),
    m_PopupBar(NULL),
    m_PopupItem(-1),
    m_ExecuteItem(-1),
    m_TimerRuns(FALSE),
    m_IgnoreMouse(FALSE),
    m_TrackingPopup(FALSE),
    m_CancelingPopup(FALSE)
{
    m_ArrowFont = CreateFontW(0, 0, 0, 0, 0, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              FF_DONTCARE, L"Marlett");
}

CMenuToolbarBase::~CMenuToolbarBase()
{
    ATLASSERT(!m_hWnd && !m_Pager.m_hWnd);
    DeleteObject(m_ArrowFont);
}

HRESULT CMenuToolbarBase::IsWindowOwner(HWND Window)
{
    return Window && (Window == m_hWnd || Window == m_Pager.m_hWnd) ? S_OK : S_FALSE;
}

HRESULT CMenuToolbarBase::GetWindow(HWND *Window)
{
    if (!Window)
        return E_FAIL;
    *Window = m_hWnd;
    return S_OK;
}

HRESULT CMenuToolbarBase::CreatePager(HWND Parent)
{
    RECT Rect;
    HWND Window;

    if (!::GetClientRect(Parent, &Rect) || IsRectEmpty(&Rect))
        SetRect(&Rect, 0, 0, 1, 1);
    Window = CreateWindowExW(0, WC_PAGESCROLLERW, NULL, WS_CHILD | WS_VISIBLE | PGS_VERT, Rect.left, Rect.top, Rect.right - Rect.left,
                             Rect.bottom - Rect.top, Parent, NULL, _AtlBaseModule.GetModuleInstance(), NULL);
    if (!Window || !m_Pager.SubclassWindow(Window))
        return GetFailure();
    SetParent(Window);
    m_Pager.SendMessageW(PGM_SETCHILD, 0, reinterpret_cast<LPARAM>(m_hWnd));
    return S_OK;
}

/* Gives an empty bar in the window of the site. A bar that is already there stays */
HRESULT CMenuToolbarBase::CreateToolbar(HWND Parent, DWORD Flags)
{
    DWORD Style = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | TBSTYLE_TOOLTIPS | TBSTYLE_TRANSPARENT |
                  TBSTYLE_REGISTERDROP | TBSTYLE_LIST | TBSTYLE_FLAT | TBSTYLE_CUSTOMERASE | CCS_NODIVIDER | CCS_NOPARENTALIGN |
                  CCS_NORESIZE | CCS_TOP;
    HWND Window;
    HRESULT hr;

    m_Flags = Flags;
    if (m_hWnd && ::GetParent(m_Paged ? m_Pager.m_hWnd : m_hWnd) == Parent)
    {
        ClearToolbar();
        return S_OK;
    }
    Close();

    if (IsVertical())
        Style |= CCS_VERT;
    Window = CreateWindowExW(WS_EX_TOOLWINDOW, TOOLBARCLASSNAMEW, NULL, Style, 0, 0, 0, 0, Parent, NULL,
                             _AtlBaseModule.GetModuleInstance(), NULL);
    if (!Window || !SubclassWindow(Window))
        return GetFailure();
    SetButtonStructSize();
    SetWindowTheme(m_hWnd, L"", L"");
    SystemParametersInfoW(SPI_GETFLATMENU, 0, &m_FlatMenus, 0);
    m_Band->AdjustForTheme(m_FlatMenus);
    if (m_Paged)
    {
        hr = CreatePager(Parent);
        if (FAILED(hr))
        {
            Close();
            return hr;
        }
    }
    UpdateImages();
    return S_OK;
}

HRESULT CMenuToolbarBase::Close()
{
    if (m_hWnd)
        DestroyWindow();
    if (m_Pager.m_hWnd)
        m_Pager.DestroyWindow();
    m_Images.Release();
    return S_OK;
}

HRESULT CMenuToolbarBase::ShowDW(BOOL Show)
{
    if (!m_hWnd)
        return S_FALSE;
    ShowWindow(Show ? SW_SHOW : SW_HIDE);
    UpdateImages();
    SystemParametersInfoW(SPI_GETFLATMENU, 0, &m_FlatMenus, 0);
    return S_OK;
}

/* The bar uses the list of the system, and does not hold it itself */
VOID CMenuToolbarBase::UpdateImages()
{
    CComPtr<IImageList> Images;

    if (IsVertical() || !(m_Flags & SMINIT_TOPLEVEL))
    {
        const BOOL Big = m_Band->UseBigIcons();

        SetPadding(4, Big ? 0 : 4);
        if (FAILED(SHGetImageList(Big ? SHIL_LARGE : SHIL_SMALL, IID_PPV_ARG(IImageList, &Images))))
            Images = NULL;
    }
    SetImageList(reinterpret_cast<HIMAGELIST>(Images.p));
    m_Images = Images;
}

VOID CMenuToolbarBase::UpdateSizes()
{
    DWORD Size;

    if (m_HasSizes || !m_hWnd)
        return;
    GetMaxSize(&m_IdealSize);
    GetIdealSize(IsVertical(), &m_IdealSize);
    Size = GetButtonSize();
    m_ItemSize.cx = GET_X_LPARAM(Size);
    m_ItemSize.cy = GET_Y_LPARAM(Size);
    m_HasSizes = TRUE;
}

HRESULT CMenuToolbarBase::GetSizes(SIZE *Min, SIZE *Max, SIZE *Integral)
{
    UpdateSizes();
    if (Min)
        *Min = m_IdealSize;
    if (Max)
        *Max = m_IdealSize;
    if (Integral)
        *Integral = m_ItemSize;
    return S_OK;
}

HRESULT CMenuToolbarBase::SetPosSize(int x, int y, int cx, int cy)
{
    if (!m_hWnd)
        return S_FALSE;
    /* The bar is as high as its entries, and the pager shows a part of it */
    SetWindowPos(NULL, x, y, cx, m_Pager.m_hWnd ? m_IdealSize.cy : cy, 0);
    if (m_Pager.m_hWnd)
        m_Pager.SetWindowPos(NULL, x, y, cx, cy, 0);
    if (IsVertical())
        SetButtonSize(cx, GET_Y_LPARAM(GetButtonSize()));
    return S_OK;
}

HRESULT CMenuToolbarBase::AddToolbarButton(TBBUTTON *Button, BOOL Last)
{
    if (!Last && IsVertical())
        Button->fsState |= TBSTATE_WRAP;
    m_HasSizes = FALSE;
    return m_hWnd && AddButtons(1, Button) ? S_OK : GetFailure();
}

HRESULT CMenuToolbarBase::AddEntry(INT Id, LPCWSTR Text, BOOL Parent, INT Image, DWORD_PTR Data, BOOL Last)
{
    TBBUTTON Button = {};

    Button.iBitmap = Image;
    Button.idCommand = Id;
    Button.fsState = TBSTATE_ENABLED;
    Button.fsStyle = BTNS_CHECKGROUP;
    if (!IsVertical())
        Button.fsStyle |= BTNS_AUTOSIZE;
    else if (Parent)
        Button.fsStyle |= BTNS_DROPDOWN;
    Button.dwData = Data;
    Button.iString = reinterpret_cast<INT_PTR>(Text);
    return AddToolbarButton(&Button, Last);
}

HRESULT CMenuToolbarBase::AddSeparator(BOOL Last)
{
    TBBUTTON Button = {};

    Button.fsState = TBSTATE_ENABLED;
    Button.fsStyle = BTNS_SEP;
    return AddToolbarButton(&Button, Last);
}

HRESULT CMenuToolbarBase::AddPlaceholder()
{
    TBBUTTON Button = {};
    WCHAR Text[128] = L"";

    LoadStringW(GetModuleHandleW(L"shell32.dll"), IDS_MENU_EMPTY, Text, _countof(Text));
    Button.iBitmap = -1;
    Button.iString = reinterpret_cast<INT_PTR>(Text);
    return AddToolbarButton(&Button, TRUE);
}

/* The data of the buttons goes here, because the site that forwards the notifications may be gone */
VOID CMenuToolbarBase::ClearToolbar()
{
    TBBUTTON Button;

    if (!m_hWnd)
        return;
    m_Clearing = TRUE;
    while (GetButton(0, &Button) && DeleteButton(0))
        FreeData(Button.dwData);
    m_Clearing = FALSE;
    m_HasSizes = FALSE;
}

LRESULT CMenuToolbarBase::OnDestroy(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    KillPopupTimer();
    ClearToolbar();
    Handled = FALSE;
    return 0;
}

LRESULT CMenuToolbarBase::DrawEntry(NMTBCUSTOMDRAW *Draw)
{
    const INT Item = static_cast<INT>(Draw->nmcd.dwItemSpec);
    const BOOL Open = m_PopupBar == this && m_PopupItem == Item;
    const BOOL Hot = (m_HotBar == this && m_HotItem == Item) || (m_HotItem < 0 && Open);
    HWND Window;

    Draw->nmcd.uItemState &= ~CDIS_HOT;
    if (Hot)
        Draw->nmcd.uItemState |= CDIS_HOT;
    if (!IsVertical() && !(m_FlatMenus && Hot))
    {
        m_Band->_GetTopLevelWindow(&Window);
        Draw->clrText = GetSysColor(GetForegroundWindow() == Window || m_PopupBar == this ? COLOR_MENUTEXT : COLOR_GRAYTEXT);
        return CDRF_DODEFAULT;
    }
    Draw->nmcd.uItemState &= ~CDIS_CHECKED;
    Draw->clrText = GetSysColor(Hot ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT);
    Draw->iListGap += 4;
    FillRect(Draw->nmcd.hdc, &Draw->nmcd.rc, GetSysColorBrush(!Hot ? COLOR_MENU : m_FlatMenus ? COLOR_MENUHILIGHT : COLOR_HIGHLIGHT));
    /* The arrow is drawn in the same color */
    SetTextColor(Draw->nmcd.hdc, Draw->clrText);
    return CDRF_NOTIFYPOSTPAINT | TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_NOMARK | TBCDRF_USECDCOLORS;
}

LRESULT CMenuToolbarBase::DrawArrow(const NMCUSTOMDRAW *Draw)
{
    TBBUTTONINFOW Info = { sizeof(Info), TBIF_STYLE };
    WCHAR Arrow[] = L"8";
    RECT Rect = Draw->rc;
    HGDIOBJ Old;

    if (static_cast<INT>(GetButtonInfo(static_cast<INT>(Draw->dwItemSpec), &Info)) < 0 || !(Info.fsStyle & BTNS_DROPDOWN))
        return TRUE;
    /* TODO: draw the arrow at the left edge, pointing left, in a mirrored menu */
    Rect.right++;
    Old = SelectObject(Draw->hdc, m_ArrowFont);
    SetBkMode(Draw->hdc, TRANSPARENT);
    DrawTextExW(Draw->hdc, Arrow, 1, &Rect, DT_NOCLIP | DT_VCENTER | DT_RIGHT | DT_SINGLELINE, NULL);
    SelectObject(Draw->hdc, Old);
    return TRUE;
}

LRESULT CMenuToolbarBase::OnCustomDraw(NMTBCUSTOMDRAW *Draw)
{
    switch (Draw->nmcd.dwDrawStage)
    {
        case CDDS_PREPAINT:
            return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            return DrawEntry(Draw);
        case CDDS_ITEMPOSTPAINT:
            return DrawArrow(&Draw->nmcd);
    }
    return CDRF_DODEFAULT;
}

HRESULT CMenuToolbarBase::OnNotify(NMHDR *Header, LRESULT *Result)
{
    NMPGCALCSIZE *Size;

    switch (Header->code)
    {
        case TBN_DELETINGBUTTON:
            if (!m_Clearing)
                FreeData(reinterpret_cast<NMTOOLBARW *>(Header)->tbButton.dwData);
            return S_OK;

        case PGN_CALCSIZE:
            Size = reinterpret_cast<NMPGCALCSIZE *>(Header);
            UpdateSizes();
            if (Size->dwFlag == PGF_CALCHEIGHT)
                Size->iHeight = m_IdealSize.cy;
            else if (Size->dwFlag == PGF_CALCWIDTH)
                Size->iWidth = m_IdealSize.cx;
            return S_OK;

        case TBN_DROPDOWN:
            return ProcessClick(reinterpret_cast<NMTOOLBARW *>(Header)->iItem);

        case NM_CUSTOMDRAW:
            *Result = OnCustomDraw(reinterpret_cast<NMTBCUSTOMDRAW *>(Header));
            return S_OK;

        case TBN_GETINFOTIPW:
            /* TODO: show the text that the owner or the folder has for the entry */
            return E_NOTIMPL;

        case NM_RELEASEDCAPTURE:
        case NM_CLICK:
        case NM_RDOWN:
        case NM_LDOWN:
        case NM_TOOLTIPSCREATED:
        case TBN_GETDISPINFOW:
        case TBN_BEGINDRAG:
        case TBN_ENDDRAG:
        case TBN_DRAGOUT:
            return S_FALSE;
    }
    return S_OK;
}

HRESULT CMenuToolbarBase::OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    LRESULT Answer = 0;
    HRESULT hr = S_FALSE;

    if (Message == WM_COMMAND)
        hr = S_OK;
    else if (Message == WM_NOTIFY)
        hr = OnNotify(reinterpret_cast<NMHDR *>(lParam), &Answer);
    else if (Message == WM_WININICHANGE && wParam == SPI_SETFLATMENU)
        SystemParametersInfoW(SPI_GETFLATMENU, 0, &m_FlatMenus, 0);
    if (Result)
        *Result = Answer;
    return hr;
}

LRESULT CMenuToolbarBase::OnParentMessage(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    LRESULT Result;

    Handled = OnWinEvent(m_hWnd, Message, wParam, lParam, &Result) != S_FALSE;
    return Result;
}
