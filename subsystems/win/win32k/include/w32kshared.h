/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the kernel side and the user-mode side of the graphical subsystem share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/*
 * Nothing here is a Windows ABI: applications reach none of it. Both sides are
 * built from this header, and W32K_CONTRACT_VERSION changes whenever any of it
 * does, so a mismatched pair refuses to connect instead of misreading.
 */
#define W32K_CONTRACT_VERSION 0x00010003UL

#define W32K_FIRST_SERVICE 0x1000

/* The slots of PEB.KernelCallbackTable, in the order of Wine's ALL_USER32_CALLBACKS */
typedef enum _W32K_CALLBACK
{
    W32kCallbackDispatchCallback,
    W32kCallbackEnumDisplayMonitor,
    W32kCallbackSendAsyncCallback,
    W32kCallbackWinEventHook,
    W32kCallbackWinProc,
    W32kCallbackWindowsHook,
    W32kCallbackCopyImage,
    W32kCallbackDrawNonClientButton,
    W32kCallbackDrawScrollBar,
    W32kCallbackDrawText,
    W32kCallbackFreeCachedClipboardData,
    W32kCallbackImmProcessKey,
    W32kCallbackImmTranslateMessage,
    W32kCallbackInitBuiltinClasses,
    W32kCallbackLoadDriver,
    W32kCallbackLoadImage,
    W32kCallbackLoadSysMenu,
    W32kCallbackPostDDEMessage,
    W32kCallbackRenderSynthesizedFormat,
    W32kCallbackUnpackDDEMessage,
    W32kCallbackDragDropEnter,
    W32kCallbackDragDropLeave,
    W32kCallbackDragDropDrag,
    W32kCallbackDragDropDrop,
    W32kCallbackDragDropPost,
    W32kCallbackLoadWallpaper,
    W32kCallbackLoadCursorFile,
    W32kCallbackLoadApiHookModule,
    W32kCallbackRimDeviceChange,
    W32kCallbackDelegateProc,
    W32kCallbackLanguageCodePage,
    W32kCallbackClientThreadSetup,
    W32kCallbackCount
} W32K_CALLBACK;

/* The client procedure arrays of NtUserInitializeClientPfnArrays: Wine's enum ntuser_client_procs */
typedef enum _W32K_CLIENT_PROC
{
    W32kProcScrollBar,
    W32kProcMessage,
    W32kProcMenu,
    W32kProcDesktop,
    W32kProcDefWindow,
    W32kProcIconTitle,
    W32kProcUnknown,
    W32kProcButton,
    W32kProcCombo,
    W32kProcComboLBox,
    W32kProcDialog,
    W32kProcEdit,
    W32kProcListBox,
    W32kProcMDIClient,
    W32kProcStatic,
    W32kProcIme,
    W32kProcGhost,
    W32kProcCount
} W32K_CLIENT_PROC;

/* Windows runs the procedures of these classes in the kernel, always for Unicode, and drops a message without its data */
FORCEINLINE
BOOLEAN
W32kIsKernelWindowProc(
    _In_ LONG ProcIndex)
{
    return ProcIndex == W32kProcMessage || ProcIndex == W32kProcMenu || ProcIndex == W32kProcDesktop ||
           ProcIndex == W32kProcIconTitle;
}

/* The FNID user32 gives a window its builtin control procedure runs for: the procedure index with this bit */
#define W32K_FNID_BUILTIN 0x8000

#define W32K_CLIENT_WORKER_COUNT 11
#define W32K_NO_CLIENT_PROC (-1)

/* A window procedure as a class or window records it: a client address, or a builtin index in a WINPROC handle */
#define W32K_WINPROC_HANDLE 0xFFFFUL
#define W32K_BUILTIN_WINPROC(Index) ((ULONG_PTR)((Index) | (W32K_WINPROC_HANDLE << 16)))

/* NtUserGetCPD kinds: the procedure of a window or class for a caller of a character set, a handle for a procedure, and back */
#define W32K_CPD_ANSI 0x0001
#define W32K_CPD_WINDOW 0x0002
#define W32K_CPD_CLASS 0x0004
#define W32K_CPD_ALLOCATE 0x0008
#define W32K_CPD_RESOLVE 0x0010

/* Opens the system menu of the window at a point */
#define W32K_WM_POPUPSYSTEMMENU 0x0313

/* The highest message number that can be sent */
#define W32K_WM_MAXIMUM 0x0001FFFF

/* NtUserMessageCall types */
#define W32K_MESSAGE_CALL_SCROLL_BAR_PROC 0x029a
#define W32K_MESSAGE_CALL_POPUP_MENU_PROC 0x029c
#define W32K_MESSAGE_CALL_DESKTOP_PROC 0x029d
#define W32K_MESSAGE_CALL_DEF_WINDOW_PROC 0x029e
#define W32K_MESSAGE_CALL_CALL_WINDOW_PROC 0x02ab
#define W32K_MESSAGE_CALL_SEND_MESSAGE 0x02b1
#define W32K_MESSAGE_CALL_SEND_MESSAGE_TIMEOUT 0x02b3
#define W32K_MESSAGE_CALL_SEND_NOTIFY_MESSAGE 0x02b7
#define W32K_MESSAGE_CALL_SEND_MESSAGE_CALLBACK 0x02b8
#define W32K_MESSAGE_CALL_CLIPBOARD_PROC 0x0300
#define W32K_MESSAGE_CALL_GET_DISPATCH_PARAMS 0x3001
#define W32K_MESSAGE_CALL_SPY_GET_MSG_NAME 0x3002
#define W32K_MESSAGE_CALL_SPY_ENTER 0x0303
#define W32K_MESSAGE_CALL_SPY_EXIT 0x0304
#define W32K_MESSAGE_CALL_IME_DRIVER 0x0305
#define W32K_MESSAGE_CALL_SYSTEM_TRAY 0x0306
#define W32K_MESSAGE_CALL_DRAG_DROP 0x0307
#define W32K_MESSAGE_CALL_POST_DDE 0x0308
#define W32K_MESSAGE_CALL_WINTAB_DRIVER 0x0309

