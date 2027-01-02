/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What win32kbase.sys offers the other drivers of the graphical subsystem
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "w32kshared.h"
#include "w32ksession.h"

#ifdef _W32KBASE_
#define W32KBASEAPI
#else
#define W32KBASEAPI DECLSPEC_IMPORT
#endif

typedef enum _W32K_USER_TYPE
{
    W32kUserFree = 0,
    W32kUserWindow,
    W32kUserMenu,
    W32kUserCursor,
    W32kUserHook,
    W32kUserCallProc,
    W32kUserAccelerator,
    W32kUserMonitor,
    W32kUserKeyboardLayout,
    W32kUserWindowPos,
    W32kUserRawInput,
    W32kUserRawDevice,
    W32kUserWinEventHook,
    W32kUserInputContext,
    W32kUserClipData,
    W32kUserTimer,
    W32kUserTypeCount
} W32K_USER_TYPE;

typedef struct _W32K_USER_OBJECT
{
    HANDLE Handle;
    LONG References;
    ULONG Flags;
    PVOID Owner;
} W32K_USER_OBJECT, *PW32K_USER_OBJECT;

#define W32K_USER_OBJECT_DESTROYED 0x00000001UL

typedef struct _W32K_GDI_OBJECT
{
    HANDLE Handle;
    LONG References;
    LONG Flags;
    LONG Selections;
    HANDLE OwnerProcessId;
} W32K_GDI_OBJECT, *PW32K_GDI_OBJECT;

#define W32K_GDI_OBJECT_DELETE_PENDING 0x00000001L

#define W32K_GDI_CREATE_PUBLIC 0x00000001UL
#define W32K_GDI_CREATE_SYSTEM 0x00000002UL
#define W32K_GDI_CREATE_ENGINE 0x00000004UL
#define W32K_GDI_CREATE_MEMORY_DC 0x00000008UL

W32KBASEAPI NTSTATUS NTAPI W32kAddFixedAtoms(_Inout_ PVOID Table, _In_reads_(Count) const PCWSTR *Names, _In_ ULONG Count);

typedef VOID (NTAPI *PW32K_GDI_CLEANUP)(_Inout_ PW32K_GDI_OBJECT Object);
typedef VOID (NTAPI *PW32K_USER_CLEANUP)(_Inout_ PW32K_USER_OBJECT Object);

typedef struct _W32K_WINSTA W32K_WINSTA, *PW32K_WINSTA;

typedef struct _W32K_DESKTOP
{
    ULONG SessionId;
    ULONG Flags;
    PW32K_WINSTA WindowStation;
    LIST_ENTRY WindowStationLink;
    /* On the session's list exactly while WindowStationLink is on the list of the window station */
    LIST_ENTRY SessionLink;
    ULONG HeapSize;
    ULONG DesktopId;
    UNICODE_STRING Name;
    PVOID HeapSection;
    PVOID HeapBase;
    PVOID Heap;
    PW32K_DESKTOP_INFO Info;
    PVOID FullState;
    BOOLEAN Closed;
} W32K_DESKTOP, *PW32K_DESKTOP;

typedef struct _W32K_PROCESS
{
    PEPROCESS Process;
    ULONG Flags;
    PW32K_WINSTA WindowStation;
    HANDLE WindowStationHandle;
    HANDLE WindowStationDuplicate;
    ACCESS_MASK WindowStationAccess;
    LIST_ENTRY SessionLink;
    LIST_ENTRY Threads;
    PVOID DxgProcess;
    PVOID FullState;
    PVOID UserHandles;
    LIST_ENTRY DesktopViews;
    PVOID GdiState;
    PW32K_DESKTOP StartupDesktop;
    HANDLE StartupDesktopHandle;
    /* The desktop handles CreateDesktop and OpenDesktop gave out: only CloseDesktop closes them */
    LIST_ENTRY DesktopHandles;
    PVOID CompositionState;
    ULONG UserObjects;
    ULONG SharedPrimaryLockCount;
    struct
    {
        LUID AdapterLuid;
        UINT VidPnSourceId;
    } SharedPrimaryLocks[8];
} W32K_PROCESS, *PW32K_PROCESS;

#define W32K_PROCESS_CONNECTED 0x00000001UL
#define W32K_PROCESS_CSRSS 0x00000002UL
#define W32K_PROCESS_TIMERPROC_EXCEPTIONS 0x00000004UL
#define W32K_PROCESS_LIGHT_COLORS 0x00000008UL
#define W32K_PROCESS_LEGACY_IMAGE 0x00000010UL

typedef struct _W32K_THREAD_LOCK
{
    struct _W32K_THREAD_LOCK *Next;
    PVOID Object;
} W32K_THREAD_LOCK, *PW32K_THREAD_LOCK;

typedef VOID (NTAPI *PW32K_LOCK_RELEASE)(_In_ PVOID Object);

/* Pool or state a thread holds across a call to user mode; it is freed or released when the thread dies inside the call */
typedef struct _W32K_POOL_LOCK
{
    struct _W32K_POOL_LOCK *Next;
    PVOID Pool;
    ULONG Tag;
    PW32K_LOCK_RELEASE Release;
} W32K_POOL_LOCK, *PW32K_POOL_LOCK;

typedef struct _W32K_KBD_LAYOUT *PW32K_KBD_LAYOUT;

typedef struct _W32K_THREAD
{
    PETHREAD Thread;
    PW32K_PROCESS Process;
    LIST_ENTRY ProcessLink;
    PW32K_DESKTOP Desktop;
    HANDLE DesktopHandle;
    PVOID FullState;
    PW32K_THREAD_LOCK ThreadLocks;
    PW32K_POOL_LOCK PoolLocks;
    PW32K_KBD_LAYOUT KeyboardLayout;
    WCHAR DeadChar;
} W32K_THREAD, *PW32K_THREAD;

