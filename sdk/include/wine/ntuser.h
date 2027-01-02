/*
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

#ifndef _NTUSER_
#define _NTUSER_

#include <winuser.h>
#include <wingdi.h>
#include <imm.h>
#include <immdev.h>
#include <shellapi.h>
#ifdef __LIBERNT__
#include <wine/winternl.h>
#else
#include <winternl.h>
#endif

#ifndef W32KAPI
# if defined(__LIBERNT__) && defined(_W32KCLIENT_)
#  define W32KAPI
# elif defined(_WIN32U_) || defined(WINE_UNIX_LIB)
#  define W32KAPI DECLSPEC_EXPORT
# else
#  define W32KAPI DECLSPEC_IMPORT
# endif
#endif

/* avoid including shellscalingapi.h */
typedef enum MONITOR_DPI_TYPE
{
    MDT_EFFECTIVE_DPI   = 0,
    MDT_ANGULAR_DPI     = 1,
    MDT_RAW_DPI         = 2,
    MDT_DEFAULT         = MDT_EFFECTIVE_DPI,
} MONITOR_DPI_TYPE;

typedef NTSTATUS (WINAPI *ntuser_callback)( void *args, ULONG len );
NTSYSAPI NTSTATUS KeUserModeCallback( ULONG id, const void *args, ULONG len, void **ret_ptr, ULONG *ret_len );

struct user_entry
{
    ULONG64 offset;   /* shared user object offset */
    ULONG   tid;      /* owner thread id */
    ULONG   pid;      /* owner process id */
    ULONG64 id;       /* shared user object id */
    union
    {
        struct
        {
            USHORT type;       /* object type (0 if free) */
            USHORT generation; /* generation counter */
        };
        LONG64 uniq;
    };
};

#define MAX_USER_HANDLES ((LAST_USER_HANDLE - FIRST_USER_HANDLE + 1) >> 1)

/* KernelCallbackTable codes, not compatible with Windows.
   All of these functions must live inside user32.dll. Overwatch 2's
   KiUserCallbackDispatcher hook verifies this and prevents the callback from
   running if that check fails. */

#define ALL_USER32_CALLBACKS \
    USER32_CALLBACK_ENTRY(CallDispatchCallback) \
    USER32_CALLBACK_ENTRY(CallEnumDisplayMonitor) \
    USER32_CALLBACK_ENTRY(CallSendAsyncCallback) \
    USER32_CALLBACK_ENTRY(CallWinEventHook) \
    USER32_CALLBACK_ENTRY(CallWinProc) \
    USER32_CALLBACK_ENTRY(CallWindowsHook) \
    USER32_CALLBACK_ENTRY(CopyImage) \
    USER32_CALLBACK_ENTRY(DrawNonClientButton) \
    USER32_CALLBACK_ENTRY(DrawScrollBar) \
    USER32_CALLBACK_ENTRY(DrawText) \
    USER32_CALLBACK_ENTRY(FreeCachedClipboardData) \
    USER32_CALLBACK_ENTRY(ImmProcessKey) \
    USER32_CALLBACK_ENTRY(ImmTranslateMessage) \
    USER32_CALLBACK_ENTRY(InitBuiltinClasses) \
    USER32_CALLBACK_ENTRY(LoadDriver) \
    USER32_CALLBACK_ENTRY(LoadImage) \
    USER32_CALLBACK_ENTRY(LoadSysMenu) \
    USER32_CALLBACK_ENTRY(PostDDEMessage) \
    USER32_CALLBACK_ENTRY(RenderSynthesizedFormat) \
    USER32_CALLBACK_ENTRY(UnpackDDEMessage) \
    USER32_CALLBACK_ENTRY(DragDropEnter) \
    USER32_CALLBACK_ENTRY(DragDropLeave) \
    USER32_CALLBACK_ENTRY(DragDropDrag) \
    USER32_CALLBACK_ENTRY(DragDropDrop) \
    USER32_CALLBACK_ENTRY(DragDropPost) \
    USER32_CALLBACK_ENTRY(LoadWallpaper) \
    USER32_CALLBACK_ENTRY(LoadCursorFile) \
    USER32_CALLBACK_ENTRY(LoadApiHookModule) \
    USER32_CALLBACK_ENTRY(RimDeviceChange) \
    USER32_CALLBACK_ENTRY(DelegateProc) \
    USER32_CALLBACK_ENTRY(LanguageCodePage) \
    USER32_CALLBACK_ENTRY(ClientThreadSetup)

enum
{
#define USER32_CALLBACK_ENTRY(name) NtUser##name,
    ALL_USER32_CALLBACKS
#undef USER32_CALLBACK_ENTRY
    NtUserCallCount = 256
};

/* NtUserCallDispatchCallback params */
struct dispatch_callback_params
{
    UINT64 callback;
};

static inline NTSTATUS KeUserDispatchCallback( const struct dispatch_callback_params *params, ULONG len,
                                               void **ret_ptr, ULONG *ret_len )
{
    if (!params->callback) return STATUS_ENTRYPOINT_NOT_FOUND;
    return KeUserModeCallback( NtUserCallDispatchCallback, params, len, ret_ptr, ret_len );
}

/* TEB thread info, not compatible with Windows */
struct ntuser_thread_info
{
#ifdef __LIBERNT__
    UINT64         client_header[4];  /* the first members of the Windows CLIENTINFO */
#endif
    UINT64         driver_data;       /* driver-specific data */
    DWORD          message_time;      /* value for GetMessageTime */
    DWORD          message_pos;       /* value for GetMessagePos */
    UINT64         message_extra;     /* value for GetMessageExtraInfo */
    INPUT_MESSAGE_SOURCE msg_source;  /* Message source for current message */
    WORD           recursion_count;   /* SendMessage recursion counter */
#ifdef __LIBERNT__
    WORD           dpi_hosting;       /* DPI_HOSTING_BEHAVIOR of the windows the thread creates */
#endif
    UINT           receive_flags;     /* currently received message flags */
    UINT           top_window;        /* desktop window */
    UINT           msg_window;        /* HWND_MESSAGE parent window */
    UINT           dpi_context;       /* DPI awareness context */
    UINT           default_imc;       /* default input context */
    UINT64         client_imm;        /* client IMM thread info */
    UINT64         wmchar_data;       /* client data for WM_CHAR mappings */
};

static inline struct ntuser_thread_info *NtUserGetThreadInfo(void)
{
#ifndef _WIN64
    if (NtCurrentTeb()->GdiBatchCount)
    {
        TEB64 *teb64 = (TEB64 *)(UINT_PTR)NtCurrentTeb()->GdiBatchCount;
        return (struct ntuser_thread_info *)teb64->Win32ClientInfo;
    }
#endif
    return (struct ntuser_thread_info *)NtCurrentTeb()->Win32ClientInfo;
}

/* NtUserCallEnumDisplayMonitor params */
struct enum_display_monitor_params
{
    MONITORENUMPROC proc;
    HMONITOR monitor;
    HDC hdc;
    RECT rect;
    LPARAM lparam;
};

/* NtUserCallSendAsyncCallback params */
struct send_async_params
{
    SENDASYNCPROC callback;
    HWND hwnd;
    UINT msg;
    ULONG_PTR data;
    LRESULT result;
};

/* NtUserCallWinEventHook params */
struct win_event_hook_params
{
    DWORD event;
    HWND hwnd;
    LONG object_id;
    LONG child_id;
    void *handle;
    DWORD tid;
    DWORD time;
    WINEVENTPROC proc;
    WCHAR module[MAX_PATH];
};

/* type of message-sending functions that need special WM_CHAR handling */
enum wm_char_mapping
{
    WMCHAR_MAP_POSTMESSAGE,
    WMCHAR_MAP_SENDMESSAGE,
    WMCHAR_MAP_SENDMESSAGETIMEOUT,
    WMCHAR_MAP_RECVMESSAGE,
    WMCHAR_MAP_DISPATCHMESSAGE,
    WMCHAR_MAP_CALLWINDOWPROC,
    WMCHAR_MAP_ISDIALOGMESSAGE,
    WMCHAR_MAP_COUNT,
    WMCHAR_MAP_NOMAPPING = WMCHAR_MAP_COUNT,
    WMCHAR_MAP_TIMERPROC /* not a window procedure but a timer procedure */
};

/* NtUserCallWindowProc params */
struct win_proc_params
{
    WNDPROC func;
    HWND hwnd;
    UINT msg;
    WPARAM wparam;
    LPARAM lparam;
    BOOL ansi;
    BOOL ansi_dst;
    enum wm_char_mapping mapping;
    UINT dpi_context;
    WNDPROC procA;
    WNDPROC procW;
};

/* NtUserCallWindowsHook params */
struct win_hook_params
{
    void *proc;
    void *handle;
    DWORD pid;
    DWORD tid;
    int id;
    int code;
    WPARAM wparam;
    LPARAM lparam;
    BOOL prev_unicode;
    BOOL next_unicode;
    WCHAR module[1];
};

/* NtUserCopyImage params */
struct copy_image_params
{
    HANDLE hwnd;
    UINT type;
    INT dx;
    INT dy;
    UINT flags;
};

/* NtUserDrawText params */
struct draw_text_params
{
    HDC hdc;
    int count;
    RECT rect;
    UINT flags;
    WCHAR str[1];
};
struct draw_text_result
{
    int height;
    RECT rect;
};

/* NtUserFreeCachedClipboardData params */
struct free_cached_data_params
{
    UINT format;
    HANDLE handle;
};

/* NtUserImmProcessKey params */
struct imm_process_key_params
{
    HWND hwnd;
    HKL hkl;
    UINT vkey;
    LPARAM key_data;
};

/* NtUserImmTranslateMessage params */
struct imm_translate_message_params
{
    HWND hwnd;
    UINT msg;
    WPARAM wparam;
    LPARAM key_data;
};

/* NtUserLoadImage params */
struct load_image_params
{
    HINSTANCE hinst;
    const WCHAR *name;
    UINT type;
    INT dx;
    INT dy;
    UINT flags;
};

/* NtUserLoadWallpaper params */
struct load_wallpaper_params
{
    UINT flags;
    WCHAR path[MAX_PATH];
};

/* NtUserLoadCursorFile params */
struct load_cursor_file_params
{
    UINT id;
    WCHAR path[MAX_PATH];
};

/* NtUserLoadApiHookModule params */
struct load_api_hook_module_params
{
    WCHAR module[MAX_PATH];
    WCHAR function[MAX_PATH];
};

/* NtUserRimDeviceChange params */
struct rim_device_change_params
{
    UINT64 callback;
    UINT64 rim;
    UINT64 device;
    UINT64 context;
    DWORD identity;
    DWORD code;
    DWORD device_type;
    DWORD input_type;
    USHORT usage;
    USHORT usage_page;
};

/* NtUserLanguageCodePage params */
struct language_code_page_params
{
    UINT language;
};

/* NtUserDelegateProc params */
struct delegate_proc_params
{
    UINT64 callback;
    UINT64 context;
    UINT64 hwnd;
    UINT64 wparam;
    UINT64 lparam;
    UINT message;
    DWORD time;
    POINT pt;
};

/* NtUserLoadSysMenu params */
struct load_sys_menu_params
{
    BOOL mdi;
};

/* NtUserPostDDEMessage params */
struct post_dde_message_params
{
    HWND hwnd;
    UINT msg;
    WPARAM wparam;
    LPARAM lparam;
    DWORD dest_tid;
};

/* NtUserRenderSynthesizedFormat params */
struct render_synthesized_format_params
{
    UINT format;
    UINT from;
};

/* NtUserUnpackDDEMessage params */
struct unpack_dde_message_params
{
    HWND hwnd;
    UINT message;
    WPARAM wparam;
    LPARAM lparam;
    char data[1];
};
struct unpack_dde_message_result
{
    WPARAM wparam;
    LPARAM lparam;
};

/* NtUserDragDropEnter params */
struct format_entry
{
    UINT format;
    UINT size;
    char data[1];
};

/* NtUserDragDropDrag params */
struct drag_drop_drag_params
{
    HWND hwnd;
    POINT point;
    UINT effect;
};

/* NtUserDragDropDrop params */
struct drag_drop_drop_params
{
    HWND hwnd;
};

/* NtUserDragDropPost params */

/* avoid including shlobj.h */
struct drop_files
{
    DWORD pFiles;
    POINT pt;
    BOOL  fNC;
    BOOL  fWide;
};

struct drag_drop_post_params
{
    HWND hwnd;
    UINT drop_size;
    struct drop_files drop;
    BYTE files[];
};

C_ASSERT( sizeof(struct drag_drop_post_params) == offsetof(struct drag_drop_post_params, files) );

/* DPI awareness contexts */
#define MAKE_NTUSER_DPI_CONTEXT( awareness, version, dpi, flags )  ((awareness) | ((version) << 4) | ((dpi) << 8) | (flags))
#define NTUSER_DPI_CONTEXT_GET_AWARENESS( ctx )                    ((ctx) & 0x0f)
#define NTUSER_DPI_CONTEXT_GET_VERSION( ctx )                      (((ctx) & 0xf0) >> 4)
#define NTUSER_DPI_CONTEXT_GET_DPI( ctx )                          ((((ctx) & 0x1ff00) >> 8))
#define NTUSER_DPI_CONTEXT_GET_FLAGS( ctx )                        ((ctx) & 0xfffe0000)
#define NTUSER_DPI_CONTEXT_FLAG_GDISCALED                          0x40000000
#define NTUSER_DPI_CONTEXT_FLAG_PROCESS                            0x80000000
#define NTUSER_DPI_CONTEXT_FLAG_VALID_MASK                         (NTUSER_DPI_CONTEXT_FLAG_PROCESS | NTUSER_DPI_CONTEXT_FLAG_GDISCALED)

#define NTUSER_DPI_CONTEXT_IS_MONITOR_AWARE( ctx )  (NTUSER_DPI_CONTEXT_GET_AWARENESS( ctx ) == DPI_AWARENESS_PER_MONITOR_AWARE)

#define NTUSER_DPI_UNAWARE                MAKE_NTUSER_DPI_CONTEXT( DPI_AWARENESS_UNAWARE, 1, USER_DEFAULT_SCREEN_DPI, 0 )
#define NTUSER_DPI_SYSTEM_AWARE           MAKE_NTUSER_DPI_CONTEXT( DPI_AWARENESS_SYSTEM_AWARE, 1, system_dpi, 0 )
#define NTUSER_DPI_PER_MONITOR_AWARE      MAKE_NTUSER_DPI_CONTEXT( DPI_AWARENESS_PER_MONITOR_AWARE, 1, 0, 0 )
#define NTUSER_DPI_PER_MONITOR_AWARE_V2   MAKE_NTUSER_DPI_CONTEXT( DPI_AWARENESS_PER_MONITOR_AWARE, 2, 0, 0 )
#define NTUSER_DPI_PER_UNAWARE_GDISCALED  MAKE_NTUSER_DPI_CONTEXT( DPI_AWARENESS_UNAWARE, 1, USER_DEFAULT_SCREEN_DPI, NTUSER_DPI_CONTEXT_FLAG_GDISCALED )

/* message spy definitions */
#define SPY_DISPATCHMESSAGE  0x0100
#define SPY_SENDMESSAGE      0x0101
#define SPY_DEFWNDPROC       0x0102

#define SPY_RESULT_OK      0x0001
#define SPY_RESULT_DEFWND  0x0002

/* CreateDesktop wine specific flag */
#define DF_WINE_ROOT_DESKTOP      0x40000000
#define DF_WINE_VIRTUAL_DESKTOP   0x80000000

/* NtUserMessageCall codes */
enum
{
    NtUserScrollBarWndProc    = 0x029a,
    NtUserPopupMenuWndProc    = 0x029c,
    NtUserDesktopWindowProc   = 0x029d,
    NtUserDefWindowProc       = 0x029e,
    NtUserCallWindowProc      = 0x02ab,
    NtUserSendMessage         = 0x02b1,
    NtUserSendMessageTimeout  = 0x02b3,
    NtUserSendNotifyMessage   = 0x02b7,
    NtUserSendMessageCallback = 0x02b8,
    /* Wine-specific exports */
    NtUserClipboardWindowProc = 0x0300,
    NtUserGetDispatchParams   = 0x3001,
    NtUserSpyGetMsgName       = 0x3002,
    NtUserSpyEnter            = 0x0303,
    NtUserSpyExit             = 0x0304,
    NtUserImeDriverCall       = 0x0305,
    NtUserSystemTrayCall      = 0x0306,
    NtUserDragDropCall        = 0x0307,
    NtUserPostDdeCall         = 0x0308,
    NtUserWintabDriverCall    = 0x0309,
};

/* NtUserWintabDriverCall codes */
enum
{
    NtUserWintabAttach,
    NtUserWintabInfo,
    NtUserWintabInit,
    NtUserWintabPacket,
};

/* NtUserThunkedMenuItemInfo codes */
enum
{
    NtUserSetMenuItemInfo,
    NtUserInsertMenuItem,
    /* Wine extensions */
    NtUserCheckMenuRadioItem,
    NtUserGetMenuDefaultItem,
    NtUserGetMenuItemID,
    NtUserGetMenuItemInfoA,
    NtUserGetMenuItemInfoW,
    NtUserGetMenuState,
    NtUserGetSubMenu,
};

struct send_message_timeout_params
{
    UINT flags;
    UINT timeout;
    DWORD_PTR result;
};

struct send_message_callback_params
{
    SENDASYNCPROC callback;
    ULONG_PTR data;
};

struct post_dde_message_call_params
{
    void *ptr;
    UINT  size;
    DWORD dest_tid;
};

