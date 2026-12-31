/*
 * Message boxes
 *
 * Copyright 1995 Bernd Schmidt
 * Copyright 2004 Ivan Leo Puoti, Juan Lang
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
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winternl.h"
#include "dlgs.h"
#include "user_private.h"
#include "resources.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(dialog);
WINE_DECLARE_DEBUG_CHANNEL(msgbox);

#define MSGBOX_TIMER 1
#ifndef STATUS_SERVICE_NOTIFICATION
#define STATUS_SERVICE_NOTIFICATION ((NTSTATUS)0x40000018)
#endif
#ifndef IDTIMEOUT
#define IDTIMEOUT 32000
#endif

struct timed_msgbox
{
    const MSGBOXPARAMSW *params;
    DWORD timeout;
    WCHAR *caption;
    WCHAR *text;
};

struct ThreadWindows
{
    UINT numHandles;
    UINT numAllocs;
    HWND *handles;
};

static BOOL CALLBACK MSGBOX_EnumProc(HWND hwnd, LPARAM lParam)
{
    struct ThreadWindows *threadWindows = (struct ThreadWindows *)lParam;

#ifdef __LIBERNT__
    if (threadWindows->numHandles >= threadWindows->numAllocs)
    {
        HWND *newHandles = HeapReAlloc(GetProcessHeap(), 0, threadWindows->handles,
                                       (threadWindows->numAllocs*2)*sizeof(HWND));
        if (!newHandles)
            return FALSE;
        threadWindows->handles = newHandles;
        threadWindows->numAllocs *= 2;
    }
#endif

    if (!NtUserEnableWindow(hwnd, FALSE))
    {
#ifndef __LIBERNT__
        if(threadWindows->numHandles >= threadWindows->numAllocs)
        {
            threadWindows->handles = HeapReAlloc(GetProcessHeap(), 0, threadWindows->handles,
                                                 (threadWindows->numAllocs*2)*sizeof(HWND));
            threadWindows->numAllocs *= 2;
        }
#endif
        threadWindows->handles[threadWindows->numHandles++]=hwnd;
    }
   return TRUE;
}

struct box_layout
{
    RECT  work;
    HFONT font;
    int   caption_width;
    UINT  units_x, units_y;
    UINT  count;
    WORD  ids[4];
    UINT  strings[4];
    SIZE  client;
    RECT  text;
    POINT pos;
    POINT button;
    int   pitch;
    UINT default_button;
};

static int units_to_pixels_x( const struct box_layout *box, int units )
{
    return MulDiv( units, box->units_x, 4 );
}

static int units_to_pixels_y( const struct box_layout *box, int units )
{
    return MulDiv( units, box->units_y, 8 );
}

static short pixels_to_units_x( const struct box_layout *box, int pixels )
{
    return max( -32767, min( MulDiv( pixels, 4, box->units_x ), 32767 ) );
}

static short pixels_to_units_y( const struct box_layout *box, int pixels )
{
    return max( -32767, min( MulDiv( pixels, 8, box->units_y ), 32767 ) );
}

static void list_box_buttons( struct box_layout *box, UINT style )
{
    static const struct { UINT count; WORD ids[3]; UINT strings[3]; } types[] =
    {
        { 1, { IDOK }, { IDS_STRING_OK } },
        { 2, { IDOK, IDCANCEL }, { IDS_STRING_OK, IDS_STRING_CANCEL } },
        { 3, { IDABORT, IDRETRY, IDIGNORE }, { IDS_STRING_ABORT, IDS_STRING_RETRY, IDS_STRING_IGNORE } },
        { 3, { IDYES, IDNO, IDCANCEL }, { IDS_STRING_YES, IDS_STRING_NO, IDS_STRING_CANCEL } },
        { 2, { IDYES, IDNO }, { IDS_STRING_YES, IDS_STRING_NO } },
        { 2, { IDRETRY, IDCANCEL }, { IDS_STRING_RETRY, IDS_STRING_CANCEL } },
        { 3, { IDCANCEL, IDTRYAGAIN, IDCONTINUE }, { IDS_STRING_CANCEL, IDS_STRING_TRYAGAIN, IDS_STRING_CONTINUE } },
    };
    UINT type = style & MB_TYPEMASK;

    box->count = types[type].count;
    memcpy( box->ids, types[type].ids, sizeof(types[type].ids) );
    memcpy( box->strings, types[type].strings, sizeof(types[type].strings) );
    if (style & MB_HELP)
    {
        box->ids[box->count] = IDHELP;
        box->strings[box->count++] = IDS_STRING_HELP;
    }
    box->default_button = (style & MB_DEFMASK) >> 8;
    if (box->default_button >= box->count) box->default_button = 0;
}

static HICON load_box_icon( const MSGBOXPARAMSW *msgbox )
{
    switch (msgbox->dwStyle & MB_ICONMASK)
    {
    case MB_ICONEXCLAMATION: return LoadIconW( 0, (LPWSTR)IDI_EXCLAMATION );
    case MB_ICONQUESTION:    return LoadIconW( 0, (LPWSTR)IDI_QUESTION );
    case MB_ICONASTERISK:    return LoadIconW( 0, (LPWSTR)IDI_ASTERISK );
    case MB_ICONHAND:        return LoadIconW( 0, (LPWSTR)IDI_HAND );
    case MB_USERICON:        return LoadIconW( msgbox->hInstance, msgbox->lpszIcon );
    default:                 return 0;
    }
}

/* A box is up to 278 dialog units wide; if it is too tall, or if the work area is narrower and the text needs
 * more than one line there, the limit is 5/8, 6/8 or 7/8 of the work area */
