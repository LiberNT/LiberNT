/*
 * DPI awareness of processes and threads
 *
 * Copyright 1994 Alexandre Julliard
 * Copyright 2019 Zhiyi Zhang for CodeWeavers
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

#include "userp.h"
#include "dpivirt.h"
#include "placement.h"

#define W32K_DPI_AWARENESS(Context) ((Context) & 0x0F)
#define W32K_DPI_VERSION(Context) (((Context) & 0xF0) >> 4)
#define W32K_DPI_VALUE(Context) (((Context) & 0x1FF00) >> 8)
#define W32K_DPI_FLAGS(Context) ((Context) & 0xFFFE0000)
#define W32K_DPI_FLAG_GDISCALED 0x40000000
#define W32K_DPI_FLAG_PROCESS 0x80000000
#define W32K_DPI_FLAG_VALID (W32K_DPI_FLAG_PROCESS | W32K_DPI_FLAG_GDISCALED)

/* MONITOR_DPI_TYPE of shellscalingapi.h */
#define W32K_MDT_RAW_DPI 2

C_ASSERT(W32K_DPI_AWARENESS(W32K_DPI_CONTEXT_UNAWARE) == DPI_AWARENESS_UNAWARE);
C_ASSERT(W32K_DPI_VALUE(W32K_DPI_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI);
C_ASSERT(W32K_DPI_AWARENESS(W32K_DPI_CONTEXT_PER_MONITOR_AWARE) == DPI_AWARENESS_PER_MONITOR_AWARE);
C_ASSERT(W32K_DPI_VERSION(W32K_DPI_CONTEXT_PER_MONITOR_AWARE) == 1);
C_ASSERT(W32K_DPI_VALUE(W32K_DPI_CONTEXT_PER_MONITOR_AWARE) == 0);

static
BOOLEAN
W32kValidDpiContext(
    _In_ ULONG Context,
    _In_ ULONG SystemDpi)
{
    if (W32K_DPI_FLAGS(Context) & ~W32K_DPI_FLAG_VALID)
        return FALSE;

    switch (W32K_DPI_AWARENESS(Context))
    {
        case DPI_AWARENESS_UNAWARE:
            return W32K_DPI_VERSION(Context) == 1 && W32K_DPI_VALUE(Context) == USER_DEFAULT_SCREEN_DPI;
        case DPI_AWARENESS_SYSTEM_AWARE:
            return !(W32K_DPI_FLAGS(Context) & W32K_DPI_FLAG_GDISCALED) && W32K_DPI_VERSION(Context) == 1 &&
                   W32K_DPI_VALUE(Context) == SystemDpi;
        case DPI_AWARENESS_PER_MONITOR_AWARE:
            return !(W32K_DPI_FLAGS(Context) & W32K_DPI_FLAG_GDISCALED) &&
                   (W32K_DPI_VERSION(Context) == 1 || W32K_DPI_VERSION(Context) == 2) && W32K_DPI_VALUE(Context) == 0;
        default:
            return FALSE;
    }
}

static
ULONG
W32kProcessDpiContext(
    _In_opt_ PW32K_FULL_PROCESS FullProcess)
{
    ASSERT(W32kIsUserLocked());

    if (FullProcess == NULL || FullProcess->DpiContext == 0)
        return W32K_DPI_CONTEXT_UNAWARE;
    return FullProcess->DpiContext;
}

ULONG
W32kThreadDpiContext(
    _In_ PW32K_THREAD W32Thread)
{
    PTEB Teb = PsGetCurrentThreadTeb();
    ULONG Context = 0;

    ASSERT(W32kIsUserLocked());
    ASSERT(W32Thread->Thread == PsGetCurrentThread());

    if (Teb != NULL && !PsIsSystemThread(PsGetCurrentThread()))
    {
        _SEH2_TRY
        {
            ProbeForRead(Teb->Win32ClientInfo, sizeof(W32K_THREAD_INFO), sizeof(ULONG));
            Context = ((volatile W32K_THREAD_INFO *)Teb->Win32ClientInfo)->DpiContext;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Context = 0;
        }
        _SEH2_END;
    }
    if (Context == 0)
        Context = W32kProcessDpiContext(W32kFullProcess(W32Thread->Process));
    return Context;
}

/* A DPI unaware thread sees the logical pixels of a display at the default DPI */
BOOLEAN
W32kCurrentThreadDpiUnaware(VOID)
{
    PW32K_THREAD W32Thread;
    BOOLEAN Unaware = FALSE;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Thread = W32kGetCurrentThread();
    if (W32Thread != NULL)
        Unaware = (W32K_DPI_AWARENESS(W32kThreadDpiContext(W32Thread)) == DPI_AWARENESS_UNAWARE);
    W32kLeaveUser();
    return Unaware;
}

ULONG
W32kThreadDpiHosting(VOID)
{
    PTEB Teb = PsGetCurrentThreadTeb();
    ULONG Hosting = DPI_HOSTING_BEHAVIOR_DEFAULT;

    if (Teb != NULL && !PsIsSystemThread(PsGetCurrentThread()))
    {
        _SEH2_TRY
        {
            ProbeForRead(Teb->Win32ClientInfo, sizeof(W32K_THREAD_INFO), sizeof(ULONG));
            Hosting = ((volatile W32K_THREAD_INFO *)Teb->Win32ClientInfo)->DpiHosting;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Hosting = DPI_HOSTING_BEHAVIOR_DEFAULT;
        }
        _SEH2_END;
    }
    return (Hosting == DPI_HOSTING_BEHAVIOR_MIXED) ? DPI_HOSTING_BEHAVIOR_MIXED : DPI_HOSTING_BEHAVIOR_DEFAULT;
}

ULONG
W32kWindowDpiContext(
    _In_opt_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if (Window == NULL || Window->DpiContext == 0)
        return W32K_DPI_CONTEXT_UNAWARE;
    return Window->DpiContext;
}

ULONG
W32kWindowDpiLocked(
    _In_ PW32K_WINDOW Window)
{
    ULONG Context = W32kWindowDpiContext(Window);

    if (Window->ForcedDpi != 0)
        return Window->ForcedDpi;
    switch (W32K_DPI_AWARENESS(Context))
    {
        case DPI_AWARENESS_UNAWARE:
            return USER_DEFAULT_SCREEN_DPI;
        case DPI_AWARENESS_SYSTEM_AWARE:
            return W32K_DPI_VALUE(Context);
        default:
            return Window->Dpi != 0 ? Window->Dpi : W32kGetMonitorDpiLocked(NULL);
    }
}

#define W32K_SWP_REFRAME (SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED)

static
BOOLEAN
W32kFollowsMonitorDpi(
    _In_ PW32K_WINDOW Window)
{
    return Window->ForcedDpi == 0 && !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) &&
           W32K_DPI_AWARENESS(W32kWindowDpiContext(Window)) == DPI_AWARENESS_PER_MONITOR_AWARE;
}

