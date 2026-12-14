/*
 * PROJECT:     LiberNT polled network adapter drivers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interface of the drivers shared by the network debugger and the boot loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef
BOOLEAN
(*PBASICNIC_BIND)(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _Inout_ PKDNET_EXTENSIBILITY_EXPORTS Exports);

NTSTATUS
BasicNicInitializeLibrary(
    _In_ PKDNET_EXTENSIBILITY_IMPORTS ImportTable,
    _In_opt_ PCHAR LoaderOptions,
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _In_ PBASICNIC_BIND Bind);

BOOLEAN
BasicNicBindIntel(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _Inout_ PKDNET_EXTENSIBILITY_EXPORTS Exports);

BOOLEAN
BasicNicBindRealtek(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _Inout_ PKDNET_EXTENSIBILITY_EXPORTS Exports);

BOOLEAN
BasicNicBindVirtio(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _Inout_ PKDNET_EXTENSIBILITY_EXPORTS Exports);
