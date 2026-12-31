/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wait for a command on a connection of the SMB library
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_WAIT_H_
#define _SMBC_WAIT_H_

struct smb2_context;

#define SMBC_CONNECT_IDLE    0
#define SMBC_CONNECT_RUNNING 1
#define SMBC_CONNECT_ABORTED 2

typedef struct _SMBC_CB {
    int Done;
    int Status;
    void *Data;
    PVOID Copy;
    ULONG CopySize;
    PUCHAR CopyBuffer;
    ULONG CopyBufferCapacity;
    ULONG CopyBufferLength;
    HANDLE Event;
    BOOL Owned;                     /* the first member of a heap block, with everything that the command refers to */
    BOOL Left;                      /* nobody waits any more: the answer frees the block */
    BOOL Announce;                  /* the driver hears that the server has been asked */
    const volatile LONG *ConnectState;
    DWORD ReachMs;                  /* the time an address gets to answer, or 0 for the usual one */
    BOOL Reached;                   /* a computer took the connection */
} SMBC_CB, *PSMBC_CB;

int SmbcContextWait(struct smb2_context *Ctx, PSMBC_CB Cb, DWORD TimeoutMs);
int SmbcContextStatus(struct smb2_context *Ctx, const SMBC_CB *Cb, int Status);

#endif /* !_SMBC_WAIT_H_ */
