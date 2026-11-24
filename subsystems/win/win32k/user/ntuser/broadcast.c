/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Delivery of BroadcastSystemMessageEx to the windows of one or every desktop
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <win32k.h>

#define BROADCAST_HUNG_TIMEOUT 2000

typedef struct _BROADCAST_STATE
{
    BROADCASTPARM Parm;
    UINT SendFlags;
    UINT Timeout;
    BOOL Result;
    HWND Denied;
    HDESK DeniedDesktop;
} BROADCAST_STATE, *PBROADCAST_STATE;

static
BOOL
BroadcastToWindow(
    _Inout_ PBROADCAST_STATE State,
    _In_ HWND Window,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    ULONG_PTR Reply = 0;

    ASSERT(UserIsEnteredExclusive());

    if (State->Parm.flags & BSF_POSTMESSAGE)
    {
        UserPostMessage(Window, Msg, wParam, lParam);
        return TRUE;
    }
    if (!(State->Parm.flags & BSF_QUERY) && (State->Parm.flags & BSF_SENDNOTIFYMESSAGE))
    {
        UserSendNotifyMessage(Window, Msg, wParam, lParam);
        return TRUE;
    }

    if (!co_IntSendMessageTimeout(Window, Msg, wParam, lParam, State->SendFlags, State->Timeout, &Reply))
    {
        if ((State->Parm.flags & BSF_QUERY) && !(State->Parm.flags & BSF_FORCEIFHUNG) &&
            EngGetLastError() == ERROR_TIMEOUT)
        {
            State->Result = FALSE;
        }
        return TRUE;
    }
    if ((State->Parm.flags & BSF_QUERY) && Reply == BROADCAST_QUERY_DENY)
    {
        State->Denied = Window;
        State->Result = FALSE;
        return FALSE;
    }
    return TRUE;
}

static
BOOL
BroadcastToDesktop(
    _Inout_ PBROADCAST_STATE State,
    _In_ PDESKTOP Desktop,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PWND DesktopWindow;
    HWND *List;
    ULONG Index;
    BOOL Continue = TRUE;

    ASSERT(UserIsEnteredExclusive());

    if (!Desktop->pDeskInfo || !(DesktopWindow = Desktop->pDeskInfo->spwnd))
        return TRUE;
    List = IntWinListChildren(DesktopWindow);
    if (!List)
        return TRUE;

    Continue = BroadcastToWindow(State, UserHMGetHandle(DesktopWindow), Msg, wParam, lParam);
    for (Index = 0; Continue && List[Index]; Index++)
    {
        PWND Window = UserGetWindowObject(List[Index]);

        if (!Window)
            continue;
        if (Window->fnid == FNID_MENU || Window->pcls->atomClassName == gpsi->atomSysClass[ICLS_SWITCH])
            continue;
        if ((State->Parm.flags & BSF_IGNORECURRENTTASK) && Window->head.pti == gptiCurrent)
            continue;
        Continue = BroadcastToWindow(State, List[Index], Msg, wParam, lParam);
    }
    ExFreePoolWithTag(List, USERTAG_WINDOWLIST);

    if (!Continue && State->Denied)
        State->DeniedDesktop = (HDESK)UserHMGetHandle(DesktopWindow);
    return Continue;
}

static
VOID
BroadcastToAllDesktops(
    _Inout_ PBROADCAST_STATE State,
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PWINSTATION_OBJECT WindowStation = UserGetInputWindowStation(PsGetCurrentProcess());
    PDESKTOP *Desktops;
    ULONG Count, Index;

    ASSERT(UserIsEnteredExclusive());

    if (!WindowStation || !ObReferenceObjectSafe(WindowStation))
        return;
    if (!NT_SUCCESS(IntReferenceStationDesktops(WindowStation, USERTAG_WINDOWLIST, &Desktops, &Count)))
    {
        State->Result = FALSE;
        ObDereferenceObject(WindowStation);
        return;
    }

    for (Index = 0; Index < Count; Index++)
    {
        if (!BroadcastToDesktop(State, Desktops[Index], Msg, wParam, lParam))
            break;
    }
    IntDereferenceStationDesktops(Desktops, Count, USERTAG_WINDOWLIST);
    ObDereferenceObject(WindowStation);
}

LRESULT
FASTCALL
co_UserBroadcastSystemMessage(
    _In_ UINT Msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _In_ ULONG_PTR ResultInfo)
{
    BROADCAST_STATE State;
    PBROADCASTPARM Caller = (PBROADCASTPARM)ResultInfo;

    ASSERT(UserIsEnteredExclusive());

    if (!Caller)
        return FALSE;
    RtlZeroMemory(&State, sizeof(State));
    _SEH2_TRY
    {
        ProbeForWrite(Caller, sizeof(BROADCASTPARM), 1);
        RtlCopyMemory(&State.Parm, Caller, sizeof(BROADCASTPARM));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    /* TODO: BSF_LUID does not restrict delivery to the windows of the given logon session */
    State.Result = TRUE;
    State.SendFlags = SMTO_NORMAL;
    if (State.Parm.flags & (BSF_FORCEIFHUNG | BSF_NOHANG))
        State.SendFlags |= SMTO_ABORTIFHUNG;
    if (State.Parm.flags & BSF_NOTIMEOUTIFNOTHUNG)
        State.SendFlags |= SMTO_NOTIMEOUTIFNOTHUNG;
    if (State.SendFlags & (SMTO_ABORTIFHUNG | SMTO_NOTIMEOUTIFNOTHUNG))
        State.Timeout = BROADCAST_HUNG_TIMEOUT;

    if ((State.Parm.recipients & BSM_ALLDESKTOPS) || State.Parm.recipients == BSM_ALLCOMPONENTS)
    {
        BroadcastToAllDesktops(&State, Msg, wParam, lParam);
    }
    else if (State.Parm.recipients & BSM_APPLICATIONS)
    {
        PWND DesktopWindow = UserGetDesktopWindow();

        if (DesktopWindow && DesktopWindow->head.rpdesk)
            BroadcastToDesktop(&State, DesktopWindow->head.rpdesk, Msg, wParam, lParam);
    }

    if (State.Parm.flags & BSF_QUERY)
    {
        _SEH2_TRY
        {
            Caller->hDesk = State.DeniedDesktop;
            Caller->hWnd = State.Denied;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }
    return State.Result;
}
