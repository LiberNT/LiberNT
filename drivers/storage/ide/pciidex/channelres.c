/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resources of a channel in compatibility mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

#define RESOURCES_PER_CHANNEL   3
#define PORT_FLAGS              (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE)

/* A port range, or an interrupt without a length */
typedef struct _LEGACY_RESOURCE
{
    USHORT Start;
    USHORT Length;
} LEGACY_RESOURCE, *PLEGACY_RESOURCE;

/* The port ranges of the other channel come after the interrupt, where a list has them */
PCIIDEX_PAGED_DATA static const LEGACY_RESOURCE LegacyResources[MAX_IDE_CHANNEL][RESOURCES_PER_CHANNEL] =
{
    {
        { PCIIDE_LEGACY_PRIMARY_COMMAND_BASE, PCIIDE_LEGACY_COMMAND_IO_RANGE_LENGTH },
        { PCIIDE_LEGACY_PRIMARY_CONTROL_BASE, PCIIDE_LEGACY_CONTROL_IO_RANGE_LENGTH },
        { PCIIDE_LEGACY_PRIMARY_IRQ, 0 },
    },
    {
        { PCIIDE_LEGACY_SECONDARY_COMMAND_BASE, PCIIDE_LEGACY_COMMAND_IO_RANGE_LENGTH },
        { PCIIDE_LEGACY_SECONDARY_CONTROL_BASE, PCIIDE_LEGACY_CONTROL_IO_RANGE_LENGTH },
        { PCIIDE_LEGACY_SECONDARY_IRQ, 0 },
    },
};

#define MAX_LEGACY_RESOURCES    (RESOURCES_PER_CHANNEL + 2)

/* Returns 0 for a channel without resources of its own: the controller has them, or the channel is turned off */
static
CODE_SEG("PAGE")
ULONG
PciIdeXGetLegacyResources(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Out_writes_(MAX_LEGACY_RESOURCES) PLEGACY_RESOURCE Resources)
{
    PATA_CONTROLLER Controller = &((PFDO_DEVICE_EXTENSION)PdoExt->Common.FdoExt)->Controller;

    PAGED_CODE();

    if ((Controller->Flags & (CTRL_FLAG_NATIVE_PCI | CTRL_FLAG_NON_PNP)) ||
        PciIdeIsChannelOff(Controller, PdoExt->Channel))
    {
        return 0;
    }

    RtlCopyMemory(Resources, LegacyResources[PdoExt->Channel], sizeof(LegacyResources[0]));
    if (Controller->MaxChannels > 1)
        return RESOURCES_PER_CHANNEL;

    /* A controller with one channel may still decode the addresses of the second one: no other device gets them */
    RtlCopyMemory(&Resources[RESOURCES_PER_CHANNEL], LegacyResources[1], 2 * sizeof(LEGACY_RESOURCE));
    return MAX_LEGACY_RESOURCES;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelResources(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    LEGACY_RESOURCE Resources[MAX_LEGACY_RESOURCES];
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_RESOURCE_LIST Assigned;
    ULONG i, Count;

    PAGED_CODE();

    Count = PciIdeXGetLegacyResources(PdoExt, Resources);
    if (!Count)
        return Irp->IoStatus.Status;

    Assigned = ExAllocatePoolZero(PagedPool,
                                  FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors[Count]),
                                  TAG_PCIIDEX);
    if (!Assigned)
        return STATUS_INSUFFICIENT_RESOURCES;

    Assigned->Count = 1;
    Assigned->List[0].InterfaceType = Isa;
    Assigned->List[0].PartialResourceList.Version = Assigned->List[0].PartialResourceList.Revision = 1;
    Assigned->List[0].PartialResourceList.Count = Count;

    for (i = 0; i < Count; ++i)
    {
        Descriptor = &Assigned->List[0].PartialResourceList.PartialDescriptors[i];
        Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;

        if (Resources[i].Length)
        {
            Descriptor->Type = CmResourceTypePort;
            Descriptor->Flags = PORT_FLAGS;
            Descriptor->u.Port.Start.QuadPart = Resources[i].Start;
            Descriptor->u.Port.Length = Resources[i].Length;
        }
        else
        {
            Descriptor->Type = CmResourceTypeInterrupt;
            Descriptor->Flags = CM_RESOURCE_INTERRUPT_LATCHED;
            Descriptor->u.Interrupt.Vector = Descriptor->u.Interrupt.Level = Resources[i].Start;
            Descriptor->u.Interrupt.Affinity = (KAFFINITY)-1;
        }
    }

    Irp->IoStatus.Information = (ULONG_PTR)Assigned;
    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelRequirements(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    LEGACY_RESOURCE Resources[MAX_LEGACY_RESOURCES];
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    ULONG i, Count, Length;

    PAGED_CODE();

    Count = PciIdeXGetLegacyResources(PdoExt, Resources);
    if (!Count)
        return Irp->IoStatus.Status;

    Length = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors[Count]);
    Requirements = ExAllocatePoolZero(PagedPool, Length, TAG_PCIIDEX);
    if (!Requirements)
        return STATUS_INSUFFICIENT_RESOURCES;

    Requirements->ListSize = Length;
    Requirements->InterfaceType = Isa;
    Requirements->AlternativeLists = 1;
    Requirements->List[0].Version = Requirements->List[0].Revision = 1;
    Requirements->List[0].Count = Count;

    for (i = 0; i < Count; ++i)
    {
        Descriptor = &Requirements->List[0].Descriptors[i];

        if (Resources[i].Length)
        {
            Descriptor->Type = CmResourceTypePort;
            Descriptor->Flags = PORT_FLAGS;
            Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
            Descriptor->u.Port.Alignment = 1;
            Descriptor->u.Port.Length = Resources[i].Length;
            Descriptor->u.Port.MinimumAddress.QuadPart = Resources[i].Start;
            Descriptor->u.Port.MaximumAddress.QuadPart = Resources[i].Start + Resources[i].Length - 1;
        }
        else
        {
            Descriptor->Type = CmResourceTypeInterrupt;
            Descriptor->Flags = CM_RESOURCE_INTERRUPT_LATCHED;
            Descriptor->ShareDisposition = CmResourceShareShared;
            Descriptor->u.Interrupt.MinimumVector = Descriptor->u.Interrupt.MaximumVector = Resources[i].Start;
        }
    }

    Irp->IoStatus.Information = (ULONG_PTR)Requirements;
    return STATUS_SUCCESS;
}
