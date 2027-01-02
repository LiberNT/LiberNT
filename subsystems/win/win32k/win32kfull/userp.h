/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _W32KFULL_

#include <ntifs.h>
#include <ndk/exfuncs.h>
#include <ndk/kefuncs.h>
#include <ndk/mmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/pstypes.h>
#include <ndk/rtlfuncs.h>
#include <windef.h>
#include <winerror.h>
#include <minwinbase.h>
#undef MAKEINTRESOURCE
#include <wingdi.h>
#include <winuser.h>
#include <pseh/pseh2.h>

#include <libernt/lntspi.h>
#include "../include/w32kbase.h"
#include "../include/w32kfull.h"
#include "../include/w32kframe.h"
#include "screen.h"
#include "fullsess.h"

#ifndef STARTF_USESHOWWINDOW
#define STARTF_USESHOWWINDOW 0x00000001
#endif
#ifndef STARTF_USESIZE
#define STARTF_USESIZE 0x00000002
#endif
#ifndef STARTF_USEPOSITION
#define STARTF_USEPOSITION 0x00000004
#endif
/* Wine user32 passes its private scroll flags through to the services */
#ifndef SIF_RETURNPREV
#define SIF_RETURNPREV 0x1000
#endif
#ifndef SW_NODCCACHE
#define SW_NODCCACHE 0x8000
#endif

#define W32K_TAG_CLASS 'cK3W'
#define W32K_TAG_QUEUE 'qK3W'
#define W32K_TAG_MESSAGE 'mK3W'
#define W32K_TAG_INPUT_MESSAGE 'mI3W'
#define W32K_TAG_TEXT 'xK3W'
#define W32K_TAG_CALLBACK 'bK3W'
#define W32K_TAG_FULL 'fK3W'
#define W32K_TAG_HOTKEY 'hK3W'
#define W32K_TAG_DEFERPOS 'wK3W'
#define W32K_TAG_HWND_LIST 'lK3W'
#define W32K_TAG_QUEUE_EVENT 'eK3W'
#define W32K_TAG_ATTACH 'aK3W'
#define W32K_TAG_HOOK 'kK3W'
#define W32K_TAG_RAW_INPUT 'rI3W'
#define W32K_TAG_RAW_DEVICE 'dI3W'
#define W32K_TAG_CLIPBOARD 'bC3W'
#define W32K_TAG_MENU 'nM3W'
#define W32K_TAG_WINDOW_REGION 'gR3W'
#define W32K_TAG_IME_HOTKEY 'hI3W'
#define W32K_TAG_GHOST 'hG3W'
#define W32K_TAG_COMPOSE 'oC3W'

#define W32K_MAX_CLASS_EXTRA 40
#define W32K_MAX_WINDOW_EXTRA 0x10000
#define W32K_MAX_WINDOW_LEVELS 50
#define W32K_MAX_POSTED_MESSAGES 10000
#define W32K_MAX_WINPROC_RECURSION 64
#define W32K_USER_TIMER_MINIMUM 0x0000000AUL
#define W32K_USER_TIMER_TICK 156250
#define W32K_USER_TIMER_MAXIMUM 0x7FFFFFFFUL
#define W32K_SYSTEM_TIMER_FLAG 0x40000000UL
#define W32K_SYSTEM_TIMER_CARET 0xFFFF
#define W32K_SYSTEM_TIMER_TRACK_MOUSE 0xFFFA
/* FIXME: the id Windows gives its window flash timer is not measured */
#define W32K_SYSTEM_TIMER_FLASH 0xFFF9
/* FIXME: the id Windows gives its MNS_AUTODISMISS timer is not measured */
#define W32K_SYSTEM_TIMER_MENU_DISMISS 0xFFF8

#ifndef MAXINTATOM
#define MAXINTATOM 0xC000
#endif
#ifndef INFINITE
#define INFINITE 0xFFFFFFFF
#endif
#ifndef WAIT_FAILED
#define WAIT_FAILED ((DWORD)0xFFFFFFFF)
#endif
#ifndef WM_SYSTIMER
#define WM_SYSTIMER 0x0118
#endif

NTKERNELAPI PVOID NTAPI PsGetProcessSectionBaseAddress(_In_ PEPROCESS Process);
NTKERNELAPI PPEB NTAPI PsGetProcessPeb(_In_ PEPROCESS Process);

#define W32K_FNID_DESKTOP 0x029D
#define W32K_FNID_MESSAGE 0x02A7
/* The number Windows gives the first of the builtin window procedures */
#define W32K_FNID_FIRST 0x029A

#define W32K_DPI_CONTEXT_UNAWARE 0x00006010UL
#define W32K_DPI_CONTEXT_PER_MONITOR_AWARE 0x00000012UL

typedef struct _W32K_DCE W32K_DCE, *PW32K_DCE;
typedef struct _W32K_REDIRECTION W32K_REDIRECTION, *PW32K_REDIRECTION;
typedef struct _W32K_SURFACE W32K_SURFACE, *PW32K_SURFACE;

typedef struct _W32K_CLASS
{
    LIST_ENTRY Link;
    PW32K_PROCESS Owner;
    RTL_ATOM Atom;
    RTL_ATOM NameAtom;
    USHORT Flags;
    ULONG Style;
    LONG ClassExtra;
    LONG WindowExtra;
    ULONG_PTR Instance;
    ULONG_PTR WindowProc;
    LONG ProcIndex;
    ULONG Fnid;
    ULONG_PTR Icon;
    ULONG_PTR IconSmall;
    ULONG_PTR SystemIconSmall;
    ULONG_PTR Cursor;
    ULONG_PTR Background;
    ULONG_PTR MenuNameA;
    ULONG_PTR MenuNameW;
    ULONG_PTR MenuNameUS;
    LONG Windows;
    LIST_ENTRY Views;
    LIST_ENTRY CallProcs;
    PUCHAR Extra;
    PW32K_DCE Dce;
} W32K_CLASS, *PW32K_CLASS;

#define W32K_CLASS_SERVER_PROC 0x0100
/* The process that registered the class is gone */
#define W32K_CLASS_ORPHANED 0x0200

typedef struct _W32K_CLASS_DESKTOP_VIEW
{
    LIST_ENTRY Link;
    PW32K_DESKTOP Desktop;
    PW32K_CLASS_VIEW View;
} W32K_CLASS_DESKTOP_VIEW, *PW32K_CLASS_DESKTOP_VIEW;

#define W32K_GESTURE_COUNT 5
#define W32K_POINTER_NOTIFY_CHANGE 1
#define W32K_POINTER_NOTIFY_RANGE 2

typedef struct _W32K_WINDOW W32K_WINDOW, *PW32K_WINDOW;
typedef struct _W32K_UIPI_FILTER W32K_UIPI_FILTER, *PW32K_UIPI_FILTER;
typedef struct _W32K_QUEUE W32K_QUEUE, *PW32K_QUEUE;

typedef LRESULT (NTAPI *PW32K_SERVER_PROC)(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam,
                                           _In_ LPARAM LParam, _In_ BOOLEAN KernelLParam);

struct _W32K_WINDOW
{
    W32K_USER_OBJECT Header;
    PW32K_THREAD Thread;
    PW32K_DESKTOP Desktop;
    PW32K_CLASS Class;
    LONG WindowExtra;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Owner;
    LIST_ENTRY OwnedWindows;
    LIST_ENTRY OwnerLink;
    LIST_ENTRY Children;
    LIST_ENTRY SiblingLink;
    LIST_ENTRY ThreadLink;
    ULONG Style;
    ULONG ExStyle;
    ULONG Flags;
    ULONG Fnid;
    ULONG_PTR Instance;
    ULONG_PTR WindowProc;
    LONG ProcIndex;
    PW32K_SERVER_PROC ServerProc;
    ULONG_PTR UserData;
    ULONG_PTR Id;
    ULONG_PTR DialogInfo;
    HMENU SystemMenu;
    struct _W32K_MENU *UsedMenu;
    RECT WindowRect;
    RECT ClientRect;
    RECT NormalRect;
    /* Where an arranged window was when it was minimized */
    RECT ArrangedRect;
    POINT MinPosition;
    POINT MaxPosition;
    UNICODE_STRING Text;
    PW32K_WINDOW_VIEW View;
    LIST_ENTRY Properties;
    PW32K_DCE Dce;
    W32K_RGN Update;
    /* What the parent repaints around a CS_PARENTDC child, whose paint DC reaches it */
    W32K_RGN ParentUpdate;
    ULONG PaintFlags;
    HICON Icon;
    HICON SmallIcon;
    HICON SystemSmallIcon;
    PW32K_RGN WindowRegion;
    /* W32K_ARRANGE_*, 0 for a window that is not arranged; a minimized window keeps it */
    UCHAR Arrangement;
    /* WindowRegion, or its absence, comes from the monitor of a maximized window and not from the application */
    BOOLEAN MonitorRegion;
    COLORREF LayeredKey;
    ULONG LayeredFlags;
    BYTE LayeredAlpha;
    /* The compositor blends the picture of UpdateLayeredWindow with the alpha of its pixels */
    BOOLEAN LayeredPixelAlpha;
    BOOLEAN LayeredKeepsPicture;
    ULONG ContextHelpId;
    ULONG DisplayAffinity;
    ULONG FlashFlags;
    UINT FlashCount;
    BOOLEAN FlashShown;
    UCHAR FrameParts;
    PW32K_SCROLL_VIEW Scroll;
    HANDLE InputContext;
    HWND LastActivePopup;
    /* An owner that is gone and is still named as the owner */
    HWND GoneOwner;
    /* The parent of a child whose parent went with another thread; the child waits for its own thread to destroy it */
    HWND GoneParent;
    PW32K_UIPI_FILTER MessageFilter;
    PWSTR BlockReason;
    LIST_ENTRY TooltipDismissLink;
    BOOLEAN TooltipDismiss;
    BOOLEAN NonClientDpiScaling;
    /* The active window is learning that this one replaces it, or HCBT_ACTIVATE runs for it */
    BOOLEAN Activating;
    /* The window is past its last hide and sends WM_DESTROY and WM_NCDESTROY */
    BOOLEAN DestroySent;
    BOOLEAN NcDestroySent;
    /* WM_DESTROY came from the parent's destruction; the window's own thread does the rest */
    BOOLEAN DestroyFollowsParent;
    BOOLEAN OwnerJoined;
    BOOLEAN ParentJoined;
    UCHAR TouchHitTesting;
    UCHAR PointerDeviceNotify;
    LONG PixelFormat;
    USHORT FeedbackConfigured;
    USHORT FeedbackEnabled;
    ULONG TouchFlags;
    ULONG DialogControlDpiBehavior;
    ULONG DpiContext;
    ULONG DpiHosting;
    UCHAR UiState;
    ULONG ConsoleProcessId;
    ULONG ConsoleThreadId;
    UCHAR GestureConfigured;
    UCHAR GestureFlags[W32K_GESTURE_COUNT];
    ULONG BehaviorFlags;
    ULONG Band;
    HWND InheritMonitor;
    PW32K_REDIRECTION Redirection;
    /* The composition attributes the window keeps itself: the accent policy and the dark mode colors */
    ULONG AccentPolicy[4];
    BOOLEAN DarkModeColors;
    ULONG CornerStyle;
    ULONG BackdropType;
    /* The flags an error reporting component registered the window with as its dialog */
    ULONG ErrorReportingDialog;
    HWND ModernAppWindow;
    DWORD AppImeLevel;
    struct _W32K_MAG_CONTEXT *MagContexts;
    LIST_ENTRY VisualIdLink;
    LUID VisualId;
    BOOLEAN HasVisualId;
    ULONG ForcedDpi;
    /* A per-monitor aware window: the DPI it was last told, that of its top-level window for a child */
    ULONG Dpi;
    BOOLEAN DpiChanging;
    HWND CoreWindowHost;
    DWORD CoreWindowRole;
    HWND BridgeChild;
    PVOID EdgyListener;
    DWORD EdgyLocation;
    UCHAR DCompTargets;
    BOOLEAN LayoutUpdating;
    HWND HandwritingTarget;
};

#define W32K_BEHAVIOR_CHILD_NOACTIVATE 0x00000001UL
#define W32K_BEHAVIOR_GDI_SCALED_DPI_MESSAGE 0x00000002UL
#define W32K_BEHAVIOR_DISPLAY_CHANGE_SUPPRESSED 0x00000004UL
#define W32K_BEHAVIOR_RESIZE_OPTIMIZATION 0x00000008UL
#define W32K_BEHAVIOR_RESIZE_LAYOUT_SYNC 0x00000010UL
#define W32K_BEHAVIOR_MOUSE_IN_POINTER 0x00000020UL
#define W32K_BEHAVIOR_SHELL_MANAGEMENT 0x00000040UL
#define W32K_BEHAVIOR_RAW_MOUSE 0x00000080UL
#define W32K_BEHAVIOR_DPI_CHANGES_DEFERRED 0x00000100UL
#define W32K_BEHAVIOR_MODERN_KEYBOARD_INTERCEPT 0x00000200UL
#define W32K_BEHAVIOR_MESSAGE_BOX 0x00000400UL
#define W32K_BEHAVIOR_IMMERSIVE_OWNER_DISABLED 0x00000800UL
#define W32K_BEHAVIOR_MIRROR_RENDERING 0x00001000UL
#define W32K_BEHAVIOR_OVERLAY 0x00002000UL
#define W32K_BEHAVIOR_CUSTOM_DOCK_TARGETS 0x00004000UL

/* FrameParts: what the frame held when the client area was last computed */
#define W32K_FRAME_MENU 0x01
#define W32K_FRAME_VSCROLL 0x02
#define W32K_FRAME_HSCROLL 0x04
#define W32K_FRAME_PARTS (W32K_FRAME_MENU | W32K_FRAME_VSCROLL | W32K_FRAME_HSCROLL)
/* The window answered WM_CREATE: from then on a change of the parts is reported */
#define W32K_FRAME_REPORTED 0x80

#define W32K_WINDOW_KERNEL_DESTROYED 0x00010000UL
#define W32K_WINDOW_NCCREATED 0x00020000UL
#define W32K_WINDOW_DESKTOP_REFERENCED 0x00040000UL
#define W32K_WINDOW_NEED_SIZE 0x00080000UL
#define W32K_WINDOW_NCACTIVATED 0x00100000UL
#define W32K_WINDOW_RESTORE_MAX 0x00200000UL
#define W32K_WINDOW_HIDDEN_OWNED_POPUP 0x00400000UL
#define W32K_WINDOW_LAYERED_INFO 0x00800000UL
#define W32K_WINDOW_HAS_IME_WINDOW 0x01000000UL
#define W32K_WINDOW_CHILD_DPI_MESSAGE 0x02000000UL
#define W32K_WINDOW_TOUCHPAD_CAPABLE 0x04000000UL
#define W32K_WINDOW_INTERCEPT 0x08000000UL
#define W32K_WINDOW_CLOAKED_NOTIFY 0x10000000UL
#define W32K_WINDOW_PAINT_HID_CARET 0x20000000UL
#define W32K_WINDOW_LAYERED_DRAWN 0x40000000UL
#define W32K_WINDOW_CLOAKED 0x80000000UL


