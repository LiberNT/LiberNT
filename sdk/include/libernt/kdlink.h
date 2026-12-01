/*
 * PROJECT:     LiberNT
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Kernel debugger transport selected for this boot
 */

#pragma once

typedef struct _KD_LINK
{
    NTSTATUS (NTAPI *Initialize0)(PLOADER_PARAMETER_BLOCK);
    NTSTATUS (NTAPI *Initialize1)(PLOADER_PARAMETER_BLOCK);
    VOID (NTAPI *Send)(ULONG, PSTRING, PSTRING, PKD_CONTEXT);
    KDSTATUS (NTAPI *Receive)(ULONG, PSTRING, PSTRING, PULONG, PKD_CONTEXT);
    NTSTATUS (NTAPI *D0)(VOID);
    NTSTATUS (NTAPI *D3)(VOID);
    NTSTATUS (NTAPI *Save)(BOOLEAN);
    NTSTATUS (NTAPI *Restore)(BOOLEAN);
} KD_LINK;

const KD_LINK *NTAPI KdQueryDebugLink(VOID);