static BOOL layout_box( struct box_layout *box, const MSGBOXPARAMSW *msgbox, const WCHAR *text )
{
    static const int frame = 6;
    const BOOL has_icon = (msgbox->dwStyle & MB_ICONMASK) != 0;
    const BOOL rtl = (msgbox->dwStyle & MB_RTLREADING) != 0;
    const BOOL right = (msgbox->dwStyle & MB_RIGHT) != 0;
    const int work_width = box->work.right - box->work.left, work_height = box->work.bottom - box->work.top;
    const int caption = GetSystemMetrics( SM_CYCAPTION );
    const int icon_height = has_icon ? GetSystemMetrics( SM_CYICON ) : 0;
    const int margin = units_to_pixels_x( box, 14 );
    const int below = 2 * units_to_pixels_y( box, 8 ) + units_to_pixels_y( box, 24 );
    const int icon_space = has_icon ? GetSystemMetrics( SM_CXICON ) + units_to_pixels_x( box, 12 ) : 0;
    const int top = units_to_pixels_y( box, 14 ), button_height = units_to_pixels_y( box, 14 );
    const UINT flags = DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_EXPANDTABS | DT_NOPREFIX |
                       (rtl ? DT_RTLREADING : 0);
    int buttons, caption_width, limit, eighths, width = 0, height = 0, block = 1, x;
    HFONT old_font;
    RECT rect;
    HDC hdc;

    box->pitch = units_to_pixels_x( box, 50 ) + units_to_pixels_x( box, 5 );
    buttons = box->count * box->pitch - units_to_pixels_x( box, 5 );

    limit = units_to_pixels_x( box, 278 );
    if (limit > work_width) limit = work_width * 5 / 8;
    caption_width = min( box->caption_width, limit - frame );

    if (!(hdc = NtUserGetDC( 0 ))) return FALSE;
    old_font = SelectObject( hdc, box->font );
    for (eighths = 4; eighths <= 7; eighths++)
    {
        limit = eighths > 4 ? work_width * eighths / 8 : min( units_to_pixels_x( box, 278 ), work_width );
        SetRect( &rect, 0, 0, max( limit - frame - 2 * margin - icon_space, 1 ), 0 );
        DrawTextW( hdc, text, -1, &rect, flags );
        block = max( rect.bottom, 1 );
        width = max( rect.right + icon_space, buttons ) + 2 * margin;
        width = max( width, caption_width );
        height = top + max( block, icon_height ) + below;
        if (eighths == 4 && units_to_pixels_x( box, 278 ) > work_width)
        {
            SetRectEmpty( &rect );
            DrawTextW( hdc, text, -1, &rect, flags & ~DT_WORDBREAK );
            if (rect.right > limit - frame - 2 * margin - icon_space) continue;
        }
        if (height + caption <= work_height) break;
    }
    SelectObject( hdc, old_font );
    NtUserReleaseDC( 0, hdc );

    box->client.cx = pixels_to_units_x( box, width );
    box->client.cy = pixels_to_units_y( box, height );
    box->pos.x = pixels_to_units_x( box, box->work.left + (work_width - width) / 2 );
    box->pos.y = pixels_to_units_y( box, box->work.top + (work_height - height + caption) / 2 );

    if (right != rtl) x = units_to_pixels_x( box, 28 ) - GetSystemMetrics( SM_CXSMSIZE ) + frame + icon_space;
    else x = units_to_pixels_x( box, 7 ) + icon_space;
    box->text.left = pixels_to_units_x( box, x );
    box->text.right = box->text.left + pixels_to_units_x( box, width - 2 * margin - icon_space ) + 1;
    box->text.top = pixels_to_units_y( box, top + max( (icon_height - block) / 2, 0 ) );
    box->text.bottom = box->text.top + pixels_to_units_y( box, block ) + 1;

    box->button.x = width - buttons - margin + frame;
    box->button.y = pixels_to_units_y( box, height - button_height - units_to_pixels_y( box, 9 ) + frame );
    return TRUE;
}