/* Wine's enum wm_char_mapping */
#define W32K_WMCHAR_MAP_POSTMESSAGE 0
#define W32K_WMCHAR_MAP_SENDMESSAGE 1
#define W32K_WMCHAR_MAP_SENDMESSAGETIMEOUT 2
#define W32K_WMCHAR_MAP_RECVMESSAGE 3
#define W32K_WMCHAR_MAP_DISPATCHMESSAGE 4
#define W32K_WMCHAR_MAP_CALLWINDOWPROC 5
#define W32K_WMCHAR_MAP_ISDIALOGMESSAGE 6
#define W32K_WMCHAR_MAP_NOMAPPING 7
#define W32K_WMCHAR_MAP_TIMERPROC 8

/* NtUserProcessConnect: what a process gets when it connects */
typedef struct _W32K_CONNECT_INFO
{
    ULONG Version;
    ULONG Flags;
    ULONG SessionId;
    ULONG Reserved;
} W32K_CONNECT_INFO, *PW32K_CONNECT_INFO;

/* TEB.Win32ClientInfo starts with Wine's struct ntuser_thread_info; LiberNT's part follows at this offset */
#define W32K_CLIENT_INFO_OFFSET 0x80

/* The first members of the Windows CLIENTINFO, at the start of TEB.Win32ClientInfo */
typedef struct _W32K_CLIENT_HEADER
{
    ULONG_PTR Flags;
    ULONG_PTR Spins;
    ULONG ExpectedVersion;
    ULONG CompatFlags;
    ULONG CompatFlags2;
    ULONG ThreadFlags;
} W32K_CLIENT_HEADER, *PW32K_CLIENT_HEADER;

#define W32K_CLIENT_HEADER_SIZE 0x20
#define W32K_CLIENT_THREAD_FLAGS_OFFSET64 0x1C

C_ASSERT(sizeof(W32K_CLIENT_HEADER) <= W32K_CLIENT_HEADER_SIZE);
C_ASSERT(sizeof(ULONG_PTR) != 8 || offsetof(W32K_CLIENT_HEADER, ThreadFlags) == W32K_CLIENT_THREAD_FLAGS_OFFSET64);

/* The process is in a job with desktop restrictions: user32 asks the kernel before it reads through a handle */
#define W32K_CLIENT_JOB_RESTRICTED 0x20000000UL

typedef struct _W32K_CLIENT_INFO
{
    ULONG Version;
    ULONG DesktopId;
    ULONGLONG DesktopHeap;
    ULONGLONG DesktopHeapSize;
    ULONGLONG UserHandles;
    ULONG DesktopInfoOffset;
    ULONG Reserved;
} W32K_CLIENT_INFO, *PW32K_CLIENT_INFO;

C_ASSERT(sizeof(W32K_CLIENT_INFO) == 0x28);

/*
 * The key states a thread has read, behind the W32K_CLIENT_INFO. They hold while the KeyStateGeneration of the
 * session does.
 */
#define W32K_KEY_CACHE_OFFSET (W32K_CLIENT_INFO_OFFSET + 0x28)
#define W32K_KEY_CACHE_SIZE 32

#define W32K_KEY_CACHE_STATE 0x01
#define W32K_KEY_CACHE_STATE_DOWN 0x02
#define W32K_KEY_CACHE_STATE_TOGGLED 0x04
#define W32K_KEY_CACHE_ASYNC 0x08
#define W32K_KEY_CACHE_ASYNC_DOWN 0x10

typedef struct _W32K_KEY_CACHE
{
    LONG Generation;
    UCHAR Keys[W32K_KEY_CACHE_SIZE];
    UCHAR States[W32K_KEY_CACHE_SIZE];
} W32K_KEY_CACHE, *PW32K_KEY_CACHE;

/* The last slot of TEB.Win32ClientInfo belongs to the message dispatcher */
C_ASSERT(W32K_KEY_CACHE_OFFSET == W32K_CLIENT_INFO_OFFSET + sizeof(W32K_CLIENT_INFO));
C_ASSERT(W32K_KEY_CACHE_OFFSET + sizeof(W32K_KEY_CACHE) <= 61 * 4);

/* The first block of every desktop heap */
typedef struct _W32K_DESKTOP_INFO
{
    ULONG DesktopWindow;
    ULONG MessageWindow;
    ULONG ShellWindow;
    ULONG ShellListView;
    ULONG ProgmanWindow;
    ULONG TaskmanWindow;
    ULONG ForegroundWindow;
    ULONG ShellChangeNotifyWindow;
} W32K_DESKTOP_INFO, *PW32K_DESKTOP_INFO;
C_ASSERT(W32K_CLIENT_INFO_OFFSET + sizeof(W32K_CLIENT_INFO) <= 62 * 4);

/* Wine's struct win_proc_params: the CallWinProc callback block, and the result of a dispatch query */
typedef struct _W32K_WIN_PROC_PARAMS
{
    ULONG_PTR Func;
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM LParam;
    BOOL Ansi;
    BOOL AnsiDst;
    ULONG Mapping;
    UINT DpiContext;
    ULONG_PTR ProcA;
    ULONG_PTR ProcW;
} W32K_WIN_PROC_PARAMS, *PW32K_WIN_PROC_PARAMS;

/* Wine's struct win_hook_params: the CallWindowsHook callback block, followed by the module path and the hook data */
typedef struct _W32K_HOOK_PARAMS
{
    ULONG_PTR Proc;
    HANDLE Handle;
    DWORD ProcessId;
    DWORD ThreadId;
    INT Id;
    INT Code;
    WPARAM WParam;
    LPARAM LParam;
    BOOL PrevUnicode;
    BOOL NextUnicode;
    WCHAR Module[1];
} W32K_HOOK_PARAMS, *PW32K_HOOK_PARAMS;

/* Wine's struct win_event_hook_params: the CallWinEventHook callback block, cut after the end of the module path */
typedef struct _W32K_WIN_EVENT_PARAMS
{
    DWORD Event;
    HWND Window;
    LONG ObjectId;
    LONG ChildId;
    HANDLE Handle;
    DWORD ThreadId;
    DWORD Time;
    ULONG_PTR Proc;
    WCHAR Module[MAX_PATH];
} W32K_WIN_EVENT_PARAMS, *PW32K_WIN_EVENT_PARAMS;

/* Wine's struct send_message_timeout_params and send_message_callback_params */
typedef struct _W32K_SEND_TIMEOUT_PARAMS
{
    UINT Flags;
    UINT Timeout;
    DWORD_PTR Result;
} W32K_SEND_TIMEOUT_PARAMS, *PW32K_SEND_TIMEOUT_PARAMS;