static
BOOLEAN
W32kIsOnDesktop(
    _In_ PW32K_WINDOW Window)
{
    return Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP);
}

/* The DPI of the window and of the per-monitor aware windows below it */
static
VOID
W32kSetTreeDpi(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Dpi)
{
    PLIST_ENTRY Entry;
    PW32K_WINDOW Child;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Dpi >= USER_DEFAULT_SCREEN_DPI);

    Window->Dpi = Dpi;
    W32kUpdateWindowView(Window);
    Child = Window;
    for (;;)
    {
        Entry = Child->Children.Flink;
        while (Entry == &Child->Children && Child != Window)
        {
            Entry = Child->SiblingLink.Flink;
            Child = Child->Parent;
        }
        if (Entry == &Child->Children)
            break;
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (W32kFollowsMonitorDpi(Child))
        {
            Child->Dpi = Dpi;
            W32kUpdateWindowView(Child);
        }
    }
}

/* A child has the DPI of its parent, a top-level window that of its monitor.
 * FIXME: a window that gets a new parent takes its DPI without the messages of a DPI change */
VOID
W32kInheritWindowDpi(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Parent = Window->Parent;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kFollowsMonitorDpi(Window))
        return;
    if (Parent != NULL && W32kFollowsMonitorDpi(Parent) && Parent->Dpi != 0)
        W32kSetTreeDpi(Window, Parent->Dpi);
    else if (Parent == NULL || !(Parent->Flags & W32K_WINDOW_MESSAGE))
        W32kSetTreeDpi(Window, W32kGetRectDpiLocked(&Window->WindowRect));
}

