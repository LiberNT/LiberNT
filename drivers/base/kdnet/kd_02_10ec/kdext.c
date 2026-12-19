/*
 * PROJECT:     LiberNT Realtek Network Kernel Debugger Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     KDNET extensibility module entry point
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define NOEXTAPI
#include <ntifs.h>
#include <kdnetextensibility.h>
#include <basicnic.h>

NTSTATUS
NTAPI
KdInitializeLibrary(
    _In_ PKDNET_EXTENSIBILITY_IMPORTS ImportTable,
    _In_opt_ PCHAR LoaderOptions,
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device)
{
    /* kdnic hands the adapter's frames to the system as well */
    BasicNicMulticast = TRUE;
    return BasicNicInitializeLibrary(ImportTable, LoaderOptions, Device, BasicNicBindRealtek);
}
