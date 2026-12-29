/*
 * PROJECT:         ReactOS HAL (ARM64)
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Minimal stub implementation to satisfy kernel linkage
 *                  while the real Windows 11 style ARM64 HAL is brought up.
 * COPYRIGHT:       Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <ntintsafe.h>
#include <wdmguid.h>
#include <arc/arc.h>
#include <ndk/kefuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/inbvfuncs.h>
#include <ioaccess.h>
#include <halfuncs.h>
#include <halefi.h>
#include <libernt/hal/acpi_pci.h>
#include <libernt/hal/acpi_cstate.h>
#include <libernt/hal/halrtc.h>
#include <libernt/drivers/acpi/acpi.h>
#include <halacpip.h>
#include <halacpi_arm64.h>
#include <bugcodes.h>
#include "halext.h"
#include "devtree.h"
#include "pciroutecache.h"

#include <halsecondary.h>
#define NDEBUG
#include <debug.h>

#include "gic_internal.h"
#include <halarch.h>

static
ULONG
HalpArm64ExternalIntIdLimit(VOID)
{
    return HalpArm64InterruptController ? HalpArm64InterruptController->IntIdLimit : 0;
}

static
ULONG
HalpArm64DeviceIntIdLimit(VOID)
{
    return min(max(1020, HalpArm64ExternalIntIdLimit()), HAL_ARM64_CONTROLLER_INTID_MAX);
}

static
KAFFINITY
HalpArm64DeviceInterruptAffinity(VOID)
{
    if (HalpArm64InterruptController == NULL)
        return KeQueryActiveProcessors();
    if (HalpArm64InterruptController->DeliversToAnyProcessor)
        return KeQueryActiveProcessors();
    return HalpDefaultInterruptAffinity ? HalpDefaultInterruptAffinity : 1;
}

ULONG
HalpSecondaryArchGsivBase(VOID)
{
    ULONG Base = max(0x400, HalpArm64ExternalIntIdLimit());

    if (HalpGicItsEnabled && HalpGicLpiCount != 0 && Base < HAL_ARM64_LPI_BASE + HalpGicLpiCount)
        Base = HAL_ARM64_LPI_BASE + HalpGicLpiCount;
    return Base;
}

ULONG
HalpSecondaryArchVectorBase(VOID)
{
    return max(0x1000, HalpArm64ExternalIntIdLimit());
}

/*
 * HAL PnP driver initialization function - defined in halpnpdd.c
 * Called by HalInitSystem to set HalInitPnpDriver callback for PnP enumeration.
 */
NTSTATUS NTAPI HaliInitPnpDriver(VOID);

BOOLEAN HalpInitGic(_In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock);

/*
 * ARM64 ADAPTER_OBJECT definition.
 * This is a simplified version for ARM64 systems that don't have ISA/EISA DMA.
 * The full x86 version includes fields for DMA channel programming that are
 * not applicable on ARM64.
 */
typedef struct _ADAPTER_OBJECT {
    /*
     * DMA adapter header - must be first for IoGetDmaAdapter compatibility.
     * This allows callers to cast between PDMA_ADAPTER and PADAPTER_OBJECT.
     */
    DMA_ADAPTER DmaHeader;

    /*
     * Master adapter pointer. For ARM64, this is typically NULL since we
     * don't have a separate master DMA controller like x86's 8237.
     */
    struct _ADAPTER_OBJECT *MasterAdapter;

    /* Number of map registers this adapter can use */
    ULONG MapRegistersPerChannel;

    /* Base virtual address of adapter - not used on ARM64 */
    PVOID AdapterBaseVa;

    /* Map register base - used for scatter/gather on ARM64 */
    PVOID MapRegisterBase;

    /* Current and committed map register counts */
    ULONG NumberOfMapRegisters;
    ULONG CommittedMapRegisters;

    /* Wait context block for pending requests */
    PWAIT_CONTEXT_BLOCK CurrentWcb;

    /* Queue for waiting channels and registers */
    KDEVICE_QUEUE ChannelWaitQueue;
    PKDEVICE_QUEUE RegisterWaitQueue;

    /* List entry for DMA adapter list */
    LIST_ENTRY AdapterQueue;
    LIST_ENTRY AdapterList;

    /* Spinlock for adapter synchronization */
    KSPIN_LOCK SpinLock;

    /* Channel number - 0xFF for system/bus-master adapters */
    UCHAR ChannelNumber;

    /* Adapter number - not used on ARM64 */
    UCHAR AdapterNumber;

    /* DMA transfer width */
    DMA_WIDTH Width;

    /* DMA transfer speed */
    DMA_SPEED Speed;

    /* Flags and capabilities */
    BOOLEAN MasterDevice;
    BOOLEAN Dma32BitAddresses;
    BOOLEAN Dma64BitAddresses;
    BOOLEAN ScatterGather;
    BOOLEAN IgnoreCount;
    BOOLEAN NeedsMapRegisters;
    ULONG DmaAddressWidth;

    /* NUMA node affinity */
    USHORT NumaNode;

    /* Per-device address translation supplied by the parent ACPI bus. */
    ULONG Signature;
    ULONG DmaWindowCount;
    HAL_ACPI_DMA_WINDOW DmaWindows[HAL_ACPI_MAX_DMA_WINDOWS];
    BOOLEAN CoherencyKnown;
    BOOLEAN Coherent;
} ADAPTER_OBJECT, *PADAPTER_OBJECT;

/*
 * ARM64 DMA Map Register Entry
 * Tracks a single map register used for DMA scatter/gather operations.
 * On ARM64, map registers serve as bookkeeping for DMA mappings and
 * may hold bounce buffer information for non-contiguous or non-coherent DMA.
 */
typedef struct _HAL_ARM64_MAP_REGISTER_ENTRY
{
    /* MDL that owns this mapping. */
    PMDL Mdl;

    /* Kernel physical-map alias used for bounce-buffer copies. */
    PVOID OriginalVa;

    /* Original CurrentVa token used to match FlushAdapterBuffers ranges. */
    PVOID MappedVa;

    /* Physical address returned to the device */
    PHYSICAL_ADDRESS PhysicalAddress;

    /* Bounce buffer virtual address (if used) */
    PVOID BounceBuffer;

    /* Bounce buffer physical address (if used) */
    PHYSICAL_ADDRESS BouncePhysical;

    /* Length of the mapping */
    ULONG Length;

    /* Flags */
    union {
        struct {
            ULONG UsesBounceBuffer : 1;
            ULONG WriteToDevice : 1;
            ULONG CopyBackDone : 1;
            ULONG Reserved : 29;
        };
        ULONG Flags;
    };
} HAL_ARM64_MAP_REGISTER_ENTRY, *PHAL_ARM64_MAP_REGISTER_ENTRY;

/*
 * ARM64 Map Register Base
 * Contains an array of map register entries for a single DMA operation.
 */
typedef struct _HAL_ARM64_MAP_REGISTER_BASE
{
    /* Signature for validation */
    ULONG Signature;
#define HAL_ARM64_MAP_REG_SIGNATURE 'MRAD'

    /* Number of map registers allocated */
    ULONG NumberOfMapRegisters;

    /* Current index for scatter-gather mapping (per-allocation) */
    ULONG CurrentIndex;

    /* Reference to the adapter object */
    PADAPTER_OBJECT AdapterObject;

    /* Array of map register entries (variable size) */
    HAL_ARM64_MAP_REGISTER_ENTRY Registers[1];
} HAL_ARM64_MAP_REGISTER_BASE, *PHAL_ARM64_MAP_REGISTER_BASE;

/*
 * ARM64 Common Buffer Allocation Tracking
 * Tracks common buffers allocated via HalAllocateCommonBuffer
 */
typedef struct _HAL_ARM64_COMMON_BUFFER
{
    LIST_ENTRY ListEntry;
    PVOID VirtualAddress;
    PHYSICAL_ADDRESS PhysicalAddress;
    PVOID RawAllocation;
    ULONG Length;
    ULONG Alignment;
    BOOLEAN CacheEnabled;
} HAL_ARM64_COMMON_BUFFER, *PHAL_ARM64_COMMON_BUFFER;

/*
 * ARM64 SMMU (System Memory Management Unit) State
 * Holds SMMU configuration for DMA address translation
 */
typedef struct _HAL_ARM64_SMMU_STATE
{
    /* SMMU detected and initialized */
    BOOLEAN Present;
    BOOLEAN Initialized;
    BOOLEAN BypassMode;
    UCHAR Reserved;

    /* SMMU version (from IORT) */
    ULONG Model;

    /* Base address of SMMU registers */
    ULONGLONG BaseAddress;

    /* Size of SMMU register space */
    ULONGLONG Span;

    /* Mapped virtual address of SMMU registers */
    PVOID MappedBase;

    /* Stream table base (for SMMUv3) */
    PVOID StreamTableBase;
    PHYSICAL_ADDRESS StreamTablePhysical;
    ULONG StreamTableEntries;

    /* Command queue (for SMMUv3) */
    PVOID CmdQueue;
    PHYSICAL_ADDRESS CmdQueuePhysical;
    ULONG CmdQueueEntries;
    ULONG CmdQueueProd;

    /* Event queue (for SMMUv3) */
    PVOID EventQueue;
    PHYSICAL_ADDRESS EventQueuePhysical;
    ULONG EventQueueEntries;
} HAL_ARM64_SMMU_STATE, *PHAL_ARM64_SMMU_STATE;

/*
 * ARM64 DMA coherency state
 */
typedef struct _HAL_ARM64_DMA_COHERENCY
{
    /* System-wide cache coherency for DMA */
    BOOLEAN SystemCoherent;

    /* Per-root-complex coherency (indexed by PCI segment) */
    BOOLEAN RootComplexCoherent[HALP_ARM64_MAX_IORT_RC];

    /* Cache line size for DMA operations */
    ULONG CacheLineSize;
} HAL_ARM64_DMA_COHERENCY, *PHAL_ARM64_DMA_COHERENCY;

/* Global DMA state */
static HAL_ARM64_DMA_COHERENCY HalpArm64DmaCoherency;
static HAL_ARM64_SMMU_STATE HalpArm64SmmuState;
static LIST_ENTRY HalpArm64CommonBufferList;
static KSPIN_LOCK HalpArm64CommonBufferLock;
static BOOLEAN HalpArm64DmaInitialized = FALSE;

static BOOLEAN
HalpArm64CommonBufferIsCached(
    _In_ PVOID VirtualAddress)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN CacheEnabled = TRUE;
    ULONG_PTR Address = (ULONG_PTR)VirtualAddress;

    if (!HalpArm64DmaInitialized)
    {
        return TRUE;
    }

    KeAcquireSpinLock(&HalpArm64CommonBufferLock, &OldIrql);

    for (Entry = HalpArm64CommonBufferList.Flink;
         Entry != &HalpArm64CommonBufferList;
         Entry = Entry->Flink)
    {
        PHAL_ARM64_COMMON_BUFFER BufferEntry;
        ULONG_PTR BufferStart;
        ULONG_PTR BufferEnd;

        BufferEntry = CONTAINING_RECORD(Entry, HAL_ARM64_COMMON_BUFFER, ListEntry);
        BufferStart = (ULONG_PTR)BufferEntry->VirtualAddress;
        BufferEnd = BufferStart + BufferEntry->Length;

        if ((Address >= BufferStart) && (Address < BufferEnd))
        {
            CacheEnabled = BufferEntry->CacheEnabled;
            break;
        }
    }

    KeReleaseSpinLock(&HalpArm64CommonBufferLock, OldIrql);

    return CacheEnabled;
}

/*
 * ARM64 PCI Interrupt Routing (ACPI _PRT) State
 *
 * On ARM64 with ACPI, PCI interrupt routing is performed through ACPI _PRT
 * (PCI Routing Table). The ACPI driver parses _PRT entries and registers
 * a callback function that the HAL uses to look up the GSI (Global System
 * Interrupt) for each PCI device/pin combination.
 *
 * This is critical for VirtIO and other PCI devices where firmware does not
 * program the InterruptLine field in PCI config space (leaving it as 0 or 0xFF).
 */
PHAL_ACPI_PCI_ROUTE_QUERY HalpArm64PciRouteQueryCallback = NULL;

#define HAL_ARM64_MAX_PCI_ROOT_BRIDGES 16

typedef struct _HALP_ARM64_PCI_ROOT_BRIDGE
{
    BOOLEAN Present;
    UCHAR BusStart;
    UCHAR BusEnd;
    USHORT Segment;
    BOOLEAN ConfigSpaceBasePresent;
    UCHAR Reserved[3];
    ULONGLONG ConfigSpaceBase;
} HALP_ARM64_PCI_ROOT_BRIDGE, *PHALP_ARM64_PCI_ROOT_BRIDGE;

static HALP_ARM64_PCI_ROOT_BRIDGE HalpArm64PciRootBridges[HAL_ARM64_MAX_PCI_ROOT_BRIDGES];
static ULONG HalpArm64PciRootBridgeCount = 0;

/* Tags for memory allocation */
#define TAG_DMA_MAP  'PMAD'
#define TAG_DMA_CMN  'CMAD'
#define TAG_DMA_SGL  'GSAD'
#define TAG_DMA_ADAPTER 'AMAD'

#define HAL_ARM64_DMA_ADAPTER_SIGNATURE 'ADMA'

#define HAL_ARM64_DMA_DEFAULT_ALIGNMENT 64

#ifndef TAG_HAL
#define TAG_HAL    ' laH'
#endif

#ifndef KeRaiseIrqlToDpcLevel
KIRQL
NTAPI
KeRaiseIrqlToDpcLevel(VOID);
#endif

NTSTATUS
NTAPI
IopAllocateAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG NumberOfMapRegisters,
    _In_ PDRIVER_CONTROL ExecutionRoutine,
    _In_ PVOID Context);

#ifndef KeLowerIrql
VOID
NTAPI
KeLowerIrql(_In_ KIRQL NewIrql);
#endif

#define UNIMPLEMENTED_STUB() ((void)0)

#undef READ_PORT_UCHAR
#undef READ_PORT_USHORT
#undef READ_PORT_ULONG
#undef READ_PORT_BUFFER_UCHAR
#undef READ_PORT_BUFFER_USHORT
#undef READ_PORT_BUFFER_ULONG
#undef WRITE_PORT_UCHAR
#undef WRITE_PORT_USHORT
#undef WRITE_PORT_ULONG
#undef WRITE_PORT_BUFFER_UCHAR
#undef WRITE_PORT_BUFFER_USHORT
#undef WRITE_PORT_BUFFER_ULONG

FORCEINLINE
VOID
HalpReadRegisterBufferUchar(
    _In_ volatile PUCHAR Port,
    _Out_writes_(Count) PUCHAR Buffer,
    _In_ ULONG Count)
{
    while (Count--)
    {
        *Buffer++ = READ_REGISTER_UCHAR(Port);
    }
}

FORCEINLINE
VOID
HalpReadRegisterBufferUshort(
    _In_ volatile PUSHORT Port,
    _Out_writes_(Count) PUSHORT Buffer,
    _In_ ULONG Count)
{
    while (Count--)
    {
        *Buffer++ = READ_REGISTER_USHORT(Port);
    }
}

FORCEINLINE
VOID
HalpReadRegisterBufferUlong(
    _In_ volatile PULONG Port,
    _Out_writes_(Count) PULONG Buffer,
    _In_ ULONG Count)
{
    while (Count--)
    {
        *Buffer++ = READ_REGISTER_ULONG(Port);
    }
}

FORCEINLINE
VOID
HalpWriteRegisterBufferUchar(
    _In_ volatile PUCHAR Port,
    _In_reads_(Count) PUCHAR Buffer,
    _In_ ULONG Count)
{
    while (Count--)
    {
        WRITE_REGISTER_UCHAR(Port, *Buffer++);
    }
}

FORCEINLINE
VOID
HalpWriteRegisterBufferUshort(
    _In_ volatile PUSHORT Port,
    _In_reads_(Count) PUSHORT Buffer,
    _In_ ULONG Count)
{
    while (Count--)
    {
        WRITE_REGISTER_USHORT(Port, *Buffer++);
    }
}

FORCEINLINE
VOID
HalpWriteRegisterBufferUlong(
    _In_ volatile PULONG Port,
    _In_reads_(Count) PULONG Buffer,
    _In_ ULONG Count)
{
    while (Count--)
    {
        WRITE_REGISTER_ULONG(Port, *Buffer++);
    }
}

VOID
NTAPI
READ_PORT_BUFFER_UCHAR(
    _In_ PUCHAR Port,
    _Out_writes_(Count) PUCHAR Buffer,
    _In_ ULONG Count)
{
    HalpReadRegisterBufferUchar(Port, Buffer, Count);
}

VOID
NTAPI
READ_PORT_BUFFER_USHORT(
    _In_ PUSHORT Port,
    _Out_writes_(Count) PUSHORT Buffer,
    _In_ ULONG Count)
{
    HalpReadRegisterBufferUshort(Port, Buffer, Count);
}

VOID
NTAPI
READ_PORT_BUFFER_ULONG(
    _In_ PULONG Port,
    _Out_writes_(Count) PULONG Buffer,
    _In_ ULONG Count)
{
    HalpReadRegisterBufferUlong(Port, Buffer, Count);
}

UCHAR
NTAPI
READ_PORT_UCHAR(
    _In_ PUCHAR Port)
{
    return READ_REGISTER_UCHAR(Port);
}

USHORT
NTAPI
READ_PORT_USHORT(
    _In_ PUSHORT Port)
{
    return READ_REGISTER_USHORT(Port);
}

ULONG
NTAPI
READ_PORT_ULONG(
    _In_ PULONG Port)
{
    return READ_REGISTER_ULONG(Port);
}

VOID
NTAPI
WRITE_PORT_BUFFER_UCHAR(
    _In_ PUCHAR Port,
    _In_reads_(Count) PUCHAR Buffer,
    _In_ ULONG Count)
{
    HalpWriteRegisterBufferUchar(Port, Buffer, Count);
}

VOID
NTAPI
WRITE_PORT_BUFFER_USHORT(
    _In_ PUSHORT Port,
    _In_reads_(Count) PUSHORT Buffer,
    _In_ ULONG Count)
{
    HalpWriteRegisterBufferUshort(Port, Buffer, Count);
}

VOID
NTAPI
WRITE_PORT_BUFFER_ULONG(
    _In_ PULONG Port,
    _In_reads_(Count) PULONG Buffer,
    _In_ ULONG Count)
{
    HalpWriteRegisterBufferUlong(Port, Buffer, Count);
}

VOID
NTAPI
WRITE_PORT_UCHAR(
    _In_ PUCHAR Port,
    _In_ UCHAR Value)
{
    WRITE_REGISTER_UCHAR(Port, Value);
}

VOID
NTAPI
WRITE_PORT_USHORT(
    _In_ PUSHORT Port,
    _In_ USHORT Value)
{
    WRITE_REGISTER_USHORT(Port, Value);
}

VOID
NTAPI
WRITE_PORT_ULONG(
    _In_ PULONG Port,
    _In_ ULONG Value)
{
WRITE_REGISTER_ULONG(Port, Value);
}

KSPIN_LOCK HalpPCIConfigLock;

static
PHALP_ARM64_PCI_ROOT_BRIDGE
HalpArm64FindPciRootBridge(
    _In_ USHORT Segment,
    _In_ UCHAR BusNumber)
{
    PHALP_ARM64_PCI_ROOT_BRIDGE Match = NULL;
    ULONG Index;
    ULONG RootCount;

    RootCount = HalpArm64PciRootBridgeCount;
    if (RootCount > HAL_ARM64_MAX_PCI_ROOT_BRIDGES)
    {
        RootCount = HAL_ARM64_MAX_PCI_ROOT_BRIDGES;
    }

    for (Index = 0; Index < RootCount; Index++)
    {
        PHALP_ARM64_PCI_ROOT_BRIDGE Root = &HalpArm64PciRootBridges[Index];

        if (!Root->Present || !Root->ConfigSpaceBasePresent)
        {
            continue;
        }

        if (BusNumber < Root->BusStart || BusNumber > Root->BusEnd)
        {
            continue;
        }

        if ((Segment != HALP_ACPI_SEGMENT_ANY) &&
            (Root->Segment != Segment))
        {
            continue;
        }

        if (Segment != HALP_ACPI_SEGMENT_ANY)
        {
            return Root;
        }

        if (!Match)
        {
            Match = Root;
        }
    }

    return Match;
}

static
USHORT
HalpArm64ResolvePciSegment(
    _In_ UCHAR BusNumber)
{
    PHALP_ARM64_PCI_ROOT_BRIDGE Root;

    Root = HalpArm64FindPciRootBridge(HALP_ACPI_SEGMENT_ANY, BusNumber);
    if (!Root)
    {
        return 0;
    }

    return Root->Segment;
}

BOOLEAN
NTAPI
HalpArm64HasPciConfigSpaceBackend(
    VOID)
{
    ULONG Index;
    ULONG RootCount;

    /*
     * Platform-registered config-space backend (e.g. the BCM2711 indirect
     * CFG_INDEX/CFG_DATA accessor on RPi4).  Report as available — actual
     * MMIO mapping is deferred to the first config access, but the early
     * scan works because HalpPhase0GetPciDataByOffsetArm64 calls through
     * our dispatch which triggers the backend's lazy init at that point.
     */
    if (HalpArm64PciConfigBackend)
    {
        return TRUE;
    }

    if (HalpAcpiMcfgAllocations && HalpAcpiMcfgAllocationCount)
    {
        return TRUE;
    }

    RootCount = HalpArm64PciRootBridgeCount;
    if (RootCount > HAL_ARM64_MAX_PCI_ROOT_BRIDGES)
    {
        RootCount = HAL_ARM64_MAX_PCI_ROOT_BRIDGES;
    }

    for (Index = 0; Index < RootCount; Index++)
    {
        if (HalpArm64PciRootBridges[Index].Present &&
            HalpArm64PciRootBridges[Index].ConfigSpaceBasePresent)
        {
            return TRUE;
        }
    }

    return FALSE;
}

BOOLEAN
NTAPI
HalpArm64QueryPciRootBusRange(
    _Out_opt_ PULONG MinBus,
    _Out_opt_ PULONG MaxBus)
{
    ULONG Index;
    ULONG RootCount;
    ULONG GlobalMinBus = 0xFF;
    ULONG GlobalMaxBus = 0;
    BOOLEAN FoundRoot = FALSE;

    RootCount = HalpArm64PciRootBridgeCount;
    if (RootCount > HAL_ARM64_MAX_PCI_ROOT_BRIDGES)
    {
        RootCount = HAL_ARM64_MAX_PCI_ROOT_BRIDGES;
    }

    for (Index = 0; Index < RootCount; Index++)
    {
        PHALP_ARM64_PCI_ROOT_BRIDGE Root = &HalpArm64PciRootBridges[Index];

        if (!Root->Present || !Root->ConfigSpaceBasePresent)
        {
            continue;
        }

        if (Root->BusStart < GlobalMinBus)
        {
            GlobalMinBus = Root->BusStart;
        }

        if (Root->BusEnd > GlobalMaxBus)
        {
            GlobalMaxBus = Root->BusEnd;
        }

        FoundRoot = TRUE;
    }

    if (!FoundRoot)
    {
        if (MinBus)
        {
            *MinBus = 0;
        }
        if (MaxBus)
        {
            *MaxBus = 0;
        }
        return FALSE;
    }

    if (MinBus)
    {
        *MinBus = GlobalMinBus;
    }
    if (MaxBus)
    {
        *MaxBus = GlobalMaxBus;
    }

    return TRUE;
}

static
BOOLEAN
HalpArm64AccessPciConfigByAddress(
    _In_ BOOLEAN Write,
    _In_ PHYSICAL_ADDRESS Address,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    PHYSICAL_ADDRESS PageBase;
    PVOID Mapping;
    ULONG PageOffset;
    ULONG CurrentOffset;
    ULONG Remaining;
    PUCHAR ByteBuffer;

    if (!Buffer || Length == 0)
    {
        return FALSE;
    }

    PageBase.QuadPart = Address.QuadPart & ~((ULONGLONG)PAGE_SIZE - 1);
    PageOffset = (ULONG)(Address.QuadPart - PageBase.QuadPart);
    if ((ULONGLONG)PageOffset + Length > PAGE_SIZE)
    {
        return FALSE;
    }

    Mapping = HalpArchMapConfigSpace(PageBase);
    if (!Mapping)
    {
        return FALSE;
    }

    CurrentOffset = PageOffset;
    Remaining = Length;
    ByteBuffer = Buffer;

    while (Remaining)
    {
        ULONG AlignedOffset;
        ULONG ByteInDword;
        ULONG TransferLength;
        volatile ULONG *Register;
        ULONG Dword;

        AlignedOffset = CurrentOffset & ~3u;
        ByteInDword = CurrentOffset & 3u;
        TransferLength = 4 - ByteInDword;
        if (TransferLength > Remaining)
        {
            TransferLength = Remaining;
        }

        Register = (volatile ULONG *)((PUCHAR)Mapping + AlignedOffset);

        if (Write)
        {
            if ((TransferLength == sizeof(ULONG)) && (ByteInDword == 0))
            {
                RtlCopyMemory(&Dword, ByteBuffer, sizeof(ULONG));
                WRITE_REGISTER_ULONG((PULONG)Register, Dword);
            }
            else
            {
                Dword = READ_REGISTER_ULONG((PULONG)Register);
                RtlCopyMemory(((PUCHAR)&Dword) + ByteInDword,
                              ByteBuffer,
                              TransferLength);
                WRITE_REGISTER_ULONG((PULONG)Register, Dword);
            }
        }
        else
        {
            Dword = READ_REGISTER_ULONG((PULONG)Register);
            RtlCopyMemory(ByteBuffer,
                          ((PUCHAR)&Dword) + ByteInDword,
                          TransferLength);
        }

        CurrentOffset += TransferLength;
        ByteBuffer += TransferLength;
        Remaining -= TransferLength;
    }

    HalpArchUnmapConfigSpace(Mapping);
    return TRUE;
}

static
BOOLEAN
HalpArm64AccessPciRootConfigSpace(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PHALP_ARM64_PCI_ROOT_BRIDGE Root;
    PHYSICAL_ADDRESS Address;

    if (BusNumber > 0xFF ||
        Offset >= 0x1000 ||
        (ULONGLONG)Offset + Length > 0x1000)
    {
        return FALSE;
    }

    Root = HalpArm64FindPciRootBridge(Segment, (UCHAR)BusNumber);
    if (!Root || !Root->ConfigSpaceBasePresent)
    {
        return FALSE;
    }

    Address.QuadPart = Root->ConfigSpaceBase;
    Address.QuadPart += ((ULONGLONG)BusNumber << 20);
    Address.QuadPart += ((ULONGLONG)Slot.u.bits.DeviceNumber << 15);
    Address.QuadPart += ((ULONGLONG)Slot.u.bits.FunctionNumber << 12);
    Address.QuadPart += Offset;

    return HalpArm64AccessPciConfigByAddress(Write, Address, Buffer, Length);
}

BOOLEAN
NTAPI
HalpArm64AccessPciConfigSpace(
    _In_ BOOLEAN Write,
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ PCI_SLOT_NUMBER Slot,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    /*
     * Try the platform-registered config-space backend first.  This
     * handles SoCs where no MCFG or _CBA is published (e.g. the BCM2711
     * indirect accessor on RPi4).  The pointer is set once during the
     * platform probe — zero overhead elsewhere.
     */
    if (HalpArm64PciConfigBackend &&
        HalpArm64PciConfigBackend->AccessConfigSpace(Write, Segment,
                                                     BusNumber, Slot,
                                                     Buffer, Offset, Length))
    {
        return TRUE;
    }

    /* Try _CBA-based config access (per-root-bridge ECAM base) */
    if ((!HalpAcpiMcfgAllocations || !HalpAcpiMcfgAllocationCount) &&
        HalpArm64AccessPciRootConfigSpace(Write,
                                          Segment,
                                          BusNumber,
                                          Slot,
                                          Buffer,
                                          Offset,
                                          Length))
    {
        return TRUE;
    }

    /* Fall back to MCFG-based ECAM */
    return HalpAcpiAccessConfigEcam(Write,
                                    Segment,
                                    BusNumber,
                                    Slot,
                                    Buffer,
                                    Offset,
                                    Length);
}

/*
 * HalpPciLogEcamCoverage - ARM64 PCI ECAM coverage logging
 *
 * Logs diagnostic information about PCI Express ECAM (Enhanced Configuration
 * Access Mechanism) usage on ARM64. Unlike x86/x64, ARM64 has no legacy PCI
 * configuration mechanism (CF8/CFC ports), so firmware must publish a
 * memory-mapped PCI config-space base.
 *
 * This function reports:
 * - Whether ECAM is active or why it failed
 * - MCFG table status
 * - Any access errors encountered
 */
