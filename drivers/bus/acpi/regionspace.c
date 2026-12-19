/*
 * PROJECT:     LiberNT ACPI bus driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Operation region address spaces a device declares, which only the interpreter's own objects record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <acnamesp.h>

typedef struct _BUSP_REGION_SEARCH
{
    UINT8 SpaceId;
    BOOLEAN Found;
} BUSP_REGION_SEARCH;

static
ACPI_STATUS
BuspCheckRegionSpace(
    ACPI_HANDLE Region,
    UINT32 Level,
    void *Context,
    void **ReturnValue)
{
    ACPI_OPERAND_OBJECT *Object = AcpiNsGetAttachedObject((ACPI_NAMESPACE_NODE *)Region);
    BUSP_REGION_SEARCH *Search = Context;

    (void)Level;
    (void)ReturnValue;

    if (Object == NULL || Object->Region.SpaceId != Search->SpaceId)
        return AE_OK;

    Search->Found = TRUE;
    return AE_CTRL_TERMINATE;
}

BOOLEAN
BuspDeclaresRegionSpace(
    ACPI_HANDLE Device,
    UINT8 SpaceId)
{
    BUSP_REGION_SEARCH Search = { SpaceId, FALSE };

    AcpiWalkNamespace(ACPI_TYPE_REGION, Device, 1, BuspCheckRegionSpace, NULL, &Search, NULL);
    return Search.Found;
}