/* The desktop wallpaper of the session user: its file and the Control Panel\Desktop style values */
typedef struct _W32K_WALLPAPER_SETTINGS
{
    WCHAR Path[MAX_PATH];
    LONG Style;
    LONG Tile;
} W32K_WALLPAPER_SETTINGS, *PW32K_WALLPAPER_SETTINGS;

#define W32K_POWER_VALUE_MAX 64
/* A power setting for the programs that asked for it: its new value, or with a cookie the value one of them starts with */
#define W32K_POWER_REQUEST_SETTING 0x101

typedef struct _W32K_POWER_REQUEST
{
    LIST_ENTRY Link;
    ULONG Event;
    ULONG_PTR Code;
    ULONG_PTR Argument;
    /* The kernel waits on this event for a W32_POWER_TASK, whose request belongs to the waiter */
    PKEVENT Done;
    GUID Setting;
    ULONG Cookie;
    BOOLEAN HasValue;
    ULONG Length;
    ULONG64 Value[W32K_POWER_VALUE_MAX / sizeof(ULONG64)];
} W32K_POWER_REQUEST, *PW32K_POWER_REQUEST;

struct tagLOGFONTW;

/* The monitors before a change; Unplugged has a bit for each one whose display lost its monitor or its device */
typedef struct _W32K_OLD_MONITORS
{
    ULONG Count;
    ULONG Unplugged;
    W32K_MONITOR_VIEW Views[W32K_MAX_MONITORS];
} W32K_OLD_MONITORS, *PW32K_OLD_MONITORS;
C_ASSERT(W32K_MAX_MONITORS <= RTL_BITS_OF(ULONG));

typedef struct _W32K_FULL_CALLBACKS
{
    VOID (NTAPI *ThreadExit)(_Inout_ PW32K_THREAD W32Thread);
    VOID (NTAPI *ProcessExit)(_Inout_ PW32K_PROCESS W32Process);
    NTSTATUS (NTAPI *DesktopCreate)(_Inout_ PW32K_DESKTOP Desktop);
    VOID (NTAPI *DesktopDelete)(_Inout_ PW32K_DESKTOP Desktop);
    VOID (NTAPI *GdiProcessExit)(_Inout_ PW32K_PROCESS W32Process);
    VOID (NTAPI *SysColorsChanged)(_In_reads_(Count) const COLORREF *Colors, _In_reads_(Count) const COLORREF *LightColors, _In_ ULONG Count);
    BOOLEAN (NTAPI *GetDcEnumClip)(_In_ HDC Dc, _Out_ PPOINT Origin, _Out_ PRECT Clip);
    BOOLEAN (NTAPI *DeleteDc)(_In_ HDC Dc);
    VOID (NTAPI *WindowStationDelete)(_Inout_ PW32K_WINSTA WindowStation);
    HWND (NTAPI *TopLevelWindow)(_In_ HWND Window);
    VOID (NTAPI *FontSmoothingChanged)(_In_ ULONG Smoothing, _In_ ULONG Type, _In_ ULONG Orientation, _In_ ULONG Contrast);
    VOID (NTAPI *KeyboardLayoutChanged)(_In_ PW32K_THREAD W32Thread, _In_ HKL Layout, _In_ BOOLEAN Activated, _In_ BOOLEAN TellShell);
    VOID (NTAPI *KeyboardLayoutLeaving)(_In_ PW32K_THREAD W32Thread, _In_opt_ HKL Layout);
    VOID (NTAPI *WallpaperChanged)(_In_ const W32K_WALLPAPER_SETTINGS *Settings, _In_ BOOLEAN Load, _In_ UINT Flags);
    VOID (NTAPI *CursorSchemeChanged)(_In_ BOOLEAN DefaultUser);
    VOID (NTAPI *ImeHotKeysChanged)(_In_ BOOLEAN DefaultUser);
    VOID (NTAPI *SysColorsSet)(_In_ PW32K_DESKTOP Desktop);
    VOID (NTAPI *SettingChanged)(_In_ PW32K_DESKTOP Desktop, _In_ UINT Action, _In_ PCWSTR Area);
    VOID (NTAPI *KeyboardIndicatorsChanged)(_In_ USHORT Indicators);
    BOOLEAN (NTAPI *ThreadHoldsDesktop)(_In_ PW32K_THREAD W32Thread);
    VOID (NTAPI *ThreadDesktopChanged)(_In_ PW32K_THREAD W32Thread);
    VOID (NTAPI *InputDesktopSwitched)(_In_ PW32K_DESKTOP Desktop);
    VOID (NTAPI *DisplayModeChanged)(_In_ PW32K_DESKTOP Desktop, _In_ ULONG BitsPerPixel, _In_ BOOLEAN DepthChanged, _In_ ULONG Width, _In_ ULONG Height, _In_opt_ const W32K_OLD_MONITORS *Old);
    BOOLEAN (NTAPI *WindowScreenRect)(_In_ HWND Window, _Out_ PRECT Rect);
    BOOLEAN (NTAPI *PrivateSystemParameter)(_In_ UINT Action, _Inout_updates_bytes_(Size) PVOID Buffer, _In_ ULONG Size);
    VOID (NTAPI *PointerMoved)(_In_ BOOLEAN DisplayChanged);
    BOOLEAN (NTAPI *MeasureFont)(_In_ const struct tagLOGFONTW *Font, _Out_ PLONG Height, _Out_ PLONG AverageWidth);
    VOID (NTAPI *FrameMetricsChanged)(_In_ PW32K_DESKTOP Desktop, _In_ INT Caption, _In_ INT Menu, _In_ INT Border);
    VOID (NTAPI *DisplayScaleChanged)(_In_ PW32K_DESKTOP Desktop, _In_ ULONG BitsPerPixel);
    VOID (NTAPI *CompositionTargetChanged)(_In_opt_ HWND TopLevel);
    VOID (NTAPI *CompositionContentTaken)(VOID);
    NTSTATUS (NTAPI *DcPdev)(_In_ HDC Dc, _Outptr_ PVOID *Pdev);
    NTSTATUS (NTAPI *WindowPresentState)(_In_ HWND Window);
    VOID (NTAPI *CompositionRefresh)(VOID);
    ULONG (NTAPI *CallerVirtualDpi)(VOID);
    BOOLEAN (NTAPI *GpuOutputPresent)(_Inout_ HWND *Window, _In_ const RECT *Source, _In_ const RECT *Destination, _Out_ PULONG VidPnSourceId);
    VOID (NTAPI *WindowStationLeaving)(_In_ PW32K_PROCESS W32Process);
} W32K_FULL_CALLBACKS, *PW32K_FULL_CALLBACKS;

