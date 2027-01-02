/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window and class queries answered from the read-only shared USER views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winternl.h"
#include "ntuser.h"

#include <w32kshared.h>
#include "w32kclientp.h"

C_ASSERT(sizeof(struct ntuser_thread_info) == sizeof(W32K_THREAD_INFO));
C_ASSERT(FIELD_OFFSET(struct ntuser_thread_info, top_window) == FIELD_OFFSET(W32K_THREAD_INFO, TopWindow));
C_ASSERT(FIELD_OFFSET(struct ntuser_thread_info, msg_window) == FIELD_OFFSET(W32K_THREAD_INFO, MessageWindow));
C_ASSERT(FIELD_OFFSET(struct ntuser_thread_info, recursion_count) == FIELD_OFFSET(W32K_THREAD_INFO, RecursionCount));
C_ASSERT(FIELD_OFFSET(struct ntuser_thread_info, receive_flags) == FIELD_OFFSET(W32K_THREAD_INFO, ReceiveFlags));
C_ASSERT(sizeof(struct win_proc_params) == sizeof(W32K_WIN_PROC_PARAMS));
C_ASSERT(FIELD_OFFSET(struct win_proc_params, procA) == FIELD_OFFSET(W32K_WIN_PROC_PARAMS, ProcA));
C_ASSERT(FIELD_OFFSET(struct win_proc_params, procW) == FIELD_OFFSET(W32K_WIN_PROC_PARAMS, ProcW));
C_ASSERT(FIELD_OFFSET(struct win_proc_params, mapping) == FIELD_OFFSET(W32K_WIN_PROC_PARAMS, Mapping));
C_ASSERT(NtUserSendMessage == W32K_MESSAGE_CALL_SEND_MESSAGE);
C_ASSERT(NtUserGetDispatchParams == W32K_MESSAGE_CALL_GET_DISPATCH_PARAMS);
C_ASSERT(NtUserDefWindowProc == W32K_MESSAGE_CALL_DEF_WINDOW_PROC);

static
const W32K_CLIENT_INFO *
W32kClientInfo(VOID)
{
    const W32K_CLIENT_INFO *Info =
        (const W32K_CLIENT_INFO *)((const UCHAR *)NtUserGetThreadInfo() + W32K_CLIENT_INFO_OFFSET);

    /* The first call of a thread connects it to its desktop */
    if (Info->Version == 0)
        NtUserGetThreadState(0);
    return Info;
}

static
BOOLEAN
W32kClientMayUseHandle(
    HANDLE Handle)
{
    const UCHAR *Header = (const UCHAR *)NtUserGetThreadInfo();
    ULONG Offset = FIELD_OFFSET(W32K_CLIENT_HEADER, ThreadFlags);

    if (Header != (const UCHAR *)NtCurrentTeb()->Win32ClientInfo)
        Offset = W32K_CLIENT_THREAD_FLAGS_OFFSET64;
    return !(*(const ULONG *)(Header + Offset) & W32K_CLIENT_JOB_RESTRICTED) || NtUserValidateHandleSecure(Handle);
}

static
const W32K_USER_HANDLE_ENTRY *
W32kClientHandleEntry(
    HANDLE Handle,
    UCHAR Type)
{
    const W32K_CLIENT_INFO *Info = W32kClientInfo();
    const W32K_USER_SHARED_MEMORY *Shared;
    const W32K_USER_HANDLE_ENTRY *Entry;
    ULONG Index = W32K_USER_HANDLE_INDEX(Handle);
    USHORT Unique = W32K_USER_HANDLE_UNIQUE(Handle);

    if (Info->UserHandles == 0 || Index == 0 || Index >= W32K_USER_MAX_HANDLE_COUNT)
        return NULL;
    Shared = (const W32K_USER_SHARED_MEMORY *)(ULONG_PTR)Info->UserHandles;
    Entry = &Shared->Handles[Index];
    if (Entry->Type != Type || (Entry->Flags & W32K_USER_HANDLE_DESTROYED))
        return NULL;
    if (Unique != Entry->Unique && Unique != 0xFFFF && (Unique != 0 || sizeof(PVOID) != sizeof(ULONG)))
        return NULL;
    if (!W32kClientMayUseHandle(Handle))
        return NULL;
    return Entry;
}

const W32K_USER_HANDLE_ENTRY *
W32kClientWindowEntry(
    HWND Window)
{
    return W32kClientHandleEntry(Window, W32K_USER_TYPE_WINDOW);
}

const W32K_USER_SYSTEM_INFO *
W32kClientSystemInfo(VOID)
{
    const W32K_CLIENT_INFO *Info = W32kClientInfo();

    if (Info->UserHandles == 0)
        return NULL;
    return &((const W32K_USER_SHARED_MEMORY *)(ULONG_PTR)Info->UserHandles)->System;
}

