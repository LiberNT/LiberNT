/*
 * WoW64 User functions
 *
 * Copyright 2021 Jacek Caban for CodeWeavers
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

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "ntuser.h"
#include "rimext.h"
#include "shellapi.h"
#include "shlobj.h"
#include "wow64win_private.h"
#include "../wow64/iostatus32.h"
#ifdef __LIBERNT__
#include "native_stubs.h"
#endif
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wow);

typedef struct
{
    DWORD cbSize;
    DWORD fMask;
    DWORD dwStyle;
    UINT  cyMax;
    ULONG hbrBack;
    DWORD dwContextHelpID;
    ULONG dwMenuData;
} MENUINFO32;

typedef struct
{
    UINT    cbSize;
    UINT    fMask;
    UINT    fType;
    UINT    fState;
    UINT    wID;
    UINT32  hSubMenu;
    UINT32  hbmpChecked;
    UINT32  hbmpUnchecked;
    UINT32  dwItemData;
    UINT32  dwTypeData;
    UINT    cch;
    UINT32  hbmpItem;
} MENUITEMINFOW32;

typedef struct
{
    UINT32  hwnd;
    UINT    message;
    UINT32  wParam;
    UINT32  lParam;
    DWORD   time;
    POINT   pt;
} MSG32;

typedef struct
{
    DWORD dwType;
    DWORD dwSize;
    UINT32 hDevice;
    UINT32 wParam;
} RAWINPUTHEADER32;

typedef struct
{
    POINTER_INPUT_TYPE pointerType;
    UINT32 pointerId;
    UINT32 frameId;
    POINTER_FLAGS pointerFlags;
    UINT32 sourceDevice;
    UINT32 hwndTarget;
    POINT ptPixelLocation;
    POINT ptHimetricLocation;
    POINT ptPixelLocationRaw;
    POINT ptHimetricLocationRaw;
    DWORD dwTime;
    UINT32 historyCount;
    INT32 InputData;
    DWORD dwKeyStates;
    UINT64 PerformanceCount;
    POINTER_BUTTON_CHANGE_TYPE ButtonChangeType;
} POINTER_INFO32;

typedef struct
{
    POINTER_INFO32 pointerInfo;
    TOUCH_FLAGS touchFlags;
    UINT32 touchMask;
    RECT rcContact;
    RECT rcContactRaw;
    UINT32 orientation;
    UINT32 pressure;
} POINTER_TOUCH_INFO32;

typedef struct
{
    POINTER_INFO32 pointerInfo;
    PEN_FLAGS penFlags;
    PEN_MASK penMask;
    UINT32 pressure;
    UINT32 rotation;
    INT32 tiltX;
    INT32 tiltY;
} POINTER_PEN_INFO32;

C_ASSERT(FIELD_OFFSET(POINTER_INFO32, PerformanceCount) == 72);
C_ASSERT(sizeof(POINTER_INFO32) == 88);
C_ASSERT(sizeof(POINTER_TOUCH_INFO32) == 136);
C_ASSERT(sizeof(POINTER_PEN_INFO32) == 112);

typedef struct
{
    USHORT usUsagePage;
    USHORT usUsage;
    DWORD dwFlags;
    UINT32 hwndTarget;
} RAWINPUTDEVICE32;

typedef struct
{
    UINT32 hDevice;
    DWORD dwType;
} RAWINPUTDEVICELIST32;

typedef struct
{
    LONG    dx;
    LONG    dy;
    DWORD   mouseData;
    DWORD   dwFlags;
    DWORD   time;
    ULONG   dwExtraInfo;
} MOUSEINPUT32;

typedef struct
{
    WORD    wVk;
    WORD    wScan;
    DWORD   dwFlags;
    DWORD   time;
    ULONG   dwExtraInfo;
} KEYBDINPUT32;

typedef struct
{
    DWORD type;
    union
    {
        MOUSEINPUT32   mi;
        KEYBDINPUT32   ki;
        HARDWAREINPUT  hi;
    } DUMMYUNIONNAME;
} INPUT32;

typedef struct
{
    int x;
    int y;
    DWORD time;
    ULONG dwExtraInfo;
} MOUSEMOVEPOINT32;

typedef struct
{
    UINT32 hdc;
    BOOL   fErase;
    RECT   rcPaint;
    BOOL   fRestore;
    BOOL   fIncUpdate;
    BYTE   rgbReserved[32];
} PAINTSTRUCT32;

typedef struct
{
    ULONG lpCreateParams;
    ULONG hInstance;
    ULONG hMenu;
    ULONG hwndParent;
    INT   cy;
    INT   cx;
    INT   y;
    INT   x;
    LONG  style;
    ULONG lpszName;
    ULONG lpszClass;
    DWORD dwExStyle;
} CREATESTRUCT32;

typedef struct
{
    ULONG szClass;
    ULONG szTitle;
    ULONG hOwner;
    INT   x;
    INT   y;
    INT   cx;
    INT   cy;
    DWORD style;
    ULONG lParam;
} MDICREATESTRUCT32;

typedef struct
{
    ULONG hmenuIn;
    ULONG hmenuNext;
    ULONG hwndNext;
} MDINEXTMENU32;

typedef struct
{
    LONG  lResult;
    LONG  lParam;
    LONG  wParam;
    DWORD message;
    ULONG hwnd;
} CWPRETSTRUCT32;

typedef struct
{
    ULONG hwnd;
    ULONG hwndInsertAfter;
    INT   x;
    INT   y;
    INT   cx;
    INT   cy;
    UINT  flags;
} WINDOWPOS32;

typedef struct
{
    RECT  rgrc[3];
    ULONG lppos;
} NCCALCSIZE_PARAMS32;

typedef struct
{
    UINT  CtlType;
    UINT  CtlID;
    ULONG hwndItem;
    UINT  itemID1;
    ULONG itemData1;
    UINT  itemID2;
    ULONG itemData2;
    DWORD dwLocaleId;
} COMPAREITEMSTRUCT32;

typedef struct
{
    ULONG dwData;
    DWORD cbData;
    ULONG lpData;
} COPYDATASTRUCT32;

typedef struct
{
    UINT   cbSize;
    INT    iContextType;
    INT    iCtrlId;
    ULONG  hItemHandle;
    DWORD  dwContextId;
    POINT  MousePos;
} HELPINFO32;

typedef struct
{
    UINT  CtlType;
    UINT  CtlID;
    UINT  itemID;
    UINT  itemWidth;
    UINT  itemHeight;
    ULONG itemData;
} MEASUREITEMSTRUCT32;

typedef struct
{
    UINT  CtlType;
    UINT  CtlID;
    UINT  itemID;
    UINT  itemAction;
    UINT  itemState;
    ULONG hwndItem;
    ULONG hDC;
    RECT  rcItem;
    ULONG itemData;
} DRAWITEMSTRUCT32;

typedef struct
{
    DWORD cbSize;
    RECT  rcItem;
    RECT  rcButton;
    DWORD stateButton;
    ULONG hwndCombo;
    ULONG hwndItem;
    ULONG hwndList;
} COMBOBOXINFO32;

typedef struct
{
    ULONG lParam;
    ULONG wParam;
    UINT  message;
    ULONG hwnd;
} CWPSTRUCT32;

typedef struct
{
    POINT pt;
    ULONG hwnd;
    UINT  wHitTestCode;
    ULONG dwExtraInfo;
    DWORD mouseData;
} MOUSEHOOKSTRUCTEX32;

typedef struct
{
    POINT pt;
    DWORD mouseData;
    DWORD flags;
    DWORD time;
    ULONG dwExtraInfo;
} MSLLHOOKSTRUCT32;

typedef struct
{
    DWORD  vkCode;
    DWORD  scanCode;
    DWORD  flags;
    DWORD  time;
    ULONG  dwExtraInfo;
} KBDLLHOOKSTRUCT32;

typedef struct
{
    UINT  message;
    UINT  paramL;
    UINT  paramH;
    DWORD time;
    ULONG hwnd;
} EVENTMSG32;

typedef struct
{
    BOOL  fMouse;
    ULONG hWndActive;
} CBTACTIVATESTRUCT32;

typedef struct
{
    UINT  CtlType;
    UINT  CtlID;
    UINT  itemID;
    ULONG hwndItem;
    ULONG itemData;
} DELETEITEMSTRUCT32;

typedef struct
{
    UINT   cbSize;
    UINT   style;
    ULONG  lpfnWndProc;
    INT    cbClsExtra;
    INT    cbWndExtra;
    ULONG  hInstance;
    ULONG  hIcon;
    ULONG  hCursor;
    ULONG  hbrBackground;
    ULONG  lpszMenuName;
    ULONG  lpszClassName;
    ULONG  hIconSm;
} WNDCLASSEXW32;

struct client_menu_name32
{
    ULONG nameA;
    ULONG nameW;
    ULONG nameUS;
};

struct win_proc_params32
{
    ULONG func;
    ULONG hwnd;
    UINT msg;
    ULONG wparam;
    ULONG lparam;
    BOOL ansi;
    BOOL ansi_dst;
    enum wm_char_mapping mapping;
    ULONG dpi_context;
    ULONG procA;
    ULONG procW;
};

struct win_hook_params32
{
    ULONG proc;
    ULONG handle;
    DWORD pid;
    DWORD tid;
    int id;
    int code;
    ULONG wparam;
    ULONG lparam;
    BOOL prev_unicode;
    BOOL next_unicode;
    WCHAR module[1];
};

struct win_event_hook_params32
{
    DWORD event;
    ULONG hwnd;
    LONG object_id;
    LONG child_id;
    ULONG handle;
    DWORD tid;
    DWORD time;
    ULONG proc;
    WCHAR module[MAX_PATH];
};

struct draw_text_params32
{
    ULONG hdc;
    int count;
    RECT rect;
    UINT flags;
    WCHAR str[1];
};

struct unpack_dde_message_params32
{
    ULONG hwnd;
    UINT message;
    LONG wparam;
    LONG lparam;
    char data[1];
};

static MSG *msg_32to64( MSG *msg, const MSG32 *msg32 )
{
    if (!msg32) return NULL;

    msg->hwnd    = LongToHandle( msg32->hwnd );
    msg->message = msg32->message;
    msg->wParam  = msg32->wParam;
    msg->lParam  = msg32->lParam;
    msg->time    = msg32->time;
    msg->pt      = msg32->pt;
    return msg;
}

static MSG32 *msg_64to32( const MSG *msg64, MSG32 *msg32 )
{
    MSG32 msg;

    if (!msg32) return NULL;

    msg.hwnd    = HandleToLong( msg64->hwnd );
    msg.message = msg64->message;
    msg.wParam  = msg64->wParam;
    msg.lParam  = msg64->lParam;
    msg.time    = msg64->time;
    msg.pt      = msg64->pt;
    memcpy( msg32, &msg, sizeof(msg) );
    return msg32;
}

static struct client_menu_name *client_menu_name_32to64( struct client_menu_name *name,
                                                         const struct client_menu_name32 *name32 )
{
    if (!name32) return NULL;
    name->nameA = UlongToPtr( name32->nameA );
    name->nameW = UlongToPtr( name32->nameW );
    name->nameUS = UlongToPtr( name32->nameUS );
    return name;
}

static struct client_menu_name32 *client_menu_name_64to32( const struct client_menu_name *name64,
                                                           struct client_menu_name32 *name32 )
{
    if (name32)
    {
        struct client_menu_name32 name;
        name.nameA = PtrToUlong( name64->nameA );
        name.nameW = PtrToUlong( name64->nameW );
        name.nameUS = PtrToUlong( name64->nameUS );
        memcpy( name32, &name, sizeof(name) );
    }
    return name32;
}

static void win_proc_params_64to32( const struct win_proc_params *src, struct win_proc_params32 *dst )
{
    struct win_proc_params32 params;

    params.func = PtrToUlong( src->func );
    params.hwnd = HandleToUlong( src->hwnd );
    params.msg = src->msg;
    params.wparam = src->wparam;
    params.lparam = src->lparam;
    params.ansi = src->ansi;
    params.ansi_dst = src->ansi_dst;
    params.mapping = src->mapping;
    params.dpi_context = src->dpi_context;
    params.procA = PtrToUlong( src->procA );
    params.procW = PtrToUlong( src->procW );
    memcpy( dst, &params, sizeof(params) );
}

static void createstruct_32to64( const CREATESTRUCT32 *from, CREATESTRUCTW *to )

{
    to->lpCreateParams = UlongToPtr( from->lpCreateParams );
    to->hInstance      = UlongToPtr( from->hInstance );
    to->hMenu          = LongToHandle( from->hMenu );
    to->hwndParent     = LongToHandle( from->hwndParent );
    to->cy             = from->cy;
    to->cx             = from->cx;
    to->y              = from->y;
    to->x              = from->x;
    to->style          = from->style;
    to->dwExStyle      = from->dwExStyle;
    to->lpszName       = UlongToPtr( from->lpszName );
    to->lpszClass      = UlongToPtr( from->lpszClass );
}

static void createstruct_64to32( const CREATESTRUCTW *from, CREATESTRUCT32 *to )
{
    CREATESTRUCT32 cs;

    cs.lpCreateParams = PtrToUlong( from->lpCreateParams );
    cs.hInstance      = PtrToUlong( from->hInstance );
    cs.hMenu          = HandleToUlong( from->hMenu );
    cs.hwndParent     = HandleToUlong( from->hwndParent );
    cs.cy             = from->cy;
    cs.cx             = from->cx;
    cs.y              = from->y;
    cs.x              = from->x;
    cs.style          = from->style;
    cs.lpszName       = PtrToUlong( from->lpszName );
    cs.lpszClass      = PtrToUlong( from->lpszClass );
    cs.dwExStyle      = from->dwExStyle;
    memcpy( to, &cs, sizeof(cs) );
}

static void winpos_32to64( WINDOWPOS *dst, const WINDOWPOS32 *src )
{
    dst->hwnd            = LongToHandle( src->hwnd );
    dst->hwndInsertAfter = LongToHandle( src->hwndInsertAfter );
    dst->x               = src->x;
    dst->y               = src->y;
    dst->cx              = src->cx;
    dst->cy              = src->cy;
    dst->flags           = src->flags;
}

static void winpos_64to32( const WINDOWPOS *src, WINDOWPOS32 *dst )
{
    WINDOWPOS32 wp;

    wp.hwnd            = HandleToUlong( src->hwnd );
    wp.hwndInsertAfter = HandleToUlong( src->hwndInsertAfter );
    wp.x               = src->x;
    wp.y               = src->y;
    wp.cx              = src->cx;
    wp.cy              = src->cy;
    wp.flags           = src->flags;
    memcpy( dst, &wp, sizeof(wp) );
}

static PAINTSTRUCT *paintstruct_32to64( PAINTSTRUCT *ps, const PAINTSTRUCT32 *ps32 )
{
    if (!ps32) return NULL;
    ps->hdc        = ULongToHandle( ps32->hdc );
    ps->fErase     = ps32->fErase;
    ps->rcPaint    = ps32->rcPaint;
    ps->fRestore   = ps32->fRestore;
    ps->fIncUpdate = ps32->fIncUpdate;
    return ps;
}

static MOUSEHOOKSTRUCTEX32 *mousehookstruct_64to32( const MOUSEHOOKSTRUCTEX *hook64,
                                                    MOUSEHOOKSTRUCTEX32 *hook32 )
{
    MOUSEHOOKSTRUCTEX32 hook;

    if (!hook64) return NULL;

    hook.pt           = hook64->pt;
    hook.hwnd         = HandleToUlong( hook64->hwnd );
    hook.wHitTestCode = hook64->wHitTestCode;
    hook.dwExtraInfo  = hook64->dwExtraInfo;
    hook.mouseData    = hook64->mouseData;
    memcpy( hook32, &hook, sizeof(hook) );
    return hook32;
}

static NTSTATUS dispatch_callback( ULONG id, void *args, ULONG len )
{
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status = Wow64KiUserCallbackDispatcher( id, args, len, &ret_ptr, &ret_len );
    return NtCallbackReturn( ret_ptr, ret_len, status );
}

static NTSTATUS WINAPI wow64_NtUserCallEnumDisplayMonitor( void *arg, ULONG size )
{
    struct enum_display_monitor_params *params = arg;
    struct
    {
        ULONG proc;
        ULONG monitor;
        ULONG hdc;
        RECT rect;
        ULONG lparam;
    } params32;

    params32.proc = PtrToUlong( params->proc );
    params32.monitor = HandleToUlong( params->monitor );
    params32.hdc = HandleToUlong( params->hdc );
    params32.rect = params->rect;
    params32.lparam = params->lparam;
    return dispatch_callback( NtUserCallEnumDisplayMonitor, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserCallSendAsyncCallback( void *arg, ULONG size )
{
    struct send_async_params *params = arg;
    struct
    {
        ULONG callback;
        ULONG hwnd;
        UINT msg;
        ULONG data;
        ULONG result;
    } params32;

    params32.callback = PtrToUlong( params->callback );
    params32.hwnd = HandleToUlong( params->hwnd );
    params32.msg = params->msg;
    params32.data = params->data;
    params32.result = params->result;
    return dispatch_callback( NtUserCallSendAsyncCallback, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserCallWinEventHook( void *arg, ULONG size )
{
    struct win_event_hook_params *params = arg;
    struct win_event_hook_params32 params32;

    params32.event = params->event;
    params32.hwnd = HandleToUlong( params->hwnd );
    params32.object_id = params->object_id;
    params32.child_id = params->child_id;
    params32.handle = HandleToUlong( params->handle );
    params32.tid = params->tid;
    params32.time = params->time;
    params32.proc = PtrToUlong( params->proc );

    size -= FIELD_OFFSET( struct win_event_hook_params, module );
    if (size) memcpy( params32.module, params->module, size );
    return dispatch_callback( NtUserCallWinEventHook, &params32,
                              FIELD_OFFSET( struct win_event_hook_params32, module ) + size);
}

static size_t packed_message_64to32( UINT message, WPARAM wparam,
                                     const void *params64, void *params32, size_t size )
{
    if (!size) return 0;

    switch (message)
    {
    case WM_NCCREATE:
    case WM_CREATE:
        {
            CREATESTRUCT32 *cs32 = params32;
            const CREATESTRUCTW *cs64 = params64;

            createstruct_64to32( cs64, cs32 );
            size -= sizeof(*cs64);
            if (size) memmove( cs32 + 1, cs64 + 1, size );
            return sizeof(*cs32) + size;
        }

    case WM_NCCALCSIZE:
        if (wparam)
        {
            NCCALCSIZE_PARAMS32 ncp32;
            const NCCALCSIZE_PARAMS *ncp64 = params64;

            ncp32.rgrc[0] = ncp64->rgrc[0];
            ncp32.rgrc[1] = ncp64->rgrc[1];
            ncp32.rgrc[2] = ncp64->rgrc[2];
            winpos_64to32( (const WINDOWPOS *)(ncp64 + 1),
                           (WINDOWPOS32 *)((const char *)params32 + sizeof(ncp32)) );
            memcpy( params32, &ncp32, sizeof(ncp32) );
            return sizeof(ncp32) + sizeof(WINDOWPOS32);
        }
        break;

    case WM_DRAWITEM:
        {
            DRAWITEMSTRUCT32 dis32;
            const DRAWITEMSTRUCT *dis64 = params64;

            dis32.CtlType       = dis64->CtlType;
            dis32.CtlID         = dis64->CtlID;
            dis32.itemID        = dis64->itemID;
            dis32.itemAction    = dis64->itemAction;
            dis32.itemState     = dis64->itemState;
            dis32.hwndItem      = HandleToLong( dis64->hwndItem );
            dis32.hDC           = HandleToUlong( dis64->hDC );
            dis32.itemData      = dis64->itemData;
            dis32.rcItem.left   = dis64->rcItem.left;
            dis32.rcItem.top    = dis64->rcItem.top;
            dis32.rcItem.right  = dis64->rcItem.right;
            dis32.rcItem.bottom = dis64->rcItem.bottom;
            memcpy( params32, &dis32, sizeof(dis32) );
            return sizeof(dis32);
        }

    case WM_MEASUREITEM:
        {
            MEASUREITEMSTRUCT32 mis32;
            const MEASUREITEMSTRUCT *mis64 = params64;

            mis32.CtlType    = mis64->CtlType;
            mis32.CtlID      = mis64->CtlID;
            mis32.itemID     = mis64->itemID;
            mis32.itemWidth  = mis64->itemWidth;
            mis32.itemHeight = mis64->itemHeight;
            mis32.itemData   = mis64->itemData;
            memcpy( params32, &mis32, sizeof(mis32) );
            return sizeof(mis32);
        }

    case WM_DELETEITEM:
        {
            DELETEITEMSTRUCT32 dis32;
            const DELETEITEMSTRUCT *dis64 = params64;

            dis32.CtlType  = dis64->CtlType;
            dis32.CtlID    = dis64->CtlID;
            dis32.itemID   = dis64->itemID;
            dis32.hwndItem = HandleToLong( dis64->hwndItem );
            dis32.itemData = dis64->itemData;
            memcpy( params32, &dis32, sizeof(dis32) );
            return sizeof(dis32);
        }

    case WM_COMPAREITEM:
        {
            COMPAREITEMSTRUCT32 cis32;
            const COMPAREITEMSTRUCT *cis64 = params64;

            cis32.CtlType    = cis64->CtlType;
            cis32.CtlID      = cis64->CtlID;
            cis32.hwndItem   = HandleToLong( cis64->hwndItem );
            cis32.itemID1    = cis64->itemID1;
            cis32.itemData1  = cis64->itemData1;
            cis32.itemID2    = cis64->itemID2;
            cis32.itemData2  = cis64->itemData2;
            cis32.dwLocaleId = cis64->dwLocaleId;
            memcpy( params32, &cis32, sizeof(cis32) );
            return sizeof(cis32);
        }

    case WM_WINDOWPOSCHANGING:
    case WM_WINDOWPOSCHANGED:
        winpos_64to32( params64, params32 );
        return sizeof(WINDOWPOS32);

    case WM_COPYDATA:
        {
            COPYDATASTRUCT32 cds32;
            const COPYDATASTRUCT *cds64 = params64;

            cds32.dwData = cds64->dwData;
            cds32.cbData = cds64->cbData;
            cds32.lpData = PtrToUlong( cds64->lpData );
            memcpy( params32, &cds32, sizeof(cds32) );
            size -= sizeof(cds32);
            if (size) memmove( (char *)params32 + sizeof(cds32), cds64 + 1, size );
            return sizeof(cds32) + size;
        }
    case WM_HELP:
        {
            HELPINFO32 hi32;
            const HELPINFO *hi64 = params64;

            hi32.cbSize       = sizeof(hi32);
            hi32.iContextType = hi64->iContextType;
            hi32.iCtrlId      = hi64->iCtrlId;
            hi32.hItemHandle  = HandleToLong( hi64->hItemHandle );
            hi32.dwContextId  = hi64->dwContextId;
            hi32.MousePos     = hi64->MousePos;
            memcpy( params32, &hi32, sizeof(hi32) );
            return sizeof(hi32);
        }

    case WM_GETDLGCODE:
        msg_64to32( params64, params32 );
        return sizeof(MSG32);

    case WM_NEXTMENU:
        {
            MDINEXTMENU32 *next32 = params32;
            const MDINEXTMENU *next64 = params64;

            next32->hmenuIn   = HandleToLong( next64->hmenuIn );
            next32->hmenuNext = HandleToLong( next64->hmenuNext );
            next32->hwndNext  = HandleToLong( next64->hwndNext );
            return sizeof(*next32);
        }

    case WM_MDICREATE:
        {
            MDICREATESTRUCT32 mcs32;
            const MDICREATESTRUCTW *mcs64 = params64;

            mcs32.szClass = PtrToUlong( mcs64->szClass );
            mcs32.szTitle = PtrToUlong( mcs64->szTitle );
            mcs32.hOwner  = HandleToLong( mcs64->hOwner );
            mcs32.x       = mcs64->x;
            mcs32.y       = mcs64->y;
            mcs32.cx      = mcs64->cx;
            mcs32.cy      = mcs64->cy;
            mcs32.style   = mcs64->style;
            mcs32.lParam  = mcs64->lParam;
            size -= sizeof(*mcs64);
            if (size) memmove( (char *)params32 + sizeof(mcs32), mcs64 + 1, size );
            memcpy( params32, &mcs32, sizeof(mcs32) );
            return sizeof(mcs32) + size;
        }

    case CB_GETCOMBOBOXINFO:
        {
            COMBOBOXINFO32 ci32;
            const COMBOBOXINFO *ci64 = params64;

            ci32.cbSize      = sizeof(ci32);
            ci32.rcItem      = ci64->rcItem;
            ci32.rcButton    = ci64->rcButton;
            ci32.stateButton = ci64->stateButton;
            ci32.hwndCombo   = HandleToLong( ci64->hwndCombo );
            ci32.hwndItem    = HandleToLong( ci64->hwndItem );
            ci32.hwndList    = HandleToLong( ci64->hwndList );
            memcpy( params32, &ci32, sizeof(ci32) );
            return sizeof(ci32);
        }
    }

    memmove( params32, params64, size );
    return size;
}

static size_t packed_result_32to64( UINT message, WPARAM wparam, const void *params32,
                                    size_t size, void *params64 )
{
    if (!size) return 0;

    switch (message)
    {
    case WM_NCCREATE:
    case WM_CREATE:
        if (size >= sizeof(CREATESTRUCT32))
        {
            const CREATESTRUCT32 *cs32 = params32;
            CREATESTRUCTW *cs64 = params64;

            cs64->lpCreateParams = UlongToPtr( cs32->lpCreateParams );
            cs64->hInstance      = UlongToPtr( cs32->hInstance );
            cs64->hMenu          = LongToHandle( cs32->hMenu );
            cs64->hwndParent     = LongToHandle( cs32->hwndParent );
            cs64->cy             = cs32->cy;
            cs64->cx             = cs32->cx;
            cs64->y              = cs32->y;
            cs64->x              = cs32->x;
            cs64->style          = cs32->style;
            cs64->dwExStyle      = cs32->dwExStyle;
            return sizeof(*cs64);
        }
        break;

    case WM_NCCALCSIZE:
        if (wparam)
        {
            const NCCALCSIZE_PARAMS32 *ncp32 = params32;
            NCCALCSIZE_PARAMS *ncp64 = params64;

            ncp64->rgrc[0] = ncp32->rgrc[0];
            ncp64->rgrc[1] = ncp32->rgrc[1];
            ncp64->rgrc[2] = ncp32->rgrc[2];
            winpos_32to64( (WINDOWPOS *)(ncp64 + 1), (const WINDOWPOS32 *)(ncp32 + 1) );
            return sizeof(*ncp64) + sizeof(WINDOWPOS);
        }
        break;

    case WM_MEASUREITEM:
        {
            const MEASUREITEMSTRUCT32 *mis32 = params32;
            MEASUREITEMSTRUCT *mis64 = params64;

            mis64->CtlType    = mis32->CtlType;
            mis64->CtlID      = mis32->CtlID;
            mis64->itemID     = mis32->itemID;
            mis64->itemWidth  = mis32->itemWidth;
            mis64->itemHeight = mis32->itemHeight;
            mis64->itemData   = mis32->itemData;
            return sizeof(*mis64);
        }

    case WM_WINDOWPOSCHANGING:
    case WM_WINDOWPOSCHANGED:
        winpos_32to64( params64, params32 );
        return sizeof(WINDOWPOS);

    case WM_NEXTMENU:
        {
            const MDINEXTMENU32 *next32 = params32;
            MDINEXTMENU *next64 = params64;

            next64->hmenuIn   = LongToHandle( next32->hmenuIn );
            next64->hmenuNext = LongToHandle( next32->hmenuNext );
            next64->hwndNext  = LongToHandle( next32->hwndNext );
            return sizeof(*next64);
        }

    case CB_GETCOMBOBOXINFO:
        {
            const COMBOBOXINFO32 *ci32 = params32;
            COMBOBOXINFO *ci64 = params64;

            ci64->cbSize      = sizeof(*ci32);
            ci64->rcItem      = ci32->rcItem;
            ci64->rcButton    = ci32->rcButton;
            ci64->stateButton = ci32->stateButton;
            ci64->hwndCombo   = LongToHandle( ci32->hwndCombo );
            ci64->hwndItem    = LongToHandle( ci32->hwndItem );
            ci64->hwndList    = LongToHandle( ci32->hwndList );
            return sizeof(*ci64);
        }

    case WM_GETTEXT:
    case WM_ASKCBFORMATNAME:
    case WM_GETMINMAXINFO:
    case WM_STYLECHANGING:
    case SBM_SETSCROLLINFO:
    case SBM_GETSCROLLINFO:
    case SBM_GETSCROLLBARINFO:
    case EM_GETSEL:
    case SBM_GETRANGE:
    case CB_GETEDITSEL:
    case EM_SETRECT:
    case EM_GETRECT:
    case EM_SETRECTNP:
    case LB_GETITEMRECT:
    case CB_GETDROPPEDCONTROLRECT:
    case EM_GETLINE:
    case CB_GETLBTEXT:
    case LB_GETTEXT:
    case LB_GETSELITEMS:
    case WM_SIZING:
    case WM_MOVING:
    case WM_MDIGETACTIVE:
        break;

    default:
        return 0;
    }

    if (size) memcpy( params64, params32, size );
    return size;
}

static NTSTATUS WINAPI wow64_NtUserCallWinProc( void *arg, ULONG size )
{
    struct win_proc_params *params = arg;
    struct win_proc_params32 *params32 = arg;
    size_t lparam_size = 0, offset32 = sizeof(*params32);
    LRESULT result = 0;
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status;

    win_proc_params_64to32( params, params32 );
    if (size > sizeof(*params))
    {
        const size_t offset64 = (sizeof(*params) + 15) & ~15;
        offset32 = (offset32 + 15) & ~15;
        lparam_size = packed_message_64to32( params32->msg, params32->wparam,
                                             (char *)params + offset64,
                                             (char *)params32 + offset32,
                                             size - offset64 );
    }

    status = Wow64KiUserCallbackDispatcher( NtUserCallWinProc, params32,
                                            offset32 + lparam_size,
                                            &ret_ptr, &ret_len );

    if (ret_len >= sizeof(LONG))
    {
        LRESULT *result_ptr = arg;
        result = *(LONG *)ret_ptr;
        ret_len = packed_result_32to64( params32->msg, params32->wparam, (LONG *)ret_ptr + 1,
                                        ret_len - sizeof(LONG), result_ptr + 1 );
        *result_ptr = result;
        return NtCallbackReturn( result_ptr, sizeof(*result_ptr) + ret_len, status );
    }

    return NtCallbackReturn( &result, sizeof(result), status );
}

static UINT hook_lparam_64to32( int id, int code, const void *lp, size_t size, void *lp32 )
{
    if (!size) return 0;

    switch (id)
    {
    case WH_SYSMSGFILTER:
    case WH_MSGFILTER:
    case WH_GETMESSAGE:
        msg_64to32( lp, lp32 );
        return sizeof(MSG32);

    case WH_CBT:
        switch (code)
        {
        case HCBT_CREATEWND:
            return packed_message_64to32( WM_CREATE, 0, lp, lp32, size );

        case HCBT_ACTIVATE:
            {
                const CBTACTIVATESTRUCT *cbt = lp;
                CBTACTIVATESTRUCT32 cbt32;
                cbt32.fMouse     = cbt->fMouse;
                cbt32.hWndActive = HandleToUlong( cbt->hWndActive );
                memcpy( lp32, &cbt32, sizeof(cbt32) );
                return sizeof(cbt32);
            }

        case HCBT_CLICKSKIPPED:
            mousehookstruct_64to32( lp, lp32 );
            return sizeof(MOUSEHOOKSTRUCTEX32);
        }
        break;

    case WH_CALLWNDPROC:
        {
            const CWPSTRUCT *cwp = lp;
            CWPSTRUCT32 cwp32;
            cwp32.lParam  = cwp->lParam;
            cwp32.wParam  = cwp->wParam;
            cwp32.message = cwp->message;
            cwp32.hwnd    = HandleToUlong( cwp->hwnd );
            memcpy( lp32, &cwp32, sizeof(cwp32) );
            if (size > sizeof(*cwp))
            {
                const size_t offset64 = (sizeof(*cwp) + 15) & ~15;
                const size_t offset32 = (sizeof(cwp32) + 15) & ~15;
                size = packed_message_64to32( cwp32.message, cwp32.wParam,
                                              (const char *)lp + offset64,
                                              (char *)lp32 + offset32, size - offset64 );
                return offset32 + size;
            }
            return sizeof(cwp32);
        }

    case WH_CALLWNDPROCRET:
        {
            const CWPRETSTRUCT *cwpret = lp;
            CWPRETSTRUCT32 cwpret32;
            cwpret32.lResult = cwpret->lResult;
            cwpret32.lParam  = cwpret->lParam;
            cwpret32.wParam  = cwpret->wParam;
            cwpret32.message = cwpret->message;
            cwpret32.hwnd    = HandleToUlong( cwpret->hwnd );
            memcpy( lp32, &cwpret32, sizeof(cwpret32) );
            if (size > sizeof(*cwpret))
            {
                const size_t offset64 = (sizeof(*cwpret) + 15) & ~15;
                const size_t offset32 = (sizeof(cwpret32) + 15) & ~15;
                size = packed_message_64to32( cwpret32.message, cwpret32.wParam,
                                              (const char *)lp + offset64,
                                              (char *)lp32 + offset32, size - offset64 );
                return offset32 + size;
            }
            return sizeof(cwpret32);
        }

    case WH_MOUSE:
        mousehookstruct_64to32( lp, lp32 );
        return sizeof(MOUSEHOOKSTRUCTEX32);

    case WH_MOUSE_LL:
        {
            const MSLLHOOKSTRUCT *hook = lp;
            MSLLHOOKSTRUCT32 hook32;
            hook32.pt          = hook->pt;
            hook32.mouseData   = hook->mouseData;
            hook32.flags       = hook->flags;
            hook32.time        = hook->time;
            hook32.dwExtraInfo = hook->dwExtraInfo;
            memcpy( lp32, &hook32, sizeof(hook32) );
            return sizeof(hook32);
        }

    case WH_KEYBOARD_LL:
        {
            const KBDLLHOOKSTRUCT *hook = lp;
            KBDLLHOOKSTRUCT32 hook32;
            hook32.vkCode      = hook->vkCode;
            hook32.scanCode    = hook->scanCode;
            hook32.flags       = hook->flags;
            hook32.time        = hook->time;
            hook32.dwExtraInfo = hook->dwExtraInfo;
            memcpy( lp32, &hook32, sizeof(hook32) );
            return sizeof(hook32);
        }

    case WH_JOURNALRECORD:
        {
            const EVENTMSG *event = lp;
            EVENTMSG32 event32;

            event32.message = event->message;
            event32.paramL = event->paramL;
            event32.paramH = event->paramH;
            event32.time = event->time;
            event32.hwnd = HandleToUlong( event->hwnd );
            memcpy( lp32, &event32, sizeof(event32) );
            return sizeof(event32);
        }
    }

    memmove( lp32, lp, size );
    return size;
}

static NTSTATUS WINAPI wow64_NtUserCallWindowsHook( void *arg, ULONG size )
{
    struct win_hook_params *params = arg;
    struct win_hook_params32 params32;
    UINT module_len, size32, offset;
    void *ret_ptr;
    LRESULT *result_ptr = arg;
    ULONG ret_len, ret_size = 0;
    NTSTATUS status;

    module_len = wcslen( params->module );
    size32 = FIELD_OFFSET( struct win_hook_params32, module[module_len + 1] );
    offset = FIELD_OFFSET( struct win_hook_params, module[module_len + 1] );

    params32.proc         = PtrToUlong( params->proc );
    params32.handle       = HandleToUlong( params->handle );
    params32.pid          = params->pid;
    params32.tid          = params->tid;
    params32.id           = params->id;
    params32.code         = params->code;
    params32.wparam       = params->wparam;
    params32.lparam       = params->lparam;
    params32.prev_unicode = params->prev_unicode;
    params32.next_unicode = params->next_unicode;
    memcpy( arg, &params32, FIELD_OFFSET( struct win_hook_params32, module ));
    memmove( ((struct win_hook_params32 *)arg)->module, params->module,
             (module_len + 1) * sizeof(WCHAR) );

    if (size > offset)
    {
        size32 = (size32 + 15) & ~15;
        offset = (offset + 15) & ~15;
        size32 += hook_lparam_64to32( params32.id, params32.code, (char *)params + offset,
                                      size - offset, (char *)arg + size32 );
    }

    status = Wow64KiUserCallbackDispatcher( NtUserCallWindowsHook, arg, size32, &ret_ptr, &ret_len );
    if (status || ret_len < sizeof(LONG)) return status;

    switch (params32.id)
    {
    case WH_SYSMSGFILTER:
    case WH_MSGFILTER:
    case WH_GETMESSAGE:
        if (ret_len == sizeof(MSG32) + sizeof(LONG))
        {
            msg_32to64( (MSG *)(result_ptr + 1), (MSG32 *)((LONG *)ret_ptr + 1) );
            ret_size = sizeof(MSG);
        }
        break;
    }
    *result_ptr = *(LONG *)ret_ptr;
    return NtCallbackReturn( result_ptr, sizeof(*result_ptr) + ret_size, status );
}

static NTSTATUS WINAPI wow64_NtUserCopyImage( void *arg, ULONG size )
{
    struct copy_image_params *params = arg;
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status;
    struct
    {
        ULONG hwnd;
        UINT type;
        INT dx;
        INT dy;
        UINT flags;
    } params32;

    params32.hwnd = HandleToUlong( params->hwnd );
    params32.type = params->type;
    params32.dx = params->dx;
    params32.dy = params->dy;
    params32.flags = params->flags;
    status = Wow64KiUserCallbackDispatcher( NtUserCopyImage, &params32, sizeof(params32),
                                            &ret_ptr, &ret_len );
    if (!status && ret_len == sizeof(ULONG))
    {
        HANDLE handle = ULongToHandle( *(ULONG *)ret_ptr );
        return NtCallbackReturn( &handle, sizeof(handle), status );
    }
    return status;
}

static NTSTATUS WINAPI wow64_NtUserDrawNonClientButton( void *arg, ULONG size )
{
    struct draw_non_client_button_params *params = arg;
    struct
    {
        ULONG hwnd;
        ULONG hdc;
        enum NONCLIENT_BUTTON_TYPE type;
        RECT rect;
        BOOL down;
        BOOL grayed;
    } params32;

    params32.hwnd = HandleToUlong( params->hwnd );
    params32.hdc = HandleToUlong( params->hdc );
    params32.type = params->type;
    params32.rect = params->rect;
    params32.down = params->down;
    params32.grayed = params->grayed;
    return dispatch_callback( NtUserDrawNonClientButton, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserDrawScrollBar( void *arg, ULONG size )
{
    struct draw_scroll_bar_params *params = arg;
    struct
    {
        ULONG hwnd;
        ULONG hdc;
        INT bar;
        UINT hit_test;
        struct
        {
            ULONG win;
            INT bar;
            INT thumb_pos;
            INT thumb_val;
            BOOL vertical;
            enum SCROLL_HITTEST hit_test;
        } tracking_info;
        BOOL arrows;
        BOOL interior;
        RECT rect;
        UINT enable_flags;
        INT arrow_size;
        INT thumb_pos;
        INT thumb_size;
        BOOL vertical;
    } params32;

    params32.hwnd = HandleToUlong( params->hwnd );
    params32.hdc = HandleToUlong( params->hdc );
    params32.bar = params->bar;
    params32.hit_test = params->hit_test;
    params32.tracking_info.win = HandleToUlong( params->tracking_info.win );
    params32.tracking_info.bar = params->tracking_info.bar;
    params32.tracking_info.thumb_pos = params->tracking_info.thumb_pos;
    params32.tracking_info.thumb_val = params->tracking_info.thumb_val;
    params32.tracking_info.vertical = params->tracking_info.vertical;
    params32.tracking_info.hit_test = params->tracking_info.hit_test;
    params32.arrows = params->arrows;
    params32.interior = params->interior;
    params32.rect = params->rect;
    params32.enable_flags = params->enable_flags;
    params32.arrow_size = params->arrow_size;
    params32.thumb_pos = params->thumb_pos;
    params32.thumb_size = params->thumb_size;
    params32.vertical = params->vertical;
    return dispatch_callback( NtUserDrawScrollBar, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserDrawText( void *arg, ULONG size )
{
    struct draw_text_params *params = arg;
    struct draw_text_params32 *params32;
    ULONG offset = offsetof( struct draw_text_params, str ) - offsetof( struct draw_text_params32, str );

    params32 = (struct draw_text_params32 *)((char *)params + offset);
    params32->flags = params->flags;
    params32->rect = params->rect;
    params32->count = params->count;
    params32->hdc = HandleToUlong( params->hdc );
    return dispatch_callback( NtUserDrawText, params32, size - offset );
}

static NTSTATUS WINAPI wow64_NtUserFreeCachedClipboardData( void *arg, ULONG size )
{
    struct free_cached_data_params *params = arg;
    struct
    {
        UINT format;
        ULONG handle;
    } params32;

    params32.format = params->format;
    params32.handle = HandleToUlong( params->handle );
    return dispatch_callback( NtUserFreeCachedClipboardData, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserImmProcessKey( void *arg, ULONG size )
{
    struct imm_process_key_params *params = arg;
    struct
    {
        ULONG hwnd;
        ULONG hkl;
        UINT  vkey;
        ULONG key_data;
    } params32;

    params32.hwnd = HandleToUlong( params->hwnd );
    params32.hkl = HandleToUlong( params->hkl );
    params32.vkey = params->vkey;
    params32.key_data = params->key_data;
    return dispatch_callback( NtUserImmProcessKey, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserImmTranslateMessage( void *arg, ULONG size )
{
    struct imm_translate_message_params *params = arg;
    struct
    {
        LONG hwnd;
        UINT msg;
        LONG wparam;
        LONG key_data;
    } params32;

    params32.hwnd = HandleToLong( params->hwnd );
    params32.msg = params->msg;
    params32.wparam = params->wparam;
    params32.key_data = params->key_data;
    return dispatch_callback( NtUserImmTranslateMessage, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserInitBuiltinClasses( void *arg, ULONG size )
{
    return dispatch_callback( NtUserInitBuiltinClasses, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserLoadDriver( void *arg, ULONG size )
{
    return dispatch_callback( NtUserLoadDriver, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserLoadImage( void *arg, ULONG size )
{
    struct load_image_params *params = arg;
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status;
    struct
    {
        ULONG hinst;
        ULONG name;
        UINT type;
        INT dx;
        INT dy;
        UINT flags;
    } params32;

    params32.hinst = PtrToUlong( params->hinst );
    params32.name = PtrToUlong( params->name );
    params32.type = params->type;
    params32.dx = params->dx;
    params32.dy = params->dy;
    params32.flags = params->flags;
    status = Wow64KiUserCallbackDispatcher( NtUserLoadImage, &params32, sizeof(params32),
                                            &ret_ptr, &ret_len );
    if (!status && ret_len == sizeof(ULONG))
    {
        HANDLE handle = ULongToHandle( *(ULONG *)ret_ptr );
        return NtCallbackReturn( &handle, sizeof(handle), status );
    }
    return status;
}

static NTSTATUS WINAPI wow64_NtUserLoadSysMenu( void *arg, ULONG size )
{
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status;

    status = Wow64KiUserCallbackDispatcher( NtUserLoadSysMenu, arg, size, &ret_ptr, &ret_len );
    if (!status && ret_len == sizeof(ULONG))
    {
        HMENU menu = ULongToHandle( *(ULONG *)ret_ptr );
        return NtCallbackReturn( &menu, sizeof(menu), status );
    }
    return status;
}

static NTSTATUS WINAPI wow64_NtUserPostDDEMessage( void *arg, ULONG size )
{
    struct post_dde_message_params *params = arg;
    struct
    {
        ULONG hwnd;
        UINT msg;
        LONG wparam;
        LONG lparam;
        DWORD dest_tid;
    } params32;

    params32.hwnd = HandleToUlong( params->hwnd );
    params32.msg = params->msg;
    params32.wparam = params->wparam;
    params32.lparam = params->lparam;
    params32.dest_tid = params->dest_tid;
    return dispatch_callback( NtUserPostDDEMessage, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserRenderSynthesizedFormat( void *arg, ULONG size )
{
    return dispatch_callback( NtUserRenderSynthesizedFormat, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserUnpackDDEMessage( void *arg, ULONG size )
{
    struct unpack_dde_message_params *params = arg;
    struct unpack_dde_message_params32 *params32;
    struct unpack_dde_message_result result;
    struct
    {
        LONG wparam;
        LONG lparam;
    } *result32;
    ULONG ret_len;
    NTSTATUS status;

    size -= FIELD_OFFSET( struct unpack_dde_message_params, data );
    if (!(params32 = Wow64AllocateTemp( FIELD_OFFSET( struct unpack_dde_message_params32, data[size] ))))
        return STATUS_NO_MEMORY;

    params32->hwnd = HandleToUlong( params->hwnd );
    params32->message = params->message;
    params32->wparam = params->wparam;
    params32->lparam = params->lparam;
    if (size) memcpy( params32->data, params->data, size );
    size = FIELD_OFFSET( struct unpack_dde_message_params32, data[size] );

    status = Wow64KiUserCallbackDispatcher( NtUserUnpackDDEMessage, params32, size, (void **)&result32, &ret_len );
    if (!status && ret_len == sizeof(*result32))
    {
        result.wparam = result32->wparam;
        result.lparam = result32->lparam;
        return NtCallbackReturn( &result, sizeof(result), status );
    }
    return status;
}

static NTSTATUS WINAPI wow64_NtUserCallDispatchCallback( void *arg, ULONG size )
{
    return dispatch_callback( NtUserCallDispatchCallback, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserDragDropEnter( void *arg, ULONG size )
{
    return dispatch_callback( NtUserDragDropEnter, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserDragDropLeave( void *arg, ULONG size )
{
    return dispatch_callback( NtUserDragDropLeave, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserDragDropDrag( void *arg, ULONG size )
{
    const struct drag_drop_drag_params *params = arg;
    struct
    {
        ULONG hwnd;
        POINT point;
        UINT effect;
    } params32;
    params32.hwnd = HandleToUlong( params->hwnd );
    params32.point = params->point;
    params32.effect = params->effect;
    return dispatch_callback( NtUserDragDropDrag, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserDragDropDrop( void *arg, ULONG size )
{
    const struct drag_drop_drop_params *params = arg;
    struct
    {
        ULONG hwnd;
    } params32;
    params32.hwnd = HandleToUlong( params->hwnd );
    return dispatch_callback( NtUserDragDropDrop, &params32, sizeof(params32) );
}

static NTSTATUS WINAPI wow64_NtUserDragDropPost( void *arg, ULONG size )
{
    struct drag_drop_post_params32
    {
        ULONG hwnd;
        UINT drop_size;
        struct drop_files drop;
        BYTE files[];
    };
    const struct drag_drop_post_params *params = arg;
    struct drag_drop_post_params32 *params32;

    size = offsetof(struct drag_drop_post_params32, drop) + params->drop_size;
    if (!(params32 = Wow64AllocateTemp( size ))) return STATUS_NO_MEMORY;
    params32->hwnd = HandleToUlong( params->hwnd );
    params32->drop_size = params->drop_size;
    memcpy( &params32->drop, &params->drop, params->drop_size );
    return dispatch_callback( NtUserDragDropPost, params32, size );
}

static NTSTATUS WINAPI wow64_NtUserLoadWallpaper( void *arg, ULONG size )
{
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status;

    status = Wow64KiUserCallbackDispatcher( NtUserLoadWallpaper, arg, size, &ret_ptr, &ret_len );
    if (!status && ret_len == sizeof(ULONG))
    {
        HANDLE handle = ULongToHandle( *(ULONG *)ret_ptr );
        return NtCallbackReturn( &handle, sizeof(handle), status );
    }
    return status;
}

static NTSTATUS WINAPI wow64_NtUserLoadCursorFile( void *arg, ULONG size )
{
    void *ret_ptr;
    ULONG ret_len;
    NTSTATUS status;

    status = Wow64KiUserCallbackDispatcher( NtUserLoadCursorFile, arg, size, &ret_ptr, &ret_len );
    if (!status && ret_len == sizeof(ULONG))
    {
        HANDLE handle = ULongToHandle( *(ULONG *)ret_ptr );
        return NtCallbackReturn( &handle, sizeof(handle), status );
    }
    return status;
}

static NTSTATUS WINAPI wow64_NtUserLoadApiHookModule( void *arg, ULONG size )
{
    return dispatch_callback( NtUserLoadApiHookModule, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserRimDeviceChange( void *arg, ULONG size )
{
    return dispatch_callback( NtUserRimDeviceChange, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserLanguageCodePage( void *arg, ULONG size )
{
    return dispatch_callback( NtUserLanguageCodePage, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserDelegateProc( void *arg, ULONG size )
{
    return dispatch_callback( NtUserDelegateProc, arg, size );
}

static NTSTATUS WINAPI wow64_NtUserClientThreadSetup( void *arg, ULONG size )
{
    return dispatch_callback( NtUserClientThreadSetup, arg, size );
}

ntuser_callback user_callbacks[NtUserCallCount] =
{
#define USER32_CALLBACK_ENTRY(name) wow64_NtUser##name,
    ALL_USER32_CALLBACKS
#undef USER32_CALLBACK_ENTRY
};

NTSTATUS WINAPI wow64_NtUserActivateKeyboardLayout( UINT *args )
{
    HKL layout = get_handle( &args );
    UINT flags = get_ulong( &args );

    return HandleToUlong( NtUserActivateKeyboardLayout( layout, flags ));
}

NTSTATUS WINAPI wow64_NtUserAddClipboardFormatListener( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserAddClipboardFormatListener( hwnd );
}

NTSTATUS WINAPI wow64_NtUserAlterWindowStyle( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT mask = get_ulong( &args );
    UINT style = get_ulong( &args );

    return NtUserAlterWindowStyle( hwnd, mask, style );
}

NTSTATUS WINAPI wow64_NtUserArrangeIconicWindows( UINT *args )
{
    HWND parent = get_handle( &args );

    return NtUserArrangeIconicWindows( parent );
}

NTSTATUS WINAPI wow64_NtUserAssociateInputContext( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HIMC ctx = get_handle( &args );
    ULONG flags = get_ulong( &args );

    return NtUserAssociateInputContext( hwnd, ctx, flags );
}

NTSTATUS WINAPI wow64_NtUserAttachThreadInput( UINT *args )
{
    DWORD from = get_ulong( &args );
    DWORD to = get_ulong( &args );
    BOOL attach = get_ulong( &args );

    return NtUserAttachThreadInput( from, to, attach );
}

NTSTATUS WINAPI wow64_NtUserBeginDeferWindowPos( UINT *args )
{
    INT count = get_ulong( &args );

    return HandleToUlong( NtUserBeginDeferWindowPos( count ));
}

NTSTATUS WINAPI wow64_NtUserBeginPaint( UINT *args )
{
    HWND hwnd = get_handle( &args );
    PAINTSTRUCT32 *ps32 = get_ptr( &args );

    PAINTSTRUCT ps;
    HDC ret;

    ret = NtUserBeginPaint( hwnd, ps32 ? & ps : NULL );
    if (ret && ps32)
    {
        ps32->hdc = HandleToUlong( ps.hdc );
        ps32->fErase  = ps.fErase;
        ps32->rcPaint = ps.rcPaint;
    }
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserBuildHimcList( UINT *args )
{
    ULONG thread_id = get_ulong( &args );
    ULONG count = get_ulong( &args );
    UINT32 *buffer32 = get_ptr( &args );
    UINT *size = get_ptr( &args );

    HIMC *buffer = NULL;
    ULONG i;
    NTSTATUS status;

    if (buffer32 && !(buffer = Wow64AllocateTemp( count * sizeof(*buffer) )))
        return STATUS_NO_MEMORY;

    if ((status = NtUserBuildHimcList( thread_id, count, buffer, size ))) return status;

    for (i = 0; i < *size; i++) buffer32[i] = HandleToUlong( buffer[i] );
    return status;
}

NTSTATUS WINAPI wow64_NtUserBuildHwndList( UINT *args )
{
    HDESK desktop = get_handle( &args );
    HWND hwnd = get_handle( &args );
    BOOL children = get_ulong( &args );
    BOOL non_immersive = get_ulong( &args );
    ULONG thread_id = get_ulong( &args );
    ULONG count = get_ulong( &args );
    UINT32 *buffer32 = get_ptr( &args );
    ULONG *size = get_ptr( &args );

    HWND *buffer;
    ULONG i;
    NTSTATUS status;

    if (!(buffer = Wow64AllocateTemp( count * sizeof(*buffer) ))) return STATUS_NO_MEMORY;

    if ((status = NtUserBuildHwndList( desktop, hwnd, children, non_immersive,
                                       thread_id, count, buffer, size )))
        return status;

    for (i = 0; i < *size; i++) buffer32[i] = HandleToUlong( buffer[i] );
    return status;
}

NTSTATUS WINAPI wow64_NtUserBuildNameList( UINT *args )
{
    HWINSTA handle = get_handle( &args );
    ULONG count = get_ulong( &args );
    struct ntuser_name_list *props = get_ptr( &args );
    ULONG *ret_count = get_ptr( &args );

    return NtUserBuildNameList( handle, count, props, ret_count );
}

NTSTATUS WINAPI wow64_NtUserBuildPropList( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ULONG count = get_ulong( &args );
    struct ntuser_property_list *props = get_ptr( &args );
    ULONG *ret_count = get_ptr( &args );

    return NtUserBuildPropList( hwnd, count, props, ret_count );
}

NTSTATUS WINAPI wow64_NtUserCallHwnd( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD code = get_ulong( &args );

    return NtUserCallHwnd( hwnd, code );
}

NTSTATUS WINAPI wow64_NtUserCallHwndParam( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD_PTR param = get_ulong( &args );
    DWORD code = get_ulong( &args );

    switch (code)
    {
    case NtUserCallHwndParam_GetScrollInfo:
        {
            struct
            {
                int bar;
                ULONG info;
            } *info32 = UlongToPtr( param );
            struct get_scroll_info_params info;

            info.bar = info32->bar;
            info.info = UlongToPtr( info32->info );
            return NtUserCallHwndParam( hwnd, (UINT_PTR)&info, code );
        }

    case NtUserCallHwndParam_GetWindowRect:
        {
            struct
            {
                ULONG rect;
                UINT dpi;
            } *params32 = UlongToPtr( param );
            struct get_window_rects_params params;

            params.rect = UlongToPtr( params32->rect );
            params.dpi = params32->dpi;
            return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, code );
        }

    case NtUserCallHwndParam_GetClientRect:
        {
            struct
            {
                ULONG rect;
                UINT dpi;
            } *params32 = UlongToPtr( param );
            struct get_window_rects_params params;

            params.rect = UlongToPtr( params32->rect );
            params.dpi = params32->dpi;
            return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, code );
        }

    case NtUserCallHwndParam_MapWindowPoints:
        {
            struct
            {
                ULONG hwnd_to;
                ULONG points;
                UINT count;
                UINT dpi;
            } *params32 = UlongToPtr( param );
            struct map_window_points_params params;

            params.hwnd_to = LongToHandle( params32->hwnd_to );
            params.points = UlongToPtr( params32->points );
            params.count = params32->count;
            params.dpi = params32->dpi;
            return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, code );
        }

    case NtUserCallHwndParam_SendHardwareInput:
        {
            struct
            {
                UINT flags;
                ULONG input;
                ULONG lparam;
            } *params32 = UlongToPtr( param );
            struct send_hardware_input_params params;

            params.flags = params32->flags;
            params.input = UlongToPtr( params32->input );
            params.lparam = params32->lparam;
            return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, code );
        }

    default:
        return NtUserCallHwndParam( hwnd, param, code );
    }
}

NTSTATUS WINAPI wow64_NtUserCallMsgFilter( UINT *args )
{
    MSG32 *msg32 = get_ptr( &args );
    INT code = get_ulong( &args );
    MSG msg;
    BOOL ret;

    ret = NtUserCallMsgFilter( msg_32to64( &msg, msg32 ), code );
    msg_64to32( &msg, msg32 );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserCallNextHookEx( UINT *args )
{
    HHOOK hhook = get_handle( &args );
    INT code = get_ulong( &args );
    WPARAM wparam = get_ulong( &args );
    LPARAM lparam = get_ulong( &args );

    return NtUserCallNextHookEx( hhook, code, wparam, lparam );
}

NTSTATUS WINAPI wow64_NtUserCallNoParam( UINT *args )
{
    ULONG code = get_ulong( &args );

    return NtUserCallNoParam( code );
}

NTSTATUS WINAPI wow64_NtUserCallOneParam( UINT *args )
{
    ULONG_PTR arg = get_ulong( &args );
    ULONG code = get_ulong( &args );

    return NtUserCallOneParam( arg, code );
}

NTSTATUS WINAPI wow64_NtUserCallTwoParam( UINT *args )
{
    ULONG_PTR arg1 = get_ulong( &args );
    ULONG_PTR arg2 = get_ulong( &args );
    ULONG code = get_ulong( &args );

    switch (code)
    {
    case NtUserCallTwoParam_GetMenuInfo:
        {
            MENUINFO32 *info32 = UlongToPtr( arg2 );
            MENUINFO info;

            if (!info32 || info32->cbSize != sizeof(*info32))
            {
                set_last_error32( ERROR_INVALID_PARAMETER );
                return FALSE;
            }

            info.cbSize = sizeof(info);
            info.fMask = info32->fMask;
            if (!NtUserCallTwoParam( arg1, (UINT_PTR)&info, code )) return FALSE;
            if (info.fMask & MIM_BACKGROUND) info32->hbrBack = HandleToUlong( info.hbrBack );
            if (info.fMask & MIM_HELPID)     info32->dwContextHelpID = info.dwContextHelpID;
            if (info.fMask & MIM_MAXHEIGHT)  info32->cyMax = info.cyMax;
            if (info.fMask & MIM_MENUDATA)   info32->dwMenuData = info.dwMenuData;
            if (info.fMask & MIM_STYLE)      info32->dwStyle = info.dwStyle;
            return TRUE;
        }

    default:
        return NtUserCallTwoParam( arg1, arg2, code );
    }
}

NTSTATUS WINAPI wow64_NtUserChangeClipboardChain( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HWND next = get_handle( &args );

    return NtUserChangeClipboardChain( hwnd, next );
}

NTSTATUS WINAPI wow64_NtUserChangeDisplaySettings( UINT *args )
{
    UNICODE_STRING32 *devname32 = get_ptr( &args );
    DEVMODEW *devmode = get_ptr( &args );
    DWORD flags = get_ulong( &args );
    void *lparam = get_ptr( &args );

    UNICODE_STRING devname;

    return (NtUserChangeDisplaySettings)( unicode_str_32to64( &devname, devname32 ),
                                          devmode, flags, lparam );
}

NTSTATUS WINAPI wow64_NtUserCheckMenuItem( UINT *args )
{
    HMENU handle = get_handle( &args );
    UINT id = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return NtUserCheckMenuItem( handle, id, flags );
}

NTSTATUS WINAPI wow64_NtUserChildWindowFromPointEx( UINT *args )
{
    HWND parent = get_handle( &args );
    LONG x = get_ulong( &args );
    LONG y = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return HandleToUlong( NtUserChildWindowFromPointEx( parent, x, y, flags ));
}

NTSTATUS WINAPI wow64_NtUserClipCursor( UINT *args )
{
    const RECT *rect = get_ptr( &args );

    return NtUserClipCursor( rect );
}

NTSTATUS WINAPI wow64_NtUserCloseClipboard( UINT *args )
{
    return NtUserCloseClipboard();
}

NTSTATUS WINAPI wow64_NtUserCloseDesktop( UINT *args )
{
    HDESK handle = get_handle( &args );

    return NtUserCloseDesktop( handle );
}

NTSTATUS WINAPI wow64_NtUserCloseWindowStation( UINT *args )
{
    HWINSTA handle = get_handle( &args );

    return NtUserCloseWindowStation( handle );
}

NTSTATUS WINAPI wow64_NtUserCopyAcceleratorTable( UINT *args )
{
    HACCEL src = get_handle( &args );
    ACCEL *dst = get_ptr( &args );
    INT count = get_ulong( &args );

    return NtUserCopyAcceleratorTable( src, dst, count );
}

NTSTATUS WINAPI wow64_NtUserCountClipboardFormats( UINT *args )
{
    return NtUserCountClipboardFormats();
}

NTSTATUS WINAPI wow64_NtUserCreateAcceleratorTable( UINT *args )
{
    ACCEL *table = get_ptr( &args );
    INT count = get_ulong( &args );

    return HandleToUlong( NtUserCreateAcceleratorTable( table, count ));
}

NTSTATUS WINAPI wow64_NtUserCreateCaret( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HBITMAP bitmap = get_handle( &args );
    int width = get_ulong( &args );
    int height = get_ulong( &args );

    return NtUserCreateCaret( hwnd, bitmap, width, height );
}

NTSTATUS WINAPI wow64_NtUserCreateDesktopEx( UINT *args )
{
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    UNICODE_STRING32 *device32 = get_ptr( &args );
    DEVMODEW *devmode = get_ptr( &args );
    DWORD flags = get_ulong( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG heap_size = get_ulong( &args );

    struct object_attr64 attr;
    UNICODE_STRING device;
    HANDLE ret;

    ret = NtUserCreateDesktopEx( objattr_32to64( &attr, attr32 ),
                                 unicode_str_32to64( &device, device32 ),
                                 devmode, flags, access, heap_size );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserCreateInputContext( UINT *args )
{
    UINT_PTR client_ptr = get_ulong( &args );

    return HandleToUlong( NtUserCreateInputContext( client_ptr ));
}

NTSTATUS WINAPI wow64_NtUserCreateMenu( UINT *args )
{
    return HandleToUlong( NtUserCreateMenu() );
}

NTSTATUS WINAPI wow64_NtUserCreatePopupMenu( UINT *args )
{
    return HandleToUlong( NtUserCreatePopupMenu() );
}

NTSTATUS WINAPI wow64_NtUserCreateWindowEx( UINT *args )
{
    DWORD ex_style = get_ulong( &args );
    UNICODE_STRING32 *class_name32 = get_ptr( &args );
    UNICODE_STRING32 *version32 = get_ptr( &args );
    UNICODE_STRING32 *window_name32 = get_ptr( &args );
    DWORD style = get_ulong( &args );
    int x = get_ulong( &args );
    int y = get_ulong( &args );
    int width = get_ulong( &args );
    int height = get_ulong( &args );
    HWND parent = get_handle( &args );
    HMENU menu = get_handle( &args );
    HINSTANCE instance = get_ptr( &args );
    void *params = get_ptr( &args );
    DWORD flags = get_ulong( &args );
    HINSTANCE client_instance = get_ptr( &args );
    const WCHAR *class = get_ptr( &args );
    BOOL ansi = get_ulong( &args );

    UNICODE_STRING class_name, version, window_name;
    HWND ret;

    ret = NtUserCreateWindowEx( ex_style,
                                unicode_str_32to64( &class_name, class_name32),
                                unicode_str_32to64( &version, version32 ),
                                unicode_str_32to64( &window_name, window_name32 ),
                                style, x, y, width, height, parent, menu,
                                instance, params, flags, client_instance, class, ansi );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserCreateWindowStation( UINT *args )
{
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );
    ULONG arg4 = get_ulong( &args );
    ULONG arg5 = get_ulong( &args );
    ULONG arg6 = get_ulong( &args );
    ULONG arg7 = get_ulong( &args );
    ULONG arg8 = get_ulong( &args );

    struct object_attr64 attr;

    return HandleToUlong( (NtUserCreateWindowStation)( objattr_32to64( &attr, attr32 ), access,
                                                       arg3, arg4, arg5, arg6, arg7, arg8 ));
}

NTSTATUS WINAPI wow64_NtUserDeferWindowPosAndBand( UINT *args )
{
    HDWP hdwp = get_handle( &args );
    HWND hwnd = get_handle( &args );
    HWND after = get_handle( &args );
    INT x = get_ulong( &args );
    INT y = get_ulong( &args );
    INT cx = get_ulong( &args );
    INT cy = get_ulong( &args );
    UINT flags = get_ulong( &args );
    UINT unk1 = get_ulong( &args );
    UINT unk2 = get_ulong( &args );

    HDWP ret = NtUserDeferWindowPosAndBand( hdwp, hwnd, after, x, y, cx, cy, flags, unk1, unk2 );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserDeleteMenu( UINT *args )
{
    HMENU menu = get_handle( &args );
    UINT id = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return NtUserDeleteMenu( menu, id, flags );
}

NTSTATUS WINAPI wow64_NtUserDestroyAcceleratorTable( UINT *args )
{
    HACCEL handle = get_handle( &args );

    return NtUserDestroyAcceleratorTable( handle );
}

NTSTATUS WINAPI wow64_NtUserDestroyCaret( UINT *args )
{
    return NtUserDestroyCaret();
}

NTSTATUS WINAPI wow64_NtUserDestroyCursor( UINT *args )
{
    HCURSOR cursor = get_handle( &args );
    ULONG arg = get_ulong( &args );

    return NtUserDestroyCursor( cursor, arg );
}

NTSTATUS WINAPI wow64_NtUserDestroyInputContext( UINT *args )
{
    HIMC handle = get_handle( &args );

    return NtUserDestroyInputContext( handle );
}

NTSTATUS WINAPI wow64_NtUserDestroyMenu( UINT *args )
{
    HMENU handle = get_handle( &args );

    return NtUserDestroyMenu( handle );
}

NTSTATUS WINAPI wow64_NtUserDestroyWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserDestroyWindow( hwnd );
}

NTSTATUS WINAPI wow64_NtUserDisableThreadIme( UINT *args )
{
    DWORD thread_id = get_ulong( &args );

    return NtUserDisableThreadIme( thread_id );
}

NTSTATUS WINAPI wow64_NtUserDispatchMessage( UINT *args )
{
    const MSG32 *msg32 = get_ptr( &args );
    MSG msg;

    return NtUserDispatchMessage( msg_32to64( &msg, msg32 ));
}

NTSTATUS WINAPI wow64_NtUserDragDetect( UINT *args )
{
    HWND hwnd = get_handle( &args );
    int x = get_ulong( &args );
    int y = get_ulong( &args );

    return NtUserDragDetect( hwnd, x, y );
}

NTSTATUS WINAPI wow64_NtUserDragObject( UINT *args )
{
    HWND parent = get_handle( &args );
    HWND hwnd = get_handle( &args );
    UINT fmt = get_ulong( &args );
    ULONG_PTR data = get_ulong( &args );
    HCURSOR hcursor = get_handle( &args );

    return NtUserDragObject( parent, hwnd, fmt, data, hcursor );
}

NTSTATUS WINAPI wow64_NtUserDrawCaptionTemp( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    const RECT *rect = get_ptr( &args );
    HFONT font = get_handle( &args );
    HICON icon = get_handle( &args );
    const WCHAR *str = get_ptr( &args );
    UINT flags = get_ulong( &args );

    return NtUserDrawCaptionTemp( hwnd, hdc, rect, font, icon, str, flags );
}

NTSTATUS WINAPI wow64_NtUserDrawIconEx( UINT *args )
{
    HDC hdc = get_handle( &args );
    int x0 = get_ulong( &args );
    int y0 = get_ulong( &args );
    HICON icon = get_handle( &args );
    int width = get_ulong( &args );
    int height = get_ulong( &args );
    UINT istep = get_ulong( &args );
    HBRUSH hbr = get_handle( &args );
    UINT flags = get_ulong( &args );
    ULONG arg10 = get_ulong( &args );
    ULONG arg11 = get_ulong( &args );

    return (NtUserDrawIconEx)( hdc, x0, y0, icon, width, height, istep, hbr, flags, arg10, arg11 );
}

NTSTATUS WINAPI wow64_NtUserDrawMenuBar( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserDrawMenuBar( hwnd );
}

NTSTATUS WINAPI wow64_NtUserDrawMenuBarTemp( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    RECT *rect = get_ptr( &args );
    HMENU handle = get_handle( &args );
    HFONT font = get_handle( &args );

    return NtUserDrawMenuBarTemp( hwnd, hdc, rect, handle, font );
}

NTSTATUS WINAPI wow64_NtUserEmptyClipboard( UINT *args )
{
    return NtUserEmptyClipboard();
}

NTSTATUS WINAPI wow64_NtUserEnableMenuItem( UINT *args )
{
    HMENU handle = get_handle( &args );
    UINT id = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return NtUserEnableMenuItem( handle, id, flags );
}

NTSTATUS WINAPI wow64_NtUserEnableMouseInPointer( UINT *args )
{
    UINT enable = get_ulong( &args );

    return NtUserEnableMouseInPointer( enable );
}

NTSTATUS WINAPI wow64_NtUserEnableMouseInPointerForThread( UINT *args )
{
    return NtUserEnableMouseInPointerForThread();
}

NTSTATUS WINAPI wow64_NtUserEnableScrollBar( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT bar = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return NtUserEnableScrollBar( hwnd, bar, flags );
}

NTSTATUS WINAPI wow64_NtUserEnableWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableWindow( hwnd, enable );
}

NTSTATUS WINAPI wow64_NtUserEndDeferWindowPosEx( UINT *args )
{
    HDWP hdwp = get_handle( &args );
    BOOL async = get_ulong( &args );

    return NtUserEndDeferWindowPosEx( hdwp, async );
}

NTSTATUS WINAPI wow64_NtUserEndMenu( UINT *args )
{
    return NtUserEndMenu();
}

NTSTATUS WINAPI wow64_NtUserEndPaint( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const PAINTSTRUCT32 *ps32 = get_ptr( &args );
    PAINTSTRUCT ps;

    return NtUserEndPaint( hwnd, paintstruct_32to64( &ps, ps32 ));
}

NTSTATUS WINAPI wow64_NtUserEnumClipboardFormats( UINT *args )
{
    UINT format = get_ulong( &args );

    return NtUserEnumClipboardFormats( format );
}

NTSTATUS WINAPI wow64_NtUserEnumDisplayDevices( UINT *args )
{
    UNICODE_STRING32 *device32 = get_ptr( &args );
    DWORD index = get_ulong( &args );
    DISPLAY_DEVICEW *info = get_ptr( &args );
    DWORD flags = get_ulong( &args );

    UNICODE_STRING device;

    return NtUserEnumDisplayDevices( unicode_str_32to64( &device, device32 ), index, info, flags );
}

NTSTATUS WINAPI wow64_NtUserEnumDisplayMonitors( UINT *args )
{
    HDC hdc = get_handle( &args );
    RECT *rect = get_ptr( &args );
    MONITORENUMPROC proc = get_ptr( &args );
    LPARAM lp = get_ulong( &args );

    return NtUserEnumDisplayMonitors( hdc, rect, proc, lp );
}

NTSTATUS WINAPI wow64_NtUserEnumDisplaySettings( UINT *args )
{
    UNICODE_STRING32 *device32 = get_ptr( &args );
    DWORD mode = get_ulong( &args );
    DEVMODEW *dev_mode = get_ptr( &args );
    DWORD flags = get_ulong( &args );

    UNICODE_STRING device;

    return NtUserEnumDisplaySettings( unicode_str_32to64( &device, device32 ),
                                      mode, dev_mode, flags );
}

NTSTATUS WINAPI wow64_NtUserExcludeUpdateRgn( UINT *args )
{
    HDC hdc = get_handle( &args );
    HWND hwnd = get_handle( &args );

    return NtUserExcludeUpdateRgn( hdc, hwnd );
}

NTSTATUS WINAPI wow64_NtUserFindExistingCursorIcon( UINT *args )
{
    UNICODE_STRING32 *module32 = get_ptr( &args );
    UNICODE_STRING32 *res_name32 = get_ptr( &args );
    void *desc = get_ptr( &args );

    UNICODE_STRING module;
    UNICODE_STRING res_name;
    HICON ret;

    ret = NtUserFindExistingCursorIcon( unicode_str_32to64( &module, module32 ),
                                        unicode_str_32to64( &res_name, res_name32 ), desc );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserFindWindowEx( UINT *args )
{
    HWND parent = get_handle( &args );
    HWND child = get_handle( &args );
    UNICODE_STRING32 *class32 = get_ptr( &args );
    UNICODE_STRING32 *title32 = get_ptr( &args );
    ULONG unk = get_ulong( &args );

    UNICODE_STRING class, title;
    HWND ret;

    ret = NtUserFindWindowEx( parent, child, unicode_str_32to64( &class, class32 ),
                              unicode_str_32to64( &title, title32 ), unk );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserFlashWindowEx( UINT *args )
{
    struct
    {
        UINT cbSize;
        ULONG hwnd;
        DWORD dwFlags;
        UINT uCount;
        DWORD dwTimeout;
    } *info32 = get_ptr( &args );

    FLASHWINFO info;

    if (!info32)
    {
        set_last_error32( ERROR_NOACCESS );
        return FALSE;
    }

    if (info32->cbSize != sizeof(*info32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    info.cbSize = sizeof(info);
    info.hwnd = LongToHandle( info32->hwnd );
    info.dwFlags = info32->dwFlags;
    info.uCount = info32->uCount;
    info.dwTimeout = info32->dwTimeout;
    return NtUserFlashWindowEx( &info );
}

NTSTATUS WINAPI wow64_NtUserGetAncestor( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT type = get_ulong( &args );

    return HandleToUlong( NtUserGetAncestor( hwnd, type ));
}

NTSTATUS WINAPI wow64_NtUserGetAsyncKeyState( UINT *args )
{
    INT key = get_ulong( &args );

    return NtUserGetAsyncKeyState( key );
}

NTSTATUS WINAPI wow64_NtUserGetAtomName( UINT *args )
{
    ATOM atom = get_ulong( &args );
    UNICODE_STRING32 *str32 = get_ptr( &args );

    UNICODE_STRING str;

    return NtUserGetAtomName( atom, unicode_str_32to64( &str, str32 ));
}

NTSTATUS WINAPI wow64_NtUserGetCaretBlinkTime( UINT *args )
{
    return NtUserGetCaretBlinkTime();
}

NTSTATUS WINAPI wow64_NtUserGetCaretPos( UINT *args )
{
    POINT *pt = get_ptr( &args );

    return NtUserGetCaretPos( pt );
}

NTSTATUS WINAPI wow64_NtUserGetClassInfoEx( UINT *args )
{
    HINSTANCE instance = get_ptr( &args );
    UNICODE_STRING32 *name32 = get_ptr( &args );
    WNDCLASSEXW32 *wc32 = get_ptr( &args );
    struct client_menu_name32 *client_name32 = get_ptr( &args );
    BOOL ansi = get_ulong( &args );

    struct client_menu_name client_name;
    UNICODE_STRING name;
    WNDCLASSEXW wc;
    ATOM ret;

    wc.cbSize = sizeof(wc);
    if (!(ret = NtUserGetClassInfoEx( instance, unicode_str_32to64( &name, name32 ), &wc,
                                      &client_name, ansi )))
        return 0;

    wc32->style = wc.style;
    wc32->lpfnWndProc = PtrToUlong( wc.lpfnWndProc );
    wc32->cbClsExtra = wc.cbClsExtra;
    wc32->cbWndExtra = wc.cbWndExtra;
    wc32->hInstance = PtrToUlong( wc.hInstance );
    wc32->hIcon = HandleToUlong( wc.hIcon );
    wc32->hCursor = HandleToUlong( wc.hCursor );
    wc32->hbrBackground = HandleToUlong( wc.hbrBackground );
    wc32->lpszMenuName = PtrToUlong( wc.lpszMenuName );
    wc32->lpszClassName = PtrToUlong( wc.lpszClassName );
    wc32->hIconSm = HandleToUlong( wc.hIconSm );
    client_menu_name_64to32( &client_name, client_name32 );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserGetClassName( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL real = get_ulong( &args );
    UNICODE_STRING32 *str32 = get_ptr( &args );

    UNICODE_STRING str;

    return NtUserGetClassName( hwnd, real, unicode_str_32to64( &str, str32 ));
}

NTSTATUS WINAPI wow64_NtUserGetClipCursor( UINT *args )
{
    RECT *rect = get_ptr( &args );

    return NtUserGetClipCursor( rect );
}

NTSTATUS WINAPI wow64_NtUserGetClipboardData( UINT *args )
{
    UINT format = get_ulong( &args );
    struct
    {
        UINT32 data;
        UINT32 size;
        UINT32 data_size;
        UINT   seqno;
        BOOL   data_only;
    } *params32 = get_ptr( &args );

    struct get_clipboard_params params;
    HANDLE ret;

    params.data = UlongToPtr( params32->data );
    params.size = params32->size;
    params.data_size = params32->data_size;
    params.data_only = params32->data_only;

    ret = NtUserGetClipboardData( format, &params );

    params32->size      = params.size;
    params32->data_size = params.data_size;
    params32->seqno     = params.seqno;
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserGetClipboardFormatName( UINT *args )
{
    UINT format = get_ulong( &args );
    WCHAR *buffer = get_ptr( &args );
    INT maxlen = get_ulong( &args );

    return NtUserGetClipboardFormatName( format, buffer, maxlen );
}

NTSTATUS WINAPI wow64_NtUserGetClipboardOwner( UINT *args )
{
    return HandleToUlong( NtUserGetClipboardOwner() );
}

NTSTATUS WINAPI wow64_NtUserGetClipboardSequenceNumber( UINT *args )
{
    return NtUserGetClipboardSequenceNumber();
}

NTSTATUS WINAPI wow64_NtUserGetClipboardViewer( UINT *args )
{
    return HandleToUlong( NtUserGetClipboardViewer() );
}

NTSTATUS WINAPI wow64_NtUserGetCurrentInputMessageSource( UINT *args )
{
    INPUT_MESSAGE_SOURCE *source = get_ptr( &args );

    return NtUserGetCurrentInputMessageSource( source );
}

NTSTATUS WINAPI wow64_NtUserGetCursor( UINT *args )
{
    return HandleToUlong( NtUserGetCursor() );
}

NTSTATUS WINAPI wow64_NtUserGetCursorFrameInfo( UINT *args )
{
    HCURSOR cursor = get_ptr( &args );
    DWORD istep = get_ulong( &args );
    DWORD *rate_jiffies = get_ptr( &args );
    DWORD *num_steps = get_ptr( &args );

    return HandleToUlong( NtUserGetCursorFrameInfo( cursor, istep, rate_jiffies, num_steps ));
}

NTSTATUS WINAPI wow64_NtUserGetCursorInfo( UINT *args )
{
    struct
    {
        DWORD cbSize;
        DWORD flags;
        ULONG hCursor;
        POINT ptScreenPos;
    } *info32 = get_ptr( &args );
    CURSORINFO info;

    if (!info32) return FALSE;
    info.cbSize = sizeof(info);
    if (!NtUserGetCursorInfo( &info )) return FALSE;
    info32->flags = info.flags;
    info32->hCursor = HandleToUlong( info.hCursor );
    info32->ptScreenPos = info.ptScreenPos;
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetCursorPos( UINT *args )
{
    POINT *pt = get_ptr( &args );
    DWORD mode = get_ulong( &args );

    return (NtUserGetCursorPos)( pt, mode );
}

NTSTATUS WINAPI wow64_NtUserGetDC( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserGetDC( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserGetDCEx( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN clip_rgn = get_handle( &args );
    DWORD flags = get_ulong( &args );

    return HandleToUlong( NtUserGetDCEx( hwnd, clip_rgn, flags ));
}

NTSTATUS WINAPI wow64_NtUserGetDisplayConfigBufferSizes( UINT *args )
{
    UINT32 flags = get_ulong( &args );
    UINT32 *num_path_info = get_ptr( &args );
    UINT32 *num_mode_info = get_ptr( &args );

    return NtUserGetDisplayConfigBufferSizes( flags, num_path_info, num_mode_info );
}

NTSTATUS WINAPI wow64_NtUserGetDoubleClickTime( UINT *args )
{
    return NtUserGetDoubleClickTime();
}

NTSTATUS WINAPI wow64_NtUserGetDpiForMonitor( UINT *args )
{
    HMONITOR monitor = get_handle( &args );
    UINT type = get_ulong( &args );
    UINT *x = get_ptr( &args );
    UINT *y = get_ptr( &args );

    return NtUserGetDpiForMonitor( monitor, type, x, y );
}

NTSTATUS WINAPI wow64_NtUserGetForegroundWindow( UINT *args )
{
    return HandleToUlong( NtUserGetForegroundWindow() );
}

NTSTATUS WINAPI wow64_NtUserGetGUIThreadInfo( UINT *args )
{
    DWORD id = get_ulong( &args );
    struct
    {
        DWORD  cbSize;
        DWORD  flags;
        ULONG  hwndActive;
        ULONG  hwndFocus;
        ULONG  hwndCapture;
        ULONG  hwndMenuOwner;
        ULONG  hwndMoveSize;
        ULONG  hwndCaret;
        RECT   rcCaret;
    } *info32 = get_ptr( &args );
    GUITHREADINFO info;

    if (info32->cbSize != sizeof(*info32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    info.cbSize = sizeof(info);
    if (!NtUserGetGUIThreadInfo( id, &info )) return FALSE;
    info32->flags         = info.flags;
    info32->hwndActive    = HandleToUlong( info.hwndActive );
    info32->hwndFocus     = HandleToUlong( info.hwndFocus );
    info32->hwndCapture   = HandleToUlong( info.hwndCapture );
    info32->hwndMenuOwner = HandleToUlong( info.hwndMenuOwner );
    info32->hwndMoveSize  = HandleToUlong( info.hwndMoveSize );
    info32->hwndCaret     = HandleToUlong( info.hwndCaret );
    info32->rcCaret       = info.rcCaret;
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetIconInfo( UINT *args )
{
    HICON icon = get_handle( &args );
    struct
    {
	BOOL   fIcon;
	DWORD  xHotspot;
	DWORD  yHotspot;
	UINT32 hbmMask;
	UINT32 hbmColor;
    } *info32 = get_ptr( &args );
    UNICODE_STRING32 *module32 = get_ptr( &args );
    UNICODE_STRING32 *res_name32 = get_ptr( &args );
    DWORD *bpp = get_ptr( &args );
    LONG unk = get_ulong( &args );

    ICONINFO info;
    UNICODE_STRING module, res_name;

    if (!NtUserGetIconInfo( icon, &info, unicode_str_32to64( &module, module32 ),
                            unicode_str_32to64( &res_name, res_name32 ), bpp, unk ))
        return FALSE;

    info32->fIcon    = info.fIcon;
    info32->xHotspot = info.xHotspot;
    info32->yHotspot = info.yHotspot;
    info32->hbmMask  = HandleToUlong( info.hbmMask );
    info32->hbmColor = HandleToUlong( info.hbmColor );
    if (module32)
    {
        module32->Buffer = PtrToUlong( module.Buffer );
        module32->Length = module.Length;
    }
    if (res_name32)
    {
        res_name32->Buffer = PtrToUlong( res_name.Buffer );
        res_name32->Length = res_name.Length;
    }
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetIconSize( UINT *args )
{
    HICON handle = get_handle( &args );
    UINT step = get_ulong( &args );
    LONG *width = get_ptr( &args );
    LONG *height = get_ptr( &args );

    return NtUserGetIconSize( handle, step, width, height );
}

NTSTATUS WINAPI wow64_NtUserGetInternalWindowPos( UINT *args )
{
    HWND hwnd = get_handle( &args );
    RECT *rect = get_ptr( &args );
    POINT *pt = get_ptr( &args );

    return NtUserGetInternalWindowPos( hwnd, rect, pt );
}

NTSTATUS WINAPI wow64_NtUserGetKeyNameText( UINT *args )
{
    LONG lparam = get_ulong( &args );
    WCHAR *buffer = get_ptr( &args );
    INT size = get_ulong( &args );

    return NtUserGetKeyNameText( lparam, buffer, size );
}

NTSTATUS WINAPI wow64_NtUserGetKeyState( UINT *args )
{
    INT vkey = get_ulong( &args );

    return NtUserGetKeyState( vkey );
}

NTSTATUS WINAPI wow64_NtUserGetKeyboardLayout( UINT *args )
{
    DWORD tid = get_ulong( &args );

    return HandleToUlong( NtUserGetKeyboardLayout( tid ));
}

NTSTATUS WINAPI wow64_NtUserGetKeyboardLayoutList( UINT *args )
{
    INT size = get_ulong( &args );
    UINT32 *layouts32 = get_ptr( &args );
    HKL *layouts = NULL;
    UINT ret, i;

    if (layouts32 && size && !(layouts = Wow64AllocateTemp( size * sizeof(*layouts) )))
        return 0;

    ret = NtUserGetKeyboardLayoutList( size, layouts );
    if (layouts)
        for (i = 0; i < ret; i++) layouts32[i] = HandleToUlong( layouts[i] );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserSetDialogPointer( UINT *args )
{
    HWND hwnd = get_handle( &args );
    void *info = get_ptr( &args );

    return NtUserSetDialogPointer( hwnd, info );
}

NTSTATUS WINAPI wow64_NtUserLoadKeyboardLayoutEx( UINT *args )
{
    HANDLE file = get_handle( &args );
    DWORD offset = get_ulong( &args );
    DWORD nls_offset = get_ulong( &args );
    void *tables = get_ptr( &args );
    HKL unload = get_handle( &args );
    UNICODE_STRING32 *klid32 = get_ptr( &args );
    DWORD layout = get_ulong( &args );
    UINT flags = get_ulong( &args );
    UNICODE_STRING klid;

    return HandleToUlong( (NtUserLoadKeyboardLayoutEx)( file, offset, nls_offset, tables, unload,
                                                        unicode_str_32to64( &klid, klid32 ), layout, flags ));
}

NTSTATUS WINAPI wow64_NtUserUnloadKeyboardLayout( UINT *args )
{
    HKL layout = get_handle( &args );

    return NtUserUnloadKeyboardLayout( layout );
}

NTSTATUS WINAPI wow64_NtUserGetKeyboardLayoutName( UINT *args )
{
    UNICODE_STRING32 *name32 = get_ptr( &args );

    UNICODE_STRING name;

    return NtUserGetKeyboardLayoutName( unicode_str_32to64( &name, name32 ));
}

NTSTATUS WINAPI wow64_NtUserGetKeyboardState( UINT *args )
{
    BYTE *state = get_ptr( &args );

    return NtUserGetKeyboardState( state );
}

NTSTATUS WINAPI wow64_NtUserGetLayeredWindowAttributes( UINT *args )
{
    HWND hwnd = get_handle( &args );
    COLORREF *key = get_ptr( &args );
    BYTE *alpha = get_ptr( &args );
    DWORD *flags = get_ptr( &args );

    return NtUserGetLayeredWindowAttributes( hwnd, key, alpha, flags );
}

NTSTATUS WINAPI wow64_NtUserGetMenuBarInfo( UINT *args )
{
    HWND hwnd = get_handle( &args );
    LONG id = get_ulong( &args );
    LONG item = get_ulong( &args );
    struct
    {
        DWORD cbSize;
        RECT  rcBar;
        ULONG hMenu;
        ULONG hwndMenu;
        BOOL  fBarFocused:1;
        BOOL  fFocused:1;
    } *info32 = get_ptr( &args );

    MENUBARINFO info;

    if (info32->cbSize != sizeof(*info32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    info.cbSize = sizeof(info);
    if (!NtUserGetMenuBarInfo( hwnd, id, item, &info )) return FALSE;
    info32->rcBar       = info.rcBar;
    info32->hMenu       = HandleToUlong( info.hMenu );
    info32->hwndMenu    = HandleToUlong( info.hwndMenu );
    info32->fBarFocused = info.fBarFocused;
    info32->fFocused    = info.fFocused;
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetMenuItemRect( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HMENU handle = get_handle( &args );
    UINT item = get_ulong( &args );
    RECT *rect = get_ptr( &args );

    return NtUserGetMenuItemRect( hwnd, handle, item, rect );
}

NTSTATUS WINAPI wow64_NtUserGetMessage( UINT *args )
{
    MSG32 *msg32 = get_ptr( &args );
    HWND hwnd = get_handle( &args );
    UINT first = get_ulong( &args );
    UINT last = get_ulong( &args );
    MSG msg;
    int ret;

    ret = NtUserGetMessage( &msg, hwnd, first, last );
    if (ret != -1) msg_64to32( &msg, msg32 );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserGetMouseMovePointsEx( UINT *args )
{
    UINT size = get_ulong( &args );
    MOUSEMOVEPOINT32 *ptin32 = get_ptr( &args );
    MOUSEMOVEPOINT32 *ptout32 = get_ptr( &args );
    int count = get_ulong( &args );
    DWORD resolution = get_ulong( &args );

    MOUSEMOVEPOINT ptin[64], ptout[64];
    int ret, i;

    if (size != sizeof(MOUSEMOVEPOINT32) || count < 0 || count > ARRAYSIZE( ptin ))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return -1;
    }

    if (!ptin32 || (!ptout32 && count))
    {
        set_last_error32( ERROR_NOACCESS );
        return -1;
    }

    for (i = 0; i < count; i++)
    {
        ptin[i].x = ptin32[i].x;
        ptin[i].y = ptin32[i].y;
        ptin[i].time = ptin32[i].time;
        ptin[i].dwExtraInfo = ptin32[i].dwExtraInfo;
    }

    ret = NtUserGetMouseMovePointsEx( sizeof(MOUSEMOVEPOINT), ptin, ptout, count, resolution );

    for (i = 0; i < ret; i++)
    {
        ptout32[i].x = ptout[i].x;
        ptout32[i].y = ptout[i].y;
        ptout32[i].time = ptout[i].time;
        ptout32[i].dwExtraInfo = ptout[i].dwExtraInfo;
    }

    return ret;
}

NTSTATUS WINAPI wow64_NtUserGetObjectInformation( UINT *args )
{
    HANDLE handle = get_handle( &args );
    INT index = get_ulong( &args );
    void *info = get_ptr( &args );
    DWORD len = get_ulong( &args );
    DWORD *needed = get_ptr( &args );

    return NtUserGetObjectInformation( handle, index, info, len, needed );
}

NTSTATUS WINAPI wow64_NtUserGetOpenClipboardWindow( UINT *args )
{
    return HandleToUlong( NtUserGetOpenClipboardWindow() );
}

static BOOL get_pointer_info_sizes( UINT type, SIZE_T *size, SIZE_T *size32 )
{
    switch (type)
    {
    case PT_POINTER:
        *size = sizeof(POINTER_INFO);
        *size32 = sizeof(POINTER_INFO32);
        return TRUE;
    case PT_PEN:
        *size = sizeof(POINTER_PEN_INFO);
        *size32 = sizeof(POINTER_PEN_INFO32);
        return TRUE;
    case PT_TOUCH:
    case PT_TOUCHPAD:
        *size = sizeof(POINTER_TOUCH_INFO);
        *size32 = sizeof(POINTER_TOUCH_INFO32);
        return TRUE;
    default:
        return FALSE;
    }
}

static void put_pointer_info( POINTER_INFO32 *info32, const POINTER_INFO *info, SIZE_T size, SIZE_T size32 )
{
    info32->pointerType = info->pointerType;
    info32->pointerId = info->pointerId;
    info32->frameId = info->frameId;
    info32->pointerFlags = info->pointerFlags;
    info32->sourceDevice = HandleToUlong( info->sourceDevice );
    info32->hwndTarget = HandleToUlong( info->hwndTarget );
    info32->ptPixelLocation = info->ptPixelLocation;
    info32->ptHimetricLocation = info->ptHimetricLocation;
    info32->ptPixelLocationRaw = info->ptPixelLocationRaw;
    info32->ptHimetricLocationRaw = info->ptHimetricLocationRaw;
    info32->dwTime = info->dwTime;
    info32->historyCount = info->historyCount;
    info32->InputData = info->InputData;
    info32->dwKeyStates = info->dwKeyStates;
    info32->PerformanceCount = info->PerformanceCount;
    info32->ButtonChangeType = info->ButtonChangeType;
    memcpy( info32 + 1, info + 1, min( size - sizeof(*info), size32 - sizeof(*info32) ));
}

NTSTATUS WINAPI wow64_NtUserGetPointerInfoList( UINT *args )
{
    UINT id = get_ulong( &args );
    UINT type = get_ulong( &args );
    UINT unk0 = get_ulong( &args );
    UINT unk1 = get_ulong( &args );
    UINT size32 = get_ulong( &args );
    UINT *entry_count = get_ptr( &args );
    UINT *pointer_count = get_ptr( &args );
    char *info32 = get_ptr( &args );
    SIZE_T size, expected32;
    ULONGLONG count, i;
    char *info;

    if (!get_pointer_info_sizes( type, &size, &expected32 ) || size32 != expected32 || !entry_count ||
        !pointer_count || !info32)
        return NtUserGetPointerInfoList( id, type, unk0, unk1, 0, entry_count, pointer_count, info32 );

    count = min( (ULONGLONG)*entry_count * *pointer_count, MAX_TOUCH_COUNT );
    if (!count) return NtUserGetPointerInfoList( id, type, unk0, unk1, size, entry_count, pointer_count, info32 );
    if (!(info = Wow64AllocateTemp( count * size )))
    {
        set_last_error32( ERROR_NOT_ENOUGH_MEMORY );
        return FALSE;
    }
    if (!NtUserGetPointerInfoList( id, type, unk0, unk1, size, entry_count, pointer_count, info )) return FALSE;

    count = min( (ULONGLONG)*entry_count * *pointer_count, count );
    for (i = 0; i < count; i++)
        put_pointer_info( (POINTER_INFO32 *)(info32 + i * size32), (const POINTER_INFO *)(info + i * size), size, size32 );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetPriorityClipboardFormat( UINT *args )
{
    UINT *list = get_ptr( &args );
    INT count = get_ulong( &args );

    return NtUserGetPriorityClipboardFormat( list, count );
}

NTSTATUS WINAPI wow64_NtUserGetProcessDefaultLayout( UINT *args )
{
    ULONG *layout = get_ptr( &args );

    return NtUserGetProcessDefaultLayout( layout );
}

NTSTATUS WINAPI wow64_NtUserGetProcessDpiAwarenessContext( UINT *args )
{
    HANDLE process = get_handle( &args );

    return NtUserGetProcessDpiAwarenessContext( process );
}

NTSTATUS WINAPI wow64_NtUserGetProcessWindowStation( UINT *args )
{
    return HandleToUlong( NtUserGetProcessWindowStation() );
}

NTSTATUS WINAPI wow64_NtUserGetProp( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const WCHAR *str = get_ptr( &args );

    return HandleToUlong( NtUserGetProp( hwnd, str ));
}

NTSTATUS WINAPI wow64_NtUserGetQueueStatus( UINT *args )
{
    UINT flags = get_ulong( &args );

    return NtUserGetQueueStatus( flags );
}

NTSTATUS WINAPI wow64_NtUserGetRawInputBuffer( UINT *args )
{
    RAWINPUT *data = get_ptr( &args );
    UINT *data_size = get_ptr( &args );
    UINT header_size = get_ulong( &args );

    if (header_size != sizeof(RAWINPUTHEADER32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return ~0u;
    }

    /* RAWINPUT has different sizes on 32-bit and 64-bit, but no translation is
     * done. The function actually returns different structures depending on
     * whether it's operating under WoW64 or not. */
    return NtUserGetRawInputBuffer( data, data_size, sizeof(RAWINPUTHEADER) );
}