W32KBASEAPI NTSTATUS NTAPI W32kBaseInitialize(_In_ PDRIVER_OBJECT DriverObject);
W32KBASEAPI NTSTATUS NTAPI W32kCreateSessionArea(_In_reads_(Count) const PCW32K_SESSION_PART *Parts, _In_ ULONG Count, _Inout_ PULONG Size, _In_ ULONG Tag, _Outptr_ PVOID *Created);
W32KBASEAPI VOID NTAPI W32kRegisterFullCallbacks(_In_ const W32K_FULL_CALLBACKS *Callbacks);
W32KBASEAPI VOID NTAPI W32kRegisterUserCleanup(_In_ W32K_USER_TYPE Type, _In_ PW32K_USER_CLEANUP Cleanup);
W32KBASEAPI PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID);
W32KBASEAPI BOOLEAN NTAPI W32kIsInputDesktop(_In_ PVOID Desktop);
W32KBASEAPI BOOLEAN NTAPI W32kHasWindowStationAccess(_In_ ACCESS_MASK Access);
W32KBASEAPI BOOLEAN NTAPI W32kIsOnInteractiveStation(VOID);
W32KBASEAPI BOOLEAN NTAPI W32kIsOnInputDesktop(VOID);
W32KBASEAPI HKL NTAPI W32kActivateKeyboardLayoutLocked(_In_ PW32K_THREAD W32Thread, _In_ HKL Handle, _In_ UINT Flags);
W32KBASEAPI PW32K_DESKTOP NTAPI W32kNextDesktop(_In_ PW32K_DESKTOP Desktop);
W32KBASEAPI VOID NTAPI W32kSetForegroundLayout(_In_ HKL Layout);
W32KBASEAPI VOID NTAPI W32kSetNewThreadLayout(_In_ HKL Layout);
W32KBASEAPI HKL NTAPI W32kThreadLayoutHandle(_In_ PW32K_THREAD W32Thread);

typedef enum _W32K_LAYOUT_FILTER
{
    W32kLayoutOtherLanguage,
    W32kLayoutSameLanguage,
    W32kLayoutAny
} W32K_LAYOUT_FILTER;

W32KBASEAPI HKL NTAPI W32kNextLayoutLocked(_In_ PW32K_THREAD W32Thread, _In_ BOOLEAN Forward, _In_ W32K_LAYOUT_FILTER Filter);

/* The keys that switch the input layout with Shift, as the Language Hotkey and Layout Hotkey values number them */
#define W32K_TOGGLE_LEFT_ALT 1u
#define W32K_TOGGLE_CONTROL 2u
W32KBASEAPI ULONG NTAPI W32kGetLayoutToggleKey(_In_ BOOLEAN Language);
W32KBASEAPI VOID NTAPI W32kSyncForegroundLayout(_In_ PW32K_THREAD W32Thread);
W32KBASEAPI PVOID *NTAPI W32kWindowStationFullState(_In_ PW32K_WINSTA WindowStation);
W32KBASEAPI PVOID NTAPI W32kWindowStationAtomTable(_In_ PW32K_WINSTA WindowStation);
W32KBASEAPI NTSTATUS NTAPI W32kSetWindowStationUser(_In_ HANDLE Handle, _In_ const LUID *Luid, _In_reads_bytes_opt_(SidLength) PSID Sid, _In_ ULONG SidLength);
W32KBASEAPI VOID NTAPI W32kQueryWindowStationLogon(_In_ PW32K_WINSTA WindowStation, _Out_ PBOOLEAN UserLoggedOn, _Out_ PBOOLEAN Locked);
W32KBASEAPI NTSTATUS NTAPI W32kBaseCalloutDispatch(_In_opt_ PVOID Context, _In_opt_ PVOID Operation, _In_opt_ PVOID Parameters);
W32KBASEAPI VOID NTAPI W32kBaseSetServiceTable(_In_reads_(Count) PULONG_PTR Services, _In_reads_(Count) PUCHAR Arguments, _In_reads_(Count) const PCSTR *Names, _In_ ULONG Count);