/* The cached states of the calling thread, emptied when a key state changed; NULL when none may be kept */
static
PW32K_KEY_CACHE
W32kClientKeyCache(
    PLONG Generation)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    PW32K_KEY_CACHE Cache;

    *Generation = System != NULL ? ReadAcquire(&System->KeyStateGeneration) : 0;
    if (*Generation == 0)
        return NULL;
    Cache = (PW32K_KEY_CACHE)((PUCHAR)NtUserGetThreadInfo() + W32K_KEY_CACHE_OFFSET);
    if (Cache->Generation != *Generation)
    {
        RtlZeroMemory(Cache->States, sizeof(Cache->States));
        Cache->Generation = *Generation;
    }
    return Cache;
}

static
VOID
W32kClientCacheKey(
    PW32K_KEY_CACHE Cache,
    LONG Generation,
    UCHAR Vk,
    UCHAR Kind,
    UCHAR State)
{
    ULONG Slot = Vk % W32K_KEY_CACHE_SIZE;

    /* A hook that ran inside the call may have emptied the cache for a newer generation */
    if (Cache == NULL || Cache->Generation != Generation)
        return;
    if (Cache->Keys[Slot] != Vk)
        Cache->States[Slot] = 0;
    Cache->Keys[Slot] = Vk;
    Cache->States[Slot] = (Cache->States[Slot] & ~Kind) | State;
}

SHORT
WINAPI
W32kClientGetKeyState(
    INT Vk)
{
    PW32K_KEY_CACHE Cache;
    LONG Generation;
    SHORT State;
    UCHAR Entry;

    if (Vk < 0 || Vk > 0xff)
        return NtUserGetKeyState(Vk);
    Cache = W32kClientKeyCache(&Generation);
    if (Cache != NULL && Cache->Keys[Vk % W32K_KEY_CACHE_SIZE] == Vk)
    {
        Entry = Cache->States[Vk % W32K_KEY_CACHE_SIZE];
        if (Entry & W32K_KEY_CACHE_STATE)
            return (SHORT)(((Entry & W32K_KEY_CACHE_STATE_DOWN) ? 0xff80 : 0) |
                           ((Entry & W32K_KEY_CACHE_STATE_TOGGLED) ? 0x0001 : 0));
    }
    State = NtUserGetKeyState(Vk);
    W32kClientCacheKey(Cache, Generation, (UCHAR)Vk,
                       W32K_KEY_CACHE_STATE | W32K_KEY_CACHE_STATE_DOWN | W32K_KEY_CACHE_STATE_TOGGLED,
                       W32K_KEY_CACHE_STATE | ((State & 0x8000) ? W32K_KEY_CACHE_STATE_DOWN : 0) |
                       ((State & 0x0001) ? W32K_KEY_CACHE_STATE_TOGGLED : 0));
    return State;
}

/* The first read takes the "pressed since the last call" bit: until the key moves again only the held bit is left */
SHORT
WINAPI
W32kClientGetAsyncKeyState(
    INT Vk)
{
    PW32K_KEY_CACHE Cache;
    LONG Generation;
    SHORT State;
    UCHAR Entry;

    if (Vk < 0 || Vk > 0xff)
        return NtUserGetAsyncKeyState(Vk);
    Cache = W32kClientKeyCache(&Generation);
    if (Cache != NULL && Cache->Keys[Vk % W32K_KEY_CACHE_SIZE] == Vk)
    {
        Entry = Cache->States[Vk % W32K_KEY_CACHE_SIZE];
        if (Entry & W32K_KEY_CACHE_ASYNC)
            return (Entry & W32K_KEY_CACHE_ASYNC_DOWN) ? (SHORT)0x8000 : 0;
    }
    State = NtUserGetAsyncKeyState(Vk);
    W32kClientCacheKey(Cache, Generation, (UCHAR)Vk, W32K_KEY_CACHE_ASYNC | W32K_KEY_CACHE_ASYNC_DOWN,
                       W32K_KEY_CACHE_ASYNC | ((State & 0x8000) ? W32K_KEY_CACHE_ASYNC_DOWN : 0));
    return State;
}

static
const VOID *
W32kClientHeapPointer(
    ULONG Offset,
    SIZE_T Size)
{
    const W32K_CLIENT_INFO *Info = W32kClientInfo();

    if (Info->DesktopHeap == 0 || Offset == 0 || Offset > Info->DesktopHeapSize ||
        Size > Info->DesktopHeapSize - Offset)
        return NULL;
    return (const UCHAR *)(ULONG_PTR)Info->DesktopHeap + Offset;
}

const W32K_WINDOW_VIEW *
W32kClientWindowView(
    HWND Window)
{
    const W32K_CLIENT_INFO *Info = W32kClientInfo();
    const W32K_USER_HANDLE_ENTRY *Entry = W32kClientWindowEntry(Window);

    if (Entry == NULL || Entry->DesktopId != Info->DesktopId)
        return NULL;
    /* TODO: windows of another desktop need a kernel query; their views are not mapped here */
    return W32kClientHeapPointer(Entry->HeapOffset, sizeof(W32K_WINDOW_VIEW));
}

