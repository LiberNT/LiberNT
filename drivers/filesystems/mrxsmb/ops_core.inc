/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tail of ops.c (Integration hook, one include line): what the write
 *              path's callbacks (ops_write.c, ops_setinfo.c, ops_lock.c, ops_flush.c,
 *              ops_notify.c) need from this file's static helpers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Included at the END of ops.c, after MrxsmbBeginOpenUpcall, which is static: the wrapper
 * below is the one way the other files reach it.
 */
#include "mrxsmb_write.h"

/* an upcall record started for an open that holds an engine handle */
BOOLEAN
MrxsmbUpcallForOpen(SMB2_UPCALL_REQUEST *Request, PMRX_SRV_OPEN SrvOpen, ULONG Opcode,
                    PVOID Params, ULONG ParamsLength)
{
    return MrxsmbBeginOpenUpcall(Request, SrvOpen, Opcode, Params, ParamsLength, TRUE);
}
