/*
 * PROJECT:     LiberNT system setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation of the network components that belong to the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <netinst.h>

BOOL
InstallNetworkComponent(
    _In_ PWSTR pszComponentId,
    _In_ BOOL bOffline)
{
    return InstallComponentFromInf(pszComponentId, bOffline, NULL);
}
