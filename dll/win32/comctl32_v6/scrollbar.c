/*
 * Scroll bar control
 *
 * Copyright 1993 Martin Ayotte
 * Copyright 1994, 1996 Alexandre Julliard
 * Copyright (c) 2015 Mark Harmstone
 * Copyright 2026 Ahmed ARIF
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "commctrl.h"
#include "uxtheme.h"
#include "vssym32.h"
#include "oleacc.h"

#include "wine/debug.h"

#include "comctl32.h"
#ifdef __LIBERNT__
#include <libernt/lntspi.h>
#include <libernt/undocuser.h>
#endif

WINE_DEFAULT_DEBUG_CHANNEL(scroll);

#define SCROLL_MIN_RECT  4
#define SCROLL_MIN_THUMB 17
#define SCROLL_FIRST_DELAY   200
#define SCROLL_REPEAT_DELAY  50
#define SCROLL_TIMER   1

typedef struct
{
    HWND hwnd;
    INT cur_val;
    INT min_val;
    INT max_val;
    INT page;
    UINT flags;
    HTHEME theme;
    enum SCROLL_HITTEST hit_test;
    enum SCROLL_HITTEST hot;
    BOOL tracking_vertical;
    BOOL moving_thumb;
    BOOL timer_running;
    INT thumb_pos;
    INT thumb_val;
    POINT prev_pt;
    INT track_thumb_pos;
    INT last_click_pos;
    INT last_mouse_pos;
} SCROLLBAR_INFO;

#ifdef __LIBERNT__
/* A Kvantum theme can drop the scroll arrows and raise the minimum thumb, as user32's control honours */
static INT scroll_arrow_size( const SCROLLBAR_INFO *info, BOOL vertical, INT *min_thumb )
{
    LNTSCROLLMETRICS lnt = { sizeof(lnt) };
    UINT dpi = GetDpiForWindow( info->hwnd );

    if (!SystemParametersInfoW( SPI_GETLNTSCROLLMETRICS, 0, &lnt, 0 )) ZeroMemory( &lnt, sizeof(lnt) );
    *min_thumb = max( MulDiv( SCROLL_MIN_THUMB, dpi, USER_DEFAULT_SCREEN_DPI ),
                      MulDiv( lnt.iMinThumb, dpi, USER_DEFAULT_SCREEN_DPI ) );
    return lnt.bNoArrows ? 0 : GetSystemMetricsForDpi(vertical ? SM_CYVSCROLL : SM_CXHSCROLL, dpi);
}
#endif

static BOOL scroll_get_rect( const SCROLLBAR_INFO *info, RECT *rect, INT *arrow_size,
                             INT *thumb_size, INT *thumb_pos )
{
    UINT dpi = GetDpiForWindow( info->hwnd );
    INT min_rect = MulDiv( SCROLL_MIN_RECT, dpi, USER_DEFAULT_SCREEN_DPI );
    INT pixels, min_thumb_size, arrow;
    BOOL vertical = (GetWindowLongW( info->hwnd, GWL_STYLE ) & SBS_VERT) != 0;

    GetClientRect( info->hwnd, rect );
    pixels = vertical ? rect->bottom - rect->top : rect->right - rect->left;
#ifdef __LIBERNT__
    arrow = scroll_arrow_size( info, vertical, &min_thumb_size );
#else
    arrow = GetSystemMetricsForDpi( vertical ? SM_CYVSCROLL : SM_CXHSCROLL, dpi );
#endif

    if (pixels <= 2 * arrow + min_rect)
    {
        *arrow_size = pixels > min_rect ? (pixels - min_rect) / 2 : 0;
        *thumb_pos = *thumb_size = 0;
        return vertical;
    }

    *arrow_size = arrow;
    pixels -= 2 * arrow;

    if (info->page)
    {
        *thumb_size = MulDiv( pixels, info->page, info->max_val - info->min_val + 1 );
#ifndef __LIBERNT__
        min_thumb_size = MulDiv( SCROLL_MIN_THUMB, GetDpiForWindow( info->hwnd ), USER_DEFAULT_SCREEN_DPI );
#endif
        if (*thumb_size < min_thumb_size) *thumb_size = min_thumb_size;
    }
#ifdef __LIBERNT__
    else *thumb_size = max( arrow, min_thumb_size );
#else
    else *thumb_size = arrow;
#endif

    if ((pixels -= *thumb_size) < 0 || (info->flags & ESB_DISABLE_BOTH) == ESB_DISABLE_BOTH)
    {
        *thumb_pos = *thumb_size = 0;
    }
    else
    {
        INT max = info->max_val - max( info->page - 1, 0 );

        if (info->min_val >= max)
            *thumb_pos = *arrow_size;
        else
            *thumb_pos = *arrow_size + MulDiv( pixels, info->cur_val - info->min_val, max - info->min_val );
    }
    return vertical;
}

static UINT scroll_get_thumb_val( const SCROLLBAR_INFO *info, const RECT *rect, BOOL vertical, INT pos )
{
    INT thumb_size, min_thumb_size, pixels, range, arrow;

#ifdef __LIBERNT__
    arrow = scroll_arrow_size( info, vertical, &min_thumb_size );
#else
    arrow = GetSystemMetrics( vertical ? SM_CYVSCROLL : SM_CXHSCROLL );
#endif
    pixels = vertical ? rect->bottom - rect->top : rect->right - rect->left;
    pixels -= 2 * arrow;
    if (pixels <= 0) return info->min_val;

    if (info->page)
    {
        thumb_size = MulDiv( pixels, info->page, info->max_val - info->min_val + 1 );
#ifndef __LIBERNT__
        min_thumb_size = MulDiv( SCROLL_MIN_THUMB, GetDpiForWindow( info->hwnd ), USER_DEFAULT_SCREEN_DPI );
#endif
        if (thumb_size < min_thumb_size) thumb_size = min_thumb_size;
    }
#ifdef __LIBERNT__
    else thumb_size = max( arrow, min_thumb_size );
#else
    else thumb_size = arrow;
#endif

    if ((pixels -= thumb_size) <= 0) return info->min_val;

    pos = max( 0, pos - arrow );
    if (pos > pixels) pos = pixels;

    if (!info->page)
        range = info->max_val - info->min_val;
    else
        range = info->max_val - info->min_val - info->page + 1;

    return info->min_val + MulDiv( pos, range, pixels );
}

