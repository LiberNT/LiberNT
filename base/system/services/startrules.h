/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate changes to the service type and start type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOL
ScmIsValidStartChange(
    _In_ const SERVICE *Service,
    _In_ DWORD ServiceType,
    _In_ DWORD StartType);
