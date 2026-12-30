/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Memory type of the DMA structures of a cache-coherent ARM64 xHCI controller
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <wdmguid.h>

#define NDEBUG
#include <debug.h>

#define XHCI_CAP_HCSPARAMS2 0x08
#define XHCI_CAP_HCCPARAMS1 0x10
#define XHCI_CAP_RTSOFF 0x18
#define XHCI_OP_USBSTS 0x04
#define XHCI_OP_DCBAAP 0x30
#define XHCI_OP_CONFIG 0x38
#define XHCI_RT_IR0_ERSTSZ 0x28
#define XHCI_RT_IR0_ERSTBA 0x30
#define XHCI_MAX_ERST_ENTRIES 16
#define XHCI_MAX_SLOTS 255
#define XHCI_ENDPOINT_CONTEXTS 32
#define DMA_MAX_TARGETS 128
#define DMA_MAX_MAPPINGS 4
#define DMA_VISITED_SLOTS 65536
#define DMA_TAG 'mDkK'

static const GUID UsbHostControllerInterface =
    { 0x3ABF6F2D, 0x71C4, 0x462A, { 0x8A, 0x92, 0x1E, 0x68, 0x61, 0xE6, 0xAF, 0x27 } };

typedef struct _DMA_TARGET
{
    PCSTR Name;
    ULONG Index;
    ULONG64 Physical;
    ULONG Mappings;
    ULONG64 Virtual[DMA_MAX_MAPPINGS];
    UCHAR Attributes[DMA_MAX_MAPPINGS];
} DMA_TARGET, *PDMA_TARGET;

typedef struct _DMA_SCAN
{
    ULONG Count;
    ULONG TransferRings;
    ULONG64 Mair;
    ULONG64 Root;
    ULONG Tables;
    ULONG VisitedCount;
    BOOLEAN WalkFailed;
    PULONG64 Visited;
    DMA_TARGET Targets[DMA_MAX_TARGETS];
} DMA_SCAN, *PDMA_SCAN;

static
BOOLEAN
DmaNibbleWriteBack(
    _In_ UCHAR Nibble)
{
    return (Nibble & 0xC) == 0xC || ((Nibble & 0xC) == 0x4 && (Nibble & 0x3) != 0);
}

static
BOOLEAN
DmaWriteBack(
    _In_ UCHAR Attributes)
{
    return DmaNibbleWriteBack(Attributes >> 4) && DmaNibbleWriteBack(Attributes & 0xF);
}

static
BOOLEAN
DmaReadPhysical(
    _In_ ULONG64 Physical,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ SIZE_T Length)
{
    MM_COPY_ADDRESS Source;
    SIZE_T Copied = 0;
    NTSTATUS Status;

    Source.PhysicalAddress.QuadPart = (LONGLONG)Physical;
    Status = MmCopyMemory(Buffer, Source, Length, MM_COPY_MEMORY_PHYSICAL, &Copied);
    return NT_SUCCESS(Status) && Copied == Length;
}

static
VOID
DmaAddTarget(
    _Inout_ PDMA_SCAN Scan,
    _In_ PCSTR Name,
    _In_ ULONG Index,
    _In_ ULONG64 Physical)
{
    ok(Scan->Count < DMA_MAX_TARGETS, "more than %u DMA structures\n", DMA_MAX_TARGETS);
    if (Scan->Count >= DMA_MAX_TARGETS)
        return;

    Scan->Targets[Scan->Count].Name = Name;
    Scan->Targets[Scan->Count].Index = Index;
    Scan->Targets[Scan->Count].Physical = Physical;
    Scan->Count++;
}

static
BOOLEAN
DmaFirstVisit(
    _Inout_ PDMA_SCAN Scan,
    _In_ ULONG64 Table)
{
    ULONG Slot = (ULONG)((Table >> PAGE_SHIFT) * 0x9E3779B1UL) & (DMA_VISITED_SLOTS - 1);

    if (Scan->VisitedCount >= DMA_VISITED_SLOTS / 2)
        return TRUE;

    while (Scan->Visited[Slot] != 0)
    {
        if (Scan->Visited[Slot] == Table)
            return FALSE;
        Slot = (Slot + 1) & (DMA_VISITED_SLOTS - 1);
    }
    Scan->Visited[Slot] = Table;
    Scan->VisitedCount++;
    return TRUE;
}