const W32K_MENU_VIEW *
W32kClientMenuView(
    HMENU Menu)
{
    const W32K_CLIENT_INFO *Info = W32kClientInfo();
    const W32K_USER_HANDLE_ENTRY *Entry = W32kClientHandleEntry(Menu, W32K_USER_TYPE_MENU);

    if (Entry == NULL || Entry->DesktopId != Info->DesktopId)
        return NULL;
    /* TODO: menus of another desktop need a kernel query; their views are not mapped here */
    return W32kClientHeapPointer(Entry->HeapOffset, sizeof(W32K_MENU_VIEW));
}

static
const W32K_CLASS_VIEW *
W32kClientClassView(
    const W32K_WINDOW_VIEW *View)
{
    return W32kClientHeapPointer(View->ClassOffset, sizeof(W32K_CLASS_VIEW));
}

static
const W32K_DESKTOP_INFO *
W32kClientDesktopInfo(VOID)
{
    const W32K_CLIENT_INFO *Info = W32kClientInfo();

    return W32kClientHeapPointer(Info->DesktopInfoOffset, sizeof(W32K_DESKTOP_INFO));
}

HWND
W32kClientDesktopWindow(
    ULONG Which)
{
    const W32K_DESKTOP_INFO *Desktop = W32kClientDesktopInfo();

    if (Desktop == NULL)
        return NULL;
    switch (Which)
    {
    case NtUserCallNoParam_GetDesktopWindow:
        return UlongToHandle(Desktop->DesktopWindow);
    case NtUserCallNoParam_GetShellWindow:
        return UlongToHandle(Desktop->ShellWindow);
    case NtUserCallNoParam_GetProgmanWindow:
        return UlongToHandle(Desktop->ProgmanWindow);
    case NtUserCallNoParam_GetTaskmanWindow:
        return UlongToHandle(Desktop->TaskmanWindow);
    case NtUserCallNoParam_GetShellChangeNotifyWindow:
        return UlongToHandle(Desktop->ShellChangeNotifyWindow);
    default:
        return NULL;
    }
}

static
const W32K_WINDOW_VIEW *
W32kClientValidView(
    HWND Window)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    if (View == NULL)
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return View;
}

static
BOOL
W32kClientIsVisible(
    HWND Window)
{
    const W32K_WINDOW_VIEW *View;
    ULONG Depth = 0;

    while (Window != NULL && Depth++ < 0x10000)
    {
        View = W32kClientWindowView(Window);
        if (View == NULL || !(View->Style & WS_VISIBLE))
            return FALSE;
        if (View->Flags & W32K_WINDOW_DESKTOP)
            return TRUE;
        Window = UlongToHandle(View->Parent);
    }
    return Window == NULL;
}

static
HWND
W32kClientGetParent(
    const W32K_WINDOW_VIEW *View)
{
    if (View->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
        return NULL;
    if (View->Style & WS_POPUP)
        return UlongToHandle(View->Owner);
    if (View->Style & WS_CHILD)
        return UlongToHandle(View->Parent);
    return NULL;
}

static
HWND
W32kClientFullWindowHandle(
    HWND Window)
{
    const W32K_USER_HANDLE_ENTRY *Entry;
    USHORT Index = LOWORD(Window);

    if (Window == NULL || ((ULONG_PTR)Window >> 16) != 0)
        return Window;
    if (Index <= 1 || Index == 0xFFFF)
        return Window;
    if (Index >= (USHORT)-3)
        return (HWND)(LONG_PTR)(SHORT)Index;
    Entry = W32kClientWindowEntry(Window);
    if (Entry == NULL)
        return Window;
    return (HWND)W32K_MAKE_USER_HANDLE(Index, Entry->Unique);
}

static
HWND
W32kClientOwnedWindowHandle(
    HWND Window,
    BOOL Thread)
{
    const W32K_USER_HANDLE_ENTRY *Entry = W32kClientWindowEntry(Window);

    if (Entry == NULL)
        return NULL;
    if (Thread ? Entry->OwnerThreadId != GetCurrentThreadId() : Entry->OwnerProcessId != GetCurrentProcessId())
        return NULL;
    return (HWND)W32K_MAKE_USER_HANDLE(W32K_USER_HANDLE_INDEX(Window), Entry->Unique);
}

static
BOOL
W32kClientReadExtra(
    const VOID *Base,
    LONG Extra,
    INT Offset,
    SIZE_T Size,
    PULONG_PTR Value)
{
    *Value = 0;
    if (Offset < 0 || Offset > Extra || (SIZE_T)(Extra - Offset) < Size)
    {
        SetLastError(ERROR_INVALID_INDEX);
        return FALSE;
    }
    memcpy(Value, (const UCHAR *)Base + Offset, Size);
    return TRUE;
}

/* What a builtin control lets programs see of its own extra bytes */
static
ULONG_PTR
W32kClientReadControlExtra(
    const W32K_WINDOW_VIEW *View,
    INT Offset,
    SIZE_T Size)
{
    if (Offset == 0)
    {
        if (View->Fnid == (W32K_FNID_BUILTIN | W32kProcButton) && Size == sizeof(WORD))
            return (WORD)View->ControlData[0];
        if (View->Fnid == (W32K_FNID_BUILTIN | W32kProcEdit) && Size == sizeof(ULONG_PTR))
            return (ULONG_PTR)View->ControlData[0];
        if (View->Fnid == (W32K_FNID_BUILTIN | W32kProcEdit) && Size == sizeof(ULONG))
            return (ULONG)View->ControlData[0];
        if (View->Fnid == (W32K_FNID_BUILTIN | W32kProcMDIClient))
            return 0;
    }
    SetLastError(ERROR_INVALID_INDEX);
    return 0;
}

/* The state user32 keeps for a builtin control in one of its windows */
ULONG_PTR
W32kClientGetControlData(
    HWND Window,
    ULONG Index)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    return View != NULL ? (ULONG_PTR)View->ControlData[Index] : 0;
}