static const WCHAR *get_box_string( UINT id, WORD language, UINT *length )
{
    const WCHAR *ptr;
    HRSRC res;
    UINT i;

    *length = 0;
    res = FindResourceExW( user32_module, (LPWSTR)RT_STRING, MAKEINTRESOURCEW( (id >> 4) + 1 ), language );
    if (!res && language)
        res = FindResourceExW( user32_module, (LPWSTR)RT_STRING, MAKEINTRESOURCEW( (id >> 4) + 1 ), LANG_NEUTRAL );
    if (!res || !(ptr = LoadResource( user32_module, res ))) return NULL;
    for (i = 0; i < (id & 15); i++) ptr += *ptr + 1;
    *length = *ptr;
    return ptr + 1;
}

static WORD *add_box_item( WORD *ptr, DWORD style, DWORD ex_style, int x, int y, int cx, int cy, WORD id, WORD class,
                           const WCHAR *text, UINT length )
{
    DLGITEMTEMPLATE *item = (DLGITEMTEMPLATE *)(((UINT_PTR)ptr + 3) & ~(UINT_PTR)3);

    item->style = WS_CHILD | WS_VISIBLE | style;
    item->dwExtendedStyle = ex_style;
    item->x = x;
    item->y = y;
    item->cx = cx;
    item->cy = cy;
    item->id = id;
    ptr = (WORD *)(item + 1);
    *ptr++ = 0xffff;
    *ptr++ = class;
    memcpy( ptr, text, length * sizeof(WCHAR) );
    ptr += length;
    *ptr++ = 0;
    *ptr++ = 0;
    return ptr;
}