/* The DPI a top-level window has to change to at a place on the screen, 0 when it has it */
ULONG
W32kPlacementDpi(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Rect)
{
    ULONG Dpi;

    ASSERT(W32kIsUserLocked());

    if (!W32kFollowsMonitorDpi(Window) || !W32kIsOnDesktop(Window) || (Window->Style & WS_MINIMIZE) || Window->Dpi == 0)
        return 0;
    Dpi = W32kGetRectDpiLocked(Rect);
    return Dpi != Window->Dpi ? Dpi : 0;
}

static
LONG
W32kScaleToDpi(
    _In_ LONG Value,
    _In_ ULONG Dpi,
    _In_ ULONG OldDpi)
{
    ASSERT(Value >= 0);
    ASSERT(OldDpi != 0);

    return (LONG)(((LONGLONG)Value * Dpi + OldDpi / 2) / OldDpi);
}

/* A window of the second version may choose its size at the new DPI; the others are scaled */
SIZE
W32kAskDpiScaledSize(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Dpi,
    _In_ LONG Width,
    _In_ LONG Height)
{
    SIZE Scaled;
    SIZE Asked;
    LRESULT Chosen;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Scaled.cx = W32kScaleToDpi(max(Width, 0), Dpi, Window->Dpi);
    Scaled.cy = W32kScaleToDpi(max(Height, 0), Dpi, Window->Dpi);
    if (W32K_DPI_VERSION(W32kWindowDpiContext(Window)) < 2)
        return Scaled;
    Asked.cx = Width;
    Asked.cy = Height;
    Chosen = W32kSendMessage(Window, WM_GETDPISCALEDSIZE, Dpi, (LPARAM)&Asked, TRUE);
    return Chosen ? Asked : Scaled;
}

static
VOID
W32kTellChildrenDpi(
    _In_reads_(Count) const HWND *Handles,
    _In_ ULONG Count,
    _In_ BOOLEAN Before)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Child;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < Count; Index++)
    {
        Child = W32kValidateWindow(Handles[Before ? Count - 1 - Index : Index]);
        if (!W32kWindowAlive(Child) || !W32kFollowsMonitorDpi(Child) || W32K_DPI_VERSION(W32kWindowDpiContext(Child)) < 2)
            continue;
        W32kThreadLock(Child, &Lock);
        W32kSendMessage(Child, Before ? WM_DPICHANGED_BEFOREPARENT : WM_DPICHANGED_AFTERPARENT, 0, 0, FALSE);
        if (Before && W32kWindowAlive(Child))
            W32kReframeWindow(Child, W32K_SWP_REFRAME, FALSE);
        W32kThreadUnlock(&Lock);
    }
}

/* The messages of a DPI change. After a change of the scale the system gives the window its new size when the window
 * did not place itself; a window that was moved keeps the size the move gave it. */
