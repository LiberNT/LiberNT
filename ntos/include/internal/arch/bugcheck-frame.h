/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve the existing two-word crash frame-chain contract
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

FORCEINLINE BOOLEAN KiBugCheckGetFrameRecord(ULONG_PTR Frame, PULONG_PTR Record)
{
    *Record = Frame;
    return TRUE;
}

FORCEINLINE BOOLEAN KiBugCheckInitialPcIsReturnAddress(BOOLEAN HasTrapFrame)
{
    UNREFERENCED_PARAMETER(HasTrapFrame);
    return FALSE;
}
