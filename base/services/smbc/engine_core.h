/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     What the write path's engine files (engine_write.c, engine_setinfo.c) need
 *              from engine.c: its session and open tables and its libsmb2 event loop
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Integration hook: engine_core.inc is included at the END of engine.c (one include line)
 * and holds the wrappers over that file's static helpers; this header declares them.
 */
#ifndef _SMBC_ENGINE_CORE_H_
#define _SMBC_ENGINE_CORE_H_

#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>

#include "smbc.h"
#include "mrxsmb_write.h"

/* The cookie of the engine's libsmb2 loop: the layout of engine.c's private SMBC_CB, which
 * engine_core.inc hands to its SmbcLibCommand as such. Field for field, including the reply-copy
 * fields the callback reads (engine.c, SmbcLibCallback): a shorter copy here left the callback
 * reading Copy/CopySize past the end of the struct, and a FAILED command -- the only case whose
 * reply carries an error payload -- copied to a garbage address (the engine's death on a refused
 * SET_INFO, round 2). engine_core.inc checks the two sizes at compile time. */
typedef struct _SMBC_CORE_CB {
    int Done;
    int Status;
    void *Data;
    PVOID Copy;        /* NULL: this caller takes no copy of the reply */
    ULONG CopySize;
    PUCHAR CopyBuffer;
    ULONG CopyBufferCapacity;
    ULONG CopyBufferLength;
} SMBC_CORE_CB, *PSMBC_CORE_CB;

/* engine_core.inc (the tail of engine.c) */
void SmbcCoreCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData);
PSMBC_OPEN SmbcCoreOpenById(ULONGLONG Id);
PSMBC_SESSION SmbcCoreSessionById(ULONGLONG Id);
/* the engine's one library call pattern: issue, queue, wait, map */
NTSTATUS SmbcCoreCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, SMBC_CORE_CB *Cb, DWORD TimeoutMs);
NTSTATUS SmbcCoreLockWait(PSMBC_SESSION Session, struct smb2_pdu *Pdu, SMBC_CORE_CB *Cb, DWORD TimeoutMs);
/* the wait of a CHANGE_NOTIFY (engine.c: SmbcLibNotifyWait): the session's lock is free while it waits;
 * the caller queues the command under the lock first. The library's status, WSAETIMEDOUT when nothing
 * came in time, EIO when the context failed */
int SmbcCoreNotifyWait(PSMBC_SESSION Session, SMBC_CORE_CB *Cb, DWORD TimeoutMs);
/* the library's errno (or NT error) of a command as the completion's status */
NTSTATUS SmbcCoreStatusFromLib(PSMBC_SESSION Session, int Status);
/* a UTF-16 string region of the record, copied and terminated */
BOOL SmbcCoreRecordString(PSMB2_UPCALL_HEADER Upcall, const SMB2_REGION *Region, WCHAR *Dst, ULONG DstChars);

/* engine_write.c: the WRITE upcall; the bytes the server took */
NTSTATUS SmbcEngineWrite(PSMB2_UPCALL_HEADER Upcall, const SMB2_WRITE_PARAMS *Params, PULONG Written);

#endif /* !_SMBC_ENGINE_CORE_H_ */
