/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Guest physical translation tables for the x64 WHP backend
 */

#pragma once

typedef struct
{
    LIST_ENTRY Tables;
    ULONG64 *Root;
    ULONG64 RootPhysical;
    BOOLEAN Intel;
} WHP_SLAT;

#define WHP_GPA_READ 1
#define WHP_GPA_WRITE 2
#define WHP_GPA_EXECUTE 4

NTSTATUS WhpSlatInitialize(WHP_SLAT *Slat);
VOID WhpSlatDestroy(WHP_SLAT *Slat);
NTSTATUS WhpSlatMap(WHP_SLAT *Slat, ULONG64 Address, PMDL Mdl, ULONG Flags);
VOID WhpSlatUnmap(WHP_SLAT *Slat, ULONG64 Address, ULONG Pages);
