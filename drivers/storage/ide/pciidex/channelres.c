/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resources of a channel in compatibility mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

#define MAX_PORT_RANGES     4
#define PORT_FLAGS          (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE)

typedef struct _LEGACY_RESOURCES
{
    ULONG RangeCount;
    struct
    {
        ULONG Start;
        ULONG Length;
    } Ranges[MAX_PORT_RANGES];
    ULONG Interrupt;
} LEGACY_RESOURCES, *PLEGACY_RESOURCES;

PCIIDEX_PAGED_DATA static const LEGACY_RESOURCES LegacyChannels[MAX_IDE_CHANNEL] =
{
    {
        2,
        {
            { PCIIDE_LEGACY_PRIMARY_COMMAND_BASE, PCIIDE_LEGACY_COMMAND_IO_RANGE_LENGTH },
            { PCIIDE_LEGACY_PRIMARY_CONTROL_BASE, PCIIDE_LEGACY_CONTROL_IO_RANGE_LENGTH },
        },
        PCIIDE_LEGACY_PRIMARY_IRQ
    },
    {
        2,
        {
            { PCIIDE_LEGACY_SECONDARY_COMMAND_BASE, PCIIDE_LEGACY_COMMAND_IO_RANGE_LENGTH },
            { PCIIDE_LEGACY_SECONDARY_CONTROL_BASE, PCIIDE_LEGACY_CONTROL_IO_RANGE_LENGTH },
        },
        PCIIDE_LEGACY_SECONDARY_IRQ
    },
};

/* FALSE for a channel without resources of its own: the controller has them, or the channel is turned off */
static
CODE_SEG("PAGE")
BOOLEAN
PciIdeXGetLegacyResources(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Out_ PLEGACY_RESOURCES Resources)
{
    PATA_CONTROLLER Controller = &((PFDO_DEVICE_EXTENSION)PdoExt->Common.FdoExt)->Controller;
    const LEGACY_RESOURCES *Secondary = &LegacyChannels[1];

    PAGED_CODE();

    if (Controller->Flags & (CTRL_FLAG_NATIVE_PCI | CTRL_FLAG_NON_PNP))
        return FALSE;
    if (PciIdeXGetChannelState(Controller, PdoExt->Channel) == ChannelDisabled)
        return FALSE;

    *Resources = LegacyChannels[PdoExt->Channel];

    /* A controller with one channel may still decode the addresses of the second one: no other device gets them */
    if (Controller->MaxChannels == 1)
    {
        Resources->Ranges[2] = Secondary->Ranges[0];
        Resources->Ranges[3] = Secondary->Ranges[1];
        Resources->RangeCount = MAX_PORT_RANGES;
    }

    return TRUE;
}

/* The interrupt comes after the two ranges of the channel */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelResources(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    LEGACY_RESOURCES Resources;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_RESOURCE_LIST ResourceList;
    ULONG i, Length;

    PAGED_CODE();

    if (!PciIdeXGetLegacyResources(PdoExt, &Resources))
        return Irp->IoStatus.Status;

    Length = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) +
             (Resources.RangeCount + 1) * sizeof(*Descriptor);
    ResourceList = ExAllocatePoolZero(PagedPool, Length, TAG_PCIIDEX);
    if (!ResourceList)
        return STATUS_INSUFFICIENT_RESOURCES;

    ResourceList->Count = 1;
    ResourceList->List[0].InterfaceType = Isa;
    ResourceList->List[0].PartialResourceList.Version = 1;
    ResourceList->List[0].PartialResourceList.Revision = 1;
    ResourceList->List[0].PartialResourceList.Count = Resources.RangeCount + 1;

    Descriptor = ResourceList->List[0].PartialResourceList.PartialDescriptors;
    for (i = 0; i < Resources.RangeCount; ++i, ++Descriptor)
    {
        if (i == 2)
            ++Descriptor;

        Descriptor->Type = CmResourceTypePort;
        Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptor->Flags = PORT_FLAGS;
        Descriptor->u.Port.Start.QuadPart = Resources.Ranges[i].Start;
        Descriptor->u.Port.Length = Resources.Ranges[i].Length;
    }

    Descriptor = &ResourceList->List[0].PartialResourceList.PartialDescriptors[2];
    Descriptor->Type = CmResourceTypeInterrupt;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = CM_RESOURCE_INTERRUPT_LATCHED;
    Descriptor->u.Interrupt.Level = Resources.Interrupt;
    Descriptor->u.Interrupt.Vector = Resources.Interrupt;
    Descriptor->u.Interrupt.Affinity = (KAFFINITY)-1;

    Irp->IoStatus.Information = (ULONG_PTR)ResourceList;
    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelRequirements(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    LEGACY_RESOURCES Resources;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    ULONG i, Length;

    PAGED_CODE();

    if (!PciIdeXGetLegacyResources(PdoExt, &Resources))
        return Irp->IoStatus.Status;

    Length = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) +
             (Resources.RangeCount + 1) * sizeof(*Descriptor);
    Requirements = ExAllocatePoolZero(PagedPool, Length, TAG_PCIIDEX);
    if (!Requirements)
        return STATUS_INSUFFICIENT_RESOURCES;

    Requirements->ListSize = Length;
    Requirements->InterfaceType = Isa;
    Requirements->AlternativeLists = 1;
    Requirements->List[0].Version = 1;
    Requirements->List[0].Revision = 1;
    Requirements->List[0].Count = Resources.RangeCount + 1;

    Descriptor = Requirements->List[0].Descriptors;
    for (i = 0; i < Resources.RangeCount; ++i, ++Descriptor)
    {
        if (i == 2)
            ++Descriptor;

        Descriptor->Type = CmResourceTypePort;
        Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptor->Flags = PORT_FLAGS;
        Descriptor->u.Port.Length = Resources.Ranges[i].Length;
        Descriptor->u.Port.Alignment = 1;
        Descriptor->u.Port.MinimumAddress.QuadPart = Resources.Ranges[i].Start;
        Descriptor->u.Port.MaximumAddress.QuadPart = Resources.Ranges[i].Start + Resources.Ranges[i].Length - 1;
    }

    Descriptor = &Requirements->List[0].Descriptors[2];
    Descriptor->Type = CmResourceTypeInterrupt;
    Descriptor->ShareDisposition = CmResourceShareShared;
    Descriptor->Flags = CM_RESOURCE_INTERRUPT_LATCHED;
    Descriptor->u.Interrupt.MinimumVector = Resources.Interrupt;
    Descriptor->u.Interrupt.MaximumVector = Resources.Interrupt;

    Irp->IoStatus.Information = (ULONG_PTR)Requirements;
    return STATUS_SUCCESS;
}