BOOL
W32kClientIsListBox(
    HWND Window)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    return View != NULL && View->Fnid == (W32K_FNID_BUILTIN | W32kProcListBox);
}

ULONG_PTR
W32kClientSetControlData(
    HWND Window,
    ULONG Index,
    ULONG_PTR Value)
{
    return NtUserSetWindowLongPtr(Window, W32K_GWLP_CONTROL_DATA + (INT)Index, Value, FALSE);
}

static
ULONG_PTR
W32kClientGetWindowLong(
    HWND Window,
    INT Offset,
    SIZE_T Size,
    BOOL Ansi)
{
    const W32K_WINDOW_VIEW *View = W32kClientValidView(Window);
    const W32K_WINDOW_VIEW *Parent;
    ULONG_PTR Value;

    if (View == NULL)
        return 0;
    if (Offset >= 0)
    {
        if (Offset < W32kControlExtraBytes(View->Fnid))
            return W32kClientReadControlExtra(View, Offset, Size);
        W32kClientReadExtra(View + 1, View->WindowExtra, Offset, Size, &Value);
        return Value;
    }

    switch (Offset)
    {
    case GWL_STYLE:
        return View->Style;
    case GWL_EXSTYLE:
        return View->ExStyle;
    case GWLP_ID:
        return (ULONG_PTR)View->Id;
    case GWLP_HINSTANCE:
        return (ULONG_PTR)View->Instance;
    case GWLP_USERDATA:
        return (ULONG_PTR)View->UserData;
    case GWLP_HWNDPARENT:
        Parent = W32kClientWindowView(UlongToHandle(View->Parent));
        return (Parent != NULL && !(Parent->Flags & W32K_WINDOW_DESKTOP)) ? View->Parent : View->Owner;
    case GWLP_WNDPROC:
        if (View->ProcIndex < 0 && !(View->Flags & W32K_WINDOW_UNICODE) == !!Ansi &&
            W32kClientOwnedWindowHandle(Window, FALSE) != NULL)
        {
            return (ULONG_PTR)View->WindowProc;
        }
        return NtUserGetCPD(Window, W32K_CPD_WINDOW | (Ansi ? W32K_CPD_ANSI : 0), 0);
    default:
        SetLastError(ERROR_INVALID_INDEX);
        return 0;
    }
}

/* An MDI client's state is marked by its handle, so that no other control's state is taken for it */
#define W32K_CLIENT_MDI_MARK(Window) ((ULONG_PTR)0x4D444900 ^ HandleToUlong(Window))

static
ULONG_PTR
W32kClientMdiInfo(
    HWND Window,
    const W32K_WINDOW_VIEW *View)
{
    if ((ULONG_PTR)View->ControlData[1] != W32K_CLIENT_MDI_MARK(Window))
        return 0;
    return (ULONG_PTR)View->ControlData[0];
}

ULONG_PTR
W32kClientSetMdiInfo(
    HWND Window,
    ULONG_PTR Info)
{
    W32kClientSetControlData(Window, 0, Info);
    W32kClientSetControlData(Window, 1, Info != 0 ? W32K_CLIENT_MDI_MARK(Window) : 0);
    return W32kClientGetControlData(Window, 0) == Info;
}

