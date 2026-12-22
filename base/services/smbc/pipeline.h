/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-ahead of the opens that are read from start to end
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef SMBC_PIPELINE_H
#define SMBC_PIPELINE_H

#include "smbc.h"

/* The callers hold Session->Lock. SmbcReadAheadServe is TRUE when Buffer has all Length bytes; it may let go of
 * the lock while a chunk is on its way, so after FALSE the open is to be selected again */
BOOL SmbcReadAheadServe(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, DWORD TimeoutMs);
/* a read that needed no answer of the server is a part of the stream as well */
VOID SmbcReadAheadSeen(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length);
/* what was read ahead of the file is out of date */
VOID SmbcReadAheadForget(PSMBC_SESSION Session, UINT32 TreeId, PCSTR Path);
VOID SmbcReadAheadStop(PSMBC_OPEN Open);

/* the last reference to the open is gone: no lock */
VOID SmbcReadAheadFree(PSMBC_OPEN Open);

#endif
