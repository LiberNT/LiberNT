/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Composition services of windows: DirectComposition targets, layout and resize synchronization, redirection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_DCOMP_TARGET_BOTTOM 0x01
#define W32K_DCOMP_TARGET_TOPMOST 0x02

static
PW32K_WINDOW
W32kCompositionWindowLocked(
    _In_ HWND Handle,
    _In_ BOOLEAN OwnProcess)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (OwnProcess && (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess()))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return Window;
}

static
BOOL
W32kCheckCompositionWindow(
    _In_ HWND Handle,
    _In_ BOOLEAN OwnProcess)
{
    PW32K_WINDOW Window;

    W32kEnterUserShared();
    Window = W32kCompositionWindowLocked(Handle, OwnProcess);
    W32kLeaveUser();
    return Window != NULL;
}

/* TODO: the target's visual tree is not composed over or under the window; the target is only kept */
/* FIXME: the third argument is not measured and is ignored */
BOOL
APIENTRY
NtUserCreateDCompositionHwndTarget(
    _In_ HWND Handle,
    _In_ BOOL Topmost,
    _In_opt_ PVOID Reserved)
{
    PW32K_WINDOW Window;
    UCHAR Target = Topmost ? W32K_DCOMP_TARGET_TOPMOST : W32K_DCOMP_TARGET_BOTTOM;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Reserved);
    W32kEnterUserExclusive();
    Window = W32kCompositionWindowLocked(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Window->DCompTargets & Target)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    Window->DCompTargets |= Target;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserDestroyDCompositionHwndTarget(
    _In_ HWND Handle,
    _In_ BOOL Topmost)
{
    PW32K_WINDOW Window;
    UCHAR Target = Topmost ? W32K_DCOMP_TARGET_TOPMOST : W32K_DCOMP_TARGET_BOTTOM;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kCompositionWindowLocked(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (!(Window->DCompTargets & Target))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    Window->DCompTargets &= ~Target;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the redirection bitmap of a window as a composition surface; it is not shared */
BOOL
APIENTRY
NtUserGetDCompositionHwndBitmap(
    _In_ HWND Handle,
    _Out_opt_ PHANDLE Bitmap)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Bitmap);
    if (!W32kCheckCompositionWindow(Handle, FALSE))
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the composition object a resize waits on before it is shown; there is none */
BOOL
APIENTRY
NtUserGetResizeDCompositionSynchronizationObject(
    _In_ HWND Handle,
    _Out_opt_ PHANDLE Object)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Object);
    if (!W32kCheckCompositionWindow(Handle, TRUE))
        return FALSE;
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* FIXME: resizes are shown without waiting for the composition commit, so there is nothing to confirm */
BOOL
APIENTRY
NtUserConfirmResizeCommit(
    _In_ HWND Handle)
{
    PAGED_CODE();

    return W32kCheckCompositionWindow(Handle, TRUE);
}

static
BOOL
W32kSetLayoutUpdating(
    _In_ HWND Handle,
    _In_ BOOLEAN Updating)
{
    PW32K_WINDOW Window;

    W32kEnterUserExclusive();
    Window = W32kCompositionWindowLocked(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Window->LayoutUpdating = Updating;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the window's frames are not held back while its layout updates; the state is only kept */
BOOL
APIENTRY
NtUserBeginLayoutUpdate(
    _In_ HWND Handle)
{
    PAGED_CODE();

    return W32kSetLayoutUpdating(Handle, TRUE);
}

BOOL
APIENTRY
NtUserLayoutCompleted(
    _In_ HWND Handle)
{
    PAGED_CODE();

    return W32kSetLayoutUpdating(Handle, FALSE);
}

/* TODO: the transition is not animated; the window is checked and the request accepted */
/* FIXME: the arguments after the window are not measured */
BOOL
APIENTRY
NtUserSetWindowCompositionTransition(
    _In_ HWND Handle,
    _In_ DWORD Transition,
    _In_ DWORD Flags,
    _In_opt_ PVOID Data,
    _In_ ULONG Size,
    _In_opt_ HANDLE Event,
    _In_ DWORD Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Transition);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Reserved);
    return W32kCheckCompositionWindow(Handle, TRUE);
}