ULONG_PTR
W32kClientCallHwnd(
    HWND Window,
    DWORD Code,
    PBOOL Handled)
{
    const W32K_WINDOW_VIEW *View;

    *Handled = TRUE;
    switch (Code)
    {
    case NtUserCallHwnd_IsWindow:
        return W32kClientWindowEntry(Window) != NULL;
    case NtUserGetFullWindowHandle:
        return HandleToUlong(W32kClientFullWindowHandle(Window));
    case NtUserIsCurrentProcessWindow:
        return HandleToUlong(W32kClientOwnedWindowHandle(Window, FALSE));
    case NtUserIsCurrentThreadWindow:
        return HandleToUlong(W32kClientOwnedWindowHandle(Window, TRUE));
    }

    View = W32kClientValidView(Window);
    if (View == NULL)
        return 0;

    switch (Code)
    {
    case NtUserCallHwnd_GetParent:
        return HandleToUlong(W32kClientGetParent(View));
    case NtUserCallHwnd_IsWindowEnabled:
        return !(View->Style & WS_DISABLED);
    case NtUserCallHwnd_IsWindowUnicode:
        return (View->Flags & W32K_WINDOW_UNICODE) != 0;
    case NtUserCallHwnd_IsWindowVisible:
        return W32kClientIsVisible(Window);
    case NtUserCallHwnd_IsWindowArranged:
        return (View->Flags & W32K_WINDOW_VIEW_ARRANGED) != 0;
    case NtUserCallHwnd_GetWindowTextLength:
        return View->TextLength;
    case NtUserCallHwnd_GetDpiForWindow:
        return View->Dpi;
    case NtUserCallHwnd_GetWindowDpiAwarenessContext:
        return View->DpiContext;
    case NtUserCallHwnd_GetLastActivePopup:
        if (View->Owner != 0 || View->LastActivePopup == 0)
            return HandleToUlong(Window);
        return View->LastActivePopup;
    case NtUserCallHwnd_GetWindowInputContext:
        return View->InputContext;
    case NtUserCallHwnd_GetDialogInfo:
        return (ULONG_PTR)View->DialogInfo;
    case NtUserCallHwnd_GetMDIClientInfo:
        return W32kClientMdiInfo(Window, View);
    case NtUserCallHwnd_GetWindowSysSubMenu:
        return View->SystemSubMenu;
    default:
        *Handled = FALSE;
        return 0;
    }
}

static
ULONG_PTR
W32kClientGetClassLong(
    HWND Window,
    INT Offset,
    SIZE_T Size,
    BOOL Ansi)
{
    const W32K_WINDOW_VIEW *View = W32kClientValidView(Window);
    const W32K_CLASS_VIEW *Class;
    ULONG_PTR Value;

    if (View == NULL)
        return 0;
    Class = W32kClientClassView(View);
    if (Class == NULL)
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (Offset >= 0)
    {
        W32kClientReadExtra(Class + 1, Class->ClassExtra, Offset, Size, &Value);
        return Value;
    }

    switch (Offset)
    {
    case GCL_STYLE:
        return Class->Style;
    case GCL_CBCLSEXTRA:
        return Class->ClassExtra;
    case GCL_CBWNDEXTRA:
        return Class->WindowExtra;
    case GCW_ATOM:
        return Class->Atom;
    case GCLP_HMODULE:
        return (ULONG_PTR)Class->Instance;
    case GCLP_HICON:
        return Class->Icon;
    case GCLP_HICONSM:
        return Class->IconSmall;
    case GCLP_HCURSOR:
        return Class->Cursor;
    case GCLP_HBRBACKGROUND:
        return (ULONG_PTR)Class->Background;
    case GCLP_MENUNAME:
        return (ULONG_PTR)(Ansi ? Class->MenuNameA : Class->MenuNameW);
    case GCLP_WNDPROC:
        if (Class->ProcIndex < 0 && !(Class->Flags & W32K_CLASS_ANSI) == !Ansi &&
            W32kClientOwnedWindowHandle(Window, FALSE) != NULL)
        {
            return (ULONG_PTR)Class->WindowProc;
        }
        return NtUserGetCPD(Window, W32K_CPD_CLASS | (Ansi ? W32K_CPD_ANSI : 0), 0);
    default:
        SetLastError(ERROR_INVALID_INDEX);
        return 0;
    }
}

static
BOOL
W32kClientOwns(
    HWND Window,
    const W32K_WINDOW_VIEW *Owned)
{
    ULONG Depth = 0;

    while (Owned != NULL && Owned->Owner != 0 && Depth++ < 0x100)
    {
        if (UlongToHandle(Owned->Owner) == Window)
            return TRUE;
        Owned = W32kClientWindowView(UlongToHandle(Owned->Owner));
    }
    return FALSE;
}

/* GW_ENABLEDPOPUP: the first enabled popup that the window owns, itself or through an owned window, from the top */
static
HWND
W32kClientEnabledPopup(
    HWND Window,
    const W32K_WINDOW_VIEW *View)
{
    const W32K_WINDOW_VIEW *Desktop;
    const W32K_WINDOW_VIEW *Popup;
    HWND Handle;
    ULONG Depth = 0;

    if ((View->Style & (WS_POPUP | WS_CHILD)) == WS_CHILD)
        return NULL;
    Desktop = W32kClientWindowView(UlongToHandle(View->Parent));
    if (Desktop == NULL)
        return NULL;
    /* FIXME: hidden popups are passed over, which the GetWindow documentation does not say */
    for (Handle = UlongToHandle(Desktop->FirstChild); Handle != NULL && Depth++ < 0x10000;
         Handle = UlongToHandle(Popup->Next))
    {
        Popup = W32kClientWindowView(Handle);
        if (Popup == NULL)
            break;
        if ((Popup->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD &&
            (Popup->Style & (WS_VISIBLE | WS_DISABLED)) == WS_VISIBLE &&
            W32kClientOwns(Window, Popup))
        {
            return Handle;
        }
    }
    return NULL;
}

static
HWND
W32kClientGetRelative(
    HWND Window,
    const W32K_WINDOW_VIEW *View,
    UINT Relation)
{
    const W32K_WINDOW_VIEW *Parent;

    switch (Relation)
    {
    case GW_HWNDNEXT:
        return UlongToHandle(View->Next);
    case GW_HWNDPREV:
        return UlongToHandle(View->Previous);
    case GW_CHILD:
        return UlongToHandle(View->FirstChild);
    case GW_OWNER:
        return UlongToHandle(View->Owner);
    case GW_HWNDFIRST:
    case GW_HWNDLAST:
        Parent = W32kClientWindowView(UlongToHandle(View->Parent));
        if (Parent == NULL)
            return Window;
        return UlongToHandle(Relation == GW_HWNDFIRST ? Parent->FirstChild : Parent->LastChild);
    case GW_ENABLEDPOPUP:
        return W32kClientEnabledPopup(Window, View);
    default:
        SetLastError(ERROR_INVALID_GW_COMMAND);
        return NULL;
    }
}

static
BOOL
W32kClientIsChild(
    HWND Parent,
    HWND Child)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Child);
    ULONG Depth = 0;

    while (View != NULL && (View->Style & WS_CHILD) && Depth++ < 0x10000)
    {
        if (UlongToHandle(View->Parent) == Parent)
            return TRUE;
        View = W32kClientWindowView(UlongToHandle(View->Parent));
    }
    return FALSE;
}

