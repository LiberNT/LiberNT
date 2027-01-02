/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compact form of the amd64 system service table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

C_ASSERT(MAX_SYSCALL_PARAMS - KI_REGISTER_PARAMS <= KI_SERVICE_STACK_PARAMS_MASK);

CODE_SEG("INIT")
VOID
NTAPI
KiCompactSystemServiceTable(
    _Inout_updates_(Limit) PULONG_PTR Table,
    _In_reads_(Limit) PUCHAR ArgumentBytes,
    _In_ ULONG Limit)
{
    PLONG Entries = (PLONG)Table;
    ULONG_PTR Base = (ULONG_PTR)Table;
    ULONG Index;

    for (Index = 0; Index < Limit; ++Index)
    {
        ULONG_PTR Routine = Table[Index];
        LONG64 Offset = (LONG64)(Routine - Base);
        ULONG Params = ArgumentBytes[Index] / sizeof(ULONG64);

        ASSERT(Params <= MAX_SYSCALL_PARAMS);
        ASSERT(Offset >= ((LONG)MINLONG >> KI_SERVICE_OFFSET_SHIFT));
        ASSERT(Offset <= (MAXLONG >> KI_SERVICE_OFFSET_SHIFT));

        Params = Params > KI_REGISTER_PARAMS ? Params - KI_REGISTER_PARAMS : 0;
        Entries[Index] = (LONG)(((ULONG)Offset << KI_SERVICE_OFFSET_SHIFT) | Params);
        ASSERT((ULONG_PTR)KiCompactServiceRoutine(Entries, Index) == Routine);
    }

    KiRecordCompactServiceTable(Table);
}