VOID
W32kChangeWindowDpi(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Dpi,
    _In_ const SIZE *Size,
    _In_ W32K_DPI_CHANGE Change)
{
    BOOLEAN Resize = Change == W32K_DPI_RESIZE;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles = NULL;
    ULONG Count = 0;
    RECT Suggested;
    RECT Old;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window))
        return;
    ASSERT(Dpi != Window->Dpi);
    if (W32K_DPI_VERSION(W32kWindowDpiContext(Window)) < 2)
    {
        if (Resize)
        {
            Window->DpiChanging = TRUE;
            W32kSetWindowPos(Window, NULL, Window->WindowRect.left, Window->WindowRect.top, Size->cx, Size->cy,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            Window->DpiChanging = FALSE;
            if (!W32kWindowAlive(Window))
                return;
            Resize = FALSE;
        }
    }
    else
    {
        Count = W32kSnapshotDescendants(Window, &Handles, &HandlesLock);
    }
    W32kSetTreeDpi(Window, Dpi);
    W32kTellChildrenDpi(Handles, Count, TRUE);
    if (W32kWindowAlive(Window))
    {
        Old = Window->WindowRect;
        Suggested = Change == W32K_DPI_MINIMIZED ? Window->NormalRect : Old;
        Suggested.right = Suggested.left + Size->cx;
        Suggested.bottom = Suggested.top + Size->cy;
        W32kSendMessage(Window, WM_DPICHANGED, MAKEWPARAM((WORD)Dpi, (WORD)Dpi), (LPARAM)&Suggested, TRUE);
        Suggested.left = Old.left;
        Suggested.top = Old.top;
        Suggested.right = Old.left + Size->cx;
        Suggested.bottom = Old.top + Size->cy;
    }
    if (W32kWindowAlive(Window))
        W32kReframeWindow(Window, W32K_SWP_REFRAME, FALSE);
    if (W32kWindowAlive(Window))
        W32kTellChildrenDpi(Handles, Count, FALSE);
    if (Resize && W32kWindowAlive(Window) && Window->Dpi == Dpi &&
        RtlEqualMemory(&Window->WindowRect, &Old, sizeof(Old)) && !RtlEqualMemory(&Suggested, &Old, sizeof(Old)))
    {
        W32kSetWindowPos(Window, NULL, Suggested.left, Suggested.top, Size->cx, Size->cy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

static
VOID
W32kScaleNormalRect(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Dpi,
    _In_ ULONG OldDpi)
{
    PRECT Rect = &Window->NormalRect;

    ASSERT(W32kIsUserLockedExclusive());

    Rect->right = Rect->left + W32kScaleToDpi(max(Rect->right - Rect->left, 0), Dpi, OldDpi);
    Rect->bottom = Rect->top + W32kScaleToDpi(max(Rect->bottom - Rect->top, 0), Dpi, OldDpi);
}

/* A minimized window follows the scale of the monitor it returns to before it leaves its icon */
VOID
W32kFollowRestoredDpi(
    _Inout_ PW32K_WINDOW Window)
{
    RECT Normal = Window->NormalRect;
    SIZE Size;
    ULONG Dpi;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowAlive(Window));
    ASSERT(Window->Style & WS_MINIMIZE);

    if (!W32kFollowsMonitorDpi(Window) || !W32kIsOnDesktop(Window) || Window->Dpi == 0)
        return;
    Dpi = W32kGetRectDpiLocked(&Normal);
    if (Dpi == Window->Dpi)
        return;
    Size = W32kAskDpiScaledSize(Window, Dpi, Normal.right - Normal.left, Normal.bottom - Normal.top);
    if (!W32kWindowAlive(Window) || Window->Dpi == Dpi || !(Window->Style & WS_MINIMIZE))
        return;
    W32kChangeWindowDpi(Window, Dpi, &Size, W32K_DPI_MINIMIZED);
    if (W32kWindowAlive(Window) && RtlEqualMemory(&Window->NormalRect, &Normal, sizeof(Normal)))
    {
        Window->NormalRect.right = Normal.left + Size.cx;
        Window->NormalRect.bottom = Normal.top + Size.cy;
    }
}

/* A maximized window stays as large as its monitor; the size it returns to follows the scale */
static
VOID
W32kFollowMaximizedDpi(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Dpi)
{
    ULONG OldDpi = Window->Dpi;
    SIZE Size;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Style & WS_MAXIMIZE);

    Window->DpiChanging = TRUE;
    W32kRefitMaximizedWindow(Window, SWP_FRAMECHANGED | W32K_SWP_STATECHANGED);
    Window->DpiChanging = FALSE;
    if (!W32kWindowAlive(Window) || Window->Dpi != OldDpi)
        return;
    Size.cx = Window->WindowRect.right - Window->WindowRect.left;
    Size.cy = Window->WindowRect.bottom - Window->WindowRect.top;
    W32kScaleNormalRect(Window, Dpi, OldDpi);
    W32kChangeWindowDpi(Window, Dpi, &Size, W32K_DPI_KEEP_SIZE);
}

/* The scale of the window's monitor changed under it. A window that does not show waits until it does. */
VOID
W32kFollowMonitorDpi(
    _Inout_ PW32K_WINDOW Window)
{
    SIZE Size;
    ULONG Dpi;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || !(Window->Style & WS_VISIBLE))
        return;
    Dpi = W32kPlacementDpi(Window, &Window->WindowRect);
    if (Dpi == 0)
        return;
    Size = W32kAskDpiScaledSize(Window, Dpi, Window->WindowRect.right - Window->WindowRect.left,
                                Window->WindowRect.bottom - Window->WindowRect.top);
    if (!W32kWindowAlive(Window) || W32kPlacementDpi(Window, &Window->WindowRect) != Dpi)
        return;
    if (Window->Style & WS_MAXIMIZE)
        W32kFollowMaximizedDpi(Window, Dpi);
    else
        W32kChangeWindowDpi(Window, Dpi, &Size, W32K_DPI_RESIZE);
}