static DLGTEMPLATE *create_box_template( const MSGBOXPARAMSW *msgbox, const WCHAR *caption, const WCHAR *text )
{
    static const UINT class_button = 0x80, class_static = 0x82;
    const UINT style = msgbox->dwStyle;
    const DWORD ex_style = (style & MB_RTLREADING) ? WS_EX_LAYOUTRTL : (style & MB_RIGHT) ? WS_EX_RIGHT : 0;
    struct box_layout box;
    NONCLIENTMETRICSW metrics;
    MONITORINFO monitor;
    const WCHAR *labels[4];
    UINT lengths[4], i;
    DLGTEMPLATE *dialog;
    SIZE_T size;
    WORD *ptr;
    HDC hdc;

    memset( &box, 0, sizeof(box) );
    metrics.cbSize = sizeof(metrics);
    if (!SystemParametersInfoW( SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0 )) return NULL;
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW( MonitorFromWindow( msgbox->hwndOwner ? msgbox->hwndOwner : GetActiveWindow(),
                                             MONITOR_DEFAULTTOPRIMARY ), &monitor )) return NULL;
    box.work = monitor.rcWork;
    if (!(box.font = create_message_font( &metrics.lfMessageFont ))) return NULL;
    if ((hdc = NtUserGetDC( 0 )))
    {
        HFONT old_font = SelectObject( hdc, box.font ), caption_font;

        box.units_x = GdiGetCharDimensions( hdc, NULL, (LONG *)&box.units_y );
        if ((caption_font = CreateFontIndirectW( &metrics.lfCaptionFont )))
        {
            SIZE extent = { 0 };

            SelectObject( hdc, caption_font );
            GetTextExtentPoint32W( hdc, caption, lstrlenW( caption ), &extent );
            box.caption_width = extent.cx + 2 * GetSystemMetrics( SM_CXSMSIZE );
        }
        SelectObject( hdc, old_font );
        if (caption_font) DeleteObject( caption_font );
        NtUserReleaseDC( 0, hdc );
    }
    list_box_buttons( &box, style );
    if (!box.units_x || !box.units_y || !layout_box( &box, msgbox, text ))
    {
        DeleteObject( box.font );
        return NULL;
    }
    DeleteObject( box.font );

    size = sizeof(*dialog) + 4 * sizeof(WORD);
    for (i = 0; i < box.count; i++)
    {
        labels[i] = get_box_string( box.strings[i], LOWORD(msgbox->dwLanguageId), &lengths[i] );
        size += sizeof(DLGITEMTEMPLATE) + (lengths[i] + 6) * sizeof(WORD);
    }
    size += 2 * (sizeof(DLGITEMTEMPLATE) + 6 * sizeof(WORD));
    if (!(dialog = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, size ))) return NULL;

    dialog->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_ABSALIGN | DS_3DLOOK | DS_SETFONT | DS_NOIDLEMSG;
    if ((style & MB_SYSTEMMODAL) && !(style & MB_TASKMODAL)) dialog->style |= DS_SYSMODAL | DS_SETFOREGROUND;
    else dialog->style |= DS_MODALFRAME;
    if (style & MB_SETFOREGROUND) dialog->style |= DS_SETFOREGROUND;
    dialog->dwExtendedStyle = ex_style;
    dialog->cdit = box.count + 1 + ((style & MB_ICONMASK) ? 1 : 0);
    dialog->x = box.pos.x;
    dialog->y = box.pos.y;
    dialog->cx = box.client.cx;
    dialog->cy = box.client.cy;
    ptr = (WORD *)(dialog + 1);
    ptr += 3;
    *ptr++ = 0x7fff;

    for (i = 0; i < box.count; i++)
        ptr = add_box_item( ptr, (i ? 0 : WS_GROUP) | WS_TABSTOP | (i == box.default_button ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
                            ex_style & WS_EX_LAYOUTRTL, pixels_to_units_x( &box, box.button.x + i * box.pitch ),
                            box.button.y, 50, 14, box.ids[i], class_button, labels[i], lengths[i] );
    if (style & MB_ICONMASK)
        ptr = add_box_item( ptr, WS_GROUP | SS_ICON, ex_style & WS_EX_LAYOUTRTL, 14, 14, 0, 0, MSGBOX_IDICON, class_static, NULL, 0 );
    ptr = add_box_item( ptr, WS_GROUP | SS_NOPREFIX | SS_EDITCONTROL |
                        (!(style & MB_RIGHT) != !(style & MB_RTLREADING) ? SS_RIGHT : SS_LEFT), ex_style,
                        box.text.left, box.text.top, box.text.right - box.text.left, box.text.bottom - box.text.top,
                        MSGBOX_IDTEXT, class_static, NULL, 0 );
    return dialog;
}

static WCHAR *load_box_text( HINSTANCE instance, const WCHAR *text, UINT fallback )
{
    const WCHAR *ptr;
    WCHAR *buffer;
    UINT len;

    if (IS_INTRESOURCE(text))
    {
        len = LoadStringW( instance, LOWORD(text), (LPWSTR)&ptr, 0 );
        if (!len && fallback) len = LoadStringW( user32_module, fallback, (LPWSTR)&ptr, 0 );
    }
    else
    {
        ptr = text;
        len = lstrlenW( text );
    }
    if (!(buffer = HeapAlloc( GetProcessHeap(), 0, (len + 1) * sizeof(WCHAR) ))) return NULL;
    if (len) memcpy( buffer, ptr, len * sizeof(WCHAR) );
    buffer[len] = 0;
    return buffer;
}

static void MSGBOX_OnInit( HWND hwnd, const struct timed_msgbox *timed )
{
    const MSGBOXPARAMSW *params = timed->params;
    HWND button = GetWindow( hwnd, GW_CHILD );

    SetWindowTextW( hwnd, timed->caption );
    TRACE_(msgbox)( "%s\n", debugstr_w(timed->text) );
    SetWindowTextW( GetDlgItem( hwnd, MSGBOX_IDTEXT ), timed->text );

    if ((params->dwStyle & MB_TASKMODAL) && !params->hwndOwner)
        NtUserSetWindowPos( hwnd, params->dwStyle & MB_TOPMOST ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE );
    else if (params->dwStyle & (MB_SYSTEMMODAL | MB_TOPMOST))
        NtUserSetWindowPos( hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );

    if (params->dwStyle & MB_ICONMASK)
        SendDlgItemMessageW( hwnd, MSGBOX_IDICON, STM_SETICON, (WPARAM)load_box_icon( params ), 0 );

    while (button && !(SendMessageW( button, WM_GETDLGCODE, 0, 0 ) & DLGC_DEFPUSHBUTTON)) button = GetWindow( button, GW_HWNDNEXT );
    if (button) NtUserSetFocus( button );

    /* Escape and the caption button press the only button */
    if (button && (params->dwStyle & MB_TYPEMASK) == MB_OK) SetWindowLongPtrW( GetDlgItem( hwnd, IDOK ), GWLP_ID, IDCANCEL );
}


