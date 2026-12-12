/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     V3D resource requirements read from the firmware device tree
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef UNIT_TEST
#include <ntddk.h>
#endif
#include <libernt/drivers/fdtdrv.h>
#include "v3dres.h"

#define V3D_RES_TAG 'rD3V'
#define V3D_RES_MAX_INTERRUPT_CELLS 4
#define V3D_RES_DESCRIPTORS 3

BOOLEAN
NTAPI
HalArm64TranslateDeviceTreeInterrupt(
    _In_reads_bytes_(CompatibleLength) const CHAR *Compatible,
    _In_ ULONG CompatibleLength,
    _In_reads_(CellCount) const ULONG *Cells,
    _In_ ULONG CellCount,
    _Out_ PULONG Gsi,
    _Out_ PBOOLEAN EdgeTriggered);

BOOLEAN
V3dResFindHub(
    _In_ const IO_RESOURCE_REQUIREMENTS_LIST *List,
    _Out_ PULONG64 Address)
{
    ULONG Index;

    *Address = 0;
    if (List->AlternativeLists != 1)
        return FALSE;
    for (Index = 0; Index < List->List[0].Count; ++Index)
    {
        if (List->List[0].Descriptors[Index].Type == CmResourceTypeMemory)
        {
            *Address = (ULONG64)List->List[0].Descriptors[Index].u.Memory.MinimumAddress.QuadPart;
            return TRUE;
        }
    }
    return FALSE;
}

static
BOOLEAN
V3dResReadRange(
    _In_ PFDT_DRIVER_TREE Tree,
    _In_z_ PCSTR Name,
    _Out_ PULONG64 Base,
    _Out_ PULONG Length)
{
    ULONG Index = FdtDriverFindRegIndex(Tree, Tree->Node, Name);
    ULONG64 Size;

    *Base = 0;
    *Length = 0;
    if (Index == MAXULONG || !FdtDriverReadReg(Tree, Tree->Node, Index, Base, &Size) ||
        !Size || Size > MAXULONG || *Base > MAXULONG64 - (Size - 1))
    {
        return FALSE;
    }
    *Length = (ULONG)Size;
    return TRUE;
}

static
NTSTATUS
V3dResReadInterrupt(
    _In_ PFDT_DRIVER_TREE Tree,
    _Out_ PULONG Gsi,
    _Out_ PBOOLEAN EdgeTriggered)
{
    ULONG Cells[V3D_RES_MAX_INTERRUPT_CELLS];
    ULONG Parent, Phandle, Controller, CellCount, Cell, Length, CompatibleLength;
    const VOID *Interrupts;
    const CHAR *Compatible;
    ULONG64 Value;

    *Gsi = 0;
    *EdgeTriggered = FALSE;
    for (Parent = Tree->Node; !FdtReadU32(&Tree->Fdt, Parent, "interrupt-parent", &Phandle);)
    {
        Parent = FdtDriverFindParentNode(Tree, Parent);
        if (Parent == FDT_NO_NODE)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    Controller = FdtDriverFindPhandle(Tree, Phandle);
    if (Controller == FDT_NO_NODE || !FdtReadU32(&Tree->Fdt, Controller, "#interrupt-cells", &CellCount) ||
        !CellCount || CellCount > V3D_RES_MAX_INTERRUPT_CELLS)
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    Interrupts = FdtGetProperty(&Tree->Fdt, Tree->Node, "interrupts", &Length);
    for (Cell = 0; Cell < CellCount; ++Cell)
    {
        if (!Interrupts || !FdtReadCells(Interrupts, Length, Cell, 1, &Value))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Cells[Cell] = (ULONG)Value;
    }
    Compatible = FdtGetProperty(&Tree->Fdt, Controller, "compatible", &CompatibleLength);
    if (!Compatible ||
        !HalArm64TranslateDeviceTreeInterrupt(Compatible, CompatibleLength, Cells, CellCount, Gsi, EdgeTriggered))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
V3dResRead(
    _In_ PFDT_DRIVER_TREE Tree,
    _Out_ PV3D_RESOURCES Resources)
{
    const VOID *Status;
    ULONG Length;

    NT_ASSERT(Tree->Node != FDT_NO_NODE);
    RtlZeroMemory(Resources, sizeof(*Resources));
    Status = FdtGetProperty(&Tree->Fdt, Tree->Node, "status", &Length);
    if (Status && !FdtStringListContains(Status, Length, "okay") && !FdtStringListContains(Status, Length, "ok"))
        return STATUS_NOT_FOUND;
    if (!V3dResReadRange(Tree, "hub", &Resources->HubBase, &Resources->HubLength) ||
        !V3dResReadRange(Tree, "core0", &Resources->CoreBase, &Resources->CoreLength))
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    return V3dResReadInterrupt(Tree, &Resources->Gsi, &Resources->EdgeTriggered);
}

static
VOID
V3dResSetMemory(
    _Out_ PIO_RESOURCE_DESCRIPTOR Descriptor,
    _In_ ULONG64 Base,
    _In_ ULONG Length)
{
    NT_ASSERT(Length && Base <= MAXULONG64 - (Length - 1));
    Descriptor->Type = CmResourceTypeMemory;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE;
    Descriptor->u.Memory.Length = Length;
    Descriptor->u.Memory.Alignment = 1;
    Descriptor->u.Memory.MinimumAddress.QuadPart = (LONGLONG)Base;
    Descriptor->u.Memory.MaximumAddress.QuadPart = (LONGLONG)(Base + Length - 1);
}

NTSTATUS
V3dResBuild(
    _In_ const IO_RESOURCE_REQUIREMENTS_LIST *Old,
    _In_ const V3D_RESOURCES *Resources,
    _Outptr_ PIO_RESOURCE_REQUIREMENTS_LIST *New)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_DESCRIPTOR Interrupt;
    ULONG Size = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) +
                 V3D_RES_DESCRIPTORS * sizeof(IO_RESOURCE_DESCRIPTOR);

    NT_ASSERT(Old->AlternativeLists == 1);
    NT_ASSERT(Resources->HubLength && Resources->CoreLength);
    *New = NULL;
    List = ExAllocatePoolZero(PagedPool, Size, V3D_RES_TAG);
    if (!List)
        return STATUS_INSUFFICIENT_RESOURCES;
    List->ListSize = Size;
    List->InterfaceType = Old->InterfaceType;
    List->BusNumber = Old->BusNumber;
    List->SlotNumber = Old->SlotNumber;
    List->AlternativeLists = 1;
    List->List[0].Version = Old->List[0].Version;
    List->List[0].Revision = Old->List[0].Revision;
    List->List[0].Count = V3D_RES_DESCRIPTORS;
    V3dResSetMemory(&List->List[0].Descriptors[0], Resources->HubBase, Resources->HubLength);
    V3dResSetMemory(&List->List[0].Descriptors[1], Resources->CoreBase, Resources->CoreLength);
    Interrupt = &List->List[0].Descriptors[2];
    Interrupt->Type = CmResourceTypeInterrupt;
    Interrupt->ShareDisposition = CmResourceShareDeviceExclusive;
    Interrupt->Flags = Resources->EdgeTriggered ? CM_RESOURCE_INTERRUPT_LATCHED : CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
    Interrupt->u.Interrupt.MinimumVector = Resources->Gsi;
    Interrupt->u.Interrupt.MaximumVector = Resources->Gsi;
    *New = List;
    return STATUS_SUCCESS;
}
