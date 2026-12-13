//
// Copyright (c) Microsoft Corporation.  All rights reserved.
//
// Module Name:
//
//    Mailbox.h
//
// Abstract:
//
//    Mailbox Interface.
//

#pragma once

EXTERN_C_START

_IRQL_requires_max_(PASSIVE_LEVEL)
NTSTATUS RpiqMailboxWrite (
    _In_ DEVICE_CONTEXT* DeviceContextPtr,
    _In_ ULONG Channel,
    _In_ ULONG Value,
    _In_opt_ WDFREQUEST Request
    );

_IRQL_requires_max_(PASSIVE_LEVEL)
NTSTATUS RpiqMailboxProperty (
    _In_ DEVICE_CONTEXT* DeviceContextPtr,
    _In_reads_bytes_(DataSize) const VOID* DataInPtr,
    _In_ ULONG DataSize,
    _In_ ULONG Channel,
    _In_ WDFREQUEST Request
    );

EXTERN_C_END