/* Ctrl+C: the caption, the text and the buttons, between dashed lines */
static void copy_box_text( HWND hwnd )
{
    static const WCHAR line[] = L"---------------------------\r\n";
    static const int buttons[] = { IDYES, IDNO, IDOK, IDABORT, IDRETRY, IDCANCEL, IDIGNORE, IDTRYAGAIN, IDCONTINUE, IDHELP };
    HWND text = GetDlgItem( hwnd, MSGBOX_IDTEXT );
    int size = 5 * ARRAY_SIZE(line) + GetWindowTextLengthW( hwnd ) + 2 * GetWindowTextLengthW( text ) + 256;
    WCHAR *buffer, *ptr, label[64], *src, *dst;
    HGLOBAL data;
    HWND button;
    UINT i;

    if (!(data = GlobalAlloc( GMEM_MOVEABLE, size * sizeof(WCHAR) ))) return;
    if (!(buffer = GlobalLock( data )))
    {
        GlobalFree( data );
        return;
    }
    wcscpy( buffer, line );
    ptr = buffer + wcslen( buffer );
    ptr += GetWindowTextW( hwnd, ptr, size - (ptr - buffer) );
    wcscpy( ptr, L"\r\n" );
    wcscat( ptr, line );
    ptr += wcslen( ptr );
    ptr += GetWindowTextW( text, ptr, size - (ptr - buffer) );
    wcscpy( ptr, L"\r\n" );
    wcscat( ptr, line );
    ptr += wcslen( ptr );
    for (i = 0; i < ARRAY_SIZE(buttons); i++)
    {
        button = GetDlgItem( hwnd, buttons[i] );
        if (!button || !(GetWindowLongW( button, GWL_STYLE ) & WS_VISIBLE)) continue;
        GetWindowTextW( button, label, 24 );
        for (src = dst = label; *src; src++) if (*src != '&') *dst++ = *src;
        *dst = 0;
        wcscpy( ptr, label );
        wcscat( ptr, L"   " );
        ptr += wcslen( ptr );
    }
    wcscpy( ptr, L"\r\n" );
    wcscat( ptr, line );
    GlobalUnlock( data );

    if (NtUserOpenClipboard( hwnd, 0 ))
    {
        NtUserEmptyClipboard();
        if (!SetClipboardData( CF_UNICODETEXT, data )) GlobalFree( data );
        NtUserCloseClipboard();
    }
    else GlobalFree( data );
}

/**************************************************************************
 *           MSGBOX_DlgProc
 *
 * Dialog procedure for message boxes.
 */
