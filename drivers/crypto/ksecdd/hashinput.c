/*
 * PROJECT:     LiberNT Kernel Security Support Provider Interface Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the input of a hash can be read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksecdd.h"
#include "hashinput.h"

/* Reading user memory brings its pages in, or raises in the caller. A kernel address with nothing behind it would stop the system */
BOOLEAN
KsecIsHashInputReadable(
    _In_reads_bytes_(Size) const UCHAR *Input,
    _In_ ULONG Size)
{
    const UCHAR *Last = Input + Size - 1;

    ASSERT(Input != NULL);
    ASSERT(Size != 0);

    if (Last < Input)
        return FALSE;

    if ((KeGetCurrentIrql() <= APC_LEVEL) &&
        ((ULONG_PTR)Last <= (ULONG_PTR)MmHighestUserAddress))
    {
        return TRUE;
    }

    /* FIXME: pageable kernel memory that is paged out is refused too; MmIsAddressValid cannot tell it from freed memory */
    return MmIsAddressValid((PVOID)Input) && MmIsAddressValid((PVOID)Last);
}
