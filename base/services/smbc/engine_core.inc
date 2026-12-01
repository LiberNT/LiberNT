/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The tail of engine.c (Integration hook, one include line): what the write
 *              path's files (engine_write.c, engine_setinfo.c) need from this file's static
 *              helpers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Included at the END of engine.c, after SmbcOpenById, SmbcSessionById, SmbcLibCallback,
 * SmbcLibCommand and SmbcRecordString, which are static: the wrappers below are the one way
 * the other files reach them.
 */
#include "engine_core.h"

/* the cookie handed to SmbcLibCommand must be SMBC_CB field for field (engine_core.h) */
typedef char SMBC_CORE_CB_IS_SMBC_CB[sizeof(SMBC_CORE_CB) == sizeof(SMBC_CB) ? 1 : -1];

void
SmbcCoreCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    SmbcLibCallback(Ctx, Status, CommandData, PrivateData);
}

PSMBC_OPEN
SmbcCoreOpenById(ULONGLONG Id)
{
    return SmbcOpenById(Id);
}

PSMBC_SESSION
SmbcCoreSessionById(ULONGLONG Id)
{
    return SmbcSessionById(Id);
}

/* SMBC_CORE_CB is SMBC_CB's layout (engine_core.h) */
NTSTATUS
SmbcCoreCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, SMBC_CORE_CB *Cb, DWORD TimeoutMs)
{
    return SmbcLibCommand(Session, Pdu, (PSMBC_CB)Cb, TimeoutMs);
}

/* a LOCK's command: the caller holds Session->Lock; the wait runs without it (round 4b, item e) */
NTSTATUS
SmbcCoreLockWait(PSMBC_SESSION Session, struct smb2_pdu *Pdu, SMBC_CORE_CB *Cb, DWORD TimeoutMs)
{
    return SmbcLibLockWait(Session, Pdu, (PSMBC_CB)Cb, TimeoutMs);
}

/* the wait of a CHANGE_NOTIFY (engine.c: SmbcLibNotifyWait): the session's lock is free while it waits */
int
SmbcCoreNotifyWait(PSMBC_SESSION Session, SMBC_CORE_CB *Cb, DWORD TimeoutMs)
{
    return SmbcLibNotifyWait(Session, (PSMBC_CB)Cb, TimeoutMs);
}

NTSTATUS
SmbcCoreStatusFromLib(PSMBC_SESSION Session, int Status)
{
    return SmbcStatusFromLib(Session, Status);
}

BOOL
SmbcCoreRecordString(PSMB2_UPCALL_HEADER Upcall, const SMB2_REGION *Region, WCHAR *Dst, ULONG DstChars)
{
    return SmbcRecordString(Upcall, Region, Dst, DstChars);
}
