/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls to the windows of the calling thread, made without the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"
#include <w32kshared.h>
#include "../w32kclient/w32kclientp.h"
#include "ownwindow.h"

static
VOID
W32kClientFillProcParams(
    struct win_proc_params *Params,
    HWND Window,
    UINT Message,
    WPARAM WParam,
    LPARAM LParam,
    BOOL Ansi,
    ULONG Mapping,
    UINT DpiContext)
{
    Params->hwnd = Window;
    Params->msg = Message;
    Params->wparam = WParam;
    Params->lparam = LParam;
    Params->ansi = Ansi;
    Params->mapping = Mapping;
    Params->dpi_context = DpiContext;
}

/* Windows runs the procedures of these classes in the kernel, which drops a message without its data */
static
BOOL
W32kClientIsKernelProc(
    LONG ProcIndex)
{
    return ProcIndex == W32kProcMessage || ProcIndex == W32kProcMenu || ProcIndex == W32kProcDesktop ||
           ProcIndex == W32kProcIconTitle;
}

/* What NtUserMessageCall answers for a window of the calling thread; the kernel is asked when this returns FALSE */
BOOL
W32kClientOwnWindowParams(
    HWND Window,
    UINT Message,
    WPARAM WParam,
    LPARAM LParam,
    BOOL Ansi,
    ULONG Mapping,
    struct win_proc_params *Params)
{
    const W32K_USER_HANDLE_ENTRY *Entry = W32kClientWindowEntry(Window);
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    const W32K_WINDOW_VIEW *View;
    LONG ProcIndex;

    if (Entry == NULL || System == NULL || Entry->OwnerThreadId != GetCurrentThreadId() ||
        (Entry->Flags & W32K_USER_HANDLE_CONSOLE_OWNER))
    {
        return FALSE;
    }
    View = W32kClientWindowView(Window);
    if (View == NULL || (View->Flags & (W32K_WINDOW_SERVER_PROC | W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
        return FALSE;
    /* The kernel converts the coordinates between a thread and a window of another scale */
    if (ReadULongNoFence(&System->VirtualDpi) != 0 && (W32kClientVirtualDpi() != 0) !=
        (NTUSER_DPI_CONTEXT_GET_AWARENESS(View->DpiContext) == DPI_AWARENESS_UNAWARE))
    {
        return FALSE;
    }
    if (Mapping == WMCHAR_MAP_SENDMESSAGE &&
        (Message > W32K_WM_MAXIMUM || ReadAcquire(&System->WindowProcHooks) != 0))
    {
        return FALSE;
    }

    ProcIndex = View->ProcIndex;
    if (W32kClientIsKernelProc(ProcIndex))
        return FALSE;
    Params->func = (WNDPROC)(ProcIndex != W32K_NO_CLIENT_PROC ? W32K_BUILTIN_WINPROC(ProcIndex) :
                                                                (ULONG_PTR)View->WindowProc);
    Params->ansi_dst = !(View->Flags & W32K_WINDOW_UNICODE);
    if (!resolve_window_proc(Params, Ansi))
        return FALSE;
    W32kClientFillProcParams(Params, (HWND)W32K_MAKE_USER_HANDLE(W32K_USER_HANDLE_INDEX(Window), Entry->Unique), Message,
                             WParam, LParam, Ansi, Mapping, View->DpiContext);
    return TRUE;
}

BOOL
W32kClientCallProcParams(
    HWND Window,
    UINT Message,
    WPARAM WParam,
    LPARAM LParam,
    BOOL Ansi,
    struct win_proc_params *Params)
{
    const W32K_WINDOW_VIEW *View = W32kClientWindowView(Window);

    Params->ansi_dst = Ansi;
    if (View == NULL || Params->func == NULL || !resolve_window_proc(Params, Ansi))
        return FALSE;
    W32kClientFillProcParams(Params, Window, Message, WParam, LParam, Ansi, WMCHAR_MAP_CALLWINDOWPROC, View->DpiContext);
    return TRUE;
}