VOID
HalpPciLogEcamCoverage(VOID)
{
    LONG Flags;

    Flags = HalpAcpiEcamCoverageFlags;
    if (Flags == 0)
    {
        DbgPrint("HAL: ARM64 PCI ECAM path not exercised.\n");
        return;
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_USED)
    {
        DbgPrint("HAL: ARM64 PCI Express MMCONFIG (ECAM) active for configuration space.\n");
    }
    else
    {
        DbgPrint("HAL: ARM64 PCI Express MMCONFIG unavailable; PCI access disabled.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_NO_TABLE)
    {
        DbgPrint("HAL:   ECAM failure: ACPI MCFG table missing or empty.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_NO_ALLOCATION)
    {
        DbgPrint("HAL:   ECAM failure: no MCFG allocation matched the requested bus.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_BUS_TOO_HIGH)
    {
        DbgPrint("HAL:   ECAM failure: bus number exceeded 0xFF.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_OFFSET_TOO_HIGH)
    {
        DbgPrint("HAL:   ECAM failure: offset reached beyond 4KB window.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_RANGE_OVERRUN)
    {
        DbgPrint("HAL:   ECAM failure: access spanned multiple 4KB windows.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_ZERO_LENGTH)
    {
        DbgPrint("HAL:   ECAM note: zero-length configuration request observed.\n");
    }

    if (Flags & HALP_ACPI_ECAM_COVERAGE_SEGMENT_ANY)
    {
        DbgPrint("HAL:   ECAM note: callers used wildcard segment selection.\n");
    }

    /* Log MCFG allocation summary for ARM64 */
    if (HalpAcpiMcfgAllocations && HalpAcpiMcfgAllocationCount)
    {
        ULONG Index;
        DbgPrint("HAL:   ARM64 MCFG allocations: %lu\n", HalpAcpiMcfgAllocationCount);
        for (Index = 0; Index < HalpAcpiMcfgAllocationCount; Index++)
        {
            DbgPrint("HAL:     [%lu] Segment %u, Bus %u-%u, Base 0x%I64x\n",
                     Index,
                     HalpAcpiMcfgAllocations[Index].PciSegment,
                     HalpAcpiMcfgAllocations[Index].StartBusNumber,
                     HalpAcpiMcfgAllocations[Index].EndBusNumber,
                     HalpAcpiMcfgAllocations[Index].BaseAddress);
        }
    }
}

/*
 * ARM64 HAL System Information Query
 *
 * This function handles system information queries from the kernel and drivers.
 * The most critical query for ACPI initialization is HalAcpiAuditInformation,
 * which returns the physical address of the ACPI RSDP table.
 *
 * Without this implementation, the ACPI driver cannot locate the RSDP and
 * AcpiInitializeTables() will fail with "Unable to AcpiInitializeTables".
 */

/* External declaration for RSDP query */
extern BOOLEAN
HalpQueryAcpiRootPointer(
    _Out_ PPHYSICAL_ADDRESS Address);

#define HALP_ARM64_PROFILE_MINIMUM_INTERVAL 10000
#define HALP_ARM64_PROFILE_MAXIMUM_INTERVAL 1000000
#define HALP_ARM64_PROFILE_DEFAULT_INTERVAL 100000

static ULONG HalpArm64ProfileInterval;

static
NTSTATUS
HalpQueryProfileSource(
    _In_ ULONG BufferSize,
    _Inout_ PVOID Buffer,
    _Out_opt_ PULONG ReturnedLength)
{
    PHAL_PROFILE_SOURCE_INFORMATION_EX Extended = Buffer;
    PHAL_PROFILE_SOURCE_INFORMATION Information = Buffer;
    BOOLEAN Supported;

    if (Buffer == NULL || BufferSize < sizeof(*Information))
        return STATUS_INFO_LENGTH_MISMATCH;

    Supported = (Information->Source == ProfileTime);
    if (BufferSize >= sizeof(*Extended))
    {
        Extended->Supported = Supported;
        Extended->Interval = Supported ? HalpArm64ProfileInterval : 0;
        Extended->DefInterval = Supported ? HALP_ARM64_PROFILE_DEFAULT_INTERVAL : 0;
        Extended->MinInterval = Supported ? HALP_ARM64_PROFILE_MINIMUM_INTERVAL : 0;
        Extended->MaxInterval = Supported ? HALP_ARM64_PROFILE_MAXIMUM_INTERVAL : 0;
        if (ReturnedLength)
            *ReturnedLength = sizeof(*Extended);
    }
    else
    {
        Information->Supported = Supported;
        Information->Interval = Supported ? HalpArm64ProfileInterval : 0;
        if (ReturnedLength)
            *ReturnedLength = sizeof(*Information);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HaliQuerySystemInformation(
    _In_ HAL_QUERY_INFORMATION_CLASS InformationClass,
    _In_ ULONG BufferSize,
    _Inout_ PVOID Buffer,
    _Out_ PULONG ReturnedLength)
{
    if (ReturnedLength)
        *ReturnedLength = 0;

    switch (InformationClass)
    {
        case HalProfileSourceInformation:
            return HalpQueryProfileSource(BufferSize, Buffer, ReturnedLength);

        case HalAcpiAuditInformation:
        {
            HAL_ACPI_ROOT_POINTER_INFORMATION *Info;
            PHYSICAL_ADDRESS RsdpAddress = {{0}};
            BOOLEAN HasAcpi;

            if (BufferSize < sizeof(*Info))
                return STATUS_INFO_LENGTH_MISMATCH;

            Info = (HAL_ACPI_ROOT_POINTER_INFORMATION *)Buffer;
            HasAcpi = HalpQueryAcpiRootPointer(&RsdpAddress);

            Info->RsdpPhysicalAddress = RsdpAddress;
            if (ReturnedLength)
                *ReturnedLength = sizeof(*Info);

            return HasAcpi ? STATUS_SUCCESS : STATUS_NOT_FOUND;
        }

        case HalSecondaryInterruptInformation:
            return HalpSecondaryQueryInformation(BufferSize, Buffer, ReturnedLength);

        case HalProcessorBrandString:
            return STATUS_NOT_SUPPORTED;

        case HalFrameBufferCachingInformation:
        case HalDisplayBiosInformation:
        case HalQueryAMLIIllegalIOPortAddresses:
            return STATUS_INVALID_LEVEL;

        default:
            return STATUS_INVALID_LEVEL;
    }
}

NTSTATUS
NTAPI
HaliSetSystemInformation(
    _In_ HAL_SET_INFORMATION_CLASS InformationClass,
    _In_ ULONG BufferSize,
    _Inout_ PVOID Buffer)
{
    UNREFERENCED_PARAMETER(BufferSize);
    UNREFERENCED_PARAMETER(Buffer);

    if (InformationClass == HalRegisterSecondaryInterruptInterface)
        return HalpSecondaryRegisterInterface(BufferSize, Buffer);
    DPRINT1("[arm64][HAL] HaliSetSystemInformation: Unhandled class %d\n", InformationClass);
    return STATUS_NOT_IMPLEMENTED;
}

/*
 * HalQueryPciBusRange - Query the range of valid PCI bus numbers
 *
 * Returns the minimum and maximum PCI bus numbers supported by the system.
 * On ARM64, this information comes from ACPI PCI configuration-space
 * descriptors. We prefer the ACPI MCFG table when present, and fall back to
 * ACPI root-bridge bus windows once the ACPI driver has published them.
 *
 * Parameters:
 *   MinBus - Optional pointer to receive minimum bus number
 *   MaxBus - Optional pointer to receive maximum bus number
 *
 * Returns:
 *   TRUE if valid bus range information is available, FALSE otherwise.
 *
 * Notes:
 *   ARM64 systems require a firmware-published PCI configuration-space base.
 *   Multiple segments may exist, but this function returns the overall bus
 *   window across the published roots.
 */
BOOLEAN
NTAPI
HalQueryPciBusRange(
    _Out_opt_ PULONG MinBus,
    _Out_opt_ PULONG MaxBus)
{
    ULONG Index;
    ULONG GlobalMinBus = 0xFF;
    ULONG GlobalMaxBus = 0;
    BOOLEAN FoundAllocation = FALSE;

    if (!HalpAcpiMcfgAllocations || HalpAcpiMcfgAllocationCount == 0)
    {
        return HalpArm64QueryPciRootBusRange(MinBus, MaxBus);
    }

    /*
     * Iterate through all MCFG allocations to find the overall bus range.
     * We prioritize segment 0, but if not present, use any segment.
     */
    for (Index = 0; Index < HalpAcpiMcfgAllocationCount; Index++)
    {
        PHALP_ACPI_MCFG_ALLOCATION Allocation = &HalpAcpiMcfgAllocations[Index];

        /* Track the overall minimum and maximum bus numbers */
        if (Allocation->StartBusNumber < GlobalMinBus)
        {
            GlobalMinBus = Allocation->StartBusNumber;
        }
        if (Allocation->EndBusNumber > GlobalMaxBus)
        {
            GlobalMaxBus = Allocation->EndBusNumber;
        }
        FoundAllocation = TRUE;
    }

    if (!FoundAllocation)
    {
        if (MinBus)
        {
            *MinBus = 0;
        }
        if (MaxBus)
        {
            *MaxBus = 0;
        }
        return FALSE;
    }

    if (MinBus)
    {
        *MinBus = GlobalMinBus;
    }
    if (MaxBus)
    {
        *MaxBus = GlobalMaxBus;
    }

    DPRINT("[arm64][HAL] HalQueryPciBusRange: Min=%lu, Max=%lu\n",
           GlobalMinBus, GlobalMaxBus);

    return TRUE;
}

ULONG HalpBusType = 0xFFFFFFFF;

/*
 * ARM64 DMA Subsystem Initialization
 *
 * This function initializes the ARM64 DMA subsystem including:
 * - Cache coherency detection from IORT
 * - SMMU detection and bypass mode configuration
 * - Common buffer tracking structures
 *
 * Must be called during HAL initialization after ACPI tables are available.
 */
VOID
NTAPI
HalpInitDma(VOID)
{
    ULONG Index;

    HalpBusType = 0xFFFFFFFF;

    if (HalpArm64DmaInitialized)
    {
        return;
    }

    /* Initialize common buffer tracking */
    InitializeListHead(&HalpArm64CommonBufferList);
    KeInitializeSpinLock(&HalpArm64CommonBufferLock);

    /* Initialize DMA coherency state */
    RtlZeroMemory(&HalpArm64DmaCoherency, sizeof(HalpArm64DmaCoherency));
    HalpArm64DmaCoherency.CacheLineSize = HalpArm64GetCacheLineSize();

    /*
     * Parse IORT for cache coherency information.
     *
     * The IORT (IO Remapping Table) contains Root Complex nodes that
     * specify whether DMA is cache-coherent. If all root complexes
     * are coherent, we can skip cache maintenance operations.
     */
    if (HalpArm64IortInfo.Present)
    {
        BOOLEAN AllCoherent = TRUE;

        for (Index = 0; Index < HalpArm64IortInfo.RootComplexCount; Index++)
        {
            PHALP_ARM64_IORT_ROOT_COMPLEX_ENTRY RcEntry =
                &HalpArm64IortInfo.RootComplexEntries[Index];

            /*
             * CacheCoherent bit from IORT Root Complex:
             * Bit 0: Memory access is cache coherent
             */
            if (RcEntry->CacheCoherent & 0x1)
            {
                HalpArm64DmaCoherency.RootComplexCoherent[Index] = TRUE;
            }
            else
            {
                HalpArm64DmaCoherency.RootComplexCoherent[Index] = FALSE;
                AllCoherent = FALSE;
            }
        }

        /* If no root complexes found, assume non-coherent */
        if (HalpArm64IortInfo.RootComplexCount == 0)
        {
            AllCoherent = FALSE;
        }

        HalpArm64DmaCoherency.SystemCoherent = AllCoherent;
    }
    else
    {
        /*
         * No IORT present - assume non-coherent for safety.
         * This ensures cache maintenance is performed even if
         * the system doesn't provide coherency information.
         */
        HalpArm64DmaCoherency.SystemCoherent = FALSE;
    }

    /*
     * Initialize SMMU state if SMMU is present.
     *
     * We configure the SMMU in bypass mode initially, which means
     * DMA addresses are identity-mapped (IOVA = physical address).
     * Full SMMU programming for IOVA translation is future work.
     */
    RtlZeroMemory(&HalpArm64SmmuState, sizeof(HalpArm64SmmuState));

    if (HalpArm64IortInfo.Present && HalpArm64IortInfo.SmmuCount > 0)
    {
        PHALP_ARM64_IORT_SMMU_ENTRY SmmuEntry = &HalpArm64IortInfo.SmmuEntries[0];

        HalpArm64SmmuState.Present = TRUE;
        HalpArm64SmmuState.Model = SmmuEntry->Model;
        HalpArm64SmmuState.BaseAddress = SmmuEntry->BaseAddress;
        HalpArm64SmmuState.Span = SmmuEntry->Span;
        HalpArm64SmmuState.BypassMode = TRUE;

        /*
         * SMMU bypass mode configuration.
         *
         * For SMMUv2: Set SMMU_sCR0.CLIENTPD to disable client port.
         * For SMMUv3: Configure stream table entries for bypass.
         *
         * Full SMMU programming is deferred to HalpArm64SmmuInitialize().
         * For now, we rely on firmware leaving SMMU in bypass mode.
         */
    }

    HalpArm64DmaInitialized = TRUE;
}

VOID
NTAPI
HalpReportResourceUsage(
    _In_ PUNICODE_STRING HalName,
    _In_ INTERFACE_TYPE InterfaceType)
{
    PCM_RESOURCE_LIST RawList, TranslatedList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc;
    ULONG ListSize;
    ULONG TimerVector = 27;

    DbgPrint("%wZ initialized\n", HalName);

    if (HalpArm64GtdtInfo.Present)
    {
        if (HalpArm64GtdtInfo.NonSecureEl1Interrupt)
            TimerVector = HalpArm64GtdtInfo.NonSecureEl1Interrupt;
        else if (HalpArm64GtdtInfo.VirtualTimerInterrupt)
            TimerVector = HalpArm64GtdtInfo.VirtualTimerInterrupt;
        else if (HalpArm64GtdtInfo.SecureEl1Interrupt)
            TimerVector = HalpArm64GtdtInfo.SecureEl1Interrupt;
    }

    ListSize = sizeof(CM_RESOURCE_LIST) + sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    RawList = ExAllocatePoolWithTag(NonPagedPool, 2 * ListSize, TAG_HAL);
    if (!RawList)
        return;

    RtlZeroMemory(RawList, 2 * ListSize);
    TranslatedList = (PCM_RESOURCE_LIST)((PUCHAR)RawList + ListSize);
    RawList->Count = 1;
    RawList->List[0].InterfaceType = InterfaceType;
    RawList->List[0].BusNumber = 0;
    RawList->List[0].PartialResourceList.Version = 1;
    RawList->List[0].PartialResourceList.Revision = 1;
    RawList->List[0].PartialResourceList.Count = 2;

    Desc = RawList->List[0].PartialResourceList.PartialDescriptors;
    Desc[0].Type = CmResourceTypeInterrupt;
    Desc[0].ShareDisposition = CmResourceShareDriverExclusive;
    Desc[0].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
    Desc[0].u.Interrupt.Level = 0;
    Desc[0].u.Interrupt.Vector = HAL_ARM64_SGI_IPI;
    Desc[0].u.Interrupt.Affinity = 0xFFFFFFFF;
    Desc[1] = Desc[0];
    Desc[1].u.Interrupt.Vector = TimerVector;

    RtlCopyMemory(TranslatedList, RawList, ListSize);
    IoReportHalResourceUsage(HalName, RawList, TranslatedList, ListSize);
    ExFreePoolWithTag(RawList, TAG_HAL);
}

VOID
NTAPI
HalpRegisterPciDebuggingDeviceInfo(VOID)
{
}

/*
 * ARM64 PCI-related HAL stub functions.
 *
 * These functions are called by the ACPI bus driver during PCI root bridge
 * enumeration. On x86/x64, these are implemented in pcibus.c with full
 * bus handler support. On ARM64, we provide stub implementations that log
 * the ACPI PCI configuration but don't yet integrate with a bus handler
 * infrastructure (ARM64 uses firmware-published MMCONFIG or ACPI root-bridge
 * _CBA for PCI configuration space).
 *
 * TODO: Implement full ARM64 PCI bus handler support for complete PnP integration.
 */

VOID
NTAPI
HalpRecordPciMaxGsi(
    _In_ const HAL_ACPI_PCI_ROUTE_ENTRY *Entry)
{
    if (Entry)
    {
        DPRINT("[arm64][PCI] Recording GSI %lu for routing entry (Seg=%u Bus=%u Dev=%u Pin=%c)\n",
               Entry->Gsi,
               Entry->Segment,
               (ULONG)Entry->Bus,
               (ULONG)Entry->Device,
               (Entry->Pin >= 1 && Entry->Pin <= 4) ? (CHAR)('A' + Entry->Pin - 1) : '?');
    }
}

VOID
NTAPI
HalpSetAcpiInterruptShape(
    _In_ ULONG Gsi,
    _In_ UCHAR Polarity,
    _In_ UCHAR TriggerMode)
{
    UNREFERENCED_PARAMETER(Gsi);
    UNREFERENCED_PARAMETER(Polarity);
    UNREFERENCED_PARAMETER(TriggerMode);
}

static
VOID
HalpArm64AddPciWindow(
    _In_ USHORT Segment,
    _In_ ULONG FirstBus,
    _In_ ULONG LastBus,
    _In_ ULONG64 BusBase,
    _In_ ULONG64 CpuBase,
    _In_ ULONG64 Size,
    _In_ BOOLEAN Io)
{
    ULONG Count = (ULONG)ReadAcquire((volatile LONG *)&HalpArm64PciWindowCount);
    ULONG Index;
    PHALP_ARM64_PCI_WINDOW Window;

    ASSERT(Size != 0);
    ASSERT(FirstBus <= LastBus);
    ASSERT(LastBus <= 255);
    ASSERT(Count <= HALP_ARM64_MAX_PCI_WINDOWS);
    ASSERT(Size - 1 <= (ULONG64)-1 - BusBase);
    ASSERT(Size - 1 <= (ULONG64)-1 - CpuBase);

    if (Count > HALP_ARM64_MAX_PCI_WINDOWS)
    {
        Count = HALP_ARM64_MAX_PCI_WINDOWS;
    }

    for (Index = 0; Index < Count; ++Index)
    {
        Window = &HalpArm64PciWindows[Index];
        if (Window->Io == Io &&
            Window->Segment == Segment &&
            Window->FirstBus == FirstBus &&
            Window->LastBus == LastBus &&
            Window->BusBase == BusBase)
        {
            if (Window->CpuBase != CpuBase || Window->Size != Size)
            {
                DPRINT1("[arm64][PCI] Conflicting %s window at 0x%I64x for seg %u buses %lu-%lu\n",
                        Io ? "I/O" : "memory", BusBase, Segment, FirstBus, LastBus);
            }
            return;
        }
    }
    if (Count >= HALP_ARM64_MAX_PCI_WINDOWS)
    {
        DPRINT1("[arm64][PCI] No room for the %s window of seg %u buses %lu-%lu\n",
                Io ? "I/O" : "memory", Segment, FirstBus, LastBus);
        return;
    }

    Window = &HalpArm64PciWindows[Count];
    Window->FirstBus = FirstBus;
    Window->LastBus = LastBus;
    Window->BusBase = BusBase;
    Window->CpuBase = CpuBase;
    Window->Size = Size;
    Window->Segment = Segment;
    Window->Io = Io;
    WriteRelease((volatile LONG *)&HalpArm64PciWindowCount, (LONG)(Count + 1));
    DPRINT1("[arm64][PCI]   seg %u %s 0x%I64x+0x%I64x decode at CPU 0x%I64x\n",
            Segment, Io ? "I/O ports" : "Memory", BusBase, Size, CpuBase);
}

VOID
NTAPI
HalpConfigurePciRootBridge(
    _In_ const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    PHALP_ARM64_PCI_ROOT_BRIDGE Root = NULL;
    ULONG Index;
    ULONG RootCount;
    const HAL_ACPI_PCI_WINDOW *Windows[3];

    if (!Info)
        return;

    if (Info->Segment > MAXUSHORT)
    {
        DPRINT1("[arm64][PCI] Invalid root bridge segment %lu\n", Info->Segment);
        return;
    }

    if (Info->BusStart > Info->BusEnd || Info->BusEnd > 255)
    {
        DPRINT1("[arm64][PCI] Invalid root bridge bus range %lu-%lu\n", Info->BusStart, Info->BusEnd);
        return;
    }

    RootCount = HalpArm64PciRootBridgeCount;
    if (RootCount > HAL_ARM64_MAX_PCI_ROOT_BRIDGES)
    {
        RootCount = HAL_ARM64_MAX_PCI_ROOT_BRIDGES;
    }

    for (Index = 0; Index < RootCount; Index++)
    {
        PHALP_ARM64_PCI_ROOT_BRIDGE Current = &HalpArm64PciRootBridges[Index];

        if (!Current->Present)
        {
            continue;
        }

        if (Current->Segment == (USHORT)Info->Segment &&
            Current->BusStart == (UCHAR)Info->BusStart &&
            Current->BusEnd == (UCHAR)Info->BusEnd)
        {
            Root = Current;
            break;
        }
    }

    if (!Root)
    {
        if (RootCount >= HAL_ARM64_MAX_PCI_ROOT_BRIDGES)
        {
            DPRINT1("[arm64][PCI] Too many ACPI PCI root bridges; dropping segment %lu bus %lu-%lu\n",
                    Info->Segment,
                    Info->BusStart,
                    Info->BusEnd);
        }
        else
        {
            Root = &HalpArm64PciRootBridges[RootCount];
            RtlZeroMemory(Root, sizeof(*Root));
            Root->Present = TRUE;
            Root->Segment = (USHORT)Info->Segment;
            Root->BusStart = (UCHAR)Info->BusStart;
            Root->BusEnd = (UCHAR)Info->BusEnd;
            Root->ConfigSpaceBasePresent = Info->ConfigSpaceBasePresent;
            Root->ConfigSpaceBase = Info->ConfigSpaceBase;
            KeMemoryBarrier();
            HalpArm64PciRootBridgeCount = RootCount + 1;
        }
    }
    else
    {
        Root->Present = TRUE;
        Root->Segment = (USHORT)Info->Segment;
        Root->BusStart = (UCHAR)Info->BusStart;
        Root->BusEnd = (UCHAR)Info->BusEnd;
        Root->ConfigSpaceBasePresent = Info->ConfigSpaceBasePresent;
        Root->ConfigSpaceBase = Info->ConfigSpaceBase;
    }

    Windows[0] = &Info->IoWindow;
    Windows[1] = &Info->MemoryWindow;
    Windows[2] = &Info->PrefetchWindow;
    for (Index = 0; Index < RTL_NUMBER_OF(Windows); ++Index)
    {
        const HAL_ACPI_PCI_WINDOW *Window = Windows[Index];
        ULONG64 Size;
        ULONG64 CpuBase;

        if (!Window->Present || !Window->HasTranslation)
            continue;

        Size = Window->Limit - Window->Base + 1;
        CpuBase = Window->Base + Window->Translation;
        if (Window->Limit < Window->Base || Size == 0 || Size - 1 > (ULONG64)-1 - CpuBase)
        {
            DPRINT1("[arm64][PCI] Invalid address window 0x%I64x-0x%I64x translation 0x%I64x\n",
                    Window->Base, Window->Limit, Window->Translation);
            continue;
        }

        HalpArm64AddPciWindow((USHORT)Info->Segment,
                              Info->BusStart,
                              Info->BusEnd,
                              Window->Base,
                              CpuBase,
                              Size,
                              Index == 0);
    }

    /*
     * Log the PCI root bridge configuration received from ACPI.
     * This confirms that ACPI PCI enumeration is working on ARM64.
     */
    DPRINT1("[arm64][PCI] ACPI PCI Root Bridge: Segment=%lu Bus=%lu BusRange=[%lu-%lu]\n",
            Info->Segment,
            Info->Bus,
            Info->BusStart,
            Info->BusEnd);

    if (Info->ConfigSpaceBasePresent)
    {
        DPRINT1("[arm64][PCI]   Config Space Base: 0x%I64x (_CBA)\n",
                Info->ConfigSpaceBase);
    }
    else if (!HalpAcpiMcfgAllocations || !HalpAcpiMcfgAllocationCount)
    {
        DPRINT1("[arm64][PCI]   No MCFG or _CBA config-space base published for this root bridge.\n");
    }

    if (Info->IoWindow.Present)
    {
        DPRINT1("[arm64][PCI]   IO Window: [0x%I64x - 0x%I64x]\n",
                Info->IoWindow.Base,
                Info->IoWindow.Limit);
    }

    if (Info->MemoryWindow.Present)
    {
        DPRINT1("[arm64][PCI]   Memory Window: [0x%I64x - 0x%I64x]\n",
                Info->MemoryWindow.Base,
                Info->MemoryWindow.Limit);
    }

    if (Info->PrefetchWindow.Present)
    {
        DPRINT1("[arm64][PCI]   Prefetch Window: [0x%I64x - 0x%I64x]\n",
                Info->PrefetchWindow.Base,
                Info->PrefetchWindow.Limit);
    }

    if (Info->Osc.Evaluated)
    {
        DPRINT1("[arm64][PCI]   _OSC: Status=0x%lx Control=0x%lx Grant=0x%lx %s\n",
                Info->Osc.StatusFlags,
                Info->Osc.ControlRequest,
                Info->Osc.ControlGranted,
                Info->Osc.Failed ? "(FAILED)" : "(OK)");
    }

    if (Info->ConfigSpaceBasePresent)
    {
        DPRINT1("[arm64][PCI]   ARM64 HAL will use _CBA for config-space access while MCFG is unavailable.\n");
    }
}

VOID
NTAPI
HalpRegisterPciRouteQuery(
    _In_opt_ PHAL_ACPI_PCI_ROUTE_QUERY Provider)
{
    /*
     * ARM64 FIX: Actually store the callback so HalGetBusDataByOffset
     * can use it to look up GSI values from ACPI _PRT for PCI devices.
     *
     * This is critical for VirtIO and other PCI devices where firmware
     * does not program the InterruptLine field in PCI config space.
     */
    HalpArm64PciRouteQueryCallback = Provider;

    if (Provider)
    {
        DPRINT("[arm64][PCI] Registered PCI routing query provider at %p\n", Provider);
    }
    else
    {
        DPRINT1("[arm64][PCI] Unregistered PCI routing query provider\n");
    }
}

VOID
NTAPI
HalpSetPciRoutingMap(
    _In_reads_opt_(EntryCount) const HAL_ACPI_PCI_ROUTE_ENTRY *Entries,
    _In_ ULONG EntryCount)
{
    if (Entries && EntryCount > 0)
    {
        ULONG MaxGsi = 0;
        ULONG i;

        for (i = 0; i < EntryCount; i++)
        {
            if (Entries[i].Gsi > MaxGsi)
                MaxGsi = Entries[i].Gsi;
        }

        DPRINT1("[arm64][PCI] Imported %lu PCI routing entries (max GSI %lu)\n",
                EntryCount, MaxGsi);
    }
}

#define HAL_ARM64_GICD_MAP_LENGTH 0x10000ULL
#define HAL_ARM64_GICR_FRAME_LENGTH 0x20000ULL
#define HAL_ARM64_ITS_MAP_LENGTH 0x20000ULL

#define PSCI_E_INTERNAL_FAILURE     (-6)
#define PSCI_E_NOT_PRESENT          (-7)
#define PSCI_E_DISABLED             (-8)
#define PSCI_E_INVALID_ADDRESS      (-9)

extern VOID NTAPI HalpAcpiMcfgFromDeviceTree(_In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock);
extern VOID HalpGicCompleteMsiFrame(VOID);

static BOOLEAN
HalpArm64FlushMdlDcacheRange(_In_ PMDL Mdl,
                             _In_ PVOID CurrentVa,
                             _In_ ULONG Length,
                             _In_ BOOLEAN WriteToDevice)
{
    PPFN_NUMBER PfnArray;
    ULONG_PTR Offset;
    ULONG_PTR EndOffset;
    ULONG PageCount;
    ULONG PageIndex;
    ULONG PageOffset;

    if (!Mdl || Length == 0 || (Mdl->MdlFlags & MDL_IO_SPACE))
    {
        return FALSE;
    }

    PfnArray = MmGetMdlPfnArray(Mdl);
    if (!PfnArray)
        return FALSE;

    /*
     * The MDL may not have a system VA.  In that case
     * MmGetMdlVirtualAddress() is just the MDL byte offset, and cache
     * maintenance must still be done through the PFN-backed physical alias.
     */
    if (Mdl->StartVa)
    {
        if ((ULONG_PTR)CurrentVa < (ULONG_PTR)Mdl->StartVa)
            return FALSE;

        Offset = (ULONG_PTR)CurrentVa - (ULONG_PTR)Mdl->StartVa;
    }
    else if (CurrentVa)
    {
        Offset = (ULONG_PTR)CurrentVa;
    }
    else
    {
        Offset = Mdl->ByteOffset;
    }
    if (Offset < Mdl->ByteOffset)
        return FALSE;

    EndOffset = (ULONG_PTR)Mdl->ByteOffset + Mdl->ByteCount;
    if (Offset >= EndOffset)
        return TRUE;

    if (Length > (EndOffset - Offset))
        Length = (ULONG)(EndOffset - Offset);

    PageCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl),
                                               Mdl->ByteCount);
    PageIndex = (ULONG)(Offset >> PAGE_SHIFT);
    PageOffset = (ULONG)(Offset & (PAGE_SIZE - 1));

    while (Length && PageIndex < PageCount)
    {
        ULONG ChunkLength = PAGE_SIZE - PageOffset;
        PHYSICAL_ADDRESS PhysicalAddress;
        PVOID AliasVa;

        if (ChunkLength > Length)
            ChunkLength = Length;

        PhysicalAddress.QuadPart = ((ULONGLONG)PfnArray[PageIndex] << PAGE_SHIFT) +
                                   PageOffset;
        AliasVa = HalpPhysicalAlias(PhysicalAddress.QuadPart);

        if (WriteToDevice)
            HalpArm64CleanDcacheRange(AliasVa, ChunkLength);
        else
            HalpArm64InvalidateDcacheRange(AliasVa, ChunkLength);

        Length -= ChunkLength;
        PageIndex++;
        PageOffset = 0;
    }

    return TRUE;
}

#define HALP_ARM64_MSI_ROUTE_CACHE_SIZE 64

static struct
{
    ULONG Vector;
    ULONGLONG Address;
    ULONG Data;
} HalpArm64MsiRouteCache[HALP_ARM64_MSI_ROUTE_CACHE_SIZE];
static LONG HalpArm64MsiRouteCount;

static
VOID
HalpArm64RecordMsiRoute(
    _In_ ULONG Vector,
    _In_ ULONGLONG Address,
    _In_ ULONG Data)
{
    LONG Index;
    LONG Count = HalpArm64MsiRouteCount;

    if (Count > HALP_ARM64_MSI_ROUTE_CACHE_SIZE)
        Count = HALP_ARM64_MSI_ROUTE_CACHE_SIZE;

    for (Index = 0; Index < Count; Index++)
    {
        if (HalpArm64MsiRouteCache[Index].Vector == Vector)
        {
            HalpArm64MsiRouteCache[Index].Address = Address;
            HalpArm64MsiRouteCache[Index].Data = Data;
            return;
        }
    }

    Index = InterlockedIncrement(&HalpArm64MsiRouteCount) - 1;
    if (Index < HALP_ARM64_MSI_ROUTE_CACHE_SIZE)
    {
        HalpArm64MsiRouteCache[Index].Address = Address;
        HalpArm64MsiRouteCache[Index].Data = Data;
        KeMemoryBarrier();
        HalpArm64MsiRouteCache[Index].Vector = Vector;
    }
}

NTSTATUS
NTAPI
HalpArm64QueryMsiRoute(
    _In_ ULONG Vector,
    _Out_ PULONGLONG Address,
    _Out_ PULONG Data)
{
    LONG Index;
    LONG Count = HalpArm64MsiRouteCount;

    if (Count > HALP_ARM64_MSI_ROUTE_CACHE_SIZE)
        Count = HALP_ARM64_MSI_ROUTE_CACHE_SIZE;

    for (Index = 0; Index < Count; Index++)
    {
        if (HalpArm64MsiRouteCache[Index].Vector == Vector)
        {
            *Address = HalpArm64MsiRouteCache[Index].Address;
            *Data = HalpArm64MsiRouteCache[Index].Data;
            return STATUS_SUCCESS;
        }
    }

    /* A GICv2m frame turns the SPI number written to SETSPI into that interrupt: the route of its vectors needs no record. */
    if (!HalpGicItsPresent && HalpGicMsiPresent &&
        (Vector >= HalpGicMsiSpiBase) && (Vector - HalpGicMsiSpiBase < HalpGicMsiSpiCount))
    {
        *Address = HalpGicMsiFrameBase + HAL_ARM64_GICV2M_SETSPI;
        *Data = Vector;
        return STATUS_SUCCESS;
    }

    return STATUS_NOT_FOUND;
}

BOOLEAN
NTAPI
HalGetMsiMessageAddressEx(
    _In_ USHORT RequesterId,
    _In_ ULONGLONG Vector,
    _In_ ULONGLONG Affinity,
    _In_ ULONG MessageIndex,
    _In_ ULONG MessageCount,
    _Out_ PULONG AddressLow,
    _Out_opt_ PULONG AddressHigh,
    _Out_ PUSHORT Data)
{
    ULONG Cpu;
    ULONG EventId;
    ULONG DeviceId;
    ULONG Lpi;
    PHYSICAL_ADDRESS MsiAddress;
    ULONG MsiData;
    NTSTATUS Status;

    DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: ReqId=0x%04x Vec=%llu Aff=0x%llx Msg=%lu/%lu\n",
            (unsigned)RequesterId, Vector, Affinity, MessageIndex, MessageCount);

    if (!AddressLow || !Data)
    {
        DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: NULL param\n");
        return FALSE;
    }

    if (HalpArm64MsiDoorbell)
    {
        if (Vector < HalpArm64MsiDoorbell->FirstVector ||
            Vector >= (ULONGLONG)HalpArm64MsiDoorbell->FirstVector + HalpArm64MsiDoorbell->VectorCount)
        {
            DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: vector %llu is outside the %s MSI range\n", Vector,
                    HalpArm64MsiDoorbell->Name);
            return FALSE;
        }
        *AddressLow = (ULONG)(HalpArm64MsiDoorbell->Address & 0xFFFFFFFFu);
        if (AddressHigh)
            *AddressHigh = (ULONG)(HalpArm64MsiDoorbell->Address >> 32);
        *Data = (USHORT)(Vector - HalpArm64MsiDoorbell->FirstVector);
        HalpArm64RecordMsiRoute((ULONG)Vector, HalpArm64MsiDoorbell->Address, *Data);
        return TRUE;
    }

    if (!HalpGicItsPresent)
    {
        /* No ITS - try GICv2m MSI frame fallback */
        if (HalpGicMsiPresent && HalpGicMsiSpiCount > 0)
        {
            ULONG SpiOffset;
            ULONGLONG GicV2mAddress;

            /* Map Vector to SPI range */
            if (Vector >= HalpGicMsiSpiBase &&
                Vector < (ULONGLONG)(HalpGicMsiSpiBase + HalpGicMsiSpiCount))
            {
                SpiOffset = (ULONG)(Vector - HalpGicMsiSpiBase);
            }
            else
            {
                /* Use modulo mapping for vectors outside SPI range */
                SpiOffset = (ULONG)(Vector % HalpGicMsiSpiCount);
            }

            /* GICv2m SETSPI_NSR register address */
            GicV2mAddress = HalpGicMsiFrameBase + HAL_ARM64_GICV2M_SETSPI;
            *AddressLow = (ULONG)(GicV2mAddress & 0xFFFFFFFFu);
            if (AddressHigh)
                *AddressHigh = (ULONG)(GicV2mAddress >> 32);
            *Data = (USHORT)(HalpGicMsiSpiBase + SpiOffset);

            DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: GICv2m fallback Vec=%llu -> SPI=%u Addr=0x%llx\n",
                    Vector, HalpGicMsiSpiBase + SpiOffset, GicV2mAddress);
            HalpArm64RecordMsiRoute((ULONG)Vector, GicV2mAddress, HalpGicMsiSpiBase + SpiOffset);
            return TRUE;
        }
        DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: ITS not present, no GICv2m fallback\n");
        return FALSE;
    }

    /* ITS/LPI path: Vector is an LPI INTID; allocate the MSI through the ITS. */
    if (Vector < HAL_ARM64_LPI_BASE || Vector > MAXULONG)
    {
        DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: Vector %llu not a valid LPI\n", Vector);
        return FALSE;
    }

    EventId = MessageIndex;
    if (EventId >= MessageCount || EventId > 0xFFFFu)
    {
        DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: EventId %lu out of range\n", EventId);
        return FALSE;
    }

    /* Select the target CPU from the requested affinity (lowest set bit). */
    Cpu = KeGetCurrentProcessorNumber();
    if (Affinity != 0)
    {
        ULONG Bit;
        ULONG MaxCpu = (MAXIMUM_PROCESSORS < (sizeof(ULONGLONG) * 8)) ?
                       MAXIMUM_PROCESSORS : (ULONG)(sizeof(ULONGLONG) * 8);
        for (Bit = 0; Bit < MaxCpu; ++Bit)
        {
            if (Affinity & (1ULL << Bit))
            {
                Cpu = Bit;
                break;
            }
        }
    }

    /* DeviceId is the PCI RequesterId (BDF) for ITS translation. */
    DeviceId = (ULONG)RequesterId;

    Status = HalpGicItsAllocateMsi(DeviceId, EventId, MessageCount, Cpu, (ULONG)Vector, &Lpi, &MsiAddress, &MsiData);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: HalpGicItsAllocateMsi failed (0x%lx)\n", Status);
        return FALSE;
    }

    *AddressLow = (ULONG)(MsiAddress.QuadPart & 0xFFFFFFFFu);
    if (AddressHigh) *AddressHigh = (ULONG)(MsiAddress.QuadPart >> 32);
    *Data = (USHORT)MsiData;

    DPRINT1("[arm64][HAL] HalGetMsiMessageAddressEx: SUCCESS LPI=%lu MsiAddr=0x%llx Data=0x%x\n",
            Lpi, MsiAddress.QuadPart, (unsigned)*Data);
    HalpArm64RecordMsiRoute((ULONG)Vector, (ULONGLONG)MsiAddress.QuadPart, MsiData);
    return TRUE;
}

VOID
NTAPI
HalFreeMsiMessageAddressEx(
    _In_ USHORT RequesterId)
{
    if (HalpGicItsPresent)
        HalpGicItsFreeDeviceMsi(RequesterId);
}

BOOLEAN
NTAPI
HalGetMsiVectorRange(
    _Out_ PULONG BaseVector,
    _Out_ PULONG VectorCount)
{
    if (!BaseVector || !VectorCount)
        return FALSE;

    if (HalpArm64MsiDoorbell)
    {
        *BaseVector = HalpArm64MsiDoorbell->FirstVector;
        *VectorCount = HalpArm64MsiDoorbell->VectorCount;
        return TRUE;
    }

    if (HalpGicItsPresent && !HalpGicItsEnabled && !HalpGicItsInitFailed)
    {
        HalpGicItsInitialize();
    }

    if (HalpGicItsEnabled && HalpGicLpiCount)
    {
        *BaseVector = HAL_ARM64_LPI_BASE;
        *VectorCount = HalpGicLpiCount;
        return TRUE;
    }

    if (HalpGicMsiPresent && HalpGicMsiSpiCount)
    {
        *BaseVector = HalpGicMsiSpiBase;
        *VectorCount = HalpGicMsiSpiCount;
        return TRUE;
    }

    return FALSE;
}

BOOLEAN
NTAPI
HalQueryPciMsiSupport(
    _In_ ULONG Segment,
    _In_ UCHAR Bus,
    _Out_opt_ PBOOLEAN Supported,
    _Out_opt_ PULONG OscStatusFlags,
    _Out_opt_ PULONG OscControlGranted,
    _Out_opt_ PUSHORT EffectiveSegment,
    _Out_opt_ PULONG OscMaskedControls)
{
    BOOLEAN MsiSupported = (HalpGicItsPresent && !HalpGicItsInitFailed) || HalpGicMsiPresent || HalpArm64MsiDoorbell;

    UNREFERENCED_PARAMETER(Bus);

    if (Supported) *Supported = MsiSupported;
    if (OscStatusFlags) *OscStatusFlags = 0;
    if (OscControlGranted) *OscControlGranted = 0;
    if (OscMaskedControls) *OscMaskedControls = 0;

    /*
     * If the caller passed segment 0 but the ACPI root bridge is on a
     * different segment, correct it.  This fixes the case where fdo.c
     * hardcodes BusSegment=0 but the firmware reports _SEG=1.
     */
    if (EffectiveSegment)
    {
        USHORT EffSeg = (USHORT)Segment;
        if (Segment == 0)
        {
            PHALP_ARM64_PCI_ROOT_BRIDGE Root;
            Root = HalpArm64FindPciRootBridge(0, Bus);
            if (!Root)
            {
                /* Try finding any root bridge that covers this bus */
                ULONG Index;
                for (Index = 0; Index < HalpArm64PciRootBridgeCount; Index++)
                {
                    PHALP_ARM64_PCI_ROOT_BRIDGE Candidate = &HalpArm64PciRootBridges[Index];
                    if (Candidate->Present &&
                        Bus >= Candidate->BusStart &&
                        Bus <= Candidate->BusEnd)
                    {
                        EffSeg = Candidate->Segment;
                        break;
                    }
                }
            }
            else
            {
                EffSeg = Root->Segment;
            }
        }
        *EffectiveSegment = EffSeg;
    }

    return MsiSupported;
}

static __inline PVOID HalpPhysToKseg0(ULONGLONG Physical)
{
    if (Physical == 0)
        return NULL;

    if (Physical >= HAL_ARM64_SYSTEM_RANGE_BASE)
        return (PVOID)(ULONG_PTR)Physical;

    if (HalpUseIdentityMapping)
        return (PVOID)(ULONG_PTR)Physical;

    return HalpPhysicalAlias(Physical);
}

PVOID
NTAPI
HalpMapPhysicalMemory64(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ PFN_COUNT PageCount)
{
    ULONG_PTR Offset;
    PHYSICAL_ADDRESS Base;
    PVOID Mapping;

    if ((PhysicalAddress.QuadPart == 0) || (PageCount == 0))
        return NULL;

    if (HalpUseIdentityMapping)
        return HalpPhysToKseg0(PhysicalAddress.QuadPart);

    Offset = (ULONG_PTR)(PhysicalAddress.QuadPart & (PAGE_SIZE - 1));
    Base.QuadPart = PhysicalAddress.QuadPart & ~((ULONGLONG)PAGE_SIZE - 1);

    Mapping = MmMapIoSpace(Base, PageCount << PAGE_SHIFT, MmNonCached);
    if (!Mapping)
        return NULL;

    return (PVOID)((PUCHAR)Mapping + Offset);
}

VOID
NTAPI
HalpUnmapVirtualAddress(
    _In_ PVOID VirtualAddress,
    _In_ PFN_COUNT NumberPages)
{
    PVOID Base;

    if (!VirtualAddress || NumberPages == 0)
        return;

    if (HalpUseIdentityMapping)
        return;

    Base = (PVOID)((ULONG_PTR)VirtualAddress & ~(PAGE_SIZE - 1));
    MmUnmapIoSpace(Base, NumberPages << PAGE_SHIFT);
}

volatile ULONG *HalpMmio(ULONG_PTR Base, ULONG Offset)
{
    /*
     * Convert physical address to the appropriate virtual address based on
     * the current mapping mode.
     *
     * During early boot (HalpUseIdentityMapping == TRUE):
     *   - Use the physical address directly because the kernel's TTBR0
     *     identity mapping maps PA == VA for low addresses.
     *   - This is critical for MMIO regions above 4GB (like GICR) that
     *     are only mapped in TTBR0's identity page tables.
     *
     * After boot (HalpUseIdentityMapping == FALSE), physical MMIO uses the
     * private ARM64 physical alias. The public FFFF8000... system range is
     * reserved for NT-visible kernel VA contracts and is not a direct map.
     */
    ULONG_PTR Va = Base;

    /* Don't modify addresses that are already in high VA space */
    if (Va >= HAL_ARM64_SYSTEM_RANGE_BASE)
        return (volatile ULONG *)(Va + Offset);

    /* During early boot, use identity mapping (PA == VA) via TTBR0 */
    if (HalpUseIdentityMapping)
        return (volatile ULONG *)(Va + Offset);

    /* After boot, convert to the private physical alias via TTBR1 */
    Va = (ULONG_PTR)HalpPhysicalAlias(Va);
    return (volatile ULONG *)(Va + Offset);
}

ULONGLONG HalpMmioRead64(ULONG_PTR Base, ULONG Offset)
{
    volatile ULONGLONG *Ptr = (volatile ULONGLONG *)HalpMmio(Base, Offset);
    return *Ptr;
}

VOID HalpMmioWrite64(ULONG_PTR Base, ULONG Offset, ULONGLONG Value)
{
    volatile ULONGLONG *Ptr = (volatile ULONGLONG *)HalpMmio(Base, Offset);
    *Ptr = Value;
}

static
BOOLEAN
HalpMapRuntimeMmioWindow(
    _Inout_ PULONGLONG BaseAddress,
    _In_ SIZE_T Length,
    _In_ PCSTR Name)
{
    PHYSICAL_ADDRESS Pa;
    PVOID MappedVa;
    ULONGLONG Physical;

    if (!BaseAddress || *BaseAddress == 0)
        return TRUE;

    if (*BaseAddress >= HAL_ARM64_SYSTEM_RANGE_BASE)
        return TRUE;

    Physical = *BaseAddress;
    Pa.QuadPart = Physical;
    MappedVa = MmMapIoSpace(Pa, Length, MmNonCached);
    if (!MappedVa)
    {
        DPRINT1("[arm64][HAL] Phase1: MmMapIoSpace failed for %s PA=0x%llx len=0x%llx\n",
                Name ? Name : "MMIO",
                Physical,
                (ULONGLONG)Length);
        return FALSE;
    }

    *BaseAddress = (ULONGLONG)(ULONG_PTR)MappedVa;
    return TRUE;
}

static
BOOLEAN
HalpMapGicv2RuntimeMmioWindows(VOID)
{
    /*
     * Runtime GICv2 paths (ACK/EOI/PMR/enable) still use MMIO.
     * Map their frames explicitly before disabling identity mapping.
     */
    if (!HalpMapRuntimeMmioWindow(&HalpGicdBase, PAGE_SIZE, "GICD"))
        return FALSE;

    if (!HalpMapRuntimeMmioWindow(&HalpGiccBase, PAGE_SIZE, "GICC"))
        return FALSE;

    return TRUE;
}

static
VOID
HalpRewriteGicrCpuBases(
    _In_ ULONGLONG OldBase,
    _In_ ULONGLONG NewBase,
    _In_ SIZE_T Length)
{
    ULONGLONG End;

    if ((OldBase == 0) || (NewBase == OldBase) || (Length == 0))
        return;

    End = OldBase + Length;
    for (ULONG Cpu = 0; Cpu < RTL_NUMBER_OF(HalpGicrCpuBase); ++Cpu)
    {
        ULONG_PTR Base = HalpGicrCpuBase[Cpu];

        if (((ULONGLONG)Base >= OldBase) && ((ULONGLONG)Base < End))
            HalpGicrCpuBase[Cpu] = (ULONG_PTR)(NewBase + ((ULONGLONG)Base - OldBase));
    }
}

static
BOOLEAN
HalpMapGicv3RuntimeMmioWindows(VOID)
{
    ULONGLONG OldGicrBase;
    SIZE_T GicrLength;

    if (!HalpMapRuntimeMmioWindow(&HalpGicdBase, HAL_ARM64_GICD_MAP_LENGTH, "GICD"))
        return FALSE;

    OldGicrBase = HalpGicrRegionBase;
    GicrLength = (SIZE_T)HalpGicrRegionLength;
    if (GicrLength == 0)
        GicrLength = HAL_ARM64_GICR_FRAME_LENGTH * MAXIMUM_PROCESSORS;

    if (HalpGicRedistRegionCount != 0 &&
        !HalpArm64MapRedistRegions())
    {
        return FALSE;
    }

    if (HalpGicrRegionBase &&
        HalpGicrRegionBase < HAL_ARM64_SYSTEM_RANGE_BASE &&
        !HalpMapRuntimeMmioWindow(&HalpGicrRegionBase, GicrLength, "GICR"))
    {
        return FALSE;
    }

    HalpRewriteGicrCpuBases(OldGicrBase, HalpGicrRegionBase, GicrLength);

    for (ULONG Cpu = 0; Cpu < RTL_NUMBER_OF(HalpGicrCpuBase); ++Cpu)
    {
        ULONGLONG CpuBase = HalpGicrCpuBase[Cpu];

        if ((CpuBase == 0) || (CpuBase >= HAL_ARM64_SYSTEM_RANGE_BASE))
            continue;

        if (!HalpMapRuntimeMmioWindow(&CpuBase,
                                      HAL_ARM64_GICR_FRAME_LENGTH,
                                      "GICR-CPU"))
        {
            return FALSE;
        }

        HalpGicrCpuBase[Cpu] = (ULONG_PTR)CpuBase;
    }

    if (HalpGicItsPresent && HalpGicItsBase)
    {
        ULONGLONG ItsBase = HalpGicItsBase;

        if (!HalpMapRuntimeMmioWindow(&ItsBase, HAL_ARM64_ITS_MAP_LENGTH, "GITS"))
            return FALSE;

        /*
         * Record the MmMapIoSpace VA as the ITS register base (not a phys-alias);
         * it is the only valid mapping once the identity map is torn down.
         */
        for (ULONG Index = 0; Index < HalpGicItsNodeCount; ++Index)
        {
            if (HalpGicItsNodes[Index].PhysicalBase.QuadPart == HalpGicItsBase)
                HalpGicItsNodes[Index].VirtualBase = (ULONG_PTR)ItsBase;
        }
    }

    return TRUE;
}

/*
 * Per-CPU active interrupt ID tracking (stored as intid + 1).
 * Value 0 = no active interrupt, 1 = INTID 0 (SGI IPI), 2 = INTID 1, etc.
 * This offset-by-one encoding avoids the sentinel conflict where INTID 0
 * (a valid SGI used for IPI) would be indistinguishable from "no interrupt".
 */
#define HAL_ARM64_ACTIVE_INTID_STACK_DEPTH 16

static ULONG HalpArm64ActiveIntIdStack[MAXIMUM_PROCESSORS][HAL_ARM64_ACTIVE_INTID_STACK_DEPTH];
static UCHAR HalpArm64ActiveIntIdDepth[MAXIMUM_PROCESSORS];

static
VOID
HalpArm64SetPmrExact(
    _In_ KIRQL Irql);

#define HAL_ARM64_DEFERRED_INT_SLOTS 8

static ULONG HalpArm64DeferredIntId[MAXIMUM_PROCESSORS][HAL_ARM64_DEFERRED_INT_SLOTS];
static UCHAR HalpArm64DeferredIrql[MAXIMUM_PROCESSORS][HAL_ARM64_DEFERRED_INT_SLOTS];
static volatile UCHAR HalpArm64DeferredCount[MAXIMUM_PROCESSORS];

typedef struct _HALP_ARM64_INTERRUPT_STATE
{
    BOOLEAN Enabled;
    BOOLEAN EdgeTriggered;
    ULONG Deferred;
    KAFFINITY Processors;
} HALP_ARM64_INTERRUPT_STATE, *PHALP_ARM64_INTERRUPT_STATE;

static HALP_ARM64_INTERRUPT_STATE HalpArm64PpiState[MAXIMUM_PROCESSORS][16];
static HALP_ARM64_INTERRUPT_STATE HalpArm64SpiState[HAL_ARM64_CONTROLLER_INTID_MAX - 32];
static volatile LONG HalpArm64InterruptStateLock;

static
ULONG64
HalpArm64LockInterruptState(VOID)
{
    ULONG64 Daif;

    /* IRQL lowering also takes this lock; mask IRQs without changing IRQL. */
    Daif = ARM64_READ_SYSREG(DAIF);
    ARM64_DAIFSET(3);
    while (InterlockedCompareExchange(&HalpArm64InterruptStateLock, 1, 0) != 0)
        YieldProcessor();
    return Daif;
}

static
VOID
HalpArm64UnlockInterruptState(_In_ ULONG64 Daif)
{
    InterlockedExchange(&HalpArm64InterruptStateLock, 0);
    ARM64_WRITE_SYSREG(DAIF, Daif);
}

static
PHALP_ARM64_INTERRUPT_STATE
HalpArm64GetInterruptState(_In_ ULONG Cpu, _In_ ULONG IntId)
{
    ASSERT(Cpu < MAXIMUM_PROCESSORS);
    ASSERT(IntId >= 16 && IntId < HalpArm64DeviceIntIdLimit());
    return IntId < 32 ? &HalpArm64PpiState[Cpu][IntId - 16] :
                        &HalpArm64SpiState[IntId - 32];
}

// LPIs (MSIs) dropped by the lazy-IRQL deferral path; re-pended via ITS INT once IRQL falls to <= DISPATCH.
#define HAL_ARM64_DROPPED_LPI_SLOTS 32
static ULONG HalpArm64DroppedLpi[MAXIMUM_PROCESSORS][HAL_ARM64_DROPPED_LPI_SLOTS];
static ULONG HalpArm64DroppedLpiCount[MAXIMUM_PROCESSORS];
static BOOLEAN HalpArm64LpiFlushing[MAXIMUM_PROCESSORS];

static
BOOLEAN
HalpArm64DeferInterrupt(
    _In_ ULONG Cpu,
    _In_ ULONG IntId,
    _In_ KIRQL Irql)
{
    ULONG Slot;
    ULONG64 Daif = HalpArm64LockInterruptState();
    PHALP_ARM64_INTERRUPT_STATE State = HalpArm64GetInterruptState(Cpu, IntId);
    BOOLEAN EdgeTriggered = State->EdgeTriggered;

    if (!State->Enabled)
    {
        HalpGicDisableInterrupt(IntId);
        HalpArm64UnlockInterruptState(Daif);
        return EdgeTriggered;
    }

    for (Slot = 0; Slot < HAL_ARM64_DEFERRED_INT_SLOTS; Slot++)
    {
        if (HalpArm64DeferredIntId[Cpu][Slot] == (IntId + 1))
        {
            HalpArm64UnlockInterruptState(Daif);
            return EdgeTriggered;
        }
    }

    for (Slot = 0; Slot < HAL_ARM64_DEFERRED_INT_SLOTS; Slot++)
    {
        if (HalpArm64DeferredIntId[Cpu][Slot] == 0)
        {
            HalpArm64DeferredIntId[Cpu][Slot] = IntId + 1;
            HalpArm64DeferredIrql[Cpu][Slot] = (UCHAR)Irql;
            HalpArm64DeferredCount[Cpu]++;
            State->Deferred++;
            HalpGicDisableInterrupt(IntId);
            HalpArm64UnlockInterruptState(Daif);
            return EdgeTriggered;
        }
    }

    HalpArm64SetPmrExact(KeGetCurrentIrql());
    HalpArm64UnlockInterruptState(Daif);
    DPRINT1("Deferred interrupt table overflow on CPU %lu for INTID %lu at IRQL %u\n",
            Cpu,
            IntId,
            Irql);
    return EdgeTriggered;
}

static
VOID
HalpArm64UndeferInterrupts(
    _In_ ULONG Cpu,
    _In_ KIRQL Irql)
{
    ULONG Slot;
    ULONG64 Daif = HalpArm64LockInterruptState();

    for (Slot = 0; Slot < HAL_ARM64_DEFERRED_INT_SLOTS; Slot++)
    {
        if ((HalpArm64DeferredIntId[Cpu][Slot] != 0) &&
            (HalpArm64DeferredIrql[Cpu][Slot] > Irql))
        {
            ULONG IntId = HalpArm64DeferredIntId[Cpu][Slot] - 1;
            PHALP_ARM64_INTERRUPT_STATE State = HalpArm64GetInterruptState(Cpu, IntId);

            HalpArm64DeferredIntId[Cpu][Slot] = 0;
            HalpArm64DeferredCount[Cpu]--;
            ASSERT(State->Deferred != 0);
            State->Deferred--;
            if (State->Enabled && State->Deferred == 0)
                HalpGicEnableInterrupt(IntId);
        }
    }
    HalpArm64UnlockInterruptState(Daif);
}

static
VOID
HalpArm64DisableInterrupt(_In_ ULONG IntId)
{
    ULONG Cpu, FirstCpu, LastCpu, Slot;
    ULONG64 Daif = HalpArm64LockInterruptState();
    PHALP_ARM64_INTERRUPT_STATE State;

    Cpu = KeGetCurrentProcessorNumber();
    State = HalpArm64GetInterruptState(Cpu, IntId);
    State->Enabled = FALSE;
    if (State->Deferred != 0)
    {
        FirstCpu = IntId < 32 ? Cpu : 0;
        LastCpu = IntId < 32 ? Cpu + 1 : MAXIMUM_PROCESSORS;
        for (Cpu = FirstCpu; Cpu < LastCpu; Cpu++)
        {
            for (Slot = 0; Slot < HAL_ARM64_DEFERRED_INT_SLOTS; Slot++)
            {
                if (HalpArm64DeferredIntId[Cpu][Slot] == IntId + 1)
                {
                    HalpArm64DeferredIntId[Cpu][Slot] = 0;
                    HalpArm64DeferredCount[Cpu]--;
                    State->Deferred--;
                }
            }
        }
        ASSERT(State->Deferred == 0);
    }
    HalpGicDisableInterrupt(IntId);
    HalpArm64UnlockInterruptState(Daif);
}

// Record an LPI dropped by the deferral path. Called at DIRQL with IRQ masked; dedup keeps the small per-CPU list bounded.
static VOID
HalpArm64QueueDroppedLpi(
    _In_ ULONG Cpu,
    _In_ ULONG Lpi)
{
    ULONG Count;
    ULONG i;

    if (Cpu >= MAXIMUM_PROCESSORS)
        return;
    Count = HalpArm64DroppedLpiCount[Cpu];
    for (i = 0; i < Count; i++)
        if (HalpArm64DroppedLpi[Cpu][i] == Lpi)
            return;
    if (Count >= HAL_ARM64_DROPPED_LPI_SLOTS)
    {
        DPRINT1("[arm64][GIC] Dropped-LPI list overflow on CPU %lu, LPI %lu lost\n", Cpu, Lpi);
        return;
    }
    HalpArm64DroppedLpi[Cpu][Count] = Lpi;
    HalpArm64DroppedLpiCount[Cpu] = Count + 1;
}

// Re-pend dropped LPIs once IRQL has fallen to <= DISPATCH, where the ITS CmdLock is safe. Guarded against KeAcquireSpinLock-driven re-entry.
static VOID
HalpArm64FlushDroppedLpis(
    _In_ ULONG Cpu)
{
    if (Cpu >= MAXIMUM_PROCESSORS || HalpArm64LpiFlushing[Cpu])
        return;
    HalpArm64LpiFlushing[Cpu] = TRUE;
    for (;;)
    {
        ULONG Lpi = 0;
        ULONG64 Daif;

        Daif = ARM64_READ_SYSREG(DAIF);
        ARM64_DAIFSET(3);
        if (HalpArm64DroppedLpiCount[Cpu] != 0)
        {
            ULONG Slot = HalpArm64DroppedLpiCount[Cpu] - 1;
            Lpi = HalpArm64DroppedLpi[Cpu][Slot];
            HalpArm64DroppedLpiCount[Cpu] = Slot;
        }
        ARM64_WRITE_SYSREG(DAIF, Daif);
        if (Lpi == 0)
            break;
        HalpGicItsRependLpi(Lpi);
    }
    HalpArm64LpiFlushing[Cpu] = FALSE;
}

static BOOLEAN HalpLoggedGicOnce = FALSE; /* One-time post-KD log */
BOOLEAN HalpGicv2ForceGroup0 = FALSE; /* HVF quirk mode for legacy GIC */
BOOLEAN HalpGicv2GroupModeLocked = FALSE; /* Explicit boot option override */

/*
 * ============================================================================
 * Dynamic IRQ Affinity Routing HAL API
 * ============================================================================
 *
 * These functions provide the Windows HAL API for dynamic IRQ affinity routing,
 * required for Windows 11 ARM64 GIC compatibility.
 *
 * Key functions:
 * - HalpSetInterruptAffinity: Set affinity for a specific interrupt
 * - HalpGetInterruptAffinity: Get current affinity for an interrupt
 * - HalpMigrateInterruptsFromCpu: Migrate all interrupts away from a CPU
 *
 * The underlying implementation uses GICD_IROUTER for GICv3 SPIs.
 */

VOID
HalpGicv3SendSgi(
    _In_ KAFFINITY TargetSet,
    _In_ ULONG SgiId);

LONG
HalpPsciCall(
    _In_ ULONGLONG FunctionId,
    _In_ ULONGLONG Arg0,
    _In_ ULONGLONG Arg1,
    _In_ ULONGLONG Arg2)
{
    /*
     * Check HalpArm64PsciInfo.UseHvc to determine whether to use HVC or SMC.
     * HVC is used when running under a hypervisor (EL2), SMC for secure monitor (EL3).
     */
    if (HalpArm64PsciInfo.UseHvc)
    {
        return HalpPsciCallHvc(FunctionId, Arg0, Arg1, Arg2);
    }
    else
    {
        return HalpPsciCallSmc(FunctionId, Arg0, Arg1, Arg2);
    }
}

#define HALP_PSCI_VERSION                 0x84000000ULL
#define HALP_PSCI_FEATURES                0x8400000AULL
#define HALP_SMCCC_VERSION                0x80000000ULL
#define HALP_SMCCC_ARCH_FEATURES          0x80000001ULL
#define HALP_SMCCC_ARCH_WORKAROUND_1      0x80008000ULL
#define HALP_SMCCC_ARCH_WORKAROUND_3      0x80003FFFULL

static
BOOLEAN
HalpQuerySmcccArchWorkaround(
    _In_ ULONGLONG FunctionId)
{
    LONG Status;

    if (!HalpArm64PsciInfo.Present)
        return FALSE;
    if (HalpPsciCall(HALP_PSCI_VERSION, 0, 0, 0) < 0x10000)
        return FALSE;
    if (HalpPsciCall(HALP_PSCI_FEATURES, HALP_SMCCC_VERSION, 0, 0) != PSCI_SUCCESS)
        return FALSE;
    if (HalpPsciCall(HALP_SMCCC_VERSION, 0, 0, 0) < 0x10001)
        return FALSE;
    Status = HalpPsciCall(HALP_SMCCC_ARCH_FEATURES, FunctionId, 0, 0);
    return Status == 0 || Status == 1;
}

BOOLEAN
NTAPI
HalArm64QueryBranchPredictorWorkaround(VOID)
{
    return HalpQuerySmcccArchWorkaround(HALP_SMCCC_ARCH_WORKAROUND_1);
}

BOOLEAN
NTAPI
HalArm64QueryBranchHistoryWorkaround(
    _Out_ PBOOLEAN UseHvc)
{
    *UseHvc = HalpArm64PsciInfo.UseHvc;
    return HalpQuerySmcccArchWorkaround(HALP_SMCCC_ARCH_WORKAROUND_3);
}

VOID
NTAPI
HalArm64InvokeBranchPredictorWorkaround(VOID)
{
    ASSERT(HalpArm64PsciInfo.Present);
    (VOID)HalpPsciCall(HALP_SMCCC_ARCH_WORKAROUND_1, 0, 0, 0);
}

/*
 * PSCI SYSTEM_RESET - reset the entire system.
 * This function does not return on success.
 */
static VOID
HalpPsciSystemReset(VOID)
{
    DPRINT1("[arm64][HAL] PSCI SYSTEM_RESET %s\n",
            HalpArm64PsciInfo.UseHvc ? "HVC" : "SMC");

    /* Ensure all writes are visible before reset */
    ARM64_DSB(SY);
    ARM64_ISB();

    HalpPsciCall(PSCI_FN_SYSTEM_RESET, 0, 0, 0);

    /* Should not reach here */
    ARM64_DSB(SY);
    ARM64_WFI();
    for (;;)
    {
        ARM64_WFI();
    }
}

/*
 * PSCI SYSTEM_OFF - power down the entire system.
 * This function does not return on success.
 */
static VOID
HalpPsciSystemOff(VOID)
{
    DPRINT1("[arm64][HAL] PSCI SYSTEM_OFF %s\n",
            HalpArm64PsciInfo.UseHvc ? "HVC" : "SMC");

    /* Ensure all writes are visible before power off */
    ARM64_DSB(SY);
    ARM64_ISB();

    HalpPsciCall(PSCI_FN_SYSTEM_OFF, 0, 0, 0);

    /* Should not reach here */
    ARM64_DSB(SY);
    ARM64_WFI();
    for (;;)
    {
        ARM64_WFI();
    }
}

/* HALDISPATCH HalGetDmaAdapter factory; wired up in HalInitSystem (see below). */
static PDMA_ADAPTER NTAPI
HalpArm64GetDmaAdapter(
    _In_ PVOID Context,
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _Out_ PULONG NumberOfMapRegisters);

static
NTSTATUS
NTAPI
HalpArm64QueryAuxiliaryCounterFrequency(
    _Out_opt_ PULONG64 AuxiliaryCounterFrequency)
{
    if (AuxiliaryCounterFrequency != NULL)
        *AuxiliaryCounterFrequency = HalpReadCntfrq();
    return STATUS_SUCCESS;
}

/* The performance counter is the architectural counter itself, so both sides of a conversion are the same count */
static
NTSTATUS
NTAPI
HalpArm64ConvertCounter(
    _In_ ULONG64 Value,
    _Out_ PULONG64 Converted,
    _Out_opt_ PULONG64 ConversionError)
{
    if (ConversionError != NULL)
        *ConversionError = 0;
    if (Value == 0)
    {
        *Converted = 0;
        return STATUS_INVALID_PARAMETER;
    }
    *Converted = Value;
    return STATUS_SUCCESS;
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
HalInitSystem(
    _In_ ULONG BootPhase,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    if (KeGetCurrentProcessorNumber() != 0)
    {
        return TRUE;
    }
    HalpSecondaryInitializeDispatch();
    HalTimerQueryAuxiliaryCounterFrequency = HalpArm64QueryAuxiliaryCounterFrequency;
    HalTimerConvertPerformanceCounterToAuxiliaryCounter = HalpArm64ConvertCounter;
    HalTimerConvertAuxiliaryCounterToPerformanceCounter = HalpArm64ConvertCounter;

    if (BootPhase != 0)
    {
        KIRQL SwitchIrql;

        /*
         * CRITICAL: Transition from identity-mapped PA to proper kernel VA
         * for all GIC MMIO accesses.
         *
         * By Phase 1, the kernel MM has completed initialization and the TTBR0
         * identity mapping (PA == VA) that was used during early boot may have
         * been torn down.  Any MMIO access through HalpMmio() that still uses
         * the identity-mapping path will fault.
         *
         * For GICv2, timer PPI interrupts are already firing at 100Hz.  The
         * interrupt handler calls HalpGicv2AcknowledgeInterrupt() which reads
         * GICC_IAR via HalpMmio().  If we do not remap GICC/GICD BEFORE the
         * identity mapping becomes invalid, interrupt handling will data-abort.
         *
         * Strategy:
         *   1. Map GIC MMIO frames via MmMapIoSpace() (for GICv2).
         *      MmMapIoSpace() overwrites HalpGicdBase/HalpGiccBase with
         *      kernel-VA values.  HalpMmio() handles high-VA addresses
         *      correctly even while HalpUseIdentityMapping is still TRUE,
         *      because it checks (Va >= KSEG0_BASE) first.  This makes the
         *      swap safe against concurrent interrupts.
         *   2. Raise to HIGH_LEVEL (masks all interrupts via DAIF.I).
         *   3. Set HalpUseIdentityMapping = FALSE atomically.
         *   4. Full barrier (DSB SY + ISB).
         *   5. Lower IRQL.
         *
         * For GICv3, the CPU interface uses system registers (no MMIO).
         */
        BOOLEAN MmioRemapped;

        if (HalpArm64InterruptController)
        {
            MmioRemapped = HalpArm64InterruptController->Phase1MapRuntimeMmio();
            if (!MmioRemapped)
            {
                DPRINT1("[arm64][HAL] Phase1: MmMapIoSpace failed for external "
                        "irqchip MMIO; keeping identity mapping enabled\n");
            }
        }
        else if (HalpGicUseSysRegs)
        {
            MmioRemapped = HalpMapGicv3RuntimeMmioWindows();
            if (!MmioRemapped)
            {
                DPRINT1("[arm64][HAL] Phase1: MmMapIoSpace failed for GICv3 MMIO; "
                        "keeping identity mapping enabled\n");
            }
        }
        else
        {
            MmioRemapped = HalpMapGicv2RuntimeMmioWindows();
            if (!MmioRemapped)
            {
                DPRINT1("[arm64][HAL] Phase1: MmMapIoSpace failed for GICv2 MMIO; "
                        "keeping identity mapping enabled\n");
            }
        }

        /*
         * Only tear down the identity mapping once the GIC MMIO windows have been
         * successfully remapped to kernel VAs. If the remap failed, leaving the
         * identity mapping enabled keeps HalpMmio() functional via the TTBR0
         * PA==VA path; clearing it would data-abort on the next GIC access. We
         * bugcheck because the system register / GICC interface cannot operate
         * correctly without valid GIC MMIO after the identity mapping is gone.
         */
        if (MmioRemapped && !HalpArm64TimerPhase1MapRuntimeMmio())
        {
            DPRINT1("[arm64][HAL] Phase1: MmMapIoSpace failed for timer MMIO; "
                    "keeping identity mapping enabled\n");
            MmioRemapped = FALSE;
        }

        if (!MmioRemapped)
        {
            KeBugCheckEx(HAL_INITIALIZATION_FAILED, 0, 0, 0, 0);
        }

        /* Disable identity mapping for BOTH GICv2 and GICv3 */
        SwitchIrql = KfRaiseIrql(HIGH_LEVEL);
        HalpUseIdentityMapping = FALSE;
        ARM64_DSB(SY);
        ARM64_ISB();
        KfLowerIrql(SwitchIrql);

        if (!HalpLoggedGicOnce)
        {
            HalpLoggedGicOnce = TRUE;

            /*
             * For GICv3, enable Group 1 delivery after phase 0 has finished.
             *
             * For GICv2: GICC_CTLR was already enabled in Phase 0 with the
             * appropriate group configuration.  No additional work needed.
             */
            if (HalpGicUseSysRegs)
            {
                KIRQL OldIrql;

                OldIrql = KfRaiseIrql(HIGH_LEVEL);
                HalpWriteIccIgrpen1(1); /* Enable Group1 interrupt delivery */
                ARM64_DSB(SY);
                ARM64_ISB();
                KfLowerIrql(OldIrql);
            }
        }

        /*
         * NOTE: GIC ITS initialization is intentionally NOT done here in Phase 1.
         * While Phase 1 runs at PASSIVE_LEVEL (ideal for memory allocations),
         * enabling LPIs on the redistributor (GICR_CTLR.EnableLPIs) during early
         * boot causes the timer interrupt (PPI 27) to stop firing on QEMU HVF,
         * leading to a system hang. ITS initialization is deferred to
         * HalGetMsiVectorRange() with an IRQL guard to prevent crashes when
         * called at elevated IRQL during PnP resource assignment.
         */

        HalpArm64CaptureDeviceTree(LoaderBlock);
        HalpArm64Phase1PlatformInit();

        return TRUE;
    }

    /* The kernel enables PMR-backed IRQL transitions after HAL phase 1. */

    KeInitializeSpinLock(&HalpPCIConfigLock);
    KeInitializeSpinLock(&HalpGicItsLock);
    HalpInitializeEfiRuntime(LoaderBlock);
    Status = HalpSetupAcpiPhase0(LoaderBlock);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[arm64][HAL] ACPI phase0 init failed: 0x%08lx\n", Status);
    }
    HalpAcpiMcfgFromDeviceTree(LoaderBlock);
    HalpGicCompleteMsiFrame();

    /*
     * Run the platform-extension probes (halext.c).  Normally already done
     * from the GIC interface selection in HalInitializeProcessor(0); this
     * is a safety net for paths that reach Phase 0 without it.
     */
    HalpArm64ProbePlatforms(LoaderBlock);
    /*
     * CRITICAL IRQL MANAGEMENT FOR GIC INITIALIZATION:
     *
     * We must raise IRQL to HIGH_LEVEL before enabling the GIC CPU interface
     * to prevent interrupts from firing during initialization. Here's why:
     *
     * 1. At PASSIVE_LEVEL, ARM64 IRQ is unmasked (see irql.c line 118)
     * 2. When we enable the GIC CPU interface below (line ~1248), interrupts
     *    become deliverable to the CPU immediately
     * 3. If an SGI or other interrupt fires during HalInitSystem, it would
     *    raise IRQL to interrupt level (≥DISPATCH_LEVEL) in HalBeginSystemInterrupt
     * 4. This causes IRQL violations when interrupt handlers call functions
     *    that require IRQL ≤ DISPATCH_LEVEL (like ExQueueWorkItem → KeInsertQueue)
     *
     * By raising to HIGH_LEVEL, we mask all interrupts at the CPU level via DAIF,
     * preventing any interrupt delivery until the kernel is ready and lowers IRQL.
     *
     * The kernel will lower IRQL to DISPATCH_LEVEL during scheduler initialization,
     * at which point interrupts can safely be processed.
     */
    OldIrql = KfRaiseIrql(HIGH_LEVEL);

    /* Initialize the GIC under the phase-0 identity mapping (see gic_init.c). */
    if (HalpArm64InterruptController)
        HalpArm64InterruptController->Phase0Initialize(LoaderBlock);
    else
        HalpInitGic(LoaderBlock);

    /*
     * Keep Group 1 IRQ delivery masked until phase 1: HalpInitGicv3CpuInterface()
     * enables ICC_IGRPEN1_EL1, so re-disable it here for the sysreg path.
     */
    if (HalpGicUseSysRegs)
    {
        HalpWriteIccIgrpen1(0);
    }

    KeSetTimeIncrement(156250, 5000);

    /*
     * Set up HAL dispatch table callbacks.
     *
     * HalInitPnpDriver is called by IoInitSystem() to initialize the
     * "HAL Root Bus Driver". This driver creates the ACPI device node
     * that the ACPI.sys driver attaches to, enabling PnP enumeration.
     *
     * Without this callback, drivers load but never receive AddDevice()
     * or IRP_MN_START_DEVICE requests, so ACPI/PCI enumeration never happens.
     */
    HalInitPnpDriver = HaliInitPnpDriver;
    HalQuerySystemInformation = HaliQuerySystemInformation;
    HalSetSystemInformation = HaliSetSystemInformation;
    HalGetCachedAcpiTable = HaliGetCachedAcpiTable;

    /*
     * Wire up the DMA-adapter factory. The HALDISPATCH HalGetDmaAdapter entry
     * is left NULL by the kernel HAL stub (halstub.c); halx86 sets it in dma.c
     * but halarm64 never did. Without it, IoGetDmaAdapter's fallback for
     * non-PCI devices (e.g. the Raspberry Pi 5 on-chip SD host, whose parent
     * bus offers no GUID_BUS_INTERFACE_STANDARD) calls through a NULL pointer
     * and bugchecks 0x7E.
     */
    HalGetDmaAdapter = HalpArm64GetDmaAdapter;

    /*
     * CRITICAL: Lower IRQL back to the original level before returning.
     *
     * We raised IRQL to HIGH_LEVEL during GIC initialization to prevent
     * interrupts from firing while we configured the interrupt controller.
     * Now that the GIC is configured, we MUST restore the original IRQL.
     */
    KeLowerIrql(OldIrql);

    /*
     * Reserve the AP startup code, data, and identity-map pages while the
     * loader memory descriptors are still authoritative. Once phase 0 has
     * returned, the memory manager can allocate LoaderFree pages itself, so
     * carving those descriptors from HalStartNextProcessor would create two
     * owners for the same physical pages.
     */
    HalpArm64DiscoverDeviceTreeCpus(LoaderBlock);
    if (!HalpArchPrepareProcessorStart(LoaderBlock))
    {
        DPRINT1("[arm64][HAL] Phase0: failed to reserve AP startup memory\n");
        return FALSE;
    }

    return TRUE;
}

static UCHAR HalpArm64SoftwareSgiSent[MAXIMUM_PROCESSORS];

VOID
FASTCALL
HalRequestSoftwareInterrupt(
    _In_ KIRQL SoftwareInterruptRequested)
{
    PKIPCR Pcr;
    ULONG SgiId;
    ULONG Cpu;
    ULONG64 Daif;

    if ((SoftwareInterruptRequested != APC_LEVEL) && (SoftwareInterruptRequested != DISPATCH_LEVEL))
        return;

    Daif = ARM64_READ_SYSREG(DAIF);
    ARM64_DAIFSET(3);
    Pcr = (PKIPCR)KeGetPcr();

    if (SoftwareInterruptRequested == APC_LEVEL)
    {
        SgiId = HAL_ARM64_SGI_APC;
        if (Pcr != NULL)
            Pcr->ApcInterrupt = 1;
    }
    else
    {
        SgiId = HAL_ARM64_SGI_DPC;
        if (Pcr != NULL)
            Pcr->DispatchInterrupt = 1;
    }

    if ((Pcr == NULL) || (SoftwareInterruptRequested > KeGetCurrentIrql()))
    {
        Cpu = KeGetCurrentProcessorNumber();
        if (Cpu < MAXIMUM_PROCESSORS)
            HalpArm64SoftwareSgiSent[Cpu] |= (UCHAR)(1u << SgiId);
        HalpArm64SendSgiSelf(SgiId);
    }

    ARM64_WRITE_SYSREG(DAIF, Daif);
}

NTSTATUS
NTAPI
HalAdjustResourceList(
    _Inout_ PIO_RESOURCE_REQUIREMENTS_LIST *ResourceList)
{
    UNREFERENCED_PARAMETER(ResourceList);
    UNIMPLEMENTED_STUB();
    return STATUS_NOT_IMPLEMENTED;
}

BOOLEAN
NTAPI
HalAllProcessorsStarted(VOID)
{
    return TRUE;
}

/*
 * HalAllocateAdapterChannel
 *
 * Allocates map registers for DMA operations and calls the driver's
 * execution routine when the registers are available.
 *
 * On ARM64, this function:
 * 1. Allocates a map register base structure
 * 2. Initializes map register entries for scatter/gather tracking
 * 3. Calls the driver's execution routine with the map register base
 */
static PHAL_ARM64_MAP_REGISTER_BASE
HalpArm64AllocateMapRegisterBase(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG NumberOfMapRegisters)
{
    PHAL_ARM64_MAP_REGISTER_BASE MapRegisterBase;
    SIZE_T AllocationSize;

    if (!AdapterObject)
        return NULL;

    if (NumberOfMapRegisters == 0)
        NumberOfMapRegisters = 1;

    if (NumberOfMapRegisters > AdapterObject->MapRegistersPerChannel)
        return NULL;

    AllocationSize = FIELD_OFFSET(HAL_ARM64_MAP_REGISTER_BASE, Registers) +
                     (NumberOfMapRegisters * sizeof(HAL_ARM64_MAP_REGISTER_ENTRY));

    MapRegisterBase = ExAllocatePoolWithTag(NonPagedPool, AllocationSize, TAG_DMA_MAP);
    if (!MapRegisterBase)
        return NULL;

    RtlZeroMemory(MapRegisterBase, AllocationSize);
    MapRegisterBase->Signature = HAL_ARM64_MAP_REG_SIGNATURE;
    MapRegisterBase->NumberOfMapRegisters = NumberOfMapRegisters;
    MapRegisterBase->AdapterObject = AdapterObject;
    return MapRegisterBase;
}

static KSPIN_LOCK HalpCrashDumpRegisterLock;
static PHAL_ARM64_MAP_REGISTER_BASE HalpCrashDumpRegisters[HalDmaCrashDumpRegisterSetMax];

NTSTATUS
NTAPI
HalDmaAllocateCrashDumpRegistersEx(
    _In_ PADAPTER_OBJECT Adapter,
    _In_ ULONG NumberOfMapRegisters,
    _In_ HAL_DMA_CRASH_DUMP_REGISTER_TYPE Type,
    _Out_ PVOID *MapRegisterBase,
    _Out_ PULONG MapRegistersAvailable)
{
    PHAL_ARM64_MAP_REGISTER_BASE Current, Replaced;
    KIRQL OldIrql;

    if ((ULONG)Type >= HalDmaCrashDumpRegisterSetMax || Adapter == NULL || NumberOfMapRegisters == 0 ||
        NumberOfMapRegisters > Adapter->MapRegistersPerChannel)
    {
        return STATUS_INVALID_PARAMETER;
    }

    KeAcquireSpinLock(&HalpCrashDumpRegisterLock, &OldIrql);
    Current = HalpCrashDumpRegisters[Type];
    if (Current != NULL && Current->AdapterObject == Adapter && Current->NumberOfMapRegisters >= NumberOfMapRegisters)
    {
        KeReleaseSpinLock(&HalpCrashDumpRegisterLock, OldIrql);
        *MapRegisterBase = Current;
        *MapRegistersAvailable = NumberOfMapRegisters;
        return STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&HalpCrashDumpRegisterLock, OldIrql);

    Current = HalpArm64AllocateMapRegisterBase(Adapter, NumberOfMapRegisters);
    if (Current == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    ASSERT(Current->Signature == HAL_ARM64_MAP_REG_SIGNATURE);

    KeAcquireSpinLock(&HalpCrashDumpRegisterLock, &OldIrql);
    Replaced = HalpCrashDumpRegisters[Type];
    HalpCrashDumpRegisters[Type] = Current;
    KeReleaseSpinLock(&HalpCrashDumpRegisterLock, OldIrql);

    if (Replaced != NULL)
    {
        ASSERT(Replaced->Signature == HAL_ARM64_MAP_REG_SIGNATURE);
        Replaced->Signature = 0;
        ExFreePoolWithTag(Replaced, TAG_DMA_MAP);
    }

    *MapRegisterBase = Current;
    *MapRegistersAvailable = NumberOfMapRegisters;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalDmaFreeCrashDumpRegistersEx(
    _In_ PADAPTER_OBJECT Adapter,
    _In_ HAL_DMA_CRASH_DUMP_REGISTER_TYPE Type)
{
    PHAL_ARM64_MAP_REGISTER_BASE Freed;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Adapter);

    if ((ULONG)Type >= HalDmaCrashDumpRegisterSetMax)
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&HalpCrashDumpRegisterLock, &OldIrql);
    Freed = HalpCrashDumpRegisters[Type];
    HalpCrashDumpRegisters[Type] = NULL;
    KeReleaseSpinLock(&HalpCrashDumpRegisterLock, OldIrql);

    if (Freed != NULL)
    {
        ASSERT(Freed->Signature == HAL_ARM64_MAP_REG_SIGNATURE);
        Freed->Signature = 0;
        ExFreePoolWithTag(Freed, TAG_DMA_MAP);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
HalAllocateAdapterChannel(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Wcb,
    _In_ ULONG NumberOfMapRegisters,
    _In_ PDRIVER_CONTROL ExecutionRoutine)
{
    PHAL_ARM64_MAP_REGISTER_BASE MapRegisterBase;
    IO_ALLOCATION_ACTION Action;
    KIRQL OldIrql;

    if (!AdapterObject || !Wcb || !ExecutionRoutine)
    {
        DPRINT1("[arm64][DMA] HalAllocateAdapterChannel: Invalid parameters\n");
        return STATUS_INVALID_PARAMETER;
    }

    if (NumberOfMapRegisters > AdapterObject->MapRegistersPerChannel)
        return STATUS_INSUFFICIENT_RESOURCES;

    MapRegisterBase = HalpArm64AllocateMapRegisterBase(AdapterObject,
                                                        NumberOfMapRegisters);
    if (!MapRegisterBase)
    {
        DPRINT1("[arm64][DMA] HalAllocateAdapterChannel: Failed to allocate map registers\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /*
     * On ARM64, we don't have a DMA controller to arbitrate, so we can
     * immediately call the execution routine.
     */
    OldIrql = KeGetCurrentIrql();
    if (OldIrql < DISPATCH_LEVEL)
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    Action = ExecutionRoutine(Wcb->DeviceObject,
                              Wcb->CurrentIrp,
                              MapRegisterBase,
                              Wcb->DeviceContext);

    if (OldIrql < DISPATCH_LEVEL)
        KeLowerIrql(OldIrql);

    /* Handle the execution routine's return value */
    switch (Action)
    {
        case DeallocateObject:
            IoFreeMapRegisters(AdapterObject, MapRegisterBase, NumberOfMapRegisters);
            break;

        case DeallocateObjectKeepRegisters:
        case KeepObject:
        default:
            break;
    }

    return STATUS_SUCCESS;
}

static ULONGLONG
HalpArm64GetDmaAddressLimit(
    _In_opt_ PADAPTER_OBJECT AdapterObject)
{
    if (!AdapterObject || AdapterObject->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE || AdapterObject->DmaAddressWidth >= 64)
        return 0;

    return 1ULL << AdapterObject->DmaAddressWidth;
}

static BOOLEAN
HalpArm64TranslateDmaAddress(
    _In_opt_ PADAPTER_OBJECT AdapterObject,
    _In_ PHYSICAL_ADDRESS CpuAddress,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS DeviceAddress)
{
    ULONGLONG CpuEnd;
    ULONGLONG DmaAddressLimit;
    ULONGLONG DeviceEnd;
    ULONGLONG EffectiveLength;
    ULONG Index;

    if (!DeviceAddress)
        return FALSE;

    DeviceAddress->QuadPart = 0;
    EffectiveLength = Length ? Length : 1;
    if (CpuAddress.QuadPart > MAXULONGLONG - (EffectiveLength - 1))
        return FALSE;

    CpuEnd = CpuAddress.QuadPart + EffectiveLength - 1;
    DmaAddressLimit = HalpArm64GetDmaAddressLimit(AdapterObject);

    if (AdapterObject && AdapterObject->Signature == HAL_ARM64_DMA_ADAPTER_SIGNATURE && AdapterObject->DmaWindowCount)
    {
        for (Index = 0; Index < AdapterObject->DmaWindowCount; Index++)
        {
            const HAL_ACPI_DMA_WINDOW *Window = &AdapterObject->DmaWindows[Index];
            ULONGLONG WindowCpuEnd;
            ULONGLONG Offset;

            if (!Window->Length || Window->CpuBase > MAXULONGLONG - (Window->Length - 1))
                continue;

            WindowCpuEnd = Window->CpuBase + Window->Length - 1;
            if (CpuAddress.QuadPart < Window->CpuBase || CpuEnd > WindowCpuEnd)
                continue;

            Offset = CpuAddress.QuadPart - Window->CpuBase;
            if (Window->DeviceBase > MAXULONGLONG - Offset)
                return FALSE;

            DeviceAddress->QuadPart = Window->DeviceBase + Offset;
            if (DeviceAddress->QuadPart > MAXULONGLONG - (EffectiveLength - 1))
                return FALSE;

            DeviceEnd = DeviceAddress->QuadPart + EffectiveLength - 1;
            if (DmaAddressLimit && DeviceEnd >= DmaAddressLimit)
            {
                DeviceAddress->QuadPart = 0;
                return FALSE;
            }

            return TRUE;
        }

        return FALSE;
    }

    *DeviceAddress = CpuAddress;
    DeviceEnd = DeviceAddress->QuadPart + EffectiveLength - 1;
    if (DmaAddressLimit && DeviceEnd >= DmaAddressLimit)
    {
        DeviceAddress->QuadPart = 0;
        return FALSE;
    }

    return TRUE;
}

static PVOID
HalpArm64AllocateDmaMemory(
    _In_opt_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ ULONGLONG MinimumAddress,
    _In_ ULONGLONG MaximumAddress,
    _Out_ PPHYSICAL_ADDRESS CpuAddress,
    _Out_ PPHYSICAL_ADDRESS DeviceAddress)
{
    PHYSICAL_ADDRESS BoundaryAddress;
    PHYSICAL_ADDRESS HighAddress;
    PHYSICAL_ADDRESS LowAddress;
    ULONGLONG DmaAddressLimit;
    PVOID VirtualAddress;
    ULONG Index;

    CpuAddress->QuadPart = 0;
    DeviceAddress->QuadPart = 0;
    BoundaryAddress.QuadPart = 0;
    DmaAddressLimit = HalpArm64GetDmaAddressLimit(AdapterObject);

    if (!Length || MinimumAddress > MaximumAddress)
        return NULL;

    if (AdapterObject && AdapterObject->Signature == HAL_ARM64_DMA_ADAPTER_SIGNATURE && AdapterObject->DmaWindowCount)
    {
        for (Index = 0; Index < AdapterObject->DmaWindowCount; Index++)
        {
            const HAL_ACPI_DMA_WINDOW *Window = &AdapterObject->DmaWindows[Index];
            ULONGLONG DeviceLow, DeviceHigh;

            if (!Window->Length || Length > Window->Length || Window->CpuBase > MAXULONGLONG - (Window->Length - 1))
                continue;
            if (Window->DeviceBase > MAXULONGLONG - (Window->Length - 1))
                continue;

            DeviceLow = max(Window->DeviceBase, MinimumAddress);
            DeviceHigh = min(Window->DeviceBase + Window->Length - 1, MaximumAddress);
            if (DmaAddressLimit)
                DeviceHigh = min(DeviceHigh, DmaAddressLimit - 1);
            if (DeviceLow > DeviceHigh || Length - 1 > DeviceHigh - DeviceLow)
                continue;

            LowAddress.QuadPart = Window->CpuBase + (DeviceLow - Window->DeviceBase);
            HighAddress.QuadPart = Window->CpuBase + (DeviceHigh - Window->DeviceBase);
            VirtualAddress = MmAllocateContiguousMemorySpecifyCache(Length, LowAddress, HighAddress, BoundaryAddress, CacheType);
            if (!VirtualAddress)
                continue;

            *CpuAddress = MmGetPhysicalAddress(VirtualAddress);
            if (HalpArm64TranslateDmaAddress(AdapterObject, *CpuAddress, Length, DeviceAddress))
                return VirtualAddress;

            MmFreeContiguousMemorySpecifyCache(VirtualAddress, Length, CacheType);
        }

        return NULL;
    }

    LowAddress.QuadPart = MinimumAddress;
    HighAddress.QuadPart = DmaAddressLimit ? min(MaximumAddress, DmaAddressLimit - 1) : MaximumAddress;
    if ((ULONGLONG)LowAddress.QuadPart > (ULONGLONG)HighAddress.QuadPart ||
        Length - 1 > (ULONGLONG)HighAddress.QuadPart - (ULONGLONG)LowAddress.QuadPart)
        return NULL;
    VirtualAddress = MmAllocateContiguousMemorySpecifyCache(Length, LowAddress, HighAddress, BoundaryAddress, CacheType);
    if (!VirtualAddress)
        return NULL;

    *CpuAddress = MmGetPhysicalAddress(VirtualAddress);
    if (HalpArm64TranslateDmaAddress(AdapterObject, *CpuAddress, Length, DeviceAddress))
        return VirtualAddress;

    MmFreeContiguousMemorySpecifyCache(VirtualAddress, Length, CacheType);
    CpuAddress->QuadPart = 0;
    return NULL;
}

static
BOOLEAN
HalpArm64DmaCoherent(
    _In_opt_ PADAPTER_OBJECT AdapterObject)
{
    if (AdapterObject && AdapterObject->Signature == HAL_ARM64_DMA_ADAPTER_SIGNATURE && AdapterObject->CoherencyKnown)
        return AdapterObject->Coherent;

    return HalpArm64DmaCoherency.SystemCoherent;
}

BOOLEAN
NTAPI
HalpSetDmaAdapterCoherency(
    _In_ PVOID DmaAdapter,
    _In_ BOOLEAN Coherent)
{
    PADAPTER_OBJECT AdapterObject = DmaAdapter;

    if (!AdapterObject || AdapterObject->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE)
        return FALSE;

    AdapterObject->Coherent = Coherent;
    KeMemoryBarrier();
    AdapterObject->CoherencyKnown = TRUE;
    return TRUE;
}

BOOLEAN
NTAPI
HalpConfigureDmaAdapter(
    _In_ PVOID DmaAdapter,
    _In_reads_(WindowCount) const HAL_ACPI_DMA_WINDOW *Windows,
    _In_ ULONG WindowCount)
{
    PADAPTER_OBJECT AdapterObject = DmaAdapter;
    ULONG Index;

    if (!AdapterObject || AdapterObject->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE)
        return FALSE;
    if (WindowCount > HAL_ACPI_MAX_DMA_WINDOWS || (WindowCount && !Windows))
        return FALSE;

    for (Index = 0; Index < WindowCount; Index++)
    {
        if (!Windows[Index].Length)
            return FALSE;
        if (Windows[Index].CpuBase > MAXULONGLONG - (Windows[Index].Length - 1))
            return FALSE;
        if (Windows[Index].DeviceBase > MAXULONGLONG - (Windows[Index].Length - 1))
            return FALSE;
    }

    RtlZeroMemory(AdapterObject->DmaWindows, sizeof(AdapterObject->DmaWindows));
    if (WindowCount)
        RtlCopyMemory(AdapterObject->DmaWindows, Windows, WindowCount * sizeof(*Windows));
    KeMemoryBarrier();
    AdapterObject->DmaWindowCount = WindowCount;

    for (Index = 0; Index < WindowCount; Index++)
    {
        DPRINT("[arm64][DMA] window %lu device=%I64x cpu=%I64x length=%I64x\n",
                Index,
                Windows[Index].DeviceBase,
                Windows[Index].CpuBase,
                Windows[Index].Length);
    }

    return TRUE;
}

/*
 * HalAllocateCommonBuffer
 *
 * Allocates contiguous, DMA-accessible memory that can be shared between
 * the CPU and a DMA device (a "common buffer").
 *
 * On ARM64, common buffers must be physically contiguous, cache-line aligned,
 * and mapped appropriately based on CacheEnabled and system coherency.
 */
static PVOID
HalpArm64AllocateCommonBufferBounded(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress,
    _In_ BOOLEAN CacheEnabled,
    _In_ ULONGLONG MinimumAddress,
    _In_ ULONGLONG MaximumAddress)
{
    PHYSICAL_ADDRESS CpuAddress;
    MEMORY_CACHING_TYPE CacheType;
    PVOID VirtualAddress;
    PHAL_ARM64_COMMON_BUFFER BufferEntry;
    KIRQL OldIrql;
    ULONG Alignment;

    if (!LogicalAddress)
    {
        DPRINT1("[arm64][DMA] HalAllocateCommonBuffer: NULL LogicalAddress\n");
        return NULL;
    }

    if (Length == 0)
    {
        LogicalAddress->QuadPart = 0;
        return NULL;
    }

    /* Determine alignment based on cache line size */
    Alignment = HalpArm64DmaCoherency.CacheLineSize;
    if (Alignment < HAL_ARM64_DMA_DEFAULT_ALIGNMENT)
        Alignment = HAL_ARM64_DMA_DEFAULT_ALIGNMENT;

    /* Round length up to alignment */
    if (Length > MAXULONG - (Alignment - 1))
    {
        LogicalAddress->QuadPart = 0;
        return NULL;
    }
    Length = (Length + Alignment - 1) & ~(Alignment - 1);

    /*
     * ARM64 DMA common buffer cache type.
     *
     * On non-coherent systems (no IORT, no SMMU), DMA masters read from
     * DRAM directly, bypassing CPU caches. Common buffers MUST be non-
     * cacheable so CPU writes are immediately visible to DMA masters.
     *
     * With MmCached, command ring TRBs written by the CPU stay in L1/L2
     * cache and never reach DRAM — the xHCI reads stale zeros and never
     * processes commands (seen as NOOP/Enable-Slot timeouts on non-coherent xHCI).
     *
     * Cache-coherent platforms can honor a cached common-buffer request: the
     * interconnect keeps CPU caches and DMA masters coherent, and the cached
     * allocation path avoids remapping every small buffer as noncached.
     *
     * MmNonCached maps as Normal Non-Cacheable (not Device memory), which
     * remains required for non-coherent systems.
     */
    UNREFERENCED_PARAMETER(CacheEnabled);
    CacheType = HalpArm64DmaCoherent(AdapterObject) ? MmCached : MmNonCached;

    /* Allocate from a CPU range reachable through this device's DMA window. */
    VirtualAddress = HalpArm64AllocateDmaMemory(AdapterObject, Length, CacheType,
                                              MinimumAddress, MaximumAddress,
                                              &CpuAddress, LogicalAddress);
    if (!VirtualAddress)
    {
        DPRINT1("[arm64][DMA] HalAllocateCommonBuffer: allocation failed (len=%lu)\n", Length);
        LogicalAddress->QuadPart = 0;
        return NULL;
    }

    RtlZeroMemory(VirtualAddress, Length);

    /* For non-coherent systems, clean and invalidate cache */
    if (CacheType == MmCached && !HalpArm64DmaCoherent(AdapterObject))
    {
        HalpArm64CleanInvalidateDcacheRange(VirtualAddress, Length);
        ARM64_DSB(SY);
    }

    /* Track the allocation for cleanup */
    BufferEntry = ExAllocatePoolWithTag(NonPagedPool,
                                        sizeof(HAL_ARM64_COMMON_BUFFER),
                                        TAG_DMA_CMN);
    if (!BufferEntry)
    {
        DPRINT1("[arm64][DMA] HalAllocateCommonBuffer: tracking allocation failed (len=%lu)\n", Length);
        MmFreeContiguousMemorySpecifyCache(VirtualAddress, Length, CacheType);
        LogicalAddress->QuadPart = 0;
        return NULL;
    }

    BufferEntry->VirtualAddress = VirtualAddress;
    BufferEntry->PhysicalAddress = *LogicalAddress;
    BufferEntry->RawAllocation = VirtualAddress;
    BufferEntry->Length = Length;
    BufferEntry->Alignment = Alignment;
    BufferEntry->CacheEnabled = (CacheType == MmCached);

    KeAcquireSpinLock(&HalpArm64CommonBufferLock, &OldIrql);
    InsertTailList(&HalpArm64CommonBufferList, &BufferEntry->ListEntry);
    KeReleaseSpinLock(&HalpArm64CommonBufferLock, OldIrql);

    return VirtualAddress;
}

PVOID NTAPI
HalAllocateCommonBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress,
    _In_ BOOLEAN CacheEnabled)
{
    return HalpArm64AllocateCommonBufferBounded(AdapterObject, Length,
                                               LogicalAddress, CacheEnabled,
                                               0, MAXULONGLONG);
}

PVOID
NTAPI
HalAllocateCrashDumpRegisters(
    _In_ PADAPTER_OBJECT AdapterObject,
    _Inout_ PULONG NumberOfMapRegisters)
{
    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters);
    UNIMPLEMENTED_STUB();
    return NULL;
}

NTSTATUS
NTAPI
HalpAssignSlotResources(
    _In_ PUNICODE_STRING RegistryPath,
    _In_opt_ PUNICODE_STRING DriverClassName,
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ INTERFACE_TYPE BusType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Inout_ PCM_RESOURCE_LIST *AllocatedResources)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(DriverClassName);
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(BusType);
    UNREFERENCED_PARAMETER(BusNumber);
    UNREFERENCED_PARAMETER(SlotNumber);
    UNREFERENCED_PARAMETER(AllocatedResources);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
HalAssignSlotResources(
    _In_ PUNICODE_STRING RegistryPath,
    _In_opt_ PUNICODE_STRING DriverClassName,
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ INTERFACE_TYPE BusType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Inout_ PCM_RESOURCE_LIST *AllocatedResources)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(DriverClassName);
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(BusType);
    UNREFERENCED_PARAMETER(BusNumber);
    UNREFERENCED_PARAMETER(SlotNumber);
    UNREFERENCED_PARAMETER(AllocatedResources);
    UNIMPLEMENTED_STUB();
    return STATUS_NOT_IMPLEMENTED;
}

BOOLEAN
NTAPI
HalBeginSystemInterrupt(
    _In_ KIRQL Irql,
    _In_ ULONG Vector,
    _Out_ PKIRQL OldIrql)
{
    ULONG cpu = KeGetCurrentProcessorNumber();
    ULONG intid = Vector;

    /*
     * CRITICAL: Check for spurious interrupts BEFORE raising IRQL.
     * GICv2: INTID 1023 = spurious
     * GICv3: INTID 1023 = spurious, 1020-1023 are special
     *
     * NOTE: INTID 0 IS a valid SGI (HAL_ARM64_SGI_IPI) and must NOT
     * be rejected. The kernel uses SGI 0 for inter-processor interrupts.
     */
    if ((intid >= HalpArm64DeviceIntIdLimit()) && (intid < HAL_ARM64_LPI_BASE))
        return FALSE;

    if (!HalpGicItsEnabled && intid >= HAL_ARM64_LPI_BASE)
        return FALSE;

    if (HalpGicItsEnabled && HalpGicLpiCount &&
        intid >= (HAL_ARM64_LPI_BASE + HalpGicLpiCount))
    {
        return FALSE;
    }

    {
        KIRQL CurrentIrql = KeGetCurrentIrql();

        if (Irql <= CurrentIrql)
        {
            ULONG EoiValue = intid;

            if ((cpu < MAXIMUM_PROCESSORS) &&
                (intid < HAL_ARM64_LPI_BASE) &&
                ((HalpArm64AckRaw[cpu] & 0x3FF) == intid))
            {
                EoiValue = HalpArm64AckRaw[cpu];
            }

            if (intid < 16)
            {
                HalpArm64SetPmrExact(CurrentIrql);
                HalpArm64RependInterrupt(intid);
            }
            else if ((intid < HalpArm64DeviceIntIdLimit()) && (cpu < MAXIMUM_PROCESSORS))
            {
                if (HalpArm64DeferInterrupt(cpu, intid, Irql))
                    HalpArm64RependInterrupt(intid);
            }
            else if ((intid >= HAL_ARM64_LPI_BASE) && HalpGicItsEnabled && (cpu < MAXIMUM_PROCESSORS))
            {
                HalpArm64QueueDroppedLpi(cpu, intid);
            }

            HalpGicEndInterrupt(EoiValue);
            return FALSE;
        }
    }

    /*
     * Raise IRQL to the interrupt's synchronization level.
     * This prevents lower-priority interrupts from preempting this handler.
     * Must happen BEFORE processing the interrupt to maintain IRQL discipline.
     */
    if (OldIrql) *OldIrql = KfRaiseIrql(Irql);

    /*
     * Save the active INTID for this CPU so HalEndSystemInterrupt can EOI it.
     * Interrupts can nest by priority on ARM64, so a single per-CPU INTID slot
     * is not enough: a timer interrupt taken inside a device ISR would overwrite
     * the device INTID and leave the device active in the GIC forever.
     */
    if (cpu < MAXIMUM_PROCESSORS)
    {
        UCHAR depth = HalpArm64ActiveIntIdDepth[cpu];
        ULONG EoiValue = intid;

        if ((intid < HAL_ARM64_LPI_BASE) &&
            ((HalpArm64AckRaw[cpu] & 0x3FF) == intid))
        {
            EoiValue = HalpArm64AckRaw[cpu];
        }

        if (depth < HAL_ARM64_ACTIVE_INTID_STACK_DEPTH)
        {
            HalpArm64ActiveIntIdStack[cpu][depth] = EoiValue + 1;
            HalpArm64ActiveIntIdDepth[cpu] = depth + 1;
            HalpArm64ActiveIntId[cpu] = EoiValue + 1;
        }
        else
        {
            DPRINT1("[arm64][GIC] Active INTID stack overflow on CPU %lu, INTID %lu\n",
                    cpu,
                    intid);
        }
    }

    return TRUE;
}

VOID
NTAPI
HalCalibratePerformanceCounter(
    _In_ ULONG Count,
    _In_ ULONG64 Period,
    _Out_ PULONG64 Frequency)
{
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Period);
    if (Frequency)
    {
        *Frequency = HalpReadCntfrq();
    }
}

VOID
FASTCALL
HalClearSoftwareInterrupt(
    _In_ KIRQL Request)
{
    PKIPCR Pcr;
    ULONG SgiId;
    ULONG Cpu;
    ULONG64 Daif;
    UCHAR Bit;

    if ((Request != APC_LEVEL) && (Request != DISPATCH_LEVEL))
        return;

    Daif = ARM64_READ_SYSREG(DAIF);
    ARM64_DAIFSET(3);
    Pcr = (PKIPCR)KeGetPcr();

    if (Request == APC_LEVEL)
    {
        SgiId = HAL_ARM64_SGI_APC;
        if (Pcr != NULL)
            Pcr->ApcInterrupt = 0;
    }
    else
    {
        SgiId = HAL_ARM64_SGI_DPC;
        if (Pcr != NULL)
            Pcr->DispatchInterrupt = 0;
    }

    Bit = (UCHAR)(1u << SgiId);
    Cpu = KeGetCurrentProcessorNumber();
    if ((Cpu >= MAXIMUM_PROCESSORS) || (HalpArm64SoftwareSgiSent[Cpu] & Bit))
    {
        if (Cpu < MAXIMUM_PROCESSORS)
            HalpArm64SoftwareSgiSent[Cpu] &= (UCHAR)~Bit;
        HalpArm64ClearSelfSgi(SgiId);
    }

    ARM64_WRITE_SYSREG(DAIF, Daif);
}

VOID
NTAPI
HalArm64ConnectInterrupt(
    _In_ ULONG Vector)
{
    ULONG64 Daif;
    PHALP_ARM64_INTERRUPT_STATE State;

    if (Vector < 32 || Vector >= HalpArm64DeviceIntIdLimit() || HalpSecondaryIsIntId(Vector))
        return;

    Daif = HalpArm64LockInterruptState();
    State = HalpArm64GetInterruptState(KeGetCurrentProcessorNumber(), Vector);
    State->Processors |= (KAFFINITY)1 << KeGetCurrentProcessorNumber();
    if (State->Enabled)
        HalpGicRouteSpi(Vector, State->Processors);
    HalpArm64UnlockInterruptState(Daif);
}

VOID
NTAPI
HalArm64DisconnectInterrupt(
    _In_ ULONG Vector)
{
    ULONG64 Daif;
    PHALP_ARM64_INTERRUPT_STATE State;

    if (Vector < 32 || Vector >= HalpArm64DeviceIntIdLimit() || HalpSecondaryIsIntId(Vector))
        return;

    Daif = HalpArm64LockInterruptState();
    State = HalpArm64GetInterruptState(KeGetCurrentProcessorNumber(), Vector);
    State->Processors &= ~((KAFFINITY)1 << KeGetCurrentProcessorNumber());
    if (State->Enabled && State->Processors != 0)
        HalpGicRouteSpi(Vector, State->Processors);
    HalpArm64UnlockInterruptState(Daif);
}

VOID
NTAPI
HalDisableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql)
{
    UNREFERENCED_PARAMETER(Irql);

    /*
     * SGIs (0-15) cannot be disabled in GICv3 - they are always enabled.
     * Attempting to disable them via ICENABLER has no effect per ARM GIC spec.
     * Only PPIs (16-31) and SPIs (32+) can be disabled.
     */
    if (Vector < 16)
    {
        /* SGI: no-op, cannot be disabled */
        return;
    }
    if (HalpSecondaryIsIntId(Vector))
    {
        HalpSecondaryDisable(Vector);
        return;
    }

    if (Vector >= HAL_ARM64_LPI_BASE)
    {
        /* LPI: disable via the ITS. */
        DPRINT1("[arm64][LPI] Disabling LPI %lu\n", Vector);
        HalpGicItsDisableLpi(Vector);
        ARM64_DSB(SY);
        return;
    }

    if (Vector >= HalpArm64DeviceIntIdLimit())
    {
        /* Reserved range (1020-8191): no-op */
        DPRINT1("[arm64] HalDisableSystemInterrupt: Invalid vector %lu (reserved range)\n", Vector);
        return;
    }

    HalpArm64DisableInterrupt(Vector);
}

/*
 * Map IRQL to GIC priority.
 *
 * GIC priority: 0 = highest, 0xFF = lowest (typically 8-bit, 5-bit implemented)
 * Windows IRQL: 0 = lowest (PASSIVE), 15 = highest (HIGH_LEVEL)
 *
 * We map:
 *   IRQL 15 (HIGH_LEVEL)  -> GIC priority 0x00 (highest hardware priority)
 *   IRQL 14 (IPI_LEVEL)   -> GIC priority 0x10
 *   IRQL 13 (CLOCK_LEVEL) -> GIC priority 0x20
 *   IRQL 12-3 (device)    -> GIC priority 0x30-0xC0
 *   IRQL 2-0              -> Not hardware interrupts (use 0xF0)
 *
 * This allows higher-IRQL interrupts to preempt lower-IRQL handlers at
 * the GIC level, rather than relying solely on software IRQL checks.
 */
static UCHAR
HalpIrqlToGicPriority(
    _In_ KIRQL Irql)
{
    if (Irql >= HIGH_LEVEL)
        return 0x00;
    if (Irql >= IPI_LEVEL)
        return 0x10;
    if (Irql >= CLOCK_LEVEL)
        return 0x20;
    if (Irql >= DISPATCH_LEVEL + 1)
    {
        /* Device IRQLs 3-12 map to priorities 0x30-0xC0 */
        UCHAR offset = (UCHAR)(12 - Irql);  /* 12->0, 3->9 */
        return 0x30 + (offset * 0x10);
    }
    if (Irql == DISPATCH_LEVEL)
        return HAL_ARM64_SGI_DPC_PRIORITY;
    if (Irql == APC_LEVEL)
        return HAL_ARM64_SGI_APC_PRIORITY;
    return 0xF8;
}

static const UCHAR HalpArm64IrqlToPmr[HIGH_LEVEL + 1] =
{
    0xFF, /* PASSIVE_LEVEL */
    0xE0, /* APC_LEVEL */
    0xD0, /* DISPATCH_LEVEL */
    0xC0, /* DEVICE_LEVEL 3 */
    0xB0,
    0xA0,
    0x90,
    0x80,
    0x70,
    0x60,
    0x50,
    0x40,
    0x30, /* DEVICE_LEVEL 12 */
    0x20, /* CLOCK_LEVEL */
    0x10, /* IPI_LEVEL */
    0x00  /* HIGH_LEVEL */
};

BOOLEAN
NTAPI
HalEnableSystemInterrupt(
    _In_ ULONG Vector,
    _In_ KIRQL Irql,
    _In_ KINTERRUPT_MODE InterruptMode)
{
    UCHAR priority;
    BOOLEAN EdgeTriggered;
    ULONG64 Daif;
    ULONG Cpu;
    PHALP_ARM64_INTERRUPT_STATE State;

    if (Vector < 16)
    {
        HalpGicSetInterruptPriority(Vector, HalpIrqlToGicPriority(Irql));
        HalpGicEnableInterrupt(Vector);
        return TRUE;
    }

    if (HalpSecondaryIsIntId(Vector))
        return HalpSecondaryEnable(Vector, InterruptMode);
    if (Irql == PASSIVE_LEVEL)
        return FALSE;

    /* Calculate GIC priority from IRQL */
    priority = HalpIrqlToGicPriority(Irql);
    EdgeTriggered = (InterruptMode == Latched);

    if (Vector >= HAL_ARM64_LPI_BASE)
    {
        /* LPI: enable via the ITS. */
        DPRINT1("[arm64][LPI] Enabling LPI %lu\n", Vector);

        if (!HalpGicItsEnabled || HalpGicItsInitFailed)
        {
            DPRINT1("[arm64][LPI] ITS unavailable, not enabling LPI %lu\n", Vector);
            return FALSE;
        }

        HalpGicItsSetLpiPriority(Vector, priority);
        HalpGicItsEnableLpi(Vector);
        ARM64_DSB(SY);
        return TRUE;
    }

    if (Vector >= HalpArm64DeviceIntIdLimit())
    {
        /* Reserved range (1020-8191): error */
        DPRINT1("[arm64] HalEnableSystemInterrupt: Invalid vector %lu (reserved range)\n", Vector);
        return FALSE;
    }

    /* PPIs and SPIs: set trigger mode, priority, then enable. */
    Daif = HalpArm64LockInterruptState();
    Cpu = KeGetCurrentProcessorNumber();
    State = HalpArm64GetInterruptState(Cpu, Vector);
    State->Enabled = TRUE;
    State->EdgeTriggered = EdgeTriggered;
    HalpArm64ProgramGicTrigger(Vector, EdgeTriggered);
    HalpGicSetInterruptPriority(Vector, priority);
    if (Vector >= 32)
        HalpGicRouteSpi(Vector, State->Processors ? State->Processors : (KAFFINITY)1 << Cpu);
    if (State->Deferred == 0)
        HalpGicEnableInterrupt(Vector);
    HalpArm64UnlockInterruptState(Daif);

    return TRUE;
}

VOID
NTAPI
HalPerformEndOfInterrupt(VOID)
{
    ULONG cpu = KeGetCurrentProcessorNumber();
    ULONG stored = 0;
    UCHAR depth = 0;

    if (cpu < MAXIMUM_PROCESSORS)
    {
        depth = HalpArm64ActiveIntIdDepth[cpu];
        if (depth != 0)
        {
            depth--;
            stored = HalpArm64ActiveIntIdStack[cpu][depth];
            HalpArm64ActiveIntIdStack[cpu][depth] = 0;
            HalpArm64ActiveIntIdDepth[cpu] = depth;
            HalpArm64ActiveIntId[cpu] = (depth != 0) ?
                                       HalpArm64ActiveIntIdStack[cpu][depth - 1] :
                                       0;
        }
        else
        {
            stored = HalpArm64ActiveIntId[cpu];
            HalpArm64ActiveIntId[cpu] = 0;
        }
    }

    if (stored)
    {
        /* Decode actual INTID (stored as intid + 1 to avoid sentinel conflict with INTID 0) */
        ULONG intid = stored - 1;

        /* Signal EOI (ICC_EOIR1_EL1 on GICv3 / GICC_EOIR on GICv2). */
        HalpGicEndInterrupt(intid);
    }
}

VOID
NTAPI
HalEndSystemInterrupt(
    _In_ KIRQL Irql,
    _In_ PKTRAP_FRAME TrapFrame)
{
    HalPerformEndOfInterrupt();

    /*
     * Lower IRQL only after the interrupt is no longer active in the GIC.
     * KeLowerIrql can deliver pending DPC/timer/quantum work on ARM64; running
     * that dispatch path before EOI leaves the timer/device interrupt active
     * while switching threads, which can starve lower-priority GUI/input work.
     */
    KeLowerIrql(Irql);

    UNREFERENCED_PARAMETER(TrapFrame);
}

/*
 * HalpGetRootInterruptVector - Translate bus interrupt to system vector and IRQL
 *
 * This function maps a bus interrupt level/vector (typically a GSI from ACPI)
 * to a system interrupt vector and IRQL for ARM64 GIC systems.
 *
 * Parameters:
 *   BusInterruptLevel  - GSI (Global System Interrupt) from ACPI or bus-specific interrupt
 *   BusInterruptVector - Additional vector information (usually same as level on ARM64)
 *   OutIrql           - Receives the IRQL for this interrupt
 *   OutAffinity       - Receives the processor affinity mask
 *
 * Returns:
 *   System interrupt vector (GIC INTID on ARM64)
 *
 * On ARM64 with GIC:
 *   - Vector = INTID (GIC interrupt ID)
 *   - IRQL is assigned based on interrupt priority
 *   - Affinity defaults to all processors for SPIs, CPU-local for PPIs
 */
ULONG
NTAPI
HalpGetRootInterruptVector(
    _In_ ULONG BusInterruptLevel,
    _In_ ULONG BusInterruptVector,
    _Out_ PKIRQL OutIrql,
    _Out_ PKAFFINITY OutAffinity)
{
    ULONG IntId;
    UCHAR Polarity, TriggerMode;
    KIRQL Irql;
    KAFFINITY Affinity;

    UNREFERENCED_PARAMETER(BusInterruptVector);

    /*
     * Translate GSI to GIC INTID using ACPI translation.
     * This handles interrupt source overrides from MADT.
     */
    IntId = HalpArm64TranslateGsiToIntId(BusInterruptLevel, &Polarity, &TriggerMode);

    if (IntId == (ULONG)-1)
    {
        DPRINT1("[arm64] HalpGetRootInterruptVector: Invalid GSI %lu\n", BusInterruptLevel);
        *OutIrql = PASSIVE_LEVEL;
        *OutAffinity = 0;
        return (ULONG)-1;
    }

    /*
     * Secondary interrupt controllers expose synthetic vectors through the
     * same PnP resource translation path as GIC interrupts.  Their vector
     * range intentionally occupies the architectural gap below the LPI base,
     * so classify it before applying the GIC reserved-range rules below.
     */
    if (HalpSecondaryIsIntId(IntId))
    {
        *OutIrql = HalpSecondaryIrql(IntId);
        *OutAffinity = HalpArm64DeviceInterruptAffinity();
        return IntId;
    }

    /*
     * Assign IRQL based on interrupt type and priority.
     *
     * ARM64 IRQL assignment strategy:
     *   - SGIs (0-15): Used for IPIs, assigned to IPI_LEVEL (14) or DPC_LEVEL (2)
     *   - PPIs (16-31): Per-CPU interrupts (timers, PMU), assigned high priority
     *     * Timer PPI 27/30: CLOCK_LEVEL (13)
     *     * Other PPIs: DEVICE_LEVEL (varies based on priority)
     *   - SPIs (32+): Shared peripheral interrupts, assigned DEVICE_LEVEL (varies 3-12)
     *   - LPIs (8192+): MSI/MSI-X, assigned based on MSI priority
     *
     * Windows NT IRQL levels for reference:
     *   PASSIVE_LEVEL    =  0
     *   APC_LEVEL        =  1
     *   DISPATCH_LEVEL   =  2
     *   DEVICE_LEVEL     =  3-12 (device interrupts)
     *   CLOCK_LEVEL      = 13 (scheduler tick)
     *   IPI_LEVEL        = 14 (inter-processor interrupts)
     *   HIGH_LEVEL       = 15 (NMI, machine checks)
     */

    if (IntId < 16)
    {
        /* SGIs: Software Generated Interrupts (IPIs) */
        if (IntId == 0 || IntId == 1 || IntId == 2)
        {
            /* IPI, APC, DPC SGIs - fixed assignments from kernel */
            Irql = (IntId == 0) ? IPI_LEVEL : (IntId == 1) ? APC_LEVEL : DISPATCH_LEVEL;
        }
        else
        {
            /* Other SGIs - default to IPI_LEVEL */
            Irql = IPI_LEVEL;
        }
        /* SGIs target specific CPUs, affinity set by sender */
        Affinity = (KAFFINITY)-1;  /* All processors */
    }
    else if (IntId < 32)
    {
        /* PPIs: Private Peripheral Interrupts (per-CPU) */
        if (IntId == 27 || IntId == 30)
        {
            /* Virtual timer (27) or physical timer (30) */
            Irql = CLOCK_LEVEL;
        }
        else if (IntId == 26)
        {
            /* EL2 timer - also high priority */
            Irql = CLOCK_LEVEL;
        }
        else
        {
            /* Other PPIs (PMU, debug, etc.) - medium-high priority */
            Irql = CLOCK_LEVEL - 1;  /* 12 */
        }
        /* PPIs are per-CPU, affinity is current processor */
        Affinity = (KAFFINITY)(1ULL << KeGetCurrentProcessorNumber());
    }
    else if (IntId < HalpArm64DeviceIntIdLimit())
    {
        /* SPIs: Shared Peripheral Interrupts */
        /*
         * Assign DEVICE_LEVEL IRQL. Windows uses a range of device IRQLs
         * to allow prioritization. We use a simple mapping:
         * - Low INTIDs (32-127): DEVICE_LEVEL + 2 (5)
         * - Mid INTIDs (128-255): DEVICE_LEVEL + 1 (4)
         * - High INTIDs (256+): DEVICE_LEVEL (3)
         *
         * This ensures low INTID devices (typically platform devices
         * like UARTs) can preempt higher INTID devices if needed.
         */
        if (IntId < 128)
            Irql = 5;  /* High device IRQL (DISPATCH_LEVEL + 3) */
        else if (IntId < 256)
            Irql = 4;  /* Medium device IRQL (DISPATCH_LEVEL + 2) */
        else
            Irql = 3;  /* Low device IRQL (DISPATCH_LEVEL + 1) */

        /* SPIs can target any processor */
        Affinity = (KAFFINITY)-1;  /* All processors */
    }
    else if (IntId >= 8192)
    {
        /* LPIs: Locality-specific Peripheral Interrupts (MSI/MSI-X) */
        /* Assign medium priority, MSI should be handled promptly */
        Irql = 4;  /* Medium device IRQL */

        /* LPIs are typically routed to specific CPUs, default to all */
        Affinity = (KAFFINITY)-1;  /* All processors */
    }
    else
    {
        /* Reserved or invalid range */
        DPRINT1("[arm64] HalpGetRootInterruptVector: INTID %lu in reserved/invalid range\n", IntId);
        *OutIrql = PASSIVE_LEVEL;
        *OutAffinity = 0;
        return (ULONG)-1;
    }

    *OutIrql = Irql;
    *OutAffinity = Affinity;

    DPRINT("[arm64] HalpGetRootInterruptVector: GSI=%lu -> INTID=%lu IRQL=%u Affinity=0x%Ix Pol=%u Trig=%u\n",
           BusInterruptLevel, IntId, Irql, Affinity, Polarity, TriggerMode);

    return IntId;
}

/*
 * HalFlushCommonBuffer
 *
 * Flushes data between CPU and device for a common buffer.
 * On ARM64, this performs cache maintenance operations:
 * - WriteToDevice: Clean cache to ensure device sees CPU data
 * - ReadFromDevice: Invalidate cache to ensure CPU sees device data
 */
VOID
NTAPI
HalFlushCommonBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PVOID VirtualAddress,
    _In_ PHYSICAL_ADDRESS LogicalAddress,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(LogicalAddress);

    if (!VirtualAddress || Length == 0)
    {
        return;
    }

    /* Skip cache maintenance on cache-coherent systems */
    if (HalpArm64DmaCoherent(AdapterObject))
    {
        return;
    }

    /* Noncached common buffers do not have CPU cache state to maintain. */
    if (!HalpArm64CommonBufferIsCached(VirtualAddress))
    {
        return;
    }

    if (WriteToDevice)
    {
        /*
         * CPU wrote to buffer, device needs to read it.
         * Clean cache (DC CVAC) to push data to memory.
         */
        HalpArm64CleanDcacheRange(VirtualAddress, Length);
    }
    else
    {
        /*
         * Device wrote to buffer, CPU needs to read it.
         * Clean and invalidate cache (DC CIVAC) to discard stale data.
         */
        HalpArm64CleanInvalidateDcacheRange(VirtualAddress, Length);
    }

    /* Data synchronization barrier to ensure completion */
    ARM64_DSB(SY);
}

/*
 * HalFreeCommonBuffer
 *
 * Frees a common buffer previously allocated by HalAllocateCommonBuffer.
 * Searches the common buffer tracking list to find and remove the entry,
 * then frees the contiguous memory.
 */
VOID
NTAPI
HalFreeCommonBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _In_ PHYSICAL_ADDRESS LogicalAddress,
    _In_ PVOID VirtualAddress,
    _In_ BOOLEAN CacheEnabled)
{
    PLIST_ENTRY Entry;
    PHAL_ARM64_COMMON_BUFFER BufferEntry;
    BOOLEAN Found = FALSE;
    KIRQL OldIrql;
    MEMORY_CACHING_TYPE CacheType;

    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(LogicalAddress);

    if (!VirtualAddress)
    {
        DPRINT1("[arm64][DMA] HalFreeCommonBuffer: NULL VirtualAddress\n");
        return;
    }

    /* Search for the buffer in our tracking list */
    KeAcquireSpinLock(&HalpArm64CommonBufferLock, &OldIrql);

    for (Entry = HalpArm64CommonBufferList.Flink;
         Entry != &HalpArm64CommonBufferList;
         Entry = Entry->Flink)
    {
        BufferEntry = CONTAINING_RECORD(Entry, HAL_ARM64_COMMON_BUFFER, ListEntry);
        if (BufferEntry->VirtualAddress == VirtualAddress)
        {
            RemoveEntryList(Entry);
            Found = TRUE;
            break;
        }
    }

    KeReleaseSpinLock(&HalpArm64CommonBufferLock, OldIrql);

    if (Found)
    {
        /* Use the tracked length and cache type */
        CacheType = BufferEntry->CacheEnabled ? MmCached : MmNonCached;

        /* Free the contiguous memory */
        MmFreeContiguousMemorySpecifyCache(BufferEntry->RawAllocation,
                                           BufferEntry->Length,
                                           CacheType);

        /* Free the tracking entry */
        ExFreePoolWithTag(BufferEntry, TAG_DMA_CMN);
    }
    else
    {
        /*
         * Buffer not found in tracking list - try to free anyway
         * using provided parameters (legacy fallback)
         */
        CacheType = CacheEnabled ? MmCached : MmNonCached;
        MmFreeContiguousMemorySpecifyCache(VirtualAddress, Length, CacheType);
    }
}

/*
 * ARM64 DMA adapter object.
 * This is a simplified adapter for ARM64 systems that support identity-mapped
 * DMA or use an SMMU for IOVA translation.
 *
 * IOMMU-backed address translation still requires SMMU programming.
 */
static DMA_OPERATIONS HalpArm64DmaOperations;
static volatile LONG HalpArm64DmaOperationsState;

typedef struct _HAL_ARM64_COMMON_BUFFER_VECTOR
{
    PDMA_ADAPTER Adapter;
    ULONG NumberOfElements;
    ULONG Length;
    BOOLEAN CacheEnabled;
    struct
    {
        PVOID VirtualAddress;
        PHYSICAL_ADDRESS LogicalAddress;
    } Elements[ANYSIZE_ARRAY];
} HAL_ARM64_COMMON_BUFFER_VECTOR, *PHAL_ARM64_COMMON_BUFFER_VECTOR;

static VOID NTAPI
HalpArm64FreeCommonBufferFromVector(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector,
    _In_ ULONG Index)
{
    PHAL_ARM64_COMMON_BUFFER_VECTOR Buffers = (PHAL_ARM64_COMMON_BUFFER_VECTOR)Vector;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Buffers && Buffers->Adapter == DmaAdapter);
    ASSERT(Index < Buffers->NumberOfElements);

    if (Buffers->Elements[Index].VirtualAddress)
    {
        HalFreeCommonBuffer((PADAPTER_OBJECT)DmaAdapter, Buffers->Length,
                           Buffers->Elements[Index].LogicalAddress,
                           Buffers->Elements[Index].VirtualAddress,
                           Buffers->CacheEnabled);
        Buffers->Elements[Index].VirtualAddress = NULL;
    }
}

static VOID NTAPI
HalpArm64FreeCommonBufferVector(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector)
{
    PHAL_ARM64_COMMON_BUFFER_VECTOR Buffers = (PHAL_ARM64_COMMON_BUFFER_VECTOR)Vector;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Buffers && Buffers->Adapter == DmaAdapter);
    for (Index = 0; Index < Buffers->NumberOfElements; ++Index)
        HalpArm64FreeCommonBufferFromVector(DmaAdapter, Vector, Index);
    ExFreePoolWithTag(Buffers, TAG_DMA_CMN);
}

static VOID NTAPI
HalpArm64GetCommonBufferFromVectorByIndex(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector,
    _In_ ULONG Index,
    _Out_ PVOID *VirtualAddressOut,
    _Out_ PPHYSICAL_ADDRESS LogicalAddressOut)
{
    PHAL_ARM64_COMMON_BUFFER_VECTOR Buffers = (PHAL_ARM64_COMMON_BUFFER_VECTOR)Vector;

    ASSERT(Buffers && Buffers->Adapter == DmaAdapter);
    ASSERT(Index < Buffers->NumberOfElements);
    ASSERT(VirtualAddressOut && LogicalAddressOut);
    ASSERT(Buffers->Elements[Index].VirtualAddress);
    *VirtualAddressOut = Buffers->Elements[Index].VirtualAddress;
    *LogicalAddressOut = Buffers->Elements[Index].LogicalAddress;
}

static NTSTATUS NTAPI
HalpArm64AllocateCommonBufferVector(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ ULONG IdealNode,
    _In_ ULONG Flags,
    _In_ ULONG NumberOfElements,
    _In_ ULONGLONG SizeOfElements,
    _Out_ PDMA_COMMON_BUFFER_VECTOR *VectorOut)
{
    PHAL_ARM64_COMMON_BUFFER_VECTOR Buffers;
    SIZE_T Size;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!VectorOut)
    {
        DPRINT1("DMA vector: missing output pointer\n");
        return STATUS_INVALID_PARAMETER;
    }
    *VectorOut = NULL;
    if (!DmaAdapter ||
        ((PADAPTER_OBJECT)DmaAdapter)->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE ||
        !NumberOfElements || !SizeOfElements || SizeOfElements > MAXULONG ||
        (ULONGLONG)LowAddress.QuadPart > (ULONGLONG)HighAddress.QuadPart)
    {
        DPRINT1("DMA vector: invalid allocation parameters\n");
        return STATUS_INVALID_PARAMETER;
    }
    if (Flags || (IdealNode != 0 && IdealNode != MM_ANY_NODE_OK) ||
        (CacheType != MmCached && CacheType != MmNonCached))
    {
        DPRINT1("DMA vector: unsupported flags, NUMA node or cache type\n");
        return STATUS_NOT_SUPPORTED;
    }

    if (!NT_SUCCESS(RtlSIZETMult(NumberOfElements, sizeof(Buffers->Elements[0]), &Size)) ||
        !NT_SUCCESS(RtlSIZETAdd(Size, FIELD_OFFSET(HAL_ARM64_COMMON_BUFFER_VECTOR, Elements), &Size)))
    {
        DPRINT1("DMA vector: allocation size overflow\n");
        return STATUS_INVALID_PARAMETER;
    }
    Buffers = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_DMA_CMN);
    if (!Buffers)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Buffers, Size);
    Buffers->Adapter = DmaAdapter;
    Buffers->Length = (ULONG)SizeOfElements;
    Buffers->CacheEnabled = CacheType == MmCached;

    for (Index = 0; Index < NumberOfElements; ++Index)
    {
        Buffers->Elements[Index].VirtualAddress = HalpArm64AllocateCommonBufferBounded(
            (PADAPTER_OBJECT)DmaAdapter, Buffers->Length,
            &Buffers->Elements[Index].LogicalAddress, Buffers->CacheEnabled,
            LowAddress.QuadPart, HighAddress.QuadPart);
        if (!Buffers->Elements[Index].VirtualAddress)
        {
            HalpArm64FreeCommonBufferVector(DmaAdapter, (PDMA_COMMON_BUFFER_VECTOR)Buffers);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        ++Buffers->NumberOfElements;
    }

    ASSERT(Buffers->NumberOfElements == NumberOfElements);
    KeMemoryBarrier();
    *VectorOut = (PDMA_COMMON_BUFFER_VECTOR)Buffers;
    return STATUS_SUCCESS;
}

typedef struct _HAL_ARM64_SCATTER_GATHER_CONTEXT
{
    ULONG Signature;
#define HAL_ARM64_SG_CONTEXT_SIGNATURE 'CGSD'
    BOOLEAN UsingUserBuffer;
    BOOLEAN WriteToDevice;
    ULONG MapRegisterCount;
    PVOID MapRegisterBase;
} HAL_ARM64_SCATTER_GATHER_CONTEXT, *PHAL_ARM64_SCATTER_GATHER_CONTEXT;

/*
 * DMA operation wrapper functions.
 * These adapt between PDMA_ADAPTER (used by DMA_OPERATIONS) and
 * PADAPTER_OBJECT (used by the HAL's Io* functions).
 * Since ADAPTER_OBJECT starts with DMA_ADAPTER, we can safely cast.
 */
static VOID NTAPI
HalpArm64PutDmaAdapter(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;

    if (!AdapterObject || AdapterObject->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE)
        return;

    AdapterObject->Signature = 0;
    ExFreePoolWithTag(AdapterObject, TAG_DMA_ADAPTER);
}

static NTSTATUS NTAPI
HalpArm64AllocateAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG NumberOfMapRegisters,
    _In_ PDRIVER_CONTROL ExecutionRoutine,
    _In_ PVOID Context)
{
    /*
     * ARM64 FIX: Use IoAllocateAdapterChannel instead of calling the execution
     * routine directly. IoAllocateAdapterChannel properly initializes the
     * Wait Context Block (WCB) with DeviceObject->CurrentIrp, which is needed
     * by drivers like SCSIPORT that expect the IRP in SpiAdapterControl.
     *
     * Previously we called ExecutionRoutine directly with NULL for the IRP,
     * which caused crashes when the driver tried to access Irp->MdlAddress.
     */
    return IopAllocateAdapterChannel(DmaAdapter,
                                     DeviceObject,
                                     NumberOfMapRegisters,
                                     ExecutionRoutine,
                                     Context);
}