/* A new scale of a display: every window hears of the setting, then of its new DPI, then of the display */
VOID
NTAPI
W32kDesktopScaleChanged(
    _In_ PW32K_DESKTOP Desktop,
    _In_ ULONG BitsPerPixel)
{
    W32K_POOL_LOCK HandlesLock;
    PW32K_WINDOW Window;
    HWND *Handles;
    ULONG Count;
    ULONG Index;
    ULONG Step;
    LPARAM Screen;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop->FullState == NULL)
        return;
    Screen = MAKELPARAM((WORD)W32kGetSystemMetric(SM_CXSCREEN), (WORD)W32kGetSystemMetric(SM_CYSCREEN));
    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Step = 0; Step < 3; Step++)
    {
        for (Index = 0; Index < Count; Index++)
        {
            Window = W32kValidateWindow(Handles[Index]);
            if (!W32kWindowAlive(Window) || Window->Thread == NULL)
                continue;
            if (Step == 0)
                W32kQueueSystemMessage(Window, WM_SETTINGCHANGE, SPI_SETLOGICALDPIOVERRIDE, 0);
            else if (Step == 1)
                W32kQueueDpiFollow(Window);
            else if (!(Window->BehaviorFlags & W32K_BEHAVIOR_DISPLAY_CHANGE_SUPPRESSED))
                W32kQueueSystemMessage(Window, WM_DISPLAYCHANGE, BitsPerPixel, Screen);
        }
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

BOOLEAN
W32kSameDpiAwareness(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Other)
{
    return W32K_DPI_AWARENESS(W32kWindowDpiContext(Window)) == W32K_DPI_AWARENESS(W32kWindowDpiContext(Other));
}

static
NTSTATUS
W32kReferenceDpiProcess(
    _In_opt_ HANDLE Handle,
    _Out_ PEPROCESS *Process)
{
    if (Handle == NULL)
    {
        *Process = PsGetCurrentProcess();
        ObReferenceObject(*Process);
        return STATUS_SUCCESS;
    }
    return ObReferenceObjectByHandle(Handle, PROCESS_QUERY_LIMITED_INFORMATION, *PsProcessType, UserMode,
                                     (PVOID *)Process, NULL);
}

ULONG
NTAPI
NtUserGetProcessDpiAwarenessContext(
    _In_opt_ HANDLE Handle)
{
    PEPROCESS Process;
    NTSTATUS Status;
    ULONG Context;

    PAGED_CODE();

    Status = W32kReferenceDpiProcess(Handle, &Process);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    W32kEnterUserShared();
    Context = W32kProcessDpiContext(W32kLookupFullProcess(Process));
    W32kLeaveUser();
    ObDereferenceObject(Process);
    return Context;
}

BOOL
NTAPI
NtUserSetProcessDpiAwarenessContext(
    _In_ ULONG Context,
    _In_ ULONG Unknown)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess;
    NTSTATUS Status;
    BOOL Result = FALSE;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Unknown);

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserExclusive();
    if (!W32kValidDpiContext(Context, W32kGetMonitorDpiLocked(NULL)))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    if (FullProcess->DpiContext != 0)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
    }
    else
    {
        FullProcess->DpiContext = Context;
        Result = TRUE;
    }
    W32kLeaveUser();
    return Result;
}