typedef struct _W32K_SEND_CALLBACK_PARAMS
{
    ULONG_PTR Callback;
    ULONG_PTR Data;
} W32K_SEND_CALLBACK_PARAMS, *PW32K_SEND_CALLBACK_PARAMS;

/* Wine's struct send_async_params: the SendAsyncCallback callback block */
typedef struct _W32K_SEND_ASYNC_PARAMS
{
    ULONG_PTR Callback;
    HWND Window;
    UINT Message;
    ULONG_PTR Data;
    LRESULT Result;
} W32K_SEND_ASYNC_PARAMS, *PW32K_SEND_ASYNC_PARAMS;

/* Wine's USERTHREADSTATECLASS: the classes of NtUserGetThreadState */
typedef enum _W32K_THREAD_STATE_CLASS
{
    W32kThreadStateFocusWindow,
    W32kThreadStateActiveWindow,
    W32kThreadStateCaptureWindow,
    W32kThreadStateDefaultImeWindow,
    W32kThreadStateDefaultInputContext,
    W32kThreadStateInputState,
    W32kThreadStateCursor,
    W32kThreadStateExtraInfo,
    W32kThreadStateInSendMessage,
    W32kThreadStateMessageTime,
    W32kThreadStateIsForeground
} W32K_THREAD_STATE_CLASS;

/* Wine's struct load_image_params: the LoadImage callback block */
typedef struct _W32K_IME_KEY_PARAMS
{
    HWND Window;
    HKL Layout;
    UINT VirtualKey;
    LPARAM KeyData;
} W32K_IME_KEY_PARAMS, *PW32K_IME_KEY_PARAMS;

typedef struct _W32K_IME_TRANSLATE_PARAMS
{
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM KeyData;
} W32K_IME_TRANSLATE_PARAMS, *PW32K_IME_TRANSLATE_PARAMS;

typedef struct _W32K_LOAD_IMAGE_PARAMS
{
    HINSTANCE Instance;
    const WCHAR *Name;
    UINT Type;
    INT Width;
    INT Height;
    UINT Flags;
} W32K_LOAD_IMAGE_PARAMS, *PW32K_LOAD_IMAGE_PARAMS;

/* The wallpaper callback block: the image file user32 decodes into a device bitmap, and the SPIF flags of the request */
typedef struct _W32K_LOAD_WALLPAPER_PARAMS
{
    UINT Flags;
    WCHAR Path[MAX_PATH];
} W32K_LOAD_WALLPAPER_PARAMS, *PW32K_LOAD_WALLPAPER_PARAMS;

/* The cursor scheme callback block: the file of one system cursor, or the OCR_ resource of user32 when it is empty */
typedef struct _W32K_LOAD_CURSOR_FILE_PARAMS
{
    UINT Id;
    WCHAR Path[MAX_PATH];
} W32K_LOAD_CURSOR_FILE_PARAMS, *PW32K_LOAD_CURSOR_FILE_PARAMS;

/* The user API hook callback block: the module and the initialization routine the process loads, both empty to unload it */
typedef struct _W32K_LOAD_API_HOOK_MODULE_PARAMS
{
    WCHAR Module[MAX_PATH];
    WCHAR Function[MAX_PATH];
} W32K_LOAD_API_HOOK_MODULE_PARAMS, *PW32K_LOAD_API_HOOK_MODULE_PARAMS;

/* The answer to W32kCallbackLanguageCodePage is the ANSI code page of the language */
typedef struct _W32K_LANGUAGE_PARAMS
{
    UINT Language;
} W32K_LANGUAGE_PARAMS, *PW32K_LANGUAGE_PARAMS;

/* W32kCallbackDelegateProc: struct delegate_proc_params */
typedef struct _W32K_DELEGATE_PROC_PARAMS
{
    ULONGLONG Callback;
    ULONGLONG Context;
    ULONGLONG Window;
    ULONGLONG WParam;
    ULONGLONG LParam;
    UINT Message;
    DWORD Time;
    POINT Point;
} W32K_DELEGATE_PROC_PARAMS, *PW32K_DELEGATE_PROC_PARAMS;
C_ASSERT(sizeof(W32K_DELEGATE_PROC_PARAMS) == 56);

/* The raw input manager callback block: one device change for the callback a reader registered */
typedef struct _W32K_RIM_DEVICE_CHANGE_PARAMS
{
    UINT64 Callback;
    UINT64 Rim;
    UINT64 Device;
    UINT64 Context;
    DWORD Identity;
    DWORD Code;
    DWORD DeviceType;
    DWORD InputType;
    USHORT Usage;
    USHORT UsagePage;
} W32K_RIM_DEVICE_CHANGE_PARAMS, *PW32K_RIM_DEVICE_CHANGE_PARAMS;
C_ASSERT(sizeof(W32K_RIM_DEVICE_CHANGE_PARAMS) == 56);

/* Wine's struct ntuser_name_list: the names NtUserBuildNameList returns, each terminated, the list by an empty one */
typedef struct _W32K_NAME_LIST
{
    ULONG Size;
    ULONG Count;
    WCHAR Strings[1];
} W32K_NAME_LIST, *PW32K_NAME_LIST;

/* Wine's struct copy_image_params: the CopyImage callback block */
typedef struct _W32K_COPY_IMAGE_PARAMS
{
    HANDLE Image;
    UINT Type;
    INT Width;
    INT Height;
    UINT Flags;
} W32K_COPY_IMAGE_PARAMS, *PW32K_COPY_IMAGE_PARAMS;

/* Wine's struct enum_display_monitor_params: the EnumDisplayMonitors callback block */
typedef struct _W32K_ENUM_MONITOR_PARAMS
{
    ULONG_PTR Proc;
    HANDLE Monitor;
    HDC Dc;
    RECT Rect;
    LPARAM LParam;
} W32K_ENUM_MONITOR_PARAMS, *PW32K_ENUM_MONITOR_PARAMS;

/* Wine's struct get_clipboard_params and set_clipboard_params */
typedef struct _W32K_GET_CLIPBOARD_PARAMS
{
    PVOID Data;
    SIZE_T Size;
    SIZE_T DataSize;
    UINT Seqno;
    BOOL DataOnly;
} W32K_GET_CLIPBOARD_PARAMS, *PW32K_GET_CLIPBOARD_PARAMS;