static PVOID NTAPI
HalpArm64AllocateCommonBuffer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress,
    _In_ BOOLEAN CacheEnabled)
{
    return HalAllocateCommonBuffer((PADAPTER_OBJECT)DmaAdapter,
                                   Length,
                                   LogicalAddress,
                                   CacheEnabled);
}

static VOID NTAPI
HalpArm64FreeCommonBuffer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ ULONG Length,
    _In_ PHYSICAL_ADDRESS LogicalAddress,
    _In_ PVOID VirtualAddress,
    _In_ BOOLEAN CacheEnabled)
{
    HalFreeCommonBuffer((PADAPTER_OBJECT)DmaAdapter,
                        Length,
                        LogicalAddress,
                        VirtualAddress,
                        CacheEnabled);
}

static BOOLEAN NTAPI
HalpArm64FlushAdapterBuffers(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    return IoFlushAdapterBuffers((PADAPTER_OBJECT)DmaAdapter,
                                 Mdl,
                                 MapRegisterBase,
                                 CurrentVa,
                                 Length,
                                 WriteToDevice);
}

static VOID NTAPI
HalpArm64FreeAdapterChannel(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    IoFreeAdapterChannel((PADAPTER_OBJECT)DmaAdapter);
}

static VOID NTAPI
HalpArm64FreeMapRegisters(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PVOID MapRegisterBase,
    _In_ ULONG NumberOfMapRegisters)
{
    IoFreeMapRegisters((PADAPTER_OBJECT)DmaAdapter,
                       MapRegisterBase,
                       NumberOfMapRegisters);
}

