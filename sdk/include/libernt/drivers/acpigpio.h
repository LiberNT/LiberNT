/*
 * PROJECT:     LiberNT ACPI GPIO private interface
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GeneralPurposeIo operation region accesses the ACPI driver hands to a GPIO controller's driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DEFINE_GUID(GUID_ACPI_GPIO_REGION_INTERFACE, 0xe8fde42d, 0x2979, 0x42de, 0x97, 0x90, 0xb4, 0x03, 0x53, 0x6a, 0xfa, 0xe7);

#ifndef _LIBERNT_ACPIGPIO_H_
#define _LIBERNT_ACPIGPIO_H_

#define ACPI_GPIO_REGION_INTERFACE_VERSION 1

typedef
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
NTAPI
ACPI_GPIO_REGION_ACCESS(
    _In_ PVOID Context,
    _In_ BOOLEAN Write,
    _In_reads_bytes_(ConnectionLength) const UCHAR *Connection,
    _In_ ULONG ConnectionLength,
    _In_ ULONG PinIndex,
    _In_ ULONG PinCount,
    _Inout_ PULONG64 Value);
typedef ACPI_GPIO_REGION_ACCESS *PACPI_GPIO_REGION_ACCESS;

typedef
_IRQL_requires_(PASSIVE_LEVEL)
NTSTATUS
NTAPI
ACPI_GPIO_REGION_CONNECT(
    _In_ PVOID InterfaceContext,
    _In_ PACPI_GPIO_REGION_ACCESS Access,
    _In_ PVOID AccessContext);
typedef ACPI_GPIO_REGION_CONNECT *PACPI_GPIO_REGION_CONNECT;

typedef
_IRQL_requires_(PASSIVE_LEVEL)
VOID
NTAPI
ACPI_GPIO_REGION_DISCONNECT(
    _In_ PVOID InterfaceContext);
typedef ACPI_GPIO_REGION_DISCONNECT *PACPI_GPIO_REGION_DISCONNECT;

typedef struct _ACPI_GPIO_REGION_INTERFACE
{
    USHORT Size;
    USHORT Version;
    PVOID Context;
    PINTERFACE_REFERENCE InterfaceReference;
    PINTERFACE_DEREFERENCE InterfaceDereference;
    PACPI_GPIO_REGION_CONNECT Connect;
    PACPI_GPIO_REGION_DISCONNECT Disconnect;
} ACPI_GPIO_REGION_INTERFACE, *PACPI_GPIO_REGION_INTERFACE;

#endif /* _LIBERNT_ACPIGPIO_H_ */