typedef struct _W32K_SET_CLIPBOARD_PARAMS
{
    PVOID Data;
    SIZE_T Size;
    BOOL CacheOnly;
    UINT Seqno;
} W32K_SET_CLIPBOARD_PARAMS, *PW32K_SET_CLIPBOARD_PARAMS;

/* Wine's struct free_cached_data_params and render_synthesized_format_params: the clipboard callback blocks */
typedef struct _W32K_FREE_CACHED_DATA_PARAMS
{
    UINT Format;
    HANDLE Handle;
} W32K_FREE_CACHED_DATA_PARAMS, *PW32K_FREE_CACHED_DATA_PARAMS;

typedef struct _W32K_RENDER_SYNTHESIZED_PARAMS
{
    UINT Format;
    UINT From;
} W32K_RENDER_SYNTHESIZED_PARAMS, *PW32K_RENDER_SYNTHESIZED_PARAMS;

/* The W32kCallbackLoadSysMenu arguments: Wine's struct load_sys_menu_params */
typedef struct _W32K_LOAD_SYS_MENU_PARAMS
{
    BOOL Mdi;
} W32K_LOAD_SYS_MENU_PARAMS, *PW32K_LOAD_SYS_MENU_PARAMS;

/* The W32kCallbackDrawText arguments and result: Wine's struct draw_text_params and draw_text_result */
typedef struct _W32K_DRAW_TEXT_PARAMS
{
    HDC Dc;
    INT Count;
    RECT Rect;
    UINT Flags;
    WCHAR String[1];
} W32K_DRAW_TEXT_PARAMS, *PW32K_DRAW_TEXT_PARAMS;

typedef struct _W32K_DRAW_TEXT_RESULT
{
    INT Height;
    RECT Rect;
} W32K_DRAW_TEXT_RESULT, *PW32K_DRAW_TEXT_RESULT;

/* The W32kCallbackDrawNonClientButton arguments: Wine's struct draw_non_client_button_params */
#define W32K_NC_BUTTON_MENU_CLOSE 0
#define W32K_NC_BUTTON_MENU_MIN 1
#define W32K_NC_BUTTON_MENU_MAX 2
#define W32K_NC_BUTTON_MENU_RESTORE 3
#define W32K_NC_BUTTON_MENU_HELP 4

typedef struct _W32K_DRAW_NC_BUTTON_PARAMS
{
    HWND Window;
    HDC Dc;
    INT Type;
    RECT Rect;
    BOOL Down;
    BOOL Grayed;
} W32K_DRAW_NC_BUTTON_PARAMS, *PW32K_DRAW_NC_BUTTON_PARAMS;

/* The W32kCallbackDrawScrollBar arguments: Wine's struct draw_scroll_bar_params */
typedef struct _W32K_SCROLL_TRACKING_INFO
{
    HWND Window;
    INT Bar;
    INT ThumbPosition;
    INT ThumbValue;
    BOOL Vertical;
    INT HitTest;
} W32K_SCROLL_TRACKING_INFO, *PW32K_SCROLL_TRACKING_INFO;

typedef struct _W32K_DRAW_SCROLL_BAR_PARAMS
{
    HWND Window;
    HDC Dc;
    INT Bar;
    UINT HitTest;
    W32K_SCROLL_TRACKING_INFO Tracking;
    BOOL Arrows;
    BOOL Interior;
    RECT Rect;
    UINT EnableFlags;
    INT ArrowSize;
    INT ThumbPosition;
    INT ThumbSize;
    BOOL Vertical;
} W32K_DRAW_SCROLL_BAR_PARAMS, *PW32K_DRAW_SCROLL_BAR_PARAMS;

/* Scroll bar hit tests: Wine's enum SCROLL_HITTEST */
#define W32K_SCROLL_NOWHERE 0
#define W32K_SCROLL_TOP_ARROW 1
#define W32K_SCROLL_TOP_RECT 2
#define W32K_SCROLL_THUMB 3
#define W32K_SCROLL_BOTTOM_RECT 4
#define W32K_SCROLL_BOTTOM_ARROW 5

/* The state of one scroll bar, as user32 reads it from the desktop heap: Wine's struct scroll_info */
typedef struct _W32K_SCROLL_INFO
{
    INT Position;
    INT Minimum;
    INT Maximum;
    INT Page;
    UINT Flags;
    BOOL Painted;
} W32K_SCROLL_INFO, *PW32K_SCROLL_INFO;

/* The window extra bytes of a scroll bar control: Wine's struct scroll_bar_win_data */
#define W32K_SCROLL_BAR_MAGIC 0x5c6011baUL
#define W32K_SCROLL_BAR_EXTRA ((LONG)(10 * sizeof(ULONGLONG)))

typedef struct _W32K_SCROLL_BAR_DATA
{
    DWORD Magic;
    W32K_SCROLL_INFO Info;
} W32K_SCROLL_BAR_DATA, *PW32K_SCROLL_BAR_DATA;

/* The standard scroll bars of a window, and the thumb value while its thread tracks one */
typedef struct _W32K_SCROLL_VIEW
{
    W32K_SCROLL_INFO Horizontal;
    W32K_SCROLL_INFO Vertical;
    BOOL Tracking;
    INT TrackValue;
    /* Whether a range was ever set, for SB_HORZ and SB_VERT */
    BOOL RangeSet[2];
} W32K_SCROLL_VIEW, *PW32K_SCROLL_VIEW;

/* The NtUserThunkedMenuItemInfo methods: Wine's NtUserThunkedMenuItemInfo codes */
#define W32K_MENU_SET_ITEM_INFO 0
#define W32K_MENU_INSERT_ITEM 1
#define W32K_MENU_CHECK_RADIO_ITEM 2
#define W32K_MENU_GET_DEFAULT_ITEM 3
#define W32K_MENU_GET_ITEM_ID 4
#define W32K_MENU_GET_ITEM_INFO_A 5
#define W32K_MENU_GET_ITEM_INFO_W 6
#define W32K_MENU_GET_STATE 7
#define W32K_MENU_GET_SUB_MENU 8