static PHYSICAL_ADDRESS NTAPI
HalpArm64MapTransfer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _Inout_ PULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    return IoMapTransfer((PADAPTER_OBJECT)DmaAdapter,
                         Mdl,
                         MapRegisterBase,
                         CurrentVa,
                         Length,
                         WriteToDevice);
}

static ULONG NTAPI
HalpArm64GetDmaAlignment(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    if (HalpArm64DmaCoherent((PADAPTER_OBJECT)DmaAdapter))
        return 1;
    /* ARM64 typically requires cache-line alignment for DMA */
    return HalpArm64GetCacheLineSize();
}

static ULONG NTAPI
HalpArm64ReadDmaCounter(
    _In_ PDMA_ADAPTER DmaAdapter)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    return 0;
}

static NTSTATUS
HalpArm64GetMdlOffset(
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _Out_ PULONGLONG Offset)
{
    ULONG_PTR MdlVa;
    ULONG_PTR TransferVa;

    if (!Mdl || !Offset)
        return STATUS_INVALID_PARAMETER;

    MdlVa = (ULONG_PTR)MmGetMdlVirtualAddress(Mdl);
    TransferVa = (ULONG_PTR)CurrentVa;
    if (TransferVa < MdlVa)
        return STATUS_INVALID_PARAMETER;

    *Offset = TransferVa - MdlVa;
    return STATUS_SUCCESS;
}

