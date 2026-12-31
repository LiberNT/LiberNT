/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wait for a command on a connection of the SMB library
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>

#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>

#include "smbc.h"
#include "status.h"
#include "wait.h"

#define SMBC_WAIT_TICK_MS 1000
/* the time Windows gives an address to answer: its TCP sends the SYN at 0, 3 and 9 seconds and gives up at 21 */
#define SMBC_REACH_MS 21000

int
SmbcContextStatus(struct smb2_context *Ctx, const SMBC_CB *Cb, int Status)
{
    return SmbcStatusFromLibrary(Status, Cb->Done && Ctx != NULL ? (unsigned int)smb2_get_nterror(Ctx) : 0);
}

int
SmbcContextWait(struct smb2_context *Ctx, PSMBC_CB Cb, DWORD TimeoutMs)
{
    ULONGLONG Started = GetTickCount64(), Deadline = Started + TimeoutMs;
    DWORD ReachMs = Cb->ReachMs != 0 ? min(Cb->ReachMs, SMBC_REACH_MS) : SMBC_REACH_MS;

    while (!Cb->Done)
    {
        const t_socket *Sockets;
        WSAPOLLFD PollFds[64];
        size_t Count = 0, i, Serviced;
        int Fallback = -1, Wait, Ready;
        ULONGLONG Now = GetTickCount64();

        if (Cb->ConnectState != NULL && *Cb->ConnectState == SMBC_CONNECT_ABORTED)
            return -WSAECONNABORTED;
        if (Now >= Deadline)
            return -WSAETIMEDOUT;
        if (Cb->ConnectState != NULL && smb2_is_connected(Ctx))
            Cb->Reached = TRUE;
        if (Cb->ConnectState != NULL && Now - Started >= ReachMs && !Cb->Reached)
            return -WSAETIMEDOUT;
        Sockets = smb2_get_fds(Ctx, &Count, &Fallback);
        if (Count == 0)
        {
            SmbcLog("smbc: wait: no socket to poll (%s)\n", smb2_get_error(Ctx));
            return -EIO;
        }
        Count = min(Count, ARRAYSIZE(PollFds));
        for (i = 0; i < Count; i++)
        {
            PollFds[i].fd = Sockets[i];
            PollFds[i].events = (short)smb2_which_events(Ctx);
            PollFds[i].revents = 0;
        }
        Wait = Deadline - Now > SMBC_WAIT_TICK_MS ? SMBC_WAIT_TICK_MS : (int)(Deadline - Now);
        if (Fallback >= 0 && Fallback < Wait)
            Wait = Fallback;
        Ready = WSAPoll(PollFds, (ULONG)Count, Wait);
        if (Ready == SOCKET_ERROR)
            return -WSAGetLastError();
        for (Serviced = 0; Serviced < Count && PollFds[Serviced].revents == 0; Serviced++)
            ;
        if (Serviced < Count)
            Ready = smb2_service_fd(Ctx, PollFds[Serviced].fd, PollFds[Serviced].revents);
        else
            Ready = smb2_service_fd(Ctx, Wait == Fallback ? INVALID_SOCKET : PollFds[0].fd, 0);
        if (Ready < 0 && !Cb->Done)
            return -EIO;
    }
    return Cb->Status;
}