/* The part of a menu that user32 reads from the desktop heap */
typedef struct _W32K_MENU_VIEW
{
    ULONG ItemCount;
    ULONG Flags;
    ULONG Style;
    ULONG MaxHeight;
    ULONG HelpId;
    ULONG Reserved;
    ULONGLONG Background;
    ULONGLONG MenuData;
} W32K_MENU_VIEW, *PW32K_MENU_VIEW;

/* Wine's struct post_dde_message_params */
typedef struct _W32K_POST_DDE_PARAMS
{
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM LParam;
    DWORD DestinationThreadId;
} W32K_POST_DDE_PARAMS, *PW32K_POST_DDE_PARAMS;

/* Wine's struct post_dde_message_call_params */
typedef struct _W32K_POST_DDE_CALL_PARAMS
{
    PVOID Data;
    UINT Size;
    DWORD DestinationThreadId;
} W32K_POST_DDE_CALL_PARAMS, *PW32K_POST_DDE_CALL_PARAMS;

/* Wine's struct unpack_dde_message_params and unpack_dde_message_result */
typedef struct _W32K_UNPACK_DDE_PARAMS
{
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM LParam;
    UCHAR Data[ANYSIZE_ARRAY];
} W32K_UNPACK_DDE_PARAMS, *PW32K_UNPACK_DDE_PARAMS;

typedef struct _W32K_UNPACK_DDE_RESULT
{
    WPARAM WParam;
    LPARAM LParam;
} W32K_UNPACK_DDE_RESULT, *PW32K_UNPACK_DDE_RESULT;

/* Wine's struct client_menu_name */
typedef struct _W32K_CLIENT_MENU_NAME
{
    PCHAR NameA;
    PWCHAR NameW;
    PUNICODE_STRING NameUS;
} W32K_CLIENT_MENU_NAME, *PW32K_CLIENT_MENU_NAME;

/* Wine's struct ntuser_thread_info, at the start of TEB.Win32ClientInfo behind the W32K_CLIENT_HEADER */
typedef struct _W32K_THREAD_INFO
{
    ULONGLONG ClientHeader[W32K_CLIENT_HEADER_SIZE / sizeof(ULONGLONG)];
    ULONGLONG DriverData;
    DWORD MessageTime;
    DWORD MessagePos;
    ULONGLONG MessageExtra;
    ULONG MessageSourceDeviceType;
    ULONG MessageSourceOriginId;
    WORD RecursionCount;
    WORD DpiHosting;
    UINT ReceiveFlags;
    UINT TopWindow;
    UINT MessageWindow;
    UINT DpiContext;
    UINT DefaultImc;
    ULONGLONG ClientImm;
    ULONGLONG WmCharData;
} W32K_THREAD_INFO, *PW32K_THREAD_INFO;

C_ASSERT(sizeof(W32K_THREAD_INFO) == W32K_CLIENT_HEADER_SIZE + 0x48);
C_ASSERT(sizeof(W32K_THREAD_INFO) <= W32K_CLIENT_INFO_OFFSET);

/*
 * The session's USER handle table as every GUI process sees it, read-only. An
 * object with a client view has it at HeapOffset in the heap of desktop
 * DesktopId; HeapOffset is 0 when it has none.
 */
#define W32K_USER_MAX_HANDLE_COUNT 0x10000

typedef struct _W32K_USER_HANDLE_ENTRY
{
    ULONG HeapOffset;
    ULONG OwnerThreadId;
    ULONG OwnerProcessId;
    USHORT DesktopId;
    USHORT Unique;
    UCHAR Type;
    UCHAR Flags;
    USHORT Reserved;
} W32K_USER_HANDLE_ENTRY, *PW32K_USER_HANDLE_ENTRY;

C_ASSERT(sizeof(W32K_USER_HANDLE_ENTRY) == 20);

#define W32K_USER_HANDLE_DESTROYED 0x01
/* A console host gave the window to its client: other processes ask NtUserGetWindowThreadProcessId for the owner */
#define W32K_USER_HANDLE_CONSOLE_OWNER 0x02

/* The Type of a window and of a menu entry */
#define W32K_USER_TYPE_WINDOW 1
#define W32K_USER_TYPE_MENU 2

#define W32K_GDI_ARC 0
#define W32K_GDI_ARC_TO 1
#define W32K_GDI_CHORD 2
#define W32K_GDI_PIE 3

#define W32K_GDI_POLY_POLYGON 1
#define W32K_GDI_POLY_POLYLINE 2
#define W32K_GDI_POLY_BEZIER 3
#define W32K_GDI_POLY_BEZIER_TO 4
#define W32K_GDI_POLYLINE_TO 5
#define W32K_GDI_POLY_POLYGON_RGN 6

/* The cursor data user32 passes to NtUserSetCursorIconData */
typedef struct _W32K_CURSOR_FRAME
{
    UINT Width;
    UINT Height;
    HBITMAP Color;
    HBITMAP Alpha;
    HBITMAP Mask;
    POINT Hotspot;
} W32K_CURSOR_FRAME, *PW32K_CURSOR_FRAME;

typedef struct _W32K_CURSOR_DESC
{
    UINT Flags;
    UINT NumSteps;
    UINT NumFrames;
    UINT Delay;
    PW32K_CURSOR_FRAME Frames;
    DWORD *FrameSeq;
    DWORD *FrameRates;
    HANDLE Rsrc;
} W32K_CURSOR_DESC, *PW32K_CURSOR_DESC;

/*
 * The session's system parameters every GUI process reads: the metrics
 * GetSystemMetrics returns at the system DPI, the system colours with their
 * brushes and pens, and the screen geometry. The kernel writes them under the
 * user lock; each value is read on its own.
 */
#define W32K_SYSTEM_METRIC_COUNT 100
#define W32K_SYSTEM_COLOR_COUNT 31
#define W32K_MAX_MONITORS 16

#define W32K_MONITOR_PRIMARY 0x00000001

/* A monitor as every process reads it: the HMONITOR, its rectangles in virtual screen coordinates and its GDI device */
typedef struct _W32K_MONITOR_VIEW
{
    ULONG Handle;
    ULONG Flags;
    RECT Monitor;
    RECT Work;
    ULONG Dpi;
    ULONG Reserved;
    WCHAR Device[32];
} W32K_MONITOR_VIEW, *PW32K_MONITOR_VIEW;
C_ASSERT(sizeof(W32K_MONITOR_VIEW) == 112);