static NTSTATUS
HalpArm64GetScatterGatherListSize(
    _In_ ULONG MapRegisters,
    _Out_ PULONG ScatterGatherListSize,
    _Out_opt_ PULONG ContextOffset)
{
    ULONG ListSize;
    ULONG PrivateOffset;

    if (MapRegisters >
        (MAXULONG - FIELD_OFFSET(SCATTER_GATHER_LIST, Elements)) /
            sizeof(SCATTER_GATHER_ELEMENT))
    {
        return STATUS_INTEGER_OVERFLOW;
    }

    ListSize = FIELD_OFFSET(SCATTER_GATHER_LIST, Elements) +
               MapRegisters * sizeof(SCATTER_GATHER_ELEMENT);
    PrivateOffset = ALIGN_UP_BY(ListSize, sizeof(PVOID));
    if (PrivateOffset > MAXULONG - sizeof(HAL_ARM64_SCATTER_GATHER_CONTEXT))
        return STATUS_INTEGER_OVERFLOW;

    *ScatterGatherListSize = PrivateOffset +
                             sizeof(HAL_ARM64_SCATTER_GATHER_CONTEXT);
    if (ContextOffset)
        *ContextOffset = PrivateOffset;
    return STATUS_SUCCESS;
}

static NTSTATUS
HalpArm64GetScatterGatherRequirements(
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _Out_ PULONG NumberOfMapRegisters,
    _Out_ PULONG ScatterGatherListSize,
    _Out_opt_ PULONG ContextOffset)
{
    ULONGLONG CurrentOffset = Offset;
    ULONG MapRegisters = 0;
    ULONG Remaining = Length;

    if (!Mdl || !Length || !NumberOfMapRegisters || !ScatterGatherListSize)
        return STATUS_INVALID_PARAMETER;

    while (Mdl && CurrentOffset >= MmGetMdlByteCount(Mdl))
    {
        CurrentOffset -= MmGetMdlByteCount(Mdl);
        Mdl = Mdl->Next;
    }

    while (Mdl && Remaining)
    {
        ULONG Available = MmGetMdlByteCount(Mdl) - (ULONG)CurrentOffset;
        ULONG Chunk = min(Remaining, Available);
        PVOID CurrentVa = (PVOID)((ULONG_PTR)MmGetMdlVirtualAddress(Mdl) + CurrentOffset);
        ULONG Pages = (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(CurrentVa, Chunk);

        if (Pages > MAXULONG - MapRegisters)
            return STATUS_INTEGER_OVERFLOW;

        MapRegisters += Pages;
        Remaining -= Chunk;
        CurrentOffset = 0;
        Mdl = Mdl->Next;
    }

    if (Remaining || !MapRegisters)
        return STATUS_INVALID_PARAMETER;

    *NumberOfMapRegisters = MapRegisters;
    return HalpArm64GetScatterGatherListSize(MapRegisters,
                                             ScatterGatherListSize,
                                             ContextOffset);
}

static NTSTATUS NTAPI
HalpArm64CalculateScatterGatherListSize(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_opt_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _Out_ PULONG ScatterGatherListSize,
    _Out_opt_ PULONG NumberOfMapRegisters)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;
    NTSTATUS Status;
    ULONGLONG Offset;

    if (!AdapterObject ||
        AdapterObject->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE ||
        !ScatterGatherListSize || Length == 0)
    {
        if (NumberOfMapRegisters) *NumberOfMapRegisters = 0;
        return STATUS_INVALID_PARAMETER;
    }

    if (!Mdl)
    {
        ULONG MapRegisters = (ULONG)ADDRESS_AND_SIZE_TO_SPAN_PAGES(CurrentVa, Length);

        Status = HalpArm64GetScatterGatherListSize(MapRegisters,
                                                   ScatterGatherListSize,
                                                   NULL);
        if (NT_SUCCESS(Status) &&
            MapRegisters > AdapterObject->MapRegistersPerChannel)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        if (NumberOfMapRegisters)
            *NumberOfMapRegisters = NT_SUCCESS(Status) ? MapRegisters : 0;
        return Status;
    }

    Status = HalpArm64GetMdlOffset(Mdl, CurrentVa, &Offset);
    if (!NT_SUCCESS(Status))
        return Status;

    {
        ULONG MapRegisters;

        Status = HalpArm64GetScatterGatherRequirements(Mdl,
                                                        Offset,
                                                        Length,
                                                        &MapRegisters,
                                                        ScatterGatherListSize,
                                                        NULL);
        if (NT_SUCCESS(Status) &&
            MapRegisters > AdapterObject->MapRegistersPerChannel)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        if (NumberOfMapRegisters)
            *NumberOfMapRegisters = NT_SUCCESS(Status) ? MapRegisters : 0;
    }
    return Status;
}

