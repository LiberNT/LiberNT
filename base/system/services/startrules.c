/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check boot and system start against the resulting service type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "services.h"
#include "startrules.h"

BOOL
ScmIsValidStartChange(
    _In_ const SERVICE *Service,
    _In_ DWORD ServiceType,
    _In_ DWORD StartType)
{
    ASSERT(Service != NULL);

    if (ServiceType == SERVICE_NO_CHANGE && StartType == SERVICE_NO_CHANGE)
        return TRUE;

    if (StartType == SERVICE_NO_CHANGE)
        StartType = Service->dwStartType;
    if (StartType != SERVICE_BOOT_START && StartType != SERVICE_SYSTEM_START)
        return TRUE;

    if (ServiceType == SERVICE_NO_CHANGE)
        ServiceType = Service->Status.dwServiceType;

    return ServiceType == SERVICE_KERNEL_DRIVER || ServiceType == SERVICE_FILE_SYSTEM_DRIVER;
}