W32KBASEAPI VOID NTAPI W32kEnterUserExclusive(VOID);
W32KBASEAPI VOID NTAPI W32kEnterUserShared(VOID);
W32KBASEAPI VOID NTAPI W32kLeaveUser(VOID);
W32KBASEAPI BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID);
W32KBASEAPI ULONG NTAPI W32kLeaveUserForCallout(VOID);
W32KBASEAPI VOID NTAPI W32kEnterUserAfterCallout(_In_ ULONG Depth);
W32KBASEAPI BOOLEAN NTAPI W32kIsUserLocked(VOID);
W32KBASEAPI LONG NTAPI W32kGetSystemMetric(_In_ INT Index);
W32KBASEAPI LONG NTAPI W32kGetLogicalSystemMetric(_In_ INT Index);
W32KBASEAPI LONG NTAPI W32kGetSystemMetricForDpi(_In_ INT Index, _In_ ULONG Dpi);
W32KBASEAPI ULONG NTAPI W32kSnapshotDisplayDesktopsLocked(_Outptr_result_maybenull_ PW32K_DESKTOP **Desktops, _Out_ PW32K_DESKTOP *Fallback);
W32KBASEAPI VOID NTAPI W32kReleaseDisplayDesktops(_In_opt_ PW32K_DESKTOP *Desktops, _In_ ULONG Count, _In_ PW32K_DESKTOP *Fallback);
W32KBASEAPI PW32K_POWER_REQUEST NTAPI W32kDequeuePowerRequest(VOID);
W32KBASEAPI VOID NTAPI W32kCompletePowerRequest(_In_ PW32K_POWER_REQUEST Request);
W32KBASEAPI VOID NTAPI W32kQueuePowerSetting(_In_ const GUID *Setting, _In_ ULONG Cookie, _In_reads_bytes_opt_(Length) const VOID *Value, _In_ ULONG Length);
W32KBASEAPI NTSTATUS NTAPI W32kWatchPowerSetting(_In_ const GUID *Setting, _Outptr_ PVOID *Registration);
W32KBASEAPI ULONG NTAPI W32kGetConsoleDisplayState(VOID);
W32KBASEAPI VOID NTAPI W32kSetConsoleDisplayState(_In_ ULONG State);
W32KBASEAPI VOID NTAPI W32kRequestConsoleDisplayState(_In_ ULONG State);

W32KBASEAPI VOID NTAPI W32kSetCompositor(_In_opt_ PEPROCESS Process);
W32KBASEAPI NTSTATUS NTAPI W32kDCompositionCall(_In_ PVOID Request);
W32KBASEAPI VOID NTAPI W32kDCompositionDisconnectProcess(_In_ PEPROCESS Process);
W32KBASEAPI VOID NTAPI W32kDCompositionWindowDestroyed(_In_ HWND Window);
W32KBASEAPI ULONG NTAPI W32kDCompositionQueryWindowTargets(_In_ HWND TopLevel);
W32KBASEAPI HWND NTAPI W32kDCompositionNextTargetWindow(_In_ HWND TopLevel, _Inout_ PULONG BindingId);
W32KBASEAPI BOOLEAN NTAPI W32kDCompositionHasPending(VOID);
W32KBASEAPI NTSTATUS NTAPI W32kValidateDxShareOwner(_In_ const LUID *AdapterLuid, _In_ ULONG GlobalShare);
W32KBASEAPI NTSTATUS NTAPI W32kResolveDxShare(_In_ HANDLE Handle, _Out_ PULONG GlobalShare);
W32KBASEAPI NTSTATUS NTAPI W32kQueryDisplaySource(_In_ PCWSTR DeviceName, _Out_ LUID *AdapterLuid, _Out_ ULONG *VidPnSourceId);
struct _RXGK_FLIP_REQUEST;
W32KBASEAPI NTSTATUS NTAPI W32kSendFlipRequest(_In_ struct _RXGK_FLIP_REQUEST *Request);
W32KBASEAPI NTSTATUS NTAPI W32kSetCompositorSourceOwner(_In_ const LUID *AdapterLuid, _In_ ULONG VidPnSourceId, _In_ HANDLE ProcessId, _In_ ULONG_PTR Window, _In_ ULONGLONG Generation, _In_ ULONG Width, _In_ ULONG Height, _In_ BOOLEAN Claim);
W32KBASEAPI BOOLEAN NTAPI W32kDCompositionHasInputRegions(VOID);
W32KBASEAPI BOOLEAN NTAPI W32kDCompositionInputSinkLuidFromPoint(_In_ HWND Window, _In_ BOOLEAN Topmost, _In_ LONG X, _In_ LONG Y, _Out_ PLUID Luid);
W32KBASEAPI BOOLEAN NTAPI W32kDCompositionInputFromPoint(_In_ HWND Window, _In_ BOOLEAN Topmost, _In_ LONG X, _In_ LONG Y, _Out_ HWND *SinkWindow, _Out_writes_(16) ULONG *Transform);

W32KBASEAPI VOID NTAPI W32kSetLastError(_In_ ULONG Error);
W32KBASEAPI VOID NTAPI W32kSetLastNtError(_In_ NTSTATUS Status);

W32KBASEAPI PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID);
W32KBASEAPI PW32K_THREAD NTAPI W32kGetCurrentThread(VOID);
W32KBASEAPI NTSTATUS NTAPI W32kLookupSessionThread(_In_ DWORD ThreadId, _Outptr_ PETHREAD *Thread);

