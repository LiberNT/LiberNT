/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     No module aliases on this architecture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loader.h"

PCWSTR
BasepResolveModuleAlias(
    _In_ PCWSTR Name,
    _In_ PVOID Caller)
{
    UNREFERENCED_PARAMETER(Caller);
    return Name;
}
