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
BOOLEAN KdNetLocalBroadcast;
BOOLEAN BasicNicMulticast;

#if DBG
static
BOOLEAN
KdNetOptionIsOne(
    _In_opt_z_ PCSTR Options,
    _In_z_ PCSTR Name)
{
    SIZE_T Length = strlen(Name);
    PCSTR Text;

    for (Text = Options; Text && (Text = strstr(Text, Name)) != NULL; Text += Length)
    {
        if ((Text == Options || Text[-1] == ' ' || Text[-1] == '/') && Text[Length] == '1')
            return TRUE;
    }

    return FALSE;
}
#endif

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

    if (!ImportTable || ImportTable->FunctionCount != KDNET_EXT_IMPORTS)
        return STATUS_INVALID_PARAMETER;

    Exports = ImportTable->Exports;
    if (!Exports || Exports->FunctionCount != KDNET_EXT_EXPORTS)
        return STATUS_INVALID_PARAMETER;

#if DBG
    KdNetLocalBroadcast = KdNetOptionIsOne(LoaderOptions, "LOCAL_BROADCAST=");
#else
    UNREFERENCED_PARAMETER(LoaderOptions);
    KdNetLocalBroadcast = TRUE;
#endif

    KdNetExtensibilityImports = ImportTable;
    if (!Bind(Device, Exports))
        return STATUS_NOT_SUPPORTED;

    Exports->KdSetHibernateRange = BasicNicSetHibernateRange;
    return STATUS_SUCCESS;
}
