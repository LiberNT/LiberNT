/*
 * PROJECT:     LiberNT SMB engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Read-ahead pipeline: the engine-side entry point of the read-ahead window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * readahead.h is the window's state machine and builds anywhere; pipeline.c drives it from the
 * engine's session and context. This header is what engine.c includes for its one hook line.
 */
#ifndef SMBC_PIPELINE_H
#define SMBC_PIPELINE_H

#include "smbc.h"

/* The read-ahead window of one open answers a READ upcall. TRUE: *Returned bytes are in Buffer
 * (0 at and past the end of the file) and the caller returns SMBC_STATUS_SUCCESS without the
 * plain read; FALSE: the window does not answer it (a directory, a session without a context,
 * Length 0 or above Capacity, a read that is not the next byte of a stream of three, or a chunk
 * that did not land) and the plain read path runs unchanged. The detector observes every read
 * either way. Called before the plain path takes Session->Lock; takes that lock itself (the
 * context serves one thread at a time) and holds nothing on return. Uses SMB2_OP_READ only. */
BOOLEAN
SmbcReadAheadServe(PSMB2_UPCALL_HEADER Upcall, PSMBC_OPEN Open, PSMBC_SESSION Session,
                   const SMB2_READ_PARAMS *Params, PUCHAR Buffer, ULONG Capacity, PULONG Returned);

#endif
