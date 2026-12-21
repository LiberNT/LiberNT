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
            /* FIXME: a per-monitor aware window takes the DPI of the monitor it is on; the system DPI stands in */
            return W32kGetMonitorDpiLocked(NULL);
    }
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
    _Inout_ POINT *UserPoint)
{
    PW32K_WINDOW Window;
    POINT Point;
    RECT Rect;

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
    W32kLeaveUser();

    if (Point.x < Rect.left || Point.y < Rect.top || Point.x > Rect.right || Point.y > Rect.bottom)
        return FALSE;

    /* TODO: scale between the DPI of the window and that of its monitor; every window runs at its monitor's DPI so far */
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
    return W32kMapDpiPoint(Window, Point);
}

BOOL
NTAPI
NtUserPerMonitorDPIPhysicalToLogicalPoint(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point);
}

/* FIXME: the arguments stand in until measured: the window and the point, as the per-monitor conversions take them */
BOOL
NTAPI
NtUserLogicalToPhysicalDpiPointForWindow(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point);
}

/* FIXME: the arguments stand in until measured: the window and the point, as the per-monitor conversions take them */
BOOL
NTAPI
NtUserPhysicalToLogicalDpiPointForWindow(
    _In_ HWND Window,
    _Inout_ POINT *Point)
{
    return W32kMapDpiPoint(Window, Point);
}

/* Since Windows 8.1 the point keeps the caller's own coordinates; a window with no width or height still fails */
static
BOOL
W32kCheckPointWindow(
    _In_ HWND Handle,
    _Inout_ POINT *UserPoint)
{
    PW32K_WINDOW Window;
    RECT Rect;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(UserPoint, sizeof(*UserPoint), sizeof(LONG));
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
    W32kLeaveUser();
    return Rect.right > Rect.left && Rect.bottom > Rect.top;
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
    if (Context == 0 || (Window->Style & WS_CHILD) ||
        W32K_DPI_AWARENESS(Context) != DPI_AWARENESS_PER_MONITOR_AWARE || W32K_DPI_VERSION(Context) != 1)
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

    if (((ULONG)Mask | (ULONG)Values) & ~(ULONG)(DCDC_DISABLE_FONT_UPDATE | DCDC_DISABLE_RELAYOUT))
    {
        /* FIXME: the last error of an unknown behaviour stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_HANDLE);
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
