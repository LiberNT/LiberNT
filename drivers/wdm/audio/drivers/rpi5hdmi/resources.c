/*
 * PROJECT:     LiberNT Raspberry Pi HDMI Audio
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Pi 4 HDMI0 resources from the firmware device tree
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#ifndef UNIT_TEST
#include <ntddk.h>
#include <libernt/drivers/fdtdrv.h>
#endif

#define HDMI_RES_TAG 'rAdH'
#define HDMI_RES_COUNT 9

static NTSTATUS
HdmiMemory(PFDT_DRIVER_TREE Tree, PCSTR Name, PIO_RESOURCE_DESCRIPTOR Descriptor)
{
    ULONG Index = FdtDriverFindRegIndex(Tree, Tree->Node, Name);
    ULONG64 Base, Size;

    if (Index == MAXULONG ||
        !FdtDriverReadReg(Tree, Tree->Node, Index, &Base, &Size) ||
        !Size || Size > MAXULONG || Base > MAXLONGLONG - Size)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Descriptor->Type = CmResourceTypeMemory;
    Descriptor->ShareDisposition = CmResourceShareShared;
    Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE;
    Descriptor->u.Memory.Length = (ULONG)Size;
    Descriptor->u.Memory.Alignment = 1;
    Descriptor->u.Memory.MinimumAddress.QuadPart = Base;
    Descriptor->u.Memory.MaximumAddress.QuadPart = Base + Size - 1;
    return STATUS_SUCCESS;
}

NTSTATUS
Rpi4HdmiRequirements(PIO_RESOURCE_REQUIREMENTS_LIST *Requirements)
{
    static const PCSTR Names[] = {"hdmi", "packet", "hd", NULL, NULL, "phy", "rm"};
    FDT_DRIVER_TREE Tree;
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_DESCRIPTOR Descriptors;
    ULONG Size, Index, ChannelMask, Length;
    ULONG64 Base, Bytes, Type, Spi, Flags;
    const VOID *Interrupts;
    NTSTATUS Status;

    PAGED_CODE();
    *Requirements = NULL;
    Size = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) +
           HDMI_RES_COUNT * sizeof(IO_RESOURCE_DESCRIPTOR);
    List = ExAllocatePoolZero(PagedPool, Size, HDMI_RES_TAG);
    if (!List)
        return STATUS_INSUFFICIENT_RESOURCES;
    List->ListSize = Size;
    List->InterfaceType = Internal;
    List->AlternativeLists = 1;
    List->List[0].Version = 1;
    List->List[0].Revision = 1;
    List->List[0].Count = HDMI_RES_COUNT;
    Descriptors = List->List[0].Descriptors;

    Status = FdtDriverOpenByCompatible("brcm,bcm2711-hdmi0", &Tree);
    if (!NT_SUCCESS(Status))
        goto Failure;
    for (Index = 0; Index < RTL_NUMBER_OF(Names); ++Index)
    {
        if (!Names[Index])
            continue;
        Status = HdmiMemory(&Tree, Names[Index], &Descriptors[Index]);
        if (!NT_SUCCESS(Status))
            break;
    }
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        goto Failure;

    Status = FdtDriverOpenByCompatible("brcm,brcm2711-dvp", &Tree);
    if (!NT_SUCCESS(Status))
        goto Failure;
    if (!FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) ||
        Bytes < 0x10 || Bytes > MAXULONG || Base > MAXLONGLONG - Bytes)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    else
    {
        Descriptors[4] = Descriptors[0];
        Descriptors[4].u.Memory.Length = (ULONG)Bytes;
        Descriptors[4].u.Memory.MinimumAddress.QuadPart = Base;
        Descriptors[4].u.Memory.MaximumAddress.QuadPart = Base + Bytes - 1;
    }
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        goto Failure;

    Status = FdtDriverOpenByCompatible("brcm,bcm2711-dma", &Tree);
    if (!NT_SUCCESS(Status))
        goto Failure;
    Interrupts = FdtGetProperty(&Tree.Fdt, Tree.Node, "interrupts", &Length);
    if (!FdtReadU32(&Tree.Fdt, Tree.Node, "brcm,dma-channel-mask", &ChannelMask) ||
        !(ChannelMask & (1u << 12)) ||
        !FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) || Bytes < 0x200 ||
        Base > MAXLONGLONG - 0x200 ||
        !Interrupts || !FdtReadCells(Interrupts, Length, 3, 1, &Type) ||
        !FdtReadCells(Interrupts, Length, 4, 1, &Spi) ||
        !FdtReadCells(Interrupts, Length, 5, 1, &Flags) ||
        Type != 0 || Spi > MAXULONG - 32 || Flags != 4)
    {
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    else
    {
        Descriptors[3] = Descriptors[0];
        Descriptors[3].ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptors[3].u.Memory.Length = 0x100;
        Descriptors[3].u.Memory.MinimumAddress.QuadPart = Base + 0x100;
        Descriptors[3].u.Memory.MaximumAddress.QuadPart = Base + 0x1ff;
        Descriptors[7].Type = CmResourceTypeInterrupt;
        Descriptors[7].ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptors[7].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
        Descriptors[7].u.Interrupt.MinimumVector = (ULONG)Spi + 32;
        Descriptors[7].u.Interrupt.MaximumVector = (ULONG)Spi + 32;
        Descriptors[8].Type = CmResourceTypeDma;
        Descriptors[8].ShareDisposition = CmResourceShareDeviceExclusive;
        Descriptors[8].Flags = CM_RESOURCE_DMA_V3;
        Descriptors[8].u.DmaV3.RequestLine = 10;
        Descriptors[8].u.DmaV3.Channel = 12;
        Descriptors[8].u.DmaV3.TransferWidth = Width32Bits;
    }
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        goto Failure;
    *Requirements = List;
    return STATUS_SUCCESS;

Failure:
    DbgPrint("rpi5hdmi: Pi 4 HDMI0 firmware resources unavailable: %08lx\n", Status);
    ExFreePoolWithTag(List, HDMI_RES_TAG);
    return Status;
}
