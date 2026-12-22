/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WRITE upcall
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "engine_core.h"

typedef struct _SMBC_PIPE_WRITE {
    SMBC_CB Core;                 /* first: the connection frees the block with it */
    struct smb2_write_reply Reply;
    UCHAR Data[ANYSIZE_ARRAY];
} SMBC_PIPE_WRITE, *PSMBC_PIPE_WRITE;

/* a pipe takes the data when its other end reads, which may be never */
static NTSTATUS
SmbcPipeWrite(PSMBC_OPEN Open, struct smb2_write_request *Request, PULONG Written)
{
    PSMBC_PIPE_WRITE Write = calloc(1, FIELD_OFFSET(SMBC_PIPE_WRITE, Data) + (SIZE_T)Request->length);
    NTSTATUS Status;

    if (Write == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    memcpy(Write->Data, Request->buf, Request->length);
    Request->buf = Write->Data;
    Write->Core.Owned = TRUE;
    Write->Core.Copy = &Write->Reply;
    Write->Core.CopySize = sizeof(Write->Reply);
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_write_async(Open->Session->Ctx, Request, 0, SmbcConnectionCallback,
                                                        &Write->Core),
                                   &Write->Core, INFINITE, TRUE);
    if (Write->Core.Left)
        return Status;
    if (Status == SMBC_STATUS_SUCCESS)
        *Written = min(Write->Reply.count, Request->length);
    free(Write);
    return Status;
}

NTSTATUS
SmbcEngineWrite(PSMB2_UPCALL_HEADER Upcall, const SMB2_WRITE_PARAMS *Params, PULONG Written)
{
    struct smb2_write_request Request;
    struct smb2_write_reply Reply;
    BOOL Retried = FALSE, Again;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Written = 0;
    if (Upcall->Data.Length != Params->Length)
        return SMBC_STATUS_INVALID_PARAMETER;
    do
    {
        Status = SmbcOpenEnter(Upcall, &Open);
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
        RtlZeroMemory(&Request, sizeof(Request));
        Request.length = Params->Length;
        Request.offset = Params->ByteOffset.QuadPart;
        Request.buf = (const uint8_t *)Upcall + Upcall->Data.Offset;
        memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
        Request.flags = (Params->Flags & SMB2_WRITE_FLAG_WRITE_THROUGH) ? SMB2_WRITEFLAG_WRITE_THROUGH : 0;
        if (Open->Pipe)
        {
            Status = SmbcPipeWrite(Open, &Request, Written);
            SmbcOpenLeave(Open);
            return Status;
        }
        RtlZeroMemory(&Cb, sizeof(Cb));
        Cb.Copy = &Reply;
        Cb.CopySize = sizeof(Reply);
        if (SmbcOpenWriteShared(Open, Request.offset, Params->Length))
            Status = SmbcLocksSend(Open, SmbcCommandBudget(Upcall));
        if (Status == SMBC_STATUS_SUCCESS)
            Status = SmbcConnectionCommand(Open->Session,
                                           smb2_cmd_write_async(Open->Session->Ctx, &Request, 0, SmbcConnectionCallback,
                                                                &Cb),
                                           &Cb, SmbcCommandBudget(Upcall), FALSE);
        SmbcReadAheadForget(Open->Session, Open->TreeId, Open->Path);
        if (Status == SMBC_STATUS_SUCCESS)
        {
            *Written = min(Reply.count, Params->Length);
            Open->Changed = TRUE;
        }
        Again = SmbcOpenAgain(Open, Status, &Retried);
        SmbcOpenLeave(Open);
    } while (Again);
    return Status;
}
