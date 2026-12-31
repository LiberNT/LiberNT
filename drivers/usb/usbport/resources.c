/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers and interrupts that a host controller gets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "fdostart.h"

/* The first one of its kind, but a message interrupt before the line of the same controller */
static
PCM_PARTIAL_RESOURCE_DESCRIPTOR
USBPORT_FindResource(
    _In_ PCM_PARTIAL_RESOURCE_LIST List,
    _In_ UCHAR Type)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, Found = NULL;
    ULONG i;

    for (i = 0; i < List->Count; i++)
    {
        Descriptor = &List->PartialDescriptors[i];
        if (Descriptor->Type != Type)
            continue;

        if (!Found || (Type == CmResourceTypeInterrupt &&
                       (Descriptor->Flags & ~Found->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)))
        {
            Found = Descriptor;
        }
    }

    return Found;
}

static
VOID
USBPORT_DescribeInterrupt(
    _In_ const CM_PARTIAL_RESOURCE_DESCRIPTOR *Descriptor,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    Resources->ResourcesTypes |= USBPORT_RESOURCES_INTERRUPT;
    Resources->InterruptFlags = Descriptor->Flags;

    if (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)
    {
        /* A message is a single write to memory: there is no level, and nobody else sends it */
        Resources->InterruptVector = Descriptor->u.MessageInterrupt.Translated.Vector;
        Resources->InterruptLevel = (KIRQL)Descriptor->u.MessageInterrupt.Translated.Level;
        Resources->InterruptAffinity = Descriptor->u.MessageInterrupt.Translated.Affinity;
        Resources->InterruptMessageCount = max(Descriptor->u.MessageInterrupt.Raw.MessageCount, 1);
        Resources->InterruptMode = Latched;
        Resources->ShareVector = FALSE;
        return;
    }

    Resources->InterruptVector = Descriptor->u.Interrupt.Vector;
    Resources->InterruptLevel = (KIRQL)Descriptor->u.Interrupt.Level;
    Resources->InterruptAffinity = Descriptor->u.Interrupt.Affinity;
    Resources->InterruptMode = (Descriptor->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
    Resources->ShareVector = Descriptor->ShareDisposition == CmResourceShareShared;
}

/* Only what the miniport asks for is used. A controller can have more: registers that another driver works with */
NTSTATUS
NTAPI
USBPORT_ParseResources(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Out_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG Needed = FdoExtension->MiniPortInterface->Packet.MiniPortFlags;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Registers = NULL, Interrupt = NULL;
    PCM_PARTIAL_RESOURCE_LIST List;
    PCM_RESOURCE_LIST Translated;

    RtlZeroMemory(Resources, sizeof(*Resources));

    if ((Needed & USB_MINIPORT_FLAGS_PORT_IO) && (Needed & USB_MINIPORT_FLAGS_MEMORY_IO))
        return STATUS_UNSUCCESSFUL;

    Translated = IoGetCurrentIrpStackLocation(Irp)->Parameters.StartDevice.AllocatedResourcesTranslated;
    if (!Translated)
        return STATUS_INSUFFICIENT_RESOURCES;

    /* A controller that the firmware describes is on no PCI bus: IoGetDmaAdapter has to know */
    FdoExtension->BusInterfaceType = Translated->List[0].InterfaceType;
    List = &Translated->List[0].PartialResourceList;

    if (Needed & USB_MINIPORT_FLAGS_PORT_IO)
        Registers = USBPORT_FindResource(List, CmResourceTypePort);
    else if (Needed & USB_MINIPORT_FLAGS_MEMORY_IO)
        Registers = USBPORT_FindResource(List, CmResourceTypeMemory);

    if (Needed & USB_MINIPORT_FLAGS_INTERRUPT)
        Interrupt = USBPORT_FindResource(List, CmResourceTypeInterrupt);

    if ((!Registers && (Needed & (USB_MINIPORT_FLAGS_PORT_IO | USB_MINIPORT_FLAGS_MEMORY_IO))) ||
        (!Interrupt && (Needed & USB_MINIPORT_FLAGS_INTERRUPT)))
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    if (Interrupt)
        USBPORT_DescribeInterrupt(Interrupt, Resources);

    if (!Registers)
        return STATUS_SUCCESS;

    Resources->IoSpaceLength = Registers->u.Generic.Length;

    if (Registers->Type == CmResourceTypePort && (Registers->Flags & CM_RESOURCE_PORT_IO))
    {
        Resources->ResourceBase = (PVOID)(ULONG_PTR)Registers->u.Generic.Start.QuadPart;
    }
    else
    {
        Resources->ResourceBase = MmMapIoSpace(Registers->u.Generic.Start, Registers->u.Generic.Length, MmNonCached);
        if (!Resources->ResourceBase)
            return STATUS_NONE_MAPPED;
        FdoExtension->IsRegisterSpaceMapped = TRUE;
    }

    if (Registers->Type == CmResourceTypePort)
        Resources->ResourcesTypes |= USBPORT_RESOURCES_PORT;
    else
        Resources->ResourcesTypes |= USBPORT_RESOURCES_MEMORY;

    return STATUS_SUCCESS;
}

VOID
USBPORT_ReleaseResources(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_RESOURCES Resources = &FdoExtension->UsbPortResources;

    if (FdoExtension->IsRegisterSpaceMapped)
        MmUnmapIoSpace(Resources->ResourceBase, Resources->IoSpaceLength);

    FdoExtension->IsRegisterSpaceMapped = FALSE;
    RtlZeroMemory(Resources, sizeof(*Resources));
}

/* FALSE when no message is left for the descriptor */
static
BOOLEAN
USBPORT_LimitDescriptor(
    _Inout_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _Inout_ PULONG Remaining)
{
    ULONG Minimum, Maximum, Count;

    if (Descriptor->Type != CmResourceTypeInterrupt || !(Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
        return TRUE;

    Minimum = Descriptor->u.Interrupt.MinimumVector;
    Maximum = Descriptor->u.Interrupt.MaximumVector;

    /* The range ends at the token. There are bus drivers that write the count into both fields instead */
    if (Maximum == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN)
        Count = Maximum - Minimum + 1;
    else
        Count = Minimum == Maximum ? Maximum : 0;

    if (!Count)
        return TRUE;

    /* A device can only be given a power of two */
    for (Count = min(Count, *Remaining); Count & (Count - 1); Count &= Count - 1);

    if (!Count)
        return FALSE;

    if (Maximum == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN)
        Descriptor->u.Interrupt.MinimumVector = Maximum - Count + 1;
    else
        Descriptor->u.Interrupt.MinimumVector = Descriptor->u.Interrupt.MaximumVector = Count;

    *Remaining -= Count;
    return TRUE;
}

/* One message for each processor and one for the controller itself are all that a miniport can use */
VOID
USBPORT_LimitMessageInterrupts(
    _Inout_opt_ PIO_RESOURCE_REQUIREMENTS_LIST Requirements)
{
    PIO_RESOURCE_LIST Source, List;
    IO_RESOURCE_DESCRIPTOR Descriptor;
    ULONG Remaining, Count, i, j;

    if (!Requirements)
        return;

    /* A list moves up when descriptors before it are gone */
    Source = List = Requirements->List;

    for (i = 0; i < Requirements->AlternativeLists; i++)
    {
        Remaining = KeQueryActiveProcessorCount(NULL) + 1;
        Count = Source->Count;
        List->Version = Source->Version;
        List->Revision = Source->Revision;
        List->Count = 0;

        for (j = 0; j < Count; j++)
        {
            Descriptor = Source->Descriptors[j];
            if (USBPORT_LimitDescriptor(&Descriptor, &Remaining))
                List->Descriptors[List->Count++] = Descriptor;
        }

        Source = (PIO_RESOURCE_LIST)&Source->Descriptors[Count];
        List = (PIO_RESOURCE_LIST)&List->Descriptors[List->Count];
    }

    Requirements->ListSize = (ULONG)((PUCHAR)List - (PUCHAR)Requirements);
}
