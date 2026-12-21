/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The windows registered for WM_TOOLTIPDISMISS and the keys that dismiss their tooltips
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_TOOLTIP_SESSION
{
    LIST_ENTRY W32kTooltipDismissList;
    BOOLEAN W32kControlAlone;
} W32K_TOOLTIP_SESSION;

static
VOID
NTAPI
W32kInitializeTooltipSession(
    _Inout_ PVOID Part)
{
    W32K_TOOLTIP_SESSION *Session = Part;

    InitializeListHead(&Session->W32kTooltipDismissList);
}

W32K_DEFINE_SESSION_PART(W32kTooltipSession, W32K_TOOLTIP_SESSION, W32kInitializeTooltipSession);

#define W32kTooltipSessionOf() W32K_FULL_SESSION(W32kTooltipSession, W32K_TOOLTIP_SESSION)
#define W32kTooltipDismissList (W32kTooltipSessionOf()->W32kTooltipDismissList)
#define W32kControlAlone (W32kTooltipSessionOf()->W32kControlAlone)

static
VOID
W32kUnregisterTooltipDismiss(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->TooltipDismiss);
    ASSERT(!IsListEmpty(&W32kTooltipDismissList));

    RemoveEntryList(&Window->TooltipDismissLink);
    InitializeListHead(&Window->TooltipDismissLink);
    Window->TooltipDismiss = FALSE;
}

VOID
W32kTooltipDismissWindowGone(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->TooltipDismiss)
        W32kUnregisterTooltipDismiss(Window);
    ASSERT(!Window->TooltipDismiss);
}

static
VOID
W32kDismissTooltips(VOID)
{
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;

    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&W32kTooltipDismissList))
    {
        Window = CONTAINING_RECORD(W32kTooltipDismissList.Flink, W32K_WINDOW, TooltipDismissLink);
        W32kUnregisterTooltipDismiss(Window);
        if (!W32kWindowAlive(Window) || Window->Thread == NULL)
            continue;
        Queue = W32kThreadQueue(Window->Thread);
        if (Queue != NULL)
            W32kPostMessage(Queue, W32kWindowHandle(Window), WM_TOOLTIPDISMISS, 0, 0);
    }
}

VOID
W32kTooltipDismissKey(
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up,
    _In_ BOOLEAN Repeat)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Vk == VK_CONTROL)
    {
        if (!Up)
        {
            if (!Repeat)
                W32kControlAlone = TRUE;
            return;
        }
        if (W32kControlAlone)
        {
            W32kControlAlone = FALSE;
            W32kDismissTooltips();
        }
        return;
    }
    if (Up)
        return;
    W32kControlAlone = FALSE;
    if (Vk == VK_F10 && W32kIsAsyncKeyDown(VK_CONTROL) && W32kIsAsyncKeyDown(VK_SHIFT))
        W32kDismissTooltips();
}

BOOL
NTAPI
NtUserRegisterForTooltipDismissNotification(
    _In_ HWND Handle,
    _In_ TOOLTIP_DISMISS_FLAGS Flags)
{
    PW32K_WINDOW Window;
    BOOL Result;

    PAGED_CODE();

    if (Flags != TDF_REGISTER && Flags != TDF_UNREGISTER)
    {
        /* FIXME: the last error of unknown flags stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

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
        return FALSE;
    }
    if (Flags == TDF_REGISTER)
    {
        Result = !Window->TooltipDismiss;
        if (!Window->TooltipDismiss)
        {
            InsertTailList(&W32kTooltipDismissList, &Window->TooltipDismissLink);
            Window->TooltipDismiss = TRUE;
        }
        ASSERT(Window->TooltipDismiss);
    }
    else
    {
        Result = Window->TooltipDismiss;
        if (Window->TooltipDismiss)
            W32kUnregisterTooltipDismiss(Window);
        ASSERT(!Window->TooltipDismiss);
    }
    W32kLeaveUser();
    return Result;
}
