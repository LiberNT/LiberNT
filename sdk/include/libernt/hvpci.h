/*
 * PROJECT:     LiberNT Headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface between the PCI proxy driver and the hypervisor of the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define HV_PCI_SERVICE_NAME L"pcip"
#define HV_PCI_DRIVER_NAME L"\\Driver\\pcip"

/* The interface of a device that the proxy driver holds for virtual machines */
DEFINE_GUID(GUID_DEVINTERFACE_HV_PCI_DEVICE,
            0x6c7ab8d9, 0x2f5e, 0x4b0c, 0x9a, 0x53, 0x1e, 0xd0, 0x84, 0x7b, 0x3c, 0x61);

#ifdef _NTDDK_

#define HV_PCI_BARS 6

#define HV_PCI_BAR_IO 1
#define HV_PCI_BAR_64BIT 2
#define HV_PCI_BAR_PREFETCHABLE 4

typedef struct _HV_PCI_BAR
{
    ULONG64 Address;
    ULONG64 Length;
    ULONG Flags;
} HV_PCI_BAR, *PHV_PCI_BAR;

/* Called at the IRQL of the device's interrupts */
typedef VOID
(NTAPI *PHV_PCI_MESSAGE_ROUTINE)(
    _In_ PVOID Context,
    _In_ ULONG Message);

typedef NTSTATUS
(NTAPI *PHV_PCI_CONNECT)(
    _In_ PVOID Context,
    _In_ PHV_PCI_MESSAGE_ROUTINE Routine,
    _In_ PVOID RoutineContext,
    _Out_ PIO_INTERRUPT_MESSAGE_INFO *Messages);

typedef VOID
(NTAPI *PHV_PCI_DISCONNECT)(
    _In_ PVOID Context);

typedef struct _HV_PCI_PROXY
{
    ULONG Size;
    PDEVICE_OBJECT PhysicalDeviceObject;
    PVOID Context;
    HV_PCI_BAR Bars[HV_PCI_BARS];
    PHV_PCI_CONNECT Connect;
    PHV_PCI_DISCONNECT Disconnect;
    BUS_INTERFACE_STANDARD Bus;
    DEVICE_RESET_INTERFACE_STANDARD Reset;
} HV_PCI_PROXY, *PHV_PCI_PROXY;

/* Only for the kernel. The output buffer of a claim is an HV_PCI_PROXY; one claim at a time. */
#define IOCTL_INTERNAL_HV_PCI_CLAIM CTL_CODE(FILE_DEVICE_UNKNOWN, 0x980, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_HV_PCI_RELEASE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x981, METHOD_NEITHER, FILE_ANY_ACCESS)

#endif
