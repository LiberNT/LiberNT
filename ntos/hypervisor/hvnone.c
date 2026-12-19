/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hypervisor entry point where there is no engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

/* TODO: arm64 and riscv64 engines, and an amd64 one for builds with the Microsoft compiler */
NTSTATUS
NTAPI
HvInitializeSystem(VOID)
{
    PAGED_CODE();
    return STATUS_NOT_SUPPORTED;
}
