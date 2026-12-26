/*
 * PROJECT:         ReactOS winsta.dll
 * FILE:            lib/winsta/server.c
 * PURPOSE:         WinStation
 * PROGRAMMER:      Samuel Serapión
 *
 */

#include "winsta.h"
#include <remoteconsole.h>
#include <tscounter.h>

VOID
WINSTAAPI WinStationOpenServerA(PVOID A)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI WinStationOpenServerW(PVOID A)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI WinStationCloseServer(PVOID A,
                                PVOID B,
                                PVOID C,
                                PVOID D)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI ServerGetInternetConnectorStatus(PVOID A,
                                           PVOID B,
                                           PVOID C)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI ServerSetInternetConnectorStatus(PVOID A,
                                           PVOID B,
                                           PVOID C)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI ServerQueryInetConnectorInformationA(PVOID A,
                                               PVOID B,
                                               PVOID C,
                                               PVOID D)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI ServerQueryInetConnectorInformationW(PVOID A,
                                               PVOID B,
                                               PVOID C,
                                               PVOID D)
{
    UNIMPLEMENTED;
}

VOID
WINSTAAPI WinStationServerPing(PVOID A)
{
    UNIMPLEMENTED;
}

/* The local session manager in session 0 keeps the counters */
static BOOL StateServerIsSystem(HANDLE Pipe)
{
    static SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    ULONG_PTR Buffer[32];
    PSECURITY_DESCRIPTOR Sd = (PSECURITY_DESCRIPTOR)Buffer;
    ULONG ServerSession = MAXDWORD, Length;
    PSID Owner = NULL, System = NULL;
    BOOLEAN Defaulted;
    BOOL IsSystem;

    if (!GetNamedPipeServerSessionId(Pipe, &ServerSession) || ServerSession != 0)
        return FALSE;
    if (!NT_SUCCESS(NtQuerySecurityObject(Pipe, OWNER_SECURITY_INFORMATION, Sd, sizeof(Buffer), &Length)) ||
        !NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Sd, &Owner, &Defaulted)) || !Owner ||
        !NT_SUCCESS(RtlAllocateAndInitializeSid(&NtAuthority, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &System)))
        return FALSE;
    IsSystem = RtlEqualSid(Owner, System);
    RtlFreeSid(System);
    return IsSystem;
}

static BOOL GetSessionCounters(SESSION_STATE_MESSAGE *Message)
{
    DWORD Bytes, Mode = PIPE_READMODE_MESSAGE;
    HANDLE Pipe;
    BOOL Done;

    RtlZeroMemory(Message, sizeof(*Message));
    Message->Code = SESSION_STATE_COUNTERS;
    Pipe = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (Pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(SESSION_STATE_PIPE, 5000))
        Pipe = CreateFileW(SESSION_STATE_PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (Pipe == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = StateServerIsSystem(Pipe) &&
           SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL) &&
           WriteFile(Pipe, Message, sizeof(*Message), &Bytes, NULL) &&
           ReadFile(Pipe, Message, sizeof(*Message), &Bytes, NULL) && Bytes == sizeof(*Message) &&
           Message->Status == ERROR_SUCCESS;
    CloseHandle(Pipe);
    return Done;
}

BOOLEAN
WINSTAAPI WinStationGetTermSrvCountersValue(HANDLE hServer,
                                            ULONG dwEntries,
                                            PTS_COUNTER pCounter)
{
    SESSION_STATE_MESSAGE Message;
    ULONG i;

    if (dwEntries > 0x1000 || (dwEntries && !pCounter))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!GetSessionCounters(&Message))
    {
        SetLastError(RPC_S_SERVER_UNAVAILABLE);
        return FALSE;
    }
    for (i = 0; i < dwEntries; i++)
    {
        pCounter[i].counterHead.bResult = TRUE;
        pCounter[i].startTime.QuadPart = 0;
        switch (pCounter[i].counterHead.dwCounterID)
        {
            case TERMSRV_TOTAL_SESSIONS:
                pCounter[i].dwValue = Message.Created;
                break;
            case TERMSRV_DISC_SESSIONS:
                pCounter[i].dwValue = Message.Disconnected;
                break;
            case TERMSRV_RECON_SESSIONS:
                pCounter[i].dwValue = Message.Reconnected;
                break;
            default:
                /* TODO: the counters of current and pending sessions and of logons */
                pCounter[i].counterHead.bResult = FALSE;
                pCounter[i].dwValue = 0;
                break;
        }
    }
    return TRUE;
}

VOID
WINSTAAPI _WinStationShadowTarget(PVOID A,
                                  PVOID B,
                                  PVOID C,
                                  PVOID D,
                                  PVOID E,
                                  PVOID F,
                                  PVOID G,
                                  PVOID H,
                                  PVOID I,
                                  PVOID J)
{
    UNIMPLEMENTED;
}
/* EOF */
