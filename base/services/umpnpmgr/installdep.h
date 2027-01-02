/*
 * PROJECT:     LiberNT Plug and Play Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Defer installation while a device waits for a provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static BOOL
PnpWaitingForDependency(DWORD Status, DWORD Problem)
{
    return (Status & DN_HAS_PROBLEM) && Problem == CM_PROB_WAITING_ON_DEPENDENCY;
}