static
VOID
DmaWalkTable(
    _Inout_ PDMA_SCAN Scan,
    _In_ ULONG64 Table,
    _In_ ULONG Level,
    _In_ ULONG64 VirtualBase,
    _In_ ULONG Entries)
{
    PULONG64 Descriptors;
    ULONG64 Descriptor, Output, Size, Virtual;
    ULONG Index, Target, Shift;
    PDMA_TARGET Entry;
    UCHAR Attributes;

    Descriptors = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, DMA_TAG);
    if (Descriptors == NULL || !DmaReadPhysical(Table, Descriptors, (SIZE_T)Entries * sizeof(ULONG64)))
    {
        Scan->WalkFailed = TRUE;
        if (Descriptors != NULL)
            ExFreePoolWithTag(Descriptors, DMA_TAG);
        return;
    }

    Scan->Tables++;
    Shift = 12 + 9 * (3 - Level);
    for (Index = 0; Index < Entries; Index++)
    {
        Descriptor = Descriptors[Index];
        Virtual = VirtualBase + ((ULONG64)Index << Shift);
        if ((Descriptor & 1) == 0)
            continue;

        Output = Descriptor & 0x0000FFFFFFFFF000ULL;
        if (Level < 3 && (Descriptor & 2) != 0)
        {
            if (Output != Scan->Root && DmaFirstVisit(Scan, Output))
                DmaWalkTable(Scan, Output, Level + 1, Virtual, PAGE_SIZE / sizeof(ULONG64));
            continue;
        }
        if (Level == 0 || (Level == 3 && (Descriptor & 2) == 0))
            continue;

        Size = 1ULL << Shift;
        Output &= ~(Size - 1);
        Attributes = (UCHAR)(Scan->Mair >> (((Descriptor >> 2) & 7) * 8));
        for (Target = 0; Target < Scan->Count; Target++)
        {
            Entry = &Scan->Targets[Target];
            if (Entry->Physical < Output || Entry->Physical - Output >= Size)
                continue;
            if (Entry->Mappings < DMA_MAX_MAPPINGS)
            {
                Entry->Virtual[Entry->Mappings] = Virtual + (Entry->Physical - Output);
                Entry->Attributes[Entry->Mappings] = Attributes;
            }
            Entry->Mappings++;
        }
    }
    ExFreePoolWithTag(Descriptors, DMA_TAG);
}

static
BOOLEAN
DmaWalkKernelSpace(
    _Inout_ PDMA_SCAN Scan)
{
    ULONG64 Tcr, Ttbr1, VirtualBase;
    ULONG VaBits, Levels, Entries;

    __asm__ __volatile__("mrs %0, tcr_el1" : "=r"(Tcr));
    __asm__ __volatile__("mrs %0, ttbr1_el1" : "=r"(Ttbr1));
    __asm__ __volatile__("mrs %0, mair_el1" : "=r"(Scan->Mair));

    VaBits = 64 - (ULONG)((Tcr >> 16) & 0x3F);
    trace("TCR_EL1 0x%I64x, MAIR_EL1 0x%I64x, %lu-bit kernel space\n", Tcr, Scan->Mair, VaBits);
    ok(((Tcr >> 30) & 3) == 2 && ((Tcr >> 59) & 1) == 0 && VaBits > 12 && VaBits <= 48,
       "kernel space does not use 4 KB pages with 48-bit output addresses (TCR_EL1 0x%I64x)\n", Tcr);
    if (((Tcr >> 30) & 3) != 2 || ((Tcr >> 59) & 1) != 0 || VaBits <= 12 || VaBits > 48)
        return FALSE;

    Scan->Visited = ExAllocatePoolWithTag(NonPagedPool, DMA_VISITED_SLOTS * sizeof(ULONG64), DMA_TAG);
    ok(Scan->Visited != NULL, "no memory for the translation table walk\n");
    if (Scan->Visited == NULL)
        return FALSE;
    RtlZeroMemory(Scan->Visited, DMA_VISITED_SLOTS * sizeof(ULONG64));

    Levels = (VaBits - 12 + 8) / 9;
    Entries = 1UL << ((VaBits - 12) - 9 * (Levels - 1));
    VirtualBase = ~0ULL << VaBits;
    Scan->Root = Ttbr1 & 0x0000FFFFFFFFFFFEULL & ~((ULONG64)Entries * sizeof(ULONG64) - 1);
    DmaWalkTable(Scan, Scan->Root, 4 - Levels, VirtualBase, Entries);
    ExFreePoolWithTag(Scan->Visited, DMA_TAG);
    Scan->Visited = NULL;
    trace("walked %lu translation tables from 0x%I64x\n", Scan->Tables, Scan->Root);
    ok(!Scan->WalkFailed, "a kernel translation table could not be read\n");
    return TRUE;
}