NTSTATUS WINAPI wow64_NtUserGetRawInputData( UINT *args )
{
    HRAWINPUT handle = get_handle( &args );
    UINT command = get_ulong( &args );
    void *data = get_ptr( &args );
    UINT *data_size = get_ptr( &args );
    UINT header_size = get_ulong( &args );

    if (header_size != sizeof(RAWINPUTHEADER32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return ~0u;
    }

    switch (command)
    {
    case RID_INPUT:
        if (data)
        {
            UINT data_size64, body_size, ret;
            RAWINPUTHEADER32 *data32 = data;
            RAWINPUTHEADER *data64 = NULL;

            data_size64 = *data_size + sizeof(RAWINPUTHEADER);
            if (!(data64 = Wow64AllocateTemp( data_size64 )))
            {
                set_last_error32( STATUS_NO_MEMORY );
                return ~0u;
            }

            ret = NtUserGetRawInputData( handle, command, data64, &data_size64, sizeof(RAWINPUTHEADER) );
            if (ret == ~0u) return ret;

            body_size = ret - sizeof(RAWINPUTHEADER);
            if (*data_size < sizeof(RAWINPUTHEADER32) + body_size)
            {
                set_last_error32( ERROR_INSUFFICIENT_BUFFER );
                return ~0u;
            }

            data32->dwType = data64->dwType;
            data32->dwSize = sizeof(RAWINPUTHEADER32) + body_size;
            data32->hDevice = (UINT_PTR)data64->hDevice;
            data32->wParam = data64->wParam;
            memcpy( data32 + 1, data64 + 1, body_size );
            return sizeof(RAWINPUTHEADER32) + body_size;
        }
        else
        {
            UINT data_size64, ret;

            ret = NtUserGetRawInputData( handle, command, NULL, &data_size64, sizeof(RAWINPUTHEADER) );
            if (ret == ~0u) return ret;
            *data_size = data_size64 - sizeof(RAWINPUTHEADER) + sizeof(RAWINPUTHEADER32);
            return 0;
        }

    case RID_HEADER:
    {
        UINT data_size64 = sizeof(RAWINPUTHEADER);
        RAWINPUTHEADER32 *data32 = data;
        RAWINPUTHEADER data64;
        UINT ret;

        if (!data)
        {
            *data_size = sizeof(RAWINPUTHEADER32);
            return 0;
        }

        if (*data_size < sizeof(RAWINPUTHEADER32))
        {
            set_last_error32( ERROR_INSUFFICIENT_BUFFER );
            return ~0u;
        }

        ret = NtUserGetRawInputData( handle, command, &data64, &data_size64, sizeof(RAWINPUTHEADER) );
        if (ret == ~0u) return ret;
        data32->dwType = data64.dwType;
        data32->dwSize = data64.dwSize - sizeof(RAWINPUTHEADER) + sizeof(RAWINPUTHEADER32);
        data32->hDevice = (UINT_PTR)data64.hDevice;
        data32->wParam = data64.wParam;
        return sizeof(RAWINPUTHEADER32);
    }

    default:
        set_last_error32( ERROR_INVALID_PARAMETER );
        return ~0u;
    }
}

NTSTATUS WINAPI wow64_NtUserGetRawInputDeviceInfo( UINT *args )
{
    HANDLE handle = get_handle( &args );
    UINT command = get_ulong( &args );
    void *data = get_ptr( &args );
    UINT *data_size = get_ptr( &args );

    return NtUserGetRawInputDeviceInfo( handle, command, data, data_size );
}

NTSTATUS WINAPI wow64_NtUserGetRawInputDeviceList( UINT *args )
{
    RAWINPUTDEVICELIST32 *devices32 = get_ptr( &args );
    UINT *count = get_ptr( &args );
    UINT size = get_ulong( &args );

    if (size != sizeof(RAWINPUTDEVICELIST32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return ~0u;
    }

    if (devices32)
    {
        RAWINPUTDEVICELIST *devices64;
        unsigned int ret, i;

        if (!(devices64 = Wow64AllocateTemp( (*count) * sizeof(*devices64) )))
        {
            set_last_error32( ERROR_NOT_ENOUGH_MEMORY );
            return ~0u;
        }

        ret = NtUserGetRawInputDeviceList( devices64, count, sizeof(RAWINPUTDEVICELIST) );
        if (ret == ~0u) return ret;

        for (i = 0; i < *count; ++i)
        {
            devices32[i].hDevice = (UINT_PTR)devices64[i].hDevice;
            devices32[i].dwType  = devices64[i].dwType;
        }
        return ret;
    }
    else
    {
        return NtUserGetRawInputDeviceList( NULL, count, sizeof(RAWINPUTDEVICELIST) );
    }
}

NTSTATUS WINAPI wow64_NtUserGetWindowDisplayAffinity( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD *affinity = get_ptr( &args );

    return NtUserGetWindowDisplayAffinity( hwnd, affinity );
}

NTSTATUS WINAPI wow64_NtUserRealChildWindowFromPoint( UINT *args )
{
    HWND parent = get_handle( &args );
    LONG x = get_ulong( &args );
    LONG y = get_ulong( &args );

    return HandleToUlong( NtUserRealChildWindowFromPoint( parent, x, y ));
}

NTSTATUS WINAPI wow64_NtUserRegisterClassExWOW( UINT *args )
{
    const WNDCLASSEXW32 *wc32 = get_ptr( &args );
    UNICODE_STRING32 *name32 = get_ptr( &args );
    UNICODE_STRING32 *version32 = get_ptr( &args );
    struct client_menu_name32 *client_name32 = get_ptr( &args );
    DWORD fnid = get_ulong( &args );
    DWORD flags = get_ulong( &args );
    DWORD *wow = get_ptr( &args );

    struct client_menu_name client_name;
    UNICODE_STRING name, version;
    WNDCLASSEXW wc;

    if (wc32->cbSize != sizeof(*wc32))
    {
         set_last_error32( ERROR_INVALID_PARAMETER );
         return 0;
    }

    wc.cbSize = sizeof(wc);
    wc.style = wc32->style;
    wc.lpfnWndProc = UlongToPtr( wc32->lpfnWndProc );
    wc.cbClsExtra = wc32->cbClsExtra;
    wc.cbWndExtra = wc32->cbWndExtra;
    wc.hInstance = UlongToPtr( wc32->hInstance );
    wc.hIcon = LongToHandle( wc32->hIcon );
    wc.hCursor = LongToHandle( wc32->hCursor );
    wc.hbrBackground = UlongToHandle( wc32->hbrBackground );
    wc.lpszMenuName = UlongToPtr( wc32->lpszMenuName );
    wc.lpszClassName = UlongToPtr( wc32->lpszClassName );
    wc.hIconSm = LongToHandle( wc32->hIconSm );

    return NtUserRegisterClassExWOW( &wc,
                                     unicode_str_32to64( &name, name32 ),
                                     unicode_str_32to64( &version, version32 ),
                                     client_menu_name_32to64( &client_name, client_name32 ),
                                     fnid, flags, wow );
}

NTSTATUS WINAPI wow64_NtUserGetRegisteredRawInputDevices( UINT *args )
{
    RAWINPUTDEVICE32 *devices32 = get_ptr( &args );
    UINT *count = get_ptr( &args );
    UINT size = get_ulong( &args );

    if (size != sizeof(RAWINPUTDEVICE32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return ~0u;
    }

    if (devices32)
    {
        RAWINPUTDEVICE *devices64;
        unsigned int ret, i;

        if (!(devices64 = Wow64AllocateTemp( (*count) * sizeof(*devices64) )))
        {
            set_last_error32( ERROR_NOT_ENOUGH_MEMORY );
            return ~0u;
        }

        ret = NtUserGetRegisteredRawInputDevices( devices64, count, sizeof(RAWINPUTDEVICE) );
        if (ret == ~0u) return ret;

        for (i = 0; i < *count; ++i)
        {
            devices32[i].usUsagePage = devices64[i].usUsagePage;
            devices32[i].usUsage     = devices64[i].usUsage;
            devices32[i].dwFlags     = devices64[i].dwFlags;
            devices32[i].hwndTarget  = (ULONG_PTR)devices64[i].hwndTarget;
        }
        return ret;
    }
    else
    {
        return NtUserGetRegisteredRawInputDevices( NULL, count, sizeof(RAWINPUTDEVICE) );
    }
}

NTSTATUS WINAPI wow64_NtUserGetScrollBarInfo( UINT *args )
{
    HWND hwnd = get_handle( &args );
    LONG id = get_ulong( &args );
    SCROLLBARINFO *info = get_ptr( &args );

    return NtUserGetScrollBarInfo( hwnd, id, info );
}

NTSTATUS WINAPI wow64_NtUserGetSystemDpiForProcess( UINT *args )
{
    HANDLE process = get_handle( &args );

    return NtUserGetSystemDpiForProcess( process );
}

NTSTATUS WINAPI wow64_NtUserGetSystemMenu( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL revert = get_ulong( &args );

    return HandleToUlong( NtUserGetSystemMenu( hwnd, revert ));
}

NTSTATUS WINAPI wow64_NtUserGetThreadDesktop( UINT *args )
{
    DWORD thread = get_ulong( &args );

    return HandleToUlong( NtUserGetThreadDesktop( thread ));
}

NTSTATUS WINAPI wow64_NtUserGetThreadState( UINT *args )
{
    USERTHREADSTATECLASS cls = get_ulong( &args );

    return NtUserGetThreadState( cls );
}

NTSTATUS WINAPI wow64_NtUserGetTitleBarInfo( UINT *args )
{
    HWND hwnd = get_handle( &args );
    TITLEBARINFO *info = get_ptr( &args );

    return NtUserGetTitleBarInfo( hwnd, info );
}

NTSTATUS WINAPI wow64_NtUserGetUpdateRect( UINT *args )
{
    HWND hwnd = get_handle( &args );
    RECT *rect = get_ptr( &args );
    BOOL erase = get_ulong( &args );

    return NtUserGetUpdateRect( hwnd, rect, erase );
}

NTSTATUS WINAPI wow64_NtUserGetUpdateRgn( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN hrgn = get_handle( &args );
    BOOL erase = get_ulong( &args );

    return NtUserGetUpdateRgn( hwnd, hrgn, erase );
}

NTSTATUS WINAPI wow64_NtUserGetUpdatedClipboardFormats( UINT *args )
{
    UINT *formats = get_ptr( &args );
    UINT size = get_ulong( &args );
    UINT *out_size = get_ptr( &args );

    return NtUserGetUpdatedClipboardFormats( formats, size, out_size );
}

NTSTATUS WINAPI wow64_NtUserGetWindowContextHelpId( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserGetWindowContextHelpId( hwnd );
}

NTSTATUS WINAPI wow64_NtUserGetWindowDC( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserGetWindowDC( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserGetWindowPlacement( UINT *args )
{
    HWND hwnd = get_handle( &args );
    WINDOWPLACEMENT *placement = get_ptr( &args );

    return NtUserGetWindowPlacement( hwnd, placement );
}

NTSTATUS WINAPI wow64_NtUserGetWindowRgnEx( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN hrgn = get_handle( &args );
    UINT unk = get_ulong( &args );

    return NtUserGetWindowRgnEx( hwnd, hrgn, unk );
}

NTSTATUS WINAPI wow64_NtUserHideCaret( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserHideCaret( hwnd );
}

NTSTATUS WINAPI wow64_NtUserHiliteMenuItem( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HMENU handle = get_handle( &args );
    UINT item = get_ulong( &args );
    UINT hilite = get_ulong( &args );

    return NtUserHiliteMenuItem( hwnd, handle, item, hilite );
}

NTSTATUS WINAPI wow64_NtUserInitializeClientPfnArrays( UINT *args )
{
    const ntuser_client_func_ptr *procsA = get_ptr( &args );
    const ntuser_client_func_ptr *procsW = get_ptr( &args );
    const ntuser_client_func_ptr *workers = get_ptr( &args );
    HINSTANCE user_module = get_ptr( &args );

    return NtUserInitializeClientPfnArrays( procsA, procsW, workers, user_module );
}

NTSTATUS WINAPI wow64_NtUserInternalGetWindowIcon( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT type = get_ulong( &args );

    return HandleToUlong( NtUserInternalGetWindowIcon( hwnd, type ));
}

NTSTATUS WINAPI wow64_NtUserInternalGetWindowText( UINT *args )
{
    HWND hwnd = get_handle( &args );
    WCHAR *text = get_ptr( &args );
    INT count = get_ulong( &args );

    return NtUserInternalGetWindowText( hwnd, text, count );
}

NTSTATUS WINAPI wow64_NtUserInvalidateRect( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const RECT *rect = get_ptr( &args );
    BOOL erase = get_ulong( &args );

    return NtUserInvalidateRect( hwnd, rect, erase );
}

NTSTATUS WINAPI wow64_NtUserInvalidateRgn( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN hrgn = get_handle( &args );
    BOOL erase = get_ulong( &args );

    return NtUserInvalidateRgn( hwnd, hrgn, erase );
}

NTSTATUS WINAPI wow64_NtUserIsChildWindowDpiMessageEnabled( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserIsChildWindowDpiMessageEnabled( hwnd );
}

NTSTATUS WINAPI wow64_NtUserIsClipboardFormatAvailable( UINT *args )
{
    UINT format = get_ulong( &args );

    return NtUserIsClipboardFormatAvailable( format );
}

NTSTATUS WINAPI wow64_NtUserIsMouseInPointerEnabled( UINT *args )
{
    return NtUserIsMouseInPointerEnabled();
}

NTSTATUS WINAPI wow64_NtUserKillSystemTimer( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT_PTR id = get_ulong( &args );

    return NtUserKillSystemTimer( hwnd, id );
}

NTSTATUS WINAPI wow64_NtUserKillTimer( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT_PTR id = get_ulong( &args );

    return NtUserKillTimer( hwnd, id );
}

NTSTATUS WINAPI wow64_NtUserLockWindowUpdate( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserLockWindowUpdate( hwnd );
}

NTSTATUS WINAPI wow64_NtUserLogicalToPerMonitorDPIPhysicalPoint( UINT *args )
{
    HWND hwnd = get_handle( &args );
    POINT *pt = get_ptr( &args );

    return NtUserLogicalToPerMonitorDPIPhysicalPoint( hwnd, pt );
}

NTSTATUS WINAPI wow64_NtUserMapVirtualKeyEx( UINT *args )
{
    UINT code = get_ulong( &args );
    UINT type = get_ulong( &args );
    HKL layout = get_handle( &args );
    ULONG arg4 = get_ulong( &args );

    return (NtUserMapVirtualKeyEx)( code, type, layout, arg4 );
}

NTSTATUS WINAPI wow64_NtUserMenuItemFromPoint( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HMENU handle = get_handle( &args );
    int x = get_ulong( &args );
    int y = get_ulong( &args );

    return NtUserMenuItemFromPoint( hwnd, handle, x, y );
}

#ifdef __LIBERNT__
NTSTATUS WINAPI wow64_NtUserSetMessageExtraInfo( UINT *args )
{
    LONG info = get_ulong( &args );

    return NtUserSetMessageExtraInfo( info );
}
#endif

NTSTATUS WINAPI wow64_NtUserMessageBeep( UINT *args )
{
    UINT type = get_ulong( &args );

    return NtUserMessageBeep( type );
}

static LRESULT message_call_32to64( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                    void *result_info, DWORD type, BOOL ansi )
{
    LRESULT ret = 0;

    switch (msg)
    {
    case WM_NCCREATE:
    case WM_CREATE:
        if (lparam)
        {
            CREATESTRUCT32 *cs32 = (void *)lparam;
            CREATESTRUCTW cs;

            createstruct_32to64( cs32, &cs );
            ret = NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&cs, result_info, type, ansi );
            cs32->lpCreateParams = PtrToUlong( cs.lpCreateParams );
            cs32->hInstance      = PtrToUlong( cs.hInstance );
            cs32->hMenu          = HandleToLong( cs.hMenu );
            cs32->hwndParent     = HandleToLong( cs.hwndParent );
            cs32->cy             = cs.cy;
            cs32->cx             = cs.cx;
            cs32->y              = cs.y;
            cs32->x              = cs.x;
            cs32->style          = cs.style;
            cs32->dwExStyle      = cs.dwExStyle;
            return ret;
        }
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );

    case WM_MDICREATE:
        {
            MDICREATESTRUCT32 *cs32 = (void *)lparam;
            MDICREATESTRUCTW cs;

            cs.szClass = UlongToPtr( cs32->szClass );
            cs.szTitle = UlongToPtr( cs32->szTitle );
            cs.hOwner = LongToHandle( cs32->hOwner );
            cs.x = cs32->x;
            cs.y = cs32->y;
            cs.cx = cs32->cx;
            cs.cy = cs32->cy;
            cs.style = cs32->style;
            cs.lParam = cs32->lParam;

            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&cs, result_info, type, ansi );
        }

    case WM_WINDOWPOSCHANGING:
    case WM_WINDOWPOSCHANGED:
        {
            WINDOWPOS32 *winpos32 = (void *)lparam;
            WINDOWPOS winpos;

            winpos_32to64( &winpos, winpos32 );
            ret = NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&winpos, result_info, type, ansi );
            winpos_64to32( &winpos, winpos32 );
            return ret;
        }

    case WM_NCCALCSIZE:
        if (wparam)
        {
            NCCALCSIZE_PARAMS32 *params32 = (void *)lparam;
            NCCALCSIZE_PARAMS params;
            WINDOWPOS winpos;

            params.rgrc[0] = params32->rgrc[0];
            params.rgrc[1] = params32->rgrc[1];
            params.rgrc[2] = params32->rgrc[2];
            params.lppos = &winpos;
            winpos_32to64( &winpos, UlongToPtr( params32->lppos ));
            ret = NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&params, result_info, type, ansi );
            params32->rgrc[0] = params.rgrc[0];
            params32->rgrc[1] = params.rgrc[1];
            params32->rgrc[2] = params.rgrc[2];
            winpos_64to32( &winpos, UlongToPtr( params32->lppos ));
            return ret;
        }
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );

    case WM_COMPAREITEM:
        {
            COMPAREITEMSTRUCT32 *cis32 = (void *)lparam;
            COMPAREITEMSTRUCT cis;

            cis.CtlType    = cis32->CtlType;
            cis.CtlID      = cis32->CtlID;
            cis.hwndItem   = LongToHandle( cis32->hwndItem );
            cis.itemID1    = cis32->itemID1;
            cis.itemData1  = cis32->itemData1;
            cis.itemID2    = cis32->itemID2;
            cis.itemData2  = cis32->itemData2;
            cis.dwLocaleId = cis32->dwLocaleId;
            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&cis, result_info, type, ansi );
        }

    case WM_DELETEITEM:
        {
            DELETEITEMSTRUCT32 *dis32 = (void *)lparam;
            DELETEITEMSTRUCT dis;

            dis.CtlType  = dis32->CtlType;
            dis.CtlID    = dis32->CtlID;
            dis.itemID   = dis32->itemID;
            dis.hwndItem = LongToHandle( dis32->hwndItem );
            dis.itemData = dis32->itemData;
            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&dis, result_info, type, ansi );
        }

    case WM_MEASUREITEM:
        {
            MEASUREITEMSTRUCT32 *mis32 = (void *)lparam;
            MEASUREITEMSTRUCT mis;

            mis.CtlType    = mis32->CtlType;
            mis.CtlID      = mis32->CtlID;
            mis.itemID     = mis32->itemID;
            mis.itemWidth  = mis32->itemWidth;
            mis.itemHeight = mis32->itemHeight;
            mis.itemData   = mis32->itemData;
            ret = NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&mis, result_info, type, ansi );
            mis32->CtlType    = mis.CtlType;
            mis32->CtlID      = mis.CtlID;
            mis32->itemID     = mis.itemID;
            mis32->itemWidth  = mis.itemWidth;
            mis32->itemHeight = mis.itemHeight;
            mis32->itemData   = mis.itemData;
            return ret;
        }

    case WM_DRAWITEM:
        {
            DRAWITEMSTRUCT32 *dis32 = (void *)lparam;
            DRAWITEMSTRUCT dis;

            dis.CtlType       = dis32->CtlType;
            dis.CtlID         = dis32->CtlID;
            dis.itemID        = dis32->itemID;
            dis.itemAction    = dis32->itemAction;
            dis.itemState     = dis32->itemState;
            dis.hwndItem      = LongToHandle( dis32->hwndItem );
            dis.hDC           = LongToHandle( dis32->hDC );
            dis.itemData      = dis32->itemData;
            dis.rcItem.left   = dis32->rcItem.left;
            dis.rcItem.top    = dis32->rcItem.top;
            dis.rcItem.right  = dis32->rcItem.right;
            dis.rcItem.bottom = dis32->rcItem.bottom;
            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&dis, result_info, type, ansi );
        }

    case WM_COPYDATA:
        {
            COPYDATASTRUCT32 *cds32 = (void *)lparam;
            COPYDATASTRUCT cds;

            cds.dwData = cds32->dwData;
            cds.cbData = cds32->cbData;
            cds.lpData = UlongToPtr( cds32->lpData );
            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&cds, result_info, type, ansi );
        }

    case WM_HELP:
        {
            HELPINFO32 *hi32 = (void *)lparam;
            HELPINFO hi64;

            hi64.cbSize       = sizeof(hi64);
            hi64.iContextType = hi32->iContextType;
            hi64.iCtrlId      = hi32->iCtrlId;
            hi64.hItemHandle  = LongToHandle( hi32->hItemHandle );
            hi64.dwContextId  = hi32->dwContextId;
            hi64.MousePos     = hi32->MousePos;
            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&hi64, result_info, type, ansi );
        }

    case WM_GETDLGCODE:
        if (lparam)
        {
            MSG32 *msg32 = (MSG32 *)lparam;
            MSG msg64;

            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)msg_32to64( &msg64, msg32 ),
                                      result_info, type, ansi );
        }
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );

    case WM_NEXTMENU:
        {
            MDINEXTMENU32 *next32 = (void *)lparam;
            MDINEXTMENU next;

            next.hmenuIn   = LongToHandle( next32->hmenuIn );
            next.hmenuNext = LongToHandle( next32->hmenuNext );
            next.hwndNext  = LongToHandle( next32->hwndNext );
            ret = NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&next, result_info, type, ansi );
            next32->hmenuIn   = HandleToLong( next.hmenuIn );
            next32->hmenuNext = HandleToLong( next.hmenuNext );
            next32->hwndNext  = HandleToLong( next.hwndNext );
            return ret;
        }

    case WM_PAINTCLIPBOARD:
        {
            PAINTSTRUCT ps;

            paintstruct_32to64( &ps, (PAINTSTRUCT32 *)lparam );
            return NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&ps, result_info, type, ansi );
        }

    case CB_GETCOMBOBOXINFO:
        {
            COMBOBOXINFO32 *ci32 = (COMBOBOXINFO32 *)lparam;
            COMBOBOXINFO ci;

            ci.cbSize      = ci32->cbSize;
            ci.rcItem      = ci32->rcItem;
            ci.rcButton    = ci32->rcButton;
            ci.stateButton = ci32->stateButton;
            ci.hwndCombo   = LongToHandle( ci32->hwndCombo );
            ci.hwndItem    = LongToHandle( ci32->hwndItem );
            ci.hwndList    = LongToHandle( ci32->hwndList );
            ret = NtUserMessageCall( hwnd, msg, wparam, (LPARAM)&ci, result_info, type, ansi );
            ci32->cbSize      = ci.cbSize;
            ci32->rcItem      = ci.rcItem;
            ci32->rcButton    = ci.rcButton;
            ci32->stateButton = ci.stateButton;
            ci32->hwndCombo   = HandleToLong( ci.hwndCombo );
            ci32->hwndItem    = HandleToLong( ci.hwndItem );
            ci32->hwndList    = HandleToLong( ci.hwndList );
            return ret;
        }

    default:
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );
    }
}

