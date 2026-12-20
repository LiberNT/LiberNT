/*
 * PROJECT:     LiberNT polled network adapter drivers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Start of a polled network adapter driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define NOEXTAPI
#include <ntifs.h>
#include <kdnetextensibility.h>
#include "basicnic.h"

PKDNET_EXTENSIBILITY_IMPORTS KdNetExtensibilityImports;
BOOLEAN BasicNicMulticast;

static
VOID
NTAPI
BasicNicSetHibernateRange(VOID)
{
}

NTSTATUS
BasicNicInitializeLibrary(
    _In_ PKDNET_EXTENSIBILITY_IMPORTS ImportTable,
    _In_opt_ PCHAR LoaderOptions,
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _In_ PBASICNIC_BIND Bind)
{
    PKDNET_EXTENSIBILITY_EXPORTS Exports;

    UNREFERENCED_PARAMETER(LoaderOptions);

    if (!ImportTable || ImportTable->FunctionCount != KDNET_EXT_IMPORTS)
        return STATUS_INVALID_PARAMETER;

    Exports = ImportTable->Exports;
    if (!Exports || Exports->FunctionCount != KDNET_EXT_EXPORTS)
        return STATUS_INVALID_PARAMETER;

    KdNetExtensibilityImports = ImportTable;
    if (!Bind(Device, Exports))
        return STATUS_NOT_SUPPORTED;

    Exports->KdSetHibernateRange = BasicNicSetHibernateRange;
    return STATUS_SUCCESS;
}
