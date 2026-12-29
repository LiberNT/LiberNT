/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha logical processor number query
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntifs.h>
#include <ndk/ketypes.h>

ULONG NTAPI KeGetCurrentProcessorNumber(VOID)
{
    return KeGetPcr()->Prcb.Number;
}