/* Not in the SDK: sent at the end of a move or size loop, wParam TRUE unless the window is minimized */
#define W32K_WM_SETVISIBLE 0x0009

/* Not in the SDK: the taskbar sends it to show the system menu of a window of another process */
#define TPM_SYSTEM_MENU 0x00000200

/* Not in the SDK: the object drag messages of DragObject, values from Wine's winuser.rh */
#define W32K_WM_DROPOBJECT 0x022A
#define W32K_WM_QUERYDROPOBJECT 0x022B
#define W32K_WM_DRAGLOOP 0x022D
#define W32K_WM_DRAGSELECT 0x022E
#define W32K_WM_DRAGMOVE 0x022F

/* Wine's WM_IME_INTERNAL, which its imm32 handles in the default IME window */
#define W32K_WM_IME_INTERNAL 0x0287
#define W32K_IME_INTERNAL_UPDATE_UI 0x06
#define W32K_IME_INTERNAL_ACTIVATE 0x17
#define W32K_IME_INTERNAL_DEACTIVATE 0x18
#define W32K_IME_INTERNAL_HKL_ACTIVATE 0x19
#define W32K_IME_INTERNAL_HKL_DEACTIVATE 0x20

/* DCX_USESTYLE is not in the SDK: GetDC and GetWindowDC take the clipping flags from the window style */
#define W32K_DCX_USESTYLE 0x00010000UL

#define W32K_SWP_NOCLIENTSIZE 0x0800
#define W32K_SWP_NOCLIENTMOVE 0x1000
#define W32K_SWP_STATECHANGED 0x8000

typedef struct _W32K_PROPERTY
{
    LIST_ENTRY Link;
    RTL_ATOM Atom;
    BOOLEAN AtomOwned;
    /* Shared by the theme code and the compositor: found by its name only, never listed */
    BOOLEAN Private;
    HANDLE Data;
} W32K_PROPERTY, *PW32K_PROPERTY;

typedef struct _W32K_POSTED_MESSAGE
{
    LIST_ENTRY Link;
    MSG Message;
    LPARAM ExtraInfo;
    PUCHAR DdeData;
    ULONG DdeSize;
    BOOLEAN DdePacked;
    BOOLEAN Busy;
    BOOLEAN Dropped;
} W32K_POSTED_MESSAGE, *PW32K_POSTED_MESSAGE;

/* Input that the target thread of a delegation sees first, and what it passed on to the window */
typedef enum _W32K_DELEGATED_STATE
{
    W32kInputOwn,
    W32kInputDelegated,
    W32kInputPassed
} W32K_DELEGATED_STATE;

typedef struct _W32K_INPUT_MESSAGE
{
    LIST_ENTRY Link;
    PW32K_THREAD Thread;
    MSG Message;
    LPARAM ExtraInfo;
    WCHAR Packet;
    /* The left or right key behind VK_SHIFT, VK_CONTROL or VK_MENU, else 0 */
    UCHAR SpecificKey;
    W32K_KEY_CHANGE KeyChange;
    ULONG WakeBit;
    BOOLEAN Translated;
    BOOLEAN Busy;
    BOOLEAN Dead;
    /* Hooks and windows that look at this mouse message now; what they retrieve meanwhile starts with it again */
    ULONG Viewers;
    BOOLEAN ModeEnds;
    /* One side of a modifier went up while the other one is held: only the key state tells of it */
    BOOLEAN Silent;
    BOOLEAN WithoutFocus;
    /* Posted to the window of an input sink: no hit test, activation or cursor message goes with it */
    BOOLEAN ToSink;
    /* Mouse input while a button is held: its window is the one with the capture or below the pointer when it is read */
    BOOLEAN Held;
    W32K_DELEGATED_STATE Delegated;
    /* What the window said of a translated mouse message, and the message before the translation */
    LONG HitTest;
    UINT RawMessage;
    PVOID RawInput;
    INPUT_MESSAGE_SOURCE Source;
} W32K_INPUT_MESSAGE, *PW32K_INPUT_MESSAGE;

#define W32K_POINTER_MOUSE_ID 1

/* The mouse message that a pointer frame of the mouse stands for */
typedef struct _W32K_MOUSE_FRAME
{
    UINT Message;
    WPARAM WParam;
    POINT Point;
    DWORD Time;
    LPARAM ExtraInfo;
    INPUT_MESSAGE_SOURCE Source;
    FLOAT Transform[16];
} W32K_MOUSE_FRAME;

typedef enum _W32K_SENT_KIND
{
    W32kSentSync,
    W32kSentNotify,
    W32kSentCallback,
    W32kSentWinEvent
} W32K_SENT_KIND;

typedef struct _W32K_WIN_EVENT_RECORD
{
    DWORD Event;
    HWND Window;
    LONG ObjectId;
    LONG ChildId;
    DWORD ThreadId;
    DWORD Time;
} W32K_WIN_EVENT_RECORD, *PW32K_WIN_EVENT_RECORD;

typedef enum _W32K_SENT_STATE
{
    W32kSentQueued,
    W32kSentReceiving,
    W32kSentReplied
} W32K_SENT_STATE;

typedef struct _W32K_SENT_MESSAGE
{
    LIST_ENTRY Link;
    LIST_ENTRY SenderLink;
    LIST_ENTRY ResultLink;
    LONG References;
    W32K_SENT_KIND Kind;
    W32K_SENT_STATE State;
    PW32K_QUEUE Sender;
    PW32K_QUEUE Receiver;
    PETHREAD SenderThread;
    HWND Window;
    UINT Message;
    WPARAM WParam;
    LPARAM LParam;
    BOOLEAN Ansi;
    BOOLEAN Replied;
    LRESULT Result;
    ULONG_PTR Callback;
    ULONG_PTR CallbackData;
    PVOID Copy;
    SIZE_T CopySize;
    PVOID Hook;
    /* No message: the window takes the DPI of its monitor when its turn in the queue comes */
    BOOLEAN FollowDpi;
    INPUT_MESSAGE_SOURCE SenderSource;
    KEVENT Done;
} W32K_SENT_MESSAGE, *PW32K_SENT_MESSAGE;

#define W32K_INLINE_COPYDATA 2048

/* The kernel form of CB_GETLBTEXT and LB_GETTEXT sent to another process: the item text, or its data without strings */
typedef struct _W32K_MESSAGE_DATA
{
    SIZE_T Size;
    BOOLEAN Strings;
    ULONG_PTR Data[ANYSIZE_ARRAY];
} W32K_MESSAGE_DATA, *PW32K_MESSAGE_DATA;

typedef struct _W32K_TIMER
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    HWND Window;
    UINT_PTR Id;
    UINT Message;
    ULONG Rate;
    ULONG_PTR Proc;
    ULONGLONG Due;
} W32K_TIMER, *PW32K_TIMER;

typedef BOOLEAN (*PW32K_LOOP_IS_OVER)(_In_ PVOID Context);

/* The menu being tracked by a thread: EndMenu ends the menu of the calling thread */
typedef struct _W32K_MENU_STATE
{
    HWND TopPopup;
    HMENU TopPopupMenu;
    BOOLEAN Exit;
    BOOLEAN SysKey;
    BOOLEAN F10Key;
    BOOLEAN Popup;
    BOOLEAN SystemMenu;
    /* The mouse makes the selections now, as WM_MENUSELECT says */
    BOOLEAN ByMouse;
    /* The innermost menu loop, on the stack of the thread */
    struct _W32K_MENU_TRACKER *Tracker;
} W32K_MENU_STATE, *PW32K_MENU_STATE;

/* The scroll bar the thread tracks with the mouse */
typedef struct _W32K_SCROLL_TRACK
{
    W32K_SCROLL_TRACKING_INFO Info;
    BOOLEAN MovingThumb;
    BOOLEAN TimerRunning;
    POINT PreviousPoint;
    INT TrackThumbPosition;
    INT LastClickPosition;
    INT LastMousePosition;
} W32K_SCROLL_TRACK, *PW32K_SCROLL_TRACK;

struct _W32K_QUEUE
{
    PW32K_THREAD Thread;
    PW32K_INPUT_QUEUE Input;
    PKEVENT Event;
    HANDLE EventHandle;
    LIST_ENTRY Posted;
    ULONG PostedCount;
    LIST_ENTRY Sent;
    /* Queued out-of-context WinEvents; they show as QS_SENDMESSAGE until a peek passes them over */
    LIST_ENTRY WinEvents;
    LIST_ENTRY Receiving;
    /* The clipboard viewer to which this thread is sending WM_DRAWCLIPBOARD */
    HWND DrawingViewer;
    LIST_ENTRY Outstanding;
    LIST_ENTRY Results;
    LIST_ENTRY Timers;
    LIST_ENTRY Windows;
    LIST_ENTRY Events;
    ULONG WakeBits;
    ULONG ChangedBits;
    ULONG WakeMask;
    ULONG ChangedMask;
    ULONG Arrivals;
    BOOLEAN QuitPosted;
    BOOLEAN QuitTaken;
    BOOLEAN Exiting;
    /* One activation of the thread may take the foreground */
    BOOLEAN ForegroundRight;
    BOOLEAN WindowsPublished;
    INT QuitCode;
    ULONG PaintCount;
    ULONG_PTR NextTimerId;
    LONG RecursionCount;
    DWORD MessageTime;
    DWORD MessagePos;
    LPARAM MessageExtra;
    /* The frame of the last pointer message that the thread retrieved */
    LPARAM PointerFrameId;
    INPUT_MESSAGE_SOURCE MessageSource;
    INPUT_MESSAGE_SOURCE SendMessageSource;
    WCHAR PacketChar;
    ULONG AltNumpadValue;
    UCHAR AltNumpadDigits;
    BOOLEAN AltNumpadAnsi;
    MSG LastClick;
    struct _W32K_HOOK *CurrentHook;
    const VOID *CurrentHookData;
    ULONG CurrentHookSize;
    PVOID CurrentRawInput;
    W32K_MENU_STATE MenuState;
    TRACKMOUSEEVENT Tracking;
    HWND LeftWindow;
    DWORD LeftFlags;
    POINT TrackPosition;
    HWND LastMouseWindow;
    LONG LastMouseHitTest;
    POINT LastMousePosition;
    W32K_SCROLL_TRACK ScrollTrack;
    LIST_ENTRY InputContexts;
    HANDLE DefaultInputContext;
    BOOLEAN DefaultInputContextTried;
    HWND ImeWindow;
    ULONG ImeWindowCount;
    BOOLEAN ImeDisabled;
    BOOLEAN MouseInPointer;
    BOOLEAN TouchpadCapable;
    BOOLEAN MaxTouchpadSensitivity;
    HANDLE CompletionPort;
    HANDLE CompletionPortClient;
    PVOID CompletionObject;
    LIST_ENTRY CompletionWindows;
    LIST_ENTRY DispatchNotifications;
    ULONG StateFlags;
    ULONG SystemThreadFlags;
    ULONG LastReadTime;
    ULONG MessagePumpHooks;
    ULONG QueueMergeSetting;
    ULONG TsfEventState;
    BOOLEAN WaitForQueueAttach;
    LONG CursorLevel;
    BOOLEAN InputBlocked;
    BOOLEAN IamAccess;
};

#define W32K_QS_EVENT 0x2000UL
#define W32K_QS_INPUT_MESSAGES (QS_KEY | QS_MOUSEMOVE | QS_MOUSEBUTTON | QS_RAWINPUT | QS_POINTER)
/* IsHungAppWindow: a thread that has not read its queue for 5 seconds and is not waiting for input is hung */
#define W32K_HUNG_APP_TIMEOUT 5000

/* The smallest window rectangle of a caption, as the system asks for it */
#define W32K_WM_KLUDGEMINRECT 0x8B
#define W32K_WM_COPYGLOBALDATA 0x49

typedef enum _W32K_QUEUE_EVENT_TYPE
{
    W32kQueueEventDeactivate,
    W32kQueueEventActivate,
    W32kQueueEventShowWindow,
    W32kQueueEventDestroyImeWindow,
    W32kQueueEventDestroyWindow,
    W32kQueueEventActivateShown,
    W32kQueueEventSetWindowPos,
    W32kQueueEventUpdateFrame,
    W32kQueueEventArrange,
    W32kQueueEventFollowDisplay,
    W32kQueueEventReturnToDisplay
} W32K_QUEUE_EVENT_TYPE;

/* How much the caption, the menu bar and the sizing border grew when their metrics changed */
typedef struct _W32K_FRAME_CHANGE
{
    INT Caption;
    INT Menu;
    INT Border;
} W32K_FRAME_CHANGE, *PW32K_FRAME_CHANGE;

typedef struct _W32K_QUEUE_EVENT
{
    LIST_ENTRY Link;
    W32K_QUEUE_EVENT_TYPE Type;
    HWND Window;
    DWORD OtherThreadId;
    INT ShowCommand;
    UINT ArrangeKey;
    POINT Distance;
    WINDOWPOS Position;
    W32K_FRAME_CHANGE Frame;
} W32K_QUEUE_EVENT, *PW32K_QUEUE_EVENT;

typedef struct _W32K_FULL_DESKTOP
{
    PW32K_WINDOW DesktopWindow;
    PW32K_WINDOW MessageWindow;
    PW32K_WINDOW PointerTargets[4];
    BOOLEAN PointerTargetObserve[4];
    /* The window that had the foreground when the input left the desktop */
    HWND LeftForeground;
    /* The number of the last input sent while the desktop was shown */
    ULONGLONG InputSerial;
    /* The windows have not heard of a display change that came while the input was elsewhere */
    BOOLEAN DisplayChangePending;
    ULONG ChangedBitsPerPixel;
    ULONG ChangedWidth;
    ULONG ChangedHeight;
} W32K_FULL_DESKTOP, *PW32K_FULL_DESKTOP;

typedef struct _W32K_CLIENT_PFNS
{
    BOOLEAN Initialized;
    ULONG_PTR User32;
    ULONG_PTR ProcsA[W32kProcCount];
    ULONG_PTR ProcsW[W32kProcCount];
    ULONG_PTR Workers[W32K_CLIENT_WORKER_COUNT];
} W32K_CLIENT_PFNS, *PW32K_CLIENT_PFNS;

/* The input idle event of a process, shared with the WaitForInputIdle waiters that reference it */
typedef struct _W32K_PROCESS_IDLE
{
    LONG References;
    KEVENT Event;
    LIST_ENTRY PendingLink;
    PEPROCESS PendingProcess;
} W32K_PROCESS_IDLE, *PW32K_PROCESS_IDLE;