ULONG
NTAPI
NtUserGetSystemDpiForProcess(
    _In_opt_ HANDLE Handle)
{
    PEPROCESS Process;
    NTSTATUS Status;
    ULONG Dpi;

    PAGED_CODE();

    Status = W32kReferenceDpiProcess(Handle, &Process);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }
    ObDereferenceObject(Process);
    /* TODO: the system DPI a process saw when it started, once the system DPI can change in a session */
    W32kEnterUserShared();
    Dpi = W32kGetMonitorDpiLocked(NULL);
    W32kLeaveUser();
    return Dpi;
}

BOOL
NTAPI
NtUserGetDpiForMonitor(
    _In_ HMONITOR Monitor,
    _In_ UINT Type,
    _Out_ UINT *UserX,
    _Out_ UINT *UserY)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    RECT Rect, Work;
    ULONG Dpi;

    PAGED_CODE();

    if (Type > W32K_MDT_RAW_DPI)
    {
        W32kSetLastError(ERROR_BAD_ARGUMENTS);
        return FALSE;
    }
    if (UserX == NULL || UserY == NULL)
    {
        W32kSetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    W32kEnterUserShared();
    if (!W32kGetMonitorHandleRectsLocked(Monitor, &Rect, &Work))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    switch (W32K_DPI_AWARENESS(W32kThreadDpiContext(W32Thread)))
    {
        case DPI_AWARENESS_UNAWARE:
            Dpi = USER_DEFAULT_SCREEN_DPI;
            break;
        case DPI_AWARENESS_SYSTEM_AWARE:
            Dpi = W32kGetMonitorDpiLocked(NULL);
            break;
        default:
            /* TODO: MDT_ANGULAR_DPI and MDT_RAW_DPI from the physical size of the monitor */
            Dpi = W32kGetMonitorDpiLocked(Monitor);
            break;
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserX, sizeof(*UserX), sizeof(UINT));
        ProbeForWrite(UserY, sizeof(*UserY), sizeof(UINT));
        *UserX = Dpi;
        *UserY = Dpi;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

static
BOOL
W32kMapDpiPoint(
    _In_ HWND Handle,
    _Inout_ POINT *UserPoint,
    _In_ BOOLEAN ToLogical)
{
    PW32K_WINDOW Window;
    POINT Point;
    RECT Rect;
    ULONG Dpi;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserPoint, sizeof(*UserPoint), sizeof(LONG));
        Point = *UserPoint;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Rect = Window->WindowRect;
    Dpi = W32kWindowVirtualDpi(Window);
    W32kLeaveUser();

    if (Dpi != 0 && !ToLogical)
        W32kDpiRectToLogical(&Rect, Dpi);
    if (Point.x < Rect.left || Point.y < Rect.top || Point.x > Rect.right || Point.y > Rect.bottom)
        return FALSE;

    if (Dpi != 0 && ToLogical)
        W32kDpiPointToLogical(&Point, Dpi);
    else if (Dpi != 0)
        W32kDpiPointToPhysical(&Point, Dpi);
    /* TODO: a window of a system-aware thread on a monitor with another DPI is not scaled yet */
    _SEH2_TRY
    {
        ProbeForWrite(UserPoint, sizeof(*UserPoint), sizeof(LONG));
        *UserPoint = Point;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
NTAPI
NtUserLogicalToPerMonitorDPIPhysicalPoint(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point, FALSE);
}

BOOL
NTAPI
NtUserPerMonitorDPIPhysicalToLogicalPoint(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point, TRUE);
}

/* FIXME: the arguments stand in until measured: the window and the point, as the per-monitor conversions take them */
BOOL
NTAPI
NtUserLogicalToPhysicalDpiPointForWindow(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point, FALSE);
}