static void scroll_draw_arrows_classic( HDC hdc, UINT flags, const RECT *rect, INT arrow_size, BOOL vertical,
                                        BOOL top_pressed, BOOL bottom_pressed )
{
    RECT r = *rect;

    if (vertical) r.bottom = r.top + arrow_size;
    else r.right = r.left + arrow_size;
    DrawFrameControl( hdc, &r, DFC_SCROLL, (vertical ? DFCS_SCROLLUP : DFCS_SCROLLLEFT)
                      | (top_pressed ? (DFCS_PUSHED | DFCS_FLAT) : 0)
                      | (flags & ESB_DISABLE_LTUP ? DFCS_INACTIVE : 0) );

    r = *rect;
    if (vertical) r.top = r.bottom - arrow_size;
    else r.left = r.right - arrow_size;
    DrawFrameControl( hdc, &r, DFC_SCROLL, (vertical ? DFCS_SCROLLDOWN : DFCS_SCROLLRIGHT)
                      | (bottom_pressed ? (DFCS_PUSHED | DFCS_FLAT) : 0)
                      | (flags & ESB_DISABLE_RTDN ? DFCS_INACTIVE : 0) );
}

static void scroll_draw_interior_classic( const SCROLLBAR_INFO *info, HDC hdc, const RECT *rect, INT arrow_size,
                                          INT thumb_size, INT thumb_pos, BOOL vertical,
                                          BOOL top_selected, BOOL bottom_selected )
{
    HPEN pen, old_pen;
    HBRUSH brush, old_brush;
    RECT r = *rect;

    brush = (HBRUSH)SendMessageW( GetParent( info->hwnd ), WM_CTLCOLORSCROLLBAR, (WPARAM)hdc, (LPARAM)info->hwnd );
    pen = CreatePen( PS_SOLID, 1, GetSysColor( COLOR_WINDOWFRAME ) );
    old_pen = SelectObject( hdc, pen );
    old_brush = SelectObject( hdc, brush );

    if (vertical)
    {
        r.top += arrow_size;
        r.bottom -= arrow_size;
    }
    else
    {
        r.left += arrow_size;
        r.right -= arrow_size;
    }

    if (!thumb_size)
    {
        PatBlt( hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, PATCOPY );
    }
    else
    {
        if (vertical)
        {
            PatBlt( hdc, r.left, r.top, r.right - r.left, thumb_pos - arrow_size,
                    top_selected ? 0x0f0000 : PATCOPY );
            r.top += thumb_pos - arrow_size;
            PatBlt( hdc, r.left, r.top + thumb_size, r.right - r.left, r.bottom - r.top - thumb_size,
                    bottom_selected ? 0x0f0000 : PATCOPY );
            r.bottom = r.top + thumb_size;
        }
        else
        {
            PatBlt( hdc, r.left, r.top, thumb_pos - arrow_size, r.bottom - r.top,
                    top_selected ? 0x0f0000 : PATCOPY );
            r.left += thumb_pos - arrow_size;
            PatBlt( hdc, r.left + thumb_size, r.top, r.right - r.left - thumb_size, r.bottom - r.top,
                    bottom_selected ? 0x0f0000 : PATCOPY );
            r.right = r.left + thumb_size;
        }

        SelectObject( hdc, GetSysColorBrush( COLOR_BTNFACE ) );
        Rectangle( hdc, r.left + 1, r.top + 1, r.right - 1, r.bottom - 1 );
        DrawEdge( hdc, &r, EDGE_RAISED, BF_RECT );
    }

    SelectObject( hdc, old_pen );
    SelectObject( hdc, old_brush );
    DeleteObject( pen );
}

static BOOL scroll_theme_has_state( HTHEME theme, int part, int state )
{
    int image_count = 0;

    return SUCCEEDED(GetThemeInt( theme, part, 0, TMT_IMAGECOUNT, &image_count )) && image_count >= state;
}

static int scroll_track_state( const SCROLLBAR_INFO *info, HTHEME theme, enum SCROLL_HITTEST hit_test, enum SCROLL_HITTEST part_hit,
                               int part, BOOL vertical, BOOL disabled )
{
    int state = SCRBS_NORMAL;

    if (disabled) return SCRBS_DISABLED;

    if (vertical == info->tracking_vertical && hit_test == info->hit_test && GetCapture() == info->hwnd)
    {
        if (hit_test == part_hit) state = SCRBS_PRESSED;
    }
    else if (hit_test == part_hit) state = SCRBS_HOT;

    if (part_hit == SCROLL_THUMB && info->moving_thumb) state = SCRBS_PRESSED;

    if (hit_test != SCROLL_NOWHERE && state == SCRBS_NORMAL && scroll_theme_has_state( theme, part, SCRBS_HOVER ))
        state = SCRBS_HOVER;
    return state;
}

static int scroll_arrow_state( const SCROLLBAR_INFO *info, HTHEME theme, enum SCROLL_HITTEST hit_test, BOOL top,
                               BOOL vertical, BOOL disabled )
{
    static const int states[2][2][4] =
    {
        { { ABS_RIGHTNORMAL, ABS_RIGHTHOT, ABS_RIGHTPRESSED, ABS_RIGHTDISABLED },
          { ABS_LEFTNORMAL, ABS_LEFTHOT, ABS_LEFTPRESSED, ABS_LEFTDISABLED } },
        { { ABS_DOWNNORMAL, ABS_DOWNHOT, ABS_DOWNPRESSED, ABS_DOWNDISABLED },
          { ABS_UPNORMAL, ABS_UPHOT, ABS_UPPRESSED, ABS_UPDISABLED } }
    };
    static const int hover[2][2] =
    {
        { ABS_RIGHTHOVER, ABS_LEFTHOVER },
        { ABS_DOWNHOVER, ABS_UPHOVER }
    };
    enum SCROLL_HITTEST part_hit = top ? SCROLL_TOP_ARROW : SCROLL_BOTTOM_ARROW;
    const int *set = states[vertical ? 1 : 0][top ? 1 : 0];
    int state = set[0];

    if (disabled) return set[3];

    if (vertical == info->tracking_vertical && hit_test == info->hit_test && GetCapture() == info->hwnd)
    {
        if (hit_test == part_hit) state = set[2];
    }
    else if (hit_test == part_hit) state = set[1];

    if (hit_test != SCROLL_NOWHERE && state == set[0] &&
        scroll_theme_has_state( theme, SBP_ARROWBTN, hover[vertical ? 1 : 0][top ? 1 : 0] ))
        state = hover[vertical ? 1 : 0][top ? 1 : 0];
    return state;
}