static
NTSTATUS
QueryBusInterface(
    _In_ PDEVICE_OBJECT Target,
    _Out_ PBUS_INTERFACE_STANDARD Interface)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Interface, sizeof(*Interface));
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Stack->Parameters.QueryInterface.Size = sizeof(*Interface);
    Stack->Parameters.QueryInterface.Version = 1;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
VOID
XhciAddDeviceContext(
    _Inout_ PDMA_SCAN Scan,
    _In_ ULONG Slot,
    _In_ ULONG64 Context,
    _In_ ULONG ContextSize)
{
    ULONG Endpoint[XHCI_ENDPOINT_CONTEXTS * 16];
    PULONG Fields;
    ULONG64 Dequeue;
    BOOLEAN Read;
    ULONG Dci;

    Read = DmaReadPhysical(Context, Endpoint, XHCI_ENDPOINT_CONTEXTS * ContextSize);
    ok(Read, "output device context of slot %lu at 0x%I64x could not be read\n", Slot, Context);
    if (!Read)
        return;

    for (Dci = 1; Dci < XHCI_ENDPOINT_CONTEXTS; Dci++)
    {
        Fields = (PULONG)((PUCHAR)Endpoint + Dci * ContextSize);
        if ((Fields[0] & 0x7) == 0 || ((Fields[1] >> 3) & 0x7) == 0)
            continue;

        Dequeue = (((ULONG64)Fields[3] << 32) | Fields[2]) & ~0xFULL;
        if (Dequeue == 0)
            continue;

        DmaAddTarget(Scan, "transfer ring of slot/endpoint", Slot * 100 + Dci, Dequeue);
        Scan->TransferRings++;
    }
}

