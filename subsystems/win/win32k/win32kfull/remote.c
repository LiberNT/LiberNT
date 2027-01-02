/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The requests a remote session's server makes of the screen: redrawing a rectangle or all of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_REMOTE_SESSION
{
    BOOLEAN Connected;
    BOOLEAN Disconnected;
    BOOLEAN ScreenUpdatesStopped;
    BOOLEAN Passthru;
    BOOLEAN ShadowPrepared;
    BOOLEAN Shadowing;
} W32K_REMOTE_SESSION, *PW32K_REMOTE_SESSION;

W32K_DEFINE_SESSION_PART(W32kRemoteSession, W32K_REMOTE_SESSION, NULL);

#define W32kRemoteSessionOf() W32K_FULL_SESSION(W32kRemoteSession, W32K_REMOTE_SESSION)

/* FIXME: the callers allowed to redraw the screen are not measured; SeTcbPrivilege stands in for the session's server */
static
BOOLEAN
W32kRemoteCallerTrusted(VOID)
{
    if (SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return TRUE;
    W32kSetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

/* The shown desktop repaints the part of the screen a rectangle in screen coordinates covers */
static
VOID
W32kRemoteRedraw(
    _In_opt_ const RECT *Rect)
{
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW DesktopWindow;
    W32K_RGN Region;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32kRemoteSessionOf()->ScreenUpdatesStopped)
        return;
    Desktop = W32kGetInputDesktop();
    if (Desktop == NULL || Desktop->FullState == NULL)
        return;
    DesktopWindow = W32kGetDesktopWindow(Desktop);
    if (DesktopWindow == NULL)
        return;
    if (Rect == NULL)
    {
        W32kRedrawWindow(DesktopWindow, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        return;
    }
    W32kRgnInitialize(&Region);
    W32kRgnSetRect(&Region, Rect->left - DesktopWindow->ClientRect.left, Rect->top - DesktopWindow->ClientRect.top,
                   Rect->right - DesktopWindow->ClientRect.left, Rect->bottom - DesktopWindow->ClientRect.top);
    W32kRedrawWindow(DesktopWindow, &Region, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    W32kRgnFree(&Region);
}

/* FIXME: whether an empty or inverted rectangle fails is not measured; it redraws nothing */
BOOL
APIENTRY
NtUserRemoteRedrawRectangle(
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right,
    _In_ LONG Bottom)
{
    RECT Rect;

    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    Rect.left = Left;
    Rect.top = Top;
    Rect.right = Right;
    Rect.bottom = Bottom;
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
        return TRUE;
    W32kEnterUserExclusive();
    W32kRemoteRedraw(&Rect);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserRemoteRedrawScreen(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteRedraw(NULL);
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the connect data and the display driver name are not measured; the session is only marked connected */
BOOL
APIENTRY
NtUserRemoteConnect(
    _In_ PVOID ConnectData,
    _In_ ULONG DriverNameLength,
    _In_reads_bytes_opt_(DriverNameLength) PWSTR DriverName)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(ConnectData);
    UNREFERENCED_PARAMETER(DriverNameLength);
    UNREFERENCED_PARAMETER(DriverName);
    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->Connected = TRUE;
    W32kRemoteSessionOf()->Disconnected = FALSE;
    W32kRemoteSessionOf()->ScreenUpdatesStopped = FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the disconnect desktop the session shows while no client is attached */
BOOL
APIENTRY
NtUserRemoteDisconnect(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->Disconnected = TRUE;
    W32kRemoteSessionOf()->ScreenUpdatesStopped = TRUE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the reconnect data is not measured; the screen is drawn again for the new client */
BOOL
APIENTRY
NtUserRemoteReconnect(
    _In_ PVOID ReconnectData)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(ReconnectData);
    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->Connected = TRUE;
    W32kRemoteSessionOf()->Disconnected = FALSE;
    W32kRemoteSessionOf()->ScreenUpdatesStopped = FALSE;
    W32kRemoteRedraw(NULL);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserRemoteStopScreenUpdates(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->ScreenUpdatesStopped = TRUE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the values of the connect state are not measured; TRUE stands for a session a client is attached to */
BOOL
APIENTRY
NtUserRemoteConnectState(VOID)
{
    BOOL Connected;

    PAGED_CODE();

    W32kEnterUserShared();
    Connected = W32kRemoteSessionOf()->Connected && !W32kRemoteSessionOf()->Disconnected;
    W32kLeaveUser();
    return Connected;
}

/* TODO: the notifications the session's server sends; each is accepted and dropped */
BOOL
APIENTRY
NtUserRemoteNotify(
    _In_ PVOID Notification)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Notification);
    return W32kRemoteCallerTrusted();
}

/* TODO: passing the session's output through to the console; the session only records the mode */
BOOL
APIENTRY
NtUserRemotePassthruEnable(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->Passthru = TRUE;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserRemotePassthruDisable(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->Passthru = FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the shadow display a shadowing client draws through; the session only records that one was prepared */
BOOL
APIENTRY
NtUserRemoteShadowSetup(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->ShadowPrepared = TRUE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the shadow client data is not measured and is not read; shadowing starts only after a setup */
BOOL
APIENTRY
NtUserRemoteShadowStart(
    _In_ PVOID ShadowData,
    _In_ ULONG ShadowDataLength)
{
    PW32K_REMOTE_SESSION Remote;
    BOOL Result;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(ShadowData);
    UNREFERENCED_PARAMETER(ShadowDataLength);
    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    Remote = W32kRemoteSessionOf();
    Result = Remote->ShadowPrepared;
    if (Result)
    {
        Remote->Shadowing = TRUE;
        W32kRemoteRedraw(NULL);
    }
    W32kLeaveUser();
    if (!Result)
        W32kSetLastError(ERROR_INVALID_FUNCTION);
    return Result;
}

BOOL
APIENTRY
NtUserRemoteShadowStop(VOID)
{
    PAGED_CODE();

    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kRemoteSessionOf()->Shadowing = FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the shadow client data is not measured and is not read; the shadow is stopped and forgotten */
BOOL
APIENTRY
NtUserRemoteShadowCleanup(
    _In_ PVOID ShadowData,
    _In_ ULONG ShadowDataLength)
{
    PW32K_REMOTE_SESSION Remote;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(ShadowData);
    UNREFERENCED_PARAMETER(ShadowDataLength);
    if (!W32kRemoteCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    Remote = W32kRemoteSessionOf();
    Remote->Shadowing = FALSE;
    Remote->ShadowPrepared = FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the console shadow channels; no console shadow is ever started, so there is none to stop */
BOOL
APIENTRY
NtUserRemoteConsoleShadowStop(VOID)
{
    PAGED_CODE();

    return W32kRemoteCallerTrusted();
}