NTSTATUS WINAPI wow64_NtUserMessageCall( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT msg = get_ulong( &args );
    ULONG wparam = get_ulong( &args );
    ULONG lparam = get_ulong( &args );
    void *result_info = get_ptr( &args );
    UINT type = get_ulong ( &args );
    BOOL ansi = get_ulong( &args );

    switch (type)
    {
    case NtUserGetDispatchParams:
    case NtUserCallWindowProc:
        {
            struct win_proc_params32 *params32 = result_info;
            struct win_proc_params params;

            if (type == NtUserCallWindowProc) params.func = UlongToPtr( params32->func );

            if (!NtUserMessageCall( hwnd, msg, wparam, lparam, &params, type, ansi ))
                return FALSE;

            win_proc_params_64to32( &params, params32 );
            return TRUE;
        }

    case NtUserSendMessage:
        {
            struct win_proc_params32 *params32 = result_info;

            if (params32)
            {
                struct win_proc_params params;
                NTSTATUS ret;

                params.hwnd = 0;
                ret = message_call_32to64( hwnd, msg, wparam, lparam, &params, type, ansi );
                if (params.hwnd) win_proc_params_64to32( &params, params32 );
                return ret;
            }

            return message_call_32to64( hwnd, msg, wparam, lparam, result_info, type, ansi );
        }

    case NtUserSendMessageTimeout:
        {
            struct
            {
                UINT flags;
                UINT timeout;
                DWORD result;
            } *params32 = result_info;
            struct send_message_timeout_params params;
            LRESULT ret;

            params.flags = params32->flags;
            params.timeout = params32->timeout;
            ret = message_call_32to64( hwnd, msg, wparam, lparam, &params, type, ansi );
            params32->result = params.result;
            return ret;
        }

    case NtUserSendMessageCallback:
        {
            struct
            {
                ULONG callback;
                ULONG data;
            } *params32 = result_info;
            struct send_message_callback_params params;

            params.callback = UlongToPtr( params32->callback );
            params.data = params32->data;
            return message_call_32to64( hwnd, msg, wparam, lparam, &params, type, ansi );
        }

    case NtUserSpyGetMsgName:
        /* no argument conversion */
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );

    case NtUserImeDriverCall:
        {
            struct
            {
                ULONG himc;
                ULONG state;
                ULONG compstr;
                ULONG key_consumed;
            } *params32 = result_info;
            struct ime_driver_call_params params;
            if (msg == WINE_IME_POST_UPDATE) ERR( "Unexpected WINE_IME_POST_UPDATE message\n" );
            params.himc = UlongToPtr( params32->himc );
            params.state = UlongToPtr( params32->state );
            params.compstr = UlongToPtr( params32->compstr );
            params.key_consumed = UlongToPtr( params32->key_consumed );
            return NtUserMessageCall( hwnd, msg, wparam, lparam, &params, type, ansi );
        }

    case NtUserSystemTrayCall:
        switch (msg)
        {
        case WINE_SYSTRAY_NOTIFY_ICON:
        {
            struct
            {
                DWORD cbSize;
                ULONG hWnd;
                UINT uID;
                UINT uFlags;
                UINT uCallbackMessage;
                ULONG hIcon;
                WCHAR szTip[128];
                DWORD dwState;
                DWORD dwStateMask;
                WCHAR szInfo[256];
                UINT uTimeout;
                WCHAR szInfoTitle[64];
                DWORD dwInfoFlags;
                GUID guidItem;
                ULONG hBalloonIcon;
            } *params32 = result_info;

            NOTIFYICONDATAW params = {.cbSize = sizeof(params)};
            params.hWnd = UlongToHandle( params32->hWnd );
            params.uID = params32->uID;
            params.uFlags = params32->uFlags;
            params.uCallbackMessage = params32->uCallbackMessage;
            params.hIcon = UlongToHandle( params32->hIcon );
            if (params.uFlags & NIF_TIP) wcscpy( params.szTip, params32->szTip );
            params.dwState = params32->dwState;
            params.dwStateMask = params32->dwStateMask;

            if (params.uFlags & NIF_INFO)
            {
                wcscpy( params.szInfoTitle, params32->szInfoTitle );
                wcscpy( params.szInfo, params32->szInfo );
                params.uTimeout = params32->uTimeout;
                params.dwInfoFlags = params32->dwInfoFlags;
            }

            params.guidItem = params32->guidItem;
            params.hBalloonIcon = UlongToHandle( params32->hBalloonIcon );

            return NtUserMessageCall( hwnd, msg, wparam, lparam, &params, type, ansi );
        }

        default:
            return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );
        }

    case NtUserDragDropCall:
        if (msg == WINE_DRAG_DROP_ENTER)
        {
            ULONG *data32 = result_info;
            NTSTATUS status;
            void *data;

            status = NtUserMessageCall( hwnd, msg, wparam, lparam, &data, type, ansi );
            if (!status) *data32 = HandleToUlong( data );
            return status;
        }
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );

    case NtUserPostDdeCall:
        {
            struct
            {
                ULONG ptr;
                UINT  size;
                DWORD dest_tid;
            } *params32 = result_info;
            struct post_dde_message_call_params params;

            params.ptr = UlongToPtr(params32->ptr);
            params.size = params32->size;
            params.dest_tid = params32->dest_tid;
            return NtUserMessageCall( hwnd, msg, wparam, lparam, &params, type, ansi );
        }

    case NtUserWintabDriverCall:
        return NtUserMessageCall( hwnd, msg, wparam, lparam, result_info, type, ansi );
    }

    return message_call_32to64( hwnd, msg, wparam, lparam, result_info, type, ansi );
}