static
BOOLEAN
XhciCollect(
    _Inout_ PDMA_SCAN Scan,
    _In_ PHYSICAL_ADDRESS Registers)
{
    PHYSICAL_ADDRESS Runtime;
    PUCHAR Capability, Operational, RuntimeBase;
    ULONG64 Dcbaa[XHCI_MAX_SLOTS + 1];
    ULONG64 Erst[XHCI_MAX_ERST_ENTRIES * 2];
    ULONG64 Dcbaap, Erstba, Entry;
    ULONG CapLength, RtsOff, ContextSize, MaxSlots, Scratchpads, HcsParams2, Slot, Segments, Index;
    BOOLEAN Read;

    Capability = MmMapIoSpace(Registers, PAGE_SIZE, MmNonCached);
    ok(Capability != NULL, "MmMapIoSpace(0x%I64x) failed\n", Registers.QuadPart);
    if (Capability == NULL)
        return FALSE;

    CapLength = READ_REGISTER_UCHAR(Capability);
    RtsOff = READ_REGISTER_ULONG((PULONG)(Capability + XHCI_CAP_RTSOFF)) & ~0x1FUL;
    ContextSize = (READ_REGISTER_ULONG((PULONG)(Capability + XHCI_CAP_HCCPARAMS1)) & 0x4) ? 64 : 32;
    HcsParams2 = READ_REGISTER_ULONG((PULONG)(Capability + XHCI_CAP_HCSPARAMS2));
    Scratchpads = (((HcsParams2 >> 21) & 0x1F) << 5) | ((HcsParams2 >> 27) & 0x1F);
    Operational = Capability + CapLength;
    ok(CapLength >= 0x20 && CapLength + XHCI_OP_CONFIG + sizeof(ULONG) <= PAGE_SIZE, "CAPLENGTH 0x%lx\n", CapLength);
    if (CapLength < 0x20 || CapLength + XHCI_OP_CONFIG + sizeof(ULONG) > PAGE_SIZE ||
        (READ_REGISTER_ULONG((PULONG)(Operational + XHCI_OP_USBSTS)) & 1) != 0)
    {
        skip(FALSE, "xHCI controller is halted or its registers are not readable\n");
        MmUnmapIoSpace(Capability, PAGE_SIZE);
        return FALSE;
    }

    Dcbaap = ((ULONG64)READ_REGISTER_ULONG((PULONG)(Operational + XHCI_OP_DCBAAP + 4)) << 32) |
             READ_REGISTER_ULONG((PULONG)(Operational + XHCI_OP_DCBAAP));
    Dcbaap &= ~0x3FULL;
    MaxSlots = READ_REGISTER_ULONG((PULONG)(Operational + XHCI_OP_CONFIG)) & 0xFF;
    MmUnmapIoSpace(Capability, PAGE_SIZE);

    Runtime.QuadPart = Registers.QuadPart + RtsOff;
    RuntimeBase = MmMapIoSpace(Runtime, PAGE_SIZE, MmNonCached);
    ok(RuntimeBase != NULL, "MmMapIoSpace(0x%I64x) failed\n", Runtime.QuadPart);
    if (RuntimeBase == NULL)
        return FALSE;
    Segments = READ_REGISTER_ULONG((PULONG)(RuntimeBase + XHCI_RT_IR0_ERSTSZ)) & 0xFFFF;
    Erstba = ((ULONG64)READ_REGISTER_ULONG((PULONG)(RuntimeBase + XHCI_RT_IR0_ERSTBA + 4)) << 32) |
             READ_REGISTER_ULONG((PULONG)(RuntimeBase + XHCI_RT_IR0_ERSTBA));
    Erstba &= ~0x3FULL;
    MmUnmapIoSpace(RuntimeBase, PAGE_SIZE);
    trace("CAPLENGTH 0x%lx, context size %lu, %lu slots, %lu scratchpad buffers, DCBAAP 0x%I64x, "
          "%lu event ring segments at 0x%I64x\n", CapLength, ContextSize, MaxSlots, Scratchpads, Dcbaap, Segments, Erstba);

    ok(Dcbaap != 0, "DCBAAP is zero on a running controller\n");
    if (Dcbaap != 0)
    {
        DmaAddTarget(Scan, "device context base address array", 0, Dcbaap);
        Read = DmaReadPhysical(Dcbaap, Dcbaa, (MaxSlots + 1) * sizeof(ULONG64));
        ok(Read, "device context base address array at 0x%I64x could not be read\n", Dcbaap);
        if (Read)
        {
            ok((Scratchpads != 0) == ((Dcbaa[0] & ~0x3FULL) != 0),
               "device context base address 0 is 0x%I64x with %lu scratchpad buffers\n", Dcbaa[0], Scratchpads);
            for (Slot = 0; Slot <= MaxSlots; Slot++)
            {
                Entry = Dcbaa[Slot] & ~0x3FULL;
                if (Entry == 0)
                    continue;
                if (Slot == 0)
                {
                    DmaAddTarget(Scan, "scratchpad buffer array", 0, Entry);
                    continue;
                }
                DmaAddTarget(Scan, "output device context of slot", Slot, Entry);
                XhciAddDeviceContext(Scan, Slot, Entry, ContextSize);
            }
        }
    }

    ok(Erstba != 0 && Segments != 0, "interrupter 0 has no event ring\n");
    if (Erstba != 0 && Segments != 0)
    {
        if (Segments > XHCI_MAX_ERST_ENTRIES)
            Segments = XHCI_MAX_ERST_ENTRIES;
        DmaAddTarget(Scan, "event ring segment table", 0, Erstba);
        Read = DmaReadPhysical(Erstba, Erst, Segments * 2 * sizeof(ULONG64));
        ok(Read, "event ring segment table at 0x%I64x could not be read\n", Erstba);
        if (Read)
        {
            for (Index = 0; Index < Segments; Index++)
                DmaAddTarget(Scan, "event ring segment", Index, Erst[Index * 2] & ~0x3FULL);
        }
    }

    ok(Scan->TransferRings != 0, "no transfer ring found\n");
    return TRUE;
}

static
VOID
DmaCheckTargets(
    _In_ PDMA_SCAN Scan)
{
    PDMA_TARGET Target;
    ULONG Index, Mapping;

    for (Index = 0; Index < Scan->Count; Index++)
    {
        Target = &Scan->Targets[Index];
        ok(Target->Mappings != 0, "%s %lu at 0x%I64x has no kernel mapping\n", Target->Name, Target->Index,
           Target->Physical);
        for (Mapping = 0; Mapping < Target->Mappings && Mapping < DMA_MAX_MAPPINGS; Mapping++)
        {
            trace("%s %lu at 0x%I64x: mapping %lu at 0x%I64x, memory attributes 0x%02x\n", Target->Name,
                  Target->Index, Target->Physical, Mapping, Target->Virtual[Mapping], Target->Attributes[Mapping]);
            ok(DmaWriteBack(Target->Attributes[Mapping]),
               "%s %lu at 0x%I64x is mapped at 0x%I64x with memory attributes 0x%02x, not write-back\n",
               Target->Name, Target->Index, Target->Physical, Target->Virtual[Mapping], Target->Attributes[Mapping]);
        }
    }
}

