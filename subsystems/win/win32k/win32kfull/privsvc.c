/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Services of system components: clipboard access checks, content rectangles, process boosts and capabilities
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: how many content rectangles the system keeps is not measured */
#define W32K_CONTENT_RECTS 16

typedef struct _W32K_SYSTEM_SERVICE_SESSION
{
    ULONG ContentRectCount;
    RECT ContentRects[W32K_CONTENT_RECTS];
    DWORD ActiveMonitorProcess;
} W32K_SYSTEM_SERVICE_SESSION;

W32K_DEFINE_SESSION_PART(W32kSystemServiceSession, W32K_SYSTEM_SERVICE_SESSION, NULL);

#define W32kSystemServiceSessionOf() W32K_FULL_SESSION(W32kSystemServiceSession, W32K_SYSTEM_SERVICE_SESSION)

static
BOOLEAN
W32kSystemCallerTrusted(VOID)
{
    if (SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return TRUE;
    W32kSetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static
BOOL
W32kSystemWindowCheck(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    W32kLeaveUser();
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: the arguments are not measured: a process id and where the answer goes stand in; every process may use the clipboard */
BOOL
APIENTRY
NtUserCheckProcessForClipboardAccess(
    _In_ DWORD ProcessId,
    _Out_ PBOOL Allowed)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(ProcessId);
    _SEH2_TRY
    {
        ProbeForWrite(Allowed, sizeof(*Allowed), sizeof(ULONG));
        *Allowed = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* TODO: the token of the process the clipboard data came from; it is not kept with the data */
BOOL
APIENTRY
NtUserGetClipboardAccessToken(
    _Out_opt_ PHANDLE Token,
    _In_ ACCESS_MASK Access)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Token);
    UNREFERENCED_PARAMETER(Access);
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: the content rectangles are not taken into account when windows are placed; they are only kept */
BOOL
APIENTRY
NtUserSetSystemContentRects(
    _In_ UINT Count,
    _In_reads_opt_(Count) const RECT *UserRects)
{
    RECT Rects[W32K_CONTENT_RECTS];
    W32K_SYSTEM_SERVICE_SESSION *Session;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (!W32kSystemCallerTrusted())
        return FALSE;
    if (Count > W32K_CONTENT_RECTS || (Count != 0 && UserRects == NULL))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Count != 0)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserRects, Count * sizeof(RECT), sizeof(ULONG));
            RtlCopyMemory(Rects, UserRects, Count * sizeof(RECT));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }
    W32kEnterUserExclusive();
    Session = W32kSystemServiceSessionOf();
    RtlCopyMemory(Session->ContentRects, Rects, Count * sizeof(RECT));
    Session->ContentRectCount = Count;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the arguments are not measured: the capacity in and the count out, then the rectangles, stand in */
BOOL
APIENTRY
NtUserGetSystemContentRects(
    _Inout_ PUINT UserCount,
    _Out_writes_opt_(*UserCount) PRECT UserRects)
{
    RECT Rects[W32K_CONTENT_RECTS];
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Capacity = 0;
    ULONG Count;

    PAGED_CODE();

    if (UserCount == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    Count = W32kSystemServiceSessionOf()->ContentRectCount;
    ASSERT(Count <= W32K_CONTENT_RECTS);
    RtlCopyMemory(Rects, W32kSystemServiceSessionOf()->ContentRects, Count * sizeof(RECT));
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(ULONG));
        Capacity = *UserCount;
        *UserCount = Count;
        if (UserRects != NULL && Capacity >= Count && Count != 0)
        {
            ProbeForWrite(UserRects, Count * sizeof(RECT), sizeof(ULONG));
            RtlCopyMemory(UserRects, Rects, Count * sizeof(RECT));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (Count != 0 && (UserRects == NULL || Capacity < Count))
    {
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    return TRUE;
}

/* TODO: the process a monitor's foreground belongs to does not change scheduling; it is only kept */
/* FIXME: the arguments are not measured: the monitor and a process id stand in */
BOOL
APIENTRY
NtUserSetActiveProcessForMonitor(
    _In_opt_ HMONITOR Monitor,
    _In_ DWORD ProcessId)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Monitor);
    if (!W32kSystemCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kSystemServiceSessionOf()->ActiveMonitorProcess = ProcessId;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the DPIs of the processes with windows on screen; none is reported */
DWORD
APIENTRY
NtUserGetActiveProcessesDpis(VOID)
{
    PAGED_CODE();

    return 0;
}

/* TODO: completion packets of queue events; none is ever queued */
BOOL
APIENTRY
NtUserCancelQueueEventCompletionPacket(VOID)
{
    PAGED_CODE();

    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: completion packets of queue events; none is ever queued */
BOOL
APIENTRY
NtUserReassociateQueueEventCompletionPacket(VOID)
{
    PAGED_CODE();

    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: rotating the screen to the orientation sensor's reading; there is no orientation sensor */
BOOL
APIENTRY
NtUserAutoRotateScreen(
    _In_ DWORD Orientation)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Orientation);
    W32kSetLastError(ERROR_DEVICE_NOT_CONNECTED);
    return FALSE;
}

/* TODO: the theme service's change event is not broadcast to windows; the call is accepted */
BOOL
APIENTRY
NtUserBroadcastThemeChangeEvent(
    _In_ DWORD Event,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Flags);
    return W32kSystemCallerTrusted();
}

/* TODO: the activation filter of the shell; activations are not filtered */
BOOL
APIENTRY
NtUserSetActivationFilter(
    _In_ DWORD Filter,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Filter);
    UNREFERENCED_PARAMETER(Flags);
    if (!W32kSystemCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the window a resource broker grants resources for; resources are not brokered */
BOOL
APIENTRY
NtUserSetTargetForResourceBrokering(
    _In_opt_ HWND Handle,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    if (!W32kSystemCallerTrusted())
        return FALSE;
    if (Handle != NULL && !W32kSystemWindowCheck(Handle))
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the slicer of the composed desktop; there is none */
BOOL
APIENTRY
NtUserSlicerControl(
    _In_ DWORD Control,
    _In_opt_ PVOID Data,
    _In_ ULONG Size,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Control);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Flags);
    if (!W32kSystemCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: making display configurations functional for the display configuration service; none is changed */
BOOL
APIENTRY
NtUserFunctionalizeDisplayConfig(
    _In_ DWORD Flags,
    _In_opt_ PVOID Paths,
    _In_ ULONG PathCount,
    _In_opt_ PVOID Modes,
    _In_ ULONG ModeCount,
    _In_ DWORD Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Paths);
    UNREFERENCED_PARAMETER(PathCount);
    UNREFERENCED_PARAMETER(Modes);
    UNREFERENCED_PARAMETER(ModeCount);
    UNREFERENCED_PARAMETER(Reserved);
    if (!W32kSystemCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the UI context of a process; its layout is not measured, so none is returned */
BOOL
APIENTRY
NtUserGetProcessUIContextInformation(
    _In_ HANDLE Process,
    _Out_opt_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Info);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* FIXME: the meaning of the arguments is not known: the window is checked */
BOOL
APIENTRY
NtUserDwmWindowNotificationsEnabled(
    _In_ HWND Handle)
{
    PAGED_CODE();

    return W32kSystemWindowCheck(Handle);
}

/* FIXME: the meaning of the arguments is not known: GetProp's window and name stand in */
HANDLE
APIENTRY
NtUserGetProp2(
    _In_ HWND Handle,
    _In_ PCWSTR Name)
{
    PAGED_CODE();

    return W32kGetWindowProperty(Handle, Name);
}

/* FIXME: the meaning of the arguments is not known: SetProp's window, name and data stand in */
BOOL
APIENTRY
NtUserSetProp2(
    _In_ HWND Handle,
    _In_ PCWSTR Name,
    _In_opt_ HANDLE Data)
{
    PAGED_CODE();

    return NtUserSetProp(Handle, Name, Data);
}

/* FIXME: the meaning of the arguments is not known: the window and whether it is raised stand in; it moves to the top or the bottom without activation */
BOOL
APIENTRY
NtUserRaiseLowerShellWindow(
    _In_ HWND Handle,
    _In_ BOOL Raise)
{
    PAGED_CODE();

    return NtUserSetWindowPos(Handle, Raise ? HWND_TOP : HWND_BOTTOM, 0, 0, 0, 0,
                              SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

/* TODO: power throttling of a process the shell names; nothing is throttled */
/* FIXME: the meaning of the arguments is not known: the process and the setting stand in */
BOOL
APIENTRY
NtUserSetAdditionalPowerThrottlingProcess(
    _In_opt_ HANDLE Process,
    _In_ ULONG Throttle,
    _In_opt_ PVOID Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Throttle);
    UNREFERENCED_PARAMETER(Reserved);
    return W32kSystemCallerTrusted();
}

/* TODO: the scheduling boost of the process the shell brings to the foreground; nothing is boosted */
/* FIXME: the meaning of the arguments is not known: the process and the setting stand in */
BOOL
APIENTRY
NtUserShellForegroundBoostProcess(
    _In_opt_ HANDLE Process,
    _In_ BOOL Boost)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Boost);
    return W32kSystemCallerTrusted();
}

/* TODO: windows the compositor reports as covered are not treated as hidden; the report is accepted */
/* FIXME: the meaning of the arguments is not known: the states and their count stand in */
BOOL
APIENTRY
NtUserSetCoveredWindowStates(
    _In_opt_ PVOID States,
    _In_ ULONG Count,
    _In_opt_ PVOID Reserved)
{
    BOOLEAN Compositor;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(States);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Reserved);
    W32kEnterUserShared();
    Compositor = W32kIsCompositorCaller();
    W32kLeaveUser();
    if (!Compositor)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

/* TODO: capabilities of window stations and desktops; none is granted */
/* FIXME: the meaning of the arguments is not known: the object, the capability and the setting stand in */
BOOL
APIENTRY
NtUserSetUserObjectCapability(
    _In_ HANDLE Object,
    _In_ DWORD Capability,
    _In_ ULONG Enable,
    _In_opt_ PVOID Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Capability);
    UNREFERENCED_PARAMETER(Enable);
    UNREFERENCED_PARAMETER(Reserved);
    if (!W32kSystemCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the messages a window may receive from less trusted processes; the window is checked and nothing is changed */
/* FIXME: the meaning of the arguments is not known: the window, the message and the capability stand in */
BOOL
APIENTRY
NtUserSetWindowMessageCapability(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ DWORD Capability,
    _In_opt_ PVOID Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(Capability);
    UNREFERENCED_PARAMETER(Reserved);
    return W32kSystemWindowCheck(Handle);
}