NTSTATUS WINAPI wow64_NtUserModifyUserStartupInfoFlags( UINT *args )
{
    DWORD mask = get_ulong( &args );
    DWORD flags = get_ulong( &args );

    return NtUserModifyUserStartupInfoFlags( mask, flags );
}

NTSTATUS WINAPI wow64_NtUserMoveWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT x = get_ulong( &args );
    INT y = get_ulong( &args );
    INT cx = get_ulong( &args );
    INT cy = get_ulong( &args );
    BOOL repaint = get_ulong( &args );

    return NtUserMoveWindow( hwnd, x, y, cx, cy, repaint );
}

NTSTATUS WINAPI wow64_NtUserMsgWaitForMultipleObjectsEx( UINT *args )
{
    DWORD count = get_ulong( &args );
    const ULONG *handles32 = get_ptr( &args );
    DWORD timeout = get_ulong( &args );
    DWORD mask = get_ulong( &args );
    DWORD flags = get_ulong( &args );

    HANDLE handles[MAXIMUM_WAIT_OBJECTS];
    unsigned int i;

    if (count > ARRAYSIZE(handles))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return WAIT_FAILED;
    }
    for (i = 0; i < count; i++) handles[i] = LongToHandle( handles32[i] );

    return NtUserMsgWaitForMultipleObjectsEx( count, handles, timeout, mask, flags );
}

NTSTATUS WINAPI wow64_NtUserNotifyIMEStatus( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ULONG status = get_ulong( &args );
    DWORD mode = get_ulong( &args );

    (NtUserNotifyIMEStatus)( hwnd, status, mode );
    return 0;
}

NTSTATUS WINAPI wow64_NtUserNotifyWinEvent( UINT *args )
{
    DWORD event = get_ulong( &args );
    HWND hwnd = get_handle( &args );
    LONG object_id = get_ulong( &args );
    LONG child_id = get_ulong( &args );

    NtUserNotifyWinEvent( event, hwnd, object_id, child_id );
    return 0;
}

NTSTATUS WINAPI wow64_NtUserOpenClipboard( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ULONG unk = get_ulong( &args );

    return NtUserOpenClipboard( hwnd, unk );
}

NTSTATUS WINAPI wow64_NtUserOpenDesktop( UINT *args )
{
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    DWORD flags = get_ulong( &args );
    ACCESS_MASK access = get_ulong( &args );

    struct object_attr64 attr;
    HANDLE ret;

    ret = NtUserOpenDesktop( objattr_32to64( &attr, attr32 ), flags, access );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserOpenInputDesktop( UINT *args )
{
    DWORD flags = get_ulong( &args );
    BOOL inherit = get_ulong( &args );
    ACCESS_MASK access = get_ulong( &args );

    return HandleToUlong( NtUserOpenInputDesktop( flags, inherit, access ));
}

NTSTATUS WINAPI wow64_NtUserOpenWindowStation( UINT *args )
{
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );

    struct object_attr64 attr;

    return HandleToUlong( NtUserOpenWindowStation( objattr_32to64( &attr, attr32 ), access ));
}

NTSTATUS WINAPI wow64_NtUserPeekMessage( UINT *args )
{
    MSG32 *msg32 = get_ptr( &args );
    HWND hwnd = get_handle( &args );
    UINT first = get_ulong( &args );
    UINT last = get_ulong( &args );
    UINT flags = get_ulong( &args );
    ULONG arg6 = get_ulong( &args );
    MSG msg;

    if (!(NtUserPeekMessage)( msg32 ? &msg : NULL, hwnd, first, last, flags, arg6 )) return FALSE;
    msg_64to32( &msg, msg32 );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserPerMonitorDPIPhysicalToLogicalPoint( UINT *args )
{
    HWND hwnd = get_handle( &args );
    POINT *pt = get_ptr( &args );

    return NtUserPerMonitorDPIPhysicalToLogicalPoint( hwnd, pt );
}

NTSTATUS WINAPI wow64_NtUserPostMessage( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT msg = get_ulong( &args );
    WPARAM wparam = get_ulong( &args );
    LPARAM lparam = get_ulong( &args );

    return NtUserPostMessage( hwnd, msg, wparam, lparam );
}

NTSTATUS WINAPI wow64_NtUserPostQuitMessage( UINT *args )
{
    INT exit_code = get_ulong( &args );

    return NtUserPostQuitMessage( exit_code );
}

NTSTATUS WINAPI wow64_NtUserPostThreadMessage( UINT *args )
{
    DWORD thread = get_ulong( &args );
    UINT msg = get_ulong( &args );
    WPARAM wparam = get_ulong( &args );
    LPARAM lparam = get_ulong( &args );

    return NtUserPostThreadMessage( thread, msg, wparam, lparam );
}

NTSTATUS WINAPI wow64_NtUserPrintWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    UINT flags = get_ulong( &args );

    return NtUserPrintWindow( hwnd, hdc, flags );
}

NTSTATUS WINAPI wow64_NtUserQueryDisplayConfig( UINT *args )
{
    UINT32 flags = get_ulong( &args );
    UINT32 *paths_count = get_ptr( &args );
    DISPLAYCONFIG_PATH_INFO *paths = get_ptr( &args );
    UINT32 *modes_count = get_ptr( &args );
    DISPLAYCONFIG_MODE_INFO *modes = get_ptr( &args );
    DISPLAYCONFIG_TOPOLOGY_ID *topology_id = get_ptr( &args );

    return NtUserQueryDisplayConfig( flags, paths_count, paths, modes_count, modes, topology_id );
}

NTSTATUS WINAPI wow64_NtUserQueryInputContext( UINT *args )
{
    HIMC handle = get_handle( &args );
    UINT attr = get_ulong( &args );

    return NtUserQueryInputContext( handle, attr );
}

NTSTATUS WINAPI wow64_NtUserQueryWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    WINDOWINFOCLASS cls = get_ulong( &args );

    return HandleToUlong( NtUserQueryWindow( hwnd, cls ));
}

NTSTATUS WINAPI wow64_NtUserRealizePalette( UINT *args )
{
    HDC hdc = get_handle( &args );

    return NtUserRealizePalette( hdc );
}

NTSTATUS WINAPI wow64_NtUserRedrawWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const RECT *rect = get_ptr( &args );
    HRGN hrgn = get_handle( &args );
    UINT flags = get_ulong( &args );

    return NtUserRedrawWindow( hwnd, rect, hrgn, flags );
}

NTSTATUS WINAPI wow64_NtUserRegisterHotKey( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT id = get_ulong( &args );
    UINT modifiers = get_ulong( &args );
    UINT vk = get_ulong( &args );

    return NtUserRegisterHotKey( hwnd, id, modifiers, vk );
}