W32KBASEAPI PVOID NTAPI W32kCreateUserObject(_In_ W32K_USER_TYPE Type, _In_ SIZE_T Size, _In_opt_ PVOID Owner, _Out_ PHANDLE Handle);
W32KBASEAPI VOID NTAPI W32kMarkConsoleWindow(_In_ PW32K_USER_OBJECT Object);
W32KBASEAPI PVOID NTAPI W32kFindDestroyedUserObject(_In_opt_ HANDLE Handle, _In_ W32K_USER_TYPE Type);
W32KBASEAPI PVOID NTAPI W32kValidateUserHandle(_In_opt_ HANDLE Handle, _In_ W32K_USER_TYPE Type);
W32KBASEAPI VOID NTAPI W32kReferenceUserObject(_In_ PVOID Object);
W32KBASEAPI VOID NTAPI W32kDereferenceUserObject(_In_ PVOID Object);
W32KBASEAPI VOID NTAPI W32kThreadLock(_In_ PVOID Object, _Out_ PW32K_THREAD_LOCK Lock);
W32KBASEAPI VOID NTAPI W32kThreadUnlock(_Inout_ PW32K_THREAD_LOCK Lock);
W32KBASEAPI VOID NTAPI W32kCleanupThreadLocks(_Inout_ PW32K_THREAD W32Thread);
W32KBASEAPI VOID NTAPI W32kPushPoolLock(_In_ PVOID Pool, _In_ ULONG Tag, _Out_ PW32K_POOL_LOCK Lock);
W32KBASEAPI VOID NTAPI W32kPushReleaseLock(_In_ PVOID Object, _In_ PW32K_LOCK_RELEASE Release, _Out_ PW32K_POOL_LOCK Lock);
W32KBASEAPI VOID NTAPI W32kPopAndFreePoolLock(_Inout_ PW32K_POOL_LOCK Lock);
W32KBASEAPI VOID NTAPI W32kDestroyUserObject(_In_ PVOID Object);
W32KBASEAPI ULONG NTAPI W32kCountUserObjects(_In_opt_ PEPROCESS Process);
W32KBASEAPI NTSTATUS NTAPI W32kQueryUserHandleOwner(_In_opt_ HANDLE Handle, _Out_ PHANDLE FullHandle, _Out_ PEPROCESS *OwnerProcess);
W32KBASEAPI NTSTATUS NTAPI W32kGrantJobUserHandle(_In_ struct _EJOB *Job, _In_ HANDLE Handle, _In_ BOOLEAN Grant);
W32KBASEAPI BOOLEAN NTAPI W32kIsJobRestricted(_In_ ULONG Restriction);

W32KBASEAPI VOID NTAPI W32kSetUserObjectView(_In_ PVOID Object, _In_opt_ PW32K_DESKTOP Desktop, _In_opt_ PVOID View);
W32KBASEAPI NTSTATUS NTAPI W32kMapUserObjectView(_In_opt_ HANDLE Handle, _Out_ PVOID *ClientAddress);
W32KBASEAPI VOID NTAPI W32kDisownUserObject(_In_ PVOID Object);

/* The system cursors, in the order of the Windows 11 system cursor table */
typedef enum _W32K_SYSTEM_CURSOR
{
    W32kSystemCursorArrow,
    W32kSystemCursorIBeam,
    W32kSystemCursorWait,
    W32kSystemCursorCross,
    W32kSystemCursorUp,
    W32kSystemCursorSizeNwse,
    W32kSystemCursorSizeNesw,
    W32kSystemCursorSizeWe,
    W32kSystemCursorSizeNs,
    W32kSystemCursorSizeAll,
    W32kSystemCursorNo,
    W32kSystemCursorAppStarting,
    W32kSystemCursorHelp,
    W32kSystemCursorHand,
    W32kSystemCursorCount
} W32K_SYSTEM_CURSOR;

/* The input state threads share: one per thread until AttachThreadInput joins them */
typedef struct _W32K_CARET
{
    PW32K_USER_OBJECT Window;
    HANDLE Bitmap;
    RECT Rect;
    LONG Hide;
    BOOLEAN On;
} W32K_CARET, *PW32K_CARET;

typedef struct _W32K_INPUT_QUEUE
{
    LONG Threads;
    LONG Locks;
    PW32K_USER_OBJECT Cursor;
    LONG CursorLevel;
    PW32K_USER_OBJECT Active;
    PW32K_USER_OBJECT Focus;
    PW32K_USER_OBJECT Capture;
    PW32K_USER_OBJECT MenuOwner;
    PW32K_USER_OBJECT MoveSize;
    /* The focus was taken away while a window was active: the next active window has to ask for it */
    BOOLEAN FocusEmptied;
    /* The window an activation from another queue is on its way to */
    HWND Activating;
    /* The window that was active before the active one, or before the queue lost its active window */
    HWND PreviousActive;
    W32K_CARET Caret;
    LIST_ENTRY Messages;
    UCHAR KeyState[256];
    /* The keyboard as the last look at it left the state above */
    UCHAR KeyStateSync[256];
    /* The KeyStateGeneration the queue last followed the keyboard at */
    LONG KeyStateSyncGeneration;
} W32K_INPUT_QUEUE, *PW32K_INPUT_QUEUE;

/* The keyboard after the event of an input message, for the keys the event moved; 0 is no key */
typedef struct _W32K_KEY_CHANGE
{
    UCHAR Keys[2];
    UCHAR States[2];
} W32K_KEY_CHANGE, *PW32K_KEY_CHANGE;

#define W32K_KEY_DOWN 0x80
#define W32K_KEY_TOGGLED 0x01

