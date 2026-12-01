/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The WRITE upcall: smb2_cmd_write_async on the open's handle
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The chunk is the record's data section (ops_write.c) and is handed to the library as it
 * is (pass_buf_ownership 0: the record outlives the command); the reply's count is the
 * completion: a ULONG in its data, and its Information. Design: section 20. Modelled on
 * SmbcEngineRead (engine.c:764).
 */
#include "engine_core.h"

/* The library frees the reply with its PDU as soon as the callback returns (the service loop
 * frees the PDU after the callback, socket.c), so the count is taken inside the callback and
 * never read from the cookie's Data after the wait: the read path's copy-inside-callback rule
 * (design section 27.1), applied to the write path's only reply that carries a value. */
typedef struct _SMBC_WRITE_CB {
    SMBC_CORE_CB Core;
    ULONG Written;
} SMBC_WRITE_CB, *PSMBC_WRITE_CB;

static void
SmbcWriteCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_WRITE_CB Wcb = PrivateData;
    struct smb2_write_reply *Reply = CommandData;

    UNREFERENCED_PARAMETER(Ctx);
    Wcb->Core.Status = Status;
    Wcb->Core.Data = NULL;
    Wcb->Written = Reply != NULL ? Reply->count : 0;
    Wcb->Core.Done = 1;
}

NTSTATUS
SmbcEngineWrite(PSMB2_UPCALL_HEADER Upcall, const SMB2_WRITE_PARAMS *Params, PULONG Written)
{
    PSMBC_OPEN Open = SmbcCoreOpenById(Upcall->Handle);
    PSMBC_SESSION Session = SmbcCoreSessionById(Upcall->Session);
    struct smb2_write_request Request;
    struct smb2_pdu *Pdu;
    SMBC_WRITE_CB Wcb;
    ULONGLONG End;
    NTSTATUS Status;

    *Written = 0;
    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    if (Upcall->Data.Length != Params->Length)
        return SMBC_STATUS_INVALID_PARAMETER;

    EnterCriticalSection(&Session->Lock);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.length = Params->Length;
    Request.offset = Params->ByteOffset.QuadPart;
    Request.buf = (const uint8_t *)((PUCHAR)Upcall + Upcall->Data.Offset);
    memcpy(Request.file_id, Open->FileId, 16);
    Request.flags = (Params->Flags & SMB2_WRITE_FLAG_WRITE_THROUGH) ? SMB2_WRITEFLAG_WRITE_THROUGH : 0;
    RtlZeroMemory(&Wcb, sizeof(Wcb));
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        Pdu = smb2_cmd_write_async(Session->Ctx, &Request, 0, SmbcWriteCallback, &Wcb);
        Status = SmbcCoreCommand(Session, Pdu, &Wcb.Core, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    }
    else
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: WRITE handle %I64u offset %I64d length %lu failed %08lX\n", Upcall->Handle,
                Params->ByteOffset.QuadPart, Params->Length, (ULONG)Status);
        LeaveCriticalSection(&Session->Lock);
        return Status;
    }
    *Written = Wcb.Written;
    if (*Written > Params->Length)
        *Written = Params->Length;
    /* the open's sizes follow the server, since QUERY_INFO answers from the create reply it
     * keeps: a write past the end of file extends it (the kernel's FCB is the driver's half) */
    End = Params->ByteOffset.QuadPart + *Written;
    if (End > Open->Create.EndOfFile.QuadPart)
    {
        Open->Create.EndOfFile.QuadPart = End;
        if (Open->Create.AllocationSize.QuadPart < End)
            Open->Create.AllocationSize.QuadPart = (End + 0xFFF) & ~(ULONGLONG)0xFFF;
    }
    SmbcLog("smbc: WRITE handle %I64u offset %I64d length %lu -> %lu\n", Upcall->Handle,
            Params->ByteOffset.QuadPart, Params->Length, *Written);
    LeaveCriticalSection(&Session->Lock);
    return SMBC_STATUS_SUCCESS;
}