static
BOOL
W32kClientOrigin(
    HWND Window,
    PPOINT Origin,
    PBOOL Mirrored)
{
    const W32K_WINDOW_VIEW *View;
    ULONG VirtualDpi = W32kClientVirtualDpi();

    Origin->x = 0;
    Origin->y = 0;
    *Mirrored = FALSE;
    if (Window == NULL)
        return TRUE;
    View = W32kClientValidView(Window);
    if (View == NULL)
        return FALSE;
    /* The client coordinates of a WS_EX_LAYOUTRTL window run leftwards from the right edge of its client area */
    *Mirrored = (View->ExStyle & WS_EX_LAYOUTRTL) != 0;
    Origin->x = *Mirrored ? View->ScreenClientRect.right : View->ScreenClientRect.left;
    Origin->y = View->ScreenClientRect.top;
    if (VirtualDpi != 0)
        W32kDpiPointToLogical(Origin, VirtualDpi);
    return TRUE;
}

static
BOOL
W32kClientGetScrollInfo(
    HWND Window,
    const struct get_scroll_info_params *Params)
{
    const W32K_SCROLL_BAR_DATA *Data;
    const W32K_SCROLL_VIEW *Scroll = NULL;
    const W32K_SCROLL_INFO *Bar = NULL;
    const W32K_WINDOW_VIEW *View;
    SCROLLINFO *Info = Params->info;
    ULONG Offset;

    if ((Info->fMask & ~(SIF_ALL | SIF_DISABLENOSCROLL | SIF_RETURNPREV)) ||
        (Info->cbSize != sizeof(*Info) && Info->cbSize != sizeof(*Info) - sizeof(Info->nTrackPos)))
        return FALSE;
    View = W32kClientValidView(Window);
    if (View == NULL || (View->Flags & W32K_WINDOW_DESKTOP))
        return FALSE;

    Offset = *(volatile const ULONG *)&View->ScrollOffset;
    MemoryBarrier();
    if (Offset != 0)
        Scroll = W32kClientHeapPointer(Offset, sizeof(*Scroll));

    switch (Params->bar)
    {
    case SB_HORZ:
        if (Scroll != NULL)
            Bar = &Scroll->Horizontal;
        break;
    case SB_VERT:
        if (Scroll != NULL)
            Bar = &Scroll->Vertical;
        break;
    case SB_CTL:
        if (View->WindowExtra >= (LONG)sizeof(*Data))
        {
            Data = (const W32K_SCROLL_BAR_DATA *)(View + 1);
            if (Data->Magic == W32K_SCROLL_BAR_MAGIC)
                Bar = &Data->Info;
        }
        break;
    default:
        break;
    }
    if (Bar == NULL)
        return FALSE;

    if (Info->fMask & SIF_PAGE)
        Info->nPage = (UINT)Bar->Page;
    if (Info->fMask & SIF_POS)
        Info->nPos = Bar->Position;
    if ((Info->fMask & SIF_TRACKPOS) && Info->cbSize == sizeof(*Info))
        Info->nTrackPos = (Scroll != NULL && Scroll->Tracking) ? Scroll->TrackValue : Bar->Position;
    if (Info->fMask & SIF_RANGE)
    {
        Info->nMin = Bar->Minimum;
        Info->nMax = Bar->Maximum;
    }
    return (Info->fMask & SIF_ALL) != 0;
}

