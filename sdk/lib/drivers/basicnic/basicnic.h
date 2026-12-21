/*
 * PROJECT:     LiberNT polled network adapter drivers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interface of the drivers shared by the network debugger and the boot loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Set before an adapter starts, it lets every multicast frame in as well as unicast and broadcast. */
extern BOOLEAN BasicNicMulticast;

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

BOOLEAN
BasicNicBindDwMac(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _Inout_ PKDNET_EXTENSIBILITY_EXPORTS Exports);