#define W32K_NO_MONITOR ((ULONG)~0UL)
#define W32K_MONITOR_DEFAULT_PRIMARY 0x00000001
#define W32K_MONITOR_DEFAULT_NEAREST 0x00000002

/* MonitorFromRect: the largest intersection, else the primary or the nearest monitor as the MONITOR_DEFAULTTO* flags ask */
FORCEINLINE
ULONG
W32kPickMonitor(
    _In_reads_(Count) const W32K_MONITOR_VIEW *Views,
    _In_ ULONG Count,
    _In_ const RECT *Rect,
    _In_ ULONG Flags)
{
    ULONG Found = W32K_NO_MONITOR, Nearest = W32K_NO_MONITOR, Primary = W32K_NO_MONITOR;
    ULONGLONG MaxArea = 0, MinDistance = ~(ULONGLONG)0, Area, Dx, Dy;
    RECT Probe = *Rect;
    LONG Left, Top, Right, Bottom;
    ULONG Index;

    if (Probe.right <= Probe.left || Probe.bottom <= Probe.top)
    {
        Probe.left = min(Probe.left, MAXLONG - 1);
        Probe.top = min(Probe.top, MAXLONG - 1);
        Probe.right = Probe.left + 1;
        Probe.bottom = Probe.top + 1;
    }
    for (Index = 0; Index < Count; Index++)
    {
        const RECT *Bounds = &Views[Index].Monitor;

        Left = max(Bounds->left, Probe.left);
        Top = max(Bounds->top, Probe.top);
        Right = min(Bounds->right, Probe.right);
        Bottom = min(Bounds->bottom, Probe.bottom);
        if (Left < Right && Top < Bottom)
        {
            Area = (ULONGLONG)((LONGLONG)Right - Left) * (ULONGLONG)((LONGLONG)Bottom - Top);
            if (Area > MaxArea)
            {
                MaxArea = Area;
                Found = Index;
            }
        }
        if (Found == W32K_NO_MONITOR && (Flags & W32K_MONITOR_DEFAULT_NEAREST))
        {
            if (Probe.right <= Bounds->left)
                Dx = (ULONGLONG)((LONGLONG)Bounds->left - Probe.right);
            else if (Bounds->right <= Probe.left)
                Dx = (ULONGLONG)((LONGLONG)Probe.left - Bounds->right);
            else
                Dx = 0;
            if (Probe.bottom <= Bounds->top)
                Dy = (ULONGLONG)((LONGLONG)Bounds->top - Probe.bottom);
            else if (Bounds->bottom <= Probe.top)
                Dy = (ULONGLONG)((LONGLONG)Probe.top - Bounds->bottom);
            else
                Dy = 0;
            if (Dx * Dx + Dy * Dy < MinDistance)
            {
                MinDistance = Dx * Dx + Dy * Dy;
                Nearest = Index;
            }
        }
        if (Found == W32K_NO_MONITOR && (Flags & W32K_MONITOR_DEFAULT_PRIMARY) && (Views[Index].Flags & W32K_MONITOR_PRIMARY))
            Primary = Index;
    }
    if (Found != W32K_NO_MONITOR)
        return Found;
    if (Primary != W32K_NO_MONITOR)
        return Primary;
    return Nearest;
}

/* The desktop and the window frames look the same in every process: these colors are never the light ones */
#define W32K_FRAME_COLORS \
    ((1u << COLOR_BACKGROUND) | (1u << COLOR_ACTIVECAPTION) | (1u << COLOR_INACTIVECAPTION) | \
     (1u << COLOR_WINDOWFRAME) | (1u << COLOR_CAPTIONTEXT) | (1u << COLOR_ACTIVEBORDER) | \
     (1u << COLOR_INACTIVEBORDER) | (1u << COLOR_INACTIVECAPTIONTEXT) | \
     (1u << COLOR_GRADIENTACTIVECAPTION) | (1u << COLOR_GRADIENTINACTIVECAPTION))

typedef struct _W32K_USER_SYSTEM_INFO
{
    LONG Metrics[W32K_SYSTEM_METRIC_COUNT];
    ULONG Colors[W32K_SYSTEM_COLOR_COUNT];
    ULONG DialogBaseUnits;
    ULONG64 ColorBrushes[W32K_SYSTEM_COLOR_COUNT];
    ULONG64 ColorPens[W32K_SYSTEM_COLOR_COUNT];
    ULONG SystemDpi;
    ULONG MonitorCount;
    RECT PrimaryMonitor;
    RECT VirtualScreen;
    RECT WorkArea;
    LONG RemoteSession;
    LONG ShuttingDown;
    LONG RemoteControl;
    LONG CaretBlinkingEnabled;
    LONG ConvertibleSlateMode;
    LONG SystemDocked;
    LONG ThemeActive;
    /* The WH_CALLWNDPROC and WH_CALLWNDPROCRET hooks of the session: user32 calls its own windows itself while there are none */
    LONG WindowProcHooks;
    /* Changes whenever a key state a thread has read may read differently, never 0 */
    LONG KeyStateGeneration;
    /* The system DPI while the windows of DPI unaware threads are scaled from 96 DPI to it, 0 while they are not */
    ULONG VirtualDpi;
    /* The metrics as a DPI unaware thread sees them while VirtualDpi is set */
    LONG LogicalMetrics[W32K_SYSTEM_METRIC_COUNT];
    ULONG LightColors[W32K_SYSTEM_COLOR_COUNT];
    ULONG64 LightColorBrushes[W32K_SYSTEM_COLOR_COUNT];
    W32K_MONITOR_VIEW Monitors[W32K_MAX_MONITORS];
} W32K_USER_SYSTEM_INFO, *PW32K_USER_SYSTEM_INFO;

/* A DPI unaware thread sees the logical pixels of 96 DPI, everybody else the physical ones of the displays */
/* The DPI at which a logical pixel is a pixel of the display */
#define W32K_DEFAULT_DPI 96

FORCEINLINE
LONG
W32kDpiMulDiv(
    _In_ LONG Value,
    _In_ LONG Numerator,
    _In_ LONG Denominator)
{
    LONGLONG Product = (LONGLONG)Value * Numerator;
    LONGLONG Result;

    if (Product >= 0)
        Result = (Product + Denominator / 2) / Denominator;
    else
        Result = -((-Product + Denominator / 2) / Denominator);
    return (LONG)min(max(Result, (LONGLONG)-MAXLONG - 1), (LONGLONG)MAXLONG);
}

