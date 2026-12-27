/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI Express port interrupt and native slot state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _BUS_PME_PORT
{
    LIST_ENTRY Link;
    PBUS_DEVICE Device;
    PKINTERRUPT Interrupt, AerInterrupt;
    WORK_QUEUE_ITEM AerWork;
    USHORT Aer;
    BOOLEAN AerEnabled, AerPending, AerQueued;
    KDPC Dpc;
    ULONG Bitmap;
    UCHAR FirstBus, LastBus;
    BOOLEAN Collector, Downstream, Powered, Enabled;
    volatile LONG References;
    PCI_EXPRESS_SLOT_CAPABILITIES_REGISTER Caps;
    PCI_EXPRESS_SLOT_STATUS_REGISTER Events;
    KTIMER Timer;
    KDPC ButtonDpc;
    WORK_QUEUE_ITEM Work;
    BOOLEAN Active, Queued, Busy, Sleeping, ReportsLink;
    BOOLEAN OddPress, Button, Expired, Present, Ejected, Fault;
} BUS_PME_PORT;

VOID LbpReferencePort(BUS_PME_PORT *Port);
VOID LbpReleasePort(BUS_PME_PORT *Port);
VOID LbpInitializeSlot(BUS_PME_PORT *Port);
VOID LbpPowerSlot(BUS_PME_PORT *Port, BOOLEAN Enable);
BOOLEAN LbpSlotInterrupt(BUS_PME_PORT *Port);
VOID LbpQueueSlot(BUS_PME_PORT *Port);
PBUS_DEVICE LbpReferenceErrorBus(PBUS_DEVICE Root, ULONG Number);
PBUS_DEVICE LbpReferenceSlotBus(PBUS_DEVICE Device);
