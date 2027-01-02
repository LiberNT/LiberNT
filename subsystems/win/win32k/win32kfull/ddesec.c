/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DDE servers impersonating their clients
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: the last errors of refused calls stand in until measured */
BOOL
NTAPI
NtUserImpersonateDdeClientWindow(
    _In_ HWND ClientHandle,
    _In_ HWND ServerHandle)
{
    SECURITY_QUALITY_OF_SERVICE Qos;
    SECURITY_CLIENT_CONTEXT Context;
    PW32K_WINDOW Client, Server;
    PETHREAD ClientThread;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserShared();
    Client = W32kValidateWindow(ClientHandle);
    Server = W32kValidateWindow(ServerHandle);
    if (Client == NULL || Server == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Server->Thread != W32kGetCurrentThread() || Client->Thread == NULL || Client->Thread == Server->Thread)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    ClientThread = Client->Thread->Thread;
    ASSERT(ClientThread != NULL);
    ObReferenceObject(ClientThread);
    W32kLeaveUser();

    /* FIXME: the quality of service the client set with DdeSetQualityOfService is not passed to win32k; the default stands in */
    Qos.Length = sizeof(Qos);
    Qos.ImpersonationLevel = SecurityImpersonation;
    Qos.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Qos.EffectiveOnly = FALSE;
    /* TODO: impersonate only a client in a DDE conversation with the server window */
    Status = SeCreateClientSecurity(ClientThread, &Qos, FALSE, &Context);
    ObDereferenceObject(ClientThread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Status = SeImpersonateClientEx(&Context, PsGetCurrentThread());
    SeDeleteClientSecurity(&Context);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}
