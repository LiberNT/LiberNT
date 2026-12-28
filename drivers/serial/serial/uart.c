/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Acquire and release the translated resources of a UART
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engine.h"
#include <ndk/haltypes.h>
#include <debug.h>

C_ASSERT(UartScratch + 1 == SERIAL_REGISTER_COUNT);

NTSTATUS
SerialPrepareRegisters(
    PSERIAL_REGISTERS Registers,
    PCM_PARTIAL_RESOURCE_LIST Raw,
    PCM_PARTIAL_RESOURCE_LIST Resources,
    PCM_PARTIAL_RESOURCE_DESCRIPTOR *Interrupt)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Window = NULL;
    ULONG Index;
    ULONGLONG Base;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Registers->Base == NULL);
    ASSERT(!Registers->Mapped);
    ASSERT(Raw != NULL);
    ASSERT(Resources != NULL);
    ASSERT(Interrupt);
    *Interrupt = NULL;
    if (Raw->Count != Resources->Count)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (Index = 0; Index < Resources->Count; ++Index)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &Resources->PartialDescriptors[Index];

        if (Item->Type == CmResourceTypePort ||
            (Item->Type == CmResourceTypeMemory && Item->u.Memory.Length == SERIAL_REGISTER_COUNT))
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Original = &Raw->PartialDescriptors[Index];

            if (KdComPortInUse && Original->Type == CmResourceTypePort &&
                (ULONGLONG)Original->u.Port.Start.QuadPart == (ULONG_PTR)KdComPortInUse)
            {
                INFO_(SERIAL, "Failing IRP_MN_START_DEVICE as this serial port is used for debugging\n");
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (Window)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            Window = Item;
        }
        else if (Item->Type == CmResourceTypeInterrupt)
        {
            if (*Interrupt || (Item->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) || Item->u.Interrupt.Level > HIGH_LEVEL)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            *Interrupt = Item;
        }
    }

    if (!Window || !*Interrupt || !(*Interrupt)->u.Interrupt.Level ||
        !(*Interrupt)->u.Interrupt.Vector || !(*Interrupt)->u.Interrupt.Affinity)
        return STATUS_INSUFFICIENT_RESOURCES;
    Base = Window->u.Generic.Start.QuadPart;
    if (!Base || Window->u.Generic.Length < SERIAL_REGISTER_COUNT || Base > MAXULONGLONG - (SERIAL_REGISTER_COUNT - 1))
        return STATUS_INSUFFICIENT_RESOURCES;

    if (Window->Type == CmResourceTypePort && (Window->Flags & CM_RESOURCE_PORT_IO))
    {
        if (Base > MAXULONG_PTR - (SERIAL_REGISTER_COUNT - 1))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Registers->Base = (PUCHAR)(ULONG_PTR)Base;
    }
    else
    {
        if (Window->Type == CmResourceTypeMemory &&
            (Window->Flags & (CM_RESOURCE_MEMORY_READ_ONLY | CM_RESOURCE_MEMORY_WRITE_ONLY)))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Registers->Base = MmMapIoSpaceEx(Window->u.Generic.Start, SERIAL_REGISTER_COUNT, PAGE_READWRITE | PAGE_NOCACHE);
        if (!Registers->Base)
            return STATUS_INSUFFICIENT_RESOURCES;
        Registers->Mapped = TRUE;
    }
    ASSERT(Registers->Base != NULL);
    return STATUS_SUCCESS;
}

VOID
SerialReleaseRegisters(PSERIAL_REGISTERS Registers)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Registers->Mapped)
    {
        ASSERT(Registers->Base != NULL);
        MmUnmapIoSpace(Registers->Base, SERIAL_REGISTER_COUNT);
        Registers->Mapped = FALSE;
    }
    Registers->Base = NULL;
}