FORCEINLINE
LONG
W32kDpiToLogical(
    _In_ LONG Value,
    _In_ ULONG VirtualDpi)
{
    return W32kDpiMulDiv(Value, W32K_DEFAULT_DPI, (LONG)VirtualDpi);
}

FORCEINLINE
LONG
W32kDpiToPhysical(
    _In_ LONG Value,
    _In_ ULONG VirtualDpi)
{
    return W32kDpiMulDiv(Value, (LONG)VirtualDpi, W32K_DEFAULT_DPI);
}

FORCEINLINE
VOID
W32kDpiPointToLogical(
    _Inout_ POINT *Point,
    _In_ ULONG VirtualDpi)
{
    Point->x = W32kDpiToLogical(Point->x, VirtualDpi);
    Point->y = W32kDpiToLogical(Point->y, VirtualDpi);
}

FORCEINLINE
VOID
W32kDpiPointToPhysical(
    _Inout_ POINT *Point,
    _In_ ULONG VirtualDpi)
{
    Point->x = W32kDpiToPhysical(Point->x, VirtualDpi);
    Point->y = W32kDpiToPhysical(Point->y, VirtualDpi);
}

FORCEINLINE
VOID
W32kDpiRectToLogical(
    _Inout_ RECT *Rect,
    _In_ ULONG VirtualDpi)
{
    Rect->left = W32kDpiToLogical(Rect->left, VirtualDpi);
    Rect->top = W32kDpiToLogical(Rect->top, VirtualDpi);
    Rect->right = W32kDpiToLogical(Rect->right, VirtualDpi);
    Rect->bottom = W32kDpiToLogical(Rect->bottom, VirtualDpi);
}

FORCEINLINE
VOID
W32kDpiRectToPhysical(
    _Inout_ RECT *Rect,
    _In_ ULONG VirtualDpi)
{
    Rect->left = W32kDpiToPhysical(Rect->left, VirtualDpi);
    Rect->top = W32kDpiToPhysical(Rect->top, VirtualDpi);
    Rect->right = W32kDpiToPhysical(Rect->right, VirtualDpi);
    Rect->bottom = W32kDpiToPhysical(Rect->bottom, VirtualDpi);
}

typedef struct _W32K_USER_SHARED_MEMORY
{
    W32K_USER_HANDLE_ENTRY Handles[W32K_USER_MAX_HANDLE_COUNT];
    W32K_USER_SYSTEM_INFO System;
} W32K_USER_SHARED_MEMORY, *PW32K_USER_SHARED_MEMORY;

/*
 * Client views: the part of a class or window every process on its desktop
 * reads from the desktop heap. The kernel writes them; the extra bytes follow
 * the view. Handles are stored as their 32-bit values, pointers of the owning
 * process as 64-bit values.
 */
typedef struct _W32K_CLASS_VIEW
{
    ULONG Style;
    USHORT Atom;
    USHORT Flags;
    LONG ProcIndex;
    ULONG Reserved;
    LONG ClassExtra;
    LONG WindowExtra;
    ULONGLONG Instance;
    ULONGLONG WindowProc;
    ULONGLONG MenuNameA;
    ULONGLONG MenuNameW;
    ULONG Icon;
    ULONG IconSmall;
    ULONG Cursor;
    ULONG Fnid;
    ULONGLONG Background;
} W32K_CLASS_VIEW, *PW32K_CLASS_VIEW;

#define W32K_CLASS_LOCAL 0x0001
#define W32K_CLASS_BUILTIN 0x0002
#define W32K_CLASS_ANSI 0x0004

typedef struct _W32K_WINDOW_VIEW
{
    ULONG Style;
    ULONG ExStyle;
    ULONG Flags;
    ULONG ClassOffset;
    ULONGLONG Instance;
    ULONGLONG WindowProc;
    ULONGLONG UserData;
    ULONGLONG Id;
    ULONGLONG DialogInfo;
    ULONG Parent;
    ULONG Owner;
    ULONG FirstChild;
    ULONG LastChild;
    ULONG Next;
    ULONG Previous;
    ULONG LastActivePopup;
    ULONG InputContext;
    RECT WindowRect;
    RECT ClientRect;
    RECT ScreenWindowRect;
    RECT ScreenClientRect;
    ULONG TextLength;
    ULONG Dpi;
    ULONG DpiContext;
    LONG WindowExtra;
    LONG ProcIndex;
    ULONG Fnid;
    ULONG SystemSubMenu;
    ULONG ScrollOffset;
    ULONG DialogControlDpiBehavior;
    ULONG DpiHosting;
    RECT ScreenNormalRect;
    ULONGLONG ControlData[3];
} W32K_WINDOW_VIEW, *PW32K_WINDOW_VIEW;

/* The offsets NtUserSetWindowLongPtr keeps the state of a builtin control at, in ControlData; user32 gives them to nobody else */
#define W32K_GWLP_CONTROL_DATA (-0x43440000)
#define W32K_IS_CONTROL_DATA_OFFSET(Offset) \
    ((Offset) >= W32K_GWLP_CONTROL_DATA && \
     (Offset) < W32K_GWLP_CONTROL_DATA + (INT)(RTL_FIELD_SIZE(W32K_WINDOW_VIEW, ControlData) / sizeof(ULONGLONG)))

/* The first extra bytes of a builtin control are its own once its procedure has run; a class made from it uses the ones after them */
FORCEINLINE
LONG
W32kControlExtraBytes(
    _In_ ULONG Fnid)
{
    switch (Fnid)
    {
        case W32K_FNID_BUILTIN | W32kProcButton:
        case W32K_FNID_BUILTIN | W32kProcCombo:
        case W32K_FNID_BUILTIN | W32kProcComboLBox:
        case W32K_FNID_BUILTIN | W32kProcEdit:
        case W32K_FNID_BUILTIN | W32kProcListBox:
        case W32K_FNID_BUILTIN | W32kProcStatic:
            return sizeof(ULONGLONG);
        case W32K_FNID_BUILTIN | W32kProcMDIClient:
            return 2 * sizeof(ULONGLONG);
        case W32K_FNID_BUILTIN | W32kProcMenu:
            return 3 * sizeof(ULONGLONG);
        case W32K_FNID_BUILTIN | W32kProcScrollBar:
            return 10 * sizeof(ULONGLONG);
        default:
            return 0;
    }
}