static NTSTATUS
HalpArm64BuildScatterGatherListInternal(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_opt_ PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherLength,
    _Out_opt_ PSCATTER_GATHER_LIST *ScatterGatherListOut)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;
    PHAL_ARM64_SCATTER_GATHER_CONTEXT SgContext;
    PHAL_ARM64_MAP_REGISTER_BASE MapRegisterBase;
    PSCATTER_GATHER_LIST ScatterGatherList;
    NTSTATUS Status;
    ULONG RequiredSize;
    ULONG ContextOffset;
    ULONG MapRegisterCount;
    ULONG ElementCount = 0;
    ULONG Remaining = Length;
    ULONGLONG CurrentOffset = Offset;
    BOOLEAN UsingUserBuffer = ScatterGatherBuffer != NULL;
    KIRQL OldIrql = PASSIVE_LEVEL;
    BOOLEAN RaisedIrql = FALSE;

    if (ScatterGatherListOut)
        *ScatterGatherListOut = NULL;
    if (!DmaAdapter || !DeviceObject || !Mdl || !Length)
        return STATUS_INVALID_PARAMETER;

    Status = HalpArm64GetScatterGatherRequirements(Mdl,
                                                    Offset,
                                                    Length,
                                                    &MapRegisterCount,
                                                    &RequiredSize,
                                                    &ContextOffset);
    if (!NT_SUCCESS(Status))
        return Status;

    if (MapRegisterCount > AdapterObject->MapRegistersPerChannel)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (UsingUserBuffer)
    {
        if (ScatterGatherLength < RequiredSize)
            return STATUS_BUFFER_TOO_SMALL;
        ScatterGatherList = ScatterGatherBuffer;
    }
    else
    {
        ScatterGatherList = ExAllocatePoolWithTag(NonPagedPool,
                                                   RequiredSize,
                                                   TAG_DMA_SGL);
        if (!ScatterGatherList)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(ScatterGatherList, RequiredSize);
    SgContext = (PHAL_ARM64_SCATTER_GATHER_CONTEXT)
        ((PUCHAR)ScatterGatherList + ContextOffset);
    SgContext->Signature = HAL_ARM64_SG_CONTEXT_SIGNATURE;
    SgContext->UsingUserBuffer = UsingUserBuffer;
    SgContext->WriteToDevice = WriteToDevice;
    SgContext->MapRegisterCount = MapRegisterCount;

    MapRegisterBase = HalpArm64AllocateMapRegisterBase(AdapterObject,
                                                        MapRegisterCount);
    if (!MapRegisterBase)
    {
        if (!UsingUserBuffer)
            ExFreePoolWithTag(ScatterGatherList, TAG_DMA_SGL);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    SgContext->MapRegisterBase = MapRegisterBase;

    while (Mdl && CurrentOffset >= MmGetMdlByteCount(Mdl))
    {
        CurrentOffset -= MmGetMdlByteCount(Mdl);
        Mdl = Mdl->Next;
    }

    while (Mdl && Remaining)
    {
        ULONG Available = MmGetMdlByteCount(Mdl) - (ULONG)CurrentOffset;
        ULONG Chunk = min(Remaining, Available);
        PUCHAR CurrentVa = (PUCHAR)((ULONG_PTR)MmGetMdlVirtualAddress(Mdl) + CurrentOffset);

        while (Chunk)
        {
            PHYSICAL_ADDRESS Address;
            ULONG MappedLength = Chunk;

            Address = IoMapTransfer(AdapterObject,
                                    Mdl,
                                    MapRegisterBase,
                                    CurrentVa,
                                    &MappedLength,
                                    WriteToDevice);
            if (!MappedLength || ElementCount >= MapRegisterCount)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Failure;
            }

            ScatterGatherList->Elements[ElementCount].Address = Address;
            ScatterGatherList->Elements[ElementCount].Length = MappedLength;
            ScatterGatherList->Elements[ElementCount].Reserved = 0;
            ElementCount++;
            CurrentVa = (PUCHAR)((ULONG_PTR)CurrentVa + MappedLength);
            Chunk -= MappedLength;
            Remaining -= MappedLength;
        }

        CurrentOffset = 0;
        Mdl = Mdl->Next;
    }

    if (Remaining)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Failure;
    }

    ScatterGatherList->NumberOfElements = ElementCount;
    ScatterGatherList->Reserved = (ULONG_PTR)SgContext;
    if (ScatterGatherListOut)
        *ScatterGatherListOut = ScatterGatherList;

    if (ExecutionRoutine)
    {
        if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        {
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            RaisedIrql = TRUE;
        }
        ExecutionRoutine(DeviceObject,
                         DeviceObject->CurrentIrp,
                         ScatterGatherList,
                         Context);
        if (RaisedIrql)
            KeLowerIrql(OldIrql);
    }

    return STATUS_SUCCESS;

Failure:
    for (ElementCount = 0;
         ElementCount < MapRegisterBase->CurrentIndex;
         ElementCount++)
    {
        MapRegisterBase->Registers[ElementCount].CopyBackDone = TRUE;
    }
    IoFreeMapRegisters(AdapterObject, MapRegisterBase, MapRegisterCount);
    if (!UsingUserBuffer)
        ExFreePoolWithTag(ScatterGatherList, TAG_DMA_SGL);
    return Status;
}

static NTSTATUS NTAPI
HalpArm64BuildScatterGatherList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_opt_ PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherLength)
{
    NTSTATUS Status;
    ULONGLONG Offset;

    if (!DmaAdapter || !DeviceObject || !Mdl || !ExecutionRoutine || Length == 0)
        return STATUS_INVALID_PARAMETER;

    Status = HalpArm64GetMdlOffset(Mdl, CurrentVa, &Offset);
    if (!NT_SUCCESS(Status))
        return Status;

    return HalpArm64BuildScatterGatherListInternal(DmaAdapter,
                                                    DeviceObject,
                                                    Mdl,
                                                    Offset,
                                                    Length,
                                                    ExecutionRoutine,
                                                    Context,
                                                    WriteToDevice,
                                                    ScatterGatherBuffer,
                                                    ScatterGatherLength,
                                                    NULL);
}

static NTSTATUS NTAPI
HalpArm64GetScatterGatherList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PMDL Mdl,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_ PVOID Context,
    _In_ BOOLEAN WriteToDevice)
{
    return HalpArm64BuildScatterGatherList(DmaAdapter,
                                           DeviceObject,
                                           Mdl,
                                           CurrentVa,
                                           Length,
                                           ExecutionRoutine,
                                           Context,
                                           WriteToDevice,
                                           NULL,
                                           0);
}

static VOID NTAPI
HalpArm64PutScatterGatherList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ BOOLEAN WriteToDevice)
{
    PHAL_ARM64_SCATTER_GATHER_CONTEXT SgContext;
    PHAL_ARM64_MAP_REGISTER_BASE MapRegisterBase;
    BOOLEAN UsingUserBuffer;
    ULONG i;

    UNREFERENCED_PARAMETER(WriteToDevice);

    if (!DmaAdapter || !ScatterGather)
        return;

    SgContext = (PHAL_ARM64_SCATTER_GATHER_CONTEXT)ScatterGather->Reserved;
    if (!SgContext || SgContext->Signature != HAL_ARM64_SG_CONTEXT_SIGNATURE)
        return;

    UsingUserBuffer = SgContext->UsingUserBuffer;
    MapRegisterBase = SgContext->MapRegisterBase;
    if (MapRegisterBase &&
        MapRegisterBase->Signature == HAL_ARM64_MAP_REG_SIGNATURE)
    {
        for (i = 0; i < MapRegisterBase->CurrentIndex; i++)
        {
            PHAL_ARM64_MAP_REGISTER_ENTRY Entry =
                &MapRegisterBase->Registers[i];

            IoFlushAdapterBuffers((PADAPTER_OBJECT)DmaAdapter,
                                  Entry->Mdl,
                                  MapRegisterBase,
                                  Entry->MappedVa,
                                  Entry->Length,
                                  SgContext->WriteToDevice);
        }

        IoFreeMapRegisters((PADAPTER_OBJECT)DmaAdapter,
                           MapRegisterBase,
                           SgContext->MapRegisterCount);
    }

    SgContext->Signature = 0;
    ScatterGather->Reserved = 0;
    if (!UsingUserBuffer)
        ExFreePoolWithTag(ScatterGather, TAG_DMA_SGL);
}

static NTSTATUS NTAPI
HalpArm64GetDmaAdapterInfo(
    _In_ PDMA_ADAPTER DmaAdapter,
    _Inout_ PDMA_ADAPTER_INFO AdapterInfo)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;

    if (!AdapterObject || !AdapterInfo ||
        AdapterInfo->Version != DMA_ADAPTER_INFO_VERSION1)
    {
        return STATUS_INVALID_PARAMETER;
    }

    AdapterInfo->V1.ReadDmaCounterAvailable = FALSE;
    AdapterInfo->V1.ScatterGatherLimit = AdapterObject->MapRegistersPerChannel;
    AdapterInfo->V1.DmaAddressWidth = AdapterObject->DmaAddressWidth;
    AdapterInfo->V1.Flags = 0;
    AdapterInfo->V1.MinimumTransferUnit = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
HalpArm64GetDmaTransferInfo(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteOnly,
    _Inout_ PDMA_TRANSFER_INFO TransferInfo)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;
    NTSTATUS Status;
    ULONG MapRegisterCount;
    ULONG ScatterGatherListSize;

    UNREFERENCED_PARAMETER(WriteOnly);

    if (!AdapterObject ||
        AdapterObject->Signature != HAL_ARM64_DMA_ADAPTER_SIGNATURE ||
        !TransferInfo)
        return STATUS_INVALID_PARAMETER;

    Status = HalpArm64GetScatterGatherRequirements(Mdl,
                                                    Offset,
                                                    Length,
                                                    &MapRegisterCount,
                                                    &ScatterGatherListSize,
                                                    NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (MapRegisterCount > AdapterObject->MapRegistersPerChannel)
        return STATUS_INSUFFICIENT_RESOURCES;

    switch (TransferInfo->Version)
    {
        case DMA_TRANSFER_INFO_VERSION2:
            TransferInfo->V2.LogicalPageCount = MapRegisterCount;
            /* fall through */
        case 0:
        case DMA_TRANSFER_INFO_VERSION1:
            TransferInfo->V1.MapRegisterCount = MapRegisterCount;
            TransferInfo->V1.ScatterGatherElementCount = MapRegisterCount;
            TransferInfo->V1.ScatterGatherListSize = ScatterGatherListSize;
            return STATUS_SUCCESS;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static NTSTATUS NTAPI
HalpArm64InitializeDmaTransferContext(
    _In_ PDMA_ADAPTER DmaAdapter,
    _Out_ PVOID DmaTransferContext)
{
    UNREFERENCED_PARAMETER(DmaAdapter);

    if (!DmaTransferContext)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(DmaTransferContext, DMA_TRANSFER_CONTEXT_SIZE_V1);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
HalpArm64GetScatterGatherListEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_opt_ PDMA_COMPLETION_ROUTINE DmaCompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _Out_opt_ PSCATTER_GATHER_LIST *ScatterGatherList)
{
    UNREFERENCED_PARAMETER(CompletionContext);

    if (!DmaTransferContext ||
        (Flags & ~DMA_SYNCHRONOUS_CALLBACK) ||
        (!(Flags & DMA_SYNCHRONOUS_CALLBACK) && !ExecutionRoutine) ||
        ((Flags & DMA_SYNCHRONOUS_CALLBACK) &&
         !ExecutionRoutine && !ScatterGatherList))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DmaCompletionRoutine)
        return STATUS_NOT_SUPPORTED;

    return HalpArm64BuildScatterGatherListInternal(DmaAdapter,
                                                    DeviceObject,
                                                    Mdl,
                                                    Offset,
                                                    Length,
                                                    ExecutionRoutine,
                                                    Context,
                                                    WriteToDevice,
                                                    NULL,
                                                    0,
                                                    ScatterGatherList);
}

static NTSTATUS NTAPI
HalpArm64BuildScatterGatherListEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID DmaTransferContext,
    _In_ PMDL Mdl,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ PDRIVER_LIST_CONTROL ExecutionRoutine,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN WriteToDevice,
    _In_ PVOID ScatterGatherBuffer,
    _In_ ULONG ScatterGatherLength,
    _In_opt_ PDMA_COMPLETION_ROUTINE DmaCompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _Out_opt_ PVOID ScatterGatherList)
{
    UNREFERENCED_PARAMETER(CompletionContext);

    if (!DmaTransferContext || !ScatterGatherBuffer ||
        (Flags & ~DMA_SYNCHRONOUS_CALLBACK) ||
        (!(Flags & DMA_SYNCHRONOUS_CALLBACK) && !ExecutionRoutine) ||
        ((Flags & DMA_SYNCHRONOUS_CALLBACK) &&
         !ExecutionRoutine && !ScatterGatherList))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DmaCompletionRoutine)
        return STATUS_NOT_SUPPORTED;

    return HalpArm64BuildScatterGatherListInternal(DmaAdapter,
                                                    DeviceObject,
                                                    Mdl,
                                                    Offset,
                                                    Length,
                                                    ExecutionRoutine,
                                                    Context,
                                                    WriteToDevice,
                                                    ScatterGatherBuffer,
                                                    ScatterGatherLength,
                                                    (PSCATTER_GATHER_LIST *)ScatterGatherList);
}

static NTSTATUS NTAPI
HalpArm64FlushAdapterBuffersEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    ULONGLONG CurrentOffset = Offset;
    ULONG Remaining = Length;

    if (!DmaAdapter || !Mdl || !Length)
        return STATUS_INVALID_PARAMETER;

    while (Mdl && CurrentOffset >= MmGetMdlByteCount(Mdl))
    {
        CurrentOffset -= MmGetMdlByteCount(Mdl);
        Mdl = Mdl->Next;
    }

    while (Mdl && Remaining)
    {
        ULONG Available = MmGetMdlByteCount(Mdl) - (ULONG)CurrentOffset;
        ULONG Chunk = min(Remaining, Available);
        PVOID CurrentVa = (PVOID)((ULONG_PTR)MmGetMdlVirtualAddress(Mdl) + CurrentOffset);

        if (!IoFlushAdapterBuffers((PADAPTER_OBJECT)DmaAdapter,
                                   Mdl,
                                   MapRegisterBase,
                                   CurrentVa,
                                   Chunk,
                                   WriteToDevice))
        {
            return STATUS_UNSUCCESSFUL;
        }

        Remaining -= Chunk;
        CurrentOffset = 0;
        Mdl = Mdl->Next;
    }

    return Remaining ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
}

static VOID NTAPI
HalpArm64FreeAdapterObject(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ IO_ALLOCATION_ACTION AllocationAction)
{
    if (AllocationAction != KeepObject)
        IoFreeAdapterChannel((PADAPTER_OBJECT)DmaAdapter);
}

static NTSTATUS NTAPI
HalpArm64BuildMdlFromScatterGatherList(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PSCATTER_GATHER_LIST ScatterGather,
    _In_ PMDL OriginalMdl,
    _Out_ PMDL *TargetMdl)
{
    UNREFERENCED_PARAMETER(DmaAdapter);
    UNREFERENCED_PARAMETER(ScatterGather);
    UNREFERENCED_PARAMETER(OriginalMdl);

    if (TargetMdl)
        *TargetMdl = NULL;

    return STATUS_NOT_IMPLEMENTED;
}

static VOID
HalpArm64InitializeDmaOperations(VOID)
{
    if (InterlockedCompareExchange(&HalpArm64DmaOperationsState, 1, 0) == 0)
    {
        RtlZeroMemory(&HalpArm64DmaOperations, sizeof(HalpArm64DmaOperations));
        /* TODO: CreateCommonBufferFromMdl is not implemented; report the table up to it */
        HalpArm64DmaOperations.Size = FIELD_OFFSET(DMA_OPERATIONS, CreateCommonBufferFromMdl);
        HalpArm64DmaOperations.PutDmaAdapter = HalpArm64PutDmaAdapter;
        HalpArm64DmaOperations.AllocateCommonBuffer = HalpArm64AllocateCommonBuffer;
        HalpArm64DmaOperations.FreeCommonBuffer = HalpArm64FreeCommonBuffer;
        HalpArm64DmaOperations.AllocateAdapterChannel = HalpArm64AllocateAdapterChannel;
        HalpArm64DmaOperations.FlushAdapterBuffers = HalpArm64FlushAdapterBuffers;
        HalpArm64DmaOperations.FreeAdapterChannel = HalpArm64FreeAdapterChannel;
        HalpArm64DmaOperations.FreeMapRegisters = HalpArm64FreeMapRegisters;
        HalpArm64DmaOperations.MapTransfer = HalpArm64MapTransfer;
        HalpArm64DmaOperations.GetDmaAlignment = HalpArm64GetDmaAlignment;
        HalpArm64DmaOperations.ReadDmaCounter = HalpArm64ReadDmaCounter;
        HalpArm64DmaOperations.GetScatterGatherList = HalpArm64GetScatterGatherList;
        HalpArm64DmaOperations.PutScatterGatherList = HalpArm64PutScatterGatherList;
        HalpArm64DmaOperations.CalculateScatterGatherList = HalpArm64CalculateScatterGatherListSize;
        HalpArm64DmaOperations.BuildScatterGatherList = HalpArm64BuildScatterGatherList;
        HalpArm64DmaOperations.BuildMdlFromScatterGatherList = HalpArm64BuildMdlFromScatterGatherList;
        HalpArm64DmaOperations.GetDmaAdapterInfo = HalpArm64GetDmaAdapterInfo;
        HalpArm64DmaOperations.GetDmaTransferInfo = HalpArm64GetDmaTransferInfo;
        HalpArm64DmaOperations.InitializeDmaTransferContext = HalpArm64InitializeDmaTransferContext;
        HalpArm64DmaOperations.GetScatterGatherListEx = HalpArm64GetScatterGatherListEx;
        HalpArm64DmaOperations.BuildScatterGatherListEx = HalpArm64BuildScatterGatherListEx;
        HalpArm64DmaOperations.FlushAdapterBuffersEx = HalpArm64FlushAdapterBuffersEx;
        HalpArm64DmaOperations.FreeAdapterObject = HalpArm64FreeAdapterObject;
        HalpArm64DmaOperations.AllocateCommonBufferVector = HalpArm64AllocateCommonBufferVector;
        HalpArm64DmaOperations.GetCommonBufferFromVectorByIndex = HalpArm64GetCommonBufferFromVectorByIndex;
        HalpArm64DmaOperations.FreeCommonBufferFromVector = HalpArm64FreeCommonBufferFromVector;
        HalpArm64DmaOperations.FreeCommonBufferVector = HalpArm64FreeCommonBufferVector;
        KeMemoryBarrier();
        InterlockedExchange(&HalpArm64DmaOperationsState, 2);
        return;
    }

    while (InterlockedCompareExchange(&HalpArm64DmaOperationsState, 2, 2) != 2)
        KeStallExecutionProcessor(1);
}

PADAPTER_OBJECT
NTAPI
HalGetAdapter(
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _Out_ PULONG NumberOfMapRegisters)
{
    PADAPTER_OBJECT AdapterObject;
    ULONG DmaAddressWidth;
    ULONGLONG MaximumLength;
    ULONGLONG MapRegisterCount;
    ULONG MapRegisters;

    /*
     * ARM64 DMA adapter allocation.
     *
     * On ARM64, we implement a simplified DMA adapter that:
     * 1. Supports bus-master devices with identity-mapped DMA
     * 2. Provides cache maintenance through IoFlushAdapterBuffers/IoMapTransfer
     * 3. Does not support ISA/EISA DMA controllers (not applicable on ARM64)
     *
     * SMMU programming is still needed for IOMMU-backed mappings.
     */

    if (!DeviceDescription)
    {
        DPRINT1("[arm64][HAL] HalGetAdapter: NULL DeviceDescription\n");
        return NULL;
    }

    if (NumberOfMapRegisters)
    {
        *NumberOfMapRegisters = 0;
    }

    /* Validate version */
    if (DeviceDescription->Version > DEVICE_DESCRIPTION_VERSION3)
    {
        DPRINT1("[arm64][HAL] HalGetAdapter: unsupported version %u\n",
                DeviceDescription->Version);
        return NULL;
    }

    /*
     * ARM64 doesn't have ISA/EISA DMA controllers, so we only support
     * bus-master devices.
     */
    if (!DeviceDescription->Master)
    {
        DPRINT1("[arm64][HAL] HalGetAdapter: non-master DMA not supported on ARM64\n");
        return NULL;
    }

    if (DeviceDescription->Version == DEVICE_DESCRIPTION_VERSION3)
    {
        DmaAddressWidth = DeviceDescription->DmaAddressWidth;
        if (DmaAddressWidth < 32 || DmaAddressWidth > 64)
        {
            DPRINT1("[arm64][HAL] HalGetAdapter: invalid DMA address width %lu\n", DmaAddressWidth);
            return NULL;
        }
    }
    else if (DeviceDescription->Dma64BitAddresses)
    {
        DmaAddressWidth = 64;
    }
    else if (DeviceDescription->Dma32BitAddresses || DeviceDescription->ScatterGather)
    {
        DmaAddressWidth = 32;
    }
    else
    {
        DmaAddressWidth = 24;
    }

    /*
     * Calculate the number of map registers needed.
     * This determines how many pages can be transferred at once.
     */
    MaximumLength = DeviceDescription->MaximumLength;

    /* Account for the worst-case starting offset within the first page. */
    MapRegisterCount = (MaximumLength + (2 * PAGE_SIZE - 2)) >> PAGE_SHIFT;
    if (!MapRegisterCount)
        MapRegisterCount = 1;
    if (MapRegisterCount > (MAXULONG >> PAGE_SHIFT))
        MapRegisterCount = MAXULONG >> PAGE_SHIFT;
    MapRegisters = (ULONG)MapRegisterCount;

    HalpArm64InitializeDmaOperations();
    AdapterObject = ExAllocatePoolWithTag(NonPagedPool, sizeof(*AdapterObject), TAG_DMA_ADAPTER);
    if (!AdapterObject)
        return NULL;

    RtlZeroMemory(AdapterObject, sizeof(*AdapterObject));
    AdapterObject->DmaHeader.Size = sizeof(*AdapterObject);
    AdapterObject->DmaHeader.Version = (USHORT)DeviceDescription->Version;
    AdapterObject->DmaHeader.DmaOperations = &HalpArm64DmaOperations;
    AdapterObject->MapRegistersPerChannel = MapRegisters;
    AdapterObject->ChannelNumber = 0xFF;
    AdapterObject->Width = DeviceDescription->DmaWidth;
    AdapterObject->Speed = DeviceDescription->DmaSpeed;
    AdapterObject->MasterDevice = DeviceDescription->Master;
    AdapterObject->Dma32BitAddresses = DeviceDescription->Dma32BitAddresses;
    AdapterObject->Dma64BitAddresses = DeviceDescription->Dma64BitAddresses;
    AdapterObject->ScatterGather = DeviceDescription->ScatterGather;
    AdapterObject->DmaAddressWidth = DmaAddressWidth;
    AdapterObject->Signature = HAL_ARM64_DMA_ADAPTER_SIGNATURE;
    KeInitializeDeviceQueue(&AdapterObject->ChannelWaitQueue);
    InitializeListHead(&AdapterObject->AdapterQueue);
    InitializeListHead(&AdapterObject->AdapterList);
    KeInitializeSpinLock(&AdapterObject->SpinLock);

    if (NumberOfMapRegisters)
    {
        *NumberOfMapRegisters = MapRegisters;
    }

    return AdapterObject;
}

/*
 * HalpArm64GetDmaAdapter - HALDISPATCH HalGetDmaAdapter implementation.
 *
 * Thin wrapper over HalGetAdapter (mirrors halx86 HalpGetDmaAdapter) so that
 * IoGetDmaAdapter returns a valid PDMA_ADAPTER for devices whose parent bus
 * provides no GUID_BUS_INTERFACE_STANDARD - e.g. HAL-enumerated platform
 * devices such as the Raspberry Pi 5 on-chip SD host controller. Returns NULL
 * safely when HalGetAdapter fails (DmaHeader is the first ADAPTER_OBJECT field).
 */
static
NTSTATUS
HalpArm64QueryBusInterface(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_ PBUS_INTERFACE_STANDARD BusInterface)
{
    PIO_STACK_LOCATION IrpSp;
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_OBJECT Top;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    RtlZeroMemory(BusInterface, sizeof(*BusInterface));
    Top = IoGetAttachedDeviceReference(PhysicalDeviceObject);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IrpSp = IoGetNextIrpStackLocation(Irp);
    IrpSp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    IrpSp->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    IrpSp->Parameters.QueryInterface.Size = sizeof(*BusInterface);
    IrpSp->Parameters.QueryInterface.Version = 1;
    IrpSp->Parameters.QueryInterface.Interface = (PINTERFACE)BusInterface;
    IrpSp->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Top, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    ObDereferenceObject(Top);
    return Status;
}

static PDMA_ADAPTER NTAPI
HalpArm64GetDmaAdapter(
    _In_ PVOID Context,
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _Out_ PULONG NumberOfMapRegisters)
{
    BUS_INTERFACE_STANDARD BusInterface;
    PADAPTER_OBJECT AdapterObject;
    PDMA_ADAPTER DmaAdapter;

    if (Context != NULL && KeGetCurrentIrql() == PASSIVE_LEVEL &&
        NT_SUCCESS(HalpArm64QueryBusInterface(Context, &BusInterface)) && BusInterface.GetDmaAdapter != NULL)
    {
        DmaAdapter = BusInterface.GetDmaAdapter(BusInterface.Context, DeviceDescription, NumberOfMapRegisters);
        if (BusInterface.InterfaceDereference != NULL)
            BusInterface.InterfaceDereference(BusInterface.Context);
        return DmaAdapter;
    }

    AdapterObject = HalGetAdapter(DeviceDescription, NumberOfMapRegisters);
    return AdapterObject ? &AdapterObject->DmaHeader : NULL;
}

/*
 * HalGetBusData - Read PCI configuration space on ARM64
 *
 * This function reads data from PCI configuration space. On ARM64, all PCI
 * configuration access is performed through ECAM (Enhanced Configuration
 * Access Mechanism) as there is no legacy CF8/CFC port mechanism.
 *
 * Parameters:
 *   BusDataType - Type of bus data (must be PCIConfiguration for PCI)
 *   BusNumber   - PCI bus number (0-255)
 *   SlotNumber  - Encoded device and function number (PCI_SLOT_NUMBER)
 *   Buffer      - Buffer to receive the configuration data
 *   Length      - Number of bytes to read
 *
 * Returns:
 *   Number of bytes successfully read, or 0 on failure.
 *
 * ECAM Address Calculation:
 *   Config Address = ECAM_BASE + (Bus << 20) + (Device << 15) + (Function << 12) + Register
 */
ULONG
NTAPI
HalGetBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    /* HalGetBusData reads from offset 0 */
    return HalGetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0, Length);
}

/*
 * HalGetPciConfigDataByOffset - Read one PCI segment's configuration space
 *
 * This function reads data from PCI configuration space starting at a specific
 * offset. On ARM64, ECAM provides access to the full 4KB PCIe extended
 * configuration space (not just the 256-byte legacy space).
 *
 * Parameters:
 *   Segment     - PCI segment number
 *   BusNumber   - PCI bus number (0-255)
 *   SlotNumber  - Encoded device and function number (PCI_SLOT_NUMBER)
 *   Buffer      - Buffer to receive the configuration data
 *   Offset      - Byte offset within configuration space (0-4095)
 *   Length      - Number of bytes to read
 *
 * Returns:
 *   Number of bytes successfully read, or 0 on failure.
 *
 * Notes:
 *   - ARM64 memory model requires explicit barriers for MMIO ordering.
 *     The ECAM access functions use READ_REGISTER_xxx which includes
 *     the necessary memory barriers.
 *   - The full 4KB PCIe extended configuration space is accessible.
 */
ULONG
NTAPI
HalGetPciConfigDataByOffset(
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PCI_SLOT_NUMBER PciSlot;

    /* Validate parameters */
    if (Buffer == NULL || Length == 0)
    {
        return 0;
    }

    /* Validate bus number (0-255) */
    if (BusNumber > 0xFF)
    {
        DPRINT1("[arm64][HAL] HalGetPciConfigDataByOffset: invalid bus %lu\n", BusNumber);
        RtlFillMemory(Buffer, Length, 0xFF);
        return Length;
    }

    /* Validate offset (0-4095 for PCIe extended config space) */
    if (Offset >= 0x1000)
    {
        DPRINT1("[arm64][HAL] HalGetPciConfigDataByOffset: invalid offset 0x%lx\n", Offset);
        RtlFillMemory(Buffer, Length, 0xFF);
        return Length;
    }

    /* Clamp length to not exceed config space boundary */
    if ((Offset + Length) > 0x1000)
    {
        Length = 0x1000 - Offset;
    }

    /* Convert SlotNumber to PCI_SLOT_NUMBER union */
    PciSlot.u.AsULONG = SlotNumber;

    /*
     * Use the firmware-published memory-mapped config-space backend.
     * Prefer MCFG when present, otherwise use ACPI root-bridge _CBA.
     */
    if (HalpArm64AccessPciConfigSpace(FALSE,                  /* Read */
                                      Segment,
                                      BusNumber,
                                      PciSlot,
                                      Buffer,
                                      Offset,
                                      Length))
    {
        /*
         * ARM64 FIX: Apply ACPI _PRT interrupt routing translation.
         *
         * On ARM64 with ACPI, firmware often does not program the InterruptLine
         * field in PCI config space (leaving it as 0x00 or 0xFF). The actual
         * interrupt routing is described by ACPI _PRT tables.
         *
         * If we read the PCI common header (offset 0, length >= 0x40), we need
         * to check if InterruptLine is unassigned and look up the correct GSI
         * from the ACPI _PRT callback registered by the ACPI driver.
         *
         * This is critical for VirtIO and other PCI devices to work on ARM64.
         */
        if (Offset == 0 && Length >= PCI_COMMON_HDR_LENGTH && HalpArm64PciRouteQueryCallback)
        {
            PPCI_COMMON_CONFIG PciConfig = (PPCI_COMMON_CONFIG)Buffer;
            UCHAR Pin = PciConfig->u.type0.InterruptPin;
            UCHAR Line = PciConfig->u.type0.InterruptLine;

            /* Check if device has an interrupt pin but InterruptLine is unassigned */
            if (Pin != 0 && Pin <= 4 && (Line == 0 || Line == 0xFF))
            {
                ULONG Gsi;
                UCHAR Polarity;
                UCHAR Trigger;
                USHORT RouteSegment;

                RouteSegment = (Segment == HALP_ACPI_SEGMENT_ANY) ?
                    HalpArm64ResolvePciSegment((UCHAR)BusNumber) : Segment;

                /* Query ACPI _PRT for the correct GSI, answering from the
                 * cache when this function's routing has been resolved before. */
                if (HalpArm64QueryPciRouteCached(
                        RouteSegment,
                        (UCHAR)BusNumber,
                        (UCHAR)PciSlot.u.bits.DeviceNumber,
                        (UCHAR)PciSlot.u.bits.FunctionNumber,
                        Pin,
                        &Gsi,
                        &Polarity,
                        &Trigger))
                {
                    /*
                     * Found a _PRT entry. Update InterruptLine with the GSI.
                     * Note: InterruptLine is 8-bit, so clamp GSI if needed.
                     */
                    UCHAR NewLine = (Gsi <= 0xFF) ? (UCHAR)Gsi : 0xFF;
                    PciConfig->u.type0.InterruptLine = NewLine;

                    DPRINT("[arm64][PCI] Bus=%lu Dev=%lu Func=%lu Pin=%c: "
                            "_PRT GSI=%lu -> InterruptLine=0x%02X\n",
                            BusNumber,
                            (ULONG)PciSlot.u.bits.DeviceNumber,
                            (ULONG)PciSlot.u.bits.FunctionNumber,
                            (CHAR)('A' + Pin - 1),
                            Gsi,
                            NewLine);
                }
            }
        }

        return Length;
    }

    /*
     * ECAM access failed. Fill buffer with 0xFF to indicate no device present.
     * This is consistent with PCI spec behavior for non-existent devices.
     */
    RtlFillMemory(Buffer, Length, 0xFF);
    return Length;
}

ULONG
NTAPI
HalGetBusDataByOffset(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (BusDataType != PCIConfiguration)
    {
        DPRINT1("[arm64][HAL] HalGetBusDataByOffset: unsupported BusDataType %u\n",
                BusDataType);
        return 0;
    }

    return HalGetPciConfigDataByOffset(HALP_ACPI_SEGMENT_ANY,
                                       BusNumber,
                                       SlotNumber,
                                       Buffer,
                                       Offset,
                                       Length);
}

ARC_STATUS
NTAPI
HalGetEnvironmentVariable(
    _In_ PCH Variable,
    _In_ USHORT ValueLength,
    _Out_writes_bytes_(ValueLength) PCH Value)
{
    UNREFERENCED_PARAMETER(Variable);
    UNREFERENCED_PARAMETER(ValueLength);
    UNREFERENCED_PARAMETER(Value);
    return ENOENT;
}