W32KBASEAPI PW32K_INPUT_QUEUE NTAPI W32kAllocInputQueue(VOID);
W32KBASEAPI VOID NTAPI W32kReleaseInputQueue(_In_ PW32K_INPUT_QUEUE Queue);
W32KBASEAPI VOID NTAPI W32kLockInputQueue(_Inout_ PW32K_INPUT_QUEUE Queue, _Out_ PW32K_POOL_LOCK Lock);
W32KBASEAPI VOID NTAPI W32kUnlockInputQueue(_Inout_ PW32K_POOL_LOCK Lock);
W32KBASEAPI PVOID NTAPI W32kSetQueueCursor(_Inout_ PW32K_INPUT_QUEUE Queue, _In_opt_ PVOID Cursor);
W32KBASEAPI VOID NTAPI W32kSetQueueWindow(_Inout_ PW32K_USER_OBJECT *Slot, _In_opt_ PVOID Window);
W32KBASEAPI PW32K_INPUT_QUEUE NTAPI W32kGetForegroundInputQueue(VOID);
W32KBASEAPI UCHAR NTAPI W32kSpecificKey(_In_ UCHAR Vk, _In_ BOOLEAN Right);
W32KBASEAPI BOOLEAN NTAPI W32kIsAsyncKeyLocked(_In_ UCHAR Vk);
W32KBASEAPI VOID NTAPI W32kEndKeyMode(_Inout_opt_ PW32K_INPUT_QUEUE Queue, _In_ UCHAR Vk);
W32KBASEAPI VOID NTAPI W32kUpdateAsyncKeyState(_In_ UCHAR Vk, _In_ UCHAR Specific, _In_ BOOLEAN Down);
W32KBASEAPI BOOLEAN NTAPI W32kIsAsyncKeyDown(_In_ UCHAR Vk);
W32KBASEAPI USHORT NTAPI W32kGetKeyboardIndicators(VOID);
W32KBASEAPI VOID NTAPI W32kSetKeyboardIndicators(_In_ USHORT Indicators);
W32KBASEAPI VOID NTAPI W32kUpdateLastInputTime(_In_ BOOLEAN Mouse);
W32KBASEAPI BOOLEAN NTAPI W32kLastInputWasMouse(VOID);
W32KBASEAPI ULONG NTAPI W32kGetLastInputTime(VOID);
W32KBASEAPI SHORT NTAPI W32kGetAsyncKeyState(_In_ UCHAR Vk);
W32KBASEAPI VOID NTAPI W32kSyncKeyState(_Inout_ PW32K_INPUT_QUEUE Queue);
W32KBASEAPI VOID NTAPI W32kSetKeyStates(_Inout_ PW32K_INPUT_QUEUE Queue, _In_reads_(256) const UCHAR *State);
W32KBASEAPI SHORT NTAPI W32kGetKeyState(_In_ PW32K_INPUT_QUEUE Queue, _In_ UCHAR Vk);
W32KBASEAPI INT NTAPI W32kToUnicode(_In_ PW32K_THREAD W32Thread, _In_ UINT VirtualKey, _In_ UINT Scan, _In_reads_(256) const UCHAR *State, _Out_writes_(8) PWCHAR Buffer, _In_ UINT Flags);
W32KBASEAPI UCHAR NTAPI W32kNlsKeyFunction(_In_opt_ PW32K_THREAD W32Thread, _In_ UCHAR Vk, _In_ BOOLEAN Down, _Out_ PUCHAR Param);
W32KBASEAPI UCHAR NTAPI W32kVkFromScan(_In_opt_ PW32K_THREAD W32Thread, _In_ USHORT Scan, _In_ BOOLEAN Extended);
W32KBASEAPI BOOLEAN NTAPI W32kGetThreadLayoutName(_In_ PW32K_THREAD W32Thread, _Out_writes_(KL_NAMELENGTH) PWCHAR Name);
W32KBASEAPI VOID NTAPI W32kGetKeyChange(_In_ UCHAR Vk, _In_ UCHAR Specific, _Out_ PW32K_KEY_CHANGE Change);
W32KBASEAPI VOID NTAPI W32kUpdateKeyStateForMessage(_Inout_ PW32K_INPUT_QUEUE Queue, _In_ UINT Message, _In_ WPARAM WParam, _In_ UCHAR Specific, _In_ const W32K_KEY_CHANGE *Change);
W32KBASEAPI VOID NTAPI W32kSetForegroundInputQueue(_In_opt_ PW32K_INPUT_QUEUE Queue);
W32KBASEAPI PVOID NTAPI W32kGetSystemCursor(_In_ W32K_SYSTEM_CURSOR Index);
W32KBASEAPI BOOLEAN NTAPI W32kInstallSystemCursor(_In_ W32K_SYSTEM_CURSOR Index, _In_ PVOID Cursor);
W32KBASEAPI VOID NTAPI W32kGetCursorState(_Out_ PULONG Flags, _Out_ PHANDLE Cursor, _Out_ PPOINT Position);
W32KBASEAPI VOID NTAPI W32kSetPointerQueue(_In_opt_ PW32K_INPUT_QUEUE Queue);
W32KBASEAPI PW32K_INPUT_QUEUE NTAPI W32kGetPointerQueue(VOID);
W32KBASEAPI VOID NTAPI W32kSetCursorSuppressed(_In_ BOOLEAN Suppressed);
W32KBASEAPI VOID NTAPI W32kMouseInputShowsCursor(_In_ BOOLEAN Moved);
W32KBASEAPI VOID NTAPI W32kLockCursorPosition(_In_opt_ const RECT *Rect);
W32KBASEAPI VOID NTAPI W32kEnableMouseForCursorSuppression(_In_ BOOLEAN Enable);
W32KBASEAPI BOOLEAN NTAPI W32kSetSystemCursorShown(_In_ BOOLEAN Shown);
W32KBASEAPI BOOLEAN NTAPI W32kSetCursorVanished(_In_ BOOLEAN Vanished);
W32KBASEAPI BOOLEAN NTAPI W32kUpdateScreenCursor(VOID);
W32KBASEAPI PVOID NTAPI W32kGetDrawnCursor(VOID);
W32KBASEAPI VOID NTAPI W32kGetCursorPosition(_Out_ PPOINT Position);
W32KBASEAPI VOID NTAPI W32kClampCursorPosition(_Inout_ PPOINT Point);
W32KBASEAPI VOID NTAPI W32kAccelerateMouseMove(_Inout_ PLONG DeltaX, _Inout_ PLONG DeltaY);
W32KBASEAPI BOOLEAN NTAPI W32kSetCursorPosition(_In_ LONG X, _In_ LONG Y);
W32KBASEAPI UINT NTAPI W32kGetDoubleClickTime(VOID);
W32KBASEAPI UINT NTAPI W32kGetCaretBlinkTime(VOID);
W32KBASEAPI VOID NTAPI W32kSetCaretBlinkTime(_In_ UINT Time);
W32KBASEAPI PVOID NTAPI W32kAllocateDesktopHeap(_In_ PW32K_DESKTOP Desktop, _In_ SIZE_T Size);
W32KBASEAPI VOID NTAPI W32kFreeDesktopHeap(_In_ PW32K_DESKTOP Desktop, _In_ PVOID Block);
W32KBASEAPI ULONG NTAPI W32kDesktopHeapOffset(_In_ PW32K_DESKTOP Desktop, _In_ PVOID Block);