static void scroll_draw_themed( const SCROLLBAR_INFO *info, HDC hdc, enum SCROLL_HITTEST hit_test, const RECT *rect,
                                INT arrow_size, INT thumb_pos, INT thumb_size, BOOL vertical )
{
    HTHEME theme = info->theme;
    BOOL disabled = !IsWindowEnabled( info->hwnd );
    int upper_state, lower_state, thumb_state;
    HBRUSH track_brush;
    RECT part;
    SIZE gripper;
    MARGINS margins;
    int upper_part = vertical ? SBP_UPPERTRACKVERT : SBP_UPPERTRACKHORZ;
    int lower_part = vertical ? SBP_LOWERTRACKVERT : SBP_LOWERTRACKHORZ;
    int thumb_part = vertical ? SBP_THUMBBTNVERT : SBP_THUMBBTNHORZ;
    int gripper_part = vertical ? SBP_GRIPPERVERT : SBP_GRIPPERHORZ;

    track_brush = (HBRUSH)SendMessageW( GetParent( info->hwnd ), WM_CTLCOLORSCROLLBAR, (WPARAM)hdc, (LPARAM)info->hwnd );

    upper_state = scroll_track_state( info, theme, hit_test, SCROLL_TOP_RECT, upper_part, vertical, disabled );
    lower_state = scroll_track_state( info, theme, hit_test, SCROLL_BOTTOM_RECT, lower_part, vertical, disabled );
    thumb_state = scroll_track_state( info, theme, hit_test, SCROLL_THUMB, thumb_part, vertical, disabled );

#ifdef __LIBERNT__
    /* A translucent theme thumb or track shows the parent, as the user32 control draws it */
    if (IsThemeBackgroundPartiallyTransparent( theme, thumb_part, thumb_state ) ||
        IsThemeBackgroundPartiallyTransparent( theme, upper_part, upper_state ))
    {
        DrawThemeParentBackground( info->hwnd, hdc, (RECT *)rect );
        track_brush = NULL;
    }
    if (arrow_size)
    {
#endif
    part = *rect;
    if (vertical) part.bottom = part.top + arrow_size;
    else part.right = part.left + arrow_size;
    DrawThemeBackground( theme, hdc, SBP_ARROWBTN,
                         scroll_arrow_state( info, theme, hit_test, TRUE, vertical, disabled ), &part, NULL );

    part = *rect;
    if (vertical) part.top = part.bottom - arrow_size;
    else part.left = part.right - arrow_size;
    DrawThemeBackground( theme, hdc, SBP_ARROWBTN,
                         scroll_arrow_state( info, theme, hit_test, FALSE, vertical, disabled ), &part, NULL );
#ifdef __LIBERNT__
    }
#endif

    part = *rect;
    if (thumb_pos > 0)
    {
        if (vertical)
        {
            part.top = rect->top + arrow_size;
            part.bottom = rect->top + thumb_pos;
        }
        else
        {
            part.left = rect->left + arrow_size;
            part.right = rect->left + thumb_pos;
        }
        if (track_brush) FillRect( hdc, &part, track_brush );
        else DrawThemeBackground( theme, hdc, upper_part, upper_state, &part, NULL );
    }

    part = *rect;
    if (thumb_size > 0)
    {
        if (vertical)
        {
            part.top = rect->top + thumb_pos;
            part.bottom = part.top + thumb_size;
        }
        else
        {
            part.left = rect->left + thumb_pos;
            part.right = part.left + thumb_size;
        }
        DrawThemeBackground( theme, hdc, thumb_part, thumb_state, &part, NULL );

        if (SUCCEEDED(GetThemePartSize( theme, hdc, gripper_part, thumb_state, NULL, TS_DRAW, &gripper )) &&
            SUCCEEDED(GetThemeMargins( theme, hdc, thumb_part, thumb_state, TMT_CONTENTMARGINS, &part, &margins )))
        {
            if (vertical ? gripper.cy <= thumb_size - margins.cyTopHeight - margins.cyBottomHeight
                         : gripper.cx <= thumb_size - margins.cxLeftWidth - margins.cxRightWidth)
                DrawThemeBackground( theme, hdc, gripper_part, thumb_state, &part, NULL );
        }
    }

    part = *rect;
    if (vertical)
    {
        part.bottom = rect->bottom - arrow_size;
        part.top = thumb_size > 0 ? rect->top + thumb_pos + thumb_size : rect->top + arrow_size;
    }
    else
    {
        part.right = rect->right - arrow_size;
        part.left = thumb_size > 0 ? rect->left + thumb_pos + thumb_size : rect->left + arrow_size;
    }
    if (vertical ? part.bottom > part.top : part.right > part.left)
    {
        if (track_brush) FillRect( hdc, &part, track_brush );
        else DrawThemeBackground( theme, hdc, lower_part, lower_state, &part, NULL );
    }
}