static INT_PTR CALLBACK MSGBOX_DlgProc( HWND hwnd, UINT message,
                                        WPARAM wParam, LPARAM lParam )
{
  switch(message) {
   case WM_INITDIALOG:
   {
       const struct timed_msgbox *timed = (const struct timed_msgbox *)lParam;
       LPMSGBOXPARAMSW mbp = (LPMSGBOXPARAMSW)timed->params;

       NtUserSetWindowContextHelpId(hwnd, mbp->dwContextHelpId);
       /* Without a way to cancel, the box does not close by its caption button either */
       if ((mbp->dwStyle & MB_TYPEMASK) == MB_ABORTRETRYIGNORE || (mbp->dwStyle & MB_TYPEMASK) == MB_YESNO)
           NtUserDeleteMenu( NtUserGetSystemMenu( hwnd, FALSE ), SC_CLOSE, MF_BYCOMMAND );
       if (timed->timeout != INFINITE)
           NtUserSetTimer( hwnd, MSGBOX_TIMER, timed->timeout, NULL, TIMERV_DEFAULT_COALESCING );
       MSGBOX_OnInit( hwnd, timed );
       SetPropA(hwnd, "WINE_MSGBOX_HELPCALLBACK", mbp->lpfnMsgBoxCallback);
       break;
   }

   case WM_COMMAND:
    switch (LOWORD(wParam))
    {
     case IDOK:
     case IDCANCEL:
     case IDABORT:
     case IDRETRY:
     case IDIGNORE:
     case IDYES:
     case IDNO:
     case IDTRYAGAIN:
     case IDCONTINUE:
      EndDialog(hwnd, wParam);
      break;
     case IDHELP:
    {
        HELPINFO hi = { sizeof(hi), HELPINFO_WINDOW };

        hi.iCtrlId = (int)GetWindowLongPtrW( hwnd, GWLP_ID );
        hi.hItemHandle = hwnd;
        NtUserGetCursorPos( &hi.MousePos );
        SendMessageW( hwnd, WM_HELP, 0, (LPARAM)&hi );
        break;
    }
    }
    break;

   case WM_TIMER:
    if (wParam == MSGBOX_TIMER)
        EndDialog( hwnd, IDTIMEOUT );
    break;

   case WM_COPY:
    copy_box_text( hwnd );
    break;

    case WM_HELP:
    {
        MSGBOXCALLBACK callback = (MSGBOXCALLBACK)GetPropA(hwnd, "WINE_MSGBOX_HELPCALLBACK");
        HELPINFO hi;

        memcpy(&hi, (void *)lParam, sizeof(hi));
        hi.dwContextId = NtUserGetWindowContextHelpId(hwnd);

        if (callback)
            callback(&hi);
        else
            SendMessageW(GetWindow(hwnd, GW_OWNER), WM_HELP, 0, (LPARAM)&hi);
	break;
   }

   default:
     /* Ok. Ignore all the other messages */
     TRACE("Message number 0x%04x is being ignored.\n", message);
    break;
  }
  return 0;
}


/**************************************************************************
 *		MessageBoxA (USER32.@)
 */
INT WINAPI MessageBoxA(HWND hWnd, LPCSTR text, LPCSTR title, UINT type)
{
    return MessageBoxExA(hWnd, text, title, type, LANG_NEUTRAL);
}


/**************************************************************************
 *		MessageBoxW (USER32.@)
 */
INT WINAPI MessageBoxW( HWND hwnd, LPCWSTR text, LPCWSTR title, UINT type )
{
    return MessageBoxExW(hwnd, text, title, type, LANG_NEUTRAL);
}


/**************************************************************************
 *		MessageBoxExA (USER32.@)
 */
INT WINAPI MessageBoxExA( HWND hWnd, LPCSTR text, LPCSTR title,
                              UINT type, WORD langid )
{
    MSGBOXPARAMSA msgbox;

    msgbox.cbSize = sizeof(msgbox);
    msgbox.hwndOwner = hWnd;
    msgbox.hInstance = 0;
    msgbox.lpszText = text;
    msgbox.lpszCaption = title;
    msgbox.dwStyle = type;
    msgbox.lpszIcon = NULL;
    msgbox.dwContextHelpId = 0;
    msgbox.lpfnMsgBoxCallback = NULL;
    msgbox.dwLanguageId = langid;

    return MessageBoxIndirectA(&msgbox);
}

/**************************************************************************
 *		MessageBoxExW (USER32.@)
 */
INT WINAPI MessageBoxExW( HWND hWnd, LPCWSTR text, LPCWSTR title,
                              UINT type, WORD langid )
{
    MSGBOXPARAMSW msgbox;

    msgbox.cbSize = sizeof(msgbox);
    msgbox.hwndOwner = hWnd;
    msgbox.hInstance = 0;
    msgbox.lpszText = text;
    msgbox.lpszCaption = title;
    msgbox.dwStyle = type;
    msgbox.lpszIcon = NULL;
    msgbox.dwContextHelpId = 0;
    msgbox.lpfnMsgBoxCallback = NULL;
    msgbox.dwLanguageId = langid;

    return MessageBoxIndirectW(&msgbox);
}