/*
 * ARM64 interrupt vector allocation table.
 * Tracks which INTID -> IRQL mappings have been allocated.
 * For SPIs (32-1019), we map to device IRQLs (3-12).
 */
#define HAL_ARM64_SPI_BASE          32
#define HAL_ARM64_SPI_MAX           1020
#define HAL_ARM64_DEVICE_IRQL_MIN   3       /* DISPATCH_LEVEL + 1 */
#define HAL_ARM64_DEVICE_IRQL_MAX   12      /* CLOCK_LEVEL - 1 */
#define HAL_ARM64_DEVICE_IRQL_COUNT (HAL_ARM64_DEVICE_IRQL_MAX - HAL_ARM64_DEVICE_IRQL_MIN + 1)

static KIRQL HalpArm64IntIdToIrql[HAL_ARM64_CONTROLLER_INTID_MAX];
static KSPIN_LOCK HalpArm64VectorLock;
static BOOLEAN HalpArm64VectorLockInit = FALSE;

/*
 * Map GIC INTID to Windows IRQL for device interrupts.
 *
 * On ARM64, the GIC INTID is used directly as the "vector" since there's
 * no IDT indirection like on x86. The IRQL is computed to spread device
 * interrupts across the available device IRQL range (3-12).
 *
 * SPIs 32-1019 are mapped to IRQLs 3-12 using a simple hash to distribute
 * interrupts across priority levels. This prevents all device interrupts
 * from running at the same IRQL and allows some priority differentiation.
 */
static KIRQL
HalpArm64ComputeDeviceIrql(
    _In_ ULONG IntId)
{
    ULONG Range;

    /* SGIs (0-15) and PPIs (16-31) have fixed IRQLs */
    if (IntId < HAL_ARM64_SPI_BASE)
    {
        /* PPIs like timer run at CLOCK_LEVEL, SGIs at their designated levels */
        if (IntId < 16)
            return IPI_LEVEL; /* SGIs */
        else
            return CLOCK_LEVEL; /* PPIs including timer */
    }

    /* SPIs: distribute across device IRQL range */
    Range = IntId - HAL_ARM64_SPI_BASE;
    return (KIRQL)(HAL_ARM64_DEVICE_IRQL_MIN +
                   (Range % HAL_ARM64_DEVICE_IRQL_COUNT));
}

/*
 * HalGetInterruptVector - Translate bus interrupt to system vector
 *
 * Translates a bus-relative interrupt (from ACPI) to a system interrupt
 * vector (GIC INTID) with appropriate IRQL and processor affinity.
 */
ULONG
NTAPI
HalGetInterruptVector(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ ULONG BusInterruptLevel,
    _In_ ULONG BusInterruptVector,
    _Out_ PKIRQL Irql,
    _Out_ PKAFFINITY Affinity)
{
    ULONG Gsi;
    ULONG Vector;
    KIRQL DeviceIrql;
    KIRQL OldIrql = PASSIVE_LEVEL;
    UCHAR IntPolarity = 0;
    UCHAR IntTrigger = 0;
    PHALP_ARM64_INT_OVERRIDE_ENTRY Override;
    BOOLEAN IsNmi;
    UNREFERENCED_PARAMETER(BusNumber);
    UNREFERENCED_PARAMETER(BusInterruptVector);

    /*
     * On ARM64 with ACPI, BusInterruptLevel contains the GSI.
     * Check for interrupt source overrides from MADT for platform devices.
     */
    Gsi = BusInterruptLevel;

    if (InterfaceType == Internal || InterfaceType == Isa)
    {
        if (BusInterruptLevel < 256)
        {
            Override = HalpArm64GetIntOverrideForIrq(0, (UCHAR)BusInterruptLevel);
            if (Override)
            {
                DPRINT("[arm64] HalGetInterruptVector: Override IRQ %lu -> GSI %lu\n",
                       BusInterruptLevel, Override->GlobalSystemInterrupt);
                Gsi = Override->GlobalSystemInterrupt;
                IntPolarity = Override->Polarity;
                IntTrigger = Override->TriggerMode;
            }
        }
    }

    /*
     * Legacy bus line interrupts are distributor interrupts on ARM64. ACPI/QEMU
     * may describe PCI INTA as GSI 0, and storage drivers can still ask for ISA
     * IRQ 14/15. Translating those values as CPU-local INTIDs returns SGI/PPI
     * vectors, so the resource connect path appears to succeed while no device
     * interrupt can be delivered. Move legacy bus IRQs into the SPI range before
     * the common GSI helper; keep Internal interrupts on the CPU-local path.
     */
    if (((InterfaceType == PCIBus) ||
         (InterfaceType == Isa) ||
         (InterfaceType == PNPISABus)) &&
        (Gsi < HAL_ARM64_SPI_BASE))
    {
        DPRINT("[arm64] HalGetInterruptVector: legacy GSI %lu -> SPI INTID %lu\n",
               Gsi, Gsi + HAL_ARM64_SPI_BASE);
        Gsi += HAL_ARM64_SPI_BASE;
    }

    /* Translate GSI to GIC INTID, applying SystemVectorBase */
    Vector = HalpArm64TranslateGsiToIntId(Gsi, &IntPolarity, &IntTrigger);
    if (Vector == (ULONG)-1)
    {
        DPRINT1("[arm64] HalGetInterruptVector: Failed to translate GSI %lu\n", Gsi);
        if (Irql) *Irql = PASSIVE_LEVEL;
        if (Affinity) *Affinity = 0;
        return 0;
    }

    if (HalpSecondaryIsIntId(Vector))
    {
        DeviceIrql = HalpSecondaryIrql(Vector);
        if (Irql) *Irql = DeviceIrql;
        if (Affinity) *Affinity = HalpArm64DeviceInterruptAffinity();
        return Vector;
    }

    /* Check if this is an NMI source */
    IsNmi = HalpArm64IsNmiSource(Gsi);

    /* Validate the interrupt ID */
    if (Vector >= HAL_ARM64_SPI_MAX && Vector < HAL_ARM64_LPI_BASE &&
        !(HalpArm64InterruptController && Vector < HalpArm64InterruptController->IntIdLimit))
    {
        DPRINT1("[arm64] HalGetInterruptVector: Invalid INTID %lu (GSI %lu)\n", Vector, Gsi);
        if (Irql) *Irql = PASSIVE_LEVEL;
        if (Affinity) *Affinity = 0;
        return 0;
    }

    /* For LPIs (MSI/MSI-X) */
    if (Vector >= HAL_ARM64_LPI_BASE)
    {
        if (HalpGicItsEnabled && HalpGicLpiCount &&
            Vector < (HAL_ARM64_LPI_BASE + HalpGicLpiCount))
        {
            DeviceIrql = HAL_ARM64_DEVICE_IRQL_MIN +
                         ((Vector - HAL_ARM64_LPI_BASE) % HAL_ARM64_DEVICE_IRQL_COUNT);
            if (Irql) *Irql = DeviceIrql;
            if (Affinity) *Affinity = HalpArm64DeviceInterruptAffinity();
            DPRINT("[arm64] HalGetInterruptVector: LPI GSI=%lu Vector=%lu IRQL=%u\n",
                   Gsi, Vector, DeviceIrql);
            return Vector;
        }
        else if (HalpGicMsiPresent)
        {
            /* GICv2m MSI frame fallback - use SPIs for MSI */
            ULONG SpiOffset = Vector - HAL_ARM64_LPI_BASE;
            if (SpiOffset < HalpGicMsiSpiCount)
            {
                Vector = HalpGicMsiSpiBase + SpiOffset;
                DeviceIrql = HAL_ARM64_DEVICE_IRQL_MIN +
                             (SpiOffset % HAL_ARM64_DEVICE_IRQL_COUNT);
                if (Irql) *Irql = DeviceIrql;
                if (Affinity) *Affinity = HalpArm64DeviceInterruptAffinity();
                DPRINT("[arm64] HalGetInterruptVector: MSI via GICv2m SPI=%lu\n", Vector);
                return Vector;
            }
        }
        DPRINT1("[arm64] HalGetInterruptVector: LPI %lu but no MSI support\n", Vector);
        if (Irql) *Irql = PASSIVE_LEVEL;
        if (Affinity) *Affinity = 0;
        return 0;
    }

    /* Initialize lock if needed */
    if (!HalpArm64VectorLockInit)
    {
        KeInitializeSpinLock(&HalpArm64VectorLock);
        HalpArm64VectorLockInit = TRUE;
        RtlZeroMemory(HalpArm64IntIdToIrql, sizeof(HalpArm64IntIdToIrql));
    }

    /* Compute IRQL - NMI sources get highest priority */
    if (IsNmi)
    {
        DeviceIrql = HIGH_LEVEL;
        DPRINT("[arm64] HalGetInterruptVector: NMI GSI=%lu Vector=%lu\n", Gsi, Vector);
    }
    else
    {
        DeviceIrql = HalpArm64ComputeDeviceIrql(Vector);
    }

    /* Track the allocation */
    if (Vector < HalpArm64DeviceIntIdLimit())
    {
        KeAcquireSpinLock(&HalpArm64VectorLock, &OldIrql);
        if (HalpArm64IntIdToIrql[Vector] == 0)
        {
            HalpArm64IntIdToIrql[Vector] = DeviceIrql;
        }
        else
        {
            /* Already allocated - return existing IRQL for consistency */
            DeviceIrql = HalpArm64IntIdToIrql[Vector];
        }
        KeReleaseSpinLock(&HalpArm64VectorLock, OldIrql);
    }

    /* Set output parameters */
    if (Irql)
    {
        *Irql = DeviceIrql;
    }

    if (Affinity)
    {
        /*
         * Set processor affinity based on interrupt type:
         * - SGIs/PPIs (0-31): Per-CPU, bind to current processor
         * - SPIs (32-1019): Shared, can target any processor
         */
        if (Vector < 32)
        {
            *Affinity = 1ULL << KeGetCurrentProcessorNumber();
        }
        else
        {
            *Affinity = HalpArm64DeviceInterruptAffinity();
        }
    }

    DPRINT("[arm64] HalGetInterruptVector: %s GSI=%lu -> Vector=%lu IRQL=%u Aff=%lx\n",
           InterfaceType == PCIBus ? "PCI" : (InterfaceType == Internal ? "Internal" : "Other"),
           Gsi, Vector, (ULONG)DeviceIrql, (ULONG)(Affinity ? *Affinity : 0));

    return Vector;
}

ULONG
FASTCALL
HalGetInterruptSource(VOID)
{
    /* Acknowledge the pending interrupt (ICC_IAR1_EL1 on GICv3 / GICC_IAR on GICv2); 1023 = spurious. */
    return HalpGicAcknowledgeInterrupt();
}

/*
 * HalSetGicPriorityMask - Set GIC interrupt priority mask for IRQL-based filtering
 *
 * CRITICAL GIC SEMANTICS (CORRECTED):
 * ====================================
 * The GIC Priority Mask Register (ICC_PMR_EL1 / GICC_PMR) filters interrupts based
 * on their assigned priority. The GIC signals an interrupt if and only if:
 *
 *   interrupt_priority < PMR
 *
 * In other words, PMR is a THRESHOLD:
 *   - Lower PMR value = MORE RESTRICTIVE (blocks more interrupts)
 *   - Higher PMR value = MORE PERMISSIVE (allows more interrupts)
 *
 * GIC Priority Assignment (lower numeric value = higher urgency):
 *   0x10 = IPI_LEVEL (14) - Inter-processor interrupts
 *   0x20 = CLOCK_LEVEL (13) - Timer/scheduler tick
 *   0x30 = DEVICE_LEVEL (12) - Highest-priority device
 *   0x40 = DEVICE_LEVEL (11)
 *   ...
 *   0xC0 = DEVICE_LEVEL (3) - Lowest-priority device
 *
 * Windows IRQL Semantics (higher IRQL = more restrictive):
 *   IRQL 0-2 (PASSIVE/DISPATCH): Hardware IRQs remain available
 *   IRQL 3-12 (DEVICE): Block this device level and below, allow higher-priority devices + timer + IPI
 *   IRQL 13 (CLOCK): Block all devices, allow IPI only
 *   IRQL 14 (IPI): Block everything except "NMI-like" events
 *   IRQL 15 (HIGH): Block everything (DAIF.I=1 + PMR=0x00)
 *
 * CORRECT PMR MAPPING TABLE:
 * ==========================
 * IRQL | Windows Semantics                  | Allowed Priorities | PMR Value
 * -----|------------------------------------|--------------------|----------
 *  0   | Allow all interrupts               | 0x10-0xC0          | 0xFF
 *  1   | Allow all but the APC software int | 0x10-0xC0          | 0xE0
 *  2   | Allow all but APC/DPC software ints| 0x10-0xC0          | 0xD0
 *  3   | Allow devices 4-12, timer, IPI     | 0x10-0xB0          | 0xC0
 *  4   | Allow devices 5-12, timer, IPI     | 0x10-0xA0          | 0xB0
 *  5   | Allow devices 6-12, timer, IPI     | 0x10-0x90          | 0xA0
 *  6   | Allow devices 7-12, timer, IPI     | 0x10-0x80          | 0x90
 *  7   | Allow devices 8-12, timer, IPI     | 0x10-0x70          | 0x80
 *  8   | Allow devices 9-12, timer, IPI     | 0x10-0x60          | 0x70
 *  9   | Allow devices 10-12, timer, IPI    | 0x10-0x50          | 0x60
 *  10  | Allow devices 11-12, timer, IPI    | 0x10-0x40          | 0x50
 *  11  | Allow device 12, timer, IPI        | 0x10-0x30          | 0x40
 *  12  | Allow timer, IPI only              | 0x10-0x20          | 0x30
 *  13  | Allow IPI only                     | 0x10               | 0x20
 *  14  | Allow "NMI" only (priorities < 10) | 0x00-0x0F          | 0x10
 *  15  | Block everything (DAIF.I=1)        | none               | 0x00
 *
 * Example: At IRQL=13 (CLOCK_LEVEL), we want to allow IPI (priority 0x10) but
 * block timer (priority 0x20) and all devices (priorities 0x30-0xC0).
 * So we set PMR=0x20, which allows only priorities < 0x20, i.e., 0x00-0x1F.
 *
 * This FIXES the previous implementation which had the semantics backwards and
 * would cause deadlocks when waiting for timer interrupts at DISPATCH_LEVEL.
 */
static UCHAR HalpArm64PmrShadow[MAXIMUM_PROCESSORS];

static
VOID
HalpArm64SetPmrExact(
    _In_ KIRQL Irql)
{
    ULONG Cpu = KeGetCurrentProcessorNumber();
    UCHAR Priority;

    /* GIC-less platforms emulate the priority mask in software. */
    if (HalpArm64InterruptController)
    {
        HalpArm64InterruptController->SetPriorityMask(Irql);
        return;
    }

    if (Irql > HIGH_LEVEL)
    {
        Irql = HIGH_LEVEL;
    }

    Priority = HalpArm64IrqlToPmr[Irql];

    /*
     * Write the priority mask to the GIC.
     * For GICv3, we use ICC_PMR_EL1 system register.
     * For GICv2, we use GICC_PMR MMIO register.
     */
    if (HalpGicUseSysRegs)
    {
        HalpWriteIccPmr(Priority);
    }
    else
    {
        if (HalpGiccBase != 0)
        {
            *HalpMmio((ULONG_PTR)HalpGiccBase, GICC_PMR) = Priority;
            /* Memory barrier to ensure PMR write completes */
            ARM64_DSB(SY);
        }
    }
    ARM64_ISB();

    if (Cpu < MAXIMUM_PROCESSORS)
    {
        HalpArm64PmrShadow[Cpu] = (UCHAR)(Irql + 1);
    }
}

VOID
FASTCALL
HalSetGicPriorityMask(
    _In_ KIRQL Irql)
{
    ULONG Cpu;
    ULONG64 Daif;

    Daif = ARM64_READ_SYSREG(DAIF);
    ARM64_DAIFSET(3);
    Cpu = KeGetCurrentProcessorNumber();

    if (Irql > HIGH_LEVEL)
    {
        Irql = HIGH_LEVEL;
    }

    if (Cpu < MAXIMUM_PROCESSORS)
    {
        UCHAR Shadow;

        if (HalpArm64DeferredCount[Cpu] != 0)
        {
            HalpArm64UndeferInterrupts(Cpu, Irql);
        }

        if ((Irql <= DISPATCH_LEVEL) && (HalpArm64DroppedLpiCount[Cpu] != 0) && !HalpArm64LpiFlushing[Cpu])
        {
            HalpArm64FlushDroppedLpis(Cpu);
        }

        Shadow = HalpArm64PmrShadow[Cpu];
        if ((Shadow != 0) && (Shadow <= (UCHAR)(Irql + 1)))
        {
            ARM64_WRITE_SYSREG(DAIF, Daif);
            return;
        }
    }

    HalpArm64SetPmrExact(Irql);
    ARM64_WRITE_SYSREG(DAIF, Daif);
}

/*
 * HalGetGicPriorityMask - Read current GIC interrupt priority mask
 *
 * Returns the current ICC_PMR_EL1/GICC_PMR value for debugging.
 *
 * IMPORTANT: Return type is ULONG to match hal.spec declaration and
 * ARM64 fastcall ABI. The internal PMR value is a byte, but we cast
 * to ULONG for ABI compliance (fastcall returns in W0/X0 register).
 */
ULONG
FASTCALL
HalGetGicPriorityMask(VOID)
{
    if (HalpArm64InterruptController)
    {
        return HalpArm64InterruptController->GetPriorityMask();
    }

    if (HalpGicUseSysRegs)
    {
        return (ULONG)HalpReadIccPmr();
    }
    else
    {
        if (HalpGiccBase != 0)
        {
            return (ULONG)*HalpMmio((ULONG_PTR)HalpGiccBase, GICC_PMR);
        }
    }
    return 0xFF;
}

VOID
NTAPI
HalInitializeProcessor(
    _In_ ULONG ProcessorNumber,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    /*
     * On GIC-less platforms the backend owns all per-CPU interrupt setup.
     * The BSP installs the backend inside HalpArm64SelectGicInterface()
     * below and is initialized again from Phase0Initialize(); APs take
     * this early exit (their ICC system registers and GICR do not exist).
     */
    if (HalpArm64InterruptController)
    {
        HalpArm64InterruptController->InitializeProcessor(ProcessorNumber);
        return;
    }

    HalpArm64SelectGicInterface(LoaderBlock);

    if (HalpGicUseSysRegs)
    {

        /* GIC-v3: Find and use per-CPU redistributor */
        if (ProcessorNumber < RTL_NUMBER_OF(HalpGicrCpuBase) &&
            !HalpGicrCpuBase[ProcessorNumber] &&
            HalpGicrRegionBase)
        {
            ULONG_PTR Base = HalpArm64FindGicrForMpidr(HalpReadMpidr());
            if (Base)
                HalpGicrCpuBase[ProcessorNumber] = Base;
        }
        HalpInitGicRedistributor(ProcessorNumber);

        /*
         * GICv3 CPU interface init for APs.
         *
         * The BSP's CPU interface (ICC_SRE, ICC_PMR, ICC_BPR1, ICC_IGRPEN1)
         * is configured in HalInitSystem Phase 0/1. But those are per-CPU
         * system registers, so APs start with defaults:
         *   - ICC_PMR = 0 (all interrupts masked by priority)
         *   - ICC_BPR1 = default
         *   - ICC_IGRPEN1 = 0 (Group 1 interrupts DISABLED)
         *
         * Without this, APs cannot receive ANY interrupts (including SGI IPI
         * for debugger freeze), causing KxFreezeExecution to hang forever
         * in KiArm64WaitForFrozenTargets.
         *
         * Unlike the BSP, we can enable IGRPEN1 immediately because by the
         * time APs start, the system is past Phase 1 (MM initialized,
         * interrupt handlers registered).
         */
        if (ProcessorNumber > 0)
        {
            ULONG Sre;

            /* Ensure system register interface is enabled */
            Sre = HalpReadIccSre();
            Sre |= 0x1; /* SRE = 1 */
            HalpWriteIccSre(Sre);
            ARM64_ISB();

            HalpArm64SetPmrExact(HIGH_LEVEL);

            /* Binary point = 0 for finest priority grouping */
            HalpWriteIccBpr1(0);

            /* Enable Group 1 interrupt delivery */
            HalpWriteIccIgrpen1(1);

            ARM64_DSB(SY);
            ARM64_ISB();
        }
    }
    else
    {

        HalpGicv2RegisterCpuTarget(ProcessorNumber);

        /*
         * GIC-v2: Initialize the per-CPU GICC (CPU interface) for this processor.
         *
         * Unlike GIC-v3 which has per-CPU redistributors with dedicated registers,
         * GIC-v2 has a single distributor (GICD) and a per-CPU CPU interface (GICC).
         * The GICC is at the same address for all CPUs but each CPU sees its own
         * interface (the hardware routes based on the accessing CPU's ID).
         *
         * The BSP already configured the distributor's SGI/PPI bank in HalInitSystem.
         * Here we just need to enable this CPU's interface.
         */
        if ((ProcessorNumber != 0) && (HalpGiccBase != 0))
        {
            ULONG GiccCtlr = HalpGicv2ForceGroup0 ? 0x1 : 0x3;

            /*
             * Bring the AP up with all priorities masked, exactly like the
             * GICv3 path above (PMR == HalpArm64IrqlToPmr[HIGH_LEVEL]). Route it
             * through HalpArm64SetPmrExact so the per-CPU PMR shadow stays in
             * sync with the hardware; a raw GICC_PMR write would leave the
             * shadow stale. The AP stays masked until KiInitializeKernel raises
             * to HIGH_LEVEL and the idle loop lowers to DISPATCH_LEVEL, at which
             * point the tracked IRQL and the GIC mask are realigned before any
             * interrupt is allowed to fire.
             */
            *HalpMmio((ULONG_PTR)HalpGiccBase, GICC_BPR) = 0x0;
            /* Mask all priorities BEFORE enabling the CPU interface: otherwise a
             * pending (or firmware-left-permissive) interrupt could be taken in
             * the window between the GICC_CTLR enable and the PMR being set. */
            HalpArm64SetPmrExact(HIGH_LEVEL);
            *HalpMmio((ULONG_PTR)HalpGiccBase, GICC_CTLR) = GiccCtlr;

            HalpArm64ProgramSgiPriorities();

            /* Memory barrier to ensure GICC configuration takes effect */
            ARM64_DSB(SY);
            ARM64_ISB();
        }
        else
        {
        }
    }

    /* Initialize ITS tables for this CPU if available */
    if (HalpGicItsInitialized && HalpGicItsEnabled &&
        ProcessorNumber < RTL_NUMBER_OF(HalpGicItsCollectionMapped))
    {
        HalpGicItsCollectionMapped[ProcessorNumber] = FALSE;
        if (!HalpGicItsEnsureCollection(ProcessorNumber))
        {
        }
    }
}

BOOLEAN
NTAPI
HalMakeBeep(
    _In_ ULONG Frequency)
{
    UNREFERENCED_PARAMETER(Frequency);
    UNIMPLEMENTED_STUB();
    return FALSE;
}

VOID
NTAPI
HalProcessorIdle(VOID)
{
    const HAL_ARM64_PROCESSOR_IDLE *Idle = HalpArm64ProcessorIdle;

    HalSetGicPriorityMask(KeGetCurrentIrql());
    if (Idle)
    {
        Idle->Idle();
        return;
    }
    ARM64_DSB(SY);
    ARM64_ISB();
    ARM64_WFI();
}

#define HAL_ARM64_RTC_EARLIEST_SECONDS 1767225600UL
#define HAL_ARM64_PL031_PHYSICAL_ADDRESS 0x09010000ULL
#define HAL_ARM64_PL031_RTCLR 0x008

static KSPIN_LOCK HalpArm64SoftClockLock;
static BOOLEAN HalpArm64SoftClockSet;
static LONGLONG HalpArm64SoftClockTime;
static ULONGLONG HalpArm64SoftClockCount;

static
VOID
HalpArm64QuerySoftClock(
    _Out_ PLARGE_INTEGER Time)
{
    ULONGLONG Frequency, Ticks;
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&HalpArm64SoftClockLock);
    Frequency = HalpReadCntfrq();
    Ticks = HalpReadCntvct() - HalpArm64SoftClockCount;
    if (HalpArm64SoftClockSet)
        Time->QuadPart = HalpArm64SoftClockTime;
    else
        RtlSecondsSince1970ToTime(HAL_ARM64_RTC_EARLIEST_SECONDS, Time);
    KeReleaseSpinLockFromDpcLevel(&HalpArm64SoftClockLock);
    KeLowerIrql(OldIrql);

    ASSERT(Frequency != 0);
    if (Frequency)
        Time->QuadPart += (LONGLONG)((Ticks / Frequency) * 10000000ULL + ((Ticks % Frequency) * 10000000ULL) / Frequency);
}

static
VOID
HalpArm64SetSoftClock(
    _In_ PLARGE_INTEGER Time)
{
    KIRQL OldIrql;

    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&HalpArm64SoftClockLock);
    HalpArm64SoftClockTime = Time->QuadPart;
    HalpArm64SoftClockCount = HalpReadCntvct();
    HalpArm64SoftClockSet = TRUE;
    KeReleaseSpinLockFromDpcLevel(&HalpArm64SoftClockLock);
    KeLowerIrql(OldIrql);
}

static
BOOLEAN
HalpArm64FindPl031(
    _Out_ PPHYSICAL_ADDRESS Address)
{
    static const PCSTR Compatibles[] = { "arm,pl031" };
    const VOID *Blob;
    FDT Fdt;
    ULONGLONG Base, Size;
    ULONG BlobSize, Node, Parent, Match;

    /*
     * 0x09010000 is the PL031 address on QEMU's "virt" machine, but it is
     * ordinary RAM on systems such as Raspberry Pi.  Only touch it after a
     * positive match for the QEMU FADT; probing this address on an arbitrary
     * ARM64 platform can turn RAM contents into a bogus wall clock.
     */
    if (HaliGetCachedAcpiTable(FADT_SIGNATURE, "BOCHS", "BXPC") != NULL)
    {
        Address->QuadPart = HAL_ARM64_PL031_PHYSICAL_ADDRESS;
        return TRUE;
    }

    if (!HalpArm64GetDeviceTree(&Blob, &BlobSize) || !Blob || !FdtOpen(Blob, BlobSize, &Fdt) ||
        !HalpArm64FindDeviceTreeNode(&Fdt, Compatibles, RTL_NUMBER_OF(Compatibles), &Node, &Parent, &Match) ||
        !FdtReadReg(&Fdt, Node, Parent, 0, &Base, &Size) ||
        !FdtTranslateAddress(&Fdt, Parent, &Base) ||
        (Base == 0))
    {
        return FALSE;
    }

    Address->QuadPart = (LONGLONG)Base;
    return TRUE;
}

static const HAL_ARM64_REAL_TIME_CLOCK *volatile HalpArm64RealTimeClock;
static EX_RUNDOWN_REF HalpArm64RealTimeClockRundown;

VOID NTAPI ExUpdateSystemTimeFromCmos(_In_ BOOLEAN UpdateInterruptTime, _In_ ULONG MaxSepInSeconds);
VOID FASTCALL ExfReInitializeRundownProtection(_Inout_ PEX_RUNDOWN_REF RunRef);
BOOLEAN FASTCALL ExfAcquireRundownProtection(_Inout_ PEX_RUNDOWN_REF RunRef);
VOID FASTCALL ExfReleaseRundownProtection(_Inout_ PEX_RUNDOWN_REF RunRef);
VOID FASTCALL ExfWaitForRundownProtectionRelease(_Inout_ PEX_RUNDOWN_REF RunRef);

NTSTATUS
NTAPI
HalArm64RegisterRealTimeClock(
    _In_ const HAL_ARM64_REAL_TIME_CLOCK *Clock)
{
    const HAL_ARM64_REAL_TIME_CLOCK *Previous;

    if (!Clock || !Clock->Query)
        return STATUS_INVALID_PARAMETER;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Previous = InterlockedCompareExchangePointer((PVOID volatile *)&HalpArm64RealTimeClock, (PVOID)Clock, NULL);
    if (Previous)
    {
        ASSERT(Previous != Clock);
        return STATUS_TOO_LATE;
    }

    DPRINT1("[arm64][HAL] Real time clock: %s\n", Clock->Name);
    ExUpdateSystemTimeFromCmos(FALSE, 0);
    return STATUS_SUCCESS;
}

VOID
NTAPI
HalArm64UnregisterRealTimeClock(
    _In_ const HAL_ARM64_REAL_TIME_CLOCK *Clock)
{
    const HAL_ARM64_REAL_TIME_CLOCK *Previous;

    ASSERT(Clock);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Previous = InterlockedCompareExchangePointer((PVOID volatile *)&HalpArm64RealTimeClock, NULL, (PVOID)Clock);
    ASSERT(Previous == Clock);
    if (Previous != Clock)
        return;

    ExfWaitForRundownProtectionRelease(&HalpArm64RealTimeClockRundown);
    ExfReInitializeRundownProtection(&HalpArm64RealTimeClockRundown);
}

static
BOOLEAN
HalpArm64QueryRegisteredClock(
    _Out_ PTIME_FIELDS TimeFields)
{
    const HAL_ARM64_REAL_TIME_CLOCK *Clock;
    NTSTATUS Status;

    if (!ExfAcquireRundownProtection(&HalpArm64RealTimeClockRundown))
        return FALSE;

    Clock = ReadPointerAcquire((PVOID volatile *)&HalpArm64RealTimeClock);
    Status = Clock ? Clock->Query(TimeFields) : STATUS_UNSUCCESSFUL;
    ExfReleaseRundownProtection(&HalpArm64RealTimeClockRundown);
    return NT_SUCCESS(Status);
}

static
BOOLEAN
HalpArm64SetRegisteredClock(
    _In_ PTIME_FIELDS TimeFields)
{
    const HAL_ARM64_REAL_TIME_CLOCK *Clock;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (!ExfAcquireRundownProtection(&HalpArm64RealTimeClockRundown))
        return FALSE;

    Clock = ReadPointerAcquire((PVOID volatile *)&HalpArm64RealTimeClock);
    if (Clock && Clock->Set)
        Status = Clock->Set(TimeFields);
    ExfReleaseRundownProtection(&HalpArm64RealTimeClockRundown);
    return NT_SUCCESS(Status);
}

BOOLEAN
NTAPI
HalQueryRealTimeClock(
    _Inout_ PTIME_FIELDS TimeFields)
{
    /*
     * ARM64 ACPI has no standard table describing the PL031 (the FADT carries
     * no RTC I/O ports for ARM), so QEMU's fixed address is used only after its
     * FADT identifies the platform. Resolve the base from an ARMH0011 device
     * once the HAL has an ACPI device-enumeration path.
     */
    PHYSICAL_ADDRESS Pl031Phys;
    PVOID Pl031Va;
    ULONG Seconds;
    LARGE_INTEGER SystemTime;

    if (HalpArm64QueryRegisteredClock(TimeFields))
        return TRUE;

    if (NT_SUCCESS(HalpEfiQueryTime(TimeFields)))
        return TRUE;

    if (HalpArm64FindPl031(&Pl031Phys))
    {
        Pl031Va = MmMapIoSpace(Pl031Phys, PAGE_SIZE, MmNonCached);
        if (Pl031Va)
        {
            Seconds = READ_REGISTER_ULONG((PULONG)Pl031Va);
            MmUnmapIoSpace(Pl031Va, PAGE_SIZE);
        }
        else
        {
            Seconds = 0;
        }
    }
    else
    {
        Seconds = 0;
    }

    /*
     * A board without the QEMU PL031, a failed mapping, or an uninitialized
     * device reports the baseline below rather than 1970.
     */
    if ((Seconds < HAL_ARM64_RTC_EARLIEST_SECONDS) || (Seconds == MAXULONG))
        HalpArm64QuerySoftClock(&SystemTime);
    else
        RtlSecondsSince1970ToTime(Seconds, &SystemTime);

    RtlTimeToTimeFields(&SystemTime, TimeFields);
    return TRUE;
}

ULONG
NTAPI
HalReadDmaCounter(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    UNREFERENCED_PARAMETER(AdapterObject);
    UNIMPLEMENTED_STUB();
    return 0;
}

#define HALP_ARM64_SCHEDULER_IPI_VECTOR 0xE01
#define HALP_ARM64_MAXIMUM_GROUPS       32

VOID
NTAPI
HalRequestIpi(
    _In_ IPI_TYPE IpiType,
    _In_opt_ PKAFFINITY_EX Affinity)
{
    NTSTATUS Status;

    Status = HalRequestIpiSpecifyVector(IpiType, Affinity, HALP_ARM64_SCHEDULER_IPI_VECTOR);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(HAL_INITIALIZATION_FAILED, 0x201, (ULONG_PTR)HalpArm64InterruptController, (ULONG_PTR)(LONG)Status, (ULONG_PTR)(LONG)IpiType);
}

