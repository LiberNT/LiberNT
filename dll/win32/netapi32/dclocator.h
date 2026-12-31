/*
 * PROJECT:     LiberNT Network API DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Domain controller locator interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

DWORD
LocateDomainController(
    _In_opt_ PCWSTR DomainName,
    _In_opt_ const GUID *DomainGuid,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags,
    _Outptr_ PDOMAIN_CONTROLLER_INFOW *DomainControllerInfo);