/* A window procedure of the process that a handle stands for */
typedef struct _W32K_PROC_ENTRY
{
    ULONG_PTR Proc;
    BOOLEAN Ansi;
} W32K_PROC_ENTRY, *PW32K_PROC_ENTRY;

typedef struct _W32K_FULL_PROCESS
{
    PW32K_PROCESS Process;
    LIST_ENTRY Link;
    LIST_ENTRY Classes;
    BOOLEAN BuiltinsRegistered;
    BOOLEAN WindowsPrepared;
    BOOLEAN CursorSet;
    W32K_CLIENT_PFNS Pfns;
    LIST_ENTRY RawInputLink;
    PRAWINPUTDEVICE RawInputDevices;
    ULONG RawInputCount;
    LIST_ENTRY ClipboardCache;
    LIST_ENTRY ClipboardStale;
    ULONG DefaultLayout;
    PW32K_PROCESS_IDLE Idle;
    BOOLEAN GuiImage;
    BOOLEAN StartedUp;
    ULONG StartupFlags;
    USHORT StartupShow;
    BOOLEAN StartupCaptured;
    POINT StartupPosition;
    SIZE StartupSize;
    ULONG DpiContext;
    BOOLEAN ImeDisabled;
    BOOLEAN MouseInPointerSet;
    BOOLEAN MouseInPointer;
    BOOLEAN GhostingDisabled;
    ULONG IntegrityLevel;
    PW32K_UIPI_FILTER MessageFilter;
    ORIENTATION_PREFERENCE OrientationPreference;
    BOOLEAN RestrictionExempt;
    struct _W32K_TOUCH_INJECTION *TouchInjection;
    struct _W32K_SYNTHETIC_POINTER *SyntheticPointers;
    ULONG_PTR SyntheticPointerSerial;
    ULONG WheelRouting;
    ULONG InteractionFlags;
    ULONG ApiHookGeneration;
    BOOLEAN ApiHookLoaded;
    BOOLEAN ApiHookLoading;
    BOOLEAN MmcssEnabled;
    BOOLEAN WindowFilteringDisabled;
    BOOLEAN UIAccessZorder;
    BOOLEAN MouseInPointerAutoPromote;
    BOOLEAN MouseInPointerPromote;
    BOOLEAN NumpadTranslationForced;
    ULONG LpkEntryPoints;
    PW32K_PROC_ENTRY ClientProcs;
    ULONG ClientProcCount;
    ULONG ClientProcCapacity;
} W32K_FULL_PROCESS, *PW32K_FULL_PROCESS;

/* An entry of the property list user32 reads through NtUserBuildPropList */
typedef struct _W32K_PROPERTY_LIST_ENTRY
{
    UINT64 Data;
    ATOM Atom;
    BOOLEAN String;
} W32K_PROPERTY_LIST_ENTRY, *PW32K_PROPERTY_LIST_ENTRY;

/* NtUserQueryWindow information classes, as user32 asks them */
#define W32K_WINDOW_PROCESS 0
#define W32K_WINDOW_PROCESS2 1
#define W32K_WINDOW_THREAD 2
#define W32K_WINDOW_ACTIVE_WINDOW 3
#define W32K_WINDOW_FOCUS_WINDOW 4
#define W32K_WINDOW_IS_HUNG 5
#define W32K_WINDOW_CLIENT_BASE 6
#define W32K_WINDOW_IS_FOREGROUND_THREAD 7
#define W32K_WINDOW_DEFAULT_IME_WINDOW 8
#define W32K_WINDOW_DEFAULT_INPUT_CONTEXT 9

typedef struct _W32K_RAW_INPUT
{
    W32K_USER_OBJECT Header;
    RAWINPUTHEADER Head;
    /* A HID input carries its reports past the end of the union */
    union
    {
        RAWKEYBOARD Keyboard;
        RAWMOUSE Mouse;
        RAWHID Hid;
    } Data;
} W32K_RAW_INPUT, *PW32K_RAW_INPUT;

#define W32K_RAW_USAGE_PAGE_GENERIC 0x01
#define W32K_RAW_USAGE_MOUSE 0x02
#define W32K_RAW_USAGE_KEYBOARD 0x06

C_ASSERT(W32kUserWindow == W32K_USER_TYPE_WINDOW);
C_ASSERT(W32kUserMenu == W32K_USER_TYPE_MENU);

VOID W32kFreeWindowHotKeys(_In_ PW32K_WINDOW Window);
LRESULT W32kSetWindowHotKeyLocked(_In_ PW32K_WINDOW Window, _In_ WPARAM WParam);
LRESULT W32kGetWindowHotKeyLocked(_In_ PW32K_WINDOW Window);
PW32K_WINDOW W32kFindLogonNotifyWindow(VOID);
BOOLEAN W32kIsLogonProcess(_In_ PEPROCESS Process);
BOOLEAN W32kDispatchHotKeyLocked(_In_ UCHAR VirtualKey, _In_ UINT Modifiers, _In_ BOOLEAN Repeat);
VOID W32kModifierHotKeyLocked(_In_ UCHAR VirtualKey, _In_ UINT Modifiers, _In_ UINT Remaining, _In_ BOOLEAN Up);
NTSTATUS W32kInitializeGdiObjects(VOID);
NTSTATUS W32kInitializeDcs(VOID);
NTSTATUS W32kFontInitialize(VOID);
VOID NTAPI W32kFontSmoothingChanged(_In_ ULONG Smoothing, _In_ ULONG Type, _In_ ULONG Orientation, _In_ ULONG Contrast);
VOID NTAPI W32kKeyboardLayoutChanged(_In_ PW32K_THREAD W32Thread, _In_ HKL Layout, _In_ BOOLEAN Activated, _In_ BOOLEAN TellShell);
VOID NTAPI W32kKeyboardLayoutLeaving(_In_ PW32K_THREAD W32Thread, _In_opt_ HKL Layout);
VOID NTAPI W32kWallpaperChanged(_In_ const W32K_WALLPAPER_SETTINGS *Settings, _In_ BOOLEAN Load, _In_ UINT Flags);
BOOL W32kPaintWallpaperLocked(_In_ HDC Dc);
VOID W32kKeepBootScreenWallpaper(VOID);
BOOLEAN W32kBootScreenShown(VOID);
VOID W32kReleaseBootDisplay(VOID);
VOID W32kReleaseBootDisplayToWindow(_In_ PW32K_WINDOW Window);
BOOL translate_charset_info(_In_ DWORD *Source, _Out_ CHARSETINFO *Charset, _In_ DWORD Flags);
NTSYSAPI extern USHORT NlsAnsiCodePage;
BOOL W32kFillDcBackground(_In_ HDC Handle, _In_opt_ const RECT *Device, _In_ ULONG_PTR Background);
VOID W32kUmfdThreadExit(_In_ PETHREAD Thread);
NTSTATUS W32kCreateSystemColorObjects(VOID);
VOID NTAPI W32kUpdateSystemColorObjects(_In_reads_(Count) const COLORREF *Colors, _In_reads_(Count) const COLORREF *LightColors, _In_ ULONG Count);
HBRUSH W32kGetGrayBrush(VOID);
VOID W32kGdiProcessExit(_In_ PW32K_PROCESS W32Process);
VOID W32kFreeThreadHotKeys(_In_ PW32K_THREAD W32Thread);

PRTL_ATOM_TABLE *W32kUserAtomTableOf(VOID);
#define W32kUserAtomTable (*W32kUserAtomTableOf())
LIST_ENTRY *W32kSystemClassesOf(VOID);
#define W32kSystemClasses (*W32kSystemClassesOf())

FORCEINLINE
PW32K_QUEUE
W32kThreadQueue(
    _In_ PW32K_THREAD W32Thread)
{
    return W32Thread->FullState;
}

FORCEINLINE
PW32K_FULL_PROCESS
W32kFullProcess(
    _In_ PW32K_PROCESS W32Process)
{
    return W32Process->FullState;
}

FORCEINLINE
PW32K_FULL_DESKTOP
W32kFullDesktop(
    _In_ PW32K_DESKTOP Desktop)
{
    return Desktop->FullState;
}

VOID
W32kClientAreaRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect);

FORCEINLINE
VOID
W32kOffsetRect(
    _Inout_ PRECT Rect,
    _In_ LONG Dx,
    _In_ LONG Dy)
{
    Rect->left = (LONG)((ULONG)Rect->left + (ULONG)Dx);
    Rect->right = (LONG)((ULONG)Rect->right + (ULONG)Dx);
    Rect->top = (LONG)((ULONG)Rect->top + (ULONG)Dy);
    Rect->bottom = (LONG)((ULONG)Rect->bottom + (ULONG)Dy);
}

FORCEINLINE
HWND
W32kWindowHandle(
    _In_opt_ PW32K_WINDOW Window)
{
    return Window != NULL ? (HWND)Window->Header.Handle : NULL;
}

/* wmcore.c */
ULONG W32kGetTickCount(VOID);
DWORD W32kGetMessagePos(VOID);
VOID W32kPublishMessageState(_In_ PW32K_QUEUE Queue);
NTSTATUS W32kEnsureThreadState(_In_ PW32K_THREAD W32Thread);
NTSTATUS W32kCopyUnicodeStringFromUser(_Out_ PUNICODE_STRING Captured, _In_opt_ PUNICODE_STRING UserString, _In_ BOOLEAN AllowAtom);
VOID W32kFreeCapturedString(_Inout_ PUNICODE_STRING Captured);
VOID W32kPublishThreadWindows(_In_ PW32K_THREAD W32Thread);

/* class.c */
NTSTATUS W32kInitializeClasses(VOID);
PW32K_CLASS W32kFindSystemClass(_In_ RTL_ATOM Atom);
PW32K_CLASS W32kFindClassByName(_In_ PW32K_PROCESS W32Process, _In_ PUNICODE_STRING Name, _In_ ULONG_PTR Instance);
PW32K_CLASS W32kFindClass(_In_ PW32K_PROCESS W32Process, _In_ RTL_ATOM Atom, _In_ ULONG_PTR Instance);
NTSTATUS W32kLookupClassAtom(_In_ PUNICODE_STRING Name, _Out_ PRTL_ATOM Atom);
PW32K_CLASS_VIEW W32kGetClassView(_Inout_ PW32K_CLASS Class, _In_ PW32K_DESKTOP Desktop);
VOID W32kDestroyProcessClasses(_Inout_ PW32K_PROCESS W32Process);
VOID W32kReleaseWindowClass(_Inout_ PW32K_CLASS Class);
ULONG W32kCopyAtomNameToUser(_In_ RTL_ATOM Atom, _Out_writes_(MaxCount) PWSTR UserBuffer, _In_ ULONG MaxCount);
VOID W32kReleaseDesktopClassViews(_In_ PW32K_DESKTOP Desktop);
NTSTATUS W32kEnsureBuiltinClasses(_In_ PW32K_THREAD W32Thread);
VOID W32kPrepareFirstWindow(_In_ PW32K_THREAD W32Thread);
NTSTATUS W32kRegisterSystemClass(_In_ PCWSTR Name, _In_ ULONG Style, _In_ LONG ProcIndex, _In_ ULONG Fnid, _In_ ULONG_PTR Background);

/* cursor.c */
struct _W32K_CURSOR;
NTSTATUS W32kInitializeCursors(VOID);
BOOLEAN W32kAdoptSystemCursor(_Inout_ struct _W32K_CURSOR *Cursor);
VOID W32kForgetSharedImage(_Inout_ struct _W32K_CURSOR *Cursor);
BOOL W32kReplaceSystemCursor(_Inout_ struct _W32K_CURSOR *System, _In_ HCURSOR SourceHandle);
BOOLEAN W32kGetCursorImage(_In_ PVOID Cursor, _In_ UINT Step, _Out_ PW32K_CURSOR_FRAME Image, _Out_ PULONG Delay, _Out_ PUINT Steps);
PVOID W32kCursorForDpi(_In_opt_ PVOID Cursor, _In_ UINT Dpi);

/* apihook.c */
BOOLEAN W32kLoadUserApiHook(_In_ PW32K_THREAD W32Thread);
VOID W32kApiHookProcessExit(_In_ PW32K_PROCESS W32Process);

/* screenptr.c */
VOID W32kRefreshScreenPointer(_In_ BOOLEAN ShapeChanged);
VOID NTAPI W32kScreenPointerMoved(_In_ BOOLEAN DisplayChanged);
VOID W32kStepScreenPointer(VOID);
PKTIMER W32kScreenPointerTimer(VOID);
VOID W32kSetPointerComposed(_In_ BOOLEAN Composed);
BOOLEAN W32kIsPointerComposed(VOID);
VOID W32kFlipWindowChanged(_In_ PW32K_WINDOW Window);
VOID W32kFlipDisplayChanged(VOID);
VOID W32kCompositionForegroundChanged(VOID);
VOID W32kSetSoftwarePointer(_In_ BOOLEAN Software);
BOOLEAN W32kAnnounceSoftwarePointer(VOID);
VOID W32kGetComposedPointer(_Out_ PHANDLE Cursor, _Out_ PULONG Step);

/* syscursor.c */
VOID W32kLoadSystemCursors(VOID);
VOID W32kLoadSystemIcons(VOID);
HICON W32kSystemWindowIcon(VOID);
VOID NTAPI W32kCursorSchemeChanged(_In_ BOOLEAN DefaultUser);
VOID NTAPI W32kImeHotKeysChanged(_In_ BOOLEAN DefaultUser);