NTSTATUS
NTAPI
HalRequestIpiSpecifyVector(
    _In_ IPI_TYPE IpiType,
    _In_opt_ PKAFFINITY_EX Affinity,
    _In_ ULONG Vector)
{
    KAFFINITY ActiveSet;
    KAFFINITY NonEmptySet;
    KAFFINITY TargetSet;
    ULONG Group;

    ActiveSet = KeQueryActiveProcessors();
    switch (IpiType)
    {
        case IpiAffinity:
            if (Affinity == NULL)
                return STATUS_INVALID_PARAMETER;

            TargetSet = KeQueryGroupAffinityEx(Affinity, 0);
            NonEmptySet = TargetSet;
            for (Group = 1; Group < HALP_ARM64_MAXIMUM_GROUPS; Group++)
                NonEmptySet |= KeQueryGroupAffinityEx(Affinity, (USHORT)Group);

            if (NonEmptySet == 0)
                return STATUS_INVALID_PARAMETER;
            break;

        case IpiAllButSelf:
            TargetSet = ActiveSet & ~((KAFFINITY)1 << KeGetCurrentProcessorNumber());
            break;

        case IpiAll:
            TargetSet = ActiveSet;
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

    if (Vector != HALP_ARM64_SCHEDULER_IPI_VECTOR)
        return STATUS_NOT_SUPPORTED;

    HalpArm64SendSgi(TargetSet & ActiveSet, HAL_ARM64_SGI_IPI);
    return STATUS_SUCCESS;
}

VOID
NTAPI
HalRequestDebugWakeIpi(
    _In_ KAFFINITY TargetSet)
{
    HalpArm64SendSgi(TargetSet, HAL_ARM64_SGI_FREEZE);
}

ARC_STATUS
NTAPI
HalSetEnvironmentVariable(
    _In_ PCH Variable,
    _In_ PCH Value)
{
    UNREFERENCED_PARAMETER(Variable);
    UNREFERENCED_PARAMETER(Value);
    return EACCES;
}

/*
 * ARM64 profiling support.
 *
 * There is no dedicated profile timer wired up, so profile samples are taken
 * from the periodic architected-timer clock interrupt (KiArm64TimerIsr) while at
 * least one profile source is active. The clock tick is the finest achievable
 * resolution; a coarser requested interval is honored by accumulation in
 * HalArm64ProfileSample, which the clock ISR calls once per tick.
 *
 * The kernel starts each source for its first profile and stops it when the
 * last profile is removed.
 */
static volatile LONG HalpArm64ProfileSources = 0;   /* bitmask of active KPROFILE_SOURCEs */
static ULONG HalpArm64ProfileInterval = HALP_ARM64_PROFILE_DEFAULT_INTERVAL;     /* requested interval, 100ns units */
static LONG HalpArm64ProfileAccum[MAXIMUM_PROCESSORS];

BOOLEAN
NTAPI
HalArm64ProfileSample(
    _In_ ULONG Increment)
{
    ULONG Cpu;

    if (HalpArm64ProfileSources == 0)
        return FALSE;

    Cpu = KeGetCurrentProcessorNumber();
    if (Cpu >= MAXIMUM_PROCESSORS)
        return FALSE;

    /* Honor the requested interval even when it is coarser than the clock tick. */
    HalpArm64ProfileAccum[Cpu] += (LONG)Increment;
    if (HalpArm64ProfileAccum[Cpu] >= (LONG)HalpArm64ProfileInterval)
    {
        HalpArm64ProfileAccum[Cpu] %= (LONG)HalpArm64ProfileInterval;
        return TRUE;
    }

    return FALSE;
}

ULONG_PTR
NTAPI
HalSetProfileInterval(
    _In_ ULONG_PTR Interval)
{
    /* The clock tick is the finest achievable resolution, and a timer
     * resolution request can shorten it to the 1 ms NT minimum that
     * HalSetTimeIncrement accepts. A tick longer than the interval yields one
     * sample per tick; longer intervals accumulate in HalArm64ProfileSample. */
    if (Interval < HALP_ARM64_PROFILE_MINIMUM_INTERVAL)
        Interval = HALP_ARM64_PROFILE_MINIMUM_INTERVAL;
    else if (Interval > HALP_ARM64_PROFILE_MAXIMUM_INTERVAL)
        Interval = HALP_ARM64_PROFILE_MAXIMUM_INTERVAL;

    HalpArm64ProfileInterval = (ULONG)Interval;
    return Interval;
}

BOOLEAN
NTAPI
HalSetRealTimeClock(
    _In_ PTIME_FIELDS TimeFields)
{
    PHYSICAL_ADDRESS Pl031Phys;
    LARGE_INTEGER Time;
    PVOID Pl031Va;
    ULONG Seconds;

    if (HalpArm64SetRegisteredClock(TimeFields))
        return TRUE;

    if (NT_SUCCESS(HalpEfiSetTime(TimeFields)))
        return TRUE;

    if (!RtlTimeFieldsToTime(TimeFields, &Time))
        return FALSE;

    if (HalpArm64FindPl031(&Pl031Phys))
    {
        /* PL031 (ARM DDI 0224): RTCLR loads the counter that RTCDR reports, in seconds. */
        if (!RtlTimeToSecondsSince1970(&Time, &Seconds))
            return FALSE;
        Pl031Va = MmMapIoSpace(Pl031Phys, PAGE_SIZE, MmNonCached);
        if (!Pl031Va)
            return FALSE;
        WRITE_REGISTER_ULONG((PULONG)((PUCHAR)Pl031Va + HAL_ARM64_PL031_RTCLR), Seconds);
        MmUnmapIoSpace(Pl031Va, PAGE_SIZE);
        return TRUE;
    }

    HalpArm64SetSoftClock(&Time);
    return TRUE;
}

ULONG
NTAPI
HalSetTimeIncrement(
    _In_ ULONG Increment)
{
    ULONG Maximum = KeQueryTimeIncrement();

    if (Increment < 5000)
        Increment = 5000;
    if (Increment > Maximum)
        Increment = Maximum;

    return Increment;
}

VOID
NTAPI
HalStartProfileInterrupt(
    _In_ KPROFILE_SOURCE ProfileSource)
{
    /* Sources >= 31 share the top bit. */
    ULONG Bit = ((ULONG)ProfileSource < 31) ? (ULONG)ProfileSource : 31;
    InterlockedOr(&HalpArm64ProfileSources, (LONG)(1u << Bit));
}

VOID
NTAPI
HalStopProfileInterrupt(
    _In_ KPROFILE_SOURCE ProfileSource)
{
    ULONG Bit = ((ULONG)ProfileSource < 31) ? (ULONG)ProfileSource : 31;
    InterlockedAnd(&HalpArm64ProfileSources, (LONG)~(1u << Bit));
}

VOID
FASTCALL
HalSweepDcache(VOID)
{
    ARM64_DSB(SY);
    ARM64_ISB();
}

VOID
FASTCALL
HalSweepIcache(VOID)
{
    ARM64_IC_ALL(IALLU);
    ARM64_DSB(SY);
    ARM64_ISB();
}

BOOLEAN
NTAPI
HalpTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    ULONG Index;
    ULONG WindowCount;
    ULONG Segment;
    ULONG Bus;
    BOOLEAN Io;

    if (TranslatedAddress)
    {
        TranslatedAddress->QuadPart = BusAddress.QuadPart;
    }
    if (InterfaceType != PCIBus || !TranslatedAddress)
        return TRUE;
    Io = (AddressSpace && *AddressSpace == 1);
    if (AddressSpace && *AddressSpace != 0 && !Io)
        return TRUE;

    Segment = BusNumber >> 8;
    Bus = BusNumber & 0xFF;

    WindowCount = (ULONG)ReadAcquire((volatile LONG *)&HalpArm64PciWindowCount);
    ASSERT(WindowCount <= HALP_ARM64_MAX_PCI_WINDOWS);
    if (WindowCount > HALP_ARM64_MAX_PCI_WINDOWS)
    {
        WindowCount = HALP_ARM64_MAX_PCI_WINDOWS;
    }

    for (Index = 0; Index < WindowCount; ++Index)
    {
        PHALP_ARM64_PCI_WINDOW Window = &HalpArm64PciWindows[Index];

        if (Window->Io == Io &&
            Window->Segment == Segment &&
            Bus >= Window->FirstBus && Bus <= Window->LastBus &&
            (ULONG64)BusAddress.QuadPart >= Window->BusBase &&
            (ULONG64)BusAddress.QuadPart - Window->BusBase < Window->Size)
        {
            TranslatedAddress->QuadPart = (LONGLONG)(Window->CpuBase + ((ULONG64)BusAddress.QuadPart - Window->BusBase));
            if (Io)
                *AddressSpace = 0;
            return TRUE;
        }
    }
    return !Io;
}

BOOLEAN
NTAPI
HalpFindBusAddressTranslation(
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress,
    _Inout_ PULONG_PTR Context,
    _In_ BOOLEAN NextBus)
{
    UNREFERENCED_PARAMETER(AddressSpace);

    if (!Context)
    {
        return FALSE;
    }

    if ((*Context != 0) && (NextBus != FALSE))
    {
        return FALSE;
    }

    if (TranslatedAddress)
    {
        TranslatedAddress->QuadPart = BusAddress.QuadPart;
    }

    *Context = 1;
    return TRUE;
}

BOOLEAN
NTAPI
HalTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    return HalpTranslateBusAddress(InterfaceType,
                                   BusNumber,
                                   BusAddress,
                                   AddressSpace,
                                   TranslatedAddress);
}

/*
 * IoFlushAdapterBuffers
 *
 * Flushes DMA adapter buffers after a transfer completes.
 * On ARM64, this performs cache maintenance operations and handles
 * bounce buffer data transfer for devices with limited addressing.
 */
BOOLEAN
NTAPI
IoFlushAdapterBuffers(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    PHAL_ARM64_MAP_REGISTER_BASE Base;
    ULONG_PTR FlushEnd;
    ULONG_PTR FlushStart;
    ULONG i;

    UNREFERENCED_PARAMETER(AdapterObject);

    if (Length == 0)
    {
        return TRUE;
    }

    /* Perform cache maintenance for non-coherent DMA */
    if (!HalpArm64DmaCoherent(AdapterObject) && Mdl && CurrentVa)
    {
        /*
         * Ensure DMA writes from the device have committed to memory before
         * invalidating the CPU cache. A posted PCIe write may still be in
         * transit otherwise.
         */
        ARM64_DSB(SY);

        if (!HalpArm64FlushMdlDcacheRange(Mdl, CurrentVa, Length, WriteToDevice))
        {
            if (!WriteToDevice)
            {
                HalpArm64InvalidateDcacheRange(CurrentVa, Length);
            }
            else
            {
                HalpArm64CleanDcacheRange(CurrentVa, Length);
            }
        }

        /* Ensure cache operations complete before returning */
        ARM64_DSB(SY);
    }

    /* Copy device reads back only after stale original cache lines are gone. */
    if (MapRegisterBase)
    {
        Base = (PHAL_ARM64_MAP_REGISTER_BASE)MapRegisterBase;
        if (Base->Signature == HAL_ARM64_MAP_REG_SIGNATURE)
        {
            FlushStart = (ULONG_PTR)CurrentVa;
            if (FlushStart > MAXULONG_PTR - (Length - 1))
                return FALSE;
            FlushEnd = FlushStart + Length - 1;

            for (i = 0; i < Base->NumberOfMapRegisters; i++)
            {
                PHAL_ARM64_MAP_REGISTER_ENTRY Entry = &Base->Registers[i];
                ULONG_PTR CopyEnd;
                ULONG_PTR CopyStart;
                ULONG_PTR EntryEnd;
                ULONG_PTR EntryStart;
                ULONG CopyLength;
                ULONG EntryOffset;

                if (Entry->UsesBounceBuffer && Entry->BounceBuffer && !Entry->WriteToDevice && !Entry->CopyBackDone && Entry->OriginalVa)
                {
                    EntryStart = (ULONG_PTR)Entry->MappedVa;
                    if (!Entry->Length || EntryStart > MAXULONG_PTR - (Entry->Length - 1))
                        continue;
                    EntryEnd = EntryStart + Entry->Length - 1;
                    if (EntryEnd < FlushStart || EntryStart > FlushEnd)
                        continue;

                    CopyStart = EntryStart > FlushStart ? EntryStart : FlushStart;
                    CopyEnd = EntryEnd < FlushEnd ? EntryEnd : FlushEnd;
                    EntryOffset = (ULONG)(CopyStart - EntryStart);
                    CopyLength = (ULONG)(CopyEnd - CopyStart + 1);
                    ARM64_DSB(SY);
                    RtlCopyMemory((PUCHAR)Entry->OriginalVa + EntryOffset, (PUCHAR)Entry->BounceBuffer + EntryOffset, CopyLength);
                    ARM64_DSB(SY);
                    if (!EntryOffset && CopyLength == Entry->Length)
                        Entry->CopyBackDone = TRUE;
                }
            }
        }
    }

    return TRUE;
}

/*
 * IoFreeAdapterChannel
 *
 * Releases an adapter channel previously allocated by HalAllocateAdapterChannel.
 * On ARM64, there's no physical DMA controller to release, so this mainly
 * clears the adapter's state and allows it to be reused.
 */
VOID
NTAPI
IoFreeAdapterChannel(
    _In_ PADAPTER_OBJECT AdapterObject)
{
    UNREFERENCED_PARAMETER(AdapterObject);
}

/*
 * IoFreeMapRegisters
 *
 * Frees map registers previously allocated by HalAllocateAdapterChannel.
 * Also frees any bounce buffers that were allocated for DMA transfers.
 */
VOID
NTAPI
IoFreeMapRegisters(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PVOID MapRegisterBase,
    _In_ ULONG NumberOfMapRegisters)
{
    PHAL_ARM64_MAP_REGISTER_BASE Base;
    ULONG i;

    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(NumberOfMapRegisters);

    if (!MapRegisterBase)
    {
        return;
    }

    /* Validate the map register base signature */
    Base = (PHAL_ARM64_MAP_REGISTER_BASE)MapRegisterBase;
    if (Base->Signature != HAL_ARM64_MAP_REG_SIGNATURE)
    {
        DPRINT1("[arm64][DMA] IoFreeMapRegisters: Invalid signature 0x%lx\n",
                Base->Signature);
        return;
    }

    /* Free any bounce buffers that were allocated */
    for (i = 0; i < Base->NumberOfMapRegisters; i++)
    {
        PHAL_ARM64_MAP_REGISTER_ENTRY Entry = &Base->Registers[i];

        if (Entry->UsesBounceBuffer && Entry->BounceBuffer)
        {
            /*
             * If this was a read from device (DMA write), copy data
             * from bounce buffer back to original buffer before freeing.
             */
            if (!Entry->WriteToDevice && !Entry->CopyBackDone && Entry->OriginalVa && Entry->Length > 0)
            {
                HalpArm64CleanInvalidateDcacheRange(Entry->OriginalVa, Entry->Length);
                ARM64_DSB(SY);
                RtlCopyMemory(Entry->OriginalVa, Entry->BounceBuffer, Entry->Length);
                ARM64_DSB(SY);
            }

            MmFreeContiguousMemorySpecifyCache(Entry->BounceBuffer,
                                               Entry->Length,
                                               MmNonCached);
            Entry->BounceBuffer = NULL;
        }
    }

    /* Invalidate and free the map register base */
    Base->Signature = 0;
    ExFreePoolWithTag(Base, TAG_DMA_MAP);

}

/*
 * IoMapTransfer
 *
 * Maps a virtual buffer for DMA transfer and returns the physical address
 * that the device should use.
 *
 * On ARM64, this function:
 * 1. Gets the physical address from the MDL
 * 2. Checks if a bounce buffer is needed (32-bit device, high memory)
 * 3. Performs cache maintenance for non-coherent DMA
 * 4. Records the mapping in the map register (if provided)
 * 5. Returns the physical address for the device
 */
PHYSICAL_ADDRESS
NTAPI
IoMapTransfer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PMDL Mdl,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID CurrentVa,
    _Inout_ PULONG Length,
    _In_ BOOLEAN WriteToDevice)
{
    PHYSICAL_ADDRESS PhysicalAddress;
    PHYSICAL_ADDRESS ReturnAddress;
    ULONG TransferLength;
    PHAL_ARM64_MAP_REGISTER_BASE Base;
    PHAL_ARM64_MAP_REGISTER_ENTRY MapEntry = NULL;
    BOOLEAN NeedsBounceBuffer = FALSE;

    /* Validate parameters */
    if (!Length || *Length == 0)
    {
        if (Length) *Length = 0;
        return (PHYSICAL_ADDRESS){0};
    }

    /*
     * Get the physical address from the MDL PFN array.
     *
     * CurrentVa may be NULL for direct I/O buffers that were never
     * system-mapped (MmGetMdlVirtualAddress returns StartVa which
     * can be NULL). In that case, use the MDL's ByteOffset to
     * calculate the page index and offset within the PFN array.
     * This matches Windows HAL behavior: IoMapTransfer uses the
     * MDL PFN array, not the virtual address.
     */
    if (Mdl)
    {
        PPFN_NUMBER PfnArray = MmGetMdlPfnArray(Mdl);
        ULONG_PTR Offset;
        ULONG PageIndex;

        if (Mdl->StartVa)
        {
            /* Normal case: VA relative to MDL StartVa */
            Offset = (ULONG_PTR)CurrentVa - (ULONG_PTR)Mdl->StartVa;
        }
        else if (CurrentVa)
        {
            /* StartVa is NULL (unmapped MDL). USBPORT advances CurrentVa
             * from MmGetMdlVirtualAddress() which returned 0+ByteOffset.
             * Each subsequent call adds the mapped length: 0x1000, 0x2000...
             * Use CurrentVa directly as byte offset into the PFN array. */
            Offset = (ULONG_PTR)CurrentVa;
        }
        else
        {
            /* Both NULL — use ByteOffset for first page */
            Offset = Mdl->ByteOffset;
        }
        PageIndex = (ULONG)(Offset >> PAGE_SHIFT);
        PhysicalAddress.QuadPart = ((ULONGLONG)PfnArray[PageIndex] << PAGE_SHIFT) +
                                   (Offset & (PAGE_SIZE - 1));
    }
    else if (CurrentVa)
    {
        PhysicalAddress = MmGetPhysicalAddress(CurrentVa);
    }
    else
    {
        *Length = 0;
        return (PHYSICAL_ADDRESS){0};
    }

    /* Calculate the transfer length, limited by page boundaries */
    TransferLength = *Length;
    {
        ULONG PageOffset = (ULONG)(PhysicalAddress.QuadPart & (PAGE_SIZE - 1));
        ULONG BytesInPage = PAGE_SIZE - PageOffset;
        if (TransferLength > BytesInPage)
        {
            TransferLength = BytesInPage;
        }
    }

    /* Translate CPU physical addresses into this device's bus address space. */
    NeedsBounceBuffer = !HalpArm64TranslateDmaAddress(AdapterObject, PhysicalAddress, TransferLength, &ReturnAddress);

    /* Get map register entry if available */
    if (MapRegisterBase)
    {
        Base = (PHAL_ARM64_MAP_REGISTER_BASE)MapRegisterBase;
        if (Base->Signature == HAL_ARM64_MAP_REG_SIGNATURE &&
            Base->CurrentIndex < Base->NumberOfMapRegisters)
        {
            MapEntry = &Base->Registers[Base->CurrentIndex];
            Base->CurrentIndex++;
        }
    }

    /* Handle bounce buffer allocation */
    if (NeedsBounceBuffer)
    {
        PHYSICAL_ADDRESS BounceCpuAddress;
        PVOID OriginalKernelVa;
        PVOID BounceBuffer;

        if (!MapEntry)
        {
            DPRINT1("[arm64][DMA] IoMapTransfer: unreachable CPU PA %I64x without map registers\n", PhysicalAddress.QuadPart);
            *Length = 0;
            return (PHYSICAL_ADDRESS){0};
        }

        BounceBuffer = HalpArm64AllocateDmaMemory(AdapterObject, TransferLength, MmNonCached,
                                                 0, MAXULONGLONG, &BounceCpuAddress, &ReturnAddress);
        if (!BounceBuffer)
        {
            DPRINT1("[arm64][DMA] IoMapTransfer: Failed to allocate bounce buffer\n");
            *Length = 0;
            return (PHYSICAL_ADDRESS){0};
        }

        OriginalKernelVa = HalpPhysicalAlias(PhysicalAddress.QuadPart);

        /* For write to device, copy data to bounce buffer */
        if (WriteToDevice)
        {
            RtlCopyMemory(BounceBuffer, OriginalKernelVa, TransferLength);
            KeMemoryBarrier();
        }

        /* Track in map register if available */
        MapEntry->OriginalVa = OriginalKernelVa;
        MapEntry->Mdl = Mdl;
        MapEntry->MappedVa = CurrentVa;
        MapEntry->PhysicalAddress = ReturnAddress;
        MapEntry->BounceBuffer = BounceBuffer;
        MapEntry->BouncePhysical = BounceCpuAddress;
        MapEntry->Length = TransferLength;
        MapEntry->UsesBounceBuffer = TRUE;
        MapEntry->WriteToDevice = WriteToDevice;

        DPRINT("[arm64][DMA] IoMapTransfer: bounce CPU=%I64x device=%I64x length=%lu\n", BounceCpuAddress.QuadPart, ReturnAddress.QuadPart, TransferLength);
    }
    else
    {
        /* Track in map register if available */
        if (MapEntry)
        {
            MapEntry->OriginalVa = NULL;
            MapEntry->Mdl = Mdl;
            MapEntry->MappedVa = CurrentVa;
            MapEntry->PhysicalAddress = ReturnAddress;
            MapEntry->BounceBuffer = NULL;
            MapEntry->Length = TransferLength;
            MapEntry->UsesBounceBuffer = FALSE;
            MapEntry->WriteToDevice = WriteToDevice;
        }
    }

    /*
     * Perform cache maintenance for non-coherent DMA.
     * Use the private physical alias for cache operations instead of
     * CurrentVa, which may not be mapped in the current address space
     * (e.g. user-mode MDL pages during DPC-level I/O).
     */
    if (!NeedsBounceBuffer && !HalpArm64DmaCoherent(AdapterObject) && TransferLength > 0)
    {
        ULONG_PTR KsegVa = (ULONG_PTR)HalpPhysicalAlias(PhysicalAddress.QuadPart);
        ULONG_PTR Line = HalpArm64GetCacheLineSize();
        ULONG_PTR Aligned = KsegVa & ~(Line - 1);
        ULONG_PTR End = KsegVa + TransferLength;

        if (WriteToDevice)
        {
            /* Device will read from memory - clean cache */
            for (; Aligned < End; Aligned += Line)
                ARM64_DC(CVAC, Aligned);
        }
        else
        {
            /* Device will write to memory - clean and invalidate cache */
            for (; Aligned < End; Aligned += Line)
                ARM64_DC(CIVAC, Aligned);
        }

        ARM64_DSB(SY);
    }

    /* Return the actual transfer length */
    *Length = TransferLength;

    return ReturnAddress;
}

VOID
NTAPI
HalReturnToFirmware(
    _In_ FIRMWARE_REENTRY Action)
{
    /*
     * ARM64 power management using PSCI.
     *
     * This function handles system halt, power down, restart, and reboot
     * requests using PSCI SYSTEM_RESET and SYSTEM_OFF calls.
     */

    /* Disable interrupts before power state transition */
    _disable();

    switch (Action)
    {
        case HalHaltRoutine:
            /*
             * Halt the system - enter a low-power wait state.
             * We use WFI (Wait For Interrupt) which is the ARM64 way to halt.
             */
            DPRINT1("[arm64][HAL] HalReturnToFirmware: HalHaltRoutine - halting CPU\n");
            ARM64_DSB(SY);
            ARM64_ISB();
            for (;;)
            {
                ARM64_WFI();
            }
            break;

        case HalPowerDownRoutine:
            /*
             * Power down the system completely.
             * Use PSCI SYSTEM_OFF if available, otherwise just halt.
             */
            DPRINT1("[arm64][HAL] HalReturnToFirmware: HalPowerDownRoutine - powering off\n");
            if (HalpArm64PsciInfo.Present)
            {
                HalpPsciSystemOff();
            }
            else
            {
                HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
                DPRINT1("[arm64][HAL] HalReturnToFirmware: PSCI not available, halting instead\n");
                ARM64_DSB(SY);
                ARM64_ISB();
                for (;;)
                {
                    ARM64_WFI();
                }
            }
            break;

        case HalRestartRoutine:
        case HalRebootRoutine:
            /*
             * Restart/Reboot the system.
             * Use PSCI SYSTEM_RESET if available.
             */
            DPRINT1("[arm64][HAL] HalReturnToFirmware: %s - rebooting\n",
                    (Action == HalRestartRoutine) ? "HalRestartRoutine" : "HalRebootRoutine");
            if (HalpArm64PsciInfo.Present)
            {
                HalpPsciSystemReset();
            }
            else
            {
                if (HalpArm64SystemReset)
                {
                    DPRINT1("[arm64][HAL] HalReturnToFirmware: restarting through %s\n", HalpArm64SystemReset->Name);
                    HalpArm64SystemReset->Restart();
                }
                HalpEfiResetSystem(HALP_EFI_RESET_COLD);
                DPRINT1("[arm64][HAL] HalReturnToFirmware: PSCI not available, halting instead\n");
                ARM64_DSB(SY);
                ARM64_ISB();
                for (;;)
                {
                    ARM64_WFI();
                }
            }
            break;

        default:
            /*
             * Unknown action - log and halt.
             */
            DPRINT1("[arm64][HAL] HalReturnToFirmware: unknown action %d\n", Action);
            DbgBreakPoint();
            ARM64_DSB(SY);
            ARM64_ISB();
            for (;;)
            {
                ARM64_WFI();
            }
            break;
    }

    /* Should never reach here */
    for (;;)
    {
        ARM64_WFI();
    }
}

/*
 * HalSetBusData - Write PCI configuration space on ARM64
 *
 * This function writes data to PCI configuration space. On ARM64, all PCI
 * configuration access is performed through ECAM (Enhanced Configuration
 * Access Mechanism) as there is no legacy CF8/CFC port mechanism.
 *
 * Parameters:
 *   BusDataType - Type of bus data (must be PCIConfiguration for PCI)
 *   BusNumber   - PCI bus number (0-255)
 *   SlotNumber  - Encoded device and function number (PCI_SLOT_NUMBER)
 *   Buffer      - Buffer containing the configuration data to write
 *   Length      - Number of bytes to write
 *
 * Returns:
 *   Number of bytes successfully written, or 0 on failure.
 *
 * ECAM Address Calculation:
 *   Config Address = ECAM_BASE + (Bus << 20) + (Device << 15) + (Function << 12) + Register
 *
 * Note:
 *   Writing to PCI configuration space should be done with care. Improper
 *   writes can disable the device or cause system instability.
 */
ULONG
NTAPI
HalSetBusData(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    /* HalSetBusData writes starting at offset 0 */
    return HalSetBusDataByOffset(BusDataType, BusNumber, SlotNumber, Buffer, 0, Length);
}

/*
 * HalSetPciConfigDataByOffset - Write one PCI segment's configuration space
 *
 * This function writes data to PCI configuration space starting at a specific
 * offset. On ARM64, ECAM provides access to the full 4KB PCIe extended
 * configuration space (not just the 256-byte legacy space).
 *
 * Parameters:
 *   Segment     - PCI segment number
 *   BusNumber   - PCI bus number (0-255)
 *   SlotNumber  - Encoded device and function number (PCI_SLOT_NUMBER)
 *   Buffer      - Buffer containing the configuration data to write
 *   Offset      - Byte offset within configuration space (0-4095)
 *   Length      - Number of bytes to write
 *
 * Returns:
 *   Number of bytes successfully written, or 0 on failure.
 *
 * Notes:
 *   - ARM64 memory model requires explicit barriers for MMIO ordering.
 *     The ECAM access functions use WRITE_REGISTER_xxx which includes
 *     the necessary memory barriers.
 *   - The full 4KB PCIe extended configuration space is accessible.
 *   - Writes to read-only registers are silently ignored by hardware.
 */
ULONG
NTAPI
HalSetPciConfigDataByOffset(
    _In_ USHORT Segment,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PCI_SLOT_NUMBER PciSlot;

    /* Validate parameters */
    if (Buffer == NULL || Length == 0)
    {
        return 0;
    }

    /* Validate bus number (0-255) */
    if (BusNumber > 0xFF)
    {
        DPRINT1("[arm64][HAL] HalSetPciConfigDataByOffset: invalid bus %lu\n", BusNumber);
        return 0;
    }

    /* Validate offset (0-4095 for PCIe extended config space) */
    if (Offset >= 0x1000)
    {
        DPRINT1("[arm64][HAL] HalSetPciConfigDataByOffset: invalid offset 0x%lx\n", Offset);
        return 0;
    }

    /* Clamp length to not exceed config space boundary */
    if ((Offset + Length) > 0x1000)
    {
        Length = 0x1000 - Offset;
    }

    /* Convert SlotNumber to PCI_SLOT_NUMBER union */
    PciSlot.u.AsULONG = SlotNumber;

    /*
     * Use the firmware-published memory-mapped config-space backend.
     * Prefer MCFG when present, otherwise use ACPI root-bridge _CBA.
     */
    if (HalpArm64AccessPciConfigSpace(TRUE,                  /* Write */
                                      Segment,
                                      BusNumber,
                                      PciSlot,
                                      Buffer,
                                      Offset,
                                      Length))
    {
        return Length;
    }

    /* ECAM access failed */
    DPRINT1("[arm64][HAL] HalSetPciConfigDataByOffset: ECAM write failed segment=%u bus=%lu dev=%u func=%u offset=0x%lx\n",
            Segment, BusNumber, PciSlot.u.bits.DeviceNumber, PciSlot.u.bits.FunctionNumber, Offset);
    return 0;
}

ULONG
NTAPI
HalSetBusDataByOffset(
    _In_ BUS_DATA_TYPE BusDataType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    if (BusDataType != PCIConfiguration)
    {
        DPRINT1("[arm64][HAL] HalSetBusDataByOffset: unsupported BusDataType %u\n",
                BusDataType);
        return 0;
    }

    return HalSetPciConfigDataByOffset(HALP_ACPI_SEGMENT_ANY,
                                       BusNumber,
                                       SlotNumber,
                                       Buffer,
                                       Offset,
                                       Length);
}

VOID
NTAPI
KeFlushWriteBuffer(VOID)
{
    ARM64_DSB(SY);
}

LARGE_INTEGER
NTAPI
KeQueryPerformanceCounter(
    _Out_opt_ PLARGE_INTEGER PerformanceFrequency)
{
    LARGE_INTEGER Counter = {0};
    if (PerformanceFrequency)
    {
        PerformanceFrequency->QuadPart = (LONGLONG)HalpReadCntfrq();
    }
    Counter.QuadPart = (LONGLONG)HalpReadCntvct();
    return Counter;
}

VOID
NTAPI
KeStallExecutionProcessor(
    _In_ ULONG MicroSeconds)
{
    ULONGLONG Frequency = HalpReadCntfrq();
    ULONGLONG Start = HalpReadCntvct();
    ULONGLONG Ticks;

    if (Frequency == 0)
        return;

    Ticks = (Frequency / 1000000ULL) * (ULONGLONG)MicroSeconds;
    while ((HalpReadCntvct() - Start) < Ticks)
    {
        ARM64_YIELD();
    }
}

/*
 * ============================================================================
 * MSI/MSI-X Support API
 * ============================================================================
 *
 * These functions provide the HAL API for MSI (Message Signaled Interrupts)
 * allocation and management, using the GICv3 ITS for interrupt translation.
 *
 * Following Windows 11 ARM64 patterns for PCI MSI integration.
 */

/*
 * External declarations for ITS functions (defined in gic_its.c)
 */
NTSTATUS
HalpGicItsAllocateMsi(
    _In_ ULONG DeviceId,
    _In_ ULONG EventId,
    _In_ ULONG NrEvents,
    _In_ ULONG TargetCpu,
    _In_ ULONG RequestedLpi,
    _Out_ PULONG Lpi,
    _Out_ PPHYSICAL_ADDRESS MsiAddress,
    _Out_ PULONG MsiData);

VOID
HalpGicItsDisableLpi(
    _In_ ULONG Lpi);

/*
 * ============================================================================
 * GICv4 Virtualization API for Windows 11 ARM64 / Hyper-V Compatibility
 * ============================================================================
 *
 * These APIs provide the HAL-level interface for GICv4 virtual interrupt
 * support, enabling Hyper-V-style virtual machine interrupt injection.
 *
 * The GICv4 virtualization features allow:
 * - Virtual LPI (VLPI) support for per-vCPU interrupts
 * - Direct injection of virtual interrupts without hypervisor intervention
 * - Doorbell interrupts for vPE scheduling notifications
 *
 * These APIs are designed to integrate with Windows 11 ARM64's hypervisor
 * and virtual machine monitor subsystems.
 */

/*
 * HalpInjectVirtualInterrupt - Inject a virtual interrupt to a vPE
 *
 * Maps a virtual interrupt (VLPI) to a vPE. The interrupt will be
 * delivered directly to the vPE when it is scheduled on a CPU.
 *
 * For MSI-based device interrupts, use HalpMapVirtualDeviceInterrupt
 * instead to set up the full device-to-vPE mapping.
 *
 * Parameters:
 *   VpeId       - Target vPE ID
 *   VirtualLpi  - Virtual interrupt ID within the VM
 *
 * Returns:
 *   STATUS_SUCCESS - Interrupt mapped successfully
 *   STATUS_NOT_SUPPORTED - GICv4 VLPIs not supported
 *   STATUS_INVALID_PARAMETER - Invalid parameters
 */
NTSTATUS
NTAPI
HalpInjectVirtualInterrupt(
    _In_ ULONG VpeId,
    _In_ ULONG VirtualLpi)
{
    UNREFERENCED_PARAMETER(VpeId);
    UNREFERENCED_PARAMETER(VirtualLpi);

    /*
     * Direct interrupt injection is handled through the GICv4 VLPI mechanism.
     * For device interrupts, use HalpMapVirtualDeviceInterrupt to create
     * the VMAPTI mapping.
     *
     * For software-generated virtual interrupts, we would need to:
     * 1. Write to the vPE's Virtual Pending Table (VPT) directly
     * 2. Issue appropriate doorbell if vPE is not resident
     *
     * This is a placeholder for future Hyper-V integration.
     */
    if (!HalpGicHasVlpiSupport())
        return STATUS_NOT_SUPPORTED;

    DPRINT("[arm64][HAL] HalpInjectVirtualInterrupt: vPE=%lu VLPI=%lu (stub)\n",
           VpeId, VirtualLpi);

    return STATUS_SUCCESS;
}