ULONG_PTR
W32kClientCallHwndParam(
    HWND Window,
    DWORD_PTR Parameter,
    DWORD Code,
    PBOOL Handled)
{
    const struct get_window_rects_params *Rects;
    const struct map_window_points_params *Map;
    const W32K_USER_HANDLE_ENTRY *Entry;
    const W32K_WINDOW_VIEW *View;
    const W32K_CLASS_VIEW *Class;
    WINDOWINFO *WindowInfo;
    POINT *Point;
    POINT From;
    POINT To;
    POINT Offset;
    BOOL MirroredFrom;
    BOOL MirroredTo;
    ULONG VirtualDpi;
    LONG Swap;
    UINT Index;

    *Handled = TRUE;
    switch (Code)
    {
    case NtUserCallHwndParam_MonitorFromWindow:
    {
        RECT Rect;

        View = W32kClientValidView(Window);
        if (View != NULL)
        {
            Rect = (View->Style & WS_MINIMIZE) ? View->ScreenNormalRect : View->ScreenWindowRect;
            return W32kClientMonitorFromRect(&Rect, (DWORD)Parameter);
        }
        if (!(Parameter & (MONITOR_DEFAULTTOPRIMARY | MONITOR_DEFAULTTONEAREST)))
            return 0;
        SetRect(&Rect, 0, 0, 1, 1);
        return W32kClientMonitorFromRect(&Rect, (DWORD)Parameter);
    }
    case NtUserCallHwndParam_GetScrollInfo:
        return W32kClientGetScrollInfo(Window, (const struct get_scroll_info_params *)Parameter);
    case NtUserCallHwndParam_GetWindowLongA:
    case NtUserCallHwndParam_GetWindowLongW:
        /* A 64-bit program cannot read a pointer through 32 bits */
        if (sizeof(LONG_PTR) != sizeof(LONG) && ((INT)Parameter == GWLP_WNDPROC || (INT)Parameter == GWLP_HINSTANCE ||
                                                 (INT)Parameter == GWLP_HWNDPARENT))
        {
            if (W32kClientValidView(Window) != NULL)
                SetLastError(ERROR_INVALID_INDEX);
            return 0;
        }
        return (LONG)W32kClientGetWindowLong(Window, (INT)Parameter, sizeof(LONG),
                                             Code == NtUserCallHwndParam_GetWindowLongA);
    case NtUserCallHwndParam_GetWindowLongPtrA:
    case NtUserCallHwndParam_GetWindowLongPtrW:
        return W32kClientGetWindowLong(Window, (INT)Parameter, sizeof(LONG_PTR),
                                       Code == NtUserCallHwndParam_GetWindowLongPtrA);
    case NtUserCallHwndParam_GetWindowWord:
        if ((INT)Parameter < 0 && (INT)Parameter != GWLP_USERDATA)
        {
            if (W32kClientValidView(Window) != NULL)
                SetLastError(ERROR_INVALID_INDEX);
            return 0;
        }
        if ((INT)Parameter < 0)
            return (WORD)W32kClientGetWindowLong(Window, (INT)Parameter, sizeof(LONG_PTR), FALSE);
        return (WORD)W32kClientGetWindowLong(Window, (INT)Parameter, sizeof(WORD), FALSE);
    case NtUserCallHwndParam_GetClassLongA:
    case NtUserCallHwndParam_GetClassLongW:
        return (DWORD)W32kClientGetClassLong(Window, (INT)Parameter, sizeof(DWORD),
                                             Code == NtUserCallHwndParam_GetClassLongA);
    case NtUserCallHwndParam_GetClassLongPtrA:
    case NtUserCallHwndParam_GetClassLongPtrW:
        return W32kClientGetClassLong(Window, (INT)Parameter, sizeof(ULONG_PTR),
                                      Code == NtUserCallHwndParam_GetClassLongPtrA);
    case NtUserCallHwndParam_GetClassWord:
        return (WORD)W32kClientGetClassLong(Window, (INT)Parameter, sizeof(WORD), FALSE);

    case NtUserCallHwndParam_GetWindowRect:
    case NtUserCallHwndParam_GetClientRect:
        Rects = (const struct get_window_rects_params *)Parameter;
        View = W32kClientValidView(Window);
        if (View == NULL || Rects == NULL || Rects->rect == NULL)
            return FALSE;
        *Rects->rect = Code == NtUserCallHwndParam_GetWindowRect ? View->ScreenWindowRect : View->ScreenClientRect;
        VirtualDpi = W32kClientVirtualDpi();
        if (VirtualDpi != 0)
            W32kDpiRectToLogical(Rects->rect, VirtualDpi);
        if (Code == NtUserCallHwndParam_GetClientRect)
            OffsetRect(Rects->rect, -Rects->rect->left, -Rects->rect->top);
        return TRUE;

    case NtUserCallHwndParam_GetChildRect:
        View = W32kClientValidView(Window);
        if (View == NULL || Parameter == 0)
            return FALSE;
        *(RECT *)Parameter = View->WindowRect;
        VirtualDpi = W32kClientVirtualDpi();
        if (VirtualDpi != 0)
            W32kDpiRectToLogical((RECT *)Parameter, VirtualDpi);
        return TRUE;

    case NtUserCallHwndParam_GetWindowThread:
        Entry = W32kClientWindowEntry(Window);
        if (Entry == NULL || W32K_USER_HANDLE_UNIQUE(Window) != Entry->Unique)
        {
            SetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return 0;
        }
        /* A desktop window has no thread in the table */
        if (Entry->OwnerThreadId == 0 ||
            ((Entry->Flags & W32K_USER_HANDLE_CONSOLE_OWNER) && Entry->OwnerProcessId != GetCurrentProcessId()))
            return NtUserGetWindowThreadProcessId(Window, (DWORD *)Parameter);
        if (Parameter != 0)
            *(DWORD *)Parameter = Entry->OwnerProcessId;
        return Entry->OwnerThreadId;

    case NtUserCallHwndParam_GetWindowRelative:
        View = W32kClientValidView(Window);
        if (View == NULL)
            return 0;
        return HandleToUlong(W32kClientGetRelative(Window, View, (UINT)Parameter));

    case NtUserCallHwndParam_IsChild:
        return W32kClientIsChild(Window, UlongToHandle((ULONG)Parameter));

    case NtUserCallHwndParam_ClientToScreen:
    case NtUserCallHwndParam_ScreenToClient:
        Point = (POINT *)Parameter;
        if (Window == NULL)
        {
            SetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
        if (Point == NULL || !W32kClientOrigin(Window, &From, &MirroredFrom))
            return FALSE;
        if (MirroredFrom)
            Point->x = From.x - Point->x;
        else if (Code == NtUserCallHwndParam_ClientToScreen)
            Point->x += From.x;
        else
            Point->x -= From.x;
        if (Code == NtUserCallHwndParam_ClientToScreen)
            Point->y += From.y;
        else
            Point->y -= From.y;
        return TRUE;

    case NtUserCallHwndParam_MapWindowPoints:
        Map = (const struct map_window_points_params *)Parameter;
        if (Map == NULL || !W32kClientOrigin(Window, &From, &MirroredFrom) ||
            !W32kClientOrigin(Map->hwnd_to, &To, &MirroredTo))
            return 0;
        Offset.x = MirroredFrom ? To.x - From.x : From.x - To.x;
        Offset.y = From.y - To.y;
        for (Index = 0; Index < Map->count; Index++)
        {
            Map->points[Index].x += Offset.x;
            Map->points[Index].y += Offset.y;
            if (MirroredFrom != MirroredTo)
                Map->points[Index].x = -Map->points[Index].x;
        }
        /* Two points between a mirrored and an unmirrored window are a rectangle, whose left and right swap */
        if (MirroredFrom != MirroredTo && Map->count == 2)
        {
            Swap = Map->points[0].x;
            Map->points[0].x = Map->points[1].x;
            Map->points[1].x = Swap;
        }
        return MAKELONG(LOWORD(Offset.x), LOWORD(Offset.y));

    case NtUserCallHwndParam_GetWindowInfo:
        WindowInfo = (WINDOWINFO *)Parameter;
        View = W32kClientValidView(Window);
        if (View == NULL || WindowInfo == NULL)
            return FALSE;
        Class = W32kClientClassView(View);
        WindowInfo->rcWindow = View->ScreenWindowRect;
        WindowInfo->rcClient = View->ScreenClientRect;
        VirtualDpi = W32kClientVirtualDpi();
        if (VirtualDpi != 0)
        {
            W32kDpiRectToLogical(&WindowInfo->rcWindow, VirtualDpi);
            W32kDpiRectToLogical(&WindowInfo->rcClient, VirtualDpi);
        }
        WindowInfo->dwStyle = View->Style;
        WindowInfo->dwExStyle = View->ExStyle;
        WindowInfo->dwWindowStatus = ((View->Flags & W32K_WINDOW_VIEW_NCACTIVE) ||
                                      (HWND)NtUserGetThreadState(UserThreadStateActiveWindow) == Window) ?
                                     WS_ACTIVECAPTION : 0;
        WindowInfo->cxWindowBorders = WindowInfo->rcClient.left - WindowInfo->rcWindow.left;
        WindowInfo->cyWindowBorders = WindowInfo->rcWindow.bottom - WindowInfo->rcClient.bottom;
        WindowInfo->atomWindowType = Class != NULL ? Class->Atom : 0;
        /* FIXME: the creator version is not recorded; 0x0400 is reported for every window */
        WindowInfo->wCreatorVersion = 0x0400;
        return TRUE;

    default:
        *Handled = FALSE;
        return 0;
    }
}

BOOL
WINAPI
IsWindowInDestroy(
    HWND Window)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    return View != NULL && (View->Flags & W32K_WINDOW_DESTROYING);
}

DPI_HOSTING_BEHAVIOR
WINAPI
GetWindowDpiHostingBehavior(
    HWND Window)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    if (View == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return DPI_HOSTING_BEHAVIOR_INVALID;
    }
    return (DPI_HOSTING_BEHAVIOR)View->DpiHosting;
}

DIALOG_CONTROL_DPI_CHANGE_BEHAVIORS
WINAPI
GetDialogControlDpiChangeBehavior(
    HWND Window)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    if (View == NULL)
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return DCDC_DEFAULT;
    }
    return (DIALOG_CONTROL_DPI_CHANGE_BEHAVIORS)View->DialogControlDpiBehavior;
}
