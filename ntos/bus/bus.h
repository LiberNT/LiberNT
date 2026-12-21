/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Internal ACPI and PCI bus contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <wdmguid.h>
#include <poclass.h>
#include <acpiioct.h>
#include <ntstrsafe.h>
#include <libernt/hal/pciconfig.h>
#include <libernt/drivers/acpi/acpisystem.h>
#include <libernt/drivers/acpi/acpipci.h>
#include <libernt/drivers/acpigpio.h>
#include "aml.h"
#include <debug.h>

#define BUS_TAG 'suBL'

typedef struct _BUS_DEVICE BUS_DEVICE, *PBUS_DEVICE;
typedef struct _BUS_POWER_SET
{
    ULONG Count;
    AML_NODE *Nodes[ANYSIZE_ARRAY];
} BUS_POWER_SET, *PBUS_POWER_SET;
typedef BUS_DEVICE *PPCI_DEVICE;
typedef struct _BUS_HEAP
{
    SINGLE_LIST_ENTRY Blocks;
    SIZE_T Bytes;
} BUS_HEAP;

struct _BUS_DEVICE
{
    PDEVICE_OBJECT Self, Lower, Physical;
    PBUS_DEVICE Parent, Bridge, NextFunction;
    BOOLEAN Fdo, Pci, Started, Absent, Reported, Missing, Rescan;
    IO_REMOVE_LOCK RemoveLock;
    KMUTEX Lock;
    LIST_ENTRY Children, Link;
    UNICODE_STRING Interface, SystemInterface;
    AML_NODE *Node;
    PACPI_GPIO_REGION_ACCESS GpioAccess;
    PVOID GpioContext;
    PBUS_POWER_SET Power, Retiring;
    DEVICE_POWER_STATE PowerState;
    USHORT Segment;
    ULONG BusNumber, LastBus, Address;
    PCI_SLOT_NUMBER SlotNumber;
    PCI_COMMON_CONFIG PciConfig;
    WCHAR Hardware[48], Compatible[48], Instance[64];
    PCM_RESOURCE_LIST Resources;
};

DRIVER_INITIALIZE LntAcpiDriverEntry;
DRIVER_INITIALIZE LntPciDriverEntry;

NTSTATUS PciCreateDeviceIDString(PUNICODE_STRING Id, PPCI_DEVICE Device);
NTSTATUS PciCreateInstanceIDString(PUNICODE_STRING Id, PPCI_DEVICE Device);
NTSTATUS PciCreateHardwareIDsString(PUNICODE_STRING Id, PPCI_DEVICE Device);
NTSTATUS PciCreateCompatibleIDsString(PUNICODE_STRING Id, PPCI_DEVICE Device);

NTSTATUS LbpCreateChild(PBUS_DEVICE Bus, PBUS_DEVICE *Child);
VOID LbpDeleteChild(PBUS_DEVICE Child);
NTSTATUS LbpDiscoverPci(PBUS_DEVICE Bus);
NTSTATUS LbpDiscoverAcpi(PBUS_DEVICE Bus);
NTSTATUS LbpRefreshAcpi(PBUS_DEVICE Bus);
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger);
NTSTATUS LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Resources);
NTSTATUS LbpAcpiControl(PBUS_DEVICE Device, PIRP Irp);
NTSTATUS LbpRegister(PBUS_DEVICE Device, const GUID *Class, PUNICODE_STRING Name);
PCM_RESOURCE_LIST LbpResources(ULONG Count, INTERFACE_TYPE Type, ULONG BusNumber);
VOID LbpFreeHeap(BUS_HEAP *Heap);
VOID LbpOpenContext(AML_CONTEXT *Context, BUS_HEAP *Heap);
VOID LbpAcquireAml(VOID);
VOID LbpReleaseAml(VOID);
int LbpAccessRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value);
AML_NODE *LbpFindFunction(AML_NODE *Root, ULONG Address);
NTSTATUS LbpTableControl(PIRP Irp);
PVOID LbpFirmwareTable(ULONG Index);
VOID LbpBindFunction(PBUS_DEVICE Device);
VOID LbpUnbindFunction(PBUS_DEVICE Device);
NTSTATUS NTAPI LbpGpioConnect(PVOID Context, PACPI_GPIO_REGION_ACCESS Access, PVOID AccessContext);
VOID NTAPI LbpGpioDisconnect(PVOID Context);
VOID LbpDetachNode(PBUS_DEVICE Device);
NTSTATUS LbpSetPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State);
VOID LbpReleasePower(PBUS_DEVICE Device);
VOID LbpInitializeAml(VOID);
PBUS_DEVICE LbpOurDevice(PDEVICE_OBJECT Object);