static
BOOLEAN
XhciCheckController(
    _In_ PDEVICE_OBJECT Pdo)
{
    BUS_INTERFACE_STANDARD Bus;
    PCI_COMMON_HEADER Header;
    PHYSICAL_ADDRESS BusAddress, Registers;
    DEVICE_DESCRIPTION Description;
    PDMA_ADAPTER Adapter;
    PDEVICE_OBJECT Top;
    PDMA_SCAN Scan;
    ULONG AddressSpace = 0, MapRegisters = 0, Alignment;
    ULONG64 Bar;
    BOOLEAN Translated;
    NTSTATUS Status;

    Top = IoGetAttachedDeviceReference(Pdo);
    Status = QueryBusInterface(Top, &Bus);
    ObDereferenceObject(Top);
    if (!NT_SUCCESS(Status) || Bus.GetBusData == NULL || Bus.TranslateBusAddress == NULL)
        return FALSE;

    RtlZeroMemory(&Header, sizeof(Header));
    if (Bus.GetBusData(Bus.Context, PCI_WHICHSPACE_CONFIG, &Header, 0, PCI_COMMON_HDR_LENGTH) != PCI_COMMON_HDR_LENGTH ||
        Header.BaseClass != PCI_CLASS_SERIAL_BUS_CTLR || Header.SubClass != PCI_SUBCLASS_SB_USB || Header.ProgIf != 0x30)
    {
        Bus.InterfaceDereference(Bus.Context);
        return FALSE;
    }

    Bar = Header.u.type0.BaseAddresses[0] & ~0xFULL;
    if ((Header.u.type0.BaseAddresses[0] & 0x6) == 0x4)
        Bar |= (ULONG64)Header.u.type0.BaseAddresses[1] << 32;
    BusAddress.QuadPart = (LONGLONG)Bar;
    Registers.QuadPart = 0;
    Translated = Bus.TranslateBusAddress(Bus.Context, BusAddress, PAGE_SIZE, &AddressSpace, &Registers);
    Bus.InterfaceDereference(Bus.Context);
    trace("xHCI %04x:%04x BAR 0x%I64x -> 0x%I64x (space %lu)\n",
          Header.VendorID, Header.DeviceID, Bar, Registers.QuadPart, AddressSpace);
    ok(Translated && AddressSpace == 0 && Registers.QuadPart != 0, "xHCI BAR 0x%I64x does not translate to memory\n", Bar);
    if (!Translated || AddressSpace != 0 || Registers.QuadPart == 0)
        return TRUE;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = TRUE;
    Description.Dma64BitAddresses = TRUE;
    Description.InterfaceType = PCIBus;
    Description.MaximumLength = MAXULONG;
    Adapter = IoGetDmaAdapter(Pdo, &Description, &MapRegisters);
    ok(Adapter != NULL, "IoGetDmaAdapter failed\n");
    if (Adapter == NULL)
        return TRUE;
    Alignment = Adapter->DmaOperations->GetDmaAlignment(Adapter);
    Adapter->DmaOperations->PutDmaAdapter(Adapter);
    trace("DMA alignment %lu, %lu map registers\n", Alignment, MapRegisters);
    if (Alignment != 1)
    {
        skip(FALSE, "DMA of this controller is not cache coherent\n");
        return TRUE;
    }

    Scan = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Scan), DMA_TAG);
    ok(Scan != NULL, "no memory for the scan\n");
    if (Scan == NULL)
        return TRUE;
    RtlZeroMemory(Scan, sizeof(*Scan));

    if (XhciCollect(Scan, Registers) && DmaWalkKernelSpace(Scan))
        DmaCheckTargets(Scan);

    ExFreePoolWithTag(Scan, DMA_TAG);
    return TRUE;
}

START_TEST(UsbXhciArm64DmaMemory)
{
    PZZWSTR List = NULL;
    PWSTR Link;
    UNICODE_STRING Name;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject, Pdo;
    ULONG Controllers = 0;
    NTSTATUS Status;

    Status = IoGetDeviceInterfaces(&UsbHostControllerInterface, NULL, 0, &List);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || List == NULL)
        return;

    for (Link = List; *Link != UNICODE_NULL; Link += wcslen(Link) + 1)
    {
        RtlInitUnicodeString(&Name, Link);
        Status = IoGetDeviceObjectPointer(&Name, FILE_READ_ATTRIBUTES, &FileObject, &DeviceObject);
        if (!NT_SUCCESS(Status))
        {
            trace("%wZ: IoGetDeviceObjectPointer -> 0x%lx\n", &Name, Status);
            continue;
        }

        Pdo = IoGetDeviceAttachmentBaseRef(DeviceObject);
        if (Pdo != NULL)
        {
            if (XhciCheckController(Pdo))
                Controllers++;
            ObDereferenceObject(Pdo);
        }
        ObDereferenceObject(FileObject);
    }
    ExFreePool(List);

    ok(Controllers != 0, "no xHCI controller among the USB host controllers\n");
}