/* departed.c */
VOID W32kForgetDepartedWindow(_In_ PW32K_WINDOW Window);
BOOLEAN W32kGetDepartedRect(_In_ PW32K_WINDOW Window, _Out_ PRECT Rect);
VOID W32kPlaceDepartedWindow(_In_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
VOID W32kFollowDisplay(_Inout_ PW32K_WINDOW Window, _In_ POINT Distance);
VOID W32kReturnToDisplay(_Inout_ PW32K_WINDOW Window);
VOID W32kMoveWindowsWithDisplays(_In_ PW32K_DESKTOP Desktop, _In_opt_ const W32K_OLD_MONITORS *Old);

/* dpi.c */
ULONG W32kThreadDpiContext(_In_ PW32K_THREAD W32Thread);
ULONG W32kThreadDpiHosting(VOID);
BOOLEAN W32kCurrentThreadDpiUnaware(VOID);
ULONG W32kWindowDpiContext(_In_opt_ PW32K_WINDOW Window);
ULONG W32kWindowDpiLocked(_In_ PW32K_WINDOW Window);
VOID W32kInheritWindowDpi(_Inout_ PW32K_WINDOW Window);
VOID W32kFollowMonitorDpi(_Inout_ PW32K_WINDOW Window);
VOID W32kFollowRestoredDpi(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kSameDpiAwareness(_In_ PW32K_WINDOW Window, _In_ PW32K_WINDOW Other);

/* window.c */
NTSTATUS W32kInitializeWindows(VOID);
VOID W32kInitializeWindowPositions(VOID);
BOOLEAN NTAPI W32kGetDcEnumClip(_In_ HDC Handle, _Out_ PPOINT Origin, _Out_ PRECT Clip);
BOOLEAN W32kIsDc(_In_opt_ HDC Handle);
NTSTATUS NTAPI W32kDcPdev(_In_ HDC Handle, _Outptr_ PVOID *Pdev);
PW32K_WINDOW W32kValidateWindow(_In_opt_ HWND Handle);
NTSTATUS W32kCreateDesktopWindows(_Inout_ PW32K_DESKTOP Desktop);
VOID W32kDestroyDesktopWindows(_Inout_ PW32K_DESKTOP Desktop);
VOID W32kDestroyThreadWindows(_Inout_ PW32K_THREAD W32Thread);
BOOLEAN NTAPI W32kThreadHoldsDesktop(_In_ PW32K_THREAD W32Thread);
VOID NTAPI W32kThreadDesktopChanged(_In_ PW32K_THREAD W32Thread);
VOID NTAPI W32kInputDesktopSwitched(_In_ PW32K_DESKTOP Desktop);
VOID NTAPI W32kCompositionTargetChanged(_In_opt_ HWND TopLevel);
VOID NTAPI W32kCompositionContentTaken(VOID);
VOID NTAPI W32kDesktopScaleChanged(_In_ PW32K_DESKTOP Desktop, _In_ ULONG BitsPerPixel);
VOID NTAPI W32kDesktopDisplayChanged(_In_ PW32K_DESKTOP Desktop, _In_ ULONG BitsPerPixel, _In_ BOOLEAN DepthChanged, _In_ ULONG Width, _In_ ULONG Height, _In_opt_ const W32K_OLD_MONITORS *Old);
VOID W32kCompositionDisplayChanged(VOID);
VOID W32kSetWindowOwner(_Inout_ PW32K_WINDOW Window, _In_opt_ PW32K_WINDOW Owner);
BOOLEAN W32kDestroyWindow(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kDestroyWindowUnlessHooked(_Inout_ PW32K_WINDOW Window);
VOID W32kUpdateWindowView(_In_ PW32K_WINDOW Window);
VOID W32kLinkWindow(_Inout_ PW32K_WINDOW Window, _In_ PW32K_WINDOW Parent, _In_opt_ HWND InsertAfter);
PLIST_ENTRY W32kTopPlace(_In_ PW32K_WINDOW Window, _In_ PW32K_WINDOW Parent, _In_ PLIST_ENTRY Entry);
VOID W32kLinkWindowAbove(_Inout_ PW32K_WINDOW Window, _In_ PW32K_WINDOW Sibling);
PW32K_WINDOW W32kGetDesktopWindow(_In_ PW32K_DESKTOP Desktop);
HWND NTAPI W32kTopLevelWindow(_In_ HWND Handle);
BOOLEAN NTAPI W32kWindowScreenRect(_In_ HWND Handle, _Out_ PRECT Rect);
NTSTATUS NTAPI W32kWindowPresentState(_In_ HWND Handle);
VOID NTAPI W32kRefreshCompositionFrame(VOID);
BOOLEAN NTAPI W32kGpuOutputPresent(_Inout_ HWND *Window, _In_ const RECT *Source, _In_ const RECT *Destination, _Out_ PULONG VidPnSourceId);
BOOLEAN W32kIsChildOf(_In_ PW32K_WINDOW Window, _In_ PW32K_WINDOW Parent);
LRESULT NTAPI W32kDesktopServerProc(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN KernelLParam);
LRESULT NTAPI W32kMessageServerProc(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN KernelLParam);
BOOLEAN W32kSetWindowText(_Inout_ PW32K_WINDOW Window, _In_opt_ PCUNICODE_STRING Text);

/* winpos.c */
BOOLEAN W32kSetWindowPos(_Inout_ PW32K_WINDOW Window, _In_opt_ HWND InsertAfter, _In_ INT X, _In_ INT Y, _In_ INT Width, _In_ INT Height, _In_ UINT Flags);
VOID W32kSendToBottom(_In_ PW32K_WINDOW Window);
BOOLEAN W32kPostWindowPosEvent(_In_ PW32K_WINDOW Window, _In_ const WINDOWPOS *Position);
VOID W32kPostFrameChange(_In_ PW32K_WINDOW Window, _In_ const W32K_FRAME_CHANGE *Change);
VOID W32kUpdateWindowFrame(_Inout_ PW32K_WINDOW Window, _In_ const W32K_FRAME_CHANGE *Change);
VOID NTAPI W32kFrameMetricsChanged(_In_ PW32K_DESKTOP Desktop, _In_ INT Caption, _In_ INT Menu, _In_ INT Border);
BOOLEAN W32kShowWindow(_Inout_ PW32K_WINDOW Window, _In_ INT Command);
HWND W32kSetParentLocked(_Inout_ PW32K_WINDOW Window, _In_opt_ HWND ParentHandle);
VOID W32kFlashTimerExpired(_Inout_ PW32K_WINDOW Window);
VOID W32kStopFlashOnForeground(_Inout_ PW32K_WINDOW Window);
VOID W32kFlashTaskButton(_Inout_ PW32K_WINDOW Window);
PW32K_PROCESS_IDLE W32kReferencePendingIdle(_In_ PEPROCESS Process);
VOID W32kReleasePendingIdle(_In_ PW32K_PROCESS_IDLE Idle);
BOOLEAN W32kIsThreadHung(_In_ PW32K_THREAD W32Thread);
VOID NTAPI W32kKeyboardIndicatorsChanged(_In_ USHORT Indicators);
MINMAXINFO W32kGetMinMaxInfo(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kRestoreDraggedWindow(_Inout_ PW32K_WINDOW Window, _In_ POINT Grip, _In_ POINT Point);
UINT W32kMinMaximize(_Inout_ PW32K_WINDOW Window, _In_ UINT Command, _Out_ PRECT Rect);
VOID W32kRefitMaximizedWindow(_Inout_ PW32K_WINDOW Window, _In_ UINT Flags);
BOOLEAN W32kPostDisplayEvent(_In_ PW32K_WINDOW Window, _In_ BOOLEAN Return, _In_ POINT Distance);
BOOLEAN W32kIsTopLevelPlacement(_In_ PW32K_WINDOW Window);
VOID W32kGetWindowPlacementLocked(_Inout_ PW32K_WINDOW Window, _Out_ PWINDOWPLACEMENT Placement);
VOID W32kGetWindowParentRect(_In_ PW32K_WINDOW Window, _Out_ PRECT Rect);
BOOLEAN W32kIsWindowShown(_In_ PW32K_WINDOW Window);
VOID W32kShowOwnedPopupsLocked(_In_ PW32K_DESKTOP Desktop, _In_opt_ PW32K_WINDOW Owner, _In_ BOOLEAN Show);
VOID W32kSetCursorPosLocked(_In_ INT X, _In_ INT Y);
VOID W32kUpdateMouseTracking(_In_ PW32K_WINDOW Window);
LONG W32kAddCursorLevel(_Inout_ PW32K_QUEUE Queue, _In_ LONG Change);
VOID W32kSetCursorObjectLocked(_Inout_ PW32K_INPUT_QUEUE Input, _In_opt_ PVOID Cursor);
BOOL APIENTRY NtUserClipCursor(_In_opt_ const RECT *UserRect);
VOID W32kOffsetWindowTree(_Inout_ PW32K_WINDOW Window, _In_ LONG Dx, _In_ LONG Dy);
VOID W32kInflate(_Inout_ PRECT Rect, _In_ LONG X, _In_ LONG Y);
LONG W32kWindowBorderWidth(_In_ PW32K_WINDOW Window, _In_ ULONG Style, _In_ ULONG ExStyle);
VOID W32kInitializeDces(VOID);
VOID W32kInvalidateDces(VOID);
BOOLEAN W32kIsLayeredWithoutPicture(_In_ PW32K_WINDOW Window);
VOID W32kGetTitleBarInfo(_In_ PW32K_WINDOW Window, _Out_ PTITLEBARINFOEX Info);
VOID W32kFreeWindowDces(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kCreateWindowDce(_Inout_ PW32K_WINDOW Window);
PW32K_DCE W32kGetWindowDce(_In_ PW32K_WINDOW Window, _In_ BOOLEAN UseStyle);
VOID W32kFreeClassDce(_Inout_ PW32K_CLASS Class);
VOID W32kReleaseThreadDces(_In_ PW32K_THREAD W32Thread);
BOOLEAN NTAPI W32kDeleteDce(_In_ HDC Handle);
HDC W32kGetDcEx(_In_ PW32K_WINDOW Window, _In_opt_ HRGN ClipRegion, _In_ ULONG Flags);
BOOLEAN W32kReleaseDc(_In_ HDC Handle, _In_ BOOLEAN EndPaint);
BOOLEAN W32kGetWindowFrameRegion(_In_ PW32K_WINDOW Window, _Out_ PW32K_RGN Region);
BOOLEAN W32kGetLayerRegion(_In_ PW32K_WINDOW Window, _Out_ PW32K_RGN Region);
BOOLEAN W32kClipToPlace(_In_ PW32K_WINDOW Window, _Inout_ PW32K_RGN Region);
BOOLEAN W32kClipSiblingWindow(_In_ PW32K_WINDOW Window, _Inout_ PW32K_RGN Region);
BOOLEAN W32kGetWindowPlaceRegion(_In_ PW32K_WINDOW Window, _Out_ PW32K_RGN Region);
BOOLEAN W32kGetWindowVisibleRegion(_In_ PW32K_WINDOW Window, _In_ ULONG Flags, _Out_ PW32K_RGN Region);
VOID W32kChangeRedirectionParentInDces(_In_ PW32K_WINDOW Holder);
VOID W32kReleaseRedirectedDces(_In_ PW32K_SURFACE Surface);

/* overlay.c */
BOOLEAN W32kHasLayer(_In_ PW32K_WINDOW Window);
BOOLEAN W32kUpdateLayer(_Inout_ PW32K_WINDOW Window);
VOID W32kUpdateLayersBelow(_Inout_ PW32K_WINDOW Root);
VOID W32kLayerParentChanged(_Inout_ PW32K_WINDOW Window);
PW32K_WINDOW W32kRedirectionHolder(_In_ PW32K_WINDOW Window);

/* redirect.c */
PW32K_WINDOW W32kRedirectionTopLevel(_In_ PW32K_WINDOW Window);
BOOLEAN W32kIsComposableTopLevel(_In_ PW32K_WINDOW TopLevel);
BOOLEAN W32kIsComposedTopLevel(_In_ PW32K_WINDOW TopLevel);
VOID W32kInheritCloak(_Inout_ PW32K_WINDOW Window);
HANDLE W32kGetPropertyByName(_In_ PW32K_WINDOW Window, _In_ PCWSTR Name);
BOOLEAN W32kSetPropertyByName(_Inout_ PW32K_WINDOW Window, _In_ PCWSTR Name, _In_opt_ HANDLE Data);
VOID W32kCompositionWindowChanged(_In_ PW32K_WINDOW Window);
BOOLEAN W32kIsLayerTransparentAt(_In_ PW32K_WINDOW Window, _In_ POINT Point);
PVOID W32kReferenceLayerSurface(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kSurfaceHoldsSize(_In_ LONG Width, _In_ LONG Height);
BOOL W32kUpdateLayerPicture(_In_ PVOID Surface, _In_ const RECT *Rect, _In_ HDC SourceDc, _In_ POINT SourcePoint);
BOOLEAN W32kPrintComposedWindow(_In_ PW32K_WINDOW Window, _In_ HDC Target, _In_ BOOLEAN ClientOnly);
HWND NTAPI NtUserWindowFromDC(_In_ HDC Handle);
BOOLEAN W32kPrepareScreenRead(_In_opt_ HDC Source, _Out_ PW32K_RGN Hidden);
PW32K_WINDOW W32kWindowOfDc(_In_ HDC Handle, _Out_ PBOOLEAN Whole);
BOOLEAN W32kHasComposedFrame(_In_ PW32K_WINDOW Window);
BOOLEAN W32kIsPixelInFrame(_In_ PW32K_WINDOW Window, _In_ const POINT *Pixel);
VOID W32kPrepareScreenPicture(_Out_ PW32K_RGN Hidden);
/* A BITMAP and its rows, as CF_BITMAP is kept, from W32K_TAG_CLIPBOARD pool */
BITMAP *W32kCopyScreenPicture(_In_ const RECT *Area, _Out_ PSIZE_T Size);
VOID W32kSetClipboardPicture(_In_ __drv_aliasesMem PVOID Picture, _In_ SIZE_T Size);

/* syskeys.c */
BOOLEAN W32kIsSystemHotKey(_In_ UINT Modifiers, _In_ UINT VirtualKey);
VOID W32kSystemHotKeyPressed(_In_ UINT Modifiers, _In_ UINT VirtualKey, _In_ BOOLEAN Repeat);
VOID W32kTrackLayoutToggle(_In_ UCHAR Vk, _In_ BOOLEAN Up);
VOID W32kSnapshotKeyPressed(_In_ BOOLEAN ActiveWindow);
BOOLEAN W32kIsDisplayDc(_In_opt_ HDC Handle, _Out_ PBOOLEAN Screen);
BOOLEAN W32kDcPointToSurface(_In_ HDC Handle, _Inout_ PPOINT Point);
VOID W32kCaptureChanged(_In_ PW32K_WINDOW Window);
BOOLEAN W32kGetWindowScreenRegion(_In_ PW32K_WINDOW Window, _Out_ PW32K_RGN Region);
INT W32kDisplayEscape(_In_opt_ HDC Handle, _In_ INT Escape, _In_ INT InputSize, _In_reads_bytes_opt_(InputSize) const char *Input, _In_ INT OutputSize, _Out_writes_bytes_opt_(OutputSize) char *Output);
VOID W32kDropScreenCopy(VOID);
VOID W32kScreenCopyStored(_In_ ULONG ReadRequest, _In_ ULONG CaptureStamp);
BOOLEAN W32kIsRedirectedTopLevel(_In_ PW32K_WINDOW TopLevel);
PW32K_REDIRECTION W32kCreateOrGetRedirectionBitmap(_Inout_ PW32K_WINDOW TopLevel);
PW32K_SURFACE W32kRedirectionSurface(_In_ PW32K_REDIRECTION Redirection);
BOOLEAN W32kBeginWindowPrint(_Inout_ PW32K_WINDOW TopLevel);
VOID W32kFinishWindowPaint(_Inout_ PW32K_WINDOW TopLevel);
VOID W32kEndWindowPrint(_Inout_ PW32K_WINDOW TopLevel);
BOOLEAN W32kIsWindowPrinting(_In_ PW32K_WINDOW TopLevel);
VOID W32kCleanupWindowRedirection(_Inout_ PW32K_WINDOW Window);
VOID W32kProtectWindowPicture(_In_ PW32K_WINDOW Window);

/* power.c */
BOOLEAN W32kRegisterPowerNotify(_Inout_ PLNTPOWERNOTIFY Request);
BOOLEAN W32kUnregisterPowerNotify(_In_ const LNTPOWERNOTIFY *Request);
VOID W32kPowerProcessExit(_In_ PW32K_PROCESS W32Process);

/* logon.c */
/* WM_LOGONNOTIFY and its LN_LOCK_WORKSTATION request, as the logon process takes them on its notify window */
#define W32K_WM_LOGONNOTIFY 0x004C
#define W32K_LN_LOGOFF 0x0000
#define W32K_LN_LOCK_WORKSTATION 0x0005
#define W32K_LN_START_SCREENSAVE 0x000A
BOOL W32kNotifyLogonProcess(_In_ WPARAM Request, _In_ LPARAM Parameter);

/* lntspi.c */
const LNTMENUMETRICS *W32kLntMenuMetrics(VOID);
const LNTMENUGLASS *W32kLntMenuGlass(VOID);
const LNTMENUARROW *W32kLntMenuArrow(VOID);
const LNTSCROLLMETRICS *W32kLntScrollMetrics(VOID);
const LNTWINDOWSHADOW *W32kLntWindowShadow(VOID);
BOOLEAN NTAPI W32kPrivateSystemParameter(_In_ UINT Action, _Inout_updates_bytes_(Size) PVOID Buffer, _In_ ULONG Size);

/* compose.c */
BOOLEAN W32kIsCompositorAttached(VOID);
BOOLEAN W32kIsCompositorCaller(VOID);
BOOLEAN W32kIsCompositorOwned(_In_ PW32K_WINDOW Window);
VOID W32kFreeMagContexts(_Inout_ PW32K_WINDOW Window);
VOID W32kForgetVisualIdentifier(_Inout_ PW32K_WINDOW Window);
VOID W32kDestroyWindowPalmZones(_In_ PW32K_WINDOW Window);
INT W32kDwmEscape(_In_ INT InputSize, _In_reads_bytes_opt_(InputSize) const char *Input);
VOID W32kComposeProcessExit(_In_ PEPROCESS Process);
VOID W32kCompositionDesktopChanged(VOID);
VOID W32kCompositionPlacementChanged(_In_ PW32K_WINDOW Window, _In_ const RECT *OldWindow, _In_ const RECT *OldClient, _In_ BOOLEAN WasShown);
VOID W32kCompositionWindowHiding(_In_ PW32K_WINDOW Window);

/* motion.c */
VOID W32kQueryMinimizeRect(_Inout_ PW32K_WINDOW Window);
VOID W32kAnimateWindowMove(_Inout_ PW32K_WINDOW Window, _In_ const RECT *From);

/* redirect.c */
VOID W32kCompositionPaintOpened(_In_ PW32K_WINDOW Window);
VOID W32kCompositionPaintClosed(_In_ PW32K_WINDOW Window);

/* paint.c */
BOOLEAN W32kTreeAwaitsPaint(_In_ PW32K_WINDOW Window);
VOID W32kRedrawWindow(_Inout_ PW32K_WINDOW Window, _In_opt_ const W32K_RGN *Region, _In_ ULONG Flags);
VOID NTAPI W32kSysColorsSet(_In_ PW32K_DESKTOP Desktop);
VOID NTAPI W32kSettingChanged(_In_ PW32K_DESKTOP Desktop, _In_ UINT Action, _In_ PCWSTR Area);
PW32K_WINDOW W32kFindWindowToRepaint(_In_ PW32K_THREAD W32Thread, _In_opt_ HWND Parent);
PW32K_WINDOW W32kFindChildToRepaint(_In_ PW32K_WINDOW Parent, _In_ PW32K_THREAD W32Thread);
HDC W32kBeginPaint(_Inout_ PW32K_WINDOW Window, _Out_ PPAINTSTRUCT Paint);
VOID W32kEndPaint(_Inout_ PW32K_WINDOW Window, _In_opt_ HDC Dc);
VOID W32kPaintAfterDispatch(_Inout_ PW32K_WINDOW Window);
VOID W32kFreeWindowPaint(_Inout_ PW32K_WINDOW Window);
VOID W32kValidateWindowTree(_Inout_ PW32K_WINDOW Window);
VOID W32kEraseNow(_In_ PW32K_WINDOW Window, _In_ ULONG RdwFlags);
VOID W32kMoveChildSilently(_Inout_ PW32K_WINDOW Window, _In_ LONG X, _In_ LONG Y);
VOID W32kPlaceLayeredWindow(_Inout_ PW32K_WINDOW Window, _In_ const RECT *Place);
BOOLEAN W32kIsInCompositedWindow(_In_ PW32K_WINDOW Window);
VOID W32kExposeWindowPos(_Inout_ PW32K_WINDOW Window, _In_ const RECT *OldWindow, _In_ const RECT *OldClient, _In_ const W32K_RGN *OldVisible, _In_ UINT SwpFlags, _In_reads_opt_(2) const RECT *Valid);

/* message.c */
NTSTATUS W32kCreateQueue(_Inout_ PW32K_THREAD W32Thread);
VOID W32kDestroyQueue(_Inout_ PW32K_THREAD W32Thread);
LRESULT W32kSendMessage(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN KernelLParam);
PW32K_QUEUE W32kWindowQueue(_In_ PW32K_WINDOW Window);
BOOLEAN W32kPostMessage(_In_ PW32K_QUEUE Queue, _In_opt_ HWND Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
NTSTATUS W32kPostDdeMessage(_In_ PW32K_QUEUE Queue, _In_ HWND Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam,
                            _In_reads_bytes_opt_(Size) PVOID UserData, _In_ ULONG Size);
UINT_PTR W32kSetSystemTimer(_In_ HWND Window, _In_ UINT_PTR Id, _In_ UINT Elapse);
BOOL W32kKillSystemTimer(_In_ HWND Window, _In_ UINT_PTR Id);
BOOLEAN W32kSendNotifyMessage(_In_ HWND Handle, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
VOID W32kSendNotifyDesktop(_In_ PW32K_DESKTOP Desktop, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
LRESULT W32kSendMessageTimeout(_In_ HWND Handle, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ UINT Flags, _In_ UINT Timeout, _Out_opt_ PBOOLEAN Success);
VOID W32kWakeQueue(_Inout_ PW32K_QUEUE Queue, _In_ ULONG Bits);
VOID W32kRefreshQueueBits(_Inout_ PW32K_QUEUE Queue);
VOID W32kInitializeCompletions(_Out_ PW32K_QUEUE Queue);
VOID W32kCloseCompletions(_Inout_ PW32K_QUEUE Queue);
VOID W32kCompletionWindowDestroyed(_In_ PW32K_WINDOW Window);
BOOLEAN W32kCompletionsActive(_In_ PW32K_QUEUE Queue);
PVOID W32kCompletionWaitObject(_In_ PW32K_QUEUE Queue);
HANDLE W32kCompletionWaitHandle(_In_ PW32K_QUEUE Queue);
NTSTATUS W32kProtectClientHandle(_In_ HANDLE Handle);
VOID W32kCloseClientHandle(_In_ HANDLE Handle, _In_ PVOID Expected);
NTKERNELAPI NTSTATUS NTAPI ObWaitForMultipleObjects(_In_ ULONG Count, _In_reads_(Count) PHANDLE Handles, _In_ WAIT_TYPE WaitType, _In_ KWAIT_REASON WaitReason, _In_ KPROCESSOR_MODE WaitMode, _In_ BOOLEAN Alertable, _In_opt_ PLARGE_INTEGER Timeout);
BOOLEAN W32kHasDispatcherRecord(VOID);
BOOLEAN W32kDrainCompletions(_Inout_ PW32K_QUEUE Queue);
BOOLEAN W32kNotificationsPending(_In_ PW32K_QUEUE Queue);
VOID W32kDispatchNotifications(_Inout_ PW32K_QUEUE Queue);
VOID W32kDispatchNotificationRetrieved(_In_ PW32K_QUEUE Queue, _Inout_ PMSG Message);
VOID W32kClearQueueBits(_Inout_ PW32K_QUEUE Queue, _In_ ULONG Bits);
VOID W32kRemoveWindowMessages(_In_ PW32K_WINDOW Window);
BOOLEAN W32kHasInputMessages(_In_ PW32K_QUEUE Queue);
ULONG W32kInputMessageBits(_In_ PW32K_QUEUE Queue);
VOID W32kRemoveInputMessages(_In_ PW32K_QUEUE Queue, _In_opt_ HWND Window);
VOID W32kMarkPreviousKeyState(_In_ PW32K_INPUT_QUEUE Input, _Inout_ PMSG Message);
VOID W32kFreeInputMessage(_Inout_ PW32K_INPUT_MESSAGE Entry);
VOID NTAPI W32kReleaseInputViewer(_In_ PVOID Object);
PW32K_INPUT_MESSAGE W32kPostInputMessage(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ DWORD Time, _In_ POINT Point, _In_ ULONG_PTR ExtraInfo, _In_ WCHAR Packet, _In_ ULONG WakeBit, _In_opt_ const INPUT_MESSAGE_SOURCE *Source);
VOID W32kMouseEvent(_In_ const MOUSEINPUT *Mouse, _In_opt_ HANDLE Device, _In_opt_ const RAWMOUSE *Raw);
#define W32K_TOUCH_PROMOTED_EXTRA_INFO ((ULONG_PTR)0xFF515780UL)
VOID W32kPromotedTouchEvent(_In_ POINT Point, _In_ BOOLEAN Move, _In_ DWORD Flags, _In_ LONG Data, _In_ DWORD Time, _In_ ULONG_PTR ExtraInfo);

VOID W32kTrackRetrievedMouse(_Inout_ PW32K_QUEUE Queue, _In_ const W32K_INPUT_MESSAGE *Entry);

#define W32K_HIMETRIC_PER_INCH 2540
/* The device of GetPointerDeviceRects and GetPointerDeviceProperties behind injected touch input */
#define W32K_TOUCH_INJECTION_DEVICE ((HANDLE)(ULONG_PTR)0x10003)

typedef struct _W32K_TOUCH_SOURCE *PW32K_TOUCH_SOURCE;

/* A contact of a touch device or injection context at the time of a frame */
typedef struct _W32K_TOUCH_CONTACT
{
    ULONG ContactId;
    POINT Point;
    BOOLEAN InContact;
    BOOLEAN Confidence;
    ULONG Mask;
    RECT Area;
    ULONG Orientation;
    ULONG Pressure;
} W32K_TOUCH_CONTACT, *PW32K_TOUCH_CONTACT;

PW32K_TOUCH_SOURCE W32kCreateTouchSource(_In_ ULONG Capacity, _In_ INPUT_MESSAGE_ORIGIN_ID Origin);
VOID W32kEndTouchContacts(_Inout_ PW32K_TOUCH_SOURCE Source);
VOID W32kDestroyTouchSource(_Inout_ PW32K_TOUCH_SOURCE Source);
VOID W32kProcessTouchFrame(_Inout_ PW32K_TOUCH_SOURCE Source, _In_opt_ PW32K_DESKTOP Desktop, _In_reads_(Count) const W32K_TOUCH_CONTACT *Contacts, _In_ ULONG Count);
VOID W32kForgetDelegatedMessage(_In_ PW32K_INPUT_MESSAGE Entry);
VOID W32kDelegateWindowDestroyed(_In_ HWND Window);
VOID W32kDelegateThreadExit(_In_ PW32K_THREAD W32Thread);
BOOLEAN W32kDelegatesPointer(_In_ PW32K_WINDOW Window);
BOOLEAN W32kDelegatePointer(_In_ PW32K_WINDOW Window, _In_ const MSG *Message, _In_ LPARAM FrameId, _In_ const INPUT_MESSAGE_SOURCE *Source);
BOOLEAN W32kDelegateMouse(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ DWORD Time, _In_ POINT Point, _In_ LPARAM ExtraInfo, _In_ const INPUT_MESSAGE_SOURCE *Source);
BOOLEAN W32kRetrieveDelegated(_Inout_ PW32K_QUEUE Queue, _Inout_ PW32K_INPUT_MESSAGE Entry, _In_ BOOLEAN Remove);
BOOLEAN W32kPointerSeenByWindow(_In_ const W32K_INPUT_MESSAGE *Entry, _In_ BOOLEAN Remove);
VOID W32kClickForLostPointer(_In_ const MSG *Message);
WORD W32kMouseKeyFlags(VOID);
BOOLEAN W32kTranslatePointerInput(_Inout_ PW32K_QUEUE Queue, _Inout_ PW32K_INPUT_MESSAGE Entry);
VOID W32kRecordMousePointer(_Inout_ PW32K_QUEUE Queue, _In_ const W32K_INPUT_MESSAGE *Entry);
LPARAM W32kMakeMouseFrame(_In_ PW32K_WINDOW Window, _In_ const W32K_MOUSE_FRAME *Mouse, _In_ POINTER_FLAGS Flags, _In_ POINTER_BUTTON_CHANGE_TYPE Change, _In_ WORD Buttons);
BOOLEAN W32kIsMouseFrameMove(_In_ LPARAM FrameId);
LPARAM W32kPointerExtraInfo(_In_ LPARAM FrameId);
VOID W32kDefPointerMessage(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam);
ULONG W32kQueryPointerFrame(_In_ UINT32 PointerId, _In_ POINTER_INPUT_TYPE Type, _In_ ULONG Capacity, _Out_writes_to_opt_(MAX_TOUCH_COUNT, *Count) POINTER_TOUCH_INFO *Pointers, _Out_ PULONG Count);
ULONG W32kQueryPointerType(_In_ UINT32 PointerId, _Out_ POINTER_INPUT_TYPE *Type);
ULONG W32kQueryPointerTransform(_In_ UINT32 PointerId, _Out_ INPUT_TRANSFORM *Transform);
BOOLEAN W32kDiscardPointerFrame(_In_ UINT32 PointerId);
ULONG W32kQueryPointerRawData(_In_ UINT32 PointerId, _In_reads_(Count) const POINTER_DEVICE_PROPERTY *Properties, _Out_writes_(Count) PLONG Values, _In_ ULONG Count);

/* mousesink.c */
BOOLEAN W32kMouseToSink(_In_opt_ PW32K_WINDOW Target, _In_ BOOLEAN Captured, _In_ UINT Message, _In_ WPARAM WParam, _In_ POINT Point, _In_ DWORD Time, _In_ LPARAM ExtraInfo, _In_ const INPUT_MESSAGE_SOURCE *Source);
VOID W32kPostSinkMouse(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ POINT Point, _In_ DWORD Time, _In_ LPARAM ExtraInfo, _In_ const INPUT_MESSAGE_SOURCE *Source);
VOID W32kSinkPressPromoted(_In_ HWND Window);

PW32K_WINDOW W32kWindowFromScreenPoint(_In_opt_ PW32K_DESKTOP Desktop, _In_ POINT Point);
VOID W32kFreeTouchInjection(_Inout_ PW32K_FULL_PROCESS FullProcess);
PW32K_WINDOW W32kKeyTarget(_Out_ PBOOLEAN System);
VOID W32kRetargetKeys(_In_ PW32K_INPUT_QUEUE Input);
VOID W32kKeyEvent(_In_ const KEYBDINPUT *Key, _In_opt_ HANDLE Device, _In_ USHORT RawFlags);
BOOLEAN W32kRaiseActiveWindow(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kReframeWindow(_Inout_ PW32K_WINDOW Window, _In_ UINT Flags, _In_ BOOLEAN Refresh);
HWND W32kForegroundAfterThread(_In_ PW32K_THREAD W32Thread);
VOID W32kPassForegroundOn(_In_ PW32K_DESKTOP Desktop, _In_opt_ HWND Next);
VOID W32kMoveForegroundToDesktop(_In_ PW32K_DESKTOP Desktop);
VOID W32kNotifyStillMouse(_In_opt_ PW32K_DESKTOP Desktop);
VOID W32kReplayMenuMouse(_Inout_ PW32K_QUEUE Queue, _In_ HWND Owner);
BOOLEAN W32kIsButtonDown(_In_ UINT Message);
VOID W32kFollowLostButton(_Inout_ PW32K_INPUT_QUEUE Input, _In_ const W32K_INPUT_MESSAGE *Entry);
BOOLEAN W32kDeliverMouseInput(_Inout_ PW32K_QUEUE Queue, _Inout_ PW32K_INPUT_MESSAGE Entry, _In_ BOOLEAN Remove);
BOOLEAN W32kTranslateMouseInput(_Inout_ PW32K_QUEUE Queue, _Inout_ PW32K_INPUT_MESSAGE Entry);
BOOLEAN W32kTranslateKeyMessage(_In_ const MSG *Message);
BOOLEAN W32kIsPointerMessage(_In_ UINT Message, _In_ WPARAM WParam);
ULONGLONG W32kGetTickCount64(VOID);
ULONG W32kSnapshotTopLevel(_In_ PW32K_DESKTOP Desktop, _Outptr_result_maybenull_ HWND **Handles, _Out_ PW32K_POOL_LOCK Lock);
VOID W32kQueueSystemMessage(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
VOID W32kQueueDpiFollow(_In_ PW32K_WINDOW Window);
ULONG W32kSnapshotDescendants(_In_ PW32K_WINDOW Parent, _Outptr_result_maybenull_ HWND **Handles, _Out_ PW32K_POOL_LOCK Lock);
ULONG W32kSnapshotChildren(_In_opt_ PW32K_WINDOW Parent, _Outptr_result_maybenull_ HWND **Handles, _Out_ PW32K_POOL_LOCK Lock);
VOID W32kFreeSnapshot(_In_ HWND *Handles, _Inout_ PW32K_POOL_LOCK Lock);
NTSTATUS W32kSendHookRequest(_Inout_ PW32K_QUEUE Receiver, _In_ PVOID Hook, _In_ INT Code, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_reads_bytes_opt_(Size) PVOID Data, _In_ ULONG Size, _In_ ULONG Timeout, _Out_ LRESULT *Result);

/* hook.c */
VOID W32kInitializeHooks(VOID);
VOID W32kFreeThreadHooks(_In_ PW32K_THREAD W32Thread);
BOOLEAN W32kThreadOwnsHooks(_In_ PW32K_THREAD W32Thread);
VOID W32kInitializeWinEvents(VOID);
VOID W32kFreeThreadWinEvents(_In_ PW32K_THREAD W32Thread);
VOID W32kRunWinEventRequest(_In_ PVOID Object, _In_reads_bytes_(Size) PVOID Data, _In_ ULONG Size);
VOID W32kNotifyWinEvent(_In_ DWORD Event, _In_opt_ PW32K_WINDOW Window, _In_ LONG ObjectId, _In_ LONG ChildId);
VOID W32kReleaseProcessIdle(_In_ PW32K_PROCESS_IDLE Idle);
PW32K_FULL_PROCESS W32kLookupFullProcess(_In_ PEPROCESS Process);
PW32K_FULL_PROCESS W32kNextFullProcess(_In_opt_ PW32K_FULL_PROCESS Previous);
VOID W32kSetThreadIdle(_In_ PW32K_THREAD W32Thread);
VOID W32kPulseThreadIdle(_In_ PW32K_THREAD W32Thread);
VOID W32kClearThreadIdle(_In_ PW32K_THREAD W32Thread);
ULONG W32kModifyStartupFlags(_Inout_ PW32K_FULL_PROCESS FullProcess, _In_ ULONG Mask, _In_ ULONG Flags);
BOOLEAN W32kIsShellWindow(_In_ PW32K_WINDOW Window);
VOID W32kInitializeInputContexts(VOID);
VOID W32kFreeThreadInputContexts(_Inout_ PW32K_THREAD W32Thread);
HANDLE W32kDefaultInputContext(_In_ PW32K_THREAD W32Thread);
VOID W32kRegisterImeWindow(_Inout_ PW32K_WINDOW Window);
VOID W32kUnregisterImeWindow(_Inout_ PW32K_WINDOW Window);
VOID W32kImeWindowGone(_In_ PW32K_WINDOW Window);
VOID W32kDestroyQueueImeWindow(_Inout_ PW32K_QUEUE Queue, _In_ HWND Handle);
HWND W32kDefaultImeWindow(_In_opt_ PW32K_THREAD W32Thread);
VOID W32kSendImeInternal(_In_ PW32K_WINDOW Window, _In_ WPARAM Code);
VOID W32kImeFollowsPlacement(_In_ PW32K_WINDOW Window);
VOID W32kSendImeLayout(_In_ PW32K_THREAD W32Thread, _In_ WPARAM Code, _In_opt_ HKL Layout);
SHORT W32kReadKeyState(_Inout_ PW32K_INPUT_QUEUE Input, _In_ UCHAR Vk);
BOOLEAN W32kPostWindowDestroy(_In_ PW32K_WINDOW Window);
VOID W32kFinishWindowDestroy(_Inout_ PW32K_WINDOW Window);
VOID W32kPassInputToChildThread(_In_ PW32K_THREAD W32Thread);
BOOLEAN W32kPostQueueImeDestroy(_In_ PW32K_THREAD W32Thread, _In_ HWND ImeWindow);
VOID W32kShellWindowGone(_In_ PW32K_WINDOW Window);
VOID W32kShellThreadWindowGone(_In_ PW32K_WINDOW Window);
BOOLEAN W32kIsTaskWindow(_In_ PW32K_WINDOW Window);
VOID W32kPostShellHookWindows(_In_ PW32K_DESKTOP Desktop, _In_ INT Code, _In_ LPARAM WindowLParam, _In_ BOOLEAN HighBit);
BOOLEAN W32kIsFullScreenWindow(_In_ PW32K_WINDOW Window);
BOOLEAN W32kAskShellMinimizeRect(_In_ PW32K_WINDOW Window, _In_ UINT Timeout, _Out_ PRECT Rect);
VOID W32kShellNotifyActivated(_In_ PW32K_WINDOW Window);
VOID W32kShellTaskList(VOID);
VOID W32kShellNotify(_In_ PW32K_WINDOW Window, _In_ INT Code, _In_ WPARAM HookWParam, _In_ LPARAM HookLParam,
                     _In_ LPARAM WindowLParam, _In_ BOOLEAN HighBit);

FORCEINLINE
VOID
W32kShellNotifyWindow(
    _In_ PW32K_WINDOW Window,
    _In_ INT Code,
    _In_ LPARAM HookLParam,
    _In_ BOOLEAN HighBit)
{
    W32kShellNotify(Window, Code, (WPARAM)W32kWindowHandle(Window), HookLParam, (LPARAM)W32kWindowHandle(Window),
                    HighBit);
}
VOID W32kUpdateForegroundBoost(VOID);
VOID W32kNoteInputSender(_In_opt_ PEPROCESS Process);
VOID W32kForegroundInputEvent(_In_ PW32K_THREAD Target, _In_ BOOLEAN AltKey);
BOOLEAN W32kInputBlocked(_In_ BOOLEAN Injected);
VOID W32kBlockInputThreadExit(_In_ PW32K_THREAD W32Thread);
PW32K_THREAD W32kDesktopWindowThread(VOID);
VOID W32kRawInputThreadExit(_In_ PW32K_THREAD W32Thread);
VOID W32kMouseThreadExit(_In_ PW32K_THREAD W32Thread);
BOOLEAN W32kOwnsKeyboardInput(_In_ PW32K_THREAD W32Thread);
VOID W32kForegroundBoostWindowGone(_In_ PW32K_WINDOW Window);
ULONG W32kQueryProcessIntegrity(_In_ PEPROCESS Process);
BOOLEAN W32kMenuDragHitTest(_In_ POINT Point, _Out_ HMENU *MenuHandle, _Out_ PUINT Position, _Out_ HWND *Owner, _Out_ PUINT Style);
BOOLEAN W32kGuardsPassword(_In_ PW32K_WINDOW Window, _In_opt_ PW32K_PROCESS Caller);
BOOLEAN W32kMessageFilterAllows(_In_opt_ PW32K_THREAD Sender, _In_ PW32K_WINDOW Window, _In_ UINT Message);
BOOLEAN W32kIsLowerIntegrity(_In_ PW32K_THREAD W32Thread, _In_ PW32K_THREAD Other);
BOOLEAN W32kMayChangeOwned(_In_opt_ PW32K_PROCESS Owner);
PW32K_WINDOW W32kValidateWindowToChange(_In_ HWND Handle);
BOOLEAN W32kDefaultProcAllows(_In_ PW32K_WINDOW Window, _In_ UINT Message);
BOOLEAN W32kThreadMessageFilterAllows(_In_opt_ PW32K_THREAD Sender, _In_ PW32K_THREAD Receiver, _In_ UINT Message);
BOOLEAN W32kInjectedInputAllowed(_In_ PW32K_WINDOW Window);
VOID W32kFreeUipiFilter(_Inout_ PW32K_UIPI_FILTER *Filter);
VOID W32kShutdownBlockWindowGone(_Inout_ PW32K_WINDOW Window);
VOID W32kTooltipDismissWindowGone(_Inout_ PW32K_WINDOW Window);
VOID W32kGhostWindowGone(_In_ PW32K_WINDOW Window);
VOID W32kPointerTargetWindowGone(_In_ PW32K_WINDOW Window);
BOOLEAN W32kProcessHasUIAccess(_In_ PEPROCESS Process);
VOID W32kTooltipDismissKey(_In_ UCHAR Vk, _In_ BOOLEAN Up, _In_ BOOLEAN Repeat);
BOOLEAN W32kIsHooked(_In_ INT Id);
LRESULT W32kCallHooks(_In_ INT Id, _In_ INT Code, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_reads_bytes_opt_(Size) PVOID Data, _In_ ULONG Size, _Out_writes_bytes_opt_(ReplySize) PVOID Reply, _In_ ULONG ReplySize);
VOID W32kCallWndProcHooks(_In_ INT Id, _In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ SIZE_T Packed, _In_ BOOLEAN OtherThread, _In_ LRESULT Result);
LRESULT W32kCallLowLevelHook(_In_ INT Id, _In_ WPARAM WParam, _In_reads_bytes_(Size) PVOID Data, _In_ ULONG Size);
LRESULT W32kRunHookRequest(_In_ PVOID Object, _In_ INT Code, _In_ WPARAM WParam, _In_ LPARAM LParam,
                           _In_reads_bytes_opt_(Size) PVOID Data, _In_ ULONG Size);
VOID W32kReleaseHookRequest(_In_ PVOID Object);

/* rawinput.c */
VOID W32kInitializeRawInput(VOID);
BOOLEAN W32kRawKeyboardReceiver(_In_ PW32K_PROCESS W32Process);
BOOLEAN W32kLegacyKeysSuppressed(VOID);
BOOLEAN W32kDeliverRawInput(_In_ DWORD Type, _In_opt_ HANDLE Device, _In_reads_bytes_(Size) const VOID *Data, _In_ ULONG Size, _In_ DWORD Time);
BOOLEAN W32kRemoveRawInjection(_In_opt_ HANDLE Handle);
VOID W32kRawInjectionProcessExit(_In_ PW32K_PROCESS W32Process);
VOID W32kRimProcessExit(_In_ PW32K_PROCESS W32Process);
VOID W32kDeliverRawHid(_In_ USHORT Page, _In_ USHORT Usage, _In_ HANDLE Device, _In_reads_bytes_(Size) const RAWHID *Data, _In_ ULONG Size, _In_ DWORD Time);
VOID W32kReleaseRawInput(_In_opt_ PVOID RawInput);
VOID W32kSetCurrentRawInput(_Inout_ PW32K_QUEUE Queue, _In_opt_ PVOID RawInput);
VOID W32kRawInputProcessExit(_Inout_ PW32K_FULL_PROCESS FullProcess);
VOID W32kNotifyRawDevice(_In_ HANDLE Device, _In_ USHORT Page, _In_ USHORT Usage, _In_ WPARAM Change);

/* caret.c */
VOID W32kToggleCaret(_In_ PW32K_WINDOW Window);
VOID W32kShowWindowCaret(_In_ PW32K_WINDOW Window);
BOOLEAN W32kHideWindowCaret(_In_ PW32K_WINDOW Window);
VOID W32kResetQueueCaret(_Inout_ PW32K_INPUT_QUEUE Input);
VOID W32kRemoveCaret(_Inout_ PW32K_INPUT_QUEUE Input);
VOID W32kDeactivateDestroyedWindow(_In_ PW32K_WINDOW Window);
VOID W32kMoveQueueCaret(_Inout_ PW32K_INPUT_QUEUE From, _Inout_ PW32K_INPUT_QUEUE To);

/* clipboard.c */
VOID NTAPI W32kClipboardWindowStationDelete(_Inout_ PW32K_WINSTA WindowStation);
VOID NTAPI W32kClipboardStationLeaving(_In_ PW32K_PROCESS W32Process);
VOID W32kClipboardThreadExit(_In_ PW32K_THREAD W32Thread);
VOID W32kClipboardProcessExit(_Inout_ PW32K_FULL_PROCESS FullProcess);
VOID W32kReleaseClipboardOwner(_In_ PW32K_WINDOW Window);
VOID W32kClipboardWindowGone(_In_ PW32K_WINDOW Window);

/* menu.c */
VOID W32kInitializeMenus(VOID);
BOOLEAN W32kIsValidMenu(_In_opt_ HMENU Handle);
BOOLEAN W32kIsUsedMenu(_In_opt_ HMENU Handle);
BOOLEAN W32kSetWindowMenu(_Inout_ PW32K_WINDOW Window, _In_opt_ HMENU Handle);
VOID W32kAttachCreateMenu(_Inout_ PW32K_WINDOW Window, _In_ HMENU Handle);
HMENU W32kWindowSystemSubMenu(_In_ PW32K_WINDOW Window);
VOID W32kFreeWindowMenus(_Inout_ PW32K_WINDOW Window);

/* rit.c */
VOID W32kInitializeRawDevices(_In_ PDRIVER_OBJECT DriverObject);
VOID W32kPostRawDeviceArrivals(_In_ PW32K_WINDOW Target, _In_ const RAWINPUTDEVICE *Registration);

/* attach.c */
VOID W32kDetachExitingThread(_In_ PW32K_THREAD W32Thread);
BOOLEAN W32kJoinChildInput(_Inout_ PW32K_WINDOW Window, _In_ PW32K_WINDOW Parent);
VOID W32kLeaveChildInput(_Inout_ PW32K_WINDOW Window, _In_opt_ PW32K_WINDOW Parent);

/* focus.c */
PW32K_INPUT_QUEUE W32kThreadInput(_In_opt_ PW32K_THREAD W32Thread);
PW32K_INPUT_QUEUE W32kWindowInput(_In_ PW32K_WINDOW Window);
HWND W32kSetCaptureLocked(_Inout_ PW32K_INPUT_QUEUE Input, _In_opt_ PW32K_WINDOW Window);
HWND W32kSetCaptureModeLocked(_Inout_ PW32K_INPUT_QUEUE Input, _In_opt_ PW32K_WINDOW Window, _In_ ULONG Mode);
LRESULT W32kDispatchMessageLocked(_In_ const MSG *Message);
INT W32kPeekLoopMessage(_In_ PW32K_THREAD W32Thread, _In_ PW32K_LOOP_IS_OVER IsOver, _In_ PVOID Context, _Out_ PMSG Message);
INT W32kGetLoopMessage(_In_ PW32K_THREAD W32Thread, _In_ UINT First, _In_ UINT Last, _In_ UINT Flags, _In_ BOOLEAN Wait, _Out_ PMSG Message);
BOOLEAN W32kCallMsgFilter(_Inout_ PMSG Message, _In_ INT Code);
PW32K_WINDOW W32kGetForegroundWindow(VOID);
BOOLEAN W32kStartsInForeground(_In_ PW32K_THREAD W32Thread);
BOOLEAN W32kHoldsForegroundRight(_In_ PW32K_THREAD W32Thread);
VOID W32kSpendForegroundRight(_In_ PW32K_THREAD W32Thread);
VOID W32kGrantForegroundRight(_In_ PW32K_WINDOW Window);
VOID W32kDesktopSwitchRight(VOID);
ULONG W32kReceivedMessageFlags(_In_ PW32K_QUEUE Queue);
DWORD W32kThreadId(_In_opt_ PW32K_THREAD W32Thread);
HWND W32kSetFocus(_In_opt_ PW32K_WINDOW Window);
VOID W32kActivateOtherWindow(_In_ PW32K_WINDOW Window);
VOID W32kActivateRestoredWindow(_In_ PW32K_WINDOW Window);
BOOLEAN W32kMayReturnToForeground(_In_ PW32K_WINDOW Window);
BOOLEAN W32kActivateTopLevel(_In_ PW32K_THREAD W32Thread, _In_ PW32K_WINDOW Window, _In_ BOOLEAN Mouse,
                             _In_ BOOLEAN Explicit);
VOID W32kActivateShownWindow(_In_ PW32K_WINDOW Window);
BOOLEAN W32kCanActivate(_In_opt_ PW32K_WINDOW Window);
PW32K_WINDOW W32kFindActiveAfterMinimize(_In_ PW32K_WINDOW Window);
BOOLEAN W32kSetForegroundOtherQueue(_In_ PW32K_WINDOW Window);
BOOLEAN W32kTaskSwitchKey(_In_ UCHAR Vk, _In_ BOOLEAN Up);
BOOLEAN W32kSetForegroundWindowLocked(_In_ PW32K_WINDOW Window, _In_ BOOLEAN Mouse);
BOOLEAN W32kThreadInMenuLoop(_In_opt_ PW32K_THREAD W32Thread);
ULONG W32kThreadMenuModes(_In_opt_ PW32K_THREAD W32Thread);
BOOLEAN W32kIsPointInWindow(_In_ PW32K_WINDOW Window, _In_ POINT Point);
VOID W32kClientToScreenPoint(_In_opt_ PW32K_WINDOW Window, _Inout_ PPOINT Point);
VOID W32kScreenToClientPoint(_In_opt_ PW32K_WINDOW Window, _Inout_ PPOINT Point);
VOID W32kClientToScreenRect(_In_opt_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
VOID W32kScreenToClientRect(_In_opt_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
VOID W32kClientToScreenRgn(_In_opt_ PW32K_WINDOW Window, _Inout_ PW32K_RGN Region);
VOID W32kScreenToClientRgn(_In_opt_ PW32K_WINDOW Window, _Inout_ PW32K_RGN Region);
VOID W32kParentToScreenRect(_In_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
VOID W32kOffsetFromParent(_In_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
VOID W32kMirrorClientRect(_In_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
VOID W32kMirrorClientRgn(_In_ PW32K_WINDOW Window, _Inout_ PW32K_RGN Region);
BOOLEAN W32kIsMirroredWindow(_In_opt_ PW32K_WINDOW Window);
VOID W32kScreenToParentRect(_In_ PW32K_WINDOW Window, _Inout_ PRECT Rect);
HWND W32kWindowFromPointLocked(_In_ PW32K_WINDOW Scope, _In_ POINT Point, _Out_ PLONG HitTest, _In_ BOOLEAN SendHitTest);
HWND W32kWindowFromPointBelowLocked(_In_ PW32K_WINDOW Scope, _In_ POINT Point, _In_ PW32K_WINDOW Window, _Out_ PLONG HitTest);
HWND W32kChildWindowFromPointLocked(_In_ PW32K_WINDOW Parent, _In_ POINT Point, _In_ UINT Flags, _In_ BOOLEAN Real);
VOID W32kFreeWindowRegion(_Inout_ PW32K_WINDOW Window);
VOID W32kReplaceWindowRegion(_Inout_ PW32K_WINDOW Window, _In_opt_ PW32K_RGN Region);
BOOLEAN W32kIsUpdateLocked(_In_ PW32K_WINDOW Window);
VOID W32kUpdateLockWindowGone(_In_ PW32K_WINDOW Window);
BOOLEAN W32kCaptureRegion(_In_ HRGN Handle, _Out_ PW32K_RGN Region);
BOOLEAN W32kStoreRegion(_In_ HRGN Handle, _In_ const W32K_RGN *Source);
BOOLEAN W32kPostShowWindowEvent(_In_ PW32K_WINDOW Window, _In_ INT Command);
VOID W32kRevertFocus(_In_ PW32K_WINDOW Window);
VOID W32kReleaseWindowInput(_In_ PW32K_WINDOW Window);
BOOLEAN W32kActivateForMouse(_In_ PW32K_WINDOW Top);
VOID W32kProcessQueueEvents(_Inout_ PW32K_QUEUE Queue);
VOID W32kPostPendingMouseLeave(_Inout_ PW32K_QUEUE Queue);
VOID W32kFreeQueueEvents(_Inout_ PW32K_QUEUE Queue);
BOOLEAN W32kWindowAlive(_In_opt_ PW32K_WINDOW Window);
PW32K_WINDOW W32kRootWindow(_In_ PW32K_WINDOW Window);

/* callback.c */
LRESULT W32kCallWindowProc(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi, _In_ BOOLEAN KernelLParam, _In_ ULONG Mapping);
LRESULT W32kCallTimerProc(_In_ ULONG_PTR Proc, _In_opt_ HWND Handle, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
VOID W32kInitWinProcParams(_Out_ PW32K_WIN_PROC_PARAMS Params, _In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi, _In_ ULONG Mapping);
VOID W32kResolveProc(_In_ ULONG_PTR Func, _Out_ PULONG_PTR ProcA, _Out_ PULONG_PTR ProcW, _Inout_ PBOOLEAN Ansi);
const W32K_PROC_ENTRY *W32kFindClientProc(_In_ PW32K_FULL_PROCESS FullProcess, _In_ ULONG_PTR Handle);
VOID W32kFreeCallProcs(_Inout_ PW32K_CLASS Class);
ULONG_PTR W32kGetClientProcHandle(_Inout_ PW32K_FULL_PROCESS FullProcess, _In_ ULONG_PTR Proc, _In_ BOOLEAN Ansi);
VOID W32kFreeClientProcs(_Inout_ PW32K_FULL_PROCESS FullProcess);
ULONG_PTR W32kClientProcFor(_Inout_opt_ PW32K_FULL_PROCESS FullProcess, _Inout_ PW32K_CLASS Class, _In_ LONG ProcIndex, _In_ ULONG_PTR Proc, _In_ BOOLEAN ProcAnsi, _In_ BOOLEAN Ansi);
ULONG_PTR W32kWindowProcFor(_In_ PW32K_WINDOW Window, _In_ BOOLEAN Ansi);
VOID W32kTakeClientProc(_In_opt_ PW32K_FULL_PROCESS FullProcess, _In_ ULONG_PTR Value, _In_ BOOLEAN Ansi, _Out_ PLONG ProcIndex, _Out_ PULONG_PTR Proc, _Out_ PBOOLEAN ProcAnsi);
SIZE_T W32kKernelLParamSize(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
SIZE_T W32kPackedSize(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _Out_ PSIZE_T ReplySize);
VOID W32kPack(_Out_writes_bytes_(Size) PUCHAR Buffer, _In_ SIZE_T Size, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);

/* marshal.c */
NTSTATUS W32kCaptureMessage(_In_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi, _Outptr_result_maybenull_ PVOID *Copy, _Out_ PSIZE_T CopySize);
BOOLEAN W32kIsCopiedForOwnWindow(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
BOOLEAN W32kIsDrawItemSendable(_In_ LPARAM LParam);
LRESULT W32kReturnOwnMessage(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi, _In_reads_bytes_(CopySize) PVOID Copy, _In_ SIZE_T CopySize, _In_ LRESULT Result);
LRESULT W32kReturnMessage(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi, _In_ BOOLEAN InCharacters, _In_reads_bytes_(CopySize) PVOID Copy, _In_ SIZE_T CopySize, _In_ LRESULT Result);
VOID W32kFreeCapturedMessage(_In_opt_ PVOID Copy);
BOOLEAN W32kIsMessageDataReadable(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi);
VOID W32kCheckReturnedNumber(_In_ UINT Message, _In_ LPARAM LParam);
BOOLEAN W32kIsLateMessageDataReadable(_In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam);
NTSTATUS W32kPlaceCopyData(_Inout_ COPYDATASTRUCT *Packed, _In_ const COPYDATASTRUCT *Data, _Outptr_result_maybenull_ PVOID *Placed, _Out_ PW32K_POOL_LOCK Lock);
VOID W32kFreePlacedData(_In_opt_ PVOID Placed, _Inout_ PW32K_POOL_LOCK Lock);
/* Drawing with kernel buffers for the window manager (gdi/kgdi.c, gdi/shapes.c) */
HBRUSH W32kKSysBrush(_In_opt_ HBRUSH Brush);
BOOL W32kKFillRect(_In_ HDC Dc, _In_ const RECT *Rect, _In_opt_ HBRUSH Brush);
BOOL W32kKFrameRect(_In_ HDC Dc, _In_ const RECT *Rect, _In_opt_ HBRUSH Brush);
BOOL W32kKInvertRect(_In_ HDC Dc, _In_ const RECT *Rect);
COLORREF W32kKSetTextColor(_In_ HDC Dc, _In_ COLORREF Color);
COLORREF W32kKSetBkColor(_In_ HDC Dc, _In_ COLORREF Color);
INT W32kKSetBkMode(_In_ HDC Dc, _In_ INT Mode);
UINT W32kKSetTextAlign(_In_ HDC Dc, _In_ UINT Align);
BOOL W32kKGetBitmap(_In_ HBITMAP Handle, _Out_ BITMAP *Info);
INT W32kKDrawText(_In_ HDC Dc, _In_reads_(Count) PCWSTR String, _In_ INT Count, _Inout_ PRECT Rect, _In_ UINT Flags);
BOOL W32kKGetTextMetrics(_In_ HDC Dc, _Out_ TEXTMETRICW *Metrics);
BOOL W32kKGetTextExtent(_In_ HDC Dc, _In_reads_(Count) PCWSTR String, _In_ INT Count, _Out_ PSIZE Size);
LONG W32kGetCharDimensions(_In_ HDC Dc, _Out_opt_ PLONG Height);
VOID W32kPublishDialogBaseUnits(VOID);
BOOLEAN NTAPI W32kMeasureFont(_In_ const LOGFONTW *Font, _Out_ PLONG Height, _Out_ PLONG AverageWidth);
BOOL W32kKTextOut(_In_ HDC Dc, _In_ INT X, _In_ INT Y, _In_ UINT Flags, _In_opt_ const RECT *Rect, _In_reads_(Count) PCWSTR String, _In_ UINT Count);
HFONT W32kKCreateFont(_In_ const LOGFONTW *Logical);
HFONT W32kKCreateSessionFont(_In_ const LOGFONTW *Logical);
BOOL W32kKSetViewportOrg(_In_ HDC Handle, _In_ INT X, _In_ INT Y, _Out_opt_ PPOINT Previous);
HBITMAP APIENTRY NtGdiCreateBitmap(_In_ INT Width, _In_ INT Height, _In_ UINT Planes, _In_ UINT BitsPerPixel, _In_opt_ PBYTE Bits);
W32KBASEAPI HRGN APIENTRY NtGdiCreateRectRgn(_In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);
W32KBASEAPI INT APIENTRY NtGdiCombineRgn(_In_ HRGN Target, _In_ HRGN Source1, _In_opt_ HRGN Source2, _In_ INT Mode);
#define W32K_RANDOM_RGN_MIRROR_RTL 0x80000000
INT APIENTRY NtGdiGetRandomRgn(_In_ HDC Handle, _In_ HRGN RegionHandle, _In_ INT Code);
INT APIENTRY NtGdiExtSelectClipRgn(_In_ HDC Handle, _In_opt_ HRGN RegionHandle, _In_ INT Mode);
HFONT W32kKSelectFont(_In_ HDC Dc, _In_ HFONT Font);
BOOL W32kKPolygon(_In_ HDC Handle, _In_reads_(Count) const POINT *Points, _In_ ULONG Count);
BOOL W32kKPolyline(_In_ HDC Handle, _In_reads_(Count) const POINT *Points, _In_ ULONG Count);
HGDIOBJ W32kKStockObject(_In_ INT Index);
HBITMAP W32kKCreateMonoBitmap(_In_ LONG Width, _In_ LONG Height, _In_reads_bytes_(Size) const VOID *Bits, _In_ SIZE_T Size);
BOOLEAN W32kKIsAlphaBitmap(_In_ HBITMAP Handle);
BOOL W32kKDrawAlphaPixels(_In_ HDC Dc, _In_ LONG X, _In_ LONG Y, _In_ LONG Width, _In_ LONG Height, _In_reads_(Width * Height) const ULONG *Pixels);
BOOL W32kKGradientFillH(_In_ HDC Handle, _In_ const RECT *Rect, _In_ COLORREF Left, _In_ COLORREF Right);
BOOL APIENTRY NtGdiArcInternal(_In_ ULONG Type, _In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom, _In_ INT XStart, _In_ INT YStart, _In_ INT XEnd, _In_ INT YEnd);
BOOL W32kDrawIcon(_In_ HDC Dc, _In_ INT X, _In_ INT Y, _In_ HICON Handle, _In_ INT Width, _In_ INT Height, _In_ UINT Step, _In_opt_ HBRUSH Brush, _In_ UINT Flags);

/* The non-client area (nonclient.c) */
BOOLEAN W32kWindowHasMenu(_In_ PW32K_WINDOW Window);
VOID W32kSystemMenuButtonRect(_Inout_ PW32K_WINDOW Window, _Out_ PRECT Rect);
BOOLEAN W32kIsPopupMenuWindow(_In_ const W32K_WINDOW *Window);
BOOL W32kDrawRectEdge(_In_ HDC Dc, _Inout_ PRECT Rect, _In_ UINT Type, _In_ UINT Flags, _In_ UINT Width);
VOID W32kGetSysPopupPos(_In_ PW32K_WINDOW Window, _Out_ PRECT Rect);
HICON W32kLoadDefaultWindowIcon(VOID);
HICON W32kDefaultWindowIcon(VOID);
HICON W32kNcIcon(_In_ PW32K_WINDOW Window, _In_ BOOLEAN LoadDefault);
VOID W32kNcInsideRect(_In_ PW32K_WINDOW Window, _Out_ PRECT Rect);
BOOLEAN W32kDrawNcSysButton(_In_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ BOOLEAN Down);
HBRUSH W32kCreate55AABrush(VOID);
HBRUSH W32kDefControlColor(_In_ HDC Dc, _In_ UINT Type);
VOID W32kDrawMarlettGlyph(_In_ HDC Dc, _In_ const RECT *Rect, _In_ WCHAR Glyph, _In_ LONG Height, _In_ COLORREF Color, _In_ BOOLEAN Embossed);
VOID W32kDrawMenuButton(_In_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ const RECT *Rect, _In_ INT Type, _In_ BOOLEAN Down, _In_ BOOLEAN Grayed);
BOOL W32kDrawFrameMenu(_In_ HDC Dc, _In_ const RECT *Rect, _In_ UINT Flags);
VOID W32kDrawCaptionButton(_In_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ UINT HitTest, _In_ BOOLEAN Down, _In_ BOOLEAN Grayed);
BOOL W32kDrawCaptionTemp(_In_opt_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ const RECT *Rect, _In_opt_ HFONT Font, _In_opt_ HICON Icon, _In_opt_ PCWSTR String, _In_ ULONG StringLength, _In_ UINT Flags);
LRESULT W32kDefNcPaint(_In_ PW32K_WINDOW Window, _In_opt_ HRGN Clip);
VOID W32kDrawWindowFrame(_In_ PW32K_WINDOW Window, _In_ HDC Dc);
LRESULT W32kDefNcActivate(_In_ PW32K_WINDOW Window, _In_ WPARAM WParam, _In_ LPARAM LParam);
UCHAR W32kNcCalcClientRect(_In_ PW32K_WINDOW Window, _Inout_ PRECT WindowRect);
LRESULT W32kDefNcHitTest(_In_ PW32K_WINDOW Window, _In_ POINT Point);
HICON W32kGetWindowIcon(_In_ PW32K_WINDOW Window, _In_ WPARAM Type);
HICON W32kSetWindowIcon(_Inout_ PW32K_WINDOW Window, _In_ WPARAM Type, _In_opt_ HICON Icon);
VOID W32kFreeWindowIcons(_Inout_ PW32K_WINDOW Window);
VOID W32kDestroySystemIcon(_In_opt_ HICON Icon);
HICON W32kCopySmallIcon(_In_ HICON Big);
ULONG_PTR W32kClassSmallIcon(_In_ PW32K_CLASS Class);

/* Menu bars (menu.c) */
HMENU W32kWindowMenuHandle(_In_ PW32K_WINDOW Window);
HMENU W32kGetSystemMenu(_Inout_ PW32K_WINDOW Window, _In_ BOOLEAN Revert);
UINT W32kGetMenuState(_In_opt_ HMENU Handle, _In_ UINT Id, _In_ UINT Flags);
UINT W32kMenuBarHeight(_In_ PW32K_WINDOW Window, _In_ LONG Width, _In_ LONG OriginX, _In_ LONG OriginY);
UINT W32kDrawMenuBarTemp(_In_ PW32K_WINDOW Window, _In_ HDC Dc, _Inout_ PRECT Rect, _In_opt_ HMENU Handle, _In_opt_ HFONT Font);
PCWSTR W32kBuiltinClassName(_In_ ULONG Fnid);
BOOLEAN W32kSetWindowFnidLocked(_Inout_ PW32K_WINDOW Window, _In_ WORD Fnid);
LRESULT W32kPopupMenuProc(_Inout_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi);
LRESULT W32kScrollBarProc(_Inout_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi);
VOID W32kFreeWindowScroll(_Inout_ PW32K_WINDOW Window);
BOOLEAN W32kIsWindowDrawable(_In_ PW32K_WINDOW Window, _In_ BOOLEAN Icon);
BOOL W32kScrollDc(_In_ HDC Handle, _In_ INT Dx, _In_ INT Dy, _In_opt_ const RECT *Scroll, _In_opt_ const RECT *Clip, _Inout_opt_ PW32K_RGN Update, _Out_opt_ PRECT UpdateRect);
INT W32kGetUpdateRgnLocked(_Inout_ PW32K_WINDOW Window, _Out_ PW32K_RGN Result, _In_ BOOL Erase);
VOID W32kResetScrollPainted(_Inout_ PW32K_WINDOW Window);
VOID W32kDrawNcScrollBars(_Inout_ PW32K_WINDOW Window, _In_ HDC Dc, _In_ BOOLEAN Horizontal, _In_ BOOLEAN Vertical);
VOID W32kHandleScrollEvent(_Inout_ PW32K_WINDOW Window, _In_ INT Bar, _In_ UINT Message, _In_ POINT Point);
VOID W32kTrackScrollBar(_Inout_ PW32K_WINDOW Window, _In_ INT Bar, _In_ POINT Point);
VOID W32kInitWindowScrollBars(_Inout_ PW32K_WINDOW Window);
VOID W32kScrollNcMouseMove(_Inout_ PW32K_WINDOW Window, _In_ WPARAM HitTest, _In_ LPARAM Position);
VOID W32kScrollNcMouseLeave(_Inout_ PW32K_WINDOW Window);
BOOL W32kTrackMouseEventLocked(_Inout_ LPTRACKMOUSEEVENT Info);
BOOLEAN W32kDefGetTrackMessage(_In_ PW32K_THREAD W32Thread, _In_ UINT First, _In_ UINT Last, _Out_ PMSG Message);
VOID W32kDefDispatchTrackMessage(_In_ const MSG *Message);
BOOL NTAPI NtUserCreateCaret(_In_ HWND Handle, _In_opt_ HBITMAP Bitmap, _In_ INT Width, _In_ INT Height);
BOOL NTAPI NtUserSetCaretPos(_In_ INT X, _In_ INT Y);
BOOL NTAPI NtUserDestroyCaret(VOID);
BOOL NTAPI NtUserEnableWindow(_In_ HWND Handle, _In_ BOOL Enable);
BOOL NTAPI NtUserSetProp(_In_ HWND Handle, _In_ PCWSTR UserString, _In_opt_ HANDLE Data);
HANDLE NTAPI NtUserGetProp(_In_ HWND Handle, _In_ PCWSTR UserString);
HANDLE W32kGetWindowProperty(_In_ HWND Handle, _In_ PCWSTR UserString);
BOOL NTAPI NtUserRegisterHotKey(_In_opt_ HWND Window, _In_ INT Id, _In_ UINT Modifiers, _In_ UINT VirtualKey);
BOOL NTAPI NtUserSetWindowPos(_In_ HWND Handle, _In_opt_ HWND InsertAfter, _In_ INT X, _In_ INT Y, _In_ INT Width, _In_ INT Height, _In_ UINT Flags);
VOID W32kTrackMouseMenuBar(_In_ PW32K_WINDOW Window, _In_ INT HitTest, _In_ INT X, _In_ INT Y);
VOID W32kTrackKeyboardMenuBar(_In_ PW32K_WINDOW Window, _In_ WPARAM WParam, _In_ WCHAR Character);
INT W32kTrackPopupMenu(_In_ HMENU Handle, _In_ UINT Flags, _In_ INT X, _In_ INT Y, _In_ HWND OwnerHandle,
                       _In_opt_ const RECT *Exclude);
VOID W32kCalculatePopupPosition(_In_ const POINT *Anchor, _In_ const SIZE *Size, _In_ UINT Flags,
                                _In_opt_ const RECT *Exclude, _Out_ PRECT Position);
VOID W32kEndMenuForWindow(_In_ PW32K_WINDOW Window);
VOID W32kEndMenuIfActive(_In_ HWND Handle);
HMENU W32kActiveMenu(VOID);
HWND W32kCreateNamedClassWindow(_In_ PUNICODE_STRING ClassName, _In_opt_ PCWSTR WindowName, _In_ DWORD Style, _In_ INT Width, _In_ INT Height);
HWND W32kCreateSystemClassWindow(_In_ RTL_ATOM Atom, _In_ DWORD ExStyle, _In_ DWORD Style, _In_opt_ HWND Parent, _In_opt_ HINSTANCE Instance, _In_opt_ PVOID Parameters);
BOOLEAN W32kShowCaretLocked(_In_opt_ HWND Handle, _In_ BOOLEAN Show);

BOOL APIENTRY NtGdiPatBlt(_In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Width, _In_ INT Height, _In_ DWORD Rop);
DWORD APIENTRY NtGdiSetLayout(_In_ HDC Handle, _In_ LONG Origin, _In_ DWORD Layout);
HDC APIENTRY NtGdiCreateCompatibleDC(_In_opt_ HDC Handle);
HGDIOBJ APIENTRY NtGdiSelectBrush(_In_ HDC Handle, _In_ HBRUSH BrushHandle);
HGDIOBJ APIENTRY NtGdiSelectPen(_In_ HDC Handle, _In_ HPEN PenHandle);
HGDIOBJ APIENTRY NtGdiSelectBitmap(_In_ HDC Handle, _In_ HBITMAP BitmapHandle);
BOOL APIENTRY NtGdiBitBlt(_In_ HDC TargetHandle, _In_ INT TargetX, _In_ INT TargetY, _In_ INT Width, _In_ INT Height, _In_opt_ HDC SourceHandle, _In_ INT SourceX, _In_ INT SourceY, _In_ DWORD Rop, _In_ DWORD BackColor, _In_ FLONG Flags);
BOOL APIENTRY NtGdiAlphaBlend(_In_ HDC TargetHandle, _In_ LONG TargetX, _In_ LONG TargetY, _In_ LONG TargetWidth, _In_ LONG TargetHeight, _In_ HDC SourceHandle, _In_ LONG SourceX, _In_ LONG SourceY, _In_ LONG SourceWidth, _In_ LONG SourceHeight, _In_ BLENDFUNCTION Function, _In_opt_ HANDLE ColorTransform);
BOOL APIENTRY NtGdiTransparentBlt(_In_ HDC TargetHandle, _In_ INT TargetX, _In_ INT TargetY, _In_ INT TargetWidth, _In_ INT TargetHeight, _In_ HDC SourceHandle, _In_ INT SourceX, _In_ INT SourceY, _In_ INT SourceWidth, _In_ INT SourceHeight, _In_ COLORREF TransparentColor);
HDC NTAPI NtUserGetDCEx(_In_opt_ HWND WindowHandle, _In_opt_ HANDLE ClipRegion, _In_ ULONG Flags);
INT NTAPI NtUserReleaseDC(_In_ HDC Handle);
W32KBASEAPI BOOL APIENTRY NtGdiDeleteObjectApp(_In_ HANDLE Object);
W32KBASEAPI BOOL APIENTRY NtGdiMakeObjectXferable(_In_ HANDLE Handle, _In_ DWORD ProcessId);
HBRUSH APIENTRY NtGdiCreateSolidBrush(_In_ COLORREF Color, _In_opt_ HBRUSH Reuse);
HPEN APIENTRY NtGdiCreatePen(_In_ INT Style, _In_ INT Width, _In_ COLORREF Color, _In_opt_ HBRUSH Brush);
INT APIENTRY NtGdiSaveDC(_In_ HDC Handle);
BOOL APIENTRY NtGdiRestoreDC(_In_ HDC Handle, _In_ INT Level);
INT APIENTRY NtGdiIntersectClipRect(_In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);
INT APIENTRY NtGdiExcludeClipRect(_In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);
BOOL APIENTRY NtGdiMoveTo(_In_ HDC Handle, _In_ INT X, _In_ INT Y, _Out_opt_ LPPOINT Previous);
BOOL APIENTRY NtGdiLineTo(_In_ HDC Handle, _In_ INT X, _In_ INT Y);
BOOL APIENTRY NtGdiRoundRect(_In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom, _In_ INT EllipseWidth, _In_ INT EllipseHeight);
BOOL APIENTRY NtGdiRectangle(_In_ HDC Handle, _In_ INT Left, _In_ INT Top, _In_ INT Right, _In_ INT Bottom);

NTSTATUS W32kCallClient(_In_ W32K_CALLBACK Callback, _In_reads_bytes_(Length) PVOID Arguments, _In_ ULONG Length, _Out_opt_ PVOID *Result, _Out_opt_ PULONG ResultLength);

/* defwnd.c */
LRESULT W32kDefWindowProc(_Inout_ PW32K_WINDOW Window, _In_ UINT Message, _In_ WPARAM WParam, _In_ LPARAM LParam, _In_ BOOLEAN Ansi, _In_ BOOLEAN KernelLParam);
