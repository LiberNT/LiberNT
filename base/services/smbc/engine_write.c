/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WRITE upcall
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "engine_core.h"

NTSTATUS
SmbcEngineWrite(PSMB2_UPCALL_HEADER Upcall, const SMB2_WRITE_PARAMS *Params, PULONG Written)
{
    struct smb2_write_request Request;
    struct smb2_write_reply Reply;
    PSMBC_OPEN Open;
    LONGLONG End;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Written = 0;
    if (Upcall->Data.Length != Params->Length)
        return SMBC_STATUS_INVALID_PARAMETER;
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.length = Params->Length;
    Request.offset = Params->ByteOffset.QuadPart;
    Request.buf = (const uint8_t *)Upcall + Upcall->Data.Offset;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    Request.flags = (Params->Flags & SMB2_WRITE_FLAG_WRITE_THROUGH) ? SMB2_WRITEFLAG_WRITE_THROUGH : 0;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &Reply;
    Cb.CopySize = sizeof(Reply);
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_write_async(Open->Session->Ctx, &Request, 0, SmbcConnectionCallback, &Cb),
                                   &Cb, SmbcCommandBudget(Upcall), FALSE);
    SmbcReadAheadForget(Open->Session, Open->TreeId, Open->Path);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        *Written = min(Reply.count, Params->Length);
        /* QUERY_INFO answers from the sizes the open keeps */
        End = Params->ByteOffset.QuadPart + *Written;
        if (End > Open->Create.EndOfFile.QuadPart)
            Open->Create.EndOfFile.QuadPart = End;
        if (End > Open->Create.AllocationSize.QuadPart)
            Open->Create.AllocationSize.QuadPart = (End + 0xFFF) & ~(LONGLONG)0xFFF;
    }
    else
        SmbcLog("smbc: WRITE handle %I64u offset %I64d length %lu failed %08lX\n", Upcall->Handle,
                Params->ByteOffset.QuadPart, Params->Length, (ULONG)Status);
    SmbcOpenLeave(Open);
    return Status;
}