NTSTATUS WINAPI wow64_NtUserRegisterRawInputDevices( UINT *args )
{
    const RAWINPUTDEVICE32 *devices32 = get_ptr( &args );
    UINT count = get_ulong( &args );
    UINT size = get_ulong( &args );

    RAWINPUTDEVICE *devices64;
    unsigned int i;

    if (size != sizeof(RAWINPUTDEVICE32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    if (!(devices64 = Wow64AllocateTemp( count * sizeof(*devices64) )))
    {
        set_last_error32( ERROR_NOT_ENOUGH_MEMORY );
        return FALSE;
    }

    for (i = 0; i < count; ++i)
    {
        devices64[i].usUsagePage = devices32[i].usUsagePage;
        devices64[i].usUsage = devices32[i].usUsage;
        devices64[i].dwFlags = devices32[i].dwFlags;
        devices64[i].hwndTarget = UlongToPtr( devices32[i].hwndTarget );
    }

    return NtUserRegisterRawInputDevices( devices64, count, sizeof(*devices64) );
}

NTSTATUS WINAPI wow64_NtUserRegisterTouchPadCapable( UINT *args )
{
    UINT capable = get_ulong( &args );

    return NtUserRegisterTouchPadCapable( capable );
}

NTSTATUS WINAPI wow64_NtUserReleaseCapture( UINT *args )
{
    return NtUserReleaseCapture();
}

NTSTATUS WINAPI wow64_NtUserReleaseDC( UINT *args )
{
    HDC hdc = get_handle( &args );

    return (NtUserReleaseDC)( hdc );
}

NTSTATUS WINAPI wow64_NtUserRemoveClipboardFormatListener( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserRemoveClipboardFormatListener( hwnd );
}

NTSTATUS WINAPI wow64_NtUserRegisterWindowMessage( UINT *args )
{
    UNICODE_STRING32 *name32 = get_ptr( &args );
    UNICODE_STRING name;

    return NtUserRegisterWindowMessage( unicode_str_32to64( &name, name32 ));
}

NTSTATUS WINAPI wow64_NtUserRemoveMenu( UINT *args )
{
    HMENU handle = get_handle( &args );
    UINT id = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return NtUserRemoveMenu( handle, id, flags );
}

NTSTATUS WINAPI wow64_NtUserRemoveProp( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const WCHAR *str = get_ptr( &args );

    return HandleToUlong( NtUserRemoveProp( hwnd, str ));
}

NTSTATUS WINAPI wow64_NtUserReplyMessage( UINT *args )
{
    LRESULT result = get_ulong( &args );

    return NtUserReplyMessage( result );
}

NTSTATUS WINAPI wow64_NtUserScheduleDispatchNotification( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserScheduleDispatchNotification( hwnd );
}

NTSTATUS WINAPI wow64_NtUserScrollDC( UINT *args )
{
    HDC hdc = get_handle( &args );
    INT dx = get_ulong( &args );
    INT dy = get_ulong( &args );
    const RECT *scroll = get_ptr( &args );
    const RECT *clip = get_ptr( &args );
    HRGN ret_update_rgn = get_handle( &args );
    RECT *update_rect = get_ptr( &args );

    return NtUserScrollDC( hdc, dx, dy, scroll, clip, ret_update_rgn, update_rect );
}

NTSTATUS WINAPI wow64_NtUserScrollWindowEx( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT dx = get_ulong( &args );
    INT dy = get_ulong( &args );
    const RECT *rect = get_ptr( &args );
    const RECT *clip_rect = get_ptr( &args );
    HRGN update_rgn = get_handle( &args );
    RECT *update_rect = get_ptr( &args );
    UINT flags = get_ulong( &args );

    return NtUserScrollWindowEx( hwnd, dx, dy, rect, clip_rect, update_rgn, update_rect, flags );
}

NTSTATUS WINAPI wow64_NtUserSelectPalette( UINT *args )
{
    HDC hdc = get_handle( &args );
    HPALETTE hpal = get_handle( &args );
    WORD bkg = get_ulong( &args );

    return HandleToUlong( NtUserSelectPalette( hdc, hpal, bkg ));
}

NTSTATUS WINAPI wow64_NtUserSendInput( UINT *args )
{
    UINT count = get_ulong( &args );
    INPUT32 *inputs32 = get_ptr( &args );
    int size = get_ulong( &args );

    INPUT *inputs = NULL;
    unsigned int i;

    if (size != sizeof(*inputs32) || !count)
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return 0;
    }

    if (!inputs32)
    {
        set_last_error32( ERROR_NOACCESS );
        return 0;
    }

    if (count && !(inputs = Wow64AllocateTemp( count * sizeof(*inputs) )))
        return 0;

    for (i = 0; i < count; i++)
    {
        inputs[i].type = inputs32[i].type;
        switch (inputs[i].type)
        {
        case INPUT_MOUSE:
            inputs[i].mi.dx          = inputs32[i].mi.dx;
            inputs[i].mi.dy          = inputs32[i].mi.dy;
            inputs[i].mi.mouseData   = inputs32[i].mi.mouseData;
            inputs[i].mi.dwFlags     = inputs32[i].mi.dwFlags;
            inputs[i].mi.time        = inputs32[i].mi.time;
            inputs[i].mi.dwExtraInfo = inputs32[i].mi.dwExtraInfo;
            break;
        case INPUT_KEYBOARD:
            inputs[i].ki.wVk         = inputs32[i].ki.wVk;
            inputs[i].ki.wScan       = inputs32[i].ki.wScan;
            inputs[i].ki.dwFlags     = inputs32[i].ki.dwFlags;
            inputs[i].ki.time        = inputs32[i].ki.time;
            inputs[i].ki.dwExtraInfo = inputs32[i].ki.dwExtraInfo;
            break;
        case INPUT_HARDWARE:
            inputs[i].hi = inputs32[i].hi;
            break;
        }
    }

    return NtUserSendInput( count, inputs, sizeof(*inputs) );
}

NTSTATUS WINAPI wow64_NtUserSetActiveWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserSetActiveWindow( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserSetAdditionalForegroundBoostProcesses( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD count = get_ulong( &args );
    ULONG *handles32 = get_ptr( &args );

    HANDLE handles[32];
    unsigned int i;

    if (count > ARRAYSIZE(handles))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    for (i = 0; i < count; i++) handles[i] = LongToHandle( handles32[i] );

    return NtUserSetAdditionalForegroundBoostProcesses( hwnd, count, handles );
}

NTSTATUS WINAPI wow64_NtUserSetCapture( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserSetCapture( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserSetCaretBlinkTime( UINT *args )
{
    unsigned int time = get_ulong( &args );

    return NtUserSetCaretBlinkTime( time );
}

NTSTATUS WINAPI wow64_NtUserSetCaretPos( UINT *args )
{
    INT x = get_ulong( &args );
    INT y = get_ulong( &args );

    return NtUserSetCaretPos( x, y );
}

NTSTATUS WINAPI wow64_NtUserSetClassLong( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT offset = get_ulong( &args );
    LONG newval = get_ulong( &args );
    BOOL ansi = get_ulong( &args );

    return NtUserSetClassLong( hwnd, offset, newval, ansi );
}

NTSTATUS WINAPI wow64_NtUserSetClassLongPtr( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT offset = get_ulong( &args );
    LONG_PTR newval = get_ulong( &args );
    BOOL ansi = get_ulong( &args );

    if (offset == GCLP_MENUNAME)
    {
        struct client_menu_name menu_name;
        struct client_menu_name32 *menu_name32 = UlongToPtr( newval );
        NtUserSetClassLongPtr( hwnd, offset,
                               (UINT_PTR)client_menu_name_32to64( &menu_name, menu_name32 ), ansi );
        client_menu_name_64to32( &menu_name, menu_name32 );
        return 0;
    }

    return NtUserSetClassLongPtr( hwnd, offset, newval, ansi );
}

NTSTATUS WINAPI wow64_NtUserSetClassWord( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT offset = get_ulong( &args );
    WORD newval = get_ulong( &args );

    return NtUserSetClassWord( hwnd, offset, newval );
}

NTSTATUS WINAPI wow64_NtUserSetClipboardData( UINT *args )
{
    UINT format = get_ulong( &args );
    HANDLE handle = get_handle( &args );
    struct
    {
        UINT32 data;
        UINT32 size;
        BOOL   cache_only;
        UINT   seqno;
    } *params32 = get_ptr( &args );

    struct set_clipboard_params params;
    params.data       = UlongToPtr( params32->data );
    params.size       = params32->size;
    params.cache_only = params32->cache_only;
    params.seqno      = params32->seqno;

    return NtUserSetClipboardData( format, handle, &params );
}

NTSTATUS WINAPI wow64_NtUserSetClipboardViewer( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserSetClipboardViewer( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserSetCursor( UINT *args )
{
    HCURSOR cursor = get_handle( &args );

    return HandleToUlong( NtUserSetCursor( cursor ));
}

static NTSTATUS set_cursor_icon_data( UINT *args, BOOL ex )
{
    HCURSOR cursor = get_handle( &args );
    UNICODE_STRING32 *module32 = get_ptr( &args );
    UNICODE_STRING32 *res_name32 = get_ptr( &args );
    struct
    {
        UINT  flags;
        UINT  num_steps;
        UINT  num_frames;
        UINT  delay;
        ULONG frames;
        ULONG frame_seq;
        ULONG frame_rates;
        ULONG rsrc;
    } *desc32 = get_ptr( &args );
    struct
    {
        UINT  width;
        UINT  height;
        ULONG color;
        ULONG alpha;
        ULONG mask;
        POINT hotspot;
    } *frames32 = UlongToPtr( desc32->frames );
    UINT dpi = ex ? get_ulong( &args ) : 0;

    UNICODE_STRING module, res_name;
    struct cursoricon_desc desc;
    UINT i, num_frames;

    num_frames = max( desc32->num_frames, 1 );
    if (!(desc.frames = Wow64AllocateTemp( num_frames * sizeof(*desc.frames) ))) return FALSE;
    desc.flags = desc32->flags;
    desc.num_steps = desc32->num_steps;
    desc.num_frames = desc32->num_frames;
    desc.delay = desc32->delay;
    desc.frame_seq = UlongToPtr( desc32->frame_seq );
    desc.frame_rates = UlongToPtr( desc32->frame_rates );
    desc.rsrc = UlongToPtr( desc32->rsrc );

    for (i = 0; i < num_frames; i++)
    {
        desc.frames[i].width = frames32[i].width;
        desc.frames[i].height = frames32[i].height;
        desc.frames[i].color = UlongToHandle( frames32[i].color );
        desc.frames[i].alpha = UlongToHandle( frames32[i].alpha );
        desc.frames[i].mask = UlongToHandle( frames32[i].mask );
        desc.frames[i].hotspot = frames32[i].hotspot;
    }

    if (ex)
        return NtUserSetCursorIconDataEx( cursor, unicode_str_32to64( &module, module32 ),
                                          unicode_str_32to64( &res_name, res_name32 ), &desc, dpi );
    return NtUserSetCursorIconData( cursor, unicode_str_32to64( &module, module32 ),
                                    unicode_str_32to64( &res_name, res_name32), &desc );
}

NTSTATUS WINAPI wow64_NtUserSetCursorIconData( UINT *args )
{
    return set_cursor_icon_data( args, FALSE );
}

NTSTATUS WINAPI wow64_NtUserSetCursorPos( UINT *args )
{
    INT x = get_ulong( &args );
    INT y = get_ulong( &args );

    return NtUserSetCursorPos( x, y );
}

NTSTATUS WINAPI wow64_NtUserSetFocus( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserSetFocus( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserSetForegroundWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetForegroundWindow( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetInternalWindowPos( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT cmd = get_ulong( &args );
    RECT *rect = get_ptr( &args );
    POINT *pt = get_ptr( &args );

    NtUserSetInternalWindowPos( hwnd, cmd, rect, pt );
    return 0;
}

NTSTATUS WINAPI wow64_NtUserSetKeyboardState( UINT *args )
{
    BYTE *state = get_ptr( &args );

    return NtUserSetKeyboardState( state );
}

NTSTATUS WINAPI wow64_NtUserSetLayeredWindowAttributes( UINT *args )
{
    HWND hwnd = get_handle( &args );
    COLORREF key = get_ulong( &args );
    BYTE alpha = get_ulong( &args );
    DWORD flags = get_ulong( &args );

    return NtUserSetLayeredWindowAttributes( hwnd, key, alpha, flags );
}

NTSTATUS WINAPI wow64_NtUserSetMenu( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HMENU menu = get_handle( &args );
    ULONG arg3 = get_ulong( &args );

    return (NtUserSetMenu)( hwnd, menu, arg3 );
}

NTSTATUS WINAPI wow64_NtUserSetMenuContextHelpId( UINT *args )
{
    HMENU menu = get_handle( &args );
    DWORD id = get_ulong( &args );

    return NtUserSetMenuContextHelpId( menu, id );
}

NTSTATUS WINAPI wow64_NtUserSetMenuDefaultItem( UINT *args )
{
    HMENU handle = get_handle( &args );
    UINT item = get_ulong( &args );
    UINT bypos = get_ulong( &args );

    return NtUserSetMenuDefaultItem( handle, item, bypos );
}

NTSTATUS WINAPI wow64_NtUserSetObjectInformation( UINT *args )
{
    HANDLE handle = get_handle( &args );
    INT index = get_ulong( &args );
    void *info = get_ptr( &args );
    DWORD len = get_ulong( &args );

    return NtUserSetObjectInformation( handle, index, info, len );
}

NTSTATUS WINAPI wow64_NtUserSetParent( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HWND parent = get_handle( &args );

    return HandleToUlong( NtUserSetParent( hwnd, parent ));
}

NTSTATUS WINAPI wow64_NtUserSetProcessDefaultLayout( UINT *args )
{
    UINT layout = get_ulong( &args );

    return NtUserSetProcessDefaultLayout( layout );
}

NTSTATUS WINAPI wow64_NtUserSetProcessDpiAwarenessContext( UINT *args )
{
    ULONG awareness = get_ulong( &args );
    ULONG unknown = get_ulong( &args );

    return NtUserSetProcessDpiAwarenessContext( awareness, unknown );
}

NTSTATUS WINAPI wow64_NtUserSetProcessWindowStation( UINT *args )
{
    HWINSTA handle = get_handle( &args );

    return NtUserSetProcessWindowStation( handle );
}

NTSTATUS WINAPI wow64_NtUserSetProgmanWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserSetProgmanWindow( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserSetProp( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const WCHAR *str = get_ptr( &args );
    HANDLE handle = get_handle( &args );

    return NtUserSetProp( hwnd, str, handle );
}

NTSTATUS WINAPI wow64_NtUserSetScrollInfo( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT bar = get_ulong( &args );
    const SCROLLINFO *info = get_ptr( &args );
    BOOL redraw = get_ulong( &args );

    return NtUserSetScrollInfo( hwnd, bar, info, redraw );
}

NTSTATUS WINAPI wow64_NtUserSetShellWindowEx( UINT *args )
{
    HWND shell = get_handle( &args );
    HWND list_view = get_handle( &args );

    return NtUserSetShellWindowEx( shell, list_view );
}

NTSTATUS WINAPI wow64_NtUserSetSysColors( UINT *args )
{
    INT count = get_ulong( &args );
    const INT *colors = get_ptr( &args );
    const COLORREF *values = get_ptr( &args );
    ULONG arg4 = get_ulong( &args );

    return NtUserSetSysColors( count, colors, values, arg4 );
}

NTSTATUS WINAPI wow64_NtUserSetSystemMenu( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HMENU menu = get_handle( &args );

    return NtUserSetSystemMenu( hwnd, menu );
}

NTSTATUS WINAPI wow64_NtUserSetSystemTimer( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT_PTR id = get_ulong( &args );
    UINT timeout = get_ulong( &args );

    return NtUserSetSystemTimer( hwnd, id, timeout );
}

NTSTATUS WINAPI wow64_NtUserSetTaskmanWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetTaskmanWindow( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetThreadDesktop( UINT *args )
{
    HDESK handle = get_handle( &args );

    return NtUserSetThreadDesktop( handle );
}

NTSTATUS WINAPI wow64_NtUserSetTimer( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT_PTR id = get_ulong( &args );
    UINT timeout = get_ulong( &args );
    TIMERPROC proc = get_ptr( &args );
    ULONG tolerance = get_ulong( &args );

    return NtUserSetTimer( hwnd, id, timeout, proc, tolerance );
}

NTSTATUS WINAPI wow64_NtUserSetWinEventHook( UINT *args )
{
    DWORD event_min = get_ulong( &args );
    DWORD event_max = get_ulong( &args );
    HMODULE inst = get_ptr( &args );
    UNICODE_STRING32 *module32 = get_ptr( &args );
    WINEVENTPROC proc = get_ptr(&args );
    DWORD pid = get_ulong( &args );
    DWORD tid = get_ulong( &args );
    DWORD flags = get_ulong( &args );
    UNICODE_STRING module;
    HWINEVENTHOOK ret;

    ret = NtUserSetWinEventHook( event_min, event_max, inst,
                                 unicode_str_32to64( &module, module32 ),
                                 proc, pid, tid, flags );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserSetWindowContextHelpId( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD id = get_ulong( &args );

    return NtUserSetWindowContextHelpId( hwnd, id );
}

NTSTATUS WINAPI wow64_NtUserSetWindowLong( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT offset = get_ulong( &args );
    LONG newval = get_ulong( &args );
    BOOL ansi = get_ulong( &args );

    switch (offset)
    {
    case GWLP_HINSTANCE:
    case GWLP_WNDPROC:
        return NtUserSetWindowLongPtr( hwnd, offset, (ULONG)newval, ansi );
    }

    return NtUserSetWindowLong( hwnd, offset, newval, ansi );
}

NTSTATUS WINAPI wow64_NtUserSetWindowLongPtr( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT offset = get_ulong( &args );
    LONG_PTR newval = get_ulong( &args );
    BOOL ansi = get_ulong( &args );

    return NtUserSetWindowLongPtr( hwnd, offset, newval, ansi );
}

NTSTATUS WINAPI wow64_NtUserSetWindowPlacement( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const WINDOWPLACEMENT *wpl = get_ptr( &args );

    return NtUserSetWindowPlacement( hwnd, wpl );
}

NTSTATUS WINAPI wow64_NtUserSetWindowPos( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HWND after = get_handle( &args );
    INT x = get_ulong( &args );
    INT y = get_ulong( &args );
    INT cx = get_ulong( &args );
    INT cy = get_ulong( &args );
    UINT flags = get_ulong( &args );

    return NtUserSetWindowPos( hwnd, after, x, y, cx, cy, flags );
}

NTSTATUS WINAPI wow64_NtUserSetWindowRgn( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN hrgn = get_handle( &args );
    BOOL redraw = get_ulong( &args );

    return NtUserSetWindowRgn( hwnd, hrgn, redraw );
}

NTSTATUS WINAPI wow64_NtUserSetWindowWord( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT offset = get_ulong( &args );
    WORD newval = get_ulong( &args );

    return NtUserSetWindowWord( hwnd, offset, newval );
}

NTSTATUS WINAPI wow64_NtUserSetWindowsHookEx( UINT *args )
{
    HINSTANCE inst = get_ptr( &args );
    UNICODE_STRING32 *module32 = get_ptr( &args );
    DWORD tid = get_ulong( &args );
    INT id = get_ulong( &args );
    HOOKPROC proc = get_ptr( &args );
    BOOL ansi = get_ulong( &args );
    UNICODE_STRING module;
    HHOOK ret;

    ret = NtUserSetWindowsHookEx( inst, unicode_str_32to64( &module, module32 ),
                                  tid, id, proc, ansi );
    return HandleToUlong( ret );
}

NTSTATUS WINAPI wow64_NtUserShowCaret( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserShowCaret( hwnd );
}

NTSTATUS WINAPI wow64_NtUserShowCursor( UINT *args )
{
    BOOL show = get_ulong( &args );

    return NtUserShowCursor( show );
}

NTSTATUS WINAPI wow64_NtUserShowOwnedPopups( UINT *args )
{
    HWND owner = get_handle( &args );
    BOOL show = get_ulong( &args );

    return NtUserShowOwnedPopups( owner, show );
}

NTSTATUS WINAPI wow64_NtUserShowScrollBar( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT bar = get_ulong( &args );
    BOOL show = get_ulong( &args );

    return NtUserShowScrollBar( hwnd, bar, show );
}

NTSTATUS WINAPI wow64_NtUserShowWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT cmd = get_ulong( &args );

    return NtUserShowWindow( hwnd, cmd );
}

NTSTATUS WINAPI wow64_NtUserShowWindowAsync( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT cmd = get_ulong( &args );

    return NtUserShowWindowAsync( hwnd, cmd );
}

NTSTATUS WINAPI wow64_NtUserSwitchDesktop( UINT *args )
{
    HDESK handle = get_handle( &args );
    ULONG arg2 = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );

    return NtUserSwitchDesktop( handle, arg2, arg3 );
}

NTSTATUS WINAPI wow64_NtUserSystemParametersInfo( UINT *args )
{
    UINT action = get_ulong( &args );
    UINT val = get_ulong( &args );
    void *ptr = get_ptr( &args );
    UINT winini = get_ulong( &args );

    switch (action)
    {
    case SPI_GETDEFAULTINPUTLANG:
        if (ptr)
        {
            HKL hkl = 0;

            if (!NtUserSystemParametersInfo( action, val, &hkl, winini )) return FALSE;
            *(ULONG *)ptr = PtrToUlong( hkl );
            return TRUE;
        }
        break;

    case SPI_SETDEFAULTINPUTLANG:
        if (ptr)
        {
            HKL hkl = LongToHandle( *(LONG *)ptr );

            return NtUserSystemParametersInfo( action, val, &hkl, winini );
        }
        break;

    case SPI_GETSERIALKEYS:
        if (ptr)
        {
            struct
            {
                UINT  cbSize;
                DWORD dwFlags;
                ULONG lpszActivePort;
                ULONG lpszPort;
                UINT  iBaudRate;
                UINT  iPortState;
                UINT  iActive;
            } *keys32 = ptr;
            SERIALKEYSW keys;

            if (keys32->cbSize != sizeof(*keys32)) return FALSE;
            keys.cbSize = sizeof(keys);
            if (!NtUserSystemParametersInfo( action, val, &keys, winini )) return FALSE;
            keys32->dwFlags = keys.dwFlags;
            keys32->lpszActivePort = PtrToUlong( keys.lpszActivePort );
            keys32->lpszPort = PtrToUlong( keys.lpszPort );
            keys32->iBaudRate = keys.iBaudRate;
            keys32->iPortState = keys.iPortState;
            keys32->iActive = keys.iActive;
            return TRUE;
        }
        break;

    case SPI_GETSOUNDSENTRY:
        if (ptr)
        {
            struct
            {
                UINT  cbSize;
                DWORD dwFlags;
                DWORD iFSTextEffect;
                DWORD iFSTextEffectMSec;
                DWORD iFSTextEffectColorBits;
                DWORD iFSGrafEffect;
                DWORD iFSGrafEffectMSec;
                DWORD iFSGrafEffectColor;
                DWORD iWindowsEffect;
                DWORD iWindowsEffectMSec;
                ULONG lpszWindowsEffectDLL;
                DWORD iWindowsEffectOrdinal;
            } *entry32 = ptr;
            SOUNDSENTRYW entry;

            if (entry32->cbSize != sizeof(*entry32)) return FALSE;
            entry.cbSize = sizeof(entry);
            if (!NtUserSystemParametersInfo( action, val, &entry, winini )) return FALSE;
            entry32->dwFlags = entry.dwFlags;
            entry32->iFSTextEffect = entry.iFSTextEffect;
            entry32->iFSTextEffectMSec = entry.iFSTextEffectMSec;
            entry32->iFSTextEffectColorBits = entry.iFSTextEffectColorBits;
            entry32->iFSGrafEffect = entry.iFSGrafEffect;
            entry32->iFSGrafEffectMSec = entry.iFSGrafEffectMSec;
            entry32->iFSGrafEffectColor = entry.iFSGrafEffectColor;
            entry32->iWindowsEffect = entry.iWindowsEffect;
            entry32->iWindowsEffectMSec = entry.iWindowsEffectMSec;
            entry32->lpszWindowsEffectDLL = PtrToUlong( entry.lpszWindowsEffectDLL );
            entry32->iWindowsEffectOrdinal = entry.iWindowsEffectOrdinal;
            return TRUE;
        }
        break;

    case SPI_GETHIGHCONTRAST:
        if (ptr)
        {
            struct
            {
                UINT  cbSize;
                DWORD dwFlags;
                ULONG lpszDefaultScheme;
            } *info32 = ptr;
            HIGHCONTRASTW info;

            if (info32->cbSize != sizeof(*info32)) return FALSE;
            info.cbSize = sizeof(info);
            if (!NtUserSystemParametersInfo( action, val, &info, winini )) return FALSE;
            info32->dwFlags = info.dwFlags;
            info32->lpszDefaultScheme = PtrToUlong( info.lpszDefaultScheme );
            return TRUE;
        }
        break;
    }

    return NtUserSystemParametersInfo( action, val, ptr, winini );
}

NTSTATUS WINAPI wow64_NtUserSystemParametersInfoForDpi( UINT *args )
{
    UINT action = get_ulong( &args );
    UINT val = get_ulong( &args );
    void *ptr = get_ptr( &args );
    UINT winini = get_ulong( &args );
    UINT dpi = get_ulong( &args );

    return NtUserSystemParametersInfoForDpi( action, val, ptr, winini, dpi );
}

NTSTATUS WINAPI wow64_NtUserThunkedMenuInfo( UINT *args )
{
    HMENU menu = get_handle( &args );
    MENUINFO32 *info32 = get_ptr( &args );
    MENUINFO info;

    if (info32)
    {
        info.cbSize = sizeof(info);
        info.fMask = info32->fMask;
        info.dwStyle = info32->dwStyle;
        info.cyMax = info32->cyMax;
        info.hbrBack = UlongToHandle( info32->hbrBack );
        info.dwContextHelpID = info32->dwContextHelpID;
        info.dwMenuData = info32->dwMenuData;
    }

    return NtUserThunkedMenuInfo( menu, info32 ? &info : NULL );
}

NTSTATUS WINAPI wow64_NtUserThunkedMenuItemInfo( UINT *args )
{
    HMENU handle = get_handle( &args );
    UINT pos = get_ulong( &args );
    UINT flags = get_ulong( &args );
    UINT method = get_ulong( &args );
    MENUITEMINFOW32 *info32 = get_ptr( &args );
    UNICODE_STRING32 *str32 = get_ptr( &args );
    MENUITEMINFOW info = { sizeof(info) }, *info_ptr;
    UNICODE_STRING str;
    UINT ret;

    if (info32)
    {
        info.cbSize = sizeof(info);
        info.fMask = info32->fMask;
        switch (method)
        {
        case NtUserSetMenuItemInfo:
        case NtUserInsertMenuItem:
            info.fType = info32->fType;
            info.fState = info32->fState;
            info.wID = info32->wID;
            info.hSubMenu = LongToHandle( info32->hSubMenu );
            info.hbmpChecked = UlongToHandle( info32->hbmpChecked );
            info.hbmpUnchecked = UlongToHandle( info32->hbmpUnchecked );
            info.dwItemData = info32->dwItemData;
            info.dwTypeData = UlongToPtr( info32->dwTypeData );
            info.cch = info32->cch;
            info.hbmpItem = UlongToHandle( info32->hbmpItem );
            break;
        case NtUserCheckMenuRadioItem:
            info.cch = info32->cch;
            break;
        case NtUserGetMenuItemInfoA:
        case NtUserGetMenuItemInfoW:
            info.dwTypeData = UlongToPtr( info32->dwTypeData );
            info.cch = info32->cch;
            break;
        }
        info_ptr = &info;
    }
    else info_ptr = NULL;

    ret = NtUserThunkedMenuItemInfo( handle, pos, flags, method, info_ptr,
                                     unicode_str_32to64( &str, str32 ));

    if (info_ptr)
    {
        switch (method)
        {
        case NtUserGetMenuItemInfoA:
        case NtUserGetMenuItemInfoW:
            if (info.fMask & (MIIM_TYPE | MIIM_STRING | MIIM_FTYPE))
                info32->fType = info.fType;
            if (info.fMask & (MIIM_TYPE | MIIM_BITMAP))
                info32->hbmpItem = HandleToUlong( info.hbmpItem );
            if (info.fMask & (MIIM_TYPE | MIIM_STRING))
            {
                info32->dwTypeData = (UINT_PTR)info.dwTypeData;
                info32->cch = info.cch;
            }
            if (info.fMask & MIIM_STATE) info32->fState = info.fState;
            if (info.fMask & MIIM_ID) info32->wID = info.wID;
            info32->hSubMenu = HandleToUlong( info.hSubMenu );
            if (info.fMask & MIIM_CHECKMARKS)
            {
                info32->hbmpChecked = HandleToUlong( info.hbmpChecked );
                info32->hbmpUnchecked = HandleToUlong( info.hbmpUnchecked );
            }
            if (info.fMask & MIIM_DATA) info32->dwItemData = info.dwItemData;
            break;
        }
    }

    return ret;
}

NTSTATUS WINAPI wow64_NtUserToUnicodeEx( UINT *args )
{
    UINT virt = get_ulong( &args );
    UINT scan = get_ulong( &args );
    const BYTE *state = get_ptr( &args );
    WCHAR *str = get_ptr( &args );
    int size = get_ulong( &args );
    UINT flags = get_ulong( &args );
    HKL layout = get_handle( &args );

    return NtUserToUnicodeEx( virt, scan, state, str, size, flags, layout );
}

NTSTATUS WINAPI wow64_NtUserTrackMouseEvent( UINT *args )
{
    struct
    {
        DWORD  cbSize;
        DWORD  dwFlags;
        UINT32 hwndTrack;
        DWORD  dwHoverTime;
    } *info32 = get_ptr( &args );
    TRACKMOUSEEVENT info;
    BOOL ret;

    if (info32->cbSize != sizeof(*info32))
    {
        set_last_error32( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    info.cbSize      = sizeof(info);
    info.dwFlags     = info32->dwFlags;
    info.hwndTrack   = LongToHandle( info32->hwndTrack );
    info.dwHoverTime = info32->dwHoverTime;
    ret = NtUserTrackMouseEvent( &info );
    info32->dwFlags     = info.dwFlags;
    info32->hwndTrack   = HandleToUlong( info.hwndTrack );
    info32->dwHoverTime = info.dwHoverTime;
    return ret;
}

NTSTATUS WINAPI wow64_NtUserTrackPopupMenuEx( UINT *args )
{
    HMENU handle = get_handle( &args );
    UINT flags = get_ulong( &args );
    int x = get_ulong( &args );
    int y = get_ulong( &args );
    HWND hwnd = get_handle( &args );
    TPMPARAMS *params = get_ptr( &args );

    return NtUserTrackPopupMenuEx( handle, flags, x, y, hwnd, params );
}

NTSTATUS WINAPI wow64_NtUserTranslateAccelerator( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HACCEL accel = get_handle( &args );
    MSG32 *msg32 = get_ptr( &args );

    MSG msg;

    return NtUserTranslateAccelerator( hwnd, accel, msg_32to64( &msg, msg32 ));
}

NTSTATUS WINAPI wow64_NtUserTranslateMessage( UINT *args )
{
    const MSG32 *msg32 = get_ptr( &args );
    UINT flags = get_ulong( &args );
    MSG msg;

    return NtUserTranslateMessage( msg_32to64( &msg, msg32 ), flags );
}

NTSTATUS WINAPI wow64_NtUserUnhookWinEvent( UINT *args )
{
    HWINEVENTHOOK handle = get_handle( &args );

    return NtUserUnhookWinEvent( handle );
}

NTSTATUS WINAPI wow64_NtUserUnhookWindowsHook( UINT *args )
{
    INT id = get_ulong( &args );
    HOOKPROC proc = get_ptr( &args );

    return NtUserUnhookWindowsHook( id, proc );
}

NTSTATUS WINAPI wow64_NtUserUnhookWindowsHookEx( UINT *args )
{
    HHOOK handle = get_handle( &args );

    return NtUserUnhookWindowsHookEx( handle );
}

NTSTATUS WINAPI wow64_NtUserUnregisterClass( UINT *args )
{
    UNICODE_STRING32 *name32 = get_ptr( &args );
    HINSTANCE instance = get_ptr( &args );
    struct client_menu_name32 *menu_name32 = get_ptr( &args );

    UNICODE_STRING name;
    struct client_menu_name menu_name;
    BOOL ret;

    ret = NtUserUnregisterClass( unicode_str_32to64( &name, name32 ), instance, &menu_name );
    if (ret) client_menu_name_64to32( &menu_name, menu_name32 );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserUnregisterHotKey( UINT *args )
{
    HWND hwnd = get_handle( &args );
    int id = get_ulong( &args );

    return NtUserUnregisterHotKey( hwnd, id );
}

NTSTATUS WINAPI wow64_NtUserUpdateInputContext( UINT *args )
{
    HIMC handle = get_handle( &args );
    UINT attr = get_ulong( &args );
    UINT_PTR value = get_ulong( &args );

    return NtUserUpdateInputContext( handle, attr, value );
}

NTSTATUS WINAPI wow64_NtUserUpdateLayeredWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HDC hdc_dst = get_handle( &args );
    const POINT *pts_dst = get_ptr( &args );
    const SIZE *size = get_ptr( &args );
    HDC hdc_src = get_handle( &args );
    const POINT *pts_src = get_ptr( &args );
    COLORREF key = get_ulong( &args );
    const BLENDFUNCTION *blend = get_ptr( &args );
    DWORD flags = get_ulong( &args );
    const RECT *dirty = get_ptr( &args );

    return NtUserUpdateLayeredWindow( hwnd, hdc_dst, pts_dst, size, hdc_src, pts_src,
                                      key, blend, flags, dirty );
}

NTSTATUS WINAPI wow64_NtUserValidateRect( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const RECT *rect = get_ptr( &args );

    return NtUserValidateRect( hwnd, rect );
}

NTSTATUS WINAPI wow64_NtUserValidateRgn( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN hrgn = get_handle( &args );

    return NtUserValidateRgn( hwnd, hrgn );
}

NTSTATUS WINAPI wow64_NtUserVkKeyScanEx( UINT *args )
{
    WCHAR chr = get_ulong( &args );
    HKL layout = get_handle( &args );
    ULONG arg3 = get_ulong( &args );

    return (NtUserVkKeyScanEx)( chr, layout, arg3 );
}

NTSTATUS WINAPI wow64_NtUserWaitForInputIdle( UINT *args )
{
    HANDLE process = get_handle( &args );
    DWORD timeout = get_ulong( &args );
    BOOL wow = get_ulong( &args );

    return NtUserWaitForInputIdle( process, timeout, wow );
}

NTSTATUS WINAPI wow64_NtUserWaitMessage( UINT *args )
{
    return NtUserWaitMessage();
}

NTSTATUS WINAPI wow64_NtUserWindowFromDC( UINT *args )
{
    HDC hdc = get_handle( &args );

    return HandleToUlong( NtUserWindowFromDC( hdc ));
}

NTSTATUS WINAPI wow64_NtUserWindowFromPoint( UINT *args )
{
    LONG x = get_ulong( &args );
    LONG y = get_ulong( &args );

    return HandleToUlong( NtUserWindowFromPoint( x, y ));
}

NTSTATUS WINAPI wow64_NtUserDisplayConfigGetDeviceInfo( UINT *args )
{
    DISPLAYCONFIG_DEVICE_INFO_HEADER *packet = get_ptr( &args );

    return NtUserDisplayConfigGetDeviceInfo( packet );
}

typedef struct
{
    WINDOW_ACTION_KINDS kinds;
    WINDOW_ACTION_MODIFIERS modifiers;
    BOOL visible;
    POINT position;
    SIZE size;
    ULONG insertAfter;
    WINDOW_PLACEMENT_STATE placementState;
    RECT normalRect;
    RECT workArea;
    UINT dpi;
    POINT pointOnMonitor;
    UINT monitorTopologyId;
} WINDOW_ACTION32;

typedef struct
{
    UINT cbSize;
    DWORD dwFlags;
    DWORD dwID;
    ULONG hwndTarget;
    POINTS ptsLocation;
    DWORD dwInstanceID;
    DWORD dwSequenceID;
    ULONGLONG ullArguments;
    UINT cbExtraArgs;
} GESTUREINFO32;

typedef struct
{
    DWORD displayOrientation;
    ULONG device;
    POINTER_DEVICE_TYPE pointerDeviceType;
    ULONG monitor;
    ULONG startingCursorId;
    USHORT maxActiveContacts;
    WCHAR productString[POINTER_DEVICE_PRODUCT_STRING_MAX];
} POINTER_DEVICE_INFO32;

typedef struct
{
    LONG x;
    LONG y;
    ULONG hSource;
    DWORD dwID;
    DWORD dwFlags;
    DWORD dwMask;
    DWORD dwTime;
    ULONG dwExtraInfo;
    DWORD cxContact;
    DWORD cyContact;
} TOUCHINPUT32;

typedef struct
{
    POINTER_INPUT_TYPE type;
    union
    {
        POINTER_INFO32 pointerInfo;
        POINTER_TOUCH_INFO32 touchInfo;
        POINTER_PEN_INFO32 penInfo;
    };
} POINTER_TYPE_INFO32;

typedef struct
{
    POINTER_INPUT_TYPE pointerType;
    ULONG maxCount;
    POINTER_FEEDBACK_MODE feedbackMode;
    ULONG hMonitor;
    ULONG deviceWidth;
    ULONG deviceHeight;
    SYNTHETIC_DEVICE_CREATION_OPTIONS options;
} SYNTHETIC_DEVICE_CREATION_PARAMS32;

static void pointer_info_32to64( POINTER_INFO *info, const POINTER_INFO32 *info32 )
{
    info->pointerType = info32->pointerType;
    info->pointerId = info32->pointerId;
    info->frameId = info32->frameId;
    info->pointerFlags = info32->pointerFlags;
    info->sourceDevice = LongToHandle( info32->sourceDevice );
    info->hwndTarget = LongToHandle( info32->hwndTarget );
    info->ptPixelLocation = info32->ptPixelLocation;
    info->ptHimetricLocation = info32->ptHimetricLocation;
    info->ptPixelLocationRaw = info32->ptPixelLocationRaw;
    info->ptHimetricLocationRaw = info32->ptHimetricLocationRaw;
    info->dwTime = info32->dwTime;
    info->historyCount = info32->historyCount;
    info->InputData = info32->InputData;
    info->dwKeyStates = info32->dwKeyStates;
    info->PerformanceCount = info32->PerformanceCount;
    info->ButtonChangeType = info32->ButtonChangeType;
}

static void touch_info_32to64( POINTER_TOUCH_INFO *contact, const POINTER_TOUCH_INFO32 *contact32 )
{
    pointer_info_32to64( &contact->pointerInfo, &contact32->pointerInfo );
    contact->touchFlags = contact32->touchFlags;
    contact->touchMask = contact32->touchMask;
    contact->rcContact = contact32->rcContact;
    contact->rcContactRaw = contact32->rcContactRaw;
    contact->orientation = contact32->orientation;
    contact->pressure = contact32->pressure;
}

NTSTATUS WINAPI wow64_NtUserApplyWindowAction( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const WINDOW_ACTION32 *action32 = get_ptr( &args );
    WINDOW_ACTION action;

    if (!action32) return NtUserApplyWindowAction( hwnd, NULL );
    action.kinds = action32->kinds;
    action.modifiers = action32->modifiers;
    action.visible = action32->visible;
    action.position = action32->position;
    action.size = action32->size;
    action.insertAfter = LongToHandle( action32->insertAfter );
    action.placementState = action32->placementState;
    action.normalRect = action32->normalRect;
    action.workArea = action32->workArea;
    action.dpi = action32->dpi;
    action.pointOnMonitor = action32->pointOnMonitor;
    action.monitorTopologyId = action32->monitorTopologyId;
    return NtUserApplyWindowAction( hwnd, &action );
}

NTSTATUS WINAPI wow64_NtUserGetComboBoxInfo( UINT *args )
{
    HWND hwnd = get_handle( &args );
    COMBOBOXINFO32 *info32 = get_ptr( &args );
    COMBOBOXINFO info;

    if (!info32) return NtUserGetComboBoxInfo( hwnd, NULL );
    info.cbSize = info32->cbSize == sizeof(*info32) ? sizeof(info) : 0;
    if (!NtUserGetComboBoxInfo( hwnd, &info )) return FALSE;
    info32->rcItem = info.rcItem;
    info32->rcButton = info.rcButton;
    info32->stateButton = info.stateButton;
    info32->hwndCombo = HandleToUlong( info.hwndCombo );
    info32->hwndItem = HandleToUlong( info.hwndItem );
    info32->hwndList = HandleToUlong( info.hwndList );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetGestureInfo( UINT *args )
{
    HGESTUREINFO handle = get_handle( &args );
    GESTUREINFO32 *info32 = get_ptr( &args );
    GESTUREINFO info;

    if (!info32) return NtUserGetGestureInfo( handle, NULL );
    info.cbSize = info32->cbSize == sizeof(*info32) ? sizeof(info) : 0;
    if (!NtUserGetGestureInfo( handle, &info )) return FALSE;
    info32->dwFlags = info.dwFlags;
    info32->dwID = info.dwID;
    info32->hwndTarget = HandleToUlong( info.hwndTarget );
    info32->ptsLocation = info.ptsLocation;
    info32->dwInstanceID = info.dwInstanceID;
    info32->dwSequenceID = info.dwSequenceID;
    info32->ullArguments = info.ullArguments;
    info32->cbExtraArgs = info.cbExtraArgs;
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetImeHotKey( UINT *args )
{
    DWORD id = get_ulong( &args );
    UINT *modifiers = get_ptr( &args );
    UINT *vkey = get_ptr( &args );
    ULONG *hkl32 = get_ptr( &args );
    HKL hkl;

    if (!NtUserGetImeHotKey( id, modifiers, vkey, hkl32 ? &hkl : NULL )) return FALSE;
    if (hkl32) *hkl32 = HandleToUlong( hkl );
    return TRUE;
}

static void pointer_device_info_64to32( POINTER_DEVICE_INFO32 *info32, const POINTER_DEVICE_INFO *info )
{
    info32->displayOrientation = info->displayOrientation;
    info32->device = HandleToUlong( info->device );
    info32->pointerDeviceType = info->pointerDeviceType;
    info32->monitor = HandleToUlong( info->monitor );
    info32->startingCursorId = info->startingCursorId;
    info32->maxActiveContacts = info->maxActiveContacts;
    memcpy( info32->productString, info->productString, sizeof(info32->productString) );
}

NTSTATUS WINAPI wow64_NtUserGetPointerDevice( UINT *args )
{
    HANDLE device = get_handle( &args );
    POINTER_DEVICE_INFO32 *info32 = get_ptr( &args );
    POINTER_DEVICE_INFO info;

    if (!info32) return NtUserGetPointerDevice( device, NULL );
    if (!NtUserGetPointerDevice( device, &info )) return FALSE;
    pointer_device_info_64to32( info32, &info );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetPointerDevices( UINT *args )
{
    UINT32 *count = get_ptr( &args );
    POINTER_DEVICE_INFO32 *devices32 = get_ptr( &args );
    POINTER_DEVICE_INFO *devices = NULL;
    UINT32 i;

    if (!count || !devices32) return NtUserGetPointerDevices( count, NULL );
    if (*count && !(devices = Wow64AllocateTemp( (SIZE_T)*count * sizeof(*devices) ))) return FALSE;
    if (!NtUserGetPointerDevices( count, devices )) return FALSE;
    for (i = 0; i < *count; i++) pointer_device_info_64to32( &devices32[i], &devices[i] );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserGetTouchInputInfo( UINT *args )
{
    HTOUCHINPUT handle = get_handle( &args );
    UINT count = get_ulong( &args );
    TOUCHINPUT32 *inputs32 = get_ptr( &args );
    INT size = get_ulong( &args );
    TOUCHINPUT *inputs = NULL;
    UINT i;

    if (size != sizeof(*inputs32) || !inputs32 || !count)
        return NtUserGetTouchInputInfo( handle, count, NULL, size == sizeof(*inputs32) ? sizeof(*inputs) : size );
    if (!(inputs = Wow64AllocateTemp( (SIZE_T)count * sizeof(*inputs) ))) return FALSE;
    if (!NtUserGetTouchInputInfo( handle, count, inputs, sizeof(*inputs) )) return FALSE;
    for (i = 0; i < count; i++)
    {
        inputs32[i].x = inputs[i].x;
        inputs32[i].y = inputs[i].y;
        inputs32[i].hSource = HandleToUlong( inputs[i].hSource );
        inputs32[i].dwID = inputs[i].dwID;
        inputs32[i].dwFlags = inputs[i].dwFlags;
        inputs32[i].dwMask = inputs[i].dwMask;
        inputs32[i].dwTime = inputs[i].dwTime;
        inputs32[i].dwExtraInfo = (ULONG)inputs[i].dwExtraInfo;
        inputs32[i].cxContact = inputs[i].cxContact;
        inputs32[i].cyContact = inputs[i].cyContact;
    }
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserInjectTouchInput( UINT *args )
{
    UINT32 count = get_ulong( &args );
    const POINTER_TOUCH_INFO32 *contacts32 = get_ptr( &args );
    POINTER_TOUCH_INFO *contacts;
    UINT32 i;

    if (!contacts32 || !count || count > MAX_TOUCH_COUNT) return NtUserInjectTouchInput( count, NULL );
    if (!(contacts = Wow64AllocateTemp( (SIZE_T)count * sizeof(*contacts) ))) return FALSE;
    for (i = 0; i < count; i++) touch_info_32to64( &contacts[i], &contacts32[i] );
    return NtUserInjectTouchInput( count, contacts );
}

NTSTATUS WINAPI wow64_NtUserAllowSetForegroundWindow( UINT *args )
{
    DWORD processId = get_ulong( &args );

    return NtUserAllowSetForegroundWindow( processId );
}

NTSTATUS WINAPI wow64_NtUserBlockInput( UINT *args )
{
    BOOL block = get_ulong( &args );

    return NtUserBlockInput( block );
}

NTSTATUS WINAPI wow64_NtUserBroadcastImeShowStatusChange( UINT *args )
{
    HWND imeWindow = get_handle( &args );
    BOOL show = get_ulong( &args );

    return NtUserBroadcastImeShowStatusChange( imeWindow, show );
}

NTSTATUS WINAPI wow64_NtUserCalculatePopupWindowPosition( UINT *args )
{
  const POINT *userAnchor = get_ptr( &args );
  const SIZE *userSize = get_ptr( &args );
    UINT flags = get_ulong( &args );
  RECT *userExclude = get_ptr( &args );
  RECT *userPosition = get_ptr( &args );

    return NtUserCalculatePopupWindowPosition( userAnchor, userSize, flags, userExclude, userPosition );
}

NTSTATUS WINAPI wow64_NtUserChangeWindowMessageFilter( UINT *args )
{
    UINT message = get_ulong( &args );
    DWORD flag = get_ulong( &args );

    return NtUserChangeWindowMessageFilter( message, flag );
}

NTSTATUS WINAPI wow64_NtUserChangeWindowMessageFilterEx( UINT *args )
{
    HWND handle = get_handle( &args );
    UINT message = get_ulong( &args );
    DWORD action = get_ulong( &args );
  PCHANGEFILTERSTRUCT userChange = get_ptr( &args );

    return NtUserChangeWindowMessageFilterEx( handle, message, action, userChange );
}

NTSTATUS WINAPI wow64_NtUserConvertToInterceptWindow( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserConvertToInterceptWindow( handle );
}

NTSTATUS WINAPI wow64_NtUserCreateEmptyCursorObject( UINT *args )
{
    BOOL isIcon = get_ulong( &args );

    return HandleToUlong( NtUserCreateEmptyCursorObject( isIcon ) );
}

NTSTATUS WINAPI wow64_NtUserCreateSystemThreads( UINT *args )
{
    return NtUserCreateSystemThreads();
}

NTSTATUS WINAPI wow64_NtUserDeregisterShellHookWindow( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserDeregisterShellHookWindow( handle );
}

NTSTATUS WINAPI wow64_NtUserDisableProcessWindowsGhosting( UINT *args )
{
    return NtUserDisableProcessWindowsGhosting();
}

NTSTATUS WINAPI wow64_NtUserDiscardPointerFrameMessages( UINT *args )
{
    UINT32 pointerId = get_ulong( &args );

    return NtUserDiscardPointerFrameMessages( pointerId );
}

NTSTATUS WINAPI wow64_NtUserDisplayConfigSetDeviceInfo( UINT *args )
{
  DISPLAYCONFIG_DEVICE_INFO_HEADER *userPacket = get_ptr( &args );

    return NtUserDisplayConfigSetDeviceInfo( userPacket );
}

NTSTATUS WINAPI wow64_NtUserDrawAnimatedRects( UINT *args )
{
    HWND handle = get_handle( &args );
    INT animation = get_ulong( &args );
  const RECT *from = get_ptr( &args );
  const RECT *to = get_ptr( &args );

    return NtUserDrawAnimatedRects( handle, animation, from, to );
}

NTSTATUS WINAPI wow64_NtUserDrawCaption( UINT *args )
{
    HWND handle = get_handle( &args );
    HDC dc = get_handle( &args );
  const RECT *userRect = get_ptr( &args );
    UINT flags = get_ulong( &args );

    return NtUserDrawCaption( handle, dc, userRect, flags );
}

NTSTATUS WINAPI wow64_NtUserEnableChildWindowDpiMessage( UINT *args )
{
    HWND handle = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableChildWindowDpiMessage( handle, enable );
}

NTSTATUS WINAPI wow64_NtUserEnableNonClientDpiScaling( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserEnableNonClientDpiScaling( handle );
}

NTSTATUS WINAPI wow64_NtUserEnterMoveSizeLoop( UINT *args )
{
    HWND handle = get_handle( &args );
    LONG x = get_ulong( &args );
    LONG y = get_ulong( &args );
    MOVESIZE_OPERATION operation = get_ulong( &args );

    return NtUserEnterMoveSizeLoop( handle, x, y, operation );
}

NTSTATUS WINAPI wow64_NtUserGetAltTabInfo( UINT *args )
{
    HWND handle = get_handle( &args );
    INT item = get_ulong( &args );
  PALTTABINFO userInfo = get_ptr( &args );
  LPWSTR userText = get_ptr( &args );
    UINT textLength = get_ulong( &args );
    BOOL ansi = get_ulong( &args );

    return NtUserGetAltTabInfo( handle, item, userInfo, userText, textLength, ansi );
}

NTSTATUS WINAPI wow64_NtUserGetAutoRotationState( UINT *args )
{
  PAR_STATE userState = get_ptr( &args );

    return NtUserGetAutoRotationState( userState );
}

NTSTATUS WINAPI wow64_NtUserGetCIMSSM( UINT *args )
{
  INPUT_MESSAGE_SOURCE *userSource = get_ptr( &args );

    return NtUserGetCIMSSM( userSource );
}

NTSTATUS WINAPI wow64_NtUserGetClipboardMetadata( UINT *args )
{
    UINT formatId = get_ulong( &args );
  PGETCLIPBMETADATA metadata = get_ptr( &args );

    return NtUserGetClipboardMetadata( formatId, metadata );
}

NTSTATUS WINAPI wow64_NtUserGetDisplayAutoRotationPreferences( UINT *args )
{
  ORIENTATION_PREFERENCE *userOrientation = get_ptr( &args );

    return NtUserGetDisplayAutoRotationPreferences( userOrientation );
}

NTSTATUS WINAPI wow64_NtUserGetDisplayAutoRotationPreferencesByProcessId( UINT *args )
{
    DWORD processId = get_ulong( &args );
  ORIENTATION_PREFERENCE *userOrientation = get_ptr( &args );
  BOOL *userRotated = get_ptr( &args );

    return NtUserGetDisplayAutoRotationPreferencesByProcessId( processId, userOrientation, userRotated );
}

NTSTATUS WINAPI wow64_NtUserGetGestureConfig( UINT *args )
{
    HWND handle = get_handle( &args );
    DWORD reserved = get_ulong( &args );
    DWORD flags = get_ulong( &args );
  PUINT userCount = get_ptr( &args );
  PGESTURECONFIG userConfigs = get_ptr( &args );
    UINT size = get_ulong( &args );

    return NtUserGetGestureConfig( handle, reserved, flags, userCount, userConfigs, size );
}

NTSTATUS WINAPI wow64_NtUserGetGestureExtArgs( UINT *args )
{
    HGESTUREINFO gestureInfo = get_handle( &args );
    UINT size = get_ulong( &args );
  PBYTE arguments = get_ptr( &args );

    return NtUserGetGestureExtArgs( gestureInfo, size, arguments );
}

NTSTATUS WINAPI wow64_NtUserGetGuiResources( UINT *args )
{
    HANDLE processHandle = get_handle( &args );
    DWORD flags = get_ulong( &args );

    return NtUserGetGuiResources( processHandle, flags );
}

NTSTATUS WINAPI wow64_NtUserGetIMEShowStatus( UINT *args )
{
    return NtUserGetIMEShowStatus();
}

NTSTATUS WINAPI wow64_NtUserGetKeyboardType( UINT *args )
{
    INT typeFlag = get_ulong( &args );

    return NtUserGetKeyboardType( typeFlag );
}

NTSTATUS WINAPI wow64_NtUserGetListBoxInfo( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserGetListBoxInfo( handle );
}

NTSTATUS WINAPI wow64_NtUserGetMessagePos( UINT *args )
{
    return NtUserGetMessagePos();
}

NTSTATUS WINAPI wow64_NtUserGetPointerCursorId( UINT *args )
{
    UINT32 pointerId = get_ulong( &args );
  UINT32 *userCursorId = get_ptr( &args );

    return NtUserGetPointerCursorId( pointerId, userCursorId );
}

NTSTATUS WINAPI wow64_NtUserGetPointerDeviceCursors( UINT *args )
{
    HANDLE device = get_handle( &args );
  UINT32 *userCount = get_ptr( &args );
  POINTER_DEVICE_CURSOR_INFO *userCursors = get_ptr( &args );

    return NtUserGetPointerDeviceCursors( device, userCount, userCursors );
}

NTSTATUS WINAPI wow64_NtUserGetPointerDeviceProperties( UINT *args )
{
    HANDLE device = get_handle( &args );
  UINT32 *userCount = get_ptr( &args );
  POINTER_DEVICE_PROPERTY *userProperties = get_ptr( &args );

    return NtUserGetPointerDeviceProperties( device, userCount, userProperties );
}

NTSTATUS WINAPI wow64_NtUserGetPointerDeviceRects( UINT *args )
{
    HANDLE device = get_handle( &args );
  RECT *userDeviceRect = get_ptr( &args );
  RECT *userDisplayRect = get_ptr( &args );

    return NtUserGetPointerDeviceRects( device, userDeviceRect, userDisplayRect );
}

NTSTATUS WINAPI wow64_NtUserGetPointerInputTransform( UINT *args )
{
    UINT32 pointerId = get_ulong( &args );
    UINT32 historyCount = get_ulong( &args );
  INPUT_TRANSFORM *userTransforms = get_ptr( &args );

    return NtUserGetPointerInputTransform( pointerId, historyCount, userTransforms );
}

NTSTATUS WINAPI wow64_NtUserGetPointerType( UINT *args )
{
    UINT32 pointerId = get_ulong( &args );
  POINTER_INPUT_TYPE *userType = get_ptr( &args );

    return NtUserGetPointerType( pointerId, userType );
}

NTSTATUS WINAPI wow64_NtUserGetRawPointerDeviceData( UINT *args )
{
    UINT32 pointerId = get_ulong( &args );
    UINT32 historyCount = get_ulong( &args );
    UINT32 propertyCount = get_ulong( &args );
  POINTER_DEVICE_PROPERTY *userProperties = get_ptr( &args );
  LONG *userValues = get_ptr( &args );

    return NtUserGetRawPointerDeviceData( pointerId, historyCount, propertyCount, userProperties, userValues );
}

NTSTATUS WINAPI wow64_NtUserGetUnpredictedMessagePos( UINT *args )
{
    return NtUserGetUnpredictedMessagePos();
}

NTSTATUS WINAPI wow64_NtUserGetWindowFeedbackSetting( UINT *args )
{
    HWND handle = get_handle( &args );
    FEEDBACK_TYPE feedback = get_ulong( &args );
    DWORD flags = get_ulong( &args );
  UINT32 *userSize = get_ptr( &args );
  VOID *userConfiguration = get_ptr( &args );

    return NtUserGetWindowFeedbackSetting( handle, feedback, flags, userSize, userConfiguration );
}

NTSTATUS WINAPI wow64_NtUserGetWindowThreadProcessId( UINT *args )
{
    HWND handle = get_handle( &args );
  LPDWORD userProcessId = get_ptr( &args );

    return NtUserGetWindowThreadProcessId( handle, userProcessId );
}

NTSTATUS WINAPI wow64_NtUserGhostWindowFromHungWindow( UINT *args )
{
    HWND hungHandle = get_handle( &args );

    return HandleToUlong( NtUserGhostWindowFromHungWindow( hungHandle ) );
}

NTSTATUS WINAPI wow64_NtUserHungWindowFromGhostWindow( UINT *args )
{
    HWND ghostHandle = get_handle( &args );

    return HandleToUlong( NtUserHungWindowFromGhostWindow( ghostHandle ) );
}

NTSTATUS WINAPI wow64_NtUserImpersonateDdeClientWindow( UINT *args )
{
    HWND clientHandle = get_handle( &args );
    HWND serverHandle = get_handle( &args );

    return NtUserImpersonateDdeClientWindow( clientHandle, serverHandle );
}

NTSTATUS WINAPI wow64_NtUserInitThreadCoreMessagingIocp2( UINT *args )
{
    HWND handle = get_handle( &args );
  DWORD *userFlags = get_ptr( &args );

    return HandleToUlong( NtUserInitThreadCoreMessagingIocp2( handle, userFlags ) );
}

NTSTATUS WINAPI wow64_NtUserInitializeTouchInjection( UINT *args )
{
    UINT32 maxCount = get_ulong( &args );
    DWORD mode = get_ulong( &args );

    return NtUserInitializeTouchInjection( maxCount, mode );
}

NTSTATUS WINAPI wow64_NtUserIsInterceptWindow( UINT *args )
{
    HWND handle = get_handle( &args );
  BOOL *isIntercept = get_ptr( &args );

    return NtUserIsInterceptWindow( handle, isIntercept );
}

NTSTATUS WINAPI wow64_NtUserIsNonClientDpiScalingEnabled( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserIsNonClientDpiScalingEnabled( handle );
}

NTSTATUS WINAPI wow64_NtUserIsTouchWindow( UINT *args )
{
    HWND handle = get_handle( &args );
  PULONG userFlags = get_ptr( &args );

    return NtUserIsTouchWindow( handle, userFlags );
}

NTSTATUS WINAPI wow64_NtUserLockSetForegroundWindow( UINT *args )
{
    UINT lockCode = get_ulong( &args );

    return NtUserLockSetForegroundWindow( lockCode );
}

NTSTATUS WINAPI wow64_NtUserLogicalToPhysicalDpiPointForWindow( UINT *args )
{
    HWND window = get_handle( &args );
  POINT *point = get_ptr( &args );

    return NtUserLogicalToPhysicalDpiPointForWindow( window, point );
}

NTSTATUS WINAPI wow64_NtUserLogicalToPhysicalPoint( UINT *args )
{
    HWND window = get_handle( &args );
  POINT *point = get_ptr( &args );

    return NtUserLogicalToPhysicalPoint( window, point );
}

NTSTATUS WINAPI wow64_NtUserModifyWindowTouchCapability( UINT *args )
{
    HWND handle = get_handle( &args );
    ULONG set = get_ulong( &args );
    ULONG clear = get_ulong( &args );

    return NtUserModifyWindowTouchCapability( handle, set, clear );
}

NTSTATUS WINAPI wow64_NtUserPaintDesktop( UINT *args )
{
    HDC dc = get_handle( &args );

    return NtUserPaintDesktop( dc );
}

NTSTATUS WINAPI wow64_NtUserPhysicalToLogicalDpiPointForWindow( UINT *args )
{
    HWND window = get_handle( &args );
  POINT *point = get_ptr( &args );

    return NtUserPhysicalToLogicalDpiPointForWindow( window, point );
}

NTSTATUS WINAPI wow64_NtUserPhysicalToLogicalPoint( UINT *args )
{
    HWND window = get_handle( &args );
  POINT *point = get_ptr( &args );

    return NtUserPhysicalToLogicalPoint( window, point );
}

NTSTATUS WINAPI wow64_NtUserProcessConnect( UINT *args )
{
    HANDLE process = get_handle( &args );
  void *info = get_ptr( &args );
    ULONG size = get_ulong( &args );

    return NtUserProcessConnect( process, info, size );
}

NTSTATUS WINAPI wow64_NtUserRegisterCloakedNotification( UINT *args )
{
    HWND handle = get_handle( &args );
    BOOL reg = get_ulong( &args );

    return NtUserRegisterCloakedNotification( handle, reg );
}

NTSTATUS WINAPI wow64_NtUserRegisterForTooltipDismissNotification( UINT *args )
{
    HWND handle = get_handle( &args );
    TOOLTIP_DISMISS_FLAGS flags = get_ulong( &args );

    return NtUserRegisterForTooltipDismissNotification( handle, flags );
}

NTSTATUS WINAPI wow64_NtUserRegisterGhostWindow( UINT *args )
{
    HWND ghostHandle = get_handle( &args );
    HWND hungHandle = get_handle( &args );

    return NtUserRegisterGhostWindow( ghostHandle, hungHandle );
}

NTSTATUS WINAPI wow64_NtUserRegisterLogonProcess( UINT *args )
{
    DWORD processId = get_ulong( &args );
    BOOL secure = get_ulong( &args );

    return NtUserRegisterLogonProcess( processId, secure );
}

NTSTATUS WINAPI wow64_NtUserRegisterPointerDeviceNotifications( UINT *args )
{
    HWND handle = get_handle( &args );
    BOOL notifyRange = get_ulong( &args );

    return NtUserRegisterPointerDeviceNotifications( handle, notifyRange );
}

NTSTATUS WINAPI wow64_NtUserRegisterPointerInputTarget( UINT *args )
{
    HWND handle = get_handle( &args );
    POINTER_INPUT_TYPE type = get_ulong( &args );
    BOOL reg = get_ulong( &args );
    BOOL observe = get_ulong( &args );

    return NtUserRegisterPointerInputTarget( handle, type, reg, observe );
}

NTSTATUS WINAPI wow64_NtUserRegisterServicesProcess( UINT *args )
{
    DWORD processId = get_ulong( &args );

    return NtUserRegisterServicesProcess( processId );
}

NTSTATUS WINAPI wow64_NtUserRegisterShellHookWindow( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserRegisterShellHookWindow( handle );
}

NTSTATUS WINAPI wow64_NtUserRegisterTouchHitTestingWindow( UINT *args )
{
    HWND handle = get_handle( &args );
    ULONG value = get_ulong( &args );

    return NtUserRegisterTouchHitTestingWindow( handle, value );
}

NTSTATUS WINAPI wow64_NtUserRegisterTouchpadCapableWindow( UINT *args )
{
    HWND handle = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserRegisterTouchpadCapableWindow( handle, enable );
}

NTSTATUS WINAPI wow64_NtUserResetDblClk( UINT *args )
{
    return NtUserResetDblClk();
}

NTSTATUS WINAPI wow64_NtUserSetDialogControlDpiChangeBehavior( UINT *args )
{
    HWND handle = get_handle( &args );
    DWORD mask = get_ulong( &args );
    DWORD values = get_ulong( &args );

    return NtUserSetDialogControlDpiChangeBehavior( handle, mask, values );
}

NTSTATUS WINAPI wow64_NtUserSetDisplayAutoRotationPreferences( UINT *args )
{
    ORIENTATION_PREFERENCE orientation = get_ulong( &args );

    return NtUserSetDisplayAutoRotationPreferences( orientation );
}

NTSTATUS WINAPI wow64_NtUserSetDisplayConfig( UINT *args )
{
    UINT32 pathCount = get_ulong( &args );
  DISPLAYCONFIG_PATH_INFO *userPaths = get_ptr( &args );
    UINT32 modeCount = get_ulong( &args );
  DISPLAYCONFIG_MODE_INFO *userModes = get_ptr( &args );
    UINT32 flags = get_ulong( &args );

    return NtUserSetDisplayConfig( pathCount, userPaths, modeCount, userModes, flags );
}

NTSTATUS WINAPI wow64_NtUserSetDoubleClickTime( UINT *args )
{
    UINT interval = get_ulong( &args );

    return NtUserSetDoubleClickTime( interval );
}

NTSTATUS WINAPI wow64_NtUserSetGestureConfig( UINT *args )
{
    HWND handle = get_handle( &args );
    DWORD reserved = get_ulong( &args );
    UINT count = get_ulong( &args );
  const GESTURECONFIG *userConfigs = get_ptr( &args );
    UINT size = get_ulong( &args );

    return NtUserSetGestureConfig( handle, reserved, count, userConfigs, size );
}

NTSTATUS WINAPI wow64_NtUserSetImeHotKey( UINT *args )
{
    DWORD id = get_ulong( &args );
    UINT modifiers = get_ulong( &args );
    UINT virtualKey = get_ulong( &args );
    HKL layout = get_handle( &args );
    DWORD action = get_ulong( &args );

    return NtUserSetImeHotKey( id, modifiers, virtualKey, layout, action );
}

NTSTATUS WINAPI wow64_NtUserSetMaxTouchpadSensitivity( UINT *args )
{
    BOOL maxSensitivity = get_ulong( &args );

    return NtUserSetMaxTouchpadSensitivity( maxSensitivity );
}

NTSTATUS WINAPI wow64_NtUserSetProcessRestrictionExemption( UINT *args )
{
    BOOL enableExemption = get_ulong( &args );

    return NtUserSetProcessRestrictionExemption( enableExemption );
}

NTSTATUS WINAPI wow64_NtUserSetSystemCursor( UINT *args )
{
    HCURSOR handle = get_handle( &args );
    DWORD id = get_ulong( &args );

    return NtUserSetSystemCursor( handle, id );
}

NTSTATUS WINAPI wow64_NtUserSetWindowDisplayAffinity( UINT *args )
{
    HWND handle = get_handle( &args );
    DWORD affinity = get_ulong( &args );

    return NtUserSetWindowDisplayAffinity( handle, affinity );
}

NTSTATUS WINAPI wow64_NtUserSetWindowFNID( UINT *args )
{
    HWND handle = get_handle( &args );
    WORD fnid = get_ulong( &args );

    return NtUserSetWindowFNID( handle, fnid );
}

NTSTATUS WINAPI wow64_NtUserSetWindowFeedbackSetting( UINT *args )
{
    HWND handle = get_handle( &args );
    FEEDBACK_TYPE feedback = get_ulong( &args );
    DWORD flags = get_ulong( &args );
    UINT32 size = get_ulong( &args );
  const VOID *configuration = get_ptr( &args );

    return NtUserSetWindowFeedbackSetting( handle, feedback, flags, size, configuration );
}

NTSTATUS WINAPI wow64_NtUserSetWindowStationUser( UINT *args )
{
    HANDLE windowStation = get_handle( &args );
  PLUID userLuid = get_ptr( &args );
  PSID userSid = get_ptr( &args );
    DWORD sidLength = get_ulong( &args );

    return NtUserSetWindowStationUser( windowStation, userLuid, userSid, sidLength );
}

NTSTATUS WINAPI wow64_NtUserSetWindowsHookAW( UINT *args )
{
    INT id = get_ulong( &args );
  HOOKPROC proc = get_ptr( &args );
    BOOL ansi = get_ulong( &args );

    return HandleToUlong( NtUserSetWindowsHookAW( id, proc, ansi ) );
}

NTSTATUS WINAPI wow64_NtUserShutdownBlockReasonCreate( UINT *args )
{
    HWND handle = get_handle( &args );
    PCWSTR userReason = get_ptr( &args );
    ULONG arg3 = get_ulong( &args );

    return NtUserShutdownBlockReasonCreate( handle, userReason, arg3 );
}

NTSTATUS WINAPI wow64_NtUserShutdownBlockReasonQuery( UINT *args )
{
    HWND handle = get_handle( &args );
  PWSTR userBuffer = get_ptr( &args );
  DWORD *userCount = get_ptr( &args );

    return NtUserShutdownBlockReasonQuery( handle, userBuffer, userCount );
}

NTSTATUS WINAPI wow64_NtUserShutdownReasonDestroy( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserShutdownReasonDestroy( handle );
}

NTSTATUS WINAPI wow64_NtUserSoundSentry( UINT *args )
{
    return NtUserSoundSentry();
}

NTSTATUS WINAPI wow64_NtUserSwapMouseButton( UINT *args )
{
    BOOL swap = get_ulong( &args );

    return NtUserSwapMouseButton( swap );
}

NTSTATUS WINAPI wow64_NtUserSwitchToThisWindow( UINT *args )
{
    HWND handle = get_handle( &args );
    BOOL altTab = get_ulong( &args );

    NtUserSwitchToThisWindow( handle, altTab );
    return 0;
}

NTSTATUS WINAPI wow64_NtUserUpdatePerUserSystemParameters( UINT *args )
{
    BOOL enable = get_ulong( &args );

    return NtUserUpdatePerUserSystemParameters( enable );
}

NTSTATUS WINAPI wow64_NtUserUpdateWindow( UINT *args )
{
    HWND handle = get_handle( &args );

    return NtUserUpdateWindow( handle );
}

NTSTATUS WINAPI wow64_NtUserUserHandleGrantAccess( UINT *args )
{
    HANDLE userHandle = get_handle( &args );
    HANDLE jobHandle = get_handle( &args );
    BOOL grant = get_ulong( &args );

    return NtUserUserHandleGrantAccess( userHandle, jobHandle, grant );
}

NTSTATUS WINAPI wow64_NtUserWindowFromPhysicalPoint( UINT *args )
{
    LONG x = get_ulong( &args );
    LONG y = get_ulong( &args );

    return HandleToUlong( NtUserWindowFromPhysicalPoint( x, y ) );
}

NTSTATUS WINAPI wow64_NtUserSetShellChangeNotifyHWND( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetShellChangeNotifyHWND( hwnd );
}

NTSTATUS WINAPI wow64_NtUserIsTopLevelWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserIsTopLevelWindow( hwnd );
}

NTSTATUS WINAPI wow64_NtUserGetTopLevelWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserGetTopLevelWindow( hwnd ) );
}

NTSTATUS WINAPI wow64_NtUserGetWindowProcessHandle( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ACCESS_MASK access = get_ulong( &args );

    return HandleToUlong( NtUserGetWindowProcessHandle( hwnd, access ) );
}

NTSTATUS WINAPI wow64_NtUserCheckWindowThreadDesktop( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD tid = get_ulong( &args );

    return NtUserCheckWindowThreadDesktop( hwnd, tid );
}

NTSTATUS WINAPI wow64_NtUserSetChildWindowNoActivate( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetChildWindowNoActivate( hwnd );
}

NTSTATUS WINAPI wow64_NtUserIsWindowBroadcastingDpiToChildren( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserIsWindowBroadcastingDpiToChildren( hwnd );
}

NTSTATUS WINAPI wow64_NtUserEnableWindowGDIScaledDpiMessage( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableWindowGDIScaledDpiMessage( hwnd, enable );
}

NTSTATUS WINAPI wow64_NtUserIsWindowGDIScaledDpiMessageEnabled( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserIsWindowGDIScaledDpiMessageEnabled( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSuppressWindowDisplayChange( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL suppress = get_ulong( &args );

    return NtUserSuppressWindowDisplayChange( hwnd, suppress );
}

NTSTATUS WINAPI wow64_NtUserIsWindowDisplayChangeSuppressed( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserIsWindowDisplayChangeSuppressed( hwnd );
}

NTSTATUS WINAPI wow64_NtUserEnableWindowResizeOptimization( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );

    return NtUserEnableWindowResizeOptimization( hwnd, enable, arg3 );
}

NTSTATUS WINAPI wow64_NtUserEnableResizeLayoutSynchronization( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableResizeLayoutSynchronization( hwnd, enable );
}

NTSTATUS WINAPI wow64_NtUserIsResizeLayoutSynchronizationEnabled( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserIsResizeLayoutSynchronizationEnabled( hwnd );
}

NTSTATUS WINAPI wow64_NtUserEnableMouseInPointerForWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableMouseInPointerForWindow( hwnd, enable );
}

NTSTATUS WINAPI wow64_NtUserEnableWindowShellWindowManagementBehavior( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableWindowShellWindowManagementBehavior( hwnd, enable, get_ptr( &args ) );
}

NTSTATUS WINAPI wow64_NtUserMarkWindowForRawMouse( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserMarkWindowForRawMouse( hwnd );
}

NTSTATUS WINAPI wow64_NtUserDeferWindowDpiChanges( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserDeferWindowDpiChanges( hwnd );
}

NTSTATUS WINAPI wow64_NtUserRestoreWindowDpiChanges( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserRestoreWindowDpiChanges( hwnd );
}

NTSTATUS WINAPI wow64_NtUserEnableModernAppWindowKeyboardIntercept( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableModernAppWindowKeyboardIntercept( hwnd, enable );
}

NTSTATUS WINAPI wow64_NtUserGetWindowBand( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD * band = get_ptr( &args );

    return NtUserGetWindowBand( hwnd, band );
}

NTSTATUS WINAPI wow64_NtUserSetWindowBand( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HWND insert_after = get_handle( &args );
    DWORD band = get_ulong( &args );

    return NtUserSetWindowBand( hwnd, insert_after, band );
}

NTSTATUS WINAPI wow64_NtUserSetWindowState( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT state = get_ulong( &args );

    return NtUserSetWindowState( hwnd, state );
}

NTSTATUS WINAPI wow64_NtUserClearWindowState( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT state = get_ulong( &args );

    return NtUserClearWindowState( hwnd, state );
}

NTSTATUS WINAPI wow64_NtUserGetWindowMinimizeRect( UINT *args )
{
    HWND hwnd = get_handle( &args );
    RECT * rect = get_ptr( &args );

    return NtUserGetWindowMinimizeRect( hwnd, rect );
}

NTSTATUS WINAPI wow64_NtUserCanCurrentThreadChangeForeground( UINT *args )
{
    return NtUserCanCurrentThreadChangeForeground();
}

NTSTATUS WINAPI wow64_NtUserGetQueueStatusReadonly( UINT *args )
{
    UINT flags = get_ulong( &args );

    return NtUserGetQueueStatusReadonly( flags );
}

NTSTATUS WINAPI wow64_NtUserQuerySendMessage( UINT *args )
{
    MSG32 *msg32 = get_ptr( &args );
    MSG msg;
    BOOL ret;

    ret = NtUserQuerySendMessage( msg32 ? &msg : NULL );
    if (ret && msg32) msg_64to32( &msg, msg32 );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserOpenThreadDesktop( UINT *args )
{
    DWORD tid = get_ulong( &args );
    DWORD flags = get_ulong( &args );
    BOOL inherit = get_ulong( &args );
    ACCESS_MASK access = get_ulong( &args );

    return HandleToUlong( NtUserOpenThreadDesktop( tid, flags, inherit, access ) );
}

NTSTATUS WINAPI wow64_NtUserThreadMessageQueueAttached( UINT *args )
{
    DWORD tid = get_ulong( &args );

    return NtUserThreadMessageQueueAttached( tid );
}

NTSTATUS WINAPI wow64_NtUserCheckProcessSession( UINT *args )
{
    DWORD pid = get_ulong( &args );

    return NtUserCheckProcessSession( pid );
}

NTSTATUS WINAPI wow64_NtUserLockWindowStation( UINT *args )
{
    HWINSTA handle = get_handle( &args );

    return NtUserLockWindowStation( handle );
}

NTSTATUS WINAPI wow64_NtUserUnlockWindowStation( UINT *args )
{
    HWINSTA handle = get_handle( &args );

    return NtUserUnlockWindowStation( handle );
}

NTSTATUS WINAPI wow64_NtUserTestForInteractiveUser( UINT *args )
{
    LUID * luid = get_ptr( &args );

    return NtUserTestForInteractiveUser( luid );
}

NTSTATUS WINAPI wow64_NtUserCalcMenuBar( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD left = get_ulong( &args );
    DWORD right = get_ulong( &args );
    DWORD top = get_ulong( &args );
    RECT * rect = get_ptr( &args );

    return NtUserCalcMenuBar( hwnd, left, right, top, rect );
}

NTSTATUS WINAPI wow64_NtUserPaintMenuBar( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    DWORD left = get_ulong( &args );
    DWORD right = get_ulong( &args );
    DWORD top = get_ulong( &args );
    BOOL active = get_ulong( &args );

    return NtUserPaintMenuBar( hwnd, hdc, left, right, top, active );
}

NTSTATUS WINAPI wow64_NtUserGetMenuIndex( UINT *args )
{
    HMENU menu = get_handle( &args );
    HMENU sub = get_handle( &args );

    return NtUserGetMenuIndex( menu, sub );
}

NTSTATUS WINAPI wow64_NtUserSetMenuFlagRtoL( UINT *args )
{
    HMENU menu = get_handle( &args );

    return NtUserSetMenuFlagRtoL( menu );
}

NTSTATUS WINAPI wow64_NtUserSetSysMenu( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetSysMenu( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetDialogSystemMenu( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetDialogSystemMenu( hwnd );
}

NTSTATUS WINAPI wow64_NtUserZapActiveAndFocus( UINT *args )
{
    NtUserZapActiveAndFocus();
    return 0;
}

NTSTATUS WINAPI wow64_NtUserClearForeground( UINT *args )
{
    return NtUserClearForeground();
}

NTSTATUS WINAPI wow64_NtUserGetControlColor( UINT *args )
{
    HWND parent = get_handle( &args );
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    UINT msg = get_ulong( &args );

    return HandleToUlong( NtUserGetControlColor( parent, hwnd, hdc, msg ) );
}

NTSTATUS WINAPI wow64_NtUserGetControlBrush( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    UINT msg = get_ulong( &args );

    return HandleToUlong( NtUserGetControlBrush( hwnd, hdc, msg ) );
}

NTSTATUS WINAPI wow64_NtUserFillWindow( UINT *args )
{
    HWND parent = get_handle( &args );
    HWND hwnd = get_handle( &args );
    HDC hdc = get_handle( &args );
    HBRUSH brush = get_handle( &args );

    return NtUserFillWindow( parent, hwnd, hdc, brush );
}

NTSTATUS WINAPI wow64_NtUserRedrawFrame( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserRedrawFrame( hwnd );
}

NTSTATUS WINAPI wow64_NtUserRedrawFrameAndHook( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserRedrawFrameAndHook( hwnd );
}

NTSTATUS WINAPI wow64_NtUserRedrawTitle( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT flags = get_ulong( &args );

    return NtUserRedrawTitle( hwnd, flags );
}

NTSTATUS WINAPI wow64_NtUserUpdateClientRect( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserUpdateClientRect( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetWindowRgnEx( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HRGN hrgn = get_handle( &args );
    BOOL redraw = get_ulong( &args );

    return NtUserSetWindowRgnEx( hwnd, hrgn, redraw );
}

NTSTATUS WINAPI wow64_NtUserGetClassIcoCur( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT index = get_ulong( &args );

    return HandleToUlong( NtUserGetClassIcoCur( hwnd, index ) );
}

NTSTATUS WINAPI wow64_NtUserMinMaximize( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT cmd = get_ulong( &args );
    BOOL keep_hidden = get_ulong( &args );

    return NtUserMinMaximize( hwnd, cmd, keep_hidden );
}

NTSTATUS WINAPI wow64_NtUserSetMsgBox( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetMsgBox( hwnd );
}

NTSTATUS WINAPI wow64_NtUserClearWakeMask( UINT *args )
{
    return NtUserClearWakeMask();
}

NTSTATUS WINAPI wow64_NtUserGetSendMessageReceiver( UINT *args )
{
    DWORD tid = get_ulong( &args );

    return HandleToUlong( NtUserGetSendMessageReceiver( tid ) );
}

NTSTATUS WINAPI wow64_NtUserSetThreadState( UINT *args )
{
    DWORD flags = get_ulong( &args );
    DWORD mask = get_ulong( &args );

    return NtUserSetThreadState( flags, mask );
}

NTSTATUS WINAPI wow64_NtUserRealWaitMessageEx( UINT *args )
{
    UINT mask = get_ulong( &args );
    DWORD timeout = get_ulong( &args );

    return NtUserRealWaitMessageEx( mask, timeout );
}

NTSTATUS WINAPI wow64_NtUserWaitAvailableMessageEx( UINT *args )
{
    UINT mask = get_ulong( &args );
    DWORD timeout = get_ulong( &args );

    return NtUserWaitAvailableMessageEx( mask, timeout );
}

NTSTATUS WINAPI wow64_NtUserRealInternalGetMessage( UINT *args )
{
    MSG32 *msg32 = get_ptr( &args );
    HWND hwnd = get_handle( &args );
    UINT first = get_ulong( &args );
    UINT last = get_ulong( &args );
    UINT flags = get_ulong( &args );
    BOOL get = get_ulong( &args );
    MSG msg;
    int ret;

    ret = NtUserRealInternalGetMessage( &msg, hwnd, first, last, flags, get );
    if (get ? ret != -1 : ret != 0) msg_64to32( &msg, msg32 );
    return ret;
}

NTSTATUS WINAPI wow64_NtUserGetDpiForCurrentProcess( UINT *args )
{
    return NtUserGetDpiForCurrentProcess();
}

NTSTATUS WINAPI wow64_NtUserSetVisible( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL visible = get_ulong( &args );

    return NtUserSetVisible( hwnd, visible );
}

NTSTATUS WINAPI wow64_NtUserValidateHandleSecure( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return NtUserValidateHandleSecure( handle );
}

NTSTATUS WINAPI wow64_NtUserGetDesktopID( UINT *args )
{
    HDESK desktop = get_handle( &args );
    ULONGLONG * id = get_ptr( &args );

    return NtUserGetDesktopID( desktop, id );
}

NTSTATUS WINAPI wow64_NtUserGetInputDesktop( UINT *args )
{
    return HandleToUlong( NtUserGetInputDesktop() );
}

NTSTATUS WINAPI wow64_NtUserSetProcessMousewheelRoutingMode( UINT *args )
{
    DWORD mode = get_ulong( &args );

    return NtUserSetProcessMousewheelRoutingMode( mode );
}

NTSTATUS WINAPI wow64_NtUserSetProcessInteractionFlags( UINT *args )
{
    DWORD flags = get_ulong( &args );
    DWORD mask = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );

    return NtUserSetProcessInteractionFlags( flags, mask, arg3 );
}

NTSTATUS WINAPI wow64_NtUserInheritWindowMonitor( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HWND inherit = get_handle( &args );

    return NtUserInheritWindowMonitor( hwnd, inherit );
}

NTSTATUS WINAPI wow64_NtUserRegisterSystemThread( UINT *args )
{
    DWORD flags = get_ulong( &args );

    (NtUserRegisterSystemThread)( flags );
    return 0;
}

NTSTATUS WINAPI wow64_NtUserRegisterTasklist( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserRegisterTasklist( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetProcessLaunchForegroundPolicy( UINT *args )
{
    DWORD pid = get_ulong( &args );
    DWORD policy = get_ulong( &args );

    return NtUserSetProcessLaunchForegroundPolicy( pid, policy );
}

NTSTATUS WINAPI wow64_NtUserEnableShellWindowManagementBehavior( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL enable = get_ulong( &args );

    return NtUserEnableShellWindowManagementBehavior( hwnd, enable );
}

NTSTATUS WINAPI wow64_NtUserGetQueueIocp( UINT *args )
{
    return HandleToUlong( NtUserGetQueueIocp() );
}

NTSTATUS WINAPI wow64_NtUserInitThreadCoreMessagingIocp( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD * flags = get_ptr( &args );

    return HandleToUlong( NtUserInitThreadCoreMessagingIocp( hwnd, flags ) );
}

NTSTATUS WINAPI wow64_NtUserDrainThreadCoreMessagingCompletions( UINT *args )
{
    return NtUserDrainThreadCoreMessagingCompletions();
}

NTSTATUS WINAPI wow64_NtUserRemoveQueueCompletion( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserRemoveQueueCompletion( hwnd );
}

NTSTATUS WINAPI wow64_NtUserAcquireIAMKey( UINT *args )
{
    ULONG *key32 = get_ptr( &args );
    ULONG_PTR key;

    /* FIXME: a 32-bit caller keeps the low half of the key, which EnableIAMAccess then refuses */
    if (!NtUserAcquireIAMKey( &key )) return FALSE;
    *key32 = (ULONG)key;
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserAcquireInteractiveControlBackgroundAccess( UINT *args )
{
    return NtUserAcquireInteractiveControlBackgroundAccess( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserAddVisualIdentifier( UINT *args )
{
    return NtUserAddVisualIdentifier( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserAutoPromoteMouseInPointer( UINT *args )
{
    return NtUserAutoPromoteMouseInPointer( args[0] );
}

NTSTATUS WINAPI wow64_NtUserAutoRotateScreen( UINT *args )
{
    return NtUserAutoRotateScreen( args[0] );
}

NTSTATUS WINAPI wow64_NtUserBeginLayoutUpdate( UINT *args )
{
    return NtUserBeginLayoutUpdate( args[0] );
}

NTSTATUS WINAPI wow64_NtUserBitBltSysBmp( UINT *args )
{
    return NtUserBitBltSysBmp( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserBroadcastThemeChangeEvent( UINT *args )
{
    return NtUserBroadcastThemeChangeEvent( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserCancelQueueEventCompletionPacket( UINT *args )
{
    return NtUserCancelQueueEventCompletionPacket();
}

NTSTATUS WINAPI wow64_NtUserCheckImeShowStatusInThread( UINT *args )
{
    return NtUserCheckImeShowStatusInThread( args[0] );
}

NTSTATUS WINAPI wow64_NtUserCheckProcessForClipboardAccess( UINT *args )
{
    return NtUserCheckProcessForClipboardAccess( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserCitSetInfo( UINT *args )
{
    return NtUserCitSetInfo( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserCompositionInputSinkLuidFromPoint( UINT *args )
{
    return NtUserCompositionInputSinkLuidFromPoint( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserCompositionInputSinkViewInstanceIdFromPoint( UINT *args )
{
    return NtUserCompositionInputSinkViewInstanceIdFromPoint( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserConfigureActivationObject( UINT *args )
{
    return NtUserConfigureActivationObject( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserConfirmResizeCommit( UINT *args )
{
    return NtUserConfirmResizeCommit( args[0] );
}

NTSTATUS WINAPI wow64_NtUserConvertMemHandle( UINT *args )
{
    void *data = get_ptr( &args );
    ULONG size = get_ulong( &args );

    return HandleToUlong( NtUserConvertMemHandle( data, size ));
}

NTSTATUS WINAPI wow64_NtUserCreateActivationObject( UINT *args )
{
    return NtUserCreateActivationObject( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserCreateBaseWindow( UINT *args )
{
    return NtUserCreateBaseWindow( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserCreateDCompositionHwndTarget( UINT *args )
{
    return NtUserCreateDCompositionHwndTarget( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserCreateLocalMemHandle( UINT *args )
{
    HANDLE handle = get_handle( &args );
    void *buffer = get_ptr( &args );
    ULONG size = get_ulong( &args );
    ULONG *needed = get_ptr( &args );

    return NtUserCreateLocalMemHandle( handle, buffer, size, needed );
}

NTSTATUS WINAPI wow64_NtUserCreatePalmRejectionDelayZone( UINT *args )
{
    return NtUserCreatePalmRejectionDelayZone( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserCreateSyntheticPointerDevice2( UINT *args )
{
    const SYNTHETIC_DEVICE_CREATION_PARAMS32 *params32 = get_ptr( &args );
    SYNTHETIC_DEVICE_CREATION_PARAMS params;

    if (!params32) return HandleToUlong( NtUserCreateSyntheticPointerDevice2( NULL, NULL ) );
    params.pointerType = params32->pointerType;
    params.maxCount = params32->maxCount;
    params.feedbackMode = params32->feedbackMode;
    params.hMonitor = LongToHandle( params32->hMonitor );
    params.deviceWidth = params32->deviceWidth;
    params.deviceHeight = params32->deviceHeight;
    params.options = params32->options;
    return HandleToUlong( NtUserCreateSyntheticPointerDevice2( &params, NULL ) );
}

NTSTATUS WINAPI wow64_NtUserCreateWindowStationEx( UINT *args )
{
    OBJECT_ATTRIBUTES32 *attr32 = get_ptr( &args );
    ACCESS_MASK access = get_ulong( &args );
    ULONG arg3 = get_ulong( &args );
    ULONG arg4 = get_ulong( &args );
    ULONG arg5 = get_ulong( &args );
    ULONG arg6 = get_ulong( &args );
    ULONG arg7 = get_ulong( &args );
    ULONG arg8 = get_ulong( &args );
    ULONG arg9 = get_ulong( &args );

    struct object_attr64 attr;

    return HandleToUlong( NtUserCreateWindowStationEx( objattr_32to64( &attr, attr32 ), access,
                                                       arg3, arg4, arg5, arg6, arg7, arg8, arg9 ));
}

NTSTATUS WINAPI wow64_NtUserCsDdeUninitialize( UINT *args )
{
    return NtUserCsDdeUninitialize( args[0] );
}

NTSTATUS WINAPI wow64_NtUserCtxDisplayIOCtl( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserDWP_GetEnabledPopupOffset( UINT *args )
{
    return NtUserDWP_GetEnabledPopupOffset( args[0] );
}

NTSTATUS WINAPI wow64_NtUserDdeInitialize( UINT *args )
{
    return NtUserDdeInitialize( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserDefSetText( UINT *args )
{
    return NtUserDefSetText( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserDeferredDesktopRotation( UINT *args )
{
    return NtUserDeferredDesktopRotation();
}

NTSTATUS WINAPI wow64_NtUserDelegateCapturePointers( UINT *args )
{
    return NtUserDelegateCapturePointers( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserDelegateInput( UINT *args )
{
    return NtUserDelegateInput( args[0], args[1], args[2], (ULONG_PTR)LongToHandle( args[3] ), args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtUserDestroyActivationObject( UINT *args )
{
    return NtUserDestroyActivationObject( args[0] );
}

NTSTATUS WINAPI wow64_NtUserDestroyDCompositionHwndTarget( UINT *args )
{
    return NtUserDestroyDCompositionHwndTarget( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserDestroyPalmRejectionDelayZone( UINT *args )
{
    return NtUserDestroyPalmRejectionDelayZone( args[0] );
}

NTSTATUS WINAPI wow64_NtUserDisableImmersiveOwner( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserDisableImmersiveOwner( hwnd );
}

NTSTATUS WINAPI wow64_NtUserDisableProcessWindowFiltering( UINT *args )
{
    return NtUserDisableProcessWindowFiltering();
}

NTSTATUS WINAPI wow64_NtUserDoInitMessagePumpHook( UINT *args )
{
    return NtUserDoInitMessagePumpHook();
}

NTSTATUS WINAPI wow64_NtUserDoUninitMessagePumpHook( UINT *args )
{
    return NtUserDoUninitMessagePumpHook();
}

NTSTATUS WINAPI wow64_NtUserDownlevelTouchpad( UINT *args )
{
    return NtUserDownlevelTouchpad( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserDwmGetRemoteSessionOcclusionEvent( UINT *args )
{
    return HandleToUlong( NtUserDwmGetRemoteSessionOcclusionEvent() );
}

NTSTATUS WINAPI wow64_NtUserDwmGetRemoteSessionOcclusionState( UINT *args )
{
    return NtUserDwmGetRemoteSessionOcclusionState();
}

NTSTATUS WINAPI wow64_NtUserDwmKernelShutdown( UINT *args )
{
    return NtUserDwmKernelShutdown();
}

NTSTATUS WINAPI wow64_NtUserDwmKernelStartup( UINT *args )
{
    return NtUserDwmKernelStartup();
}

NTSTATUS WINAPI wow64_NtUserDwmLockScreenUpdates( UINT *args )
{
    BOOL lock = get_ulong( &args );

    return NtUserDwmLockScreenUpdates( lock );
}

NTSTATUS WINAPI wow64_NtUserDwmValidateWindow( UINT *args )
{
    return NtUserDwmValidateWindow( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserDwmWindowNotificationsEnabled( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserDwmWindowNotificationsEnabled( hwnd );
}

NTSTATUS WINAPI wow64_NtUserEnableIAMAccess( UINT *args )
{
    return NtUserEnableIAMAccess( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserEnableMouseInputForCursorSuppression( UINT *args )
{
    return NtUserEnableMouseInputForCursorSuppression( args[0] );
}

NTSTATUS WINAPI wow64_NtUserEnableSessionForMMCSS( UINT *args )
{
    return NtUserEnableSessionForMMCSS( args[0] );
}

NTSTATUS WINAPI wow64_NtUserEnableSoftwareCursorForScreenCapture( UINT *args )
{
    return NtUserEnableSoftwareCursorForScreenCapture( args[0] );
}

NTSTATUS WINAPI wow64_NtUserEnableTouchPad( UINT *args )
{
    return NtUserEnableTouchPad( args[0] );
}

NTSTATUS WINAPI wow64_NtUserEnsureDpiDepSysMetCacheForPlateau( UINT *args )
{
    return NtUserEnsureDpiDepSysMetCacheForPlateau( args[0] );
}

NTSTATUS WINAPI wow64_NtUserEvent( UINT *args )
{
    return NtUserEvent( args[0] );
}

NTSTATUS WINAPI wow64_NtUserForceEnableNumpadTranslation( UINT *args )
{
    return NtUserForceEnableNumpadTranslation( args[0] );
}

NTSTATUS WINAPI wow64_NtUserForceWindowToDpiForTest( UINT *args )
{
    return NtUserForceWindowToDpiForTest( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserFrostCrashedWindow( UINT *args )
{
    HWND crashed = get_handle( &args );
    HWND frost = get_handle( &args );

    return HandleToUlong( NtUserFrostCrashedWindow( crashed, frost ));
}

NTSTATUS WINAPI wow64_NtUserFunctionalizeDisplayConfig( UINT *args )
{
    return NtUserFunctionalizeDisplayConfig( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtUserGetActiveProcessesDpis( UINT *args )
{
    return NtUserGetActiveProcessesDpis();
}

NTSTATUS WINAPI wow64_NtUserGetAppImeLevel( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserGetAppImeLevel( hwnd );
}

NTSTATUS WINAPI wow64_NtUserGetCPD( UINT *args )
{
    return (NTSTATUS)NtUserGetCPD( LongToHandle( args[0] ), args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserGetClipboardAccessToken( UINT *args )
{
    return NtUserGetClipboardAccessToken( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetCurrentDpiInfoForWindow( UINT *args )
{
    return NtUserGetCurrentDpiInfoForWindow( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetDCompositionHwndBitmap( UINT *args )
{
    return NtUserGetDCompositionHwndBitmap( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetDManipHookInitFunction( UINT *args )
{
    return NtUserGetDManipHookInitFunction( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetDesktopVisualTransform( UINT *args )
{
    return NtUserGetDesktopVisualTransform( args[0] );
}

NTSTATUS WINAPI wow64_NtUserGetDeviceChangeInfo( UINT *args )
{
    return NtUserGetDeviceChangeInfo();
}

NTSTATUS WINAPI wow64_NtUserGetDwmCursorShape( UINT *args )
{
    return HandleToUlong( NtUserGetDwmCursorShape( get_ptr( &args ), get_ptr( &args ), get_ptr( &args ), get_ptr( &args ) ) );
}

NTSTATUS WINAPI wow64_NtUserGetExtendedPointerDeviceProperty( UINT *args )
{
    return NtUserGetExtendedPointerDeviceProperty( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetHDevName( UINT *args )
{
    /* FIXME: an HDEV is a kernel address, which a 32-bit caller cannot carry whole */
    HANDLE hdev = get_handle( &args );
    WCHAR *name = get_ptr( &args );

    return NtUserGetHDevName( hdev, name );
}

NTSTATUS WINAPI wow64_NtUserGetHimetricScaleFactorFromPixelLocation( UINT *args )
{
    return NtUserGetHimetricScaleFactorFromPixelLocation( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserGetImeInfoEx( UINT *args )
{
    return NtUserGetImeInfoEx( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetInputContainerId( UINT *args )
{
    return NtUserGetInputContainerId( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserGetInputEvent( UINT *args )
{
    return NtUserGetInputEvent( args[0] );
}

NTSTATUS WINAPI wow64_NtUserGetInputLocaleInfo( UINT *args )
{
    return NtUserGetInputLocaleInfo( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetInteractiveControlDeviceInfo( UINT *args )
{
    return NtUserGetInteractiveControlDeviceInfo( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetInteractiveControlInfo( UINT *args )
{
    return NtUserGetInteractiveControlInfo( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetInteractiveCtrlSupportedWaveforms( UINT *args )
{
    return NtUserGetInteractiveCtrlSupportedWaveforms( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserGetLatestInputMessageData( UINT *args )
{
    return NtUserGetLatestInputMessageData();
}

NTSTATUS WINAPI wow64_NtUserGetMinuserIdForBaseWindow( UINT *args )
{
    return NtUserGetMinuserIdForBaseWindow( args[0] );
}

NTSTATUS WINAPI wow64_NtUserGetModernAppWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return HandleToUlong( NtUserGetModernAppWindow( hwnd ));
}

NTSTATUS WINAPI wow64_NtUserGetOemBitmapSize( UINT *args )
{
    return NtUserGetOemBitmapSize( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetOwnerTransformedMonitorRect( UINT *args )
{
    return NtUserGetOwnerTransformedMonitorRect( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserGetPhysicalDeviceRect( UINT *args )
{
    return NtUserGetPhysicalDeviceRect( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetPointerDeviceInputSpace( UINT *args )
{
    return NtUserGetPointerDeviceInputSpace( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetPointerDeviceOrientation( UINT *args )
{
    return NtUserGetPointerDeviceOrientation( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetPointerFrameTimes( UINT *args )
{
    return NtUserGetPointerFrameTimes( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserGetPointerIdForPromotion( UINT *args )
{
    return NtUserGetPointerIdForPromotion();
}

NTSTATUS WINAPI wow64_NtUserGetPointerProprietaryId( UINT *args )
{
    return NtUserGetPointerProprietaryId( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetProcessUIContextInformation( UINT *args )
{
    return NtUserGetProcessUIContextInformation( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetProp2( UINT *args )
{
    HWND hwnd = get_handle( &args );
    void *name = get_ptr( &args );

    return HandleToUlong( NtUserGetProp2( hwnd, name ) );
}

NTSTATUS WINAPI wow64_NtUserGetRequiredCursorSizes( UINT *args )
{
    UINT *sizes = get_ptr( &args );
    UINT *count = get_ptr( &args );

    return NtUserGetRequiredCursorSizes( sizes, count );
}

NTSTATUS WINAPI wow64_NtUserGetResizeDCompositionSynchronizationObject( UINT *args )
{
    return NtUserGetResizeDCompositionSynchronizationObject( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetSharedWindowData( UINT *args )
{
    return NtUserGetSharedWindowData( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserGetSysMenuOffset( UINT *args )
{
    return NtUserGetSysMenuOffset( args[0] );
}

NTSTATUS WINAPI wow64_NtUserGetSystemContentRects( UINT *args )
{
    return NtUserGetSystemContentRects( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetTouchValidationStatus( UINT *args )
{
    return NtUserGetTouchValidationStatus( args[0] );
}

NTSTATUS WINAPI wow64_NtUserGetUniformSpaceMapping( UINT *args )
{
    return NtUserGetUniformSpaceMapping( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetWOWClass( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserGetWinStationInfo( UINT *args )
{
    return NtUserGetWinStationInfo( args[0] );
}

typedef struct
{
    DWORD Attribute;
    ULONG Data;
    ULONG DataSize;
} COMPOSITION_REQUEST32;

typedef struct
{
    DWORD Attribute;
    void *Data;
    SIZE_T DataSize;
} COMPOSITION_REQUEST;

static ULONG_PTR composition_request_32to64( COMPOSITION_REQUEST *request, const COMPOSITION_REQUEST32 *request32 )
{
    if (!request32) return 0;
    request->Attribute = request32->Attribute;
    request->Data = ULongToPtr( request32->Data );
    request->DataSize = request32->DataSize;
    return (ULONG_PTR)request;
}

NTSTATUS WINAPI wow64_NtUserGetWindowCompositionAttribute( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const COMPOSITION_REQUEST32 *request32 = get_ptr( &args );
    COMPOSITION_REQUEST request;

    return NtUserGetWindowCompositionAttribute( (ULONG_PTR)hwnd, composition_request_32to64( &request, request32 ) );
}

NTSTATUS WINAPI wow64_NtUserGetWindowCompositionInfo( UINT *args )
{
    return NtUserGetWindowCompositionInfo( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserGetWindowTrackInfoAsync( UINT *args )
{
    return NtUserGetWindowTrackInfoAsync( args[0] );
}

NTSTATUS WINAPI wow64_NtUserHandleDelegatedInput( UINT *args )
{
    MSG msg;

    return NtUserHandleDelegatedInput( (ULONG_PTR)msg_32to64( &msg, UlongToPtr( args[0] )), args[1] );
}

NTSTATUS WINAPI wow64_NtUserHandleSystemThreadCreationFailure( UINT *args )
{
    return NtUserHandleSystemThreadCreationFailure();
}

NTSTATUS WINAPI wow64_NtUserHardErrorControl( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserHideCursorNoCapture( UINT *args )
{
    return NtUserHideCursorNoCapture();
}

NTSTATUS WINAPI wow64_NtUserHidePointerContactVisualization( UINT *args )
{
    return NtUserHidePointerContactVisualization( args[0] );
}

NTSTATUS WINAPI wow64_NtUserHwndQueryRedirectionInfo( UINT *args )
{
    return NtUserHwndQueryRedirectionInfo( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserHwndSetRedirectionInfo( UINT *args )
{
    return NtUserHwndSetRedirectionInfo( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserInitAnsiOem( UINT *args )
{
    return NtUserInitAnsiOem( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserInitializeGenericHidInjection( UINT *args )
{
    const struct
    {
        USHORT VendorID;
        USHORT ProductID;
        USHORT VersionNumber;
        GUID ContainerID;
        ULONG DeviceParent;
        ULONG ReportDescriptor;
        USHORT ReportDescriptorLength;
        ULONG FeatureReport;
        USHORT FeatureReportLength;
    } *props32 = get_ptr( &args );
    ULONG *device32 = get_ptr( &args );
    RIMIDE_GENERIC_HID_DEVICE_PROPERTIES props;
    HANDLE device = NULL;

    if (!props32 || !device32) return NtUserInitializeGenericHidInjection( NULL, NULL );
    props.VendorID = props32->VendorID;
    props.ProductID = props32->ProductID;
    props.VersionNumber = props32->VersionNumber;
    props.ContainerID = props32->ContainerID;
    props.DeviceParent = LongToHandle( props32->DeviceParent );
    props.ReportDescriptor = ULongToPtr( props32->ReportDescriptor );
    props.ReportDescriptorLength = props32->ReportDescriptorLength;
    props.FeatureReport = ULongToPtr( props32->FeatureReport );
    props.FeatureReportLength = props32->FeatureReportLength;
    if (!NtUserInitializeGenericHidInjection( &props, &device )) return FALSE;
    *device32 = HandleToUlong( device );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserInitializeInputDeviceInjection( UINT *args )
{
    USHORT page = get_ulong( &args );
    USHORT usage = get_ulong( &args );
    const USAGE_PROPERTIES *usages = get_ptr( &args );
    ULONG count = get_ulong( &args );
    HMONITOR monitor = get_handle( &args );
    DWORD visual_mode = get_ulong( &args );
    ULONG *device32 = get_ptr( &args );
    HANDLE device = NULL;

    if (!device32) return NtUserInitializeInputDeviceInjection( page, usage, usages, count, monitor, visual_mode, NULL );
    if (!NtUserInitializeInputDeviceInjection( page, usage, usages, count, monitor, visual_mode, &device )) return FALSE;
    *device32 = HandleToUlong( device );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserInjectDeviceInput( UINT *args )
{
    HANDLE device = get_handle( &args );
    const INPUT_INJECTION_VALUE *values = get_ptr( &args );
    UINT32 count = get_ulong( &args );

    return NtUserInjectDeviceInput( device, values, count );
}

NTSTATUS WINAPI wow64_NtUserInjectGenericHidInput( UINT *args )
{
    HANDLE device = get_handle( &args );
    const UCHAR *report = get_ptr( &args );
    ULONG length = get_ulong( &args );

    return NtUserInjectGenericHidInput( device, report, length );
}

NTSTATUS WINAPI wow64_NtUserInjectGesture( UINT *args )
{
    return NtUserInjectGesture( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserInjectKeyboardInput( UINT *args )
{
    const KEYBDINPUT32 *inputs32 = get_ptr( &args );
    UINT32 count = get_ulong( &args );
    KEYBDINPUT *inputs;
    UINT32 i;

    if (!inputs32 || !count) return NtUserInjectKeyboardInput( NULL, count );
    if (!(inputs = Wow64AllocateTemp( (SIZE_T)count * sizeof(*inputs) ))) return FALSE;
    for (i = 0; i < count; i++)
    {
        inputs[i].wVk = inputs32[i].wVk;
        inputs[i].wScan = inputs32[i].wScan;
        inputs[i].dwFlags = inputs32[i].dwFlags;
        inputs[i].time = inputs32[i].time;
        inputs[i].dwExtraInfo = inputs32[i].dwExtraInfo;
    }
    return NtUserInjectKeyboardInput( inputs, count );
}

NTSTATUS WINAPI wow64_NtUserInjectMouseInput( UINT *args )
{
    const MOUSEINPUT32 *inputs32 = get_ptr( &args );
    UINT32 count = get_ulong( &args );
    MOUSEINPUT *inputs;
    UINT32 i;

    if (!inputs32 || !count) return NtUserInjectMouseInput( NULL, count );
    if (!(inputs = Wow64AllocateTemp( (SIZE_T)count * sizeof(*inputs) ))) return FALSE;
    for (i = 0; i < count; i++)
    {
        inputs[i].dx = inputs32[i].dx;
        inputs[i].dy = inputs32[i].dy;
        inputs[i].mouseData = inputs32[i].mouseData;
        inputs[i].dwFlags = inputs32[i].dwFlags;
        inputs[i].time = inputs32[i].time;
        inputs[i].dwExtraInfo = inputs32[i].dwExtraInfo;
    }
    return NtUserInjectMouseInput( inputs, count );
}

NTSTATUS WINAPI wow64_NtUserInjectPointerInput( UINT *args )
{
    HSYNTHETICPOINTERDEVICE device = get_handle( &args );
    const POINTER_TYPE_INFO32 *info32 = get_ptr( &args );
    UINT32 count = get_ulong( &args );
    POINTER_TYPE_INFO *info;
    UINT32 i;

    if (!info32 || !count || count > MAX_TOUCH_COUNT) return NtUserInjectPointerInput( device, NULL, count );
    if (!(info = Wow64AllocateTemp( (SIZE_T)count * sizeof(*info) ))) return FALSE;
    for (i = 0; i < count; i++)
    {
        memset( &info[i], 0, sizeof(info[i]) );
        info[i].type = info32[i].type;
        if (info32[i].type == PT_PEN)
        {
            pointer_info_32to64( &info[i].penInfo.pointerInfo, &info32[i].penInfo.pointerInfo );
            info[i].penInfo.penFlags = info32[i].penInfo.penFlags;
            info[i].penInfo.penMask = info32[i].penInfo.penMask;
            info[i].penInfo.pressure = info32[i].penInfo.pressure;
            info[i].penInfo.rotation = info32[i].penInfo.rotation;
            info[i].penInfo.tiltX = info32[i].penInfo.tiltX;
            info[i].penInfo.tiltY = info32[i].penInfo.tiltY;
        }
        else touch_info_32to64( &info[i].touchInfo, &info32[i].touchInfo );
    }
    return NtUserInjectPointerInput( device, info, count );
}

NTSTATUS WINAPI wow64_NtUserInjectTouchpadAction( UINT *args )
{
    HSYNTHETICPOINTERDEVICE device = get_handle( &args );
    TOUCHPAD_ACTION action = get_ulong( &args );

    return NtUserInjectTouchpadAction( device, action );
}

NTSTATUS WINAPI wow64_NtUserInteractiveControlQueryUsage( UINT *args )
{
    return NtUserInteractiveControlQueryUsage( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserInternalToUnicode( UINT *args )
{
    return NtUserInternalToUnicode( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtUserLW_LoadFonts( UINT *args )
{
    return NtUserLW_LoadFonts( args[0] );
}

NTSTATUS WINAPI wow64_NtUserLayoutCompleted( UINT *args )
{
    return NtUserLayoutCompleted( args[0] );
}

NTSTATUS WINAPI wow64_NtUserLinkDpiCursor( UINT *args )
{
    HCURSOR cursor = get_handle( &args );
    HCURSOR dpi_cursor = get_handle( &args );
    UINT dpi = get_ulong( &args );

    return NtUserLinkDpiCursor( cursor, dpi_cursor, dpi );
}

NTSTATUS WINAPI wow64_NtUserLoadCursorsAndIcons( UINT *args )
{
    return NtUserLoadCursorsAndIcons();
}

NTSTATUS WINAPI wow64_NtUserLoadUserApiHook( UINT *args )
{
    return NtUserLoadUserApiHook();
}

NTSTATUS WINAPI wow64_NtUserLockCursor( UINT *args )
{
    const RECT *rect = get_ptr( &args );

    return NtUserLockCursor( rect );
}

NTSTATUS WINAPI wow64_NtUserMNDragLeave( UINT *args )
{
    return NtUserMNDragLeave();
}

NTSTATUS WINAPI wow64_NtUserMNDragOver( UINT *args )
{
    const POINT *pt = get_ptr( &args );
    /* FIXME: the drag-over layout is not measured; the kernel's flags, menu, item and window are converted */
    struct
    {
        DWORD flags;
        ULONG menu;
        UINT item;
        ULONG notify;
    } *info32 = get_ptr( &args );
    struct
    {
        DWORD flags;
        HMENU menu;
        UINT item;
        HWND notify;
    } info;

    if (!NtUserMNDragOver( pt, &info )) return FALSE;
    info32->flags = info.flags;
    info32->menu = HandleToUlong( info.menu );
    info32->item = info.item;
    info32->notify = HandleToUlong( info.notify );
    return TRUE;
}

NTSTATUS WINAPI wow64_NtUserMagControl( UINT *args )
{
    return NtUserMagControl( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserMagGetContextInformation( UINT *args )
{
    return NtUserMagGetContextInformation( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserMagSetContextInformation( UINT *args )
{
    return NtUserMagSetContextInformation( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserMapDesktopObject( UINT *args )
{
    HANDLE handle = get_handle( &args );

    return PtrToUlong( NtUserMapDesktopObject( handle ));
}

NTSTATUS WINAPI wow64_NtUserMapPointsByVisualIdentifier( UINT *args )
{
    return NtUserMapPointsByVisualIdentifier( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserMinInitialize( UINT *args )
{
    return NtUserMinInitialize( args[0] );
}

NTSTATUS WINAPI wow64_NtUserNavigateFocus( UINT *args )
{
    return NtUserNavigateFocus( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserNlsKbdSendIMENotification( UINT *args )
{
    return NtUserNlsKbdSendIMENotification( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserNotifyOverlayWindow( UINT *args )
{
    return NtUserNotifyOverlayWindow( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserNotifyProcessCreate( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserPaintMonitor( UINT *args )
{
    return NtUserPaintMonitor( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserPostKeyboardInputMessage( UINT *args )
{
    return NtUserPostKeyboardInputMessage( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserPrepareForLogoff( UINT *args )
{
    return NtUserPrepareForLogoff();
}

NTSTATUS WINAPI wow64_NtUserProcessInkFeedbackCommand( UINT *args )
{
    return NtUserProcessInkFeedbackCommand( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserPromoteMouseInPointer( UINT *args )
{
    return NtUserPromoteMouseInPointer( args[0] );
}

NTSTATUS WINAPI wow64_NtUserPromotePointer( UINT *args )
{
    return NtUserPromotePointer( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserPromotePrimaryPointerToDrag( UINT *args )
{
    return NtUserPromotePrimaryPointerToDrag();
}

NTSTATUS WINAPI wow64_NtUserQueryBSDRWindow( UINT *args )
{
    return HandleToUlong( NtUserQueryBSDRWindow() );
}

NTSTATUS WINAPI wow64_NtUserQueryInformationThread( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserRaiseLowerShellWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ULONG raise = get_ulong( &args );

    return NtUserRaiseLowerShellWindow( hwnd, raise );
}

NTSTATUS WINAPI wow64_NtUserReassociateQueueEventCompletionPacket( UINT *args )
{
    return NtUserReassociateQueueEventCompletionPacket();
}

NTSTATUS WINAPI wow64_NtUserRegisterBSDRWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ULONG_PTR value = get_ulong( &args );

    return NtUserRegisterBSDRWindow( hwnd, value );
}

NTSTATUS WINAPI wow64_NtUserRegisterCoreMessagingEndPoint( UINT *args )
{
    return NtUserRegisterCoreMessagingEndPoint();
}

NTSTATUS WINAPI wow64_NtUserRegisterDManipHook( UINT *args )
{
    return NtUserRegisterDManipHook();
}

NTSTATUS WINAPI wow64_NtUserRegisterEdgy( UINT *args )
{
    return NtUserRegisterEdgy( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserRegisterErrorReportingDialog( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD flags = get_ulong( &args );

    return NtUserRegisterErrorReportingDialog( hwnd, flags );
}

NTSTATUS WINAPI wow64_NtUserRegisterForCustomDockTargets( UINT *args )
{
    return NtUserRegisterForCustomDockTargets( args[0] );
}

NTSTATUS WINAPI wow64_NtUserRegisterLPK( UINT *args )
{
    return NtUserRegisterLPK( args[0] );
}

NTSTATUS WINAPI wow64_NtUserRegisterManipulationThread( UINT *args )
{
    return NtUserRegisterManipulationThread( args[0] );
}

NTSTATUS WINAPI wow64_NtUserRegisterSessionPort( UINT *args )
{
    HANDLE port = get_handle( &args );

    return NtUserRegisterSessionPort( port );
}

NTSTATUS WINAPI wow64_NtUserRegisterSiblingFrostWindow( UINT *args )
{
    HWND sibling = get_handle( &args );
    HWND frost = get_handle( &args );

    return NtUserRegisterSiblingFrostWindow( sibling, frost );
}

NTSTATUS WINAPI wow64_NtUserRegisterUserApiHook( UINT *args )
{
    UNICODE_STRING32 *module32 = get_ptr( &args );
    UNICODE_STRING32 *function32 = get_ptr( &args );
    UNICODE_STRING32 *wow_module32 = get_ptr( &args );
    UNICODE_STRING32 *wow_function32 = get_ptr( &args );
    UNICODE_STRING module, function, wow_module, wow_function;

    return NtUserRegisterUserApiHook( unicode_str_32to64( &module, module32 ),
                                      unicode_str_32to64( &function, function32 ),
                                      unicode_str_32to64( &wow_module, wow_module32 ),
                                      unicode_str_32to64( &wow_function, wow_function32 ) );
}

NTSTATUS WINAPI wow64_NtUserRegisterWindowArrangementCallout( UINT *args )
{
    HWND hwnd = get_handle( &args );
    BOOL reg = get_ulong( &args );

    return NtUserRegisterWindowArrangementCallout( hwnd, reg );
}

NTSTATUS WINAPI wow64_NtUserReleaseDwmHitTestWaiters( UINT *args )
{
    return NtUserReleaseDwmHitTestWaiters();
}

NTSTATUS WINAPI wow64_NtUserRemoteConnect( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserRemoteConnectState( UINT *args )
{
    return NtUserRemoteConnectState();
}

NTSTATUS WINAPI wow64_NtUserRemoteConsoleShadowStop( UINT *args )
{
    return NtUserRemoteConsoleShadowStop();
}

NTSTATUS WINAPI wow64_NtUserRemoteDisconnect( UINT *args )
{
    return NtUserRemoteDisconnect();
}

NTSTATUS WINAPI wow64_NtUserRemoteNotify( UINT *args )
{
    /* FIXME: the notification layout is not measured, so a 32-bit one is passed on unconverted */
    void *notification = get_ptr( &args );

    return NtUserRemoteNotify( notification );
}

NTSTATUS WINAPI wow64_NtUserRemotePassthruDisable( UINT *args )
{
    return NtUserRemotePassthruDisable();
}

NTSTATUS WINAPI wow64_NtUserRemotePassthruEnable( UINT *args )
{
    return NtUserRemotePassthruEnable();
}

NTSTATUS WINAPI wow64_NtUserRemoteReconnect( UINT *args )
{
    /* FIXME: the reconnect data layout is not measured, so 32-bit data is passed on unconverted */
    void *data = get_ptr( &args );

    return NtUserRemoteReconnect( data );
}

NTSTATUS WINAPI wow64_NtUserRemoteRedrawRectangle( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserRemoteRedrawScreen( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserRemoteShadowCleanup( UINT *args )
{
    void *data = get_ptr( &args );
    ULONG size = get_ulong( &args );

    return NtUserRemoteShadowCleanup( data, size );
}

NTSTATUS WINAPI wow64_NtUserRemoteShadowSetup( UINT *args )
{
    return NtUserRemoteShadowSetup();
}

NTSTATUS WINAPI wow64_NtUserRemoteShadowStart( UINT *args )
{
    void *data = get_ptr( &args );
    ULONG size = get_ulong( &args );

    return NtUserRemoteShadowStart( data, size );
}

NTSTATUS WINAPI wow64_NtUserRemoteShadowStop( UINT *args )
{
    return NtUserRemoteShadowStop();
}

NTSTATUS WINAPI wow64_NtUserRemoteStopScreenUpdates( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserRemoteThinwireStats( UINT *args )
{
    return NtUserRemoteThinwireStats( args[0] );
}

NTSTATUS WINAPI wow64_NtUserRemoveInjectionDevice( UINT *args )
{
    HSYNTHETICPOINTERDEVICE device = get_handle( &args );

    return NtUserRemoveInjectionDevice( device );
}

NTSTATUS WINAPI wow64_NtUserRemoveVisualIdentifier( UINT *args )
{
    return NtUserRemoveVisualIdentifier( args[0] );
}

NTSTATUS WINAPI wow64_NtUserReportInertia( UINT *args )
{
    return NtUserReportInertia( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtUserResolveDesktopForWOW( UINT *args )
{
    return NtUserResolveDesktopForWOW( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSBGetParms( UINT *args )
{
    HWND hwnd = get_handle( &args );
    INT bar = get_ulong( &args );
    void *data = get_ptr( &args );
    SCROLLINFO *info = get_ptr( &args );

    return NtUserSBGetParms( hwnd, bar, data, info );
}

NTSTATUS WINAPI wow64_NtUserScaleSystemMetricForDPIWithoutCache( UINT *args )
{
    return NtUserScaleSystemMetricForDPIWithoutCache( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSendEventMessage( UINT *args )
{
    return NtUserSendEventMessage( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserSendInteractiveControlHapticsReport( UINT *args )
{
    return NtUserSendInteractiveControlHapticsReport( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserSetActivationFilter( UINT *args )
{
    return NtUserSetActivationFilter( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetActiveProcessForMonitor( UINT *args )
{
    return NtUserSetActiveProcessForMonitor( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetAdditionalPowerThrottlingProcess( UINT *args )
{
    HANDLE process = get_handle( &args );
    ULONG throttle = get_ulong( &args );
    void *reserved = get_ptr( &args );

    return NtUserSetAdditionalPowerThrottlingProcess( process, throttle, reserved );
}

NTSTATUS WINAPI wow64_NtUserSetAppImeLevel( UINT *args )
{
    HWND hwnd = get_handle( &args );
    DWORD level = get_ulong( &args );

    return NtUserSetAppImeLevel( hwnd, level );
}

NTSTATUS WINAPI wow64_NtUserSetAutoRotation( UINT *args )
{
    return NtUserSetAutoRotation( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetBridgeWindowChild( UINT *args )
{
    return NtUserSetBridgeWindowChild( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetBrokeredForeground( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetBrokeredForeground( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetCalibrationData( UINT *args )
{
    return NtUserSetCalibrationData( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserSetCancelRotationDelayHintWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetCancelRotationDelayHintWindow( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetCoreWindow( UINT *args )
{
    return NtUserSetCoreWindow( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetCoreWindowPartner( UINT *args )
{
    return NtUserSetCoreWindowPartner( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserSetCoveredWindowStates( UINT *args )
{
    void *states = get_ptr( &args );
    ULONG count = get_ulong( &args );
    void *reserved = get_ptr( &args );

    return NtUserSetCoveredWindowStates( states, count, reserved );
}

NTSTATUS WINAPI wow64_NtUserSetCursorIconDataEx( UINT *args )
{
    return set_cursor_icon_data( args, TRUE );
}

NTSTATUS WINAPI wow64_NtUserSetDesktopColorTransform( UINT *args )
{
    return NtUserSetDesktopColorTransform( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetDesktopVisualInputSink( UINT *args )
{
    return NtUserSetDesktopVisualInputSink( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetDisplayMapping( UINT *args )
{
    return NtUserSetDisplayMapping( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetDpiForWindow( UINT *args )
{
    return NtUserSetDpiForWindow( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetFeatureReportResponse( UINT *args )
{
    HANDLE device = get_handle( &args );
    const INPUT_INJECTION_VALUE *values = get_ptr( &args );
    UINT32 count = get_ulong( &args );

    return NtUserSetFeatureReportResponse( device, values, count );
}

NTSTATUS WINAPI wow64_NtUserSetForegroundRedirectionForActivationObject( UINT *args )
{
    return NtUserSetForegroundRedirectionForActivationObject( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetForegroundWindowForApplication( UINT *args )
{
    HWND hwnd = get_handle( &args );

    return NtUserSetForegroundWindowForApplication( hwnd );
}

NTSTATUS WINAPI wow64_NtUserSetFullscreenMagnifierOffsetsDWMUpdated( UINT *args )
{
    return NtUserSetFullscreenMagnifierOffsetsDWMUpdated( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserSetImeInfoEx( UINT *args )
{
    return NtUserSetImeInfoEx( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetImeOwnerWindow( UINT *args )
{
    HWND ime = get_handle( &args );
    HWND owner = get_handle( &args );

    return NtUserSetImeOwnerWindow( ime, owner );
}

NTSTATUS WINAPI wow64_NtUserSetInformationThread( UINT *args )
{
    /* FIXME: 32-bit callers are refused; the result and the last error of the refusal are not measured */
    return 0;
}

NTSTATUS WINAPI wow64_NtUserSetInputServiceState( UINT *args )
{
    return NtUserSetInputServiceState( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetInteractiveControlFocus( UINT *args )
{
    return NtUserSetInteractiveControlFocus( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserSetInteractiveCtrlRotationAngle( UINT *args )
{
    return NtUserSetInteractiveCtrlRotationAngle( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserSetMagnificationDesktopMagnifierOffsetsDWMUpdated( UINT *args )
{
    return NtUserSetMagnificationDesktopMagnifierOffsetsDWMUpdated( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetManipulationInputTarget( UINT *args )
{
    return NtUserSetManipulationInputTarget( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtUserSetMirrorRendering( UINT *args )
{
    return NtUserSetMirrorRendering( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetModernAppWindow( UINT *args )
{
    HWND hwnd = get_handle( &args );
    HWND partner = get_handle( &args );

    return NtUserSetModernAppWindow( hwnd, partner );
}

NTSTATUS WINAPI wow64_NtUserSetMonitorWorkArea( UINT *args )
{
    return NtUserSetMonitorWorkArea( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetProcessUIAccessZorder( UINT *args )
{
    return NtUserSetProcessUIAccessZorder();
}

NTSTATUS WINAPI wow64_NtUserSetProcessWin32Capabilities( UINT *args )
{
    return NtUserSetProcessWin32Capabilities();
}

NTSTATUS WINAPI wow64_NtUserSetProp2( UINT *args )
{
    HWND hwnd = get_handle( &args );
    void *name = get_ptr( &args );
    HANDLE data = get_handle( &args );

    return NtUserSetProp2( hwnd, name, data );
}

NTSTATUS WINAPI wow64_NtUserSetSensorPresence( UINT *args )
{
    return NtUserSetSensorPresence( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetSharedWindowData( UINT *args )
{
    return NtUserSetSharedWindowData( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserSetShellSpecialWindow( UINT *args )
{
    return NtUserSetShellSpecialWindow();
}

NTSTATUS WINAPI wow64_NtUserSetSystemContentRects( UINT *args )
{
    return NtUserSetSystemContentRects( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetTSFEventState( UINT *args )
{
    return NtUserSetTSFEventState( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetTargetForResourceBrokering( UINT *args )
{
    return NtUserSetTargetForResourceBrokering( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetThreadInputBlocked( UINT *args )
{
    return NtUserSetThreadInputBlocked( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetThreadLayoutHandles( UINT *args )
{
    return NtUserSetThreadLayoutHandles( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetThreadQueueMergeSetting( UINT *args )
{
    return NtUserSetThreadQueueMergeSetting( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserSetUserObjectCapability( UINT *args )
{
    HANDLE object = get_handle( &args );
    ULONG capability = get_ulong( &args );
    ULONG enable = get_ulong( &args );
    void *reserved = get_ptr( &args );

    return NtUserSetUserObjectCapability( object, capability, enable, reserved );
}

NTSTATUS WINAPI wow64_NtUserSetWaitForQueueAttach( UINT *args )
{
    return NtUserSetWaitForQueueAttach( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSetWatermarkStrings( UINT *args )
{
    UNICODE_STRING32 *str32 = get_ptr( &args );
    UNICODE_STRING str;

    return NtUserSetWatermarkStrings( unicode_str_32to64( &str, str32 ));
}

NTSTATUS WINAPI wow64_NtUserSetWindowCompositionAttribute( UINT *args )
{
    HWND hwnd = get_handle( &args );
    const COMPOSITION_REQUEST32 *request32 = get_ptr( &args );
    COMPOSITION_REQUEST request;

    return NtUserSetWindowCompositionAttribute( (ULONG_PTR)hwnd, composition_request_32to64( &request, request32 ) );
}

NTSTATUS WINAPI wow64_NtUserSetWindowCompositionTransition( UINT *args )
{
    return NtUserSetWindowCompositionTransition( args[0], args[1], args[2], args[3], args[4], args[5], args[6] );
}

NTSTATUS WINAPI wow64_NtUserSetWindowMessageCapability( UINT *args )
{
    HWND hwnd = get_handle( &args );
    ULONG message = get_ulong( &args );
    ULONG capability = get_ulong( &args );
    void *reserved = get_ptr( &args );

    return NtUserSetWindowMessageCapability( hwnd, message, capability, reserved );
}

NTSTATUS WINAPI wow64_NtUserSetWindowShowState( UINT *args )
{
    HWND hwnd = get_handle( &args );
    UINT show_state = get_ulong( &args );
    const RECT *rect = get_ptr( &args );
    DWORD flags = get_ulong( &args );

    return NtUserSetWindowShowState( hwnd, show_state, rect, flags );
}

NTSTATUS WINAPI wow64_NtUserShellForegroundBoostProcess( UINT *args )
{
    HANDLE process = get_handle( &args );
    ULONG boost = get_ulong( &args );

    return NtUserShellForegroundBoostProcess( process, boost );
}

NTSTATUS WINAPI wow64_NtUserShellHandwritingDelegateInput( UINT *args )
{
    return NtUserShellHandwritingDelegateInput( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserShellHandwritingHandleDelegatedInput( UINT *args )
{
    return NtUserShellHandwritingHandleDelegatedInput( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserShellHandwritingUndelegateInput( UINT *args )
{
    return NtUserShellHandwritingUndelegateInput( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserShellMigrateWindow( UINT *args )
{
    return NtUserShellMigrateWindow( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserShellRegisterHotKey( UINT *args )
{
    return NtUserShellRegisterHotKey( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserShellSetWindowPos( UINT *args )
{
    return NtUserShellSetWindowPos( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtUserShowStartGlass( UINT *args )
{
    return NtUserShowStartGlass( args[0] );
}

NTSTATUS WINAPI wow64_NtUserShowSystemCursor( UINT *args )
{
    return NtUserShowSystemCursor( args[0] );
}

NTSTATUS WINAPI wow64_NtUserSignalRedirectionStartComplete( UINT *args )
{
    return NtUserSignalRedirectionStartComplete();
}

NTSTATUS WINAPI wow64_NtUserSlicerControl( UINT *args )
{
    return NtUserSlicerControl( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserStopAndEndInertia( UINT *args )
{
    return NtUserStopAndEndInertia( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserTransformPoint( UINT *args )
{
    return NtUserTransformPoint( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserTransformRect( UINT *args )
{
    return NtUserTransformRect( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtUserUndelegateInput( UINT *args )
{
    return NtUserUndelegateInput( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserUnregisterSessionPort( UINT *args )
{
    return NtUserUnregisterSessionPort();
}

NTSTATUS WINAPI wow64_NtUserUnregisterUserApiHook( UINT *args )
{
    return NtUserUnregisterUserApiHook();
}

NTSTATUS WINAPI wow64_NtUserUpdateDefaultDesktopThumbnail( UINT *args )
{
    return NtUserUpdateDefaultDesktopThumbnail( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtUserUpdateInstance( UINT *args )
{
    return NtUserUpdateInstance( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserUpdatePerUserImmEnabling( UINT *args )
{
    return NtUserUpdatePerUserImmEnabling();
}

NTSTATUS WINAPI wow64_NtUserUpdateWindowInputSinkHints( UINT *args )
{
    return NtUserUpdateWindowInputSinkHints( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserUpdateWindowTrackingInfo( UINT *args )
{
    return NtUserUpdateWindowTrackingInfo( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtUserUpdateWindows( UINT *args )
{
    return NtUserUpdateWindows( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUserUserPowerCalloutWorker( UINT *args )
{
    return NtUserUserPowerCalloutWorker();
}

NTSTATUS WINAPI wow64_NtUserValidateTimerCallback( UINT *args )
{
    return NtUserValidateTimerCallback( args[0] );
}

NTSTATUS WINAPI wow64_NtUserWaitForRedirectionStartComplete( UINT *args )
{
    return NtUserWaitForRedirectionStartComplete();
}

NTSTATUS WINAPI wow64_NtUserWakeRITForShutdown( UINT *args )
{
    return NtUserWakeRITForShutdown();
}

NTSTATUS WINAPI wow64_NtUserLockWorkStation( UINT *args )
{
    return NtUserLockWorkStation();
}

NTSTATUS WINAPI wow64_NtUserIsMouseInputEnabled( UINT *args )
{
    return NtUserIsMouseInputEnabled();
}

NTSTATUS WINAPI wow64_NtBindCompositionSurface( UINT *args )
{
    return NtBindCompositionSurface( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtCompositionSetDropTarget( UINT *args )
{
    return NtCompositionSetDropTarget( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtCompositorNotifyExitWindows( UINT *args )
{
    return NtCompositorNotifyExitWindows();
}

NTSTATUS WINAPI wow64_NtConfigureInputSpace( UINT *args )
{
    return NtConfigureInputSpace( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtConfirmCompositionSurfaceIndependentFlipEntry( UINT *args )
{
    return NtConfirmCompositionSurfaceIndependentFlipEntry( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtCreateImplicitCompositionInputSink( UINT *args )
{
    const void *desc = get_ptr( &args );
    ULONG *handle32 = get_ptr( &args );
    HANDLE handle = 0;
    NTSTATUS status = NtCreateImplicitCompositionInputSink( desc, handle32 ? &handle : NULL );

    if (handle32) *handle32 = HandleToULong( handle );
    return status;
}

NTSTATUS WINAPI wow64_NtDCompositionAddCrossDeviceVisualChild( UINT *args )
{
    return NtDCompositionAddCrossDeviceVisualChild( args[0], args[1], args[2], args[3], args[4], args[5], args[6] );
}

NTSTATUS WINAPI wow64_NtDCompositionBeginFrame( UINT *args )
{
    return NtDCompositionBeginFrame( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionBoostCompositorClock( UINT *args )
{
    BOOL enable = get_ulong( &args );

    return NtDCompositionBoostCompositorClock( enable );
}

NTSTATUS WINAPI wow64_NtDCompositionCommitSynchronizationObject( UINT *args )
{
    return NtDCompositionCommitSynchronizationObject( args[0] );
}

NTSTATUS WINAPI wow64_NtDCompositionConfirmFrame( UINT *args )
{
    return NtDCompositionConfirmFrame( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionConnectPipe( UINT *args )
{
    return NtDCompositionConnectPipe( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionCreateAndBindSharedSection( UINT *args )
{
    return NtDCompositionCreateAndBindSharedSection( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtDCompositionCreateBufferCollection( UINT *args )
{
    void *reserved1 = get_ptr( &args );
    void *reserved2 = get_ptr( &args );
    void *reserved3 = get_ptr( &args );
    void *reserved4 = get_ptr( &args );
    void *reserved5 = get_ptr( &args );

    return NtDCompositionCreateBufferCollection( reserved1, reserved2, reserved3, reserved4, reserved5 );
}

NTSTATUS WINAPI wow64_NtDCompositionCreateSharedResourceHandle( UINT *args )
{
    return NtDCompositionCreateSharedResourceHandle( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionCreateSynchronizationObject( UINT *args )
{
    return NtDCompositionCreateSynchronizationObject( args[0] );
}

NTSTATUS WINAPI wow64_NtDCompositionDuplicateHandleToProcess( UINT *args )
{
    return NtDCompositionDuplicateHandleToProcess( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionDuplicateSwapchainHandleToDwm( UINT *args )
{
    return NtDCompositionDuplicateSwapchainHandleToDwm( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionEnableMMCSS( UINT *args )
{
    return NtDCompositionEnableMMCSS( args[0] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetBatchId( UINT *args )
{
    return NtDCompositionGetBatchId( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetChannels( UINT *args )
{
    return NtDCompositionGetChannels( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetConnectionBatch( UINT *args )
{
    return NtDCompositionGetConnectionBatch( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetDeletedResources( UINT *args )
{
    return NtDCompositionGetDeletedResources( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetFrameId( UINT *args )
{
    ULONG type = get_ulong( &args );
    ULONG64 *frame_id = get_ptr( &args );

    return NtDCompositionGetFrameId( type, frame_id );
}

NTSTATUS WINAPI wow64_NtDCompositionGetFrameIdFromBatchId( UINT *args )
{
    return NtDCompositionGetFrameIdFromBatchId( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetFrameLegacyTokens( UINT *args )
{
    return NtDCompositionGetFrameLegacyTokens( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetFrameStatistics( UINT *args )
{
    return NtDCompositionGetFrameStatistics( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetFrameSurfaceUpdates( UINT *args )
{
    return NtDCompositionGetFrameSurfaceUpdates( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionGetStatistics( UINT *args )
{
    ULONG frame_id = get_ulong( &args );
    struct tagCOMPOSITION_FRAME_STATS *stats = get_ptr( &args );
    UINT count = get_ulong( &args );
    struct tagCOMPOSITION_TARGET_ID *targets = get_ptr( &args );
    UINT *actual = get_ptr( &args );

    return NtDCompositionGetStatistics( frame_id, stats, count, targets, actual );
}

NTSTATUS WINAPI wow64_NtDCompositionGetTargetStatistics( UINT *args )
{
    ULONG frame_id = get_ulong( &args );
    const struct tagCOMPOSITION_TARGET_ID *target = get_ptr( &args );
    struct tagCOMPOSITION_TARGET_STATS *stats = get_ptr( &args );

    return NtDCompositionGetTargetStatistics( frame_id, target, stats );
}

NTSTATUS WINAPI wow64_NtDCompositionNotifySuperWetInkWork( UINT *args )
{
    return NtDCompositionNotifySuperWetInkWork( args[0] );
}

NTSTATUS WINAPI wow64_NtDCompositionRegisterThumbnailVisual( UINT *args )
{
    return NtDCompositionRegisterThumbnailVisual( args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8] );
}

NTSTATUS WINAPI wow64_NtDCompositionRegisterVirtualDesktopVisual( UINT *args )
{
    return NtDCompositionRegisterVirtualDesktopVisual( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionReleaseAllResources( UINT *args )
{
    return NtDCompositionReleaseAllResources( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionRemoveCrossDeviceVisualChild( UINT *args )
{
    return NtDCompositionRemoveCrossDeviceVisualChild( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtDCompositionSendDwmLpcMessage( UINT *args )
{
    return NtDCompositionSendDwmLpcMessage( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionSetBlurredWallpaperSurface( UINT *args )
{
    return NtDCompositionSetBlurredWallpaperSurface( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionSetChannelCommitCompletionEvent( UINT *args )
{
    UINT channel = get_ulong( &args );
    HANDLE event = get_handle( &args );
    ULONG_PTR arg = get_ulong( &args );

    return NtDCompositionSetChannelCommitCompletionEvent( channel, event, arg );
}

NTSTATUS WINAPI wow64_NtDCompositionSetChannelConnectionId( UINT *args )
{
    return NtDCompositionSetChannelConnectionId( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtDCompositionSetChildRootVisual( UINT *args )
{
    return NtDCompositionSetChildRootVisual( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionSetDebugCounter( UINT *args )
{
    return NtDCompositionSetDebugCounter( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionSuspendAnimations( UINT *args )
{
    return NtDCompositionSuspendAnimations( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionSyncWait( UINT *args )
{
    void *reserved = get_ptr( &args );

    return NtDCompositionSyncWait( reserved );
}

NTSTATUS WINAPI wow64_NtDCompositionSynchronize( UINT *args )
{
    return NtDCompositionSynchronize( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionTelemetrySetApplicationId( UINT *args )
{
    return NtDCompositionTelemetrySetApplicationId( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtDCompositionUpdatePointerCapture( UINT *args )
{
    return NtDCompositionUpdatePointerCapture( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionWaitForChannel( UINT *args )
{
    return NtDCompositionWaitForChannel( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtDCompositionWaitForCompositorClock( UINT *args )
{
    UINT count = get_ulong( &args );
    const ULONG *handles32 = get_ptr( &args );
    DWORD timeout = get_ulong( &args );
    HANDLE handles[32];
    UINT i;

    if (count > ARRAY_SIZE(handles) || (count && !handles32))
        return NtDCompositionWaitForCompositorClock( count, NULL, timeout );
    for (i = 0; i < count; i++) handles[i] = LongToHandle( handles32[i] );
    return NtDCompositionWaitForCompositorClock( count, count ? handles : NULL, timeout );
}

NTSTATUS WINAPI wow64_NtDesktopCaptureBits( UINT *args )
{
    return NtDesktopCaptureBits( args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7] );
}

NTSTATUS WINAPI wow64_NtDuplicateCompositionInputSink( UINT *args )
{
    HANDLE sink = get_handle( &args );
    ULONG *handle32 = get_ptr( &args );
    HANDLE handle = 0;
    NTSTATUS status = NtDuplicateCompositionInputSink( sink, handle32 ? &handle : NULL );

    if (handle32) *handle32 = HandleToULong( handle );
    return status;
}

NTSTATUS WINAPI wow64_NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport( UINT *args )
{
    return NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkCreateTrackedWorkload( UINT *args )
{
    return NtDxgkCreateTrackedWorkload( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkDestroyTrackedWorkload( UINT *args )
{
    return NtDxgkDestroyTrackedWorkload( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkDispMgrOperation( UINT *args )
{
    return NtDxgkDispMgrOperation( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkDisplayMuxSwitchExecute( UINT *args )
{
    void *reserved = get_ptr( &args );

    return NtDxgkDisplayMuxSwitchExecute( reserved );
}

NTSTATUS WINAPI wow64_NtDxgkDisplayMuxSwitchFinish( UINT *args )
{
    void *reserved = get_ptr( &args );

    return NtDxgkDisplayMuxSwitchFinish( reserved );
}

NTSTATUS WINAPI wow64_NtDxgkDisplayMuxSwitchPrepare( UINT *args )
{
    void *reserved = get_ptr( &args );

    return NtDxgkDisplayMuxSwitchPrepare( reserved );
}

NTSTATUS WINAPI wow64_NtDxgkDisplayPortOperation( UINT *args )
{
    return NtDxgkDisplayPortOperation( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkDuplicateHandle( UINT *args )
{
    return NtDxgkDuplicateHandle( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkEnumProcesses( UINT *args )
{
    return NtDxgkEnumProcesses( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkGetAvailableTrackedWorkloadIndex( UINT *args )
{
    return NtDxgkGetAvailableTrackedWorkloadIndex( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkGetProcessList( UINT *args )
{
    return NtDxgkGetProcessList( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkGetProperties( UINT *args )
{
    return NtDxgkGetProperties( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkGetTrackedWorkloadStatistics( UINT *args )
{
    return NtDxgkGetTrackedWorkloadStatistics( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkPinResources( UINT *args )
{
    return NtDxgkPinResources( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkResetTrackedWorkloadStatistics( UINT *args )
{
    return NtDxgkResetTrackedWorkloadStatistics( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkSetProperties( UINT *args )
{
    return NtDxgkSetProperties( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkUnpinResources( UINT *args )
{
    return NtDxgkUnpinResources( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkUpdateTrackedWorkload( UINT *args )
{
    return NtDxgkUpdateTrackedWorkload( args[0] );
}

NTSTATUS WINAPI wow64_NtDxgkVailConnect( UINT *args )
{
    return NtDxgkVailConnect();
}

NTSTATUS WINAPI wow64_NtDxgkVailDisconnect( UINT *args )
{
    return NtDxgkVailDisconnect();
}

NTSTATUS WINAPI wow64_NtDxgkVailPromoteCompositionSurface( UINT *args )
{
    return NtDxgkVailPromoteCompositionSurface( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtEnableOneCoreTransformMode( UINT *args )
{
    return NtEnableOneCoreTransformMode();
}

NTSTATUS WINAPI wow64_NtFlipObjectAddContent( UINT *args )
{
    return NtFlipObjectAddContent( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtFlipObjectAddPoolBuffer( UINT *args )
{
    return NtFlipObjectAddPoolBuffer( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtFlipObjectConsumerAcquirePresent( UINT *args )
{
    return NtFlipObjectConsumerAcquirePresent( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtFlipObjectConsumerAdjustUsageReference( UINT *args )
{
    return NtFlipObjectConsumerAdjustUsageReference( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectConsumerBeginProcessPresent( UINT *args )
{
    return NtFlipObjectConsumerBeginProcessPresent( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectConsumerEndProcessPresent( UINT *args )
{
    return NtFlipObjectConsumerEndProcessPresent( args[0] );
}

NTSTATUS WINAPI wow64_NtFlipObjectConsumerPostMessage( UINT *args )
{
    return NtFlipObjectConsumerPostMessage( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectConsumerQueryBufferInfo( UINT *args )
{
    return NtFlipObjectConsumerQueryBufferInfo( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtFlipObjectCreate( UINT *args )
{
    return NtFlipObjectCreate( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectDisconnectEndpoint( UINT *args )
{
    return NtFlipObjectDisconnectEndpoint( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectEnablePresentStatisticsType( UINT *args )
{
    return NtFlipObjectEnablePresentStatisticsType( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectOpen( UINT *args )
{
    return NtFlipObjectOpen( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtFlipObjectPresentCancel( UINT *args )
{
    return NtFlipObjectPresentCancel( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectQueryBufferAvailableEvent( UINT *args )
{
    return NtFlipObjectQueryBufferAvailableEvent( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectQueryEndpointConnected( UINT *args )
{
    return NtFlipObjectQueryEndpointConnected( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectQueryLostEvent( UINT *args )
{
    return NtFlipObjectQueryLostEvent( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectQueryNextMessageToProducer( UINT *args )
{
    return NtFlipObjectQueryNextMessageToProducer( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectReadNextMessageToProducer( UINT *args )
{
    return NtFlipObjectReadNextMessageToProducer( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtFlipObjectRemoveContent( UINT *args )
{
    return NtFlipObjectRemoveContent( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectRemovePoolBuffer( UINT *args )
{
    return NtFlipObjectRemovePoolBuffer( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtFlipObjectSetContent( UINT *args )
{
    return NtFlipObjectSetContent( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtHWCursorUpdatePointer( UINT *args )
{
    return NtHWCursorUpdatePointer( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtInputSpaceRegionFromPoint( UINT *args )
{
    return NtInputSpaceRegionFromPoint( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtIsOneCoreTransformMode( UINT *args )
{
    return NtIsOneCoreTransformMode();
}

NTSTATUS WINAPI wow64_NtKSTInitialize( UINT *args )
{
    return NtKSTInitialize( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtKSTWait( UINT *args )
{
    return NtKSTWait();
}

NTSTATUS WINAPI wow64_NtMITAccessibilityTimerNotification( UINT *args )
{
    return NtMITAccessibilityTimerNotification( args[0] );
}

NTSTATUS WINAPI wow64_NtMITActivateInputProcessing( UINT *args )
{
    return NtMITActivateInputProcessing( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtMITConfigureVirtualTouchpad( UINT *args )
{
    return NtMITConfigureVirtualTouchpad( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtMITCoreMsgKOpenConnectionTo( UINT *args )
{
    return NtMITCoreMsgKOpenConnectionTo( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtMITDeactivateInputProcessing( UINT *args )
{
    return NtMITDeactivateInputProcessing();
}

NTSTATUS WINAPI wow64_NtMITDisableMouseIntercept( UINT *args )
{
    return NtMITDisableMouseIntercept();
}

NTSTATUS WINAPI wow64_NtMITDispatchCompletion( UINT *args )
{
    return NtMITDispatchCompletion( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtMITEnableMouseIntercept( UINT *args )
{
    return NtMITEnableMouseIntercept( args[0] );
}

NTSTATUS WINAPI wow64_NtMITGetCursorUpdateHandle( UINT *args )
{
    return NtMITGetCursorUpdateHandle();
}

NTSTATUS WINAPI wow64_NtMITInitMinuserThread( UINT *args )
{
    return NtMITInitMinuserThread( args[0] );
}

NTSTATUS WINAPI wow64_NtMITMinuserSetInputTransformOffset( UINT *args )
{
    return NtMITMinuserSetInputTransformOffset( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtMITMinuserWindowDestroyed( UINT *args )
{
    return NtMITMinuserWindowDestroyed( args[0] );
}

NTSTATUS WINAPI wow64_NtMITPostMouseInputMessage( UINT *args )
{
    return NtMITPostMouseInputMessage( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtMITPostThreadEventMessage( UINT *args )
{
    return NtMITPostThreadEventMessage( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtMITPostWindowEventMessage( UINT *args )
{
    return NtMITPostWindowEventMessage( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtMITPrepareReceiveInputMessage( UINT *args )
{
    return NtMITPrepareReceiveInputMessage( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtMITPrepareSendInputMessage( UINT *args )
{
    return NtMITPrepareSendInputMessage( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtMITProcessDelegateCapturedPointers( UINT *args )
{
    return NtMITProcessDelegateCapturedPointers( args[0] );
}

NTSTATUS WINAPI wow64_NtMITSetInputCallbacks( UINT *args )
{
    return NtMITSetInputCallbacks( args[0] );
}

NTSTATUS WINAPI wow64_NtMITSetInputDelegationMode( UINT *args )
{
    return NtMITSetInputDelegationMode( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtMITSetInputObservationState( UINT *args )
{
    return NtMITSetInputObservationState( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtMITSetKeyboardInputRoutingPolicy( UINT *args )
{
    return NtMITSetKeyboardInputRoutingPolicy( args[0] );
}

NTSTATUS WINAPI wow64_NtMITSetKeyboardOverriderState( UINT *args )
{
    return NtMITSetKeyboardOverriderState( args[0] );
}

NTSTATUS WINAPI wow64_NtMITSetLastInputRecipient( UINT *args )
{
    return NtMITSetLastInputRecipient( args[0] );
}

NTSTATUS WINAPI wow64_NtMITSynthesizeKeyboardInput( UINT *args )
{
    return NtMITSynthesizeKeyboardInput( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtMITSynthesizeMouseInput( UINT *args )
{
    return NtMITSynthesizeMouseInput( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtMITSynthesizeTouchInput( UINT *args )
{
    return NtMITSynthesizeTouchInput( args[0] );
}

NTSTATUS WINAPI wow64_NtMITUninitMinuserThread( UINT *args )
{
    return NtMITUninitMinuserThread();
}

NTSTATUS WINAPI wow64_NtMITUpdateInputGlobals( UINT *args )
{
    return NtMITUpdateInputGlobals( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtMapVisualRelativePoints( UINT *args )
{
    return NtMapVisualRelativePoints( args[0], args[1], args[2], args[3], args[4], args[5], args[6] );
}

NTSTATUS WINAPI wow64_NtMinGetInputTransform( UINT *args )
{
    return NtMinGetInputTransform( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtMinInteropCoreMessagingWithInput( UINT *args )
{
    return NtMinInteropCoreMessagingWithInput( args[0] );
}

NTSTATUS WINAPI wow64_NtMinQPeekForInput( UINT *args )
{
    return NtMinQPeekForInput( args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8] );
}

NTSTATUS WINAPI wow64_NtMinQSuspendInputProcessing( UINT *args )
{
    return NtMinQSuspendInputProcessing( args[0] );
}

NTSTATUS WINAPI wow64_NtMinQUpdateWakeMask( UINT *args )
{
    return NtMinQUpdateWakeMask( args[0] );
}

NTSTATUS WINAPI wow64_NtModerncoreBeginLayoutUpdate( UINT *args )
{
    return NtModerncoreBeginLayoutUpdate( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtModerncoreCreateDCompositionHwndTarget( UINT *args )
{
    return NtModerncoreCreateDCompositionHwndTarget( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtModerncoreCreateGDIHwndTarget( UINT *args )
{
    return NtModerncoreCreateGDIHwndTarget( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtModerncoreDestroyDCompositionHwndTarget( UINT *args )
{
    return NtModerncoreDestroyDCompositionHwndTarget( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtModerncoreDestroyGDIHwndTarget( UINT *args )
{
    return NtModerncoreDestroyGDIHwndTarget( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtModerncoreEnableResizeLayoutSynchronization( UINT *args )
{
    return NtModerncoreEnableResizeLayoutSynchronization( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtModerncoreGetNavigationWindowVisual( UINT *args )
{
    return NtModerncoreGetNavigationWindowVisual( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtModerncoreGetResizeDCompositionSynchronizationObject( UINT *args )
{
    return NtModerncoreGetResizeDCompositionSynchronizationObject( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtModerncoreGetWindowContentVisual( UINT *args )
{
    return NtModerncoreGetWindowContentVisual( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtModerncoreIdleTimerThread( UINT *args )
{
    return NtModerncoreIdleTimerThread();
}

NTSTATUS WINAPI wow64_NtModerncoreIsResizeLayoutSynchronizationEnabled( UINT *args )
{
    return NtModerncoreIsResizeLayoutSynchronizationEnabled( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtModerncoreProcessConnect( UINT *args )
{
    return NtModerncoreProcessConnect( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtModerncoreRegisterEnhancedNavigationWindowHandle( UINT *args )
{
    return NtModerncoreRegisterEnhancedNavigationWindowHandle( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtModerncoreRegisterNavigationWindowHandle( UINT *args )
{
    return NtModerncoreRegisterNavigationWindowHandle( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtModerncoreSetNavigationServiceSid( UINT *args )
{
    return NtModerncoreSetNavigationServiceSid( args[0] );
}

NTSTATUS WINAPI wow64_NtModerncoreUnregisterNavigationWindowHandle( UINT *args )
{
    return NtModerncoreUnregisterNavigationWindowHandle( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtNotifyPresentToCompositionSurface( UINT *args )
{
    return NtNotifyPresentToCompositionSurface( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtOpenCompositionSurfaceDirtyRegion( UINT *args )
{
    return NtOpenCompositionSurfaceDirtyRegion( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtOpenCompositionSurfaceRealizationInfo( UINT *args )
{
    return NtOpenCompositionSurfaceRealizationInfo( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtOpenCompositionSurfaceSectionInfo( UINT *args )
{
    return NtOpenCompositionSurfaceSectionInfo( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtQueryCompositionInputIsImplicit( UINT *args )
{
    HANDLE sink = get_handle( &args );
    BOOL *implicit = get_ptr( &args );

    return NtQueryCompositionInputIsImplicit( sink, implicit );
}

NTSTATUS WINAPI wow64_NtQueryCompositionInputQueueAndTransform( UINT *args )
{
    return NtQueryCompositionInputQueueAndTransform( args[0], args[1], args[2], args[3] );
}

/* TODO: the 32-bit layout of the description */
NTSTATUS WINAPI wow64_NtQueryCompositionInputSink( UINT *args )
{
    HANDLE sink = get_handle( &args );
    void *desc = get_ptr( &args );

    return NtQueryCompositionInputSink( sink, desc );
}

NTSTATUS WINAPI wow64_NtQueryCompositionInputSinkLuid( UINT *args )
{
    HANDLE sink = get_handle( &args );
    LUID *luid = get_ptr( &args );

    return NtQueryCompositionInputSinkLuid( sink, luid );
}

NTSTATUS WINAPI wow64_NtQueryCompositionInputSinkViewId( UINT *args )
{
    HANDLE sink = get_handle( &args );
    ULONGLONG *view_id = get_ptr( &args );

    return NtQueryCompositionInputSinkViewId( sink, view_id );
}

NTSTATUS WINAPI wow64_NtQueryCompositionSurfaceBinding( UINT *args )
{
    return NtQueryCompositionSurfaceBinding( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtQueryCompositionSurfaceFrameRate( UINT *args )
{
    return NtQueryCompositionSurfaceFrameRate( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtQueryCompositionSurfaceHDRMetaData( UINT *args )
{
    return NtQueryCompositionSurfaceHDRMetaData( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtQueryCompositionSurfaceRenderingRealization( UINT *args )
{
    return NtQueryCompositionSurfaceRenderingRealization( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtQueryCompositionSurfaceStatistics( UINT *args )
{
    return NtQueryCompositionSurfaceStatistics( args[0], args[1] );
}

typedef struct
{
    DWORD dwDevicePropType;
    union
    {
        RIM_KEYBOARD_ATTRIBUTES keyboard;
        RIM_MOUSE_ATTRIBUTES mouse;
        RIM_HID_ATTRIBUTES hid;
        struct
        {
            ULONG cbBufferSize;
            ULONG pData;
        } pnpInstancePath;
        struct
        {
            ULONG PointerDevice;
        } pointer;
        RIM_DEVICE_ATTRIBUTES device;
    } u;
} RIMDEVICEPROPERTIES32;

static RIMDEVICEPROPERTIES *rim_properties_32to64( RIMDEVICEPROPERTIES *props, const RIMDEVICEPROPERTIES32 *props32 )
{
    if (!props32) return NULL;
    memset( props, 0, sizeof(*props) );
    props->dwDevicePropType = props32->dwDevicePropType;
    switch (props32->dwDevicePropType)
    {
    case RIM_DEVICE_PROP_KEYBOARD:
        props->keyboard = props32->u.keyboard;
        break;
    case RIM_DEVICE_PROP_MOUSE:
        props->mouse = props32->u.mouse;
        break;
    case RIM_DEVICE_PROP_HID:
        props->hid = props32->u.hid;
        break;
    case RIM_DEVICE_PROP_PNP_INSTANCE_PATH:
        props->pnpInstancePath.cbBufferSize = props32->u.pnpInstancePath.cbBufferSize;
        props->pnpInstancePath.pData = ULongToPtr( props32->u.pnpInstancePath.pData );
        break;
    case RIM_DEVICE_PROP_POINTER:
        props->pointer.PointerDevice = LongToHandle( props32->u.pointer.PointerDevice );
        break;
    case RIM_DEVICE_PROP_DEVICE:
        props->device = props32->u.device;
        break;
    }
    return props;
}

static void rim_properties_64to32( const RIMDEVICEPROPERTIES *props, RIMDEVICEPROPERTIES32 *props32 )
{
    props32->dwDevicePropType = props->dwDevicePropType;
    switch (props->dwDevicePropType)
    {
    case RIM_DEVICE_PROP_KEYBOARD:
        props32->u.keyboard = props->keyboard;
        break;
    case RIM_DEVICE_PROP_MOUSE:
        props32->u.mouse = props->mouse;
        break;
    case RIM_DEVICE_PROP_HID:
        props32->u.hid = props->hid;
        break;
    case RIM_DEVICE_PROP_PNP_INSTANCE_PATH:
        props32->u.pnpInstancePath.cbBufferSize = props->pnpInstancePath.cbBufferSize;
        props32->u.pnpInstancePath.pData = PtrToUlong( props->pnpInstancePath.pData );
        break;
    case RIM_DEVICE_PROP_POINTER:
        props32->u.pointer.PointerDevice = HandleToUlong( props->pointer.PointerDevice );
        break;
    case RIM_DEVICE_PROP_DEVICE:
        props32->u.device = props->device;
        break;
    }
}

NTSTATUS WINAPI wow64_NtRIMAddInputObserver( UINT *args )
{
    void *buffer = get_ptr( &args );
    DWORD size = get_ulong( &args );
    HANDLE event = get_handle( &args );
    DWORD input_type = get_ulong( &args );
    DWORD usage_page = get_ulong( &args );
    DWORD usage = get_ulong( &args );
    DWORD flags = get_ulong( &args );
    ULONG *observer32 = get_ptr( &args );
    HANDLE observer = 0;
    NTSTATUS status;

    status = NtRIMAddInputObserver( buffer, size, event, input_type, usage_page, usage, flags,
                                    observer32 ? &observer : NULL );
    if (!status && observer32) *observer32 = HandleToUlong( observer );
    return status;
}

NTSTATUS WINAPI wow64_NtRIMAreSiblingDevices( UINT *args )
{
    HANDLE first = get_handle( &args );
    HANDLE second = get_handle( &args );
    BOOL *siblings = get_ptr( &args );

    return NtRIMAreSiblingDevices( first, second, siblings );
}

NTSTATUS WINAPI wow64_NtRIMDeviceIoControl( UINT *args )
{
    HANDLE rim = get_handle( &args );
    HANDLE device = get_handle( &args );
    DWORD code = get_ulong( &args );
    void *in = get_ptr( &args );
    DWORD in_size = get_ulong( &args );
    void *out = get_ptr( &args );
    DWORD out_size = get_ulong( &args );
    DWORD *returned = get_ptr( &args );
    BOOL internal = get_ulong( &args );

    return NtRIMDeviceIoControl( rim, device, code, in, in_size, out, out_size, returned, internal );
}

NTSTATUS WINAPI wow64_NtRIMEnableMonitorMappingForDevice( UINT *args )
{
    HANDLE rim = get_handle( &args );
    HANDLE device = get_handle( &args );
    ULONG *monitor32 = get_ptr( &args );
    HMONITOR monitor = 0;
    NTSTATUS status;

    status = NtRIMEnableMonitorMappingForDevice( rim, device, monitor32 ? &monitor : NULL );
    if (!status && monitor32) *monitor32 = HandleToUlong( monitor );
    return status;
}

NTSTATUS WINAPI wow64_NtRIMFreeInputBuffer( UINT *args )
{
    HANDLE rim = get_handle( &args );
    void *buffer = get_ptr( &args );

    return NtRIMFreeInputBuffer( rim, buffer );
}

NTSTATUS WINAPI wow64_NtRIMGetDevicePreparsedData( UINT *args )
{
    HANDLE rim = get_handle( &args );
    HANDLE device = get_handle( &args );
    void *buffer = get_ptr( &args );
    DWORD *size = get_ptr( &args );

    return NtRIMGetDevicePreparsedData( rim, device, buffer, size );
}

NTSTATUS WINAPI wow64_NtRIMGetDevicePreparsedDataLockfree( UINT *args )
{
    HANDLE device = get_handle( &args );
    void *buffer = get_ptr( &args );
    DWORD *size = get_ptr( &args );

    return NtRIMGetDevicePreparsedDataLockfree( device, buffer, size );
}

NTSTATUS WINAPI wow64_NtRIMGetDeviceProperties( UINT *args )
{
    HANDLE rim = get_handle( &args );
    HANDLE device = get_handle( &args );
    RIMDEVICEPROPERTIES32 *props32 = get_ptr( &args );
    RIMDEVICEPROPERTIES props;
    NTSTATUS status;

    status = NtRIMGetDeviceProperties( rim, device, rim_properties_32to64( &props, props32 ));
    if ((!status || status == STATUS_BUFFER_TOO_SMALL) && props32) rim_properties_64to32( &props, props32 );
    return status;
}

NTSTATUS WINAPI wow64_NtRIMGetDevicePropertiesLockfree( UINT *args )
{
    HANDLE device = get_handle( &args );
    RIMDEVICEPROPERTIES32 *props32 = get_ptr( &args );
    RIMDEVICEPROPERTIES props;
    NTSTATUS status;

    status = NtRIMGetDevicePropertiesLockfree( device, rim_properties_32to64( &props, props32 ));
    if ((!status || status == STATUS_BUFFER_TOO_SMALL) && props32) rim_properties_64to32( &props, props32 );
    return status;
}

NTSTATUS WINAPI wow64_NtRIMGetPhysicalDeviceRect( UINT *args )
{
    HANDLE rim = get_handle( &args );
    HANDLE device = get_handle( &args );
    RECT *rect = get_ptr( &args );

    return NtRIMGetPhysicalDeviceRect( rim, device, rect );
}

NTSTATUS WINAPI wow64_NtRIMGetSourceProcessId( UINT *args )
{
    HANDLE rim = get_handle( &args );
    HANDLE device = get_handle( &args );
    DWORD *pid = get_ptr( &args );

    return NtRIMGetSourceProcessId( rim, device, pid );
}

NTSTATUS WINAPI wow64_NtRIMObserveNextInput( UINT *args )
{
    HANDLE observer = get_handle( &args );

    return NtRIMObserveNextInput( observer );
}

NTSTATUS WINAPI wow64_NtRIMOnAsyncPnpWorkNotification( UINT *args )
{
    HANDLE rim = get_handle( &args );

    return NtRIMOnAsyncPnpWorkNotification( rim );
}

NTSTATUS WINAPI wow64_NtRIMOnPnpNotification( UINT *args )
{
    HANDLE rim = get_handle( &args );

    return NtRIMOnPnpNotification( rim );
}

NTSTATUS WINAPI wow64_NtRIMOnTimerNotification( UINT *args )
{
    HANDLE rim = get_handle( &args );

    return NtRIMOnTimerNotification( rim );
}

NTSTATUS WINAPI wow64_NtRIMQueryDevicePath( UINT *args )
{
    UNICODE_STRING32 *path32 = get_ptr( &args );
    ULONG *device32 = get_ptr( &args );
    UNICODE_STRING path;
    HANDLE device = 0;
    NTSTATUS status;

    status = NtRIMQueryDevicePath( unicode_str_32to64( &path, path32 ), device32 ? &device : NULL );
    if (!status && device32) *device32 = HandleToUlong( device );
    return status;
}

NTSTATUS WINAPI wow64_NtRIMReadInput( UINT *args )
{
    HANDLE rim = get_handle( &args );
    ULONG *buffer32 = get_ptr( &args );
    ULONG length = get_ulong( &args );
    HANDLE event = get_handle( &args );
    ULONG *device32 = get_ptr( &args );
    DWORD *input_type = get_ptr( &args );
    IO_STATUS_BLOCK32 *iosb32 = get_ptr( &args );
    IO_STATUS_BLOCK iosb;
    void *buffer = NULL;
    HANDLE device = 0;
    NTSTATUS status;

    if (buffer32) buffer = ULongToPtr( *buffer32 );
    status = NtRIMReadInput( rim, buffer32 ? &buffer : NULL, length, event, device32 ? &device : NULL,
                             input_type, iosb32 ? &iosb : NULL );
    if (status) return status;
    *buffer32 = PtrToUlong( buffer );
    *device32 = HandleToUlong( device );
    iosb32->Status = iosb.Status;
    iosb32->Information = iosb.Information;
    return status;
}

NTSTATUS WINAPI wow64_NtRIMRegisterForInputEx( UINT *args )
{
    DWORD input_types = get_ulong( &args );
    UNICODE_STRING32 *name32 = get_ptr( &args );
    DWORD count = get_ulong( &args );
    RIM_USAGE_AND_PAGE *usages = get_ptr( &args );
    HANDLE pnp_event = get_handle( &args );
    HANDLE timer = get_handle( &args );
    HANDLE async_work = get_handle( &args );
    void *context = get_ptr( &args );
    RIMDEVCHANGECALLBACKPROC callback = get_ptr( &args );
    ULONG *rim32 = get_ptr( &args );
    UNICODE_STRING name;
    HANDLE rim = 0;
    NTSTATUS status;

    status = NtRIMRegisterForInputEx( input_types, unicode_str_32to64( &name, name32 ), count, usages, pnp_event,
                                      timer, async_work, context, callback, rim32 ? &rim : NULL );
    if (!status && rim32) *rim32 = HandleToUlong( rim );
    return status;
}

NTSTATUS WINAPI wow64_NtRIMRemoveInputObserver( UINT *args )
{
    HANDLE observer = get_handle( &args );

    return NtRIMRemoveInputObserver( observer );
}

NTSTATUS WINAPI wow64_NtRIMSetDeadzoneRotation( UINT *args )
{
    ULONG rotation = get_ulong( &args );

    return NtRIMSetDeadzoneRotation( rotation );
}

NTSTATUS WINAPI wow64_NtRIMSetExtendedDeviceProperty( UINT *args )
{
    HANDLE device = get_handle( &args );
    void *property = get_ptr( &args );
    DWORD size = get_ulong( &args );

    return NtRIMSetExtendedDeviceProperty( device, property, size );
}

NTSTATUS WINAPI wow64_NtRIMSetTestModeStatus( UINT *args )
{
    BOOL test_mode = get_ulong( &args );

    return NtRIMSetTestModeStatus( test_mode );
}

NTSTATUS WINAPI wow64_NtRIMUnregisterForInput( UINT *args )
{
    HANDLE rim = get_handle( &args );

    return NtRIMUnregisterForInput( rim );
}

NTSTATUS WINAPI wow64_NtRIMUpdateInputObserverRegistration( UINT *args )
{
    HANDLE observer = get_handle( &args );
    DWORD flags = get_ulong( &args );
    void *buffer = get_ptr( &args );
    DWORD size = get_ulong( &args );

    return NtRIMUpdateInputObserverRegistration( observer, flags, buffer, size );
}

NTSTATUS WINAPI wow64_NtSetCompositionSurfaceAnalogExclusive( UINT *args )
{
    return NtSetCompositionSurfaceAnalogExclusive( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtSetCompositionSurfaceBufferUsage( UINT *args )
{
    return NtSetCompositionSurfaceBufferUsage( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtSetCompositionSurfaceDirectFlipState( UINT *args )
{
    return NtSetCompositionSurfaceDirectFlipState( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtSetCompositionSurfaceIndependentFlipInfo( UINT *args )
{
    return NtSetCompositionSurfaceIndependentFlipInfo( args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7] );
}

NTSTATUS WINAPI wow64_NtSetCompositionSurfaceStatistics( UINT *args )
{
    return NtSetCompositionSurfaceStatistics( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtSetCursorInputSpace( UINT *args )
{
    return NtSetCursorInputSpace( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtSetPointerDeviceInputSpace( UINT *args )
{
    return NtSetPointerDeviceInputSpace( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtSetShellCursorState( UINT *args )
{
    return NtSetShellCursorState( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtTokenManagerConfirmOutstandingAnalogToken( UINT *args )
{
    return NtTokenManagerConfirmOutstandingAnalogToken();
}

NTSTATUS WINAPI wow64_NtTokenManagerCreateCompositionTokenHandle( UINT *args )
{
    return NtTokenManagerCreateCompositionTokenHandle( args[0], args[1], args[2], args[3], args[4], args[5] );
}

NTSTATUS WINAPI wow64_NtTokenManagerCreateFlipObjectReturnTokenHandle( UINT *args )
{
    return NtTokenManagerCreateFlipObjectReturnTokenHandle( args[0], args[1], args[2] );
}

NTSTATUS WINAPI wow64_NtTokenManagerCreateFlipObjectTokenHandle( UINT *args )
{
    return NtTokenManagerCreateFlipObjectTokenHandle( args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8] );
}

NTSTATUS WINAPI wow64_NtTokenManagerGetAnalogExclusiveSurfaceUpdates( UINT *args )
{
    return NtTokenManagerGetAnalogExclusiveSurfaceUpdates( args[0], args[1], args[2], args[3], args[4] );
}

NTSTATUS WINAPI wow64_NtTokenManagerGetAnalogExclusiveTokenEvent( UINT *args )
{
    return NtTokenManagerGetAnalogExclusiveTokenEvent( args[0] );
}

NTSTATUS WINAPI wow64_NtTokenManagerOpenSectionAndEvents( UINT *args )
{
    return NtTokenManagerOpenSectionAndEvents( args[0], args[1], args[2], args[3] );
}

NTSTATUS WINAPI wow64_NtTokenManagerThread( UINT *args )
{
    return NtTokenManagerThread( args[0] );
}

NTSTATUS WINAPI wow64_NtUnBindCompositionSurface( UINT *args )
{
    return NtUnBindCompositionSurface( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtUpdateInputSinkTransforms( UINT *args )
{
    return NtUpdateInputSinkTransforms( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtValidateCompositionSurfaceHandle( UINT *args )
{
    return NtValidateCompositionSurfaceHandle( args[0], args[1] );
}

NTSTATUS WINAPI wow64_NtVisualCaptureBits( UINT *args )
{
    return NtVisualCaptureBits( args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8] );
}

NTSTATUS WINAPI wow64_NtUserPlayEventSound( UINT *args )
{
    return NtUserPlayEventSound( args[0] );
}

NTSTATUS WINAPI wow64_NtUserDoSoundConnect( UINT *args )
{
    return NtUserDoSoundConnect();
}

NTSTATUS WINAPI wow64_NtUserDoSoundDisconnect( UINT *args )
{
    return NtUserDoSoundDisconnect();
}

NTSTATUS WINAPI wow64_NtUserTraceLoggingSendMixedModeTelemetry( UINT *args )
{
    return NtUserTraceLoggingSendMixedModeTelemetry();
}
