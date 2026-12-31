/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The threads that carry out the requests of the redirector
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define SMBC_WORKERS_IDLE    8
#define SMBC_WORKERS_IDLE_MS 30000

typedef struct _SMBC_WORK_ITEM {
    struct _SMBC_WORK_ITEM *Next;
    VOID (*Routine)(struct _SMBC_WORK_ITEM *Item);
} SMBC_WORK_ITEM, *PSMBC_WORK_ITEM;

BOOL SmbcWorkersRun(PSMBC_WORK_ITEM Item);
VOID SmbcWorkersStop(VOID);