W32KBASEAPI PVOID NTAPI W32kCreateGdiObject(_In_ W32K_GDI_TYPE Type, _In_ SIZE_T Size, _In_ ULONG Flags, _Out_ PHANDLE Handle);
W32KBASEAPI PVOID NTAPI W32kCreateStockGdiObject(_In_ W32K_GDI_TYPE Type, _In_ SIZE_T Size, _In_ ULONG StockIndex, _Out_ PHANDLE Handle);
W32KBASEAPI PVOID NTAPI W32kGetStockGdiObject(_In_ ULONG StockIndex);
W32KBASEAPI BOOL NTAPI W32kSystemParametersInfo(_In_ UINT Action, _In_ UINT Param, _Inout_opt_ PVOID Buffer, _In_ UINT Flags, _In_ ULONG Dpi);
W32KBASEAPI VOID NTAPI W32kReloadSystemParameters(_In_ BOOLEAN DefaultUser);
struct tagNONCLIENTMETRICSW;
W32KBASEAPI VOID NTAPI W32kGetNonClientMetricsLocked(_Out_ struct tagNONCLIENTMETRICSW *Metrics, _In_ ULONG Dpi);
W32KBASEAPI ULONG NTAPI W32kGetSystemParameterLocked(_In_ UINT Action);
W32KBASEAPI ULONG NTAPI W32kGetLowLevelHooksTimeout(VOID);
typedef struct _W32K_IME_HOTKEY_SETTING
{
    DWORD Id;
    UINT Modifiers;
    UINT VirtualKey;
    HKL Layout;
} W32K_IME_HOTKEY_SETTING, *PW32K_IME_HOTKEY_SETTING;

W32KBASEAPI ULONG NTAPI W32kQueryImeHotKeys(_In_ BOOLEAN DefaultUser, _In_ ULONG Count, _Out_writes_to_(Count, return) PW32K_IME_HOTKEY_SETTING Settings);
W32KBASEAPI VOID NTAPI W32kQueryCursorScheme(_In_ BOOLEAN DefaultUser, _In_ ULONG Count, _In_reads_(Count) const PCWSTR *Names, _Out_writes_(Count * MAX_PATH) PWCHAR Paths);
W32KBASEAPI BOOLEAN NTAPI W32kGetMonitorRectsLocked(_In_ const RECT *Rect, _In_ ULONG Flags, _Out_ PRECT Monitor, _Out_ PRECT Work);
W32KBASEAPI BOOLEAN NTAPI W32kFindDisplayRectLocked(_In_ PCWSTR Device, _Out_ PRECT Monitor);
W32KBASEAPI ULONG NTAPI W32kGetDisplayTurnsLocked(_Out_ PULONG Turns);
W32KBASEAPI ULONG NTAPI W32kGetDisplayTurnLocked(_In_ PCWSTR Device);
W32KBASEAPI ULONG NTAPI W32kQueryMonitorAreas(_Out_writes_(Max) PRECT Monitors, _Out_writes_(Max) PRECT Work, _In_ ULONG Max);
W32KBASEAPI LONG NTAPI W32kNextCascadeOffset(_In_ const RECT *Rect, _In_ ULONG Flags, _In_ LONG Step, _In_ ULONG VirtualDpi);
W32KBASEAPI ULONG NTAPI W32kGetMonitorDpiLocked(_In_opt_ HMONITOR Monitor);
W32KBASEAPI ULONG NTAPI W32kGetRectDpiLocked(_In_ const RECT *Rect);
W32KBASEAPI BOOLEAN NTAPI W32kGetMonitorHandleRectsLocked(_In_ HMONITOR Monitor, _Out_ PRECT Rect, _Out_ PRECT Work);
W32KBASEAPI VOID NTAPI W32kGetVirtualScreenLocked(_Out_ PRECT Rect);
W32KBASEAPI BOOLEAN NTAPI W32kSessionOwnsConsole(VOID);
W32KBASEAPI COLORREF NTAPI W32kGetSysColor(_In_ INT Index);
W32KBASEAPI HBRUSH NTAPI W32kGetSysColorBrush(_In_ INT Index);
W32KBASEAPI BOOLEAN NTAPI W32kUsesLightColor(_In_ ULONG Index);
W32KBASEAPI BOOLEAN NTAPI W32kIsThemeActive(VOID);
W32KBASEAPI VOID NTAPI W32kSetDpiVirtualization(_In_ BOOLEAN Enable);
W32KBASEAPI ULONG NTAPI W32kGetVirtualDpi(VOID);
W32KBASEAPI HPEN NTAPI W32kGetSysColorPen(_In_ INT Index);
W32KBASEAPI VOID NTAPI W32kSetSystemColorObjects(_In_reads_(Count) const HBRUSH *Brushes, _In_reads_(Count) const HPEN *Pens, _In_reads_(Count) const HBRUSH *LightBrushes, _In_ ULONG Count);
W32KBASEAPI VOID NTAPI W32kSetDialogBaseUnits(_In_ ULONG Units);
W32KBASEAPI VOID NTAPI W32kPublishWindowProcHook(_In_ BOOLEAN Added);
W32KBASEAPI VOID NTAPI W32kKeyStateChanged(VOID);
W32KBASEAPI LONG NTAPI W32kGetKeyStateGeneration(VOID);
W32KBASEAPI VOID NTAPI W32kSetGdiUserPointer(_In_ PVOID Object, _In_opt_ PVOID UserPointer);
W32KBASEAPI VOID NTAPI W32kSetGdiOwner(_In_ PVOID Object, _In_opt_ HANDLE ProcessId);
W32KBASEAPI VOID NTAPI W32kRegisterGdiCleanup(_In_ W32K_GDI_TYPE Type, _In_ PW32K_GDI_CLEANUP Cleanup);
W32KBASEAPI PVOID NTAPI W32kReferenceGdiHandle(_In_opt_ HANDLE Handle, _In_ W32K_GDI_TYPE Type);
W32KBASEAPI VOID NTAPI W32kDereferenceGdiObject(_In_ PVOID Object);
W32KBASEAPI VOID NTAPI W32kSelectGdiObject(_In_ PVOID Object);
W32KBASEAPI VOID NTAPI W32kUnselectGdiObject(_In_ PVOID Object);
W32KBASEAPI BOOLEAN NTAPI W32kDeleteGdiHandle(_In_ HANDLE Handle, _In_ W32K_GDI_TYPE Type);
W32KBASEAPI BOOLEAN NTAPI W32kMarkGdiUndeletable(_In_ HANDLE Handle, _In_ W32K_GDI_TYPE Type, _In_ BOOLEAN Undeletable);
W32KBASEAPI ULONG NTAPI W32kCountGdiObjects(_In_opt_ HANDLE ProcessId);

