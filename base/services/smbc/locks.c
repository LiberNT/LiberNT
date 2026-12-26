/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Byte-range locks that stay here while the server lets this client write alone, and their way to the server
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <assert.h>

#include "engine_core.h"
#include "cache.h"
#include "mrxsmb_write.h"

/* The server knows every lock of the open when this succeeds, and is asked about the next ones. The open's share is
 * selected. */
NTSTATUS
SmbcLocksSend(PSMBC_OPEN Open, DWORD TimeoutMs)
{
    SMB2_LOCK_ELEMENT Elements[SMBC_LOCKS_HERE];
    struct smb2_lock_request Request = { 0 };
    NTSTATUS Status;
    SMBC_CB Cb;

    C_ASSERT(sizeof(SMB2_LOCK_ELEMENT) == sizeof(struct smb2_lock_element));
    Status = SmbcConnectionSelect(Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    Request.lock_count = (uint16_t)SmbcOpenLocksTake(Open, Elements);
    if (Request.lock_count == 0)
        return SMBC_STATUS_SUCCESS;
    Request.locks = (struct smb2_lock_element *)Elements;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_lock_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb), &Cb,
                                   TimeoutMs, FALSE);
    return Status == SMBC_STATUS_SUCCESS ? SmbcConnectionSelect(Open) : Status;
}

/* The file is about to be closed, which gives its locks back. A Samba server tells nobody who waits for one of them, unless
 * the file had a lease. The answers are not waited for. */
VOID
SmbcLocksReturn(PSMBC_OPEN Open)
{
    SMB2_LOCK_ELEMENT Elements[SMBC_LOCKS_HERE];
    struct smb2_lock_request Request = { 0 };
    PSMBC_CB Cb;

    assert(Open->Closing);
    if (!Open->Session->Connected || smb2_select_tree_id(Open->Session->Ctx, Open->TreeId) != 0)
        return;
    Request.locks = (struct smb2_lock_element *)Elements;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    while ((Request.lock_count = (uint16_t)SmbcOpenLocksGive(Open, Elements)) != 0)
    {
        Cb = calloc(1, sizeof(*Cb));
        if (Cb == NULL)
            return;
        Cb->Owned = TRUE;
        SmbcConnectionLeave(Open->Session, smb2_cmd_lock_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, Cb), Cb);
    }
}

/* The caller is about to open the file once more. The server gives both opens one lease, and does not say when the locks of
 * one matter to the other. */
NTSTATUS
SmbcLocksYield(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, DWORD TimeoutMs)
{
    SMB2_LOCK_ELEMENT Forgotten[SMBC_LOCKS_HERE];
    PSMBC_OPEN Open;
    NTSTATUS Status;

    while ((Open = SmbcOpensAlone(Session, NULL, Share, Path)) != NULL)
    {
        Status = Open->Durable && Open->Generation != Session->Generation ? SmbcOpenRestore(Open, TimeoutMs) :
                                                                            SMBC_STATUS_SUCCESS;
        if (Status == SMBC_STATUS_SUCCESS)
            Status = SmbcLocksSend(Open, TimeoutMs);
        if (Status != SMBC_STATUS_SUCCESS && Session->Connected && (!Open->Durable || Open->Closing))
        {
            /* it is lost for its owner, and with it its locks */
            SmbcOpenLocksTake(Open, Forgotten);
            Status = SMBC_STATUS_SUCCESS;
        }
        SmbcOpenRelease(Open);
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
    }
    return SMBC_STATUS_SUCCESS;
}

static VOID
SmbcLeaseAnswered(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    UNREFERENCED_PARAMETER(Ctx);
    UNREFERENCED_PARAMETER(Status);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Context);
}

VOID
SmbcLeaseAnswer(PSMBC_SESSION Session, UINT32 TreeId, const struct smb2_lease_break_acknowledgement *Answer)
{
    struct smb2_lease_break_acknowledgement Request = *Answer;
    struct smb2_pdu *Pdu;

    if (TreeId != 0)
        smb2_select_tree_id(Session->Ctx, TreeId);
    Pdu = smb2_cmd_lease_break_async(Session->Ctx, &Request, SmbcLeaseAnswered, NULL);
    if (Pdu != NULL)
        smb2_queue_pdu(Session->Ctx, Pdu);
}

typedef struct _SMBC_LOCKS_BREAK {
    struct smb2_lease_break_acknowledgement Answer;
    BOOL Wanted;
    UINT32 TreeId;
} SMBC_LOCKS_BREAK, *PSMBC_LOCKS_BREAK;

static VOID
SmbcLocksTaken(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    PSMBC_LOCKS_BREAK Break = Context;
    PSMBC_SESSION Session = smb2_get_opaque(Ctx);

    UNREFERENCED_PARAMETER(Data);
    if (Status != (int)SMB2_STATUS_SHUTDOWN)
    {
        if (Status != SMBC_STATUS_SUCCESS)
            SmbcLog("smbc: %S: the server refused locks that were held here: %08lX\n", Session->Server, (ULONG)Status);
        if (Break->Wanted)
            SmbcLeaseAnswer(Session, Break->TreeId, &Break->Answer);
    }
    free(Break);
}

/* Another client is about to use the file. The reader thread is here and cannot wait: the answer to the server, if it wants
 * one, goes out when the server has the locks. FALSE: there are none. */
BOOL
SmbcLocksBreak(PSMBC_OPEN Open, const struct smb2_lease_break_acknowledgement *Answer)
{
    SMB2_LOCK_ELEMENT Elements[SMBC_LOCKS_HERE];
    struct smb2_lock_request Request = { 0 };
    PSMBC_SESSION Session = Open->Session;
    PSMBC_LOCKS_BREAK Break;
    struct smb2_pdu *Pdu;

    Request.lock_count = (uint16_t)SmbcOpenLocksTake(Open, Elements);
    if (Request.lock_count == 0 || SmbcConnectionSelect(Open) != SMBC_STATUS_SUCCESS)
        return FALSE;
    Break = calloc(1, sizeof(*Break));
    if (Break == NULL)
        return FALSE;
    if (Answer != NULL)
        Break->Answer = *Answer;
    Break->Wanted = Answer != NULL;
    Break->TreeId = Open->TreeId;
    Request.locks = (struct smb2_lock_element *)Elements;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    Pdu = smb2_cmd_lock_async(Session->Ctx, &Request, SmbcLocksTaken, Break);
    if (Pdu == NULL)
    {
        free(Break);
        return FALSE;
    }
    smb2_queue_pdu(Session->Ctx, Pdu);
    return TRUE;
}