/* A box for a service, or any box shown on the desktop of the user: csrss shows it */
static int service_box( const MSGBOXPARAMSW *msgbox, DWORD timeout )
{
    static const struct { UINT response; int id; } ids[] =
    {
        { ResponseAbort, IDABORT }, { ResponseCancel, IDCANCEL }, { ResponseIgnore, IDIGNORE }, { ResponseNo, IDNO },
        { ResponseOk, IDOK }, { ResponseRetry, IDRETRY }, { ResponseYes, IDYES }, { 9 /* ResponseTryAgain */, IDTRYAGAIN },
        { 10 /* ResponseContinue */, IDCONTINUE }
    };
    static const UINT options[] =
    {
        OptionOk, OptionOkCancel, OptionAbortRetryIgnore, OptionYesNoCancel, OptionYesNo, OptionRetryCancel, 8 /* OptionCancelTryContinue */
    };
    UNICODE_STRING text, caption;
    void *params[4];
    HARDERROR_RESPONSE response = ResponseNotHandled;
    UINT type = msgbox->dwStyle & MB_TYPEMASK;
    NTSTATUS status;
    UINT i;

    if (type >= ARRAY_SIZE(options))
    {
        SetLastError( ERROR_INVALID_MSGBOX_STYLE );
        return 0;
    }
    RtlInitUnicodeString( &text, msgbox->lpszText );
    RtlInitUnicodeString( &caption, msgbox->lpszCaption );
    params[0] = &text;
    params[1] = &caption;
    params[2] = ULongToPtr( msgbox->dwStyle & ~(MB_SERVICE_NOTIFICATION | MB_DEFAULT_DESKTOP_ONLY) );
    params[3] = ULongToPtr( timeout );
    status = NtRaiseHardError( STATUS_SERVICE_NOTIFICATION | 0x10000000, ARRAY_SIZE(params), 3, params, options[type], &response );
    if (status)
    {
        SetLastError( RtlNtStatusToDosError( status ) );
        return 0;
    }
    for (i = 0; i < ARRAY_SIZE(ids); i++) if (ids[i].response == response) return ids[i].id;
    return 0;
}

static int show_message_box( const MSGBOXPARAMSW *msgbox, DWORD timeout );
INT WINAPI MessageBoxTimeoutW( HWND, LPCWSTR, LPCWSTR, UINT, WORD, DWORD );

/**************************************************************************
 *      MessageBoxTimeoutA (USER32.@)
 */
INT WINAPI MessageBoxTimeoutA( HWND hWnd, LPCSTR text, LPCSTR title,
                               UINT type, WORD langid, DWORD timeout )
{
    UNICODE_STRING textW = { 0 }, titleW = { 0 };
    int ret = 0;

    if ((!text || RtlCreateUnicodeStringFromAsciiz( &textW, text )) &&
        (!title || RtlCreateUnicodeStringFromAsciiz( &titleW, title )))
        ret = MessageBoxTimeoutW( hWnd, textW.Buffer, titleW.Buffer, type, langid, timeout );
    else SetLastError( ERROR_NOT_ENOUGH_MEMORY );
    RtlFreeUnicodeString( &textW );
    RtlFreeUnicodeString( &titleW );
    return ret;
}

/**************************************************************************
 *      MessageBoxTimeoutW (USER32.@)
 */
INT WINAPI MessageBoxTimeoutW( HWND hWnd, LPCWSTR text, LPCWSTR title,
                               UINT type, WORD langid, DWORD timeout )
{
    MSGBOXPARAMSW msgbox = { sizeof(msgbox), hWnd, 0, text, title, type };

    msgbox.dwLanguageId = langid;
    return show_message_box( &msgbox, timeout );
}

/**************************************************************************
 *		MessageBoxIndirectA (USER32.@)
 */