/* color index used to retrieve system 55aa brush */
#define COLOR_55AA_BRUSH  0x100

/* user object types */
#define NTUSER_OBJ_WINDOW   0x01
#define NTUSER_OBJ_MENU     0x02
#define NTUSER_OBJ_ICON     0x03
#define NTUSER_OBJ_WINPOS   0x04
#define NTUSER_OBJ_ACCEL    0x08
#define NTUSER_OBJ_HOOK     0x0f
#define NTUSER_OBJ_IMC      0x11

/* NtUserScrollWindowEx flag */
#define SW_NODCCACHE  0x8000

/* NtUserSetScrollInfo flag */
#define SIF_RETURNPREV  0x1000

/* NtUserInitializeClientPfnArrays parameter */
enum ntuser_client_procs
{
    NTUSER_WNDPROC_SCROLLBAR,
    NTUSER_WNDPROC_MESSAGE,
    NTUSER_WNDPROC_MENU,
    NTUSER_WNDPROC_DESKTOP,
    NTUSER_WNDPROC_DEFWND,
    NTUSER_WNDPROC_ICONTITLE,
    NTUSER_WNDPROC_UNKNOWN,
    NTUSER_WNDPROC_BUTTON,
    NTUSER_WNDPROC_COMBO,
    NTUSER_WNDPROC_COMBOLBOX,
    NTUSER_WNDPROC_DIALOG,
    NTUSER_WNDPROC_EDIT,
    NTUSER_WNDPROC_LISTBOX,
    NTUSER_WNDPROC_MDICLIENT,
    NTUSER_WNDPROC_STATIC,
    NTUSER_WNDPROC_IME,
    NTUSER_WNDPROC_GHOST,
    NTUSER_NB_PROCS
};

#define NTUSER_NB_WORKERS 11

#define MAKE_FNID(index) ((WORD)(0x8000 | (index)))

/* 64-bit pointers are used on all platforms */
typedef WNDPROC ntuser_client_func_ptr[sizeof(UINT64) / sizeof(void *)];

struct ntuser_client_procs_table
{
    ntuser_client_func_ptr A[NTUSER_NB_PROCS];
    ntuser_client_func_ptr W[NTUSER_NB_PROCS];
    ntuser_client_func_ptr workers[NTUSER_NB_WORKERS];
};
#define ALL_NTUSER_CLIENT_PROCS \
  USER_FUNC( ScrollBarWndProc, NTUSER_WNDPROC_SCROLLBAR ) \
  USER_FUNC( MessageWndProc, NTUSER_WNDPROC_MESSAGE ) \
  USER_FUNC( PopupMenuWndProc, NTUSER_WNDPROC_MENU ) \
  USER_FUNC( DesktopWndProc, NTUSER_WNDPROC_DESKTOP ) \
  USER_FUNC( DefWindowProc, NTUSER_WNDPROC_DEFWND ) \
  USER_FUNC( IconTitleWndProc, NTUSER_WNDPROC_ICONTITLE ) \
  USER_FUNC( ButtonWndProc, NTUSER_WNDPROC_BUTTON ) \
  USER_FUNC( ComboWndProc, NTUSER_WNDPROC_COMBO ) \
  USER_FUNC( ComboLBoxWndProc, NTUSER_WNDPROC_COMBOLBOX ) \
  USER_FUNC( DialogWndProc, NTUSER_WNDPROC_DIALOG ) \
  USER_FUNC( EditWndProc, NTUSER_WNDPROC_EDIT ) \
  USER_FUNC( ListBoxWndProc, NTUSER_WNDPROC_LISTBOX ) \
  USER_FUNC( MDIClientWndProc, NTUSER_WNDPROC_MDICLIENT ) \
  USER_FUNC( StaticWndProc, NTUSER_WNDPROC_STATIC ) \
  USER_FUNC( ImeWndProc, NTUSER_WNDPROC_IME ) \
  USER_FUNC( GhostWndProc, NTUSER_WNDPROC_GHOST )


/* NtUserSetCursorIconData parameter, not compatible with Windows */
struct cursoricon_frame
{
    UINT     width;    /* frame-specific width */
    UINT     height;   /* frame-specific height */
    HBITMAP  color;    /* color bitmap */
    HBITMAP  alpha;    /* pre-multiplied alpha bitmap for 32-bpp icons */
    HBITMAP  mask;     /* mask bitmap (followed by color for 1-bpp icons) */
    POINT    hotspot;
};

struct cursoricon_desc
{
    UINT flags;
    UINT num_steps;
    UINT num_frames;
    UINT delay;
    struct cursoricon_frame *frames;
    DWORD *frame_seq;
    DWORD *frame_rates;
    HRSRC rsrc;
};

/* NtUserFindExistingCursorIcon parameter; a size of 0 matches every size */
typedef struct tagFINDEXISTINGCURICONPARAM
{
    BOOL bIcon;
    LONG cx;
    LONG cy;
} FINDEXISTINGCURICONPARAM;

struct client_menu_name
{
    char  *nameA;
    WCHAR *nameW;
    UNICODE_STRING *nameUS;
};

/* NtUserGetClipboardData params, not compatible with Windows */
struct get_clipboard_params
{
    void  *data;
    size_t size;
    size_t data_size;
    UINT   seqno;
    BOOL data_only;
};

/* NtUserSetClipboardData params, not compatible with Windows */
struct set_clipboard_params
{
    void  *data;
    size_t size;
    BOOL   cache_only;
    UINT   seqno;
};

/* NtUserNonClientButton params */
struct draw_non_client_button_params
{
    HWND hwnd;
    HDC hdc;
    enum NONCLIENT_BUTTON_TYPE type;
    RECT rect;
    BOOL down;
    BOOL grayed;
};

/* NtUserDrawScrollBar params */
struct draw_scroll_bar_params
{
    HWND hwnd;
    HDC hdc;
    INT bar;
    UINT hit_test;
    struct SCROLL_TRACKING_INFO tracking_info;
    BOOL arrows;
    BOOL interior;
    RECT rect;
    UINT enable_flags;
    INT arrow_size;
    INT thumb_pos;
    INT thumb_size;
    BOOL vertical;
};

/* NtUserQueryInputContext param */
enum input_context_attr
{
    NtUserInputContextProcessId,
    NtUserInputContextThreadId,
    NtUserInputContextDefaultImeWindow,
    NtUserInputContextDefaultContext,
    NtUserInputContextClientPtr = 0x10000,  /* not compatible with Windows */
};

/* NtUserUpdateInputContext param */
enum input_context_update_attr
{
    NtUserUpdateInputContextClientPtr,
    NtUserUpdateInputContextImeWindow,
};

/* NtUserAssociateInputContext result */
enum associate_input_context_result
{
    AICR_OK,
    AICR_FOCUS_CHANGED,
    AICR_FAILED,
};

/* internal messages codes */
enum wine_internal_message
{
    WM_WINE_DESTROYWINDOW = 0x80000000,
    WM_WINE_SETWINDOWPOS,
    WM_WINE_SHOWWINDOW,
    WM_WINE_SETPARENT,
    WM_WINE_SETWINDOWLONG,
    WM_WINE_SETSTYLE,
    WM_WINE_SETACTIVEWINDOW,
    WM_WINE_KEYBOARD_LL_HOOK,
    WM_WINE_MOUSE_LL_HOOK,
    WM_WINE_IME_NOTIFY,
    WM_WINE_WINDOW_STATE_CHANGED,
    WM_WINE_UPDATEWINDOWSTATE,
    WM_WINE_TRACKMOUSEEVENT,
    WM_WINE_SETPIXELFORMAT,
    WM_WINE_FIRST_DRIVER_MSG = 0x80001000,  /* range of messages reserved for the USER driver */
    WM_WINE_CLIPCURSOR = 0x80001ff0, /* internal driver notification messages */
    WM_WINE_SETCURSOR,
    WM_WINE_LAST_DRIVER_MSG = 0x80001fff
};

/* internal IME message */
#define WM_IME_INTERNAL 0x287
#define IME_INTERNAL_ACTIVATE   0x17
#define IME_INTERNAL_DEACTIVATE 0x18
#define IME_INTERNAL_HKL_ACTIVATE    0x19
#define IME_INTERNAL_HKL_DEACTIVATE  0x20
#define IME_INTERNAL_UPDATE_COMPOSITION 0x21

/* internal WM_IME_NOTIFY wparams, not compatible with Windows */
#define IMN_WINE_SET_OPEN_STATUS  0x000f
#define IMN_WINE_SET_COMP_STRING  0x0010

/* builtin IME driver calls */
enum wine_ime_call
{
    WINE_IME_PROCESS_KEY,
    WINE_IME_TO_ASCII_EX,
    WINE_IME_POST_UPDATE,  /* for the user drivers */
};

/* NtUserImeDriverCall params */
struct ime_driver_call_params
{
    HIMC himc;
    const BYTE *state;
    COMPOSITIONSTRING *compstr;
    BOOL *key_consumed;
};

/* NtUserSystemTrayCall calls */
enum wine_systray_call
{
    WINE_SYSTRAY_NOTIFY_ICON,
    WINE_SYSTRAY_CLEANUP_ICONS,
    WINE_SYSTRAY_DOCK_INIT,
    WINE_SYSTRAY_DOCK_INSERT,
    WINE_SYSTRAY_DOCK_CLEAR,
    WINE_SYSTRAY_DOCK_REMOVE,
};

/* NtUserDragDropCall calls */
enum wine_drag_drop_call
{
    WINE_DRAG_DROP_ENTER,
    WINE_DRAG_DROP_LEAVE,
    WINE_DRAG_DROP_DRAG,
    WINE_DRAG_DROP_DROP,
    WINE_DRAG_DROP_POST,
};

struct ntuser_property_list
{
    UINT64  data;
    ATOM    atom;
    BOOLEAN string;  /* Wine extension */
};

struct ntuser_name_list
{
    ULONG size;
    ULONG count;
    WCHAR strings[1];
};

#define WM_SYSTIMER  0x0118

/* NtUserQueryWindow info classes */
typedef enum _WINDOWINFOCLASS
{
    WindowProcess,
    WindowProcess2, /* FIXME: same as WindowProcess? */
    WindowThread,
    WindowActiveWindow,
    WindowFocusWindow,
    WindowIsHung,
    WindowClientBase,
    WindowIsForegroundThread,
    WindowDefaultImeWindow,
    WindowDefaultInputContext,
} WINDOWINFOCLASS;

/* NtUserGetThreadState info classes */
typedef enum _USERTHREADSTATECLASS
{
    UserThreadStateFocusWindow,
    UserThreadStateActiveWindow,
    UserThreadStateCaptureWindow,
    UserThreadStateDefaultImeWindow,
    UserThreadStateDefaultInputContext,
    UserThreadStateInputState,
    UserThreadStateCursor,
    UserThreadStateExtraInfo,
    UserThreadStateInSendMessage,
    UserThreadStateMessageTime,
    UserThreadStateIsForeground
} USERTHREADSTATECLASS;

struct _RIM_USAGE_ANDPAGE;
struct RIM_DEVICE_PROPERTIES;
struct _RIMIDE_GENERIC_HID_DEVICE_PROPERTIES;
struct tagCOMPOSITION_FRAME_STATS;
struct tagCOMPOSITION_TARGET_ID;
struct tagCOMPOSITION_TARGET_STATS;

W32KAPI HKL     WINAPI NtUserActivateKeyboardLayout( HKL layout, UINT flags );
#ifdef __LIBERNT__
W32KAPI HKL     WINAPI NtUserLoadKeyboardLayoutEx( HANDLE file, DWORD offset, DWORD nls_offset, void *tables,
                                                   HKL unload, UNICODE_STRING *klid, DWORD layout, UINT flags );
W32KAPI BOOL    WINAPI NtUserUnloadKeyboardLayout( HKL layout );
W32KAPI BOOL    WINAPI NtUserSetDialogPointer( HWND hwnd, void *info );
W32KAPI LPARAM  WINAPI NtUserSetMessageExtraInfo( LPARAM info );
#endif
W32KAPI BOOL    WINAPI NtUserAddClipboardFormatListener( HWND hwnd );
W32KAPI ULONG   WINAPI NtUserAlterWindowStyle( HWND hwnd, UINT mask, UINT style );
W32KAPI UINT    WINAPI NtUserArrangeIconicWindows( HWND parent );
W32KAPI UINT    WINAPI NtUserAssociateInputContext( HWND hwnd, HIMC ctx, ULONG flags );
W32KAPI BOOL    WINAPI NtUserAttachThreadInput( DWORD from, DWORD to, BOOL attach );
W32KAPI HDWP    WINAPI NtUserBeginDeferWindowPos( INT count );
W32KAPI HDC     WINAPI NtUserBeginPaint( HWND hwnd, PAINTSTRUCT *ps );
W32KAPI NTSTATUS WINAPI NtUserBuildHimcList( UINT thread_id, UINT count, HIMC *buffer, UINT *size );
W32KAPI NTSTATUS WINAPI NtUserBuildHwndList( HDESK desktop, HWND hwnd, BOOL children, BOOL non_immersive,
                                             ULONG thread_id, ULONG count, HWND *buffer, ULONG *size );
W32KAPI NTSTATUS WINAPI NtUserBuildNameList( HWINSTA winsta, ULONG size, struct ntuser_name_list *buffer, ULONG *ret_size );
W32KAPI NTSTATUS WINAPI NtUserBuildPropList( HWND hwnd, ULONG count, struct ntuser_property_list *buffer, ULONG *ret_count );
W32KAPI ULONG_PTR WINAPI NtUserCallHwnd( HWND hwnd, DWORD code );
W32KAPI ULONG_PTR WINAPI NtUserCallHwndParam( HWND hwnd, DWORD_PTR param, DWORD code );
W32KAPI LRESULT WINAPI NtUserCallNextHookEx( HHOOK hhook, INT code, WPARAM wparam, LPARAM lparam );
W32KAPI BOOL    WINAPI NtUserCallMsgFilter( MSG *msg, INT code );
W32KAPI ULONG_PTR WINAPI NtUserCallNoParam( ULONG code );
W32KAPI ULONG_PTR WINAPI NtUserCallOneParam( ULONG_PTR arg, ULONG code );
W32KAPI ULONG_PTR WINAPI NtUserCallTwoParam( ULONG_PTR arg1, ULONG_PTR arg2, ULONG code );
W32KAPI BOOL    WINAPI NtUserChangeClipboardChain( HWND hwnd, HWND next );
W32KAPI LONG    WINAPI NtUserChangeDisplaySettings( UNICODE_STRING *devname, DEVMODEW *devmode,
                                                    DWORD flags, void *lparam );
W32KAPI DWORD   WINAPI NtUserCheckMenuItem( HMENU handle, UINT id, UINT flags );
W32KAPI HWND    WINAPI NtUserChildWindowFromPointEx( HWND parent, LONG x, LONG y, UINT flags );
W32KAPI BOOL    WINAPI NtUserClipCursor( const RECT *rect );
W32KAPI BOOL    WINAPI NtUserCloseClipboard(void);
W32KAPI BOOL    WINAPI NtUserCloseDesktop( HDESK handle );
W32KAPI BOOL    WINAPI NtUserCloseWindowStation( HWINSTA handle );
W32KAPI INT     WINAPI NtUserCopyAcceleratorTable( HACCEL src, ACCEL *dst, INT count );
W32KAPI INT     WINAPI NtUserCountClipboardFormats(void);
W32KAPI HACCEL  WINAPI NtUserCreateAcceleratorTable( ACCEL *table, INT count );
W32KAPI BOOL    WINAPI NtUserCreateCaret( HWND hwnd, HBITMAP bitmap, int width, int height );
W32KAPI HDESK   WINAPI NtUserCreateDesktopEx( OBJECT_ATTRIBUTES *attr, UNICODE_STRING *device,
                                              DEVMODEW *devmode, DWORD flags, ACCESS_MASK access,
                                              ULONG heap_size );
W32KAPI HIMC    WINAPI NtUserCreateInputContext( UINT_PTR client_ptr );
W32KAPI HMENU   WINAPI NtUserCreateMenu(void);
W32KAPI HMENU   WINAPI NtUserCreatePopupMenu(void);
W32KAPI HWND    WINAPI NtUserCreateWindowEx( DWORD ex_style, UNICODE_STRING *class_name,
                                             UNICODE_STRING *version, UNICODE_STRING *window_name,
                                             DWORD style, INT x, INT y, INT cx, INT cy,
                                             HWND parent, HMENU menu, HINSTANCE instance, void *params,
                                             DWORD flags, HINSTANCE client_instance, const WCHAR *class, BOOL ansi );
W32KAPI HWINSTA WINAPI NtUserCreateWindowStation( OBJECT_ATTRIBUTES *attr, ACCESS_MASK mask, ULONG arg3,
                                                  ULONG arg4, ULONG arg5, ULONG arg6, ULONG arg7, ULONG arg8 );
W32KAPI HDWP    WINAPI NtUserDeferWindowPosAndBand( HDWP hdwp, HWND hwnd, HWND after, INT x, INT y,
                                                    INT cx, INT cy, UINT flags, UINT unk1, UINT unk2 );
