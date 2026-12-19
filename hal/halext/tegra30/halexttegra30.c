/*
 * PROJECT:     LiberNT HAL extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra 3 timer extension, matched by the CSRT timer group NVDA/000A
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include "../lib/halextlib.h"

BOOLEAN
Tegra30TimerProbe(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock);

NTSTATUS
NTAPI
HalExtensionInitialize(
    _In_ const HAL_EXTENSION_SERVICES *Services,
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status = HalExtBindServices(Services);

    if (!NT_SUCCESS(Status))
        return Status;

    return Tegra30TimerProbe(LoaderBlock) ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
}