static void scroll_draw( SCROLLBAR_INFO *info, HDC hdc, enum SCROLL_HITTEST hit_test, BOOL arrows, BOOL interior )
{
    DWORD style = GetWindowLongW( info->hwnd, GWL_STYLE );
    INT arrow_size, thumb_size, thumb_pos;
    BOOL vertical, captured;
    RECT rect;

    if (!IsWindowVisible( info->hwnd ) || IsIconic( info->hwnd ))
        return;

    if (style & (SBS_SIZEGRIP | SBS_SIZEBOX))
    {
        GetClientRect( info->hwnd, &rect );
        if (info->theme)
        {
            FillRect( hdc, &rect, GetSysColorBrush( COLOR_BTNFACE ) );
            DrawThemeBackground( info->theme, hdc, SBP_SIZEBOX,
                                 (style & SBS_SIZEBOXTOPLEFTALIGN) ? SZB_TOPLEFTALIGN : SZB_RIGHTALIGN, &rect, NULL );
        }
        else if (style & SBS_SIZEGRIP)
        {
            UINT dpi = GetDpiForWindow( info->hwnd );
            FillRect( hdc, &rect, GetSysColorBrush( COLOR_BTNFACE ) );
            rect.left = max( rect.left, rect.right - GetSystemMetricsForDpi( SM_CXVSCROLL, dpi ) - GetSystemMetricsForDpi( SM_CXBORDER, dpi ) );
            rect.top = max( rect.top, rect.bottom - GetSystemMetricsForDpi( SM_CYHSCROLL, dpi ) - GetSystemMetricsForDpi( SM_CYBORDER, dpi ) );
            DrawFrameControl( hdc, &rect, DFC_SCROLL, DFCS_SCROLLSIZEGRIP );
        }
        else
        {
            FillRect( hdc, &rect, GetSysColorBrush( COLOR_BTNFACE ) );
        }
        return;
    }

    vertical = scroll_get_rect( info, &rect, &arrow_size, &thumb_size, &thumb_pos );
    if (info->moving_thumb)
    {
        INT max_size = vertical ? rect.bottom - rect.top : rect.right - rect.left;

        max_size -= arrow_size + thumb_size;
        thumb_pos = info->thumb_pos;
        if (thumb_pos < arrow_size) thumb_pos = arrow_size;
        else if (thumb_pos > max_size) thumb_pos = max_size;
    }

    if (IsRectEmpty( &rect ))
        return;

    if (info->theme)
    {
        scroll_draw_themed( info, hdc, hit_test, &rect, arrow_size, thumb_pos, thumb_size, vertical );
    }
    else
    {
        captured = vertical == info->tracking_vertical && GetCapture() == info->hwnd;
        if (arrows && arrow_size)
            scroll_draw_arrows_classic( hdc, info->flags, &rect, arrow_size, vertical,
                                        captured && hit_test == info->hit_test && hit_test == SCROLL_TOP_ARROW,
                                        captured && hit_test == info->hit_test && hit_test == SCROLL_BOTTOM_ARROW );
        if (interior)
            scroll_draw_interior_classic( info, hdc, &rect, arrow_size, thumb_size, thumb_pos, vertical,
                                          captured && hit_test == info->hit_test && hit_test == SCROLL_TOP_RECT,
                                          captured && hit_test == info->hit_test && hit_test == SCROLL_BOTTOM_RECT );
    }

    if (info->hwnd == GetFocus())
    {
        if (vertical) SetCaretPos( rect.top + 1, thumb_pos + 1 );
        else SetCaretPos( thumb_pos + 1, rect.top + 1 );
    }
}

static void scroll_refresh( SCROLLBAR_INFO *info, BOOL arrows, BOOL interior )
{
    HDC hdc = GetDCEx( info->hwnd, 0, DCX_CACHE );

    if (!hdc) return;
    scroll_draw( info, hdc, info->hot, arrows, interior );
    ReleaseDC( info->hwnd, hdc );
}

static BOOL scroll_point_in_rect( const RECT *r, POINT pt, BOOL vertical )
{
    RECT rect = *r;
    INT width;

    if (vertical)
    {
        width = r->right - r->left;
        InflateRect( &rect, width * 8, width * 2 );
    }
    else
    {
        width = r->bottom - r->top;
        InflateRect( &rect, width * 2, width * 8 );
    }
    return PtInRect( &rect, pt );
}

static enum SCROLL_HITTEST scroll_hit_test( const SCROLLBAR_INFO *info, POINT pt, BOOL dragging )
{
    INT arrow_size, thumb_size, thumb_pos;
    BOOL vertical;
    RECT rect;

    vertical = scroll_get_rect( info, &rect, &arrow_size, &thumb_size, &thumb_pos );

    if ((dragging && !scroll_point_in_rect( &rect, pt, vertical )) || !PtInRect( &rect, pt ))
        return SCROLL_NOWHERE;

    if (vertical)
    {
        if (pt.y < rect.top + arrow_size) return SCROLL_TOP_ARROW;
        if (pt.y >= rect.bottom - arrow_size) return SCROLL_BOTTOM_ARROW;
        if (!thumb_size) return SCROLL_TOP_RECT;
        pt.y -= rect.top;
        if (pt.y < thumb_pos) return SCROLL_TOP_RECT;
        if (pt.y >= thumb_pos + thumb_size) return SCROLL_BOTTOM_RECT;
    }
    else
    {
        if (pt.x < rect.left + arrow_size) return SCROLL_TOP_ARROW;
        if (pt.x >= rect.right - arrow_size) return SCROLL_BOTTOM_ARROW;
        if (!thumb_size) return SCROLL_TOP_RECT;
        pt.x -= rect.left;
        if (pt.x < thumb_pos) return SCROLL_TOP_RECT;
        if (pt.x >= thumb_pos + thumb_size) return SCROLL_BOTTOM_RECT;
    }
    return SCROLL_THUMB;
}

static POINT scroll_clip_pos( const RECT *rect, POINT pt )
{
    if (pt.x < rect->left) pt.x = rect->left;
    else if (pt.x > rect->right) pt.x = rect->right;

    if (pt.y < rect->top) pt.y = rect->top;
    else if (pt.y > rect->bottom) pt.y = rect->bottom;

    return pt;
}

static BOOL scroll_alive( HWND hwnd, const SCROLLBAR_INFO *info )
{
    return IsWindow( hwnd ) && (const SCROLLBAR_INFO *)GetWindowLongPtrW( hwnd, 0 ) == info;
}

static void scroll_update_timer( SCROLLBAR_INFO *info, enum SCROLL_HITTEST hit_test, UINT msg, UINT code, BOOL vertical )
{
    if (hit_test == info->hit_test)
    {
        if (!info->timer_running || msg == WM_LBUTTONDOWN || msg == WM_TIMER)
        {
            info->timer_running = TRUE;
            SetTimer( info->hwnd, SCROLL_TIMER, msg == WM_LBUTTONDOWN ? SCROLL_FIRST_DELAY : SCROLL_REPEAT_DELAY, NULL );
            SendMessageW( GetParent( info->hwnd ), vertical ? WM_VSCROLL : WM_HSCROLL, code, (LPARAM)info->hwnd );
        }
    }
    else
    {
        info->timer_running = FALSE;
        KillTimer( info->hwnd, SCROLL_TIMER );
    }
}