/* TODO: the composition information of a window; its layout is not measured, so none is returned */
BOOL
APIENTRY
NtUserGetWindowCompositionInfo(
    _In_ HWND Handle,
    _Out_opt_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Info);
    if (!W32kCheckCompositionWindow(Handle, FALSE))
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the redirection information of a window; its layout is not measured, so none is returned */
BOOL
APIENTRY
NtUserHwndQueryRedirectionInfo(
    _In_ HWND Handle,
    _In_ DWORD InfoClass,
    _Out_opt_ PVOID Info,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(InfoClass);
    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(Size);
    if (!W32kCheckCompositionWindow(Handle, FALSE))
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the redirection information of a window; its layout is not measured, so none is taken */
BOOL
APIENTRY
NtUserHwndSetRedirectionInfo(
    _In_ HWND Handle,
    _In_ DWORD InfoClass,
    _In_opt_ PVOID Info,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(InfoClass);
    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(Size);
    if (!W32kCheckCompositionWindow(Handle, TRUE))
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

static
BOOL
W32kCompositorOnly(VOID)
{
    BOOLEAN Compositor;

    W32kEnterUserShared();
    Compositor = W32kIsCompositorCaller();
    W32kLeaveUser();
    if (!Compositor)
        W32kSetLastError(ERROR_ACCESS_DENIED);
    return Compositor;
}

/* TODO: what the compositor's validation of a window changes; the window is checked and the call accepted */
BOOL
APIENTRY
NtUserDwmValidateWindow(
    _In_ HWND Handle,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    if (!W32kCompositorOnly())
        return FALSE;
    return W32kCheckCompositionWindow(Handle, FALSE);
}

/* TODO: the compositor's thumbnail of the default desktop; it is accepted and not kept */
BOOL
APIENTRY
NtUserUpdateDefaultDesktopThumbnail(
    _In_opt_ HANDLE Surface,
    _In_ DWORD Width,
    _In_ DWORD Height,
    _In_ DWORD Format,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Surface);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Flags);
    return W32kCompositorOnly();
}

/* TODO: a color transform of the composed desktop; the compositor applies none */
BOOL
APIENTRY
NtUserSetDesktopColorTransform(
    _In_opt_ PVOID Transform)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Transform);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the tracking information the compositor keeps for a window it animates; it is accepted and not kept */
BOOL
APIENTRY
NtUserUpdateWindowTrackingInfo(
    _In_ HWND Handle,
    _In_ DWORD InfoClass,
    _In_opt_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(InfoClass);
    UNREFERENCED_PARAMETER(Info);
    return W32kCheckCompositionWindow(Handle, FALSE);
}

/* FIXME: the value is not measured; no window has asynchronous tracking information, so 0 is returned */
LONGLONG
APIENTRY
NtUserGetWindowTrackInfoAsync(
    _In_ HWND Handle)
{
    PAGED_CODE();

    W32kCheckCompositionWindow(Handle, FALSE);
    return 0;
}

/* TODO: hints that tell input routing which sinks a window's visuals carry; they are accepted and not kept */
BOOL
APIENTRY
NtUserUpdateWindowInputSinkHints(
    _In_ HWND Handle,
    _In_ DWORD Hints)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Hints);
    return W32kCheckCompositionWindow(Handle, TRUE);
}

/* TODO: the input sink of the desktop visual; desktop input is routed to windows only */
BOOL
APIENTRY
NtUserSetDesktopVisualInputSink(
    _In_opt_ HWND Handle,
    _In_opt_ HANDLE Sink)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Sink);
    if (!W32kCompositorOnly())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}
