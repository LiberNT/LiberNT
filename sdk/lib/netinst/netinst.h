/*
 * PROJECT:     LiberNT network component library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation of a network component from the INF file that describes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Offline writes the services to the registry only. The caller closes the instance key it asked for. */
BOOL
InstallComponentFromInf(
    _In_ PCWSTR ComponentId,
    _In_ BOOL Offline,
    _Out_opt_ PHKEY InstanceKey);