static BOOL scroll_handle_event( SCROLLBAR_INFO *info, UINT msg, POINT pt )
{
    HWND hwnd = info->hwnd, owner = GetParent( hwnd );
    INT arrow_size, thumb_size, thumb_pos;
    enum SCROLL_HITTEST hit_test;
    TRACKMOUSEEVENT tme;
    BOOL vertical;
    RECT rect;
    HDC hdc;

    if (info->hit_test == SCROLL_NOWHERE && msg != WM_LBUTTONDOWN && msg != WM_MOUSEMOVE && msg != WM_MOUSELEAVE)
        return TRUE;

    if (GetWindowLongW( hwnd, GWL_STYLE ) & (SBS_SIZEGRIP | SBS_SIZEBOX))
    {
        switch (msg)
        {
        case WM_LBUTTONDOWN:
            HideCaret( hwnd );
            SetCapture( hwnd );
            info->prev_pt = pt;
            info->hit_test = SCROLL_THUMB;
            break;
        case WM_MOUSEMOVE:
            info->prev_pt = pt;
            break;
        case WM_LBUTTONUP:
            ReleaseCapture();
            info->hit_test = SCROLL_NOWHERE;
            if (hwnd == GetFocus()) ShowCaret( hwnd );
            break;
        }
        return TRUE;
    }

    hdc = GetDCEx( hwnd, 0, DCX_CACHE );
    vertical = scroll_get_rect( info, &rect, &arrow_size, &thumb_size, &thumb_pos );

    switch (msg)
    {
    case WM_LBUTTONDOWN:
        HideCaret( hwnd );
        info->tracking_vertical = vertical;
        info->hit_test = hit_test = scroll_hit_test( info, pt, FALSE );
        info->last_click_pos = vertical ? pt.y - rect.top : pt.x - rect.left;
        info->last_mouse_pos = info->last_click_pos;
        info->track_thumb_pos = thumb_pos;
        info->prev_pt = pt;
        if (GetWindowLongW( hwnd, GWL_STYLE ) & WS_TABSTOP) SetFocus( hwnd );
        SetCapture( hwnd );
        break;

    case WM_MOUSEMOVE:
        hit_test = scroll_hit_test( info, pt, vertical == info->tracking_vertical && GetCapture() == hwnd );
        info->prev_pt = pt;
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_QUERY;
        TrackMouseEvent( &tme );
        if (!(tme.dwFlags & TME_LEAVE) || tme.hwndTrack != hwnd)
        {
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent( &tme );
        }
        break;

    case WM_MOUSELEAVE:
        hit_test = SCROLL_NOWHERE;
        break;

    case WM_LBUTTONUP:
        hit_test = SCROLL_NOWHERE;
        ReleaseCapture();
        if (hwnd == GetFocus()) ShowCaret( hwnd );
        break;

    case WM_TIMER:
        pt = info->prev_pt;
        hit_test = scroll_hit_test( info, pt, FALSE );
        break;

    default:
        ReleaseDC( hwnd, hdc );
        return TRUE;
    }

    info->hot = hit_test;

    switch (info->hit_test)
    {
    case SCROLL_NOWHERE:
        if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE)
            scroll_draw( info, hdc, hit_test, TRUE, TRUE );
        break;

    case SCROLL_TOP_ARROW:
        scroll_draw( info, hdc, hit_test, TRUE, FALSE );
        scroll_update_timer( info, hit_test, msg, SB_LINEUP, vertical );
        break;

    case SCROLL_TOP_RECT:
        scroll_draw( info, hdc, hit_test, FALSE, TRUE );
        scroll_update_timer( info, hit_test, msg, SB_PAGEUP, vertical );
        break;

    case SCROLL_THUMB:
        if (msg == WM_LBUTTONDOWN)
        {
            info->thumb_pos = info->track_thumb_pos + info->last_mouse_pos - info->last_click_pos;
            info->thumb_val = scroll_get_thumb_val( info, &rect, vertical, info->thumb_pos );
            if (!info->moving_thumb)
            {
                info->moving_thumb = TRUE;
                scroll_draw( info, hdc, hit_test, FALSE, TRUE );
            }
        }
        else if (msg == WM_LBUTTONUP)
        {
            scroll_draw( info, hdc, SCROLL_NOWHERE, FALSE, TRUE );
        }
        else if (msg == WM_MOUSEMOVE)
        {
            INT pos;

            if (!scroll_point_in_rect( &rect, pt, vertical )) pos = info->last_click_pos;
            else
            {
                pt = scroll_clip_pos( &rect, pt );
                pos = vertical ? pt.y - rect.top : pt.x - rect.left;
            }
            if (pos != info->last_mouse_pos || !info->moving_thumb)
            {
                info->last_mouse_pos = pos;
                info->thumb_pos = info->track_thumb_pos + pos - info->last_click_pos;
                info->thumb_val = scroll_get_thumb_val( info, &rect, vertical, info->thumb_pos );
                info->moving_thumb = TRUE;
                SendMessageW( owner, vertical ? WM_VSCROLL : WM_HSCROLL,
                              MAKEWPARAM( SB_THUMBTRACK, info->thumb_val ), (LPARAM)hwnd );
                if (!scroll_alive( hwnd, info ))
                {
                    ReleaseDC( hwnd, hdc );
                    return FALSE;
                }
                scroll_draw( info, hdc, hit_test, FALSE, TRUE );
            }
        }
        break;

    case SCROLL_BOTTOM_RECT:
        scroll_draw( info, hdc, hit_test, FALSE, TRUE );
        scroll_update_timer( info, hit_test, msg, SB_PAGEDOWN, vertical );
        break;

    case SCROLL_BOTTOM_ARROW:
        scroll_draw( info, hdc, hit_test, TRUE, FALSE );
        scroll_update_timer( info, hit_test, msg, SB_LINEDOWN, vertical );
        break;
    }

    if (!scroll_alive( hwnd, info ))
    {
        ReleaseDC( hwnd, hdc );
        return FALSE;
    }

    if (msg == WM_LBUTTONDOWN && hit_test == SCROLL_THUMB)
    {
        UINT val = scroll_get_thumb_val( info, &rect, vertical,
                                         info->track_thumb_pos + info->last_mouse_pos - info->last_click_pos );
        SendMessageW( owner, vertical ? WM_VSCROLL : WM_HSCROLL, MAKEWPARAM( SB_THUMBTRACK, val ), (LPARAM)hwnd );
        if (!scroll_alive( hwnd, info ))
        {
            ReleaseDC( hwnd, hdc );
            return FALSE;
        }
    }

    if (msg == WM_LBUTTONUP)
    {
        BOOL thumb = info->hit_test == SCROLL_THUMB;
        UINT val = scroll_get_thumb_val( info, &rect, vertical,
                                         info->track_thumb_pos + info->last_mouse_pos - info->last_click_pos );

        info->hit_test = SCROLL_NOWHERE;
        info->moving_thumb = FALSE;
        info->timer_running = FALSE;
        info->hot = SCROLL_NOWHERE;
        KillTimer( hwnd, SCROLL_TIMER );

        if (thumb)
            SendMessageW( owner, vertical ? WM_VSCROLL : WM_HSCROLL, MAKEWPARAM( SB_THUMBPOSITION, val ), (LPARAM)hwnd );
        if (scroll_alive( hwnd, info ))
            SendMessageW( owner, vertical ? WM_VSCROLL : WM_HSCROLL, SB_ENDSCROLL, (LPARAM)hwnd );
        if (!scroll_alive( hwnd, info ))
        {
            ReleaseDC( hwnd, hdc );
            return FALSE;
        }
        scroll_draw( info, hdc, SCROLL_NOWHERE, TRUE, TRUE );
    }

    ReleaseDC( hwnd, hdc );
    return TRUE;
}

