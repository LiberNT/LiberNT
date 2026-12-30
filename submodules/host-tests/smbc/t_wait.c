/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A logon that times out or loses its connection is reported as failed by the SMB engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "base/services/smbc/status.c"
#include "base/services/smbc/wait.c"
#include <errno.h>
#include <hostcheck.h>

static ULONGLONG Clock;
static t_socket Socket[100] = { 5 };
static size_t SocketCount;
static int PollResult, ServiceResult, WinsockError, CompleteAfter, CompleteStatus, NtError, Polls;
static BOOL Reached;
static int ClosedAfter;
static SMBC_CB Cb;

VOID SmbcLog(const char *Format, ...) { UNREFERENCED_PARAMETER(Format); }
ULONGLONG WINAPI GetTickCount64(VOID) { return Clock; }
int WSAAPI WSAGetLastError(VOID) { return WinsockError; }
const char *smb2_get_error(struct smb2_context *Ctx) { UNREFERENCED_PARAMETER(Ctx); return ""; }
int smb2_get_nterror(struct smb2_context *Ctx) { UNREFERENCED_PARAMETER(Ctx); return NtError; }
int smb2_which_events(struct smb2_context *Ctx) { UNREFERENCED_PARAMETER(Ctx); return POLLIN; }

int smb2_is_connected(struct smb2_context *Ctx) { UNREFERENCED_PARAMETER(Ctx); return Reached; }

const t_socket *smb2_get_fds(struct smb2_context *Ctx, size_t *Count, int *Timeout)
{
    UNREFERENCED_PARAMETER(Ctx);
    *Count = SocketCount;
    *Timeout = -1;
    return Socket;
}

int smb2_service_fd(struct smb2_context *Ctx, t_socket Fd, int Events)
{
    UNREFERENCED_PARAMETER(Ctx);
    UNREFERENCED_PARAMETER(Fd);
    UNREFERENCED_PARAMETER(Events);
    if (ClosedAfter != 0 && Polls >= ClosedAfter)
        Reached = FALSE;
    if (CompleteAfter != 0 && Polls >= CompleteAfter)
    {
        Cb.Status = CompleteStatus;
        Cb.Done = 1;
    }
    return ServiceResult;
}

int WSAAPI WSAPoll(LPWSAPOLLFD Fds, ULONG Count, INT Timeout)
{
    UNREFERENCED_PARAMETER(Count);
    HOST_CHECK(Timeout > 0);
    Polls++;
    Clock += Timeout;
    if (PollResult > 0)
        Fds[0].revents = POLLIN;
    return PollResult;
}

static NTSTATUS Run(void)
{
    struct smb2_context *Ctx = (struct smb2_context *)Socket;

    RtlZeroMemory(&Cb, sizeof(Cb));
    Polls = 0;
    return SmbcContextStatus(Ctx, &Cb, SmbcContextWait(Ctx, &Cb, 3500));
}

/* how long a connect that nothing answers lasts */
static ULONGLONG Connect(DWORD ReachMs, NTSTATUS *Status)
{
    static const volatile LONG Running = SMBC_CONNECT_RUNNING;
    struct smb2_context *Ctx = (struct smb2_context *)Socket;
    ULONGLONG Started = Clock;

    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.ConnectState = &Running;
    Cb.ReachMs = ReachMs;
    *Status = SmbcContextStatus(Ctx, &Cb, SmbcContextWait(Ctx, &Cb, 95000));
    return Clock - Started;
}

static void Reset(void)
{
    SocketCount = 1;
    PollResult = ServiceResult = WinsockError = CompleteAfter = CompleteStatus = NtError = ClosedAfter = 0;
}

int main(void)
{
    NTSTATUS Status;
    ULONGLONG Lasted;

    Reset();
    Status = Run();
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT, "a silent server: %08X", (unsigned)Status);
    HOST_CHECK(Polls == 4);

    Reset();
    NtError = (int)SMBC_STATUS_OBJECT_NAME_NOT_FOUND;
    Status = Run();
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT, "a silent server after a failed command: %08X", (unsigned)Status);

    Reset();
    SocketCount = 0;
    Status = Run();
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED, "no socket left: %08X", (unsigned)Status);

    Reset();
    PollResult = 1;
    ServiceResult = -1;
    Status = Run();
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED, "the connection was lost: %08X", (unsigned)Status);

    /* a server with many addresses, all of which are tried by now */
    for (SocketCount = 9; SocketCount <= ARRAYSIZE(Socket); SocketCount += 91)
    {
        PollResult = 1;
        ServiceResult = 0;
        CompleteAfter = 2;
        CompleteStatus = 0;
        Status = Run();
        HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS, "%u addresses: %08X", (unsigned)SocketCount, (unsigned)Status);
    }

    Reset();
    PollResult = SOCKET_ERROR;
    WinsockError = WSAECONNRESET;
    Status = Run();
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED, "the poll failed: %08X", (unsigned)Status);

    Reset();
    PollResult = 1;
    ServiceResult = -1;
    CompleteAfter = 1;
    CompleteStatus = -EACCES;
    NtError = (int)SMBC_STATUS_LOGON_FAILURE;
    Status = Run();
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_LOGON_FAILURE, "a refused logon: %08X", (unsigned)Status);

    Reset();
    PollResult = 1;
    CompleteAfter = 2;
    Status = Run();
    HOST_CHECK_MSG(Status == SMBC_STATUS_SUCCESS, "a logon: %08X", (unsigned)Status);
    HOST_CHECK(Polls == 2);

    Reset();
    Lasted = Connect(0, &Status);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT && Lasted == 21000, "nothing at the address: %08X after %u ms",
                   (unsigned)Status, (unsigned)Lasted);
    HOST_CHECK(!Cb.Reached);
    Lasted = Connect(5000, &Status);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT && Lasted == 5000, "another address waits: %08X after %u ms",
                   (unsigned)Status, (unsigned)Lasted);
    HOST_CHECK(Connect(60000, &Status) == 21000);

    /* a server that took the connection and has closed it again */
    PollResult = 1;
    ClosedAfter = 2;
    ServiceResult = 0;
    Reached = TRUE;
    CompleteAfter = 3;
    CompleteStatus = -EIO;
    Connect(5000, &Status);
    HOST_CHECK_MSG(Cb.Reached && !Reached, "%08X", (unsigned)Status);
    Reached = TRUE;
    CompleteAfter = 0;
    HOST_CHECK(Connect(5000, &Status) == 95000);
    Reset();
    Reached = TRUE;
    HOST_CHECK(Connect(5000, &Status) == 95000 && Cb.Reached);
    Lasted = Connect(0, &Status);
    HOST_CHECK_MSG(Status == (NTSTATUS)SMBC_STATUS_IO_TIMEOUT && Lasted == 95000, "a slow logon: %08X after %u ms",
                   (unsigned)Status, (unsigned)Lasted);
    return HOST_CHECK_DONE();
}
