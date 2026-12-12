/*
 * PROJECT:     LiberNT Raspberry Pi mailbox
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared firmware mailbox transport for kernel clients
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS NTAPI RpiqFirmwareOpen(PHYSICAL_ADDRESS Address, PVOID *Context);

_IRQL_requires_(PASSIVE_LEVEL)
VOID NTAPI RpiqFirmwareClose(PVOID Context);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS NTAPI RpiqFirmwareProperty(PVOID Context, PVOID Buffer, ULONG Bytes);

_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS NTAPI RpiqFirmwareVchiq(PVOID Context, ULONG Value);