W32KAPI BOOL    WINAPI NtUserDeleteMenu( HMENU menu, UINT id, UINT flags );
W32KAPI BOOL    WINAPI NtUserDestroyAcceleratorTable( HACCEL handle );
W32KAPI BOOL    WINAPI NtUserDestroyCaret(void);
W32KAPI BOOL    WINAPI NtUserDestroyCursor( HCURSOR cursor, ULONG arg );
W32KAPI BOOL    WINAPI NtUserDestroyInputContext( HIMC handle );
W32KAPI BOOL    WINAPI NtUserDestroyMenu( HMENU menu );
W32KAPI BOOL    WINAPI NtUserDestroyWindow( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserDisableThreadIme( DWORD thread_id );
W32KAPI LRESULT WINAPI NtUserDispatchMessage( const MSG *msg );
W32KAPI NTSTATUS WINAPI NtUserDisplayConfigGetDeviceInfo( DISPLAYCONFIG_DEVICE_INFO_HEADER *packet );
W32KAPI BOOL    WINAPI NtUserDragDetect( HWND hwnd, int x, int y );
W32KAPI DWORD   WINAPI NtUserDragObject( HWND parent, HWND hwnd, UINT fmt, ULONG_PTR data, HCURSOR cursor );
W32KAPI BOOL    WINAPI NtUserDrawCaptionTemp( HWND hwnd, HDC hdc, const RECT *rect, HFONT font,
                                              HICON icon, const WCHAR *str, UINT flags );
W32KAPI BOOL    WINAPI NtUserDrawIconEx( HDC hdc, INT x0, INT y0, HICON icon, INT width,
                                         INT height, UINT istep, HBRUSH hbr, UINT flags,
                                         ULONG_PTR arg10, ULONG_PTR arg11 );
W32KAPI BOOL    WINAPI NtUserDrawMenuBar( HWND hwnd );
W32KAPI DWORD   WINAPI NtUserDrawMenuBarTemp( HWND hwnd, HDC hdc, RECT *rect, HMENU handle, HFONT font );
W32KAPI BOOL    WINAPI NtUserEmptyClipboard(void);
W32KAPI BOOL    WINAPI NtUserEnableMenuItem( HMENU handle, UINT id, UINT flags );
W32KAPI BOOL    WINAPI NtUserEnableMouseInPointer( BOOL );
W32KAPI BOOL    WINAPI NtUserEnableMouseInPointerForThread(void);
W32KAPI BOOL    WINAPI NtUserEnableScrollBar( HWND hwnd, UINT bar, UINT flags );
W32KAPI BOOL    WINAPI NtUserEnableWindow( HWND hwnd, BOOL enable );
W32KAPI BOOL    WINAPI NtUserEndDeferWindowPosEx( HDWP hdwp, BOOL async );
W32KAPI BOOL    WINAPI NtUserEndMenu(void);
W32KAPI BOOL    WINAPI NtUserEndPaint( HWND hwnd, const PAINTSTRUCT *ps );
W32KAPI UINT    WINAPI NtUserEnumClipboardFormats( UINT format );
W32KAPI NTSTATUS WINAPI NtUserEnumDisplayDevices( UNICODE_STRING *device, DWORD index,
                                                  DISPLAY_DEVICEW *info, DWORD flags );
W32KAPI BOOL    WINAPI NtUserEnumDisplayMonitors( HDC hdc, RECT *rect, MONITORENUMPROC proc, LPARAM lp );
W32KAPI NTSTATUS WINAPI NtUserEnumDisplaySettings( UNICODE_STRING *device, DWORD mode,
                                                  DEVMODEW *dev_mode, DWORD flags );
W32KAPI INT     WINAPI NtUserExcludeUpdateRgn( HDC hdc, HWND hwnd );
W32KAPI HICON   WINAPI NtUserFindExistingCursorIcon( UNICODE_STRING *module, UNICODE_STRING *res_name,
                                                     void *desc );
W32KAPI HWND    WINAPI NtUserFindWindowEx( HWND parent, HWND child, UNICODE_STRING *class,
                                           UNICODE_STRING *title, ULONG unk );
W32KAPI BOOL    WINAPI NtUserFlashWindowEx( FLASHWINFO *info );
W32KAPI HWND    WINAPI NtUserGetAncestor( HWND hwnd, UINT type );
W32KAPI SHORT   WINAPI NtUserGetAsyncKeyState( INT key );
W32KAPI ULONG   WINAPI NtUserGetAtomName( ATOM atom, UNICODE_STRING *name );
W32KAPI UINT    WINAPI NtUserGetCaretBlinkTime(void);
W32KAPI BOOL    WINAPI NtUserGetCaretPos( POINT *point );
W32KAPI ATOM    WINAPI NtUserGetClassInfoEx( HINSTANCE instance, UNICODE_STRING *name, WNDCLASSEXW *wc,
                                             struct client_menu_name *menu_name, BOOL ansi );
W32KAPI INT     WINAPI NtUserGetClassName( HWND hwnd, BOOL real, UNICODE_STRING *name );
W32KAPI BOOL    WINAPI NtUserGetClipCursor( RECT *rect );
W32KAPI HANDLE  WINAPI NtUserGetClipboardData( UINT format, struct get_clipboard_params *params );
W32KAPI INT     WINAPI NtUserGetClipboardFormatName( UINT format, WCHAR *buffer, INT maxlen );
W32KAPI HWND    WINAPI NtUserGetClipboardOwner(void);
W32KAPI DWORD   WINAPI NtUserGetClipboardSequenceNumber(void);
W32KAPI HWND    WINAPI NtUserGetClipboardViewer(void);
W32KAPI BOOL    WINAPI NtUserGetCurrentInputMessageSource( INPUT_MESSAGE_SOURCE *source );
W32KAPI HCURSOR WINAPI NtUserGetCursor(void);
W32KAPI HCURSOR WINAPI NtUserGetCursorFrameInfo( HCURSOR hCursor, DWORD istep, DWORD *rate_jiffies,
                                                 DWORD *num_steps );
W32KAPI BOOL    WINAPI NtUserGetCursorInfo( CURSORINFO *info );
W32KAPI BOOL    WINAPI NtUserGetCursorPos( POINT *pt, DWORD mode );
W32KAPI HDC     WINAPI NtUserGetDC( HWND hwnd );
W32KAPI HDC     WINAPI NtUserGetDCEx( HWND hwnd, HRGN clip_rgn, DWORD flags );
W32KAPI LONG    WINAPI NtUserGetDisplayConfigBufferSizes( UINT32 flags, UINT32 *num_path_info,
                                                          UINT32 *num_mode_info );
W32KAPI UINT    WINAPI NtUserGetDoubleClickTime(void);
W32KAPI BOOL    WINAPI NtUserGetDpiForMonitor( HMONITOR monitor, UINT type, UINT *x, UINT *y );
W32KAPI HWND    WINAPI NtUserGetForegroundWindow(void);
W32KAPI BOOL    WINAPI NtUserGetGUIThreadInfo( DWORD id, GUITHREADINFO *info );
W32KAPI BOOL    WINAPI NtUserGetIconInfo( HICON icon, ICONINFO *info, UNICODE_STRING *module,
                                          UNICODE_STRING *res_name, DWORD *bpp, LONG unk );
W32KAPI BOOL    WINAPI NtUserGetIconSize( HICON handle, UINT step, LONG *width, LONG *height );
W32KAPI UINT    WINAPI NtUserGetInternalWindowPos( HWND hwnd, RECT *rect, POINT *pt );
W32KAPI INT     WINAPI NtUserGetKeyNameText( LONG lparam, WCHAR *buffer, INT size );
W32KAPI SHORT   WINAPI NtUserGetKeyState( INT vkey );
W32KAPI HKL     WINAPI NtUserGetKeyboardLayout( DWORD thread_id );
W32KAPI UINT    WINAPI NtUserGetKeyboardLayoutList( INT size, HKL *layouts );
W32KAPI BOOL    WINAPI NtUserGetKeyboardLayoutName( UNICODE_STRING *name );
W32KAPI BOOL    WINAPI NtUserGetKeyboardState( BYTE *state );
W32KAPI BOOL    WINAPI NtUserGetLayeredWindowAttributes( HWND hwnd, COLORREF *key, BYTE *alpha, DWORD *flags );
W32KAPI BOOL    WINAPI NtUserGetMenuBarInfo( HWND hwnd, LONG id, LONG item, MENUBARINFO *info );
W32KAPI BOOL    WINAPI NtUserGetMenuItemRect( HWND hwnd, HMENU menu, UINT item, RECT *rect );
W32KAPI BOOL    WINAPI NtUserGetMessage( MSG *msg, HWND hwnd, UINT first, UINT last );
W32KAPI int     WINAPI NtUserGetMouseMovePointsEx( UINT size, MOUSEMOVEPOINT *ptin, MOUSEMOVEPOINT *ptout,
                                                   int count, DWORD resolution );
W32KAPI BOOL    WINAPI NtUserGetObjectInformation( HANDLE handle, INT index, void *info,
                                                   DWORD len, DWORD *needed );
W32KAPI HWND    WINAPI NtUserGetOpenClipboardWindow(void);
W32KAPI BOOL    WINAPI NtUserGetPointerInfoList( UINT32 id, POINTER_INPUT_TYPE type, UINT_PTR, UINT_PTR, SIZE_T size,
                                                 UINT32 *entry_count, UINT32 *pointer_count, void *pointer_info );
W32KAPI INT     WINAPI NtUserGetPriorityClipboardFormat( UINT *list, INT count );
W32KAPI BOOL    WINAPI NtUserGetProcessDefaultLayout( ULONG *layout );
W32KAPI ULONG   WINAPI NtUserGetProcessDpiAwarenessContext( HANDLE process );
W32KAPI HWINSTA WINAPI NtUserGetProcessWindowStation(void);
W32KAPI HANDLE  WINAPI NtUserGetProp( HWND hwnd, const WCHAR *str );
W32KAPI DWORD   WINAPI NtUserGetQueueStatus( UINT flags );
W32KAPI UINT    WINAPI NtUserGetRawInputBuffer( RAWINPUT *data, UINT *data_size, UINT header_size );
W32KAPI UINT    WINAPI NtUserGetRawInputData( HRAWINPUT rawinput, UINT command, void *data, UINT *data_size, UINT header_size );
W32KAPI UINT    WINAPI NtUserGetRawInputDeviceInfo( HANDLE handle, UINT command, void *data, UINT *data_size );
W32KAPI UINT    WINAPI NtUserGetRawInputDeviceList( RAWINPUTDEVICELIST *devices, UINT *device_count, UINT size );
W32KAPI UINT    WINAPI NtUserGetRegisteredRawInputDevices( RAWINPUTDEVICE *devices, UINT *device_count, UINT size );
W32KAPI BOOL    WINAPI NtUserGetScrollBarInfo( HWND hwnd, LONG id, SCROLLBARINFO *info );
W32KAPI ULONG   WINAPI NtUserGetSystemDpiForProcess( HANDLE process );
W32KAPI HMENU   WINAPI NtUserGetSystemMenu( HWND hwnd, BOOL revert );
W32KAPI HDESK   WINAPI NtUserGetThreadDesktop( DWORD thread );
W32KAPI ULONG_PTR WINAPI NtUserGetThreadState( USERTHREADSTATECLASS cls );
W32KAPI BOOL    WINAPI NtUserGetTitleBarInfo( HWND hwnd, TITLEBARINFO *info );
W32KAPI INT     WINAPI NtUserGetUpdateRgn( HWND hwnd, HRGN hrgn, BOOL erase );
W32KAPI BOOL    WINAPI NtUserGetUpdatedClipboardFormats( UINT *formats, UINT size, UINT *out_size );
W32KAPI BOOL    WINAPI NtUserGetUpdateRect( HWND hwnd, RECT *rect, BOOL erase );
W32KAPI DWORD   WINAPI NtUserGetWindowContextHelpId( HWND hwnd );
W32KAPI HDC     WINAPI NtUserGetWindowDC( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserGetWindowDisplayAffinity( HWND hwnd, DWORD *affinity );
W32KAPI BOOL    WINAPI NtUserGetWindowPlacement( HWND hwnd, WINDOWPLACEMENT *placement );
W32KAPI int     WINAPI NtUserGetWindowRgnEx( HWND hwnd, HRGN hrgn, UINT unk );
W32KAPI BOOL    WINAPI NtUserHideCaret( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserHiliteMenuItem( HWND hwnd, HMENU handle, UINT item, UINT hilite );
W32KAPI NTSTATUS WINAPI NtUserInitializeClientPfnArrays( const ntuser_client_func_ptr *client_procsA,
                                                         const ntuser_client_func_ptr *client_procsW,
                                                         const ntuser_client_func_ptr *client_workers, HINSTANCE user_module );
W32KAPI HICON   WINAPI NtUserInternalGetWindowIcon( HWND hwnd, UINT type );
W32KAPI INT     WINAPI NtUserInternalGetWindowText( HWND hwnd, WCHAR *text, INT count );
W32KAPI BOOL    WINAPI NtUserIsChildWindowDpiMessageEnabled( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserIsClipboardFormatAvailable( UINT format );
W32KAPI BOOL    WINAPI NtUserIsMouseInPointerEnabled(void);
W32KAPI BOOL    WINAPI NtUserInvalidateRect( HWND hwnd, const RECT *rect, BOOL erase );
W32KAPI BOOL    WINAPI NtUserInvalidateRgn( HWND hwnd, HRGN hrgn, BOOL erase );
W32KAPI BOOL    WINAPI NtUserKillSystemTimer( HWND hwnd, UINT_PTR id );
W32KAPI BOOL    WINAPI NtUserKillTimer( HWND hwnd, UINT_PTR id );
W32KAPI BOOL    WINAPI NtUserLockWindowUpdate( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserLogicalToPerMonitorDPIPhysicalPoint( HWND hwnd, POINT *pt );
W32KAPI UINT    WINAPI NtUserMapVirtualKeyEx( UINT code, UINT type, HKL layout, ULONG_PTR arg4 );
W32KAPI INT     WINAPI NtUserMenuItemFromPoint( HWND hwnd, HMENU handle, int x, int y );
W32KAPI BOOL    WINAPI NtUserMessageBeep( UINT type );
W32KAPI LRESULT WINAPI NtUserMessageCall( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                          void *result_info, DWORD type, BOOL ansi );
W32KAPI BOOL    WINAPI NtUserModifyUserStartupInfoFlags( DWORD mask, DWORD flags );
W32KAPI BOOL    WINAPI NtUserMoveWindow( HWND hwnd, INT x, INT y, INT cx, INT cy, BOOL repaint );
W32KAPI DWORD   WINAPI NtUserMsgWaitForMultipleObjectsEx( DWORD count, const HANDLE *handles,
                                                          DWORD timeout, DWORD mask, DWORD flags );
W32KAPI void    WINAPI NtUserNotifyIMEStatus( HWND hwnd, UINT status, DWORD mode );
W32KAPI BOOL    WINAPI NtUserEnterMoveSizeLoop( HWND hwnd, LONG x, LONG y, MOVESIZE_OPERATION op );
W32KAPI BOOL    WINAPI NtUserImpersonateDdeClientWindow( HWND client, HWND server );
W32KAPI BOOL    WINAPI NtUserRegisterPointerInputTarget( HWND hwnd, POINTER_INPUT_TYPE type, BOOL reg, BOOL observe );
W32KAPI BOOL    WINAPI NtUserGetImeHotKey( DWORD id, UINT *modifiers, UINT *vkey, HKL *hkl );
W32KAPI BOOL    WINAPI NtUserSetImeHotKey( DWORD id, UINT modifiers, UINT vkey, HKL hkl, DWORD action );
W32KAPI BOOL    WINAPI NtUserGetIMEShowStatus(void);
W32KAPI BOOL    WINAPI NtUserBroadcastImeShowStatusChange( HWND hwnd, BOOL show );
W32KAPI BOOL     WINAPI NtUserAllowSetForegroundWindow( DWORD processId );
W32KAPI BOOL     WINAPI NtUserApplyWindowAction( HWND handle, WINDOW_ACTION *action );
W32KAPI BOOL     WINAPI NtUserBlockInput( BOOL block );
W32KAPI BOOL     WINAPI NtUserCalculatePopupWindowPosition( const POINT *userAnchor, const SIZE *userSize, UINT flags, RECT *userExclude, RECT *userPosition );
W32KAPI BOOL     WINAPI NtUserChangeWindowMessageFilter( UINT message, DWORD flag );
W32KAPI BOOL     WINAPI NtUserChangeWindowMessageFilterEx( HWND handle, UINT message, DWORD action, PCHANGEFILTERSTRUCT userChange );
W32KAPI BOOL     WINAPI NtUserConvertToInterceptWindow( HWND handle );
W32KAPI HANDLE   WINAPI NtUserCreateEmptyCursorObject( BOOL isIcon );
W32KAPI NTSTATUS WINAPI NtUserCreateSystemThreads( void );
W32KAPI BOOL     WINAPI NtUserDeregisterShellHookWindow( HWND handle );
W32KAPI BOOL     WINAPI NtUserDisableProcessWindowsGhosting( void );
W32KAPI BOOL     WINAPI NtUserDiscardPointerFrameMessages( UINT32 pointerId );
W32KAPI NTSTATUS WINAPI NtUserDisplayConfigSetDeviceInfo( DISPLAYCONFIG_DEVICE_INFO_HEADER *userPacket );
W32KAPI BOOL     WINAPI NtUserDrawAnimatedRects( HWND handle, INT animation, const RECT *from, const RECT *to );
W32KAPI BOOL     WINAPI NtUserDrawCaption( HWND handle, HDC dc, const RECT *userRect, UINT flags );
W32KAPI BOOL     WINAPI NtUserEnableChildWindowDpiMessage( HWND handle, BOOL enable );
W32KAPI BOOL     WINAPI NtUserEnableNonClientDpiScaling( HWND handle );
W32KAPI BOOL     WINAPI NtUserGetAltTabInfo( HWND handle, INT item, PALTTABINFO userInfo, LPWSTR userText, UINT textLength, BOOL ansi );
W32KAPI BOOL     WINAPI NtUserGetAutoRotationState( PAR_STATE userState );
W32KAPI BOOL     WINAPI NtUserGetCIMSSM( INPUT_MESSAGE_SOURCE *userSource );
W32KAPI BOOL     WINAPI NtUserGetClipboardMetadata( UINT formatId, PGETCLIPBMETADATA metadata );
W32KAPI BOOL     WINAPI NtUserGetComboBoxInfo( HWND handle, PCOMBOBOXINFO info );
W32KAPI BOOL     WINAPI NtUserGetDisplayAutoRotationPreferences( ORIENTATION_PREFERENCE *userOrientation );
W32KAPI BOOL     WINAPI NtUserGetDisplayAutoRotationPreferencesByProcessId( DWORD processId, ORIENTATION_PREFERENCE *userOrientation, BOOL *userRotated );
W32KAPI BOOL     WINAPI NtUserGetGestureConfig( HWND handle, DWORD reserved, DWORD flags, PUINT userCount, PGESTURECONFIG userConfigs, UINT size );
W32KAPI BOOL     WINAPI NtUserGetGestureExtArgs( HGESTUREINFO gestureInfo, UINT size, PBYTE arguments );
W32KAPI BOOL     WINAPI NtUserGetGestureInfo( HGESTUREINFO handle, PGESTUREINFO info );
W32KAPI DWORD    WINAPI NtUserGetGuiResources( HANDLE processHandle, DWORD flags );
W32KAPI INT      WINAPI NtUserGetKeyboardType( INT typeFlag );
W32KAPI DWORD    WINAPI NtUserGetListBoxInfo( HWND handle );
W32KAPI DWORD    WINAPI NtUserGetMessagePos( void );
W32KAPI BOOL     WINAPI NtUserGetPointerCursorId( UINT32 pointerId, UINT32 *userCursorId );
W32KAPI BOOL     WINAPI NtUserGetPointerDevice( HANDLE device, POINTER_DEVICE_INFO *info );
W32KAPI BOOL     WINAPI NtUserGetPointerDeviceCursors( HANDLE device, UINT32 *userCount, POINTER_DEVICE_CURSOR_INFO *userCursors );
W32KAPI BOOL     WINAPI NtUserGetPointerDeviceProperties( HANDLE device, UINT32 *userCount, POINTER_DEVICE_PROPERTY *userProperties );
W32KAPI BOOL     WINAPI NtUserGetPointerDeviceRects( HANDLE device, RECT *userDeviceRect, RECT *userDisplayRect );
W32KAPI BOOL     WINAPI NtUserGetPointerDevices( UINT32 *count, POINTER_DEVICE_INFO *devices );
W32KAPI BOOL     WINAPI NtUserGetPointerInputTransform( UINT32 pointerId, UINT32 historyCount, INPUT_TRANSFORM *userTransforms );
W32KAPI BOOL     WINAPI NtUserGetPointerType( UINT32 pointerId, POINTER_INPUT_TYPE *userType );
W32KAPI BOOL     WINAPI NtUserGetRawPointerDeviceData( UINT32 pointerId, UINT32 historyCount, UINT32 propertyCount, POINTER_DEVICE_PROPERTY *userProperties, LONG *userValues );
W32KAPI BOOL     WINAPI NtUserGetTouchInputInfo( HTOUCHINPUT handle, UINT count, PTOUCHINPUT inputs, INT size );
W32KAPI DWORD    WINAPI NtUserGetUnpredictedMessagePos( void );
W32KAPI BOOL     WINAPI NtUserGetWindowFeedbackSetting( HWND handle, FEEDBACK_TYPE feedback, DWORD flags, UINT32 *userSize, VOID *userConfiguration );
W32KAPI DWORD    WINAPI NtUserGetWindowThreadProcessId( HWND handle, LPDWORD userProcessId );
W32KAPI HWND     WINAPI NtUserGhostWindowFromHungWindow( HWND hungHandle );
W32KAPI HWND     WINAPI NtUserHungWindowFromGhostWindow( HWND ghostHandle );
W32KAPI HANDLE   WINAPI NtUserInitThreadCoreMessagingIocp2( HWND handle, DWORD *userFlags );
W32KAPI BOOL     WINAPI NtUserInitializeTouchInjection( UINT32 maxCount, DWORD mode );
W32KAPI BOOL     WINAPI NtUserInjectTouchInput( UINT32 count, const POINTER_TOUCH_INFO *contacts );
W32KAPI BOOL     WINAPI NtUserIsInterceptWindow( HWND handle, BOOL *isIntercept );
W32KAPI BOOL     WINAPI NtUserIsNonClientDpiScalingEnabled( HWND handle );
W32KAPI BOOL     WINAPI NtUserIsTouchWindow( HWND handle, PULONG userFlags );
W32KAPI BOOL     WINAPI NtUserLockSetForegroundWindow( UINT lockCode );
W32KAPI BOOL     WINAPI NtUserLogicalToPhysicalDpiPointForWindow( HWND window, POINT *point );
W32KAPI BOOL     WINAPI NtUserLogicalToPhysicalPoint( HWND window, POINT *point );
W32KAPI BOOL     WINAPI NtUserModifyWindowTouchCapability( HWND handle, ULONG set, ULONG clear );
W32KAPI BOOL     WINAPI NtUserPaintDesktop( HDC dc );
W32KAPI BOOL     WINAPI NtUserPhysicalToLogicalDpiPointForWindow( HWND window, POINT *point );
W32KAPI BOOL     WINAPI NtUserPhysicalToLogicalPoint( HWND window, POINT *point );
W32KAPI NTSTATUS WINAPI NtUserProcessConnect( HANDLE process, void *info, ULONG size );
W32KAPI BOOL     WINAPI NtUserRegisterCloakedNotification( HWND handle, BOOL reg );
W32KAPI BOOL     WINAPI NtUserRegisterForTooltipDismissNotification( HWND handle, TOOLTIP_DISMISS_FLAGS flags );
W32KAPI BOOL     WINAPI NtUserRegisterGhostWindow( HWND ghostHandle, HWND hungHandle );
W32KAPI BOOL     WINAPI NtUserRegisterLogonProcess( DWORD processId, BOOL secure );
W32KAPI BOOL     WINAPI NtUserRegisterPointerDeviceNotifications( HWND handle, BOOL notifyRange );
W32KAPI BOOL     WINAPI NtUserRegisterServicesProcess( DWORD processId );
W32KAPI BOOL     WINAPI NtUserRegisterShellHookWindow( HWND handle );
W32KAPI BOOL     WINAPI NtUserRegisterTouchHitTestingWindow( HWND handle, ULONG value );
W32KAPI BOOL     WINAPI NtUserRegisterTouchpadCapableWindow( HWND handle, BOOL enable );
W32KAPI BOOL     WINAPI NtUserResetDblClk( void );
W32KAPI BOOL     WINAPI NtUserSetShellChangeNotifyHWND( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetDialogControlDpiChangeBehavior( HWND handle, DWORD mask, DWORD values );
W32KAPI BOOL     WINAPI NtUserSetDisplayAutoRotationPreferences( ORIENTATION_PREFERENCE orientation );
W32KAPI LONG     WINAPI NtUserSetDisplayConfig( UINT32 pathCount, DISPLAYCONFIG_PATH_INFO *userPaths, UINT32 modeCount, DISPLAYCONFIG_MODE_INFO *userModes, UINT32 flags );
W32KAPI BOOL     WINAPI NtUserSetDoubleClickTime( UINT interval );
W32KAPI BOOL     WINAPI NtUserSetGestureConfig( HWND handle, DWORD reserved, UINT count, const GESTURECONFIG *userConfigs, UINT size );
W32KAPI BOOL     WINAPI NtUserSetMaxTouchpadSensitivity( BOOL maxSensitivity );
W32KAPI BOOL     WINAPI NtUserSetProcessRestrictionExemption( BOOL enableExemption );
W32KAPI BOOL     WINAPI NtUserSetSystemCursor( HCURSOR handle, DWORD id );
W32KAPI BOOL     WINAPI NtUserSetWindowDisplayAffinity( HWND handle, DWORD affinity );
W32KAPI BOOL     WINAPI NtUserSetWindowFNID( HWND handle, WORD fnid );
W32KAPI BOOL     WINAPI NtUserSetWindowFeedbackSetting( HWND handle, FEEDBACK_TYPE feedback, DWORD flags, UINT32 size, const VOID *configuration );
W32KAPI BOOL     WINAPI NtUserSetWindowStationUser( HANDLE windowStation, PLUID userLuid, PSID userSid, DWORD sidLength );
W32KAPI HHOOK    WINAPI NtUserSetWindowsHookAW( INT id, HOOKPROC proc, BOOL ansi );
W32KAPI BOOL     WINAPI NtUserShutdownBlockReasonCreate( HWND handle, PCWSTR userReason, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserShutdownBlockReasonQuery( HWND handle, PWSTR userBuffer, DWORD *userCount );
W32KAPI BOOL     WINAPI NtUserShutdownReasonDestroy( HWND handle );
W32KAPI BOOL     WINAPI NtUserSoundSentry( void );
W32KAPI BOOL     WINAPI NtUserSwapMouseButton( BOOL swap );
W32KAPI VOID     WINAPI NtUserSwitchToThisWindow( HWND handle, BOOL altTab );
W32KAPI BOOL     WINAPI NtUserUpdatePerUserSystemParameters( BOOL enable );
W32KAPI BOOL     WINAPI NtUserUpdateWindow( HWND handle );
W32KAPI BOOL     WINAPI NtUserUserHandleGrantAccess( HANDLE userHandle, HANDLE jobHandle, BOOL grant );
W32KAPI HWND     WINAPI NtUserWindowFromPhysicalPoint( LONG x, LONG y );
W32KAPI void    WINAPI NtUserNotifyWinEvent( DWORD event, HWND hwnd, LONG object_id, LONG child_id );
W32KAPI HWINSTA WINAPI NtUserOpenWindowStation( OBJECT_ATTRIBUTES *attr, ACCESS_MASK access );
W32KAPI BOOL    WINAPI NtUserOpenClipboard( HWND hwnd, ULONG unk );
W32KAPI HDESK   WINAPI NtUserOpenDesktop( OBJECT_ATTRIBUTES *attr, DWORD flags, ACCESS_MASK access );
W32KAPI HDESK   WINAPI NtUserOpenInputDesktop( DWORD flags, BOOL inherit, ACCESS_MASK access );
W32KAPI BOOL    WINAPI NtUserPeekMessage( MSG *msg_out, HWND hwnd, UINT first, UINT last, UINT flags,
                                         ULONG_PTR arg6 );
W32KAPI BOOL    WINAPI NtUserPerMonitorDPIPhysicalToLogicalPoint( HWND hwnd, POINT *pt );
W32KAPI BOOL    WINAPI NtUserPostMessage( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam );
W32KAPI BOOL    WINAPI NtUserPostQuitMessage( INT exit_code );
W32KAPI BOOL    WINAPI NtUserPostThreadMessage( DWORD thread, UINT msg, WPARAM wparam, LPARAM lparam );
W32KAPI BOOL    WINAPI NtUserPrintWindow( HWND hwnd, HDC hdc, UINT flags );
W32KAPI LONG    WINAPI NtUserQueryDisplayConfig( UINT32 flags, UINT32 *paths_count, DISPLAYCONFIG_PATH_INFO *paths,
                                                 UINT32 *modes_count, DISPLAYCONFIG_MODE_INFO *modes,
                                                 DISPLAYCONFIG_TOPOLOGY_ID *topology_id);
W32KAPI UINT_PTR WINAPI NtUserQueryInputContext( HIMC handle, UINT attr );
W32KAPI HANDLE  WINAPI NtUserQueryWindow( HWND hwnd, WINDOWINFOCLASS cls );
W32KAPI HWND    WINAPI NtUserRealChildWindowFromPoint( HWND parent, LONG x, LONG y );
W32KAPI UINT    WINAPI NtUserRealizePalette( HDC hdc );
W32KAPI BOOL    WINAPI NtUserRedrawWindow( HWND hwnd, const RECT *rect, HRGN hrgn, UINT flags );
W32KAPI ATOM    WINAPI NtUserRegisterClassExWOW( const WNDCLASSEXW *wc, UNICODE_STRING *name, UNICODE_STRING *version,
                                                 struct client_menu_name *client_menu_name, DWORD fnid, DWORD flags,
                                                 DWORD *wow );
W32KAPI BOOL    WINAPI NtUserRegisterHotKey( HWND hwnd, INT id, UINT modifiers, UINT vk );
W32KAPI BOOL    WINAPI NtUserRegisterRawInputDevices( const RAWINPUTDEVICE *devices, UINT device_count, UINT size );
W32KAPI BOOL    WINAPI NtUserRegisterTouchPadCapable( BOOL capable );
W32KAPI ATOM    WINAPI NtUserRegisterWindowMessage( UNICODE_STRING *name );
W32KAPI BOOL    WINAPI NtUserReleaseCapture(void);
W32KAPI INT     WINAPI NtUserReleaseDC( HDC hdc );
W32KAPI BOOL    WINAPI NtUserRemoveClipboardFormatListener( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserRemoveMenu( HMENU menu, UINT id, UINT flags );
W32KAPI HANDLE  WINAPI NtUserRemoveProp( HWND hwnd, const WCHAR *str );
W32KAPI BOOL    WINAPI NtUserReplyMessage( LRESULT result );
W32KAPI INT     WINAPI NtUserScheduleDispatchNotification( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserScrollDC( HDC hdc, INT dx, INT dy, const RECT *scroll, const RECT *clip,
                                       HRGN ret_update_rgn, RECT *update_rect );
W32KAPI INT     WINAPI NtUserScrollWindowEx( HWND hwnd, INT dx, INT dy, const RECT *rect,
                                             const RECT *clip_rect, HRGN update_rgn,
                                             RECT *update_rect, UINT flags );
W32KAPI HPALETTE WINAPI NtUserSelectPalette( HDC hdc, HPALETTE palette, WORD force_background );
W32KAPI UINT     WINAPI NtUserSendInput( UINT count, INPUT *inputs, int size );
W32KAPI HWND     WINAPI NtUserSetActiveWindow( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetAdditionalForegroundBoostProcesses( HWND hwnd, DWORD count, HANDLE *handles );
W32KAPI HWND     WINAPI NtUserSetCapture( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetCaretBlinkTime( unsigned int time );
W32KAPI BOOL     WINAPI NtUserSetCaretPos( INT x, INT y );
W32KAPI DWORD    WINAPI NtUserSetClassLong( HWND hwnd, INT offset, LONG newval, BOOL ansi );
W32KAPI ULONG_PTR WINAPI NtUserSetClassLongPtr( HWND hwnd, INT offset, LONG_PTR newval, BOOL ansi );
W32KAPI WORD    WINAPI NtUserSetClassWord( HWND hwnd, INT offset, WORD newval );
W32KAPI NTSTATUS WINAPI NtUserSetClipboardData( UINT format, HANDLE handle, struct set_clipboard_params *params );
W32KAPI HWND    WINAPI NtUserSetClipboardViewer( HWND hwnd );
W32KAPI HCURSOR WINAPI NtUserSetCursor( HCURSOR cursor );
W32KAPI BOOL    WINAPI NtUserSetCursorIconData( HCURSOR cursor, UNICODE_STRING *module, UNICODE_STRING *res_name,
                                                struct cursoricon_desc *desc );
W32KAPI BOOL    WINAPI NtUserSetCursorPos( INT x, INT y );
W32KAPI HWND    WINAPI NtUserSetFocus( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserSetForegroundWindow( HWND hwnd );
W32KAPI void    WINAPI NtUserSetInternalWindowPos( HWND hwnd, UINT cmd, RECT *rect, POINT *pt );
W32KAPI BOOL    WINAPI NtUserSetKeyboardState( BYTE *state );
W32KAPI BOOL    WINAPI NtUserSetLayeredWindowAttributes( HWND hwnd, COLORREF key, BYTE alpha, DWORD flags );
W32KAPI BOOL    WINAPI NtUserSetMenu( HWND hwnd, HMENU menu, ULONG_PTR arg3 );
W32KAPI BOOL    WINAPI NtUserSetMenuContextHelpId( HMENU handle, DWORD id );
W32KAPI BOOL    WINAPI NtUserSetMenuDefaultItem( HMENU handle, UINT item, UINT bypos );
W32KAPI BOOL    WINAPI NtUserSetObjectInformation( HANDLE handle, INT index, void *info, DWORD len );
W32KAPI HWND    WINAPI NtUserSetParent( HWND hwnd, HWND parent );
W32KAPI BOOL    WINAPI NtUserSetProcessDefaultLayout( ULONG layout );
W32KAPI BOOL    WINAPI NtUserSetProcessDpiAwarenessContext( ULONG awareness, ULONG unknown );
W32KAPI BOOL    WINAPI NtUserSetProcessWindowStation( HWINSTA handle );
W32KAPI HWND    WINAPI NtUserSetProgmanWindow( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserSetProp( HWND hwnd, const WCHAR *str, HANDLE handle );
W32KAPI INT     WINAPI NtUserSetScrollInfo( HWND hwnd, INT bar, const SCROLLINFO *info, BOOL redraw );
W32KAPI BOOL    WINAPI NtUserSetShellWindowEx( HWND shell, HWND list_view );
W32KAPI BOOL    WINAPI NtUserSetSysColors( INT count, const INT *colors, const COLORREF *values, ULONG_PTR arg4 );
W32KAPI BOOL    WINAPI NtUserSetSystemMenu( HWND hwnd, HMENU menu );
W32KAPI UINT_PTR WINAPI NtUserSetSystemTimer( HWND hwnd, UINT_PTR id, UINT timeout );
W32KAPI BOOL    WINAPI NtUserSetTaskmanWindow( HWND hwnd );
W32KAPI BOOL    WINAPI NtUserSetThreadDesktop( HDESK handle );
W32KAPI UINT_PTR WINAPI NtUserSetTimer( HWND hwnd, UINT_PTR id, UINT timeout, TIMERPROC proc, ULONG tolerance );
W32KAPI BOOL    WINAPI NtUserSetWindowContextHelpId( HWND hwnd, DWORD id );
W32KAPI LONG    WINAPI NtUserSetWindowLong( HWND hwnd, INT offset, LONG newval, BOOL ansi );
W32KAPI LONG_PTR WINAPI NtUserSetWindowLongPtr( HWND hwnd, INT offset, LONG_PTR newval, BOOL ansi );
W32KAPI BOOL    WINAPI NtUserSetWindowPlacement( HWND hwnd, const WINDOWPLACEMENT *wpl );
W32KAPI BOOL    WINAPI NtUserSetWindowPos( HWND hwnd, HWND after, INT x, INT y, INT cx, INT cy, UINT flags );
W32KAPI int     WINAPI NtUserSetWindowRgn( HWND hwnd, HRGN hrgn, BOOL redraw );
W32KAPI WORD    WINAPI NtUserSetWindowWord( HWND hwnd, INT offset, WORD newval );
W32KAPI HHOOK   WINAPI NtUserSetWindowsHookEx( HINSTANCE inst, UNICODE_STRING *module, DWORD tid, INT id,
                                               HOOKPROC proc, BOOL ansi );
W32KAPI HWINEVENTHOOK WINAPI NtUserSetWinEventHook( DWORD event_min, DWORD event_max, HMODULE inst,
                                                    UNICODE_STRING *module, WINEVENTPROC proc,
                                                    DWORD pid, DWORD tid, DWORD flags );
W32KAPI BOOL    WINAPI NtUserShowCaret( HWND hwnd );
W32KAPI INT     WINAPI NtUserShowCursor( BOOL show );
W32KAPI BOOL    WINAPI NtUserShowOwnedPopups( HWND owner, BOOL show );
W32KAPI BOOL    WINAPI NtUserShowScrollBar( HWND hwnd, INT bar, BOOL show );
W32KAPI BOOL    WINAPI NtUserShowWindow( HWND hwnd, INT cmd );
W32KAPI BOOL    WINAPI NtUserShowWindowAsync( HWND hwnd, INT cmd );
W32KAPI BOOL    WINAPI NtUserSystemParametersInfo( UINT action, UINT val, void *ptr, UINT winini );
W32KAPI BOOL    WINAPI NtUserSystemParametersInfoForDpi( UINT action, UINT val, PVOID ptr, UINT winini, UINT dpi );
W32KAPI BOOL    WINAPI NtUserSwitchDesktop( HDESK desktop, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL    WINAPI NtUserThunkedMenuInfo( HMENU menu, const MENUINFO *info );
W32KAPI UINT    WINAPI NtUserThunkedMenuItemInfo( HMENU menu, UINT pos, UINT flags, UINT method,
                                                  MENUITEMINFOW *info, UNICODE_STRING *str );
W32KAPI INT     WINAPI NtUserToUnicodeEx( UINT virt, UINT scan, const BYTE *state,
                                          WCHAR *str, int size, UINT flags, HKL layout );
W32KAPI BOOL    WINAPI NtUserTrackMouseEvent( TRACKMOUSEEVENT *info );
W32KAPI BOOL    WINAPI NtUserTrackPopupMenuEx( HMENU handle, UINT flags, INT x, INT y, HWND hwnd, TPMPARAMS *params );
W32KAPI INT     WINAPI NtUserTranslateAccelerator( HWND hwnd, HACCEL accel, MSG *msg );
W32KAPI BOOL    WINAPI NtUserTranslateMessage( const MSG *msg, UINT flags );
W32KAPI BOOL    WINAPI NtUserUnhookWinEvent( HWINEVENTHOOK hEventHook );
W32KAPI BOOL    WINAPI NtUserUnhookWindowsHook( INT id, HOOKPROC proc );
W32KAPI BOOL    WINAPI NtUserUnhookWindowsHookEx( HHOOK handle );
W32KAPI BOOL    WINAPI NtUserUnregisterClass( UNICODE_STRING *name, HINSTANCE instance,
                                              struct client_menu_name *client_menu_name );
W32KAPI BOOL    WINAPI NtUserUnregisterHotKey( HWND hwnd, INT id );
W32KAPI BOOL    WINAPI NtUserUpdateInputContext( HIMC handle, UINT attr, UINT_PTR value );
W32KAPI BOOL    WINAPI NtUserUpdateLayeredWindow( HWND hwnd, HDC hdc_dst, const POINT *pts_dst, const SIZE *size,
                                                  HDC hdc_src, const POINT *pts_src, COLORREF key,
                                                  const BLENDFUNCTION *blend, DWORD flags, const RECT *dirty );
W32KAPI BOOL    WINAPI NtUserValidateRect( HWND hwnd, const RECT *rect );
W32KAPI BOOL    WINAPI NtUserValidateRgn( HWND hwnd, HRGN hrgn );
W32KAPI WORD    WINAPI NtUserVkKeyScanEx( WCHAR chr, HKL layout, ULONG_PTR arg3 );
W32KAPI DWORD   WINAPI NtUserWaitForInputIdle( HANDLE process, DWORD timeout, BOOL wow );
W32KAPI BOOL    WINAPI NtUserWaitMessage(void);
W32KAPI HWND    WINAPI NtUserWindowFromDC( HDC hdc );
W32KAPI HWND    WINAPI NtUserWindowFromPoint( LONG x, LONG y );
W32KAPI BOOL     WINAPI NtUserIsTopLevelWindow( HWND hwnd );
W32KAPI HWND     WINAPI NtUserGetTopLevelWindow( HWND hwnd );
W32KAPI HANDLE   WINAPI NtUserGetWindowProcessHandle( HWND hwnd, ACCESS_MASK access );
W32KAPI BOOL     WINAPI NtUserCheckWindowThreadDesktop( HWND hwnd, DWORD tid );
W32KAPI BOOL     WINAPI NtUserSetChildWindowNoActivate( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserIsWindowBroadcastingDpiToChildren( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserEnableWindowGDIScaledDpiMessage( HWND hwnd, BOOL enable );
W32KAPI BOOL     WINAPI NtUserIsWindowGDIScaledDpiMessageEnabled( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSuppressWindowDisplayChange( HWND hwnd, BOOL suppress );
W32KAPI BOOL     WINAPI NtUserIsWindowDisplayChangeSuppressed( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserEnableWindowResizeOptimization( HWND hwnd, BOOL enable, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserEnableResizeLayoutSynchronization( HWND hwnd, BOOL enable );
W32KAPI BOOL     WINAPI NtUserIsResizeLayoutSynchronizationEnabled( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserEnableMouseInPointerForWindow( HWND hwnd, BOOL enable );
W32KAPI BOOL     WINAPI NtUserEnableWindowShellWindowManagementBehavior( HWND hwnd, BOOL enable, void *reserved );
W32KAPI BOOL     WINAPI NtUserMarkWindowForRawMouse( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserDeferWindowDpiChanges( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserRestoreWindowDpiChanges( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserEnableModernAppWindowKeyboardIntercept( HWND hwnd, BOOL enable );
W32KAPI BOOL     WINAPI NtUserGetWindowBand( HWND hwnd, DWORD * band );
W32KAPI BOOL     WINAPI NtUserSetWindowBand( HWND hwnd, HWND insert_after, DWORD band );
W32KAPI BOOL     WINAPI NtUserSetWindowState( HWND hwnd, UINT state );
W32KAPI BOOL     WINAPI NtUserClearWindowState( HWND hwnd, UINT state );
W32KAPI BOOL     WINAPI NtUserGetWindowMinimizeRect( HWND hwnd, RECT * rect );
W32KAPI BOOL     WINAPI NtUserCanCurrentThreadChangeForeground( void );
W32KAPI DWORD    WINAPI NtUserGetQueueStatusReadonly( UINT flags );
W32KAPI BOOL     WINAPI NtUserQuerySendMessage( MSG * msg );
W32KAPI HDESK    WINAPI NtUserOpenThreadDesktop( DWORD tid, DWORD flags, BOOL inherit, ACCESS_MASK access );
W32KAPI BOOL     WINAPI NtUserThreadMessageQueueAttached( DWORD tid );
W32KAPI BOOL     WINAPI NtUserCheckProcessSession( DWORD pid );
W32KAPI BOOL     WINAPI NtUserLockWindowStation( HWINSTA handle );
W32KAPI BOOL     WINAPI NtUserUnlockWindowStation( HWINSTA handle );
W32KAPI BOOL     WINAPI NtUserTestForInteractiveUser( LUID * luid );
W32KAPI DWORD    WINAPI NtUserCalcMenuBar( HWND hwnd, DWORD left, DWORD right, DWORD top, RECT * rect );
W32KAPI DWORD    WINAPI NtUserPaintMenuBar( HWND hwnd, HDC hdc, DWORD left, DWORD right, DWORD top, BOOL active );
W32KAPI UINT     WINAPI NtUserGetMenuIndex( HMENU menu, HMENU sub );
W32KAPI BOOL     WINAPI NtUserSetMenuFlagRtoL( HMENU menu );
W32KAPI BOOL     WINAPI NtUserSetSysMenu( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetDialogSystemMenu( HWND hwnd );
W32KAPI void     WINAPI NtUserZapActiveAndFocus( void );
W32KAPI BOOL     WINAPI NtUserClearForeground( void );
W32KAPI HBRUSH   WINAPI NtUserGetControlColor( HWND parent, HWND hwnd, HDC hdc, UINT msg );
W32KAPI HBRUSH   WINAPI NtUserGetControlBrush( HWND hwnd, HDC hdc, UINT msg );
W32KAPI BOOL     WINAPI NtUserFillWindow( HWND parent, HWND hwnd, HDC hdc, HBRUSH brush );
W32KAPI BOOL     WINAPI NtUserRedrawFrame( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserRedrawFrameAndHook( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserRedrawTitle( HWND hwnd, UINT flags );
W32KAPI BOOL     WINAPI NtUserUpdateClientRect( HWND hwnd );
W32KAPI INT      WINAPI NtUserSetWindowRgnEx( HWND hwnd, HRGN hrgn, BOOL redraw );
W32KAPI HANDLE   WINAPI NtUserGetClassIcoCur( HWND hwnd, INT index );
W32KAPI BOOL     WINAPI NtUserMinMaximize( HWND hwnd, UINT cmd, BOOL keep_hidden );
W32KAPI BOOL     WINAPI NtUserSetMsgBox( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserClearWakeMask( void );
W32KAPI HWND     WINAPI NtUserGetSendMessageReceiver( DWORD tid );
W32KAPI DWORD    WINAPI NtUserSetThreadState( DWORD flags, DWORD mask );
W32KAPI BOOL     WINAPI NtUserRealWaitMessageEx( UINT mask, DWORD timeout );
W32KAPI BOOL     WINAPI NtUserWaitAvailableMessageEx( UINT mask, DWORD timeout );
W32KAPI BOOL     WINAPI NtUserRealInternalGetMessage( MSG * msg, HWND hwnd, UINT first, UINT last, UINT flags, BOOL get );
W32KAPI UINT     WINAPI NtUserGetDpiForCurrentProcess( void );
W32KAPI BOOL     WINAPI NtUserSetVisible( HWND hwnd, BOOL visible );
W32KAPI BOOL     WINAPI NtUserValidateHandleSecure( HANDLE handle );
W32KAPI BOOL     WINAPI NtUserGetDesktopID( HDESK desktop, ULONGLONG * id );
W32KAPI HDESK    WINAPI NtUserGetInputDesktop( void );
W32KAPI BOOL     WINAPI NtUserSetProcessMousewheelRoutingMode( DWORD mode );
W32KAPI DWORD    WINAPI NtUserSetProcessInteractionFlags( DWORD flags, DWORD mask, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserInheritWindowMonitor( HWND hwnd, HWND inherit );
W32KAPI void     WINAPI NtUserRegisterSystemThread( DWORD flags );
W32KAPI BOOL     WINAPI NtUserRegisterTasklist( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetProcessLaunchForegroundPolicy( DWORD pid, DWORD policy );
W32KAPI BOOL     WINAPI NtUserEnableShellWindowManagementBehavior( HWND hwnd, BOOL enable );
W32KAPI HANDLE   WINAPI NtUserGetQueueIocp( void );
W32KAPI HANDLE   WINAPI NtUserInitThreadCoreMessagingIocp( HWND hwnd, DWORD * flags );
W32KAPI BOOL     WINAPI NtUserDrainThreadCoreMessagingCompletions( void );
W32KAPI BOOL     WINAPI NtUserRemoveQueueCompletion( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserAcquireIAMKey( ULONG_PTR *key );
W32KAPI BOOL     WINAPI NtUserAcquireInteractiveControlBackgroundAccess( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserAddVisualIdentifier( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserAutoPromoteMouseInPointer( BOOL enable );
W32KAPI BOOL     WINAPI NtUserAutoRotateScreen( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserBeginLayoutUpdate( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserBitBltSysBmp( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserBroadcastThemeChangeEvent( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserCancelQueueEventCompletionPacket( void );
W32KAPI BOOL     WINAPI NtUserCheckImeShowStatusInThread( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserCheckProcessForClipboardAccess( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserCitSetInfo( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserCompositionInputSinkLuidFromPoint( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserCompositionInputSinkViewInstanceIdFromPoint( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserConfigureActivationObject( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserConfirmResizeCommit( ULONG_PTR arg1 );
W32KAPI HANDLE   WINAPI NtUserConvertMemHandle( void *data, ULONG size );
W32KAPI BOOL     WINAPI NtUserCreateActivationObject( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserCreateBaseWindow( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserCreateDCompositionHwndTarget( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtUserCreateLocalMemHandle( HANDLE handle, void *buffer, ULONG size, ULONG *needed );
W32KAPI BOOL     WINAPI NtUserCreatePalmRejectionDelayZone( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI HSYNTHETICPOINTERDEVICE WINAPI NtUserCreateSyntheticPointerDevice2( const SYNTHETIC_DEVICE_CREATION_PARAMS *params, void *reserved );
W32KAPI HWINSTA  WINAPI NtUserCreateWindowStationEx( OBJECT_ATTRIBUTES *attr, ACCESS_MASK mask, ULONG arg3, ULONG arg4, ULONG arg5, ULONG arg6, ULONG arg7, ULONG arg8, ULONG arg9 );
W32KAPI BOOL     WINAPI NtUserCsDdeUninitialize( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserCtxDisplayIOCtl( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtUserDWP_GetEnabledPopupOffset( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserDdeInitialize( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserDefSetText( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserDeferredDesktopRotation( void );
W32KAPI BOOL     WINAPI NtUserDelegateCapturePointers( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserDelegateInput( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI BOOL     WINAPI NtUserDestroyActivationObject( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserDestroyDCompositionHwndTarget( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserDestroyPalmRejectionDelayZone( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserDisableImmersiveOwner( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserDisableProcessWindowFiltering( void );
W32KAPI BOOL     WINAPI NtUserDoInitMessagePumpHook( void );
W32KAPI BOOL     WINAPI NtUserDoUninitMessagePumpHook( void );
W32KAPI BOOL     WINAPI NtUserDownlevelTouchpad( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI HANDLE   WINAPI NtUserDwmGetRemoteSessionOcclusionEvent( void );
W32KAPI BOOL     WINAPI NtUserDwmGetRemoteSessionOcclusionState( void );
W32KAPI BOOL     WINAPI NtUserDwmKernelShutdown( void );
W32KAPI BOOL     WINAPI NtUserDwmKernelStartup( void );
W32KAPI BOOL     WINAPI NtUserDwmLockScreenUpdates( BOOL lock );
W32KAPI BOOL     WINAPI NtUserDwmValidateWindow( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserDwmWindowNotificationsEnabled( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserEnableIAMAccess( ULONG_PTR key, BOOL enable );
W32KAPI BOOL     WINAPI NtUserEnableMouseInputForCursorSuppression( BOOL enable );
W32KAPI BOOL     WINAPI NtUserEnableSessionForMMCSS( BOOL enable );
W32KAPI BOOL     WINAPI NtUserEnableSoftwareCursorForScreenCapture( BOOL enable );
W32KAPI BOOL     WINAPI NtUserEnableTouchPad( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserEnsureDpiDepSysMetCacheForPlateau( UINT dpi );
W32KAPI BOOL     WINAPI NtUserEvent( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserForceEnableNumpadTranslation( BOOL enable );
W32KAPI BOOL     WINAPI NtUserForceWindowToDpiForTest( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI HWND     WINAPI NtUserFrostCrashedWindow( HWND crashed, HWND frost );
W32KAPI BOOL     WINAPI NtUserFunctionalizeDisplayConfig( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI BOOL     WINAPI NtUserGetActiveProcessesDpis( void );
W32KAPI DWORD    WINAPI NtUserGetAppImeLevel( HWND hwnd );
W32KAPI ULONG_PTR WINAPI NtUserGetCPD( HWND hwnd, DWORD flags, ULONG_PTR proc );
W32KAPI BOOL     WINAPI NtUserGetClipboardAccessToken( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetCurrentDpiInfoForWindow( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetDCompositionHwndBitmap( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetDManipHookInitFunction( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetDesktopVisualTransform( ULONG_PTR arg1 );
W32KAPI DWORD    WINAPI NtUserGetDeviceChangeInfo( void );
W32KAPI HCURSOR  WINAPI NtUserGetDwmCursorShape( void *reserved1, void *reserved2, void *reserved3, void *reserved4 );
W32KAPI BOOL     WINAPI NtUserGetExtendedPointerDeviceProperty( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetHDevName( HANDLE hdev, WCHAR *name );
W32KAPI BOOL     WINAPI NtUserGetHimetricScaleFactorFromPixelLocation( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserGetImeInfoEx( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetInputContainerId( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserGetInputEvent( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserGetInputLocaleInfo( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetInteractiveControlDeviceInfo( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetInteractiveControlInfo( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetInteractiveCtrlSupportedWaveforms( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserGetLatestInputMessageData( void );
W32KAPI BOOL     WINAPI NtUserGetMinuserIdForBaseWindow( ULONG_PTR arg1 );
W32KAPI HWND     WINAPI NtUserGetModernAppWindow( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserGetOemBitmapSize( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetOwnerTransformedMonitorRect( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserGetPhysicalDeviceRect( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetPointerDeviceInputSpace( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetPointerDeviceOrientation( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetPointerFrameTimes( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserGetPointerIdForPromotion( void );
W32KAPI BOOL     WINAPI NtUserGetPointerProprietaryId( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetProcessUIContextInformation( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI HANDLE     WINAPI NtUserGetProp2( HWND hwnd, void *name );
W32KAPI BOOL     WINAPI NtUserGetRequiredCursorSizes( UINT *sizes, UINT *count );
W32KAPI BOOL     WINAPI NtUserGetResizeDCompositionSynchronizationObject( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetSharedWindowData( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserGetSysMenuOffset( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserGetSystemContentRects( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetTouchValidationStatus( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserGetUniformSpaceMapping( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetWOWClass( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetWinStationInfo( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserGetWindowCompositionAttribute( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetWindowCompositionInfo( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserGetWindowTrackInfoAsync( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserHandleDelegatedInput( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserHandleSystemThreadCreationFailure( void );
W32KAPI BOOL     WINAPI NtUserHardErrorControl( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserHideCursorNoCapture( void );
W32KAPI BOOL     WINAPI NtUserHidePointerContactVisualization( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserHwndQueryRedirectionInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserHwndSetRedirectionInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserInitAnsiOem( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserInitializeGenericHidInjection( const struct _RIMIDE_GENERIC_HID_DEVICE_PROPERTIES *props, HANDLE *device );
W32KAPI BOOL     WINAPI NtUserInitializeInputDeviceInjection( USHORT page, USHORT usage, const USAGE_PROPERTIES *usages, ULONG count, HMONITOR monitor, DWORD visual_mode, HANDLE *device );
W32KAPI BOOL     WINAPI NtUserInjectDeviceInput( HANDLE device, const INPUT_INJECTION_VALUE *values, UINT32 count );
W32KAPI BOOL     WINAPI NtUserInjectGenericHidInput( HANDLE device, const UCHAR *report, ULONG length );
W32KAPI BOOL     WINAPI NtUserInjectGesture( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserInjectKeyboardInput( const KEYBDINPUT *inputs, UINT32 count );
W32KAPI BOOL     WINAPI NtUserInjectMouseInput( const MOUSEINPUT *inputs, UINT32 count );
W32KAPI BOOL     WINAPI NtUserInjectPointerInput( HSYNTHETICPOINTERDEVICE device, const POINTER_TYPE_INFO *info, UINT32 count );
W32KAPI BOOL     WINAPI NtUserInjectTouchpadAction( HSYNTHETICPOINTERDEVICE device, TOUCHPAD_ACTION action );
W32KAPI BOOL     WINAPI NtUserInteractiveControlQueryUsage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserInternalToUnicode( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI NTSTATUS WINAPI NtUserLW_LoadFonts( BOOL remote );
W32KAPI BOOL     WINAPI NtUserLayoutCompleted( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserLinkDpiCursor( HCURSOR cursor, HCURSOR dpi_cursor, UINT dpi );
W32KAPI BOOL     WINAPI NtUserLoadCursorsAndIcons( void );
W32KAPI BOOL     WINAPI NtUserLoadUserApiHook( void );
W32KAPI BOOL     WINAPI NtUserLockCursor( const RECT *rect );
W32KAPI BOOL     WINAPI NtUserMNDragLeave( void );
W32KAPI BOOL     WINAPI NtUserMNDragOver( const POINT *pt, void *info );
W32KAPI BOOL     WINAPI NtUserMagControl( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserMagGetContextInformation( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserMagSetContextInformation( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI void *   WINAPI NtUserMapDesktopObject( HANDLE handle );
W32KAPI BOOL     WINAPI NtUserMapPointsByVisualIdentifier( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserMinInitialize( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserNavigateFocus( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserNlsKbdSendIMENotification( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserNotifyOverlayWindow( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserNotifyProcessCreate( DWORD pid, DWORD parent_tid, DWORD data, DWORD flags );
W32KAPI BOOL     WINAPI NtUserPaintMonitor( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserPostKeyboardInputMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserPrepareForLogoff( void );
W32KAPI BOOL     WINAPI NtUserProcessInkFeedbackCommand( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserPromoteMouseInPointer( BOOL enable );
W32KAPI BOOL     WINAPI NtUserPromotePointer( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserPromotePrimaryPointerToDrag( void );
W32KAPI HWND     WINAPI NtUserQueryBSDRWindow( void );
W32KAPI BOOL     WINAPI NtUserQueryInformationThread( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserRaiseLowerShellWindow( HWND hwnd, DWORD raise );
W32KAPI BOOL     WINAPI NtUserReassociateQueueEventCompletionPacket( void );
W32KAPI BOOL     WINAPI NtUserRegisterBSDRWindow( HWND hwnd, ULONG_PTR value );
W32KAPI BOOL     WINAPI NtUserRegisterCoreMessagingEndPoint( void );
W32KAPI BOOL     WINAPI NtUserRegisterDManipHook( void );
W32KAPI BOOL     WINAPI NtUserRegisterEdgy( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserRegisterErrorReportingDialog( HWND hwnd, DWORD flags );
W32KAPI BOOL     WINAPI NtUserRegisterForCustomDockTargets( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserRegisterLPK( DWORD entry_points );
W32KAPI BOOL     WINAPI NtUserRegisterManipulationThread( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserRegisterSessionPort( HANDLE port );
W32KAPI BOOL     WINAPI NtUserRegisterSiblingFrostWindow( HWND sibling, HWND frost );
W32KAPI BOOL     WINAPI NtUserRegisterUserApiHook( UNICODE_STRING *module, UNICODE_STRING *function,
                                                     UNICODE_STRING *wow_module, UNICODE_STRING *wow_function );
W32KAPI BOOL     WINAPI NtUserRegisterWindowArrangementCallout( HWND hwnd, BOOL reg );
W32KAPI BOOL     WINAPI NtUserReleaseDwmHitTestWaiters( void );
W32KAPI BOOL     WINAPI NtUserRemoteConnect( void *data, ULONG name_len, WCHAR *name );
W32KAPI BOOL     WINAPI NtUserRemoteConnectState( void );
W32KAPI BOOL     WINAPI NtUserRemoteConsoleShadowStop( void );
W32KAPI BOOL     WINAPI NtUserRemoteDisconnect( void );
W32KAPI BOOL     WINAPI NtUserRemoteNotify( void *notification );
W32KAPI BOOL     WINAPI NtUserRemotePassthruDisable( void );
W32KAPI BOOL     WINAPI NtUserRemotePassthruEnable( void );
W32KAPI BOOL     WINAPI NtUserRemoteReconnect( void *data );
W32KAPI BOOL     WINAPI NtUserRemoteRedrawRectangle( LONG left, LONG top, LONG right, LONG bottom );
W32KAPI BOOL     WINAPI NtUserRemoteRedrawScreen( void );
W32KAPI BOOL     WINAPI NtUserRemoteShadowCleanup( void *data, ULONG size );
W32KAPI BOOL     WINAPI NtUserRemoteShadowSetup( void );
W32KAPI BOOL     WINAPI NtUserRemoteShadowStart( void *data, ULONG size );
W32KAPI BOOL     WINAPI NtUserRemoteShadowStop( void );
W32KAPI BOOL     WINAPI NtUserRemoteStopScreenUpdates( void );
W32KAPI BOOL     WINAPI NtUserRemoteThinwireStats( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserRemoveInjectionDevice( HSYNTHETICPOINTERDEVICE device );
W32KAPI BOOL     WINAPI NtUserRemoveVisualIdentifier( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserReportInertia( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI BOOL     WINAPI NtUserResolveDesktopForWOW( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserSBGetParms( HWND hwnd, INT bar, void *data, SCROLLINFO *info );
W32KAPI INT      WINAPI NtUserScaleSystemMetricForDPIWithoutCache( INT index, UINT dpi );
W32KAPI BOOL     WINAPI NtUserSendEventMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserSendInteractiveControlHapticsReport( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserSetActivationFilter( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetActiveProcessForMonitor( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetAdditionalPowerThrottlingProcess( HANDLE process, DWORD throttle, void *reserved );
W32KAPI BOOL     WINAPI NtUserSetAppImeLevel( HWND hwnd, DWORD level );
W32KAPI BOOL     WINAPI NtUserSetAutoRotation( BOOL enable );
W32KAPI BOOL     WINAPI NtUserSetBridgeWindowChild( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetBrokeredForeground( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetCalibrationData( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserSetCancelRotationDelayHintWindow( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetCoreWindow( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetCoreWindowPartner( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserSetCoveredWindowStates( void *states, DWORD count, void *reserved );
W32KAPI BOOL     WINAPI NtUserSetCursorIconDataEx( HCURSOR cursor, UNICODE_STRING *module, UNICODE_STRING *res_name,
                                                  struct cursoricon_desc *desc, UINT dpi );
W32KAPI BOOL     WINAPI NtUserSetDesktopColorTransform( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserSetDesktopVisualInputSink( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetDisplayMapping( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetDpiForWindow( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetFeatureReportResponse( HANDLE device, const INPUT_INJECTION_VALUE *values, UINT32 count );
W32KAPI BOOL     WINAPI NtUserSetForegroundRedirectionForActivationObject( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetForegroundWindowForApplication( HWND hwnd );
W32KAPI BOOL     WINAPI NtUserSetFullscreenMagnifierOffsetsDWMUpdated( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserSetImeInfoEx( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserSetImeOwnerWindow( HWND ime, HWND owner );
W32KAPI BOOL     WINAPI NtUserSetInformationThread( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserSetInputServiceState( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetInteractiveControlFocus( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserSetInteractiveCtrlRotationAngle( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserSetMagnificationDesktopMagnifierOffsetsDWMUpdated( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserSetManipulationInputTarget( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI BOOL     WINAPI NtUserSetMirrorRendering( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetModernAppWindow( HWND hwnd, HWND partner );
W32KAPI BOOL     WINAPI NtUserSetMonitorWorkArea( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetProcessUIAccessZorder( void );
W32KAPI BOOL     WINAPI NtUserSetProcessWin32Capabilities( void );
W32KAPI BOOL     WINAPI NtUserSetProp2( HWND hwnd, void *name, HANDLE data );
W32KAPI BOOL     WINAPI NtUserSetSensorPresence( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserSetSharedWindowData( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserSetShellSpecialWindow( void );
W32KAPI BOOL     WINAPI NtUserSetSystemContentRects( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetTSFEventState( DWORD state );
W32KAPI BOOL     WINAPI NtUserSetTargetForResourceBrokering( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetThreadInputBlocked( DWORD tid, BOOL blocked );
W32KAPI BOOL     WINAPI NtUserSetThreadLayoutHandles( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetThreadQueueMergeSetting( DWORD tid, DWORD setting );
W32KAPI BOOL     WINAPI NtUserSetUserObjectCapability( HANDLE object, DWORD capability, DWORD enable, void *reserved );
W32KAPI BOOL     WINAPI NtUserSetWaitForQueueAttach( BOOL wait );
W32KAPI BOOL     WINAPI NtUserSetWatermarkStrings( const UNICODE_STRING *str );
W32KAPI BOOL     WINAPI NtUserSetWindowCompositionAttribute( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserSetWindowCompositionTransition( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7 );
W32KAPI BOOL     WINAPI NtUserSetWindowMessageCapability( HWND hwnd, DWORD message, DWORD capability, void *reserved );
W32KAPI BOOL     WINAPI NtUserSetWindowShowState( HWND hwnd, UINT show_state, const RECT *rect, DWORD flags );
W32KAPI BOOL     WINAPI NtUserShellForegroundBoostProcess( HANDLE process, DWORD boost );
W32KAPI BOOL     WINAPI NtUserShellHandwritingDelegateInput( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserShellHandwritingHandleDelegatedInput( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserShellHandwritingUndelegateInput( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserShellMigrateWindow( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserShellRegisterHotKey( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserShellSetWindowPos( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI BOOL     WINAPI NtUserShowStartGlass( DWORD flags );
W32KAPI BOOL     WINAPI NtUserShowSystemCursor( BOOL show );
W32KAPI BOOL     WINAPI NtUserSignalRedirectionStartComplete( void );
W32KAPI BOOL     WINAPI NtUserSlicerControl( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserStopAndEndInertia( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserTransformPoint( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserTransformRect( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI BOOL     WINAPI NtUserUndelegateInput( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserUnregisterSessionPort( void );
W32KAPI BOOL     WINAPI NtUserUnregisterUserApiHook( void );
W32KAPI BOOL     WINAPI NtUserUpdateDefaultDesktopThumbnail( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI BOOL     WINAPI NtUserUpdateInstance( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserUpdatePerUserImmEnabling( void );
W32KAPI BOOL     WINAPI NtUserUpdateWindowInputSinkHints( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserUpdateWindowTrackingInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI BOOL     WINAPI NtUserUpdateWindows( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI BOOL     WINAPI NtUserUserPowerCalloutWorker( void );
W32KAPI BOOL     WINAPI NtUserValidateTimerCallback( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserWaitForRedirectionStartComplete( void );
W32KAPI BOOL     WINAPI NtUserWakeRITForShutdown( void );
W32KAPI BOOL     WINAPI NtUserLockWorkStation( void );
W32KAPI BOOL     WINAPI NtUserIsMouseInputEnabled( void );
W32KAPI NTSTATUS WINAPI NtBindCompositionSurface( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI NTSTATUS WINAPI NtCompositionSetDropTarget( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtCompositorNotifyExitWindows( void );
W32KAPI NTSTATUS WINAPI NtConfigureInputSpace( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtConfirmCompositionSurfaceIndependentFlipEntry( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtCreateImplicitCompositionInputSink( const void *desc, HANDLE *sink );
W32KAPI NTSTATUS WINAPI NtDCompositionAddCrossDeviceVisualChild( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7 );
W32KAPI NTSTATUS WINAPI NtDCompositionBeginFrame( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionBoostCompositorClock( BOOL enable );
W32KAPI NTSTATUS WINAPI NtDCompositionCommitSynchronizationObject( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDCompositionConfirmFrame( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionConnectPipe( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionCreateAndBindSharedSection( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtDCompositionCreateBufferCollection( void *reserved1, void *reserved2, void *reserved3, void *reserved4, void *reserved5 );
W32KAPI NTSTATUS WINAPI NtDCompositionCreateSharedResourceHandle( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionCreateSynchronizationObject( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDCompositionDuplicateHandleToProcess( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionDuplicateSwapchainHandleToDwm( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionEnableMMCSS( BOOL enable );
W32KAPI NTSTATUS WINAPI NtDCompositionGetBatchId( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetChannels( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetConnectionBatch( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetDeletedResources( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetFrameId( ULONG type, ULONG64 *frame_id );
W32KAPI NTSTATUS WINAPI NtDCompositionGetFrameIdFromBatchId( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetFrameLegacyTokens( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetFrameStatistics( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetFrameSurfaceUpdates( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionGetStatistics( ULONG_PTR frame_id, struct tagCOMPOSITION_FRAME_STATS *stats, UINT count, struct tagCOMPOSITION_TARGET_ID *targets, UINT *actual );
W32KAPI NTSTATUS WINAPI NtDCompositionGetTargetStatistics( ULONG_PTR frame_id, const struct tagCOMPOSITION_TARGET_ID *target, struct tagCOMPOSITION_TARGET_STATS *stats );
W32KAPI NTSTATUS WINAPI NtDCompositionNotifySuperWetInkWork( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDCompositionRegisterThumbnailVisual( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7, ULONG_PTR arg8, ULONG_PTR arg9 );
W32KAPI NTSTATUS WINAPI NtDCompositionRegisterVirtualDesktopVisual( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionReleaseAllResources( UINT channel, ULONG_PTR arg );
W32KAPI NTSTATUS WINAPI NtDCompositionRemoveCrossDeviceVisualChild( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtDCompositionSendDwmLpcMessage( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionSetBlurredWallpaperSurface( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionSetChannelCommitCompletionEvent( UINT channel, HANDLE event, ULONG_PTR arg );
W32KAPI NTSTATUS WINAPI NtDCompositionSetChannelConnectionId( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtDCompositionSetChildRootVisual( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionSetDebugCounter( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionSuspendAnimations( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionSyncWait( void *reserved );
W32KAPI NTSTATUS WINAPI NtDCompositionSynchronize( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionTelemetrySetApplicationId( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtDCompositionUpdatePointerCapture( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtDCompositionWaitForChannel( UINT channel, UINT commit_id );
W32KAPI NTSTATUS WINAPI NtDCompositionWaitForCompositorClock( UINT count, const HANDLE *handles, DWORD timeout );
W32KAPI NTSTATUS WINAPI NtDesktopCaptureBits( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7, ULONG_PTR arg8 );
W32KAPI NTSTATUS WINAPI NtDuplicateCompositionInputSink( HANDLE sink, HANDLE *duplicate );
W32KAPI NTSTATUS WINAPI NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkCreateTrackedWorkload( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkDestroyTrackedWorkload( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkDispMgrOperation( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkDisplayMuxSwitchExecute( void *reserved );
W32KAPI NTSTATUS WINAPI NtDxgkDisplayMuxSwitchFinish( void *reserved );
W32KAPI NTSTATUS WINAPI NtDxgkDisplayMuxSwitchPrepare( void *reserved );
W32KAPI NTSTATUS WINAPI NtDxgkDisplayPortOperation( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkDuplicateHandle( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkEnumProcesses( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkGetAvailableTrackedWorkloadIndex( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkGetProcessList( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkGetProperties( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkGetTrackedWorkloadStatistics( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkPinResources( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkResetTrackedWorkloadStatistics( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkSetProperties( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkUnpinResources( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkUpdateTrackedWorkload( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtDxgkVailConnect( void );
W32KAPI NTSTATUS WINAPI NtDxgkVailDisconnect( void );
W32KAPI NTSTATUS WINAPI NtDxgkVailPromoteCompositionSurface( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtEnableOneCoreTransformMode( void );
W32KAPI NTSTATUS WINAPI NtFlipObjectAddContent( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtFlipObjectAddPoolBuffer( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI NTSTATUS WINAPI NtFlipObjectConsumerAcquirePresent( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtFlipObjectConsumerAdjustUsageReference( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectConsumerBeginProcessPresent( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectConsumerEndProcessPresent( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtFlipObjectConsumerPostMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectConsumerQueryBufferInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtFlipObjectCreate( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectDisconnectEndpoint( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectEnablePresentStatisticsType( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectOpen( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtFlipObjectPresentCancel( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectQueryBufferAvailableEvent( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectQueryEndpointConnected( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectQueryLostEvent( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectQueryNextMessageToProducer( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectReadNextMessageToProducer( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtFlipObjectRemoveContent( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectRemovePoolBuffer( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtFlipObjectSetContent( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtHWCursorUpdatePointer( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtInputSpaceRegionFromPoint( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtIsOneCoreTransformMode( void );
W32KAPI NTSTATUS WINAPI NtKSTInitialize( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtKSTWait( void );
W32KAPI NTSTATUS WINAPI NtMITAccessibilityTimerNotification( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITActivateInputProcessing( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtMITConfigureVirtualTouchpad( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtMITCoreMsgKOpenConnectionTo( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtMITDeactivateInputProcessing( void );
W32KAPI NTSTATUS WINAPI NtMITDisableMouseIntercept( void );
W32KAPI NTSTATUS WINAPI NtMITDispatchCompletion( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtMITEnableMouseIntercept( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITGetCursorUpdateHandle( void );
W32KAPI NTSTATUS WINAPI NtMITInitMinuserThread( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITMinuserSetInputTransformOffset( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtMITMinuserWindowDestroyed( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITPostMouseInputMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtMITPostThreadEventMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtMITPostWindowEventMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtMITPrepareReceiveInputMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI NTSTATUS WINAPI NtMITPrepareSendInputMessage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtMITProcessDelegateCapturedPointers( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITSetInputCallbacks( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITSetInputDelegationMode( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtMITSetInputObservationState( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtMITSetKeyboardInputRoutingPolicy( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITSetKeyboardOverriderState( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITSetLastInputRecipient( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITSynthesizeKeyboardInput( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtMITSynthesizeMouseInput( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtMITSynthesizeTouchInput( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMITUninitMinuserThread( void );
W32KAPI NTSTATUS WINAPI NtMITUpdateInputGlobals( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtMapVisualRelativePoints( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7 );
W32KAPI NTSTATUS WINAPI NtMinGetInputTransform( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtMinInteropCoreMessagingWithInput( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMinQPeekForInput( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7, ULONG_PTR arg8, ULONG_PTR arg9 );
W32KAPI NTSTATUS WINAPI NtMinQSuspendInputProcessing( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtMinQUpdateWakeMask( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtModerncoreBeginLayoutUpdate( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtModerncoreCreateDCompositionHwndTarget( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtModerncoreCreateGDIHwndTarget( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtModerncoreDestroyDCompositionHwndTarget( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtModerncoreDestroyGDIHwndTarget( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtModerncoreEnableResizeLayoutSynchronization( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtModerncoreGetNavigationWindowVisual( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtModerncoreGetResizeDCompositionSynchronizationObject( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtModerncoreGetWindowContentVisual( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtModerncoreIdleTimerThread( void );
W32KAPI NTSTATUS WINAPI NtModerncoreIsResizeLayoutSynchronizationEnabled( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtModerncoreProcessConnect( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtModerncoreRegisterEnhancedNavigationWindowHandle( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtModerncoreRegisterNavigationWindowHandle( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtModerncoreSetNavigationServiceSid( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtModerncoreUnregisterNavigationWindowHandle( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtNotifyPresentToCompositionSurface( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtOpenCompositionSurfaceDirtyRegion( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtOpenCompositionSurfaceRealizationInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtOpenCompositionSurfaceSectionInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtQueryCompositionInputIsImplicit( HANDLE sink, BOOL *implicit );
W32KAPI NTSTATUS WINAPI NtQueryCompositionInputQueueAndTransform( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtQueryCompositionInputSink( HANDLE sink, void *desc );
W32KAPI NTSTATUS WINAPI NtQueryCompositionInputSinkLuid( HANDLE sink, LUID *luid );
W32KAPI NTSTATUS WINAPI NtQueryCompositionInputSinkViewId( HANDLE sink, ULONGLONG *view_id );
W32KAPI NTSTATUS WINAPI NtQueryCompositionSurfaceBinding( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtQueryCompositionSurfaceFrameRate( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtQueryCompositionSurfaceHDRMetaData( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtQueryCompositionSurfaceRenderingRealization( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtQueryCompositionSurfaceStatistics( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtRIMAddInputObserver( void *buffer, DWORD size, HANDLE event, DWORD input_type, DWORD usage_page, DWORD usage, DWORD flags, HANDLE *observer );
W32KAPI NTSTATUS WINAPI NtRIMAreSiblingDevices( HANDLE first, HANDLE second, BOOL *siblings );
W32KAPI NTSTATUS WINAPI NtRIMDeviceIoControl( HANDLE rim, HANDLE device, DWORD code, void *in, DWORD in_size, void *out, DWORD out_size, DWORD *returned, BOOL internal );
W32KAPI NTSTATUS WINAPI NtRIMEnableMonitorMappingForDevice( HANDLE rim, HANDLE device, HMONITOR *monitor );
W32KAPI NTSTATUS WINAPI NtRIMFreeInputBuffer( HANDLE rim, void *buffer );
W32KAPI NTSTATUS WINAPI NtRIMGetDevicePreparsedData( HANDLE rim, HANDLE device, void *buffer, DWORD *size );
W32KAPI NTSTATUS WINAPI NtRIMGetDevicePreparsedDataLockfree( HANDLE device, void *buffer, DWORD *size );
W32KAPI NTSTATUS WINAPI NtRIMGetDeviceProperties( HANDLE rim, HANDLE device, struct RIM_DEVICE_PROPERTIES *properties );
W32KAPI NTSTATUS WINAPI NtRIMGetDevicePropertiesLockfree( HANDLE device, struct RIM_DEVICE_PROPERTIES *properties );
W32KAPI NTSTATUS WINAPI NtRIMGetPhysicalDeviceRect( HANDLE rim, HANDLE device, RECT *rect );
W32KAPI NTSTATUS WINAPI NtRIMGetSourceProcessId( HANDLE rim, HANDLE device, DWORD *pid );
W32KAPI NTSTATUS WINAPI NtRIMObserveNextInput( HANDLE observer );
W32KAPI NTSTATUS WINAPI NtRIMOnAsyncPnpWorkNotification( HANDLE rim );
W32KAPI NTSTATUS WINAPI NtRIMOnPnpNotification( HANDLE rim );
W32KAPI NTSTATUS WINAPI NtRIMOnTimerNotification( HANDLE rim );
W32KAPI NTSTATUS WINAPI NtRIMQueryDevicePath( UNICODE_STRING *path, HANDLE *device );
W32KAPI NTSTATUS WINAPI NtRIMReadInput( HANDLE rim, void **buffer, ULONG length, HANDLE event, HANDLE *device, DWORD *input_type, IO_STATUS_BLOCK *iosb );
W32KAPI NTSTATUS WINAPI NtRIMRegisterForInputEx( DWORD input_types, UNICODE_STRING *name, DWORD count, struct _RIM_USAGE_ANDPAGE *usages, HANDLE pnp_event, HANDLE timer, HANDLE async_work, void *context, BOOL (CALLBACK *callback)(HANDLE, HANDLE, DWORD, DWORD, DWORD, DWORD, USHORT, USHORT, void *), HANDLE *rim );
W32KAPI NTSTATUS WINAPI NtRIMRemoveInputObserver( HANDLE observer );
W32KAPI NTSTATUS WINAPI NtRIMSetDeadzoneRotation( ULONG rotation );
W32KAPI NTSTATUS WINAPI NtRIMSetExtendedDeviceProperty( HANDLE device, void *property, DWORD size );
W32KAPI NTSTATUS WINAPI NtRIMSetTestModeStatus( BOOL test_mode );
W32KAPI NTSTATUS WINAPI NtRIMUnregisterForInput( HANDLE rim );
W32KAPI NTSTATUS WINAPI NtRIMUpdateInputObserverRegistration( HANDLE observer, DWORD flags, void *buffer, DWORD size );
W32KAPI NTSTATUS WINAPI NtSetCompositionSurfaceAnalogExclusive( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtSetCompositionSurfaceBufferUsage( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtSetCompositionSurfaceDirectFlipState( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtSetCompositionSurfaceIndependentFlipInfo( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7, ULONG_PTR arg8 );
W32KAPI NTSTATUS WINAPI NtSetCompositionSurfaceStatistics( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtSetCursorInputSpace( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtSetPointerDeviceInputSpace( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtSetShellCursorState( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtTokenManagerConfirmOutstandingAnalogToken( void );
W32KAPI NTSTATUS WINAPI NtTokenManagerCreateCompositionTokenHandle( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6 );
W32KAPI NTSTATUS WINAPI NtTokenManagerCreateFlipObjectReturnTokenHandle( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3 );
W32KAPI NTSTATUS WINAPI NtTokenManagerCreateFlipObjectTokenHandle( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7, ULONG_PTR arg8, ULONG_PTR arg9 );
W32KAPI NTSTATUS WINAPI NtTokenManagerGetAnalogExclusiveSurfaceUpdates( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5 );
W32KAPI NTSTATUS WINAPI NtTokenManagerGetAnalogExclusiveTokenEvent( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtTokenManagerOpenSectionAndEvents( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4 );
W32KAPI NTSTATUS WINAPI NtTokenManagerThread( ULONG_PTR arg1 );
W32KAPI NTSTATUS WINAPI NtUnBindCompositionSurface( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtUpdateInputSinkTransforms( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtValidateCompositionSurfaceHandle( ULONG_PTR arg1, ULONG_PTR arg2 );
W32KAPI NTSTATUS WINAPI NtVisualCaptureBits( ULONG_PTR arg1, ULONG_PTR arg2, ULONG_PTR arg3, ULONG_PTR arg4, ULONG_PTR arg5, ULONG_PTR arg6, ULONG_PTR arg7, ULONG_PTR arg8, ULONG_PTR arg9 );
W32KAPI BOOL     WINAPI NtUserPlayEventSound( ULONG_PTR arg1 );
W32KAPI BOOL     WINAPI NtUserDoSoundConnect( void );
W32KAPI BOOL     WINAPI NtUserDoSoundDisconnect( void );
W32KAPI BOOL     WINAPI NtUserTraceLoggingSendMixedModeTelemetry( void );

/* NtUserCallNoParam codes, not compatible with Windows */
enum
{
    NtUserCallNoParam_GetDesktopWindow,
    NtUserCallNoParam_GetDialogBaseUnits,
    NtUserCallNoParam_GetLastInputTime,
    NtUserCallNoParam_GetProgmanWindow,
    NtUserCallNoParam_GetShellChangeNotifyWindow,
    NtUserCallNoParam_GetShellWindow,
    NtUserCallNoParam_GetTaskmanWindow,
    NtUserCallNoParam_DisplayModeChanged,
    /* temporary exports */
    NtUserExitingThread,
    NtUserThreadDetach,
};

static inline HWND NtUserGetDesktopWindow(void)
{
    return UlongToHandle( NtUserCallNoParam( NtUserCallNoParam_GetDesktopWindow ));
}

static inline DWORD NtUserGetDialogBaseUnits(void)
{
    return NtUserCallNoParam( NtUserCallNoParam_GetDialogBaseUnits );
};

static inline DWORD NtUserGetLastInputTime(void)
{
    return NtUserCallNoParam( NtUserCallNoParam_GetLastInputTime );
}

static inline HWND NtUserGetProgmanWindow(void)
{
    return UlongToHandle( NtUserCallNoParam( NtUserCallNoParam_GetProgmanWindow ));
}

static inline HWND NtUserGetShellChangeNotifyWindow(void)
{
    return UlongToHandle( NtUserCallNoParam( NtUserCallNoParam_GetShellChangeNotifyWindow ));
}

static inline HWND NtUserGetShellWindow(void)
{
    return UlongToHandle( NtUserCallNoParam( NtUserCallNoParam_GetShellWindow ));
}

static inline HWND NtUserGetTaskmanWindow(void)
{
    return UlongToHandle( NtUserCallNoParam( NtUserCallNoParam_GetTaskmanWindow ));
}

/* NtUserCallOneParam codes, not compatible with Windows */
enum
{
    NtUserCallOneParam_CreateCursorIcon,
    NtUserCallOneParam_EnableDC,
    NtUserCallOneParam_EnableThunkLock,
    NtUserCallOneParam_GetIconParam,
    NtUserCallOneParam_GetMenuItemCount,
    NtUserCallOneParam_GetPrimaryMonitorRect,
    NtUserCallOneParam_GetSysColor,
    NtUserCallOneParam_GetSysColorBrush,
    NtUserCallOneParam_GetSysColorPen,
    NtUserCallOneParam_GetSystemMetrics,
    NtUserCallOneParam_GetVirtualScreenRect,
    NtUserCallOneParam_SetKeyboardAutoRepeat,
    NtUserCallOneParam_SetThreadDpiAwarenessContext,
    NtUserCallOneParam_D3DKMTOpenAdapterFromGdiDisplayName,
    NtUserCallOneParam_GetAsyncKeyboardState,
    /* temporary exports */
    NtUserGetDeskPattern,
};

static inline HICON NtUserCreateCursorIcon( BOOL is_icon )
{
    return UlongToHandle( NtUserCallOneParam( is_icon, NtUserCallOneParam_CreateCursorIcon ));
}

static inline WORD NtUserEnableDC( HDC hdc )
{
    return NtUserCallOneParam( HandleToUlong(hdc), NtUserCallOneParam_EnableDC );
}

struct thunk_lock_params
{
    struct dispatch_callback_params dispatch;
    BOOL restore;
    DWORD locks;
};

static inline void NtUserEnableThunkLock( ntuser_callback thunk_lock_callback )
{
    NtUserCallOneParam( (UINT_PTR)thunk_lock_callback, NtUserCallOneParam_EnableThunkLock );
}

static inline UINT_PTR NtUserGetIconParam( HICON icon )
{
    return NtUserCallOneParam( HandleToUlong(icon), NtUserCallOneParam_GetIconParam );
}

static inline UINT_PTR NtUserGetMenuItemCount( HMENU menu )
{
    return NtUserCallOneParam( HandleToUlong(menu), NtUserCallOneParam_GetMenuItemCount );
}

static inline RECT NtUserGetPrimaryMonitorRect(void)
{
    RECT primary;
    NtUserCallOneParam( (UINT_PTR)&primary, NtUserCallOneParam_GetPrimaryMonitorRect );
    return primary;
}

static inline COLORREF NtUserGetSysColor( INT index )
{
    return NtUserCallOneParam( index, NtUserCallOneParam_GetSysColor );
}

static inline HBRUSH NtUserGetSysColorBrush( INT index )
{
    return UlongToHandle( NtUserCallOneParam( index, NtUserCallOneParam_GetSysColorBrush ));
}

static inline HPEN NtUserGetSysColorPen( INT index )
{
    return UlongToHandle( NtUserCallOneParam( index, NtUserCallOneParam_GetSysColorPen ));
}

static inline INT NtUserGetSystemMetrics( INT index )
{
    return NtUserCallOneParam( index, NtUserCallOneParam_GetSystemMetrics );
}

static inline UINT NtUserSetThreadDpiAwarenessContext( UINT context )
{
    return NtUserCallOneParam( context, NtUserCallOneParam_SetThreadDpiAwarenessContext );
}

typedef struct _D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME;

static inline NTSTATUS NtUserD3DKMTOpenAdapterFromGdiDisplayName( D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *desc )
{
    return NtUserCallOneParam( (UINT_PTR)desc, NtUserCallOneParam_D3DKMTOpenAdapterFromGdiDisplayName );
}

static inline BOOL NtUserGetAsyncKeyboardState( BYTE state[256] )
{
    return NtUserCallOneParam( (UINT_PTR)state, NtUserCallOneParam_GetAsyncKeyboardState );
}

/* NtUserCallTwoParam codes, not compatible with Windows */
enum
{
    NtUserCallTwoParam_GetDialogProc,
    NtUserCallTwoParam_GetMenuInfo,
    NtUserCallTwoParam_GetMonitorInfo,
    NtUserCallTwoParam_GetSystemMetricsForDpi,
    NtUserCallTwoParam_MonitorFromRect,
    NtUserCallTwoParam_SetIconParam,
    NtUserCallTwoParam_SetIMECompositionRect,
    NtUserCallTwoParam_AdjustWindowRect,
    NtUserCallTwoParam_GetVirtualScreenRect,
    /* temporary exports */
    NtUserAllocWinProc,
};

static inline DLGPROC NtUserGetDialogProc( DLGPROC proc, BOOL ansi )
{
    return (DLGPROC)NtUserCallTwoParam( (UINT_PTR)proc, ansi, NtUserCallTwoParam_GetDialogProc );
}

static inline BOOL NtUserGetMenuInfo( HMENU menu, MENUINFO *info )
{
    return NtUserCallTwoParam( HandleToUlong(menu), (ULONG_PTR)info,
                               NtUserCallTwoParam_GetMenuInfo );
}

static inline BOOL NtUserGetMonitorInfo( HMONITOR monitor, MONITORINFO *info )
{
    return NtUserCallTwoParam( HandleToUlong(monitor), (ULONG_PTR)info,
                               NtUserCallTwoParam_GetMonitorInfo );
}

static inline INT NtUserGetSystemMetricsForDpi( INT index, UINT dpi )
{
    return NtUserCallTwoParam( index, dpi, NtUserCallTwoParam_GetSystemMetricsForDpi );
}

static inline HMONITOR NtUserMonitorFromRect( const RECT *rect, DWORD flags )
{
    ULONG ret = NtUserCallTwoParam( (LONG_PTR)rect, flags, NtUserCallTwoParam_MonitorFromRect );
    return UlongToHandle( ret );
}

struct free_icon_params
{
    struct dispatch_callback_params dispatch;
    UINT64 param;
};

static inline UINT_PTR NtUserSetIconParam( HICON icon, ULONG_PTR param, ntuser_callback callback )
{
    struct free_icon_params params = {.dispatch = {.callback = (UINT_PTR)callback}, .param = param};
    return NtUserCallTwoParam( HandleToUlong(icon), (UINT_PTR)&params, NtUserCallTwoParam_SetIconParam );
}

struct adjust_window_rect_params
{
    DWORD style;
    DWORD ex_style;
    BOOL menu;
    UINT dpi;
};

static inline BOOL NtUserAdjustWindowRect( RECT *rect, DWORD style, BOOL menu, DWORD ex_style, UINT dpi )
{
    struct adjust_window_rect_params params =
    {
        .style = style,
        .ex_style = ex_style,
        .menu = menu,
        .dpi = dpi,
    };
    return NtUserCallTwoParam( (ULONG_PTR)rect, (ULONG_PTR)&params, NtUserCallTwoParam_AdjustWindowRect );
}

static inline RECT NtUserGetVirtualScreenRect( MONITOR_DPI_TYPE type )
{
    RECT virtual;
    NtUserCallTwoParam( (UINT_PTR)&virtual, type, NtUserCallTwoParam_GetVirtualScreenRect );
    return virtual;
}

/* NtUserCallHwnd codes, not compatible with Windows */
enum
{
    NtUserCallHwnd_ActivateOtherWindow,
    NtUserCallHwnd_GetDialogInfo,
    NtUserCallHwnd_GetDpiForWindow,
    NtUserCallHwnd_GetLastActivePopup,
    NtUserCallHwnd_GetMDIClientInfo,
    NtUserCallHwnd_GetParent,
    NtUserCallHwnd_GetWindowDpiAwarenessContext,
    NtUserCallHwnd_GetWindowInputContext,
    NtUserCallHwnd_GetWindowSysSubMenu,
    NtUserCallHwnd_GetWindowTextLength,
    NtUserCallHwnd_IsWindow,
    NtUserCallHwnd_IsWindowEnabled,
    NtUserCallHwnd_IsWindowUnicode,
    NtUserCallHwnd_IsWindowVisible,
    NtUserCallHwnd_SetForegroundWindowInternal,
    /* temporary exports */
    NtUserGetFullWindowHandle,
    NtUserIsCurrentProcessWindow,
    NtUserIsCurrentThreadWindow,
#ifdef __LIBERNT__
    NtUserCallHwnd_IsWindowArranged,
#endif
};

static inline void NtUserActivateOtherWindow( HWND hwnd )
{
    NtUserCallHwnd( hwnd, NtUserCallHwnd_ActivateOtherWindow );
}

static inline BOOL NtUserSetForegroundWindowInternal( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_SetForegroundWindowInternal );
}

static inline void *NtUserGetDialogInfo( HWND hwnd )
{
    return (void *)NtUserCallHwnd( hwnd, NtUserCallHwnd_GetDialogInfo );
}

static inline UINT NtUserGetDpiForWindow( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_GetDpiForWindow );
}

static inline HWND NtUserGetLastActivePopup( HWND hwnd )
{
    return UlongToHandle( NtUserCallHwnd( hwnd, NtUserCallHwnd_GetLastActivePopup ));
}

static inline void *NtUserGetMDIClientInfo( HWND hwnd )
{
    return (void *)NtUserCallHwnd( hwnd, NtUserCallHwnd_GetMDIClientInfo );
}

static inline HWND NtUserGetParent( HWND hwnd )
{
    return UlongToHandle( NtUserCallHwnd( hwnd, NtUserCallHwnd_GetParent ));
}

static inline UINT NtUserGetWindowDpiAwarenessContext( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_GetWindowDpiAwarenessContext );
}

static inline HIMC NtUserGetWindowInputContext( HWND hwnd )
{
    return UlongToHandle( NtUserCallHwnd( hwnd, NtUserCallHwnd_GetWindowInputContext ));
}

static inline HMENU NtUserGetWindowSysSubMenu( HWND hwnd )
{
    return UlongToHandle( NtUserCallHwnd( hwnd, NtUserCallHwnd_GetWindowSysSubMenu ));
}

static inline INT NtUserGetWindowTextLength( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_GetWindowTextLength );
}

static inline BOOL NtUserIsWindow( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_IsWindow );
}

static inline BOOL NtUserIsWindowEnabled( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_IsWindowEnabled );
}

static inline BOOL NtUserIsWindowUnicode( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_IsWindowUnicode );
}

static inline BOOL NtUserIsWindowVisible( HWND hwnd )
{
    return NtUserCallHwnd( hwnd, NtUserCallHwnd_IsWindowVisible );
}

/* NtUserCallHwndParam codes, not compatible with Windows */
enum
{
    NtUserCallHwndParam_ClientToScreen,
    NtUserCallHwndParam_GetChildRect,
    NtUserCallHwndParam_GetClassLongA,
    NtUserCallHwndParam_GetClassLongW,
    NtUserCallHwndParam_GetClassLongPtrA,
    NtUserCallHwndParam_GetClassLongPtrW,
    NtUserCallHwndParam_GetClassWord,
    NtUserCallHwndParam_GetScrollInfo,
    NtUserCallHwndParam_GetWindowInfo,
    NtUserCallHwndParam_GetWindowLongA,
    NtUserCallHwndParam_GetWindowLongW,
    NtUserCallHwndParam_GetWindowLongPtrA,
    NtUserCallHwndParam_GetWindowLongPtrW,
    NtUserCallHwndParam_GetWindowRect,
    NtUserCallHwndParam_GetClientRect,
    NtUserCallHwndParam_GetPresentRect,
    NtUserCallHwndParam_GetWindowRelative,
    NtUserCallHwndParam_GetWindowThread,
    NtUserCallHwndParam_GetWindowWord,
    NtUserCallHwndParam_IsChild,
    NtUserCallHwndParam_MapWindowPoints,
    NtUserCallHwndParam_MirrorRgn,
    NtUserCallHwndParam_MonitorFromWindow,
    NtUserCallHwndParam_ScreenToClient,
    NtUserCallHwndParam_SetDialogInfo,
    NtUserCallHwndParam_SetMDIClientInfo,
    NtUserCallHwndParam_SendHardwareInput,
    NtUserCallHwndParam_ExposeWindowSurface,
    NtUserCallHwndParam_GetWinMonitorDpi,
    NtUserCallHwndParam_SetRawWindowPos,
};

struct get_window_rects_params
{
    RECT *rect;
    UINT dpi;
};

static inline BOOL NtUserClientToScreen( HWND hwnd, POINT *pt )
{
    return NtUserCallHwndParam( hwnd, (UINT_PTR)pt, NtUserCallHwndParam_ClientToScreen );
}

static inline BOOL NtUserGetChildRect( HWND hwnd, RECT *rect )
{
    return NtUserCallHwndParam( hwnd, (UINT_PTR)rect, NtUserCallHwndParam_GetChildRect );
}

static inline DWORD NtUserGetClassLongA( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetClassLongA );
}

static inline ULONG_PTR NtUserGetClassLongPtrA( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetClassLongPtrA );
}

static inline ULONG_PTR NtUserGetClassLongPtrW( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetClassLongPtrW );
}

static inline DWORD NtUserGetClassLongW( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetClassLongW );
}

static inline WORD NtUserGetClassWord( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetClassWord );
}

static inline BOOL NtUserGetClientRect( HWND hwnd, RECT *rect, UINT dpi )
{
    struct get_window_rects_params params = {.rect = rect, .dpi = dpi};
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_GetClientRect );
}

static inline BOOL NtUserGetPresentRect( HWND hwnd, RECT *rect, UINT dpi )
{
    struct get_window_rects_params params = {.rect = rect, .dpi = dpi};
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_GetPresentRect );
}

struct get_scroll_info_params
{
    int bar;
    SCROLLINFO *info;
};

static inline BOOL NtUserGetScrollInfo( HWND hwnd, INT bar, SCROLLINFO *info )
{
    struct get_scroll_info_params params = { .bar = bar, .info = info };
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_GetScrollInfo );
}

static inline BOOL NtUserGetWindowInfo( HWND hwnd, WINDOWINFO *info )
{
    return NtUserCallHwndParam( hwnd, (UINT_PTR)info, NtUserCallHwndParam_GetWindowInfo );
}

static inline LONG NtUserGetWindowLongA( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetWindowLongA );
}

static inline LONG_PTR NtUserGetWindowLongPtrA( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetWindowLongPtrA );
}

static inline LONG_PTR NtUserGetWindowLongPtrW( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetWindowLongPtrW );
}

static inline LONG NtUserGetWindowLongW( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetWindowLongW );
}

static inline BOOL NtUserGetWindowRect( HWND hwnd, RECT *rect, UINT dpi )
{
    struct get_window_rects_params params = {.rect = rect, .dpi = dpi};
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_GetWindowRect );
}

static inline HWND NtUserGetWindowRelative( HWND hwnd, UINT rel )
{
    return UlongToHandle( NtUserCallHwndParam( hwnd, rel,
                                               NtUserCallHwndParam_GetWindowRelative ));
}

static inline DWORD NtUserGetWindowThread( HWND hwnd, DWORD *process )
{
    return NtUserCallHwndParam( hwnd, (UINT_PTR)process, NtUserCallHwndParam_GetWindowThread );
}

static inline WORD NtUserGetWindowWord( HWND hwnd, INT offset )
{
    return NtUserCallHwndParam( hwnd, offset, NtUserCallHwndParam_GetWindowWord );
}

static inline BOOL NtUserIsChild( HWND parent, HWND child )
{
    return NtUserCallHwndParam( parent, HandleToUlong(child), NtUserCallHwndParam_IsChild );
}

struct map_window_points_params
{
    HWND hwnd_to;
    POINT *points;
    UINT count;
    UINT dpi;
};

static inline int NtUserMapWindowPoints( HWND hwnd_from, HWND hwnd_to, POINT *points, UINT count, UINT dpi )
{
    struct map_window_points_params params;
    params.hwnd_to = hwnd_to;
    params.points = points;
    params.count = count;
    params.dpi = dpi;
    return NtUserCallHwndParam( hwnd_from, (UINT_PTR)&params,
                                NtUserCallHwndParam_MapWindowPoints );
}

static inline BOOL NtUserMirrorRgn( HWND hwnd, HRGN hrgn )
{
    return NtUserCallHwndParam( hwnd, HandleToUlong(hrgn), NtUserCallHwndParam_MirrorRgn );
}

static inline HMONITOR NtUserMonitorFromWindow( HWND hwnd, DWORD flags )
{
    ULONG ret = NtUserCallHwndParam(  hwnd, flags, NtUserCallHwndParam_MonitorFromWindow );
    return UlongToHandle( ret );
}

static inline BOOL NtUserScreenToClient( HWND hwnd, POINT *pt )
{
    return NtUserCallHwndParam( hwnd, (UINT_PTR)pt, NtUserCallHwndParam_ScreenToClient );
}

static inline void NtUserSetDialogInfo( HWND hwnd, void *info )
{
    NtUserCallHwndParam( hwnd, (UINT_PTR)info, NtUserCallHwndParam_SetDialogInfo );
}

static inline void NtUserSetMDIClientInfo( HWND hwnd, void *info )
{
    NtUserCallHwndParam( hwnd, (UINT_PTR)info, NtUserCallHwndParam_SetMDIClientInfo );
}

struct hid_input
{
    UINT device;
    UINT usage;
    UINT count;
    UINT length;
};

struct hid_packet
{
    struct hid_input head;
    BYTE data[];
};

C_ASSERT(sizeof(struct hid_packet) == offsetof(struct hid_packet, data));

struct send_hardware_input_params
{
    UINT flags;
    const INPUT *input;
    LPARAM lparam;  /* struct hid_packet pointer for WM_INPUT* messages */
};

static inline BOOL NtUserSendHardwareInput( HWND hwnd, UINT flags, const INPUT *input, LPARAM lparam )
{
    struct send_hardware_input_params params = {.flags = flags, .input = input, .lparam = lparam};
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_SendHardwareInput );
}

struct expose_window_surface_params
{
    UINT flags;
    BOOL whole;
    RECT rect;
    UINT dpi;
};

static inline BOOL NtUserExposeWindowSurface( HWND hwnd, UINT flags, const RECT *rect, UINT dpi )
{
    struct expose_window_surface_params params = {.flags = flags, .whole = !rect, .dpi = dpi};
    if (rect) params.rect = *rect;
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_ExposeWindowSurface );
}

static inline UINT NtUserGetWinMonitorDpi( HWND hwnd, MONITOR_DPI_TYPE type )
{
    return NtUserCallHwndParam( hwnd, type, NtUserCallHwndParam_GetWinMonitorDpi );
}

struct set_raw_window_pos_params
{
    RECT rect;
    UINT flags;
    BOOL internal;
};

static inline BOOL NtUserSetRawWindowPos( HWND hwnd, RECT rect, UINT flags, BOOL internal )
{
    struct set_raw_window_pos_params params = {.rect = rect, .flags = flags, .internal = internal};
    return NtUserCallHwndParam( hwnd, (UINT_PTR)&params, NtUserCallHwndParam_SetRawWindowPos );
}

/* The Wine sources call these services with the argument lists Wine gives them */
/* FIXME: the arguments passed as 0 are not measured */
#define NtUserChangeDisplaySettings( devname, devmode, hwnd, flags, lparam ) \
    NtUserChangeDisplaySettings( devname, devmode, flags, lparam )
#define NtUserCreateWindowStation( attr, mask, arg3, arg4, arg5, arg6, arg7 ) \
    NtUserCreateWindowStation( attr, mask, arg3, arg4, arg5, arg6, arg7, 0 )
#define NtUserDrawIconEx( hdc, x0, y0, icon, width, height, istep, hbr, flags ) \
    NtUserDrawIconEx( hdc, x0, y0, icon, width, height, istep, hbr, flags, 0, 0 )
#define NtUserGetCursorPos( pt ) NtUserGetCursorPos( pt, 0 )
#define NtUserLoadKeyboardLayoutEx( file, offset, tables, unload, klid, layout, flags ) \
    NtUserLoadKeyboardLayoutEx( file, offset, 0, tables, unload, klid, layout, flags )
#define NtUserMapVirtualKeyEx( code, type, layout ) NtUserMapVirtualKeyEx( code, type, layout, 0 )
#define NtUserNotifyIMEStatus( hwnd, status ) NtUserNotifyIMEStatus( hwnd, status, 0 )
#define NtUserPeekMessage( msg, hwnd, first, last, flags ) NtUserPeekMessage( msg, hwnd, first, last, flags, 0 )
#define NtUserRegisterSystemThread( flags, reserved ) NtUserRegisterSystemThread( flags )
#define NtUserReleaseDC( hwnd, hdc ) NtUserReleaseDC( hdc )
#define NtUserSetMenu( hwnd, menu ) NtUserSetMenu( hwnd, menu, 0 )
#define NtUserVkKeyScanEx( chr, layout ) NtUserVkKeyScanEx( chr, layout, 0 )

#endif /* _NTUSER_ */