INT WINAPI MessageBoxIndirectA( const MSGBOXPARAMSA *msgbox )
{
    MSGBOXPARAMSW msgboxW;
    UNICODE_STRING textW, captionW, iconW;
    int ret;

    if (IS_INTRESOURCE(msgbox->lpszText))
        textW.Buffer = (LPWSTR)msgbox->lpszText;
    else
        RtlCreateUnicodeStringFromAsciiz(&textW, msgbox->lpszText);
    if (IS_INTRESOURCE(msgbox->lpszCaption))
        captionW.Buffer = (LPWSTR)msgbox->lpszCaption;
    else
        RtlCreateUnicodeStringFromAsciiz(&captionW, msgbox->lpszCaption);

    if (msgbox->dwStyle & MB_USERICON)
    {
        if (IS_INTRESOURCE(msgbox->lpszIcon))
            iconW.Buffer = (LPWSTR)msgbox->lpszIcon;
        else
            RtlCreateUnicodeStringFromAsciiz(&iconW, msgbox->lpszIcon);
    }
    else
        iconW.Buffer = NULL;

    msgboxW.cbSize = sizeof(msgboxW);
    msgboxW.hwndOwner = msgbox->hwndOwner;
    msgboxW.hInstance = msgbox->hInstance;
    msgboxW.lpszText = textW.Buffer;
    msgboxW.lpszCaption = captionW.Buffer;
    msgboxW.dwStyle = msgbox->dwStyle;
    msgboxW.lpszIcon = iconW.Buffer;
    msgboxW.dwContextHelpId = msgbox->dwContextHelpId;
    msgboxW.lpfnMsgBoxCallback = msgbox->lpfnMsgBoxCallback;
    msgboxW.dwLanguageId = msgbox->dwLanguageId;

    ret = MessageBoxIndirectW(&msgboxW);

    if (!IS_INTRESOURCE(textW.Buffer)) RtlFreeUnicodeString(&textW);
    if (!IS_INTRESOURCE(captionW.Buffer)) RtlFreeUnicodeString(&captionW);
    if (!IS_INTRESOURCE(iconW.Buffer)) RtlFreeUnicodeString(&iconW);
    return ret;
}

/**************************************************************************
 *		MessageBoxIndirectW (USER32.@)
 */
INT WINAPI MessageBoxIndirectW( const MSGBOXPARAMSW *msgbox )
{
    return show_message_box( msgbox, INFINITE );
}

static int show_message_box( const MSGBOXPARAMSW *msgbox, DWORD timeout )
{
    struct timed_msgbox timed = { msgbox, timeout };
    DLGTEMPLATE *template = NULL;
    int ret = 0;
    UINT i;
    struct ThreadWindows threadWindows;

    if ((msgbox->dwStyle & (MB_SERVICE_NOTIFICATION | MB_DEFAULT_DESKTOP_ONLY)) && !IS_INTRESOURCE(msgbox->lpszText))
    {
        if (msgbox->hwndOwner)
        {
            SetLastError( ERROR_INVALID_PARAMETER );
            return 0;
        }
        return service_box( msgbox, timeout );
    }
    if ((msgbox->dwStyle & MB_TYPEMASK) > MB_CANCELTRYCONTINUE)
    {
        SetLastError( ERROR_INVALID_MSGBOX_STYLE );
        return 0;
    }

    timed.caption = load_box_text( msgbox->hInstance, msgbox->lpszCaption, IDS_ERROR );
    timed.text = load_box_text( msgbox->hInstance, msgbox->lpszText, 0 );
    if (timed.caption && timed.text) template = create_box_template( msgbox, timed.caption, timed.text );
    if (!template)
    {
        HeapFree( GetProcessHeap(), 0, timed.text );
        HeapFree( GetProcessHeap(), 0, timed.caption );
        return 0;
    }

    if ((msgbox->dwStyle & MB_TASKMODAL) && (msgbox->hwndOwner==NULL))
    {
        threadWindows.numHandles = 0;
        threadWindows.numAllocs = 10;
        threadWindows.handles = HeapAlloc(GetProcessHeap(), 0, 10*sizeof(HWND));
#ifdef __LIBERNT__
        if (threadWindows.handles != NULL)
            EnumThreadWindows(GetCurrentThreadId(), MSGBOX_EnumProc, (LPARAM)&threadWindows);
#else
        EnumThreadWindows(GetCurrentThreadId(), MSGBOX_EnumProc, (LPARAM)&threadWindows);
#endif
    }

    NtUserModifyUserStartupInfoFlags( STARTF_USESHOWWINDOW, 0 );
    ret = DialogBoxIndirectParamW( msgbox->hInstance, template, msgbox->hwndOwner, MSGBOX_DlgProc, (LPARAM)&timed );
    if (ret == -1) ret = 0;
    if (ret == IDCANCEL && (msgbox->dwStyle & MB_TYPEMASK) == MB_OK) ret = IDOK;
    HeapFree( GetProcessHeap(), 0, template );
    HeapFree( GetProcessHeap(), 0, timed.text );
    HeapFree( GetProcessHeap(), 0, timed.caption );

    if ((msgbox->dwStyle & MB_TASKMODAL) && (msgbox->hwndOwner==NULL))
    {
        for (i = 0; i < threadWindows.numHandles; i++)
            NtUserEnableWindow(threadWindows.handles[i], TRUE);
        HeapFree(GetProcessHeap(), 0, threadWindows.handles);
    }
    return ret;
}