/* FIXME: the arguments stand in until measured: the window and the point, as the per-monitor conversions take them */
BOOL
NTAPI
NtUserPhysicalToLogicalDpiPointForWindow(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point, TRUE);
}

/* Since Windows 8.1 the point keeps the caller's own coordinates; a window with no width or height still fails */
static
BOOL
W32kCheckPointWindow(
    _In_ HWND Handle,
    _Inout_ POINT *UserPoint)
{
    PW32K_WINDOW Window;
    POINT Point = {0, 0};
    RECT Rect;
    ULONG Dpi;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(UserPoint, sizeof(*UserPoint), sizeof(LONG));
        Point = *UserPoint;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Rect = Window->WindowRect;
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiRectToLogical(&Rect, Dpi);
    W32kLeaveUser();
    return Point.x >= Rect.left && Point.x < Rect.right && Point.y >= Rect.top && Point.y < Rect.bottom;
}

BOOL
NTAPI
NtUserLogicalToPhysicalPoint(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kCheckPointWindow(Window, Point);
}

BOOL
NTAPI
NtUserPhysicalToLogicalPoint(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kCheckPointWindow(Window, Point);
}

BOOL
NTAPI
NtUserEnableNonClientDpiScaling(
    _In_ HWND Handle)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_WINDOW Window;
    ULONG Context;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Context = (Window->Thread == W32Thread) ? W32kWindowDpiContext(Window) : 0;
    /* Only the window procedure that handles WM_NCCREATE may ask for it */
    if (Context == 0 || (Window->Style & WS_CHILD) || (Window->Flags & W32K_WINDOW_NCCREATED) ||
        W32K_DPI_AWARENESS(Context) != DPI_AWARENESS_PER_MONITOR_AWARE)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* TODO: the non-client area rescales on DPI changes once windows follow the DPI of their monitor */
    Window->NonClientDpiScaling = TRUE;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserIsNonClientDpiScalingEnabled(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    BOOL Result;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Result = Window->NonClientDpiScaling;
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserSetDialogControlDpiChangeBehavior(
    _In_ HWND Handle,
    _In_ DIALOG_CONTROL_DPI_CHANGE_BEHAVIORS Mask,
    _In_ DIALOG_CONTROL_DPI_CHANGE_BEHAVIORS Values)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    /* Unknown bits are ignored */
    Mask &= DCDC_DISABLE_FONT_UPDATE | DCDC_DISABLE_RELAYOUT;

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Window->DialogControlDpiBehavior = (Window->DialogControlDpiBehavior & ~(ULONG)Mask) | ((ULONG)Values & (ULONG)Mask);
    /* TODO: the behaviour takes effect once a per-monitor DPI dialog rescales its controls */
    W32kUpdateWindowView(Window);
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: whether a window of another process or a top-level window is refused, and the last errors, stand in until measured */
BOOL
NTAPI
NtUserEnableChildWindowDpiMessage(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: WM_DPICHANGED for the child windows that ask for it once DPI changes are sent */
    if (Enable)
        Window->Flags |= W32K_WINDOW_CHILD_DPI_MESSAGE;
    else
        Window->Flags &= ~W32K_WINDOW_CHILD_DPI_MESSAGE;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserIsChildWindowDpiMessageEnabled(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    BOOL Enabled;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Enabled = (Window->Flags & W32K_WINDOW_CHILD_DPI_MESSAGE) != 0;
    W32kLeaveUser();
    return Enabled;
}

/* FIXME: the argument shape stands in until measured */
UINT
NTAPI
NtUserGetDpiForCurrentProcess(VOID)
{
    PW32K_PROCESS W32Process;
    ULONG Context;
    UINT Dpi;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    Context = W32kProcessDpiContext(W32Process != NULL ? W32kFullProcess(W32Process) : NULL);
    Dpi = W32K_DPI_VALUE(Context);
    if (Dpi == 0)
        Dpi = W32kGetMonitorDpiLocked(NULL);
    W32kLeaveUser();
    return Dpi;
}