static void scroll_track( SCROLLBAR_INFO *info, POINT pt )
{
    HWND hwnd = info->hwnd;
    MSG msg;

    if (!scroll_handle_event( info, WM_LBUTTONDOWN, pt ))
    {
        ReleaseCapture();
        return;
    }

    do
    {
        if (!GetMessageW( &msg, 0, 0, 0 )) break;
        if (CallMsgFilterW( &msg, MSGF_SCROLLBAR )) continue;
        if (msg.message == WM_LBUTTONUP || msg.message == WM_MOUSEMOVE || msg.message == WM_MOUSELEAVE ||
            (msg.message == WM_TIMER && msg.hwnd == hwnd && msg.wParam == SCROLL_TIMER))
        {
            pt.x = (short)LOWORD( msg.lParam );
            pt.y = (short)HIWORD( msg.lParam );
            if (!scroll_handle_event( info, msg.message, pt ))
            {
                ReleaseCapture();
                break;
            }
        }
        else
        {
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
        if (!scroll_alive( hwnd, info ))
        {
            ReleaseCapture();
            break;
        }
    } while (msg.message != WM_LBUTTONUP && GetCapture() == hwnd);
}

static BOOL scroll_validate_info( const SCROLLINFO *info )
{
#ifdef __LIBERNT__
    return !(info->fMask & ~(SIF_ALL | SIF_DISABLENOSCROLL | SIF_PREVIOUSPOS) ||
             (info->cbSize != sizeof(*info) && info->cbSize != sizeof(*info) - sizeof(info->nTrackPos)));
#else
    return !(info->fMask & ~(SIF_ALL | SIF_DISABLENOSCROLL) ||
             (info->cbSize != sizeof(*info) && info->cbSize != sizeof(*info) - sizeof(info->nTrackPos)));
#endif
}

static BOOL scroll_get_info( const SCROLLBAR_INFO *info, SCROLLINFO *si )
{
    if (!si || !scroll_validate_info( si ))
        return FALSE;

    if (si->fMask & SIF_PAGE) si->nPage = info->page;
    if (si->fMask & SIF_POS) si->nPos = info->cur_val;
    if ((si->fMask & SIF_TRACKPOS) && si->cbSize == sizeof(*si))
        si->nTrackPos = info->moving_thumb ? info->thumb_val : info->cur_val;
    if (si->fMask & SIF_RANGE)
    {
        si->nMin = info->min_val;
        si->nMax = info->max_val;
    }
    return (si->fMask & SIF_ALL) != 0;
}

static INT scroll_set_info( SCROLLBAR_INFO *info, const SCROLLINFO *si, BOOL redraw, BOOL return_prev )
{
    BOOL refresh = FALSE, repaint_arrows = FALSE;
    UINT new_flags;
    INT ret = 0;

    if (!si || !scroll_validate_info( si ))
        return 0;

    if (return_prev) ret = info->cur_val;

    if ((si->fMask & SIF_PAGE) && info->page != (INT)si->nPage)
    {
        info->page = si->nPage;
        refresh = TRUE;
    }

    if ((si->fMask & SIF_POS) && info->cur_val != si->nPos)
    {
        info->cur_val = si->nPos;
        refresh = TRUE;
    }

    if (si->fMask & SIF_RANGE)
    {
        if (si->nMin > si->nMax || (UINT)(si->nMax - si->nMin) >= 0x80000000)
        {
            refresh = TRUE;
            info->min_val = 0;
            info->max_val = 0;
        }
        else if (info->min_val != si->nMin || info->max_val != si->nMax)
        {
            refresh = TRUE;
            info->min_val = si->nMin;
            info->max_val = si->nMax;
        }
    }

    if (info->page < 0) info->page = 0;
    else if (info->page > info->max_val - info->min_val + 1)
        info->page = info->max_val - info->min_val + 1;

    if (info->cur_val < info->min_val)
        info->cur_val = info->min_val;
    else if (info->cur_val > info->max_val - max( info->page - 1, 0 ))
        info->cur_val = info->max_val - max( info->page - 1, 0 );

    if ((si->fMask & SIF_ALL) && (si->fMask & (SIF_RANGE | SIF_PAGE | SIF_DISABLENOSCROLL)))
    {
        new_flags = info->flags;
        if (info->min_val >= info->max_val - max( info->page - 1, 0 ))
        {
            if (si->fMask & SIF_DISABLENOSCROLL)
            {
                new_flags = ESB_DISABLE_BOTH;
                refresh = TRUE;
            }
        }
        else if (si->fMask != SIF_PAGE)
        {
            new_flags = ESB_ENABLE_BOTH;
        }

        if (redraw && IsWindowVisible( info->hwnd ) &&
            (new_flags == ESB_ENABLE_BOTH || new_flags == ESB_DISABLE_BOTH))
            EnableWindow( info->hwnd, new_flags == ESB_ENABLE_BOTH );

        if (info->flags != new_flags)
        {
            info->flags = new_flags;
            repaint_arrows = TRUE;
        }
    }

    if (!return_prev) ret = info->cur_val;

    if (redraw)
        scroll_refresh( info, TRUE, TRUE );
    else if (repaint_arrows)
        scroll_refresh( info, TRUE, FALSE );

    if (redraw)
        NotifyWinEvent( EVENT_OBJECT_VALUECHANGE, info->hwnd, OBJID_CLIENT, 0 );

    TRACE( "refresh %d, page %d, pos %d, min %d, max %d\n", refresh, info->page, info->cur_val,
           info->min_val, info->max_val );
    return ret;
}

static BOOL scroll_get_bar_info( const SCROLLBAR_INFO *info, SCROLLBARINFO *sbi )
{
    INT arrow_size;
    RECT rect;
    BOOL pressed;

    if (!sbi || sbi->cbSize != sizeof(*sbi)) return FALSE;

    /* TODO: Windows reports an empty rcScrollBar and no thumb geometry before the first paint; the rule is unknown, the computed geometry is returned */
    scroll_get_rect( info, &sbi->rcScrollBar, &arrow_size, &sbi->dxyLineButton, &sbi->xyThumbTop );
    GetWindowRect( info->hwnd, &rect );
    OffsetRect( &sbi->rcScrollBar, rect.left, rect.top );
    sbi->xyThumbBottom = sbi->xyThumbTop + sbi->dxyLineButton;

    sbi->rgstate[0] = 0;
    if (info->min_val >= info->max_val - max( info->page - 1, 0 ))
        sbi->rgstate[0] |= STATE_SYSTEM_UNAVAILABLE;
    if ((info->flags & ESB_DISABLE_BOTH) == ESB_DISABLE_BOTH || !IsWindowEnabled( info->hwnd ))
        sbi->rgstate[0] |= STATE_SYSTEM_UNAVAILABLE;

    pressed = GetCapture() == info->hwnd;

    sbi->rgstate[1] = 0;
    if (pressed && info->hit_test == SCROLL_TOP_ARROW) sbi->rgstate[1] |= STATE_SYSTEM_PRESSED;
    if (info->flags & ESB_DISABLE_LTUP) sbi->rgstate[1] |= STATE_SYSTEM_UNAVAILABLE;

    sbi->rgstate[2] = 0;
    if (info->cur_val == info->min_val) sbi->rgstate[2] |= STATE_SYSTEM_INVISIBLE;
    if (pressed && info->hit_test == SCROLL_TOP_RECT) sbi->rgstate[2] |= STATE_SYSTEM_PRESSED;

    sbi->rgstate[3] = 0;
    if (pressed && info->hit_test == SCROLL_THUMB) sbi->rgstate[3] |= STATE_SYSTEM_PRESSED;

    sbi->rgstate[4] = 0;
    if (info->cur_val >= info->max_val - 1) sbi->rgstate[4] |= STATE_SYSTEM_INVISIBLE;
    if (pressed && info->hit_test == SCROLL_BOTTOM_RECT) sbi->rgstate[4] |= STATE_SYSTEM_PRESSED;

    sbi->rgstate[5] = 0;
    if (pressed && info->hit_test == SCROLL_BOTTOM_ARROW) sbi->rgstate[5] |= STATE_SYSTEM_PRESSED;
    if (info->flags & ESB_DISABLE_RTDN) sbi->rgstate[5] |= STATE_SYSTEM_UNAVAILABLE;

    return TRUE;
}

static SCROLLBAR_INFO *scroll_create( HWND hwnd, const CREATESTRUCTW *create )
{
    SCROLLBAR_INFO *info;
    UINT dpi = GetDpiForWindow( hwnd );
    INT cx = GetSystemMetricsForDpi( SM_CXVSCROLL, dpi ) + GetSystemMetricsForDpi( SM_CXBORDER, dpi );
    INT cy = GetSystemMetricsForDpi( SM_CYHSCROLL, dpi ) + GetSystemMetricsForDpi( SM_CYBORDER, dpi );

    if (!(info = Alloc( sizeof(*info) ))) return NULL;
    info->hwnd = hwnd;
    SetWindowLongPtrW( hwnd, 0, (LONG_PTR)info );

    if (create->style & WS_DISABLED)
        info->flags = ESB_DISABLE_BOTH;

    if (create->style & (SBS_SIZEGRIP | SBS_SIZEBOX))
    {
        if (create->style & SBS_SIZEBOXTOPLEFTALIGN)
            MoveWindow( hwnd, create->x, create->y, cx, cy, FALSE );
        else if (create->style & SBS_SIZEBOXBOTTOMRIGHTALIGN)
            MoveWindow( hwnd, create->x + create->cx - cx, create->y + create->cy - cy, cx, cy, FALSE );
    }
    else if (create->style & SBS_VERT)
    {
        if (create->style & SBS_LEFTALIGN)
            MoveWindow( hwnd, create->x, create->y, cx, create->cy, FALSE );
        else if (create->style & SBS_RIGHTALIGN)
            MoveWindow( hwnd, create->x + create->cx - cx, create->y, cx, create->cy, FALSE );
    }
    else
    {
        if (create->style & SBS_TOPALIGN)
            MoveWindow( hwnd, create->x, create->y, create->cx, cy, FALSE );
        else if (create->style & SBS_BOTTOMALIGN)
            MoveWindow( hwnd, create->x, create->y + create->cy - cy, create->cx, cy, FALSE );
    }

    info->theme = OpenThemeData( hwnd, WC_SCROLLBARW );
    return info;
}

static void scroll_handle_key( SCROLLBAR_INFO *info, WPARAM wparam, LPARAM lparam )
{
    UINT code;

    if (!(lparam & (KF_REPEAT << 16)))
        HideCaret( info->hwnd );

    switch (wparam)
    {
    case VK_PRIOR: code = SB_PAGEUP; break;
    case VK_NEXT:  code = SB_PAGEDOWN; break;
    case VK_HOME:  code = SB_TOP; break;
    case VK_END:   code = SB_BOTTOM; break;
    case VK_UP:    code = SB_LINEUP; break;
    case VK_DOWN:  code = SB_LINEDOWN; break;
    case VK_LEFT:  code = SB_LINEUP; break;
    case VK_RIGHT: code = SB_LINEDOWN; break;
    default: return;
    }

    SendMessageW( GetParent( info->hwnd ),
                  (GetWindowLongW( info->hwnd, GWL_STYLE ) & SBS_VERT) ? WM_VSCROLL : WM_HSCROLL,
                  code, (LPARAM)info->hwnd );
}

static LRESULT CALLBACK SCROLLBAR_WindowProc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
{
    SCROLLBAR_INFO *info = (SCROLLBAR_INFO *)GetWindowLongPtrW( hwnd, 0 );
    INT arrow_size, thumb_size, thumb_pos;
    BOOL vertical;
    RECT rect;
    POINT pt;

    TRACE( "hwnd %p, msg %#x, wparam %#Ix, lparam %#Ix\n", hwnd, msg, wparam, lparam );

    if (!info && msg != WM_CREATE)
        return DefWindowProcW( hwnd, msg, wparam, lparam );

    switch (msg)
    {
    case WM_CREATE:
        if (!scroll_create( hwnd, (const CREATESTRUCTW *)lparam )) return -1;
        return 0;

    case WM_DESTROY:
        CloseThemeData( info->theme );
        info->theme = NULL;
        return 0;

    case WM_NCDESTROY:
        SetWindowLongPtrW( hwnd, 0, 0 );
        Free( info );
        return DefWindowProcW( hwnd, msg, wparam, lparam );

    case WM_THEMECHANGED:
        CloseThemeData( info->theme );
        info->theme = OpenThemeData( hwnd, WC_SCROLLBARW );
        InvalidateRect( hwnd, NULL, TRUE );
        return 0;

    case WM_KEYDOWN:
        scroll_handle_key( info, wparam, lparam );
        return 0;

    case WM_KEYUP:
        ShowCaret( hwnd );
        return 0;

    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
        if (GetWindowLongW( hwnd, GWL_STYLE ) & SBS_SIZEGRIP)
        {
            SendMessageW( GetParent( hwnd ), WM_SYSCOMMAND,
                          SC_SIZE + ((GetWindowLongW( hwnd, GWL_EXSTYLE ) & WS_EX_LAYOUTRTL) ? WMSZ_BOTTOMLEFT : WMSZ_BOTTOMRIGHT),
                          lparam );
        }
        else
        {
            pt.x = (short)LOWORD( lparam );
            pt.y = (short)HIWORD( lparam );
            scroll_track( info, pt );
        }
        return 0;

    case WM_LBUTTONUP:
    case WM_MOUSEMOVE:
    case WM_MOUSELEAVE:
        pt.x = (short)LOWORD( lparam );
        pt.y = (short)HIWORD( lparam );
        scroll_handle_event( info, msg, pt );
        return 0;

    case WM_TIMER:
        if (wparam == SCROLL_TIMER)
        {
            pt = info->prev_pt;
            scroll_handle_event( info, msg, pt );
            return 0;
        }
        return DefWindowProcW( hwnd, msg, wparam, lparam );

    case WM_ENABLE:
        info->flags = wparam ? ESB_ENABLE_BOTH : ESB_DISABLE_BOTH;
        scroll_refresh( info, TRUE, TRUE );
        return 0;

    case WM_GETOBJECT:
        if ((LONG)lparam == OBJID_QUERYCLASSNAMEIDX)
            return 0x1000a;
        return DefWindowProcW( hwnd, msg, wparam, lparam );

    case WM_SETFOCUS:
        vertical = scroll_get_rect( info, &rect, &arrow_size, &thumb_size, &thumb_pos );
        if (!vertical)
        {
            CreateCaret( hwnd, (HBITMAP)1, thumb_size - 2, rect.bottom - rect.top - 2 );
            SetCaretPos( thumb_pos + 1, rect.top + 1 );
        }
        else
        {
            CreateCaret( hwnd, (HBITMAP)1, rect.right - rect.left - 2, thumb_size - 2 );
            SetCaretPos( rect.top + 1, thumb_pos + 1 );
        }
        ShowCaret( hwnd );
        return 0;

    case WM_KILLFOCUS:
        vertical = scroll_get_rect( info, &rect, &arrow_size, &thumb_size, &thumb_pos );
        if (!vertical)
        {
            rect.left = thumb_pos + 1;
            rect.right = rect.left + thumb_size;
        }
        else
        {
            rect.top = thumb_pos + 1;
            rect.bottom = rect.top + thumb_size;
        }
        HideCaret( hwnd );
        InvalidateRect( hwnd, &rect, FALSE );
        DestroyCaret();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_GETDLGCODE:
        return DLGC_WANTARROWS;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = wparam ? (HDC)wparam : BeginPaint( hwnd, &ps );

        scroll_draw( info, hdc, info->hot, TRUE, TRUE );
        if (!wparam) EndPaint( hwnd, &ps );
        return 0;
    }

    case WM_SETCURSOR:
        if (GetWindowLongW( hwnd, GWL_STYLE ) & SBS_SIZEGRIP)
        {
            LPCWSTR cursor = (LPCWSTR)((GetWindowLongW( hwnd, GWL_EXSTYLE ) & WS_EX_LAYOUTRTL) ? IDC_SIZENESW : IDC_SIZENWSE);

            return (LRESULT)SetCursor( LoadImageW( 0, cursor, IMAGE_CURSOR, 0, 0, LR_SHARED | LR_DEFAULTSIZE ) );
        }
        return DefWindowProcW( hwnd, msg, wparam, lparam );

    case SBM_SETRANGEREDRAW:
    case SBM_SETRANGE:
    {
        INT old_pos = info->cur_val;

        info->min_val = (INT)wparam;
        info->max_val = (INT)lparam;
        if (msg == SBM_SETRANGEREDRAW) scroll_refresh( info, TRUE, TRUE );
        return old_pos != info->cur_val ? old_pos : 0;
    }

    case SBM_GETSCROLLINFO:
        return scroll_get_info( info, (SCROLLINFO *)lparam );

    case SBM_GETSCROLLBARINFO:
        return scroll_get_bar_info( info, (SCROLLBARINFO *)lparam );

    case SBM_SETSCROLLINFO:
        return scroll_set_info( info, (const SCROLLINFO *)lparam, wparam, FALSE );

    case SBM_SETPOS:
    {
        SCROLLINFO si;

        si.cbSize = sizeof(si);
        si.nPos = (INT)wparam;
        si.fMask = SIF_POS;
#ifdef __LIBERNT__
        return scroll_set_info( info, &si, lparam, FALSE );
#else
        return scroll_set_info( info, &si, lparam, TRUE );
#endif
    }

    case SBM_GETPOS:
        return info->cur_val;

    case SBM_GETRANGE:
        if (wparam) *(INT *)wparam = info->min_val;
        if (lparam) *(INT *)lparam = info->max_val;
        return TRUE;

    case SBM_ENABLE_ARROWS:
        info->flags = wparam & ESB_DISABLE_BOTH;
        scroll_refresh( info, TRUE, TRUE );
        return TRUE;

    default:
        if (msg >= WM_USER)
            WARN( "unknown msg %#x, wparam %#Ix, lparam %#Ix\n", msg, wparam, lparam );
        return DefWindowProcW( hwnd, msg, wparam, lparam );
    }
}

void SCROLLBAR_Register(void)
{
    WNDCLASSW wndClass;

    memset( &wndClass, 0, sizeof(wndClass) );
    wndClass.style = CS_PARENTDC | CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW | CS_GLOBALCLASS;
    wndClass.lpfnWndProc = SCROLLBAR_WindowProc;
    wndClass.cbClsExtra = 0;
#ifdef __LIBERNT__
    wndClass.cbWndExtra = 448;
#else
    wndClass.cbWndExtra = sizeof(SCROLLBAR_INFO *);
#endif
    wndClass.hCursor = LoadCursorW( 0, (LPWSTR)IDC_ARROW );
    wndClass.hbrBackground = NULL;
    wndClass.lpszClassName = WC_SCROLLBARW;
    RegisterClassW( &wndClass );
}