#define W32K_WINDOW_UNICODE 0x00000001UL
#define W32K_WINDOW_DESTROYING 0x00000002UL
#define W32K_WINDOW_SERVER_PROC 0x00000004UL
#define W32K_WINDOW_DESKTOP 0x00000008UL
#define W32K_WINDOW_MESSAGE 0x00000010UL
#define W32K_WINDOW_VIEW_NCACTIVE 0x00000020UL
#define W32K_WINDOW_VIEW_ARRANGED 0x00000040UL

/* USER handles: index in the low word, reuse count in the high word */
#define W32K_USER_HANDLE_INDEX(Handle) ((ULONG)((ULONG_PTR)(Handle) & 0xFFFF))
#define W32K_USER_HANDLE_UNIQUE(Handle) ((USHORT)(((ULONG_PTR)(Handle) >> 16) & 0xFFFF))
#define W32K_MAKE_USER_HANDLE(Index, Unique) \
    ((HANDLE)(ULONG_PTR)(((ULONG)(Unique) << 16) | ((ULONG)(Index) & 0xFFFF)))

/*
 * GDI handles: index in the low word, the object type in bits 16 to 22, the
 * stock flag in bit 23 and the reuse count in the high byte. The type values
 * are the ones GetObjectType answers from.
 */
#define W32K_GDI_HANDLE_INDEX(Handle) ((ULONG)((ULONG_PTR)(Handle) & 0xFFFF))
#define W32K_GDI_HANDLE_TYPE(Handle) ((ULONG)(((ULONG_PTR)(Handle) >> 16) & 0x7F))
#define W32K_GDI_HANDLE_STOCK 0x00800000UL
#define W32K_GDI_HANDLE_UNIQUE(Handle) ((UCHAR)(((ULONG_PTR)(Handle) >> 24) & 0xFF))
#define W32K_MAKE_GDI_HANDLE(Index, Type, Unique) \
    ((HANDLE)(LONG_PTR)(LONG)(((ULONG)(UCHAR)(Unique) << 24) | (((ULONG)(Type) & 0x7F) << 16) | ((ULONG)(Index) & 0xFFFF)))

#define W32K_GDI_MAX_HANDLE_COUNT 0x10000
#define W32K_GDI_FIRST_STOCK_HANDLE 32
#define W32K_GDI_STOCK_COUNT 25
#define W32K_GDI_OWNER_PROCESS(Owner) ((USHORT)((Owner) & 0xFFFF))

typedef struct _W32K_GDI_HANDLE_ENTRY
{
    ULONGLONG Object;
    ULONG Owner;
    USHORT Unique;
    UCHAR Type;
    UCHAR Flags;
    ULONGLONG UserPointer;
} W32K_GDI_HANDLE_ENTRY, *PW32K_GDI_HANDLE_ENTRY;

/* Flags of a handle entry: a deleted region keeps its type, object and owner in the entry until the slot is used again */
#define W32K_GDI_SHARED_MEMORY_DC 0x80
#define W32K_GDI_SHARED_DELETED 0x40

/* The attributes of a DC in the memory of its owner process, which gdi32 reads and writes directly */
typedef struct _W32K_DC_ATTR
{
    ULONG Hdc;
    LONG Disabled;
    LONG SaveLevel;
    ULONG BackgroundColor;
    ULONG BrushColor;
    ULONG PenColor;
    ULONG TextColor;
    POINT CurrentPosition;
    LONG GraphicsMode;
    LONG ArcDirection;
    ULONG Layout;
    USHORT TextAlign;
    USHORT BackgroundMode;
    USHORT PolyFillMode;
    USHORT Rop2;
    USHORT RelAbsMode;
    USHORT StretchBltMode;
    LONG MapMode;
    LONG CharExtra;
    ULONG MapperFlags;
    RECT VisRect;
    ULONG MiterLimit;
    POINT BrushOrigin;
    POINT WindowOrigin;
    SIZE WindowExtent;
    POINT ViewportOrigin;
    SIZE ViewportExtent;
    SIZE VirtualResolution;
    SIZE VirtualSize;
    ULONG FontCodePage;
    RECTL EmfBounds;
    ULONGLONG Emf;
    ULONGLONG AbortProc;
    ULONGLONG Print;
    ULONG ColorSpace;
    ULONG IcmMode;
} W32K_DC_ATTR, *PW32K_DC_ATTR;

typedef struct _W32K_GDI_SHARED_MEMORY
{
    W32K_GDI_HANDLE_ENTRY Handles[W32K_GDI_MAX_HANDLE_COUNT];
    ULONG DisplaySettingsUniqueness;
    ULONG AdapterPopulationUniqueness;
} W32K_GDI_SHARED_MEMORY, *PW32K_GDI_SHARED_MEMORY;

typedef enum _W32K_GDI_TYPE
{
    W32kGdiTypeNone = 0x00,
    W32kGdiTypeDc = 0x01,
    W32kGdiTypeRegion = 0x04,
    W32kGdiTypeSurface = 0x05,
    W32kGdiTypeBitmap = W32kGdiTypeSurface,
    W32kGdiTypePalette = 0x08,
    W32kGdiTypeColorSpace = 0x09,
    W32kGdiTypeFont = 0x0A,
    W32kGdiTypeBrush = 0x10,
    W32kGdiTypeEnhMetaDc = 0x21,
    W32kGdiTypeMetafile = 0x26,
    W32kGdiTypePen = 0x30,
    W32kGdiTypeEnhMetafile = 0x46,
    W32kGdiTypeExtPen = 0x50,
    W32kGdiTypeMetaDc = 0x66,
    W32kGdiTypeMax = 0x7F
} W32K_GDI_TYPE;

/* NtUserModifyWindowTouchCapability: the bit that registers the window as touch-capable, next to the TWF_ flags */
#define W32K_TOUCH_CAPABLE 0x80000000UL

/* NtUserSetInformationThread, for csrss alone: a ULONG with the EWX_ flags of the client thread's request, and the NTSTATUS of a shutdown that stopped */
#define W32K_THREAD_INITIATE_SHUTDOWN 5
#define W32K_THREAD_SHUTDOWN_CANCELED 6
