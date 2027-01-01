/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The size of the internet toolbar: the strip the user drags and what the rebar and the system tell
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

LONG CInternetToolbar::GetRebarHeight()
{
    RECT Rect = {};

    ::GetWindowRect(m_Rebar, &Rect);
    return Rect.bottom - Rect.top;
}

LRESULT CInternetToolbar::OnSize(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    /* The rebar knows the height its rows need */
    if (wParam != SIZE_MINIMIZED)
        ::SetWindowPos(m_Rebar, NULL, 0, 0, LOWORD(lParam), GetRebarHeight(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return 0;
}

LRESULT CInternetToolbar::OnSetCursor(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    if (m_Locked || (HWND)wParam != m_hWnd || LOWORD(lParam) != HTCLIENT)
    {
        Handled = FALSE;
        return 0;
    }
    SetCursor(LoadCursorW(NULL, IDC_SIZENS));
    return TRUE;
}

/* The rebar covers all of the window but the strip that an unlocked toolbar has below it */
LRESULT CInternetToolbar::OnButtonDown(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    if (m_Locked || (wParam & MK_CONTROL))
    {
        Handled = FALSE;
        return 0;
    }
    m_SizingStart = GET_Y_LPARAM(GetMessagePos());
    m_SizingHeight = GetRebarHeight();
    m_Sizing = TRUE;
    SetCapture();
    return 0;
}

LRESULT CInternetToolbar::OnMouseMove(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    LONG Wanted, Height, RowHeight;
    UINT Rows;
    RECT Rect;

    if (!m_Sizing)
        return 0;

    /* The height changes by whole rows. The number of rows less one names a band, half of the row of that band decides */
    Wanted = max(m_SizingHeight + GET_Y_LPARAM(GetMessagePos()) - m_SizingStart, 0);
    Height = GetRebarHeight();
    Rows = (UINT)::SendMessageW(m_Rebar, RB_GETROWCOUNT, 0, 0);
    RowHeight = Rows ? (LONG)::SendMessageW(m_Rebar, RB_GETROWHEIGHT, Rows - 1, 0) : 0;
    if (abs(Wanted - Height) <= RowHeight / 2)
        return 0;

    ::GetClientRect(m_Rebar, &Rect);
    Rect.bottom = Wanted;
    ::SendMessageW(m_Rebar, RB_SIZETORECT, 0, (LPARAM)&Rect);
    if (GetRebarHeight() != Height)
        SetDirty();
    return 0;
}

LRESULT CInternetToolbar::OnButtonUp(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    OnMouseMove(Message, wParam, lParam, Handled);
    StopSizing();
    return 0;
}

LRESULT CInternetToolbar::OnCaptureChanged(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    m_Sizing = FALSE;
    return 0;
}

void CInternetToolbar::StopSizing()
{
    if (!m_Sizing)
        return;
    m_Sizing = FALSE;
    ReleaseCapture();
}

LRESULT CInternetToolbar::OnAllowCustomize(UINT Id, NMHDR *Header, BOOL &Handled)
{
    return TRUE;
}

LRESULT CInternetToolbar::OnNotify(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    NMHDR *Header = reinterpret_cast<NMHDR *>(lParam);
    NMREBARAUTOBREAK *AutoBreak = reinterpret_cast<NMREBARAUTOBREAK *>(lParam);
    LRESULT Result = 0;

    if (Header->hwndFrom != m_Rebar)
    {
        Handled = OnWinEvent(Header->hwndFrom, Message, wParam, lParam, &Result) == S_OK;
        return Result;
    }

    /* TODO: a band is not asked for its drop target and does not hear of its chevron */
    switch (Header->code)
    {
        case RBN_HEIGHTCHANGE:
            if (!m_Loading && !m_Arranging)
                UpdateBorder();
            return 0;

        case RBN_LAYOUTCHANGED:
            SetDirty();
            return 0;

        case RBN_BEGINDRAG:
            /* TODO: the policies that forbid to move the bands are not read */
            return m_Locked;

        case RBN_AUTOBREAK:
            if (AutoBreak->fStyleCurrent & RBBS_BREAK)
                AutoBreak->fAutoBreak = FALSE;
            return 0;

        default:
            Handled = FALSE;
            return 0;
    }
}

/* The rebar and every band draw with the system's colors and settings */
LRESULT CInternetToolbar::OnSystemChange(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    LRESULT Unused;

    ::SendMessageW(m_Rebar, Message, wParam, lParam);
    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
    {
        CComPtr<CToolbarBand> Band = m_Bands[Id];

        if (Band)
            Band->RelayMessage(FALSE, m_hWnd, Message, wParam, lParam, &Unused);
    }
    return 0;
}