/* A region: banded rectangles, one inline when there is only one */
typedef struct _W32K_RGN
{
    ULONG Count;
    ULONG Capacity;
    RECT Extents;
    PRECT Rects;
    RECT Inline;
} W32K_RGN, *PW32K_RGN;

typedef struct _W32K_REGION
{
    W32K_GDI_OBJECT Header;
    W32K_RGN Rgn;
} W32K_REGION, *PW32K_REGION;

W32KBASEAPI VOID NTAPI W32kLockRegions(VOID);
W32KBASEAPI VOID NTAPI W32kUnlockRegions(VOID);
W32KBASEAPI const RECT *NTAPI W32kRgnRects(_In_ const W32K_RGN *Rgn);
W32KBASEAPI VOID NTAPI W32kRgnInitialize(_Out_ PW32K_RGN Rgn);
W32KBASEAPI VOID NTAPI W32kRgnFree(_Inout_ PW32K_RGN Rgn);
W32KBASEAPI VOID NTAPI W32kRgnSetRect(_Inout_ PW32K_RGN Rgn, _In_ LONG Left, _In_ LONG Top, _In_ LONG Right, _In_ LONG Bottom);
W32KBASEAPI BOOLEAN NTAPI W32kRgnSetPenDisc(_Inout_ PW32K_RGN Rgn, _In_ LONG Width);
W32KBASEAPI BOOLEAN NTAPI W32kRgnSetRects(_Inout_ PW32K_RGN Rgn, _In_reads_(Count) const RECT *Rects, _In_ ULONG Count);
W32KBASEAPI BOOLEAN NTAPI W32kRgnSetPolyPolygon(_Inout_ PW32K_RGN Rgn, _In_reads_(Polygons) const ULONG *Counts, _In_ ULONG Polygons, _In_ const POINT *Points, _In_ ULONG PointCount, _In_ INT Mode);
W32KBASEAPI BOOLEAN NTAPI W32kRgnCopy(_Inout_ PW32K_RGN Dst, _In_ const W32K_RGN *Src);
W32KBASEAPI BOOLEAN NTAPI W32kRgnCombine(_Inout_ PW32K_RGN Dst, _In_ const W32K_RGN *A, _In_ const W32K_RGN *B, _In_ INT Mode);
W32KBASEAPI BOOLEAN NTAPI W32kRgnCombineRect(_Inout_ PW32K_RGN Dst, _In_ const W32K_RGN *A, _In_ LPCRECT Rect, _In_ INT Mode);
W32KBASEAPI VOID NTAPI W32kRgnOffset(_Inout_ PW32K_RGN Rgn, _In_ LONG X, _In_ LONG Y);
W32KBASEAPI VOID NTAPI W32kRgnMirror(_Inout_ PW32K_RGN Rgn, _In_ LONG Width);
W32KBASEAPI INT NTAPI W32kRgnComplexity(_In_ const W32K_RGN *Rgn);
struct _XFORM;
W32KBASEAPI BOOLEAN NTAPI W32kRgnTransform(_Inout_ PW32K_RGN Rgn, _In_ const W32K_RGN *Source, _In_ const struct _XFORM *Xform);
W32KBASEAPI BOOLEAN NTAPI W32kRgnPtIn(_In_ const W32K_RGN *Rgn, _In_ LONG X, _In_ LONG Y);
W32KBASEAPI BOOLEAN NTAPI W32kRgnRectIn(_In_ const W32K_RGN *Rgn, _In_ LPCRECT Rect);
W32KBASEAPI BOOLEAN NTAPI W32kRgnEqual(_In_ const W32K_RGN *A, _In_ const W32K_RGN *B);
W32KBASEAPI PW32K_REGION NTAPI W32kCreateRegion(_Out_ HRGN *Handle);
W32KBASEAPI PW32K_REGION NTAPI W32kReferenceRegion(_In_opt_ HRGN Handle);
W32KBASEAPI PKEVENT NTAPI W32kDisplayChangeEvent(VOID);
W32KBASEAPI VOID NTAPI W32kProcessDisplayChanges(VOID);
