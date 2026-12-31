/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify PCI boot/assigned resource list translation through real PnP and ARM64 HAL against bus interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOID void
#define NTAPI
#define IN
#define OUT
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _Inout_opt_
#define _Out_writes_bytes_(n)
#define _In_reads_bytes_(n)
#define FALSE 0
#define TRUE 1
static inline void
TestIgnoreLog(const char *Fmt, ...)
{
    (void)Fmt;
}

#define PAGED_CODE() ((void)0)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define DPRINT(...)  TestIgnoreLog(__VA_ARGS__)
#define DPRINT1(...) TestIgnoreLog(__VA_ARGS__)
#define HAL_PCI_HAS_MSI_SUPPORT_QUERY 1

typedef char CHAR;
typedef const char *PCSTR;
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG, *PLONG;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG, *PULONGLONG, ULONG64;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR;
typedef UCHAR BOOLEAN, *PBOOLEAN;
typedef UCHAR KIRQL, *PKIRQL;
typedef ULONG_PTR KAFFINITY, *PKAFFINITY;
typedef LONG NTSTATUS;
typedef void *PVOID;

typedef struct _GUID
{
    ULONG Data1;
    USHORT Data2;
    USHORT Data3;
    UCHAR Data4[8];
} GUID;

static const GUID GUID_BUS_TYPE_PCI = { 0xc8ebdfb0, 0xb510, 0x11d0, { 0x80, 0xe5, 0x00, 0xa0, 0xc9, 0x25, 0x42, 0xe3 } };

typedef union _LARGE_INTEGER
{
    struct
    {
        ULONG LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER, PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;

typedef enum _INTERFACE_TYPE
{
    InterfaceTypeUndefined = -1,
    Internal,
    Isa,
    Eisa,
    MicroChannel,
    TurboChannel,
    PCIBus
} INTERFACE_TYPE;

typedef enum _POOL_TYPE
{
    NonPagedPool,
    PagedPool
} POOL_TYPE;

typedef enum _IRQ_DEVICE_POLICY
{
    IrqPolicyMachineDefault = 0,
    IrqPolicyAllCloseProcessors,
    IrqPolicyOneCloseProcessor,
    IrqPolicyAllProcessorsInMachine,
    IrqPolicySpecifiedProcessors,
    IrqPolicySpreadMessagesAcrossAllProcessors
} IRQ_DEVICE_POLICY;

typedef enum _IRQ_PRIORITY
{
    IrqPriorityUndefined = 0
} IRQ_PRIORITY;

typedef enum _SYSTEM_POWER_STATE
{
    PowerSystemUnspecified = 0,
    PowerSystemWorking,
    PowerSystemSleeping1,
    PowerSystemSleeping2,
    PowerSystemSleeping3,
    PowerSystemHibernate,
    PowerSystemShutdown,
    PowerSystemMaximum
} SYSTEM_POWER_STATE;

typedef enum _DEVICE_POWER_STATE
{
    PowerDeviceUnspecified = 0,
    PowerDeviceD0,
    PowerDeviceD1,
    PowerDeviceD2,
    PowerDeviceD3,
    PowerDeviceMaximum
} DEVICE_POWER_STATE;

typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef ULONG KSPIN_LOCK, *PKSPIN_LOCK;

#define STATUS_SUCCESS                ((NTSTATUS)0x00000000L)
#define STATUS_UNSUCCESSFUL           ((NTSTATUS)0xC0000001L)
#define STATUS_INVALID_PARAMETER      ((NTSTATUS)0xC000000DL)
#define STATUS_CONFLICTING_ADDRESSES  ((NTSTATUS)0xC0000018L)
#define STATUS_REVISION_MISMATCH      ((NTSTATUS)0xC0000059L)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define NT_SUCCESS(Status)            (((NTSTATUS)(Status)) >= 0)

#define MAXUSHORT                     0xffffU
#define MAXULONG                      0xffffffffU
#define MAXULONGLONG                  0xffffffffffffffffULL
#define FIELD_OFFSET(type, field)     ((ULONG)offsetof(type, field))
#define CONTAINING_RECORD(addr, type, field) \
    ((type *)((char *)(addr) - offsetof(type, field)))
#define RTL_NUMBER_OF(a)              (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(dst, len)       memset((dst), 0, (len))
#define RtlCopyMemory(dst, src, len)  memcpy((dst), (src), (len))
#define KeMemoryBarrier()             __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define TAG_PCI                       0x30494350UL
#define TAG_IO_RESOURCE               0x72496F49UL

/* PCI header constants matching WDK/ReactOS headers */
#define PCI_COMMON_HDR_LENGTH         64
#define PCI_TYPE0_ADDRESSES           6
#define PCI_TYPE1_ADDRESSES           2
#define PCI_DEVICE_TYPE               0x00
#define PCI_BRIDGE_TYPE               0x01
#define PCI_CARDBUS_BRIDGE_TYPE       0x02
#define PCI_MULTIFUNCTION             0x80
#define PCI_CONFIGURATION_TYPE(p)     ((p)->HeaderType & (~PCI_MULTIFUNCTION))
#define PCI_ENABLE_IO_SPACE           0x0001
#define PCI_ENABLE_MEMORY_SPACE       0x0002
#define PCI_ADDRESS_IO_SPACE          0x00000001UL
#define PCI_ADDRESS_MEMORY_TYPE_MASK  0x00000006UL
#define PCI_TYPE_20BIT                0x00000002UL
#define PCI_TYPE_64BIT                0x00000004UL
#define PCI_ADDRESS_MEMORY_PREFETCHABLE 0x00000008UL
#define PCI_IO_RANGE_TYPE_MASK        0x0F
#define PCI_IO_RANGE_TYPE_32          0x01
#define PCI_PREF_RANGE_TYPE_MASK      0x0F
#define PCI_PREF_RANGE_TYPE_64        0x01
#define PCI_CLASS_BRIDGE_DEV          0x06
#define PCI_MAX_BASE_RESOURCE_DESCRIPTORS 64
#define HAL_ACPI_OSC_SUPPORT_MSI      (1u << 4)

/* Resource descriptor constants matching WDK/cmtypes.h */
#define CmResourceTypeNull            0
#define CmResourceTypePort            1
#define CmResourceTypeInterrupt       2
#define CmResourceTypeMemory          3
#define CmResourceTypeDma             4
#define CmResourceTypeDeviceSpecific  5
#define CmResourceTypeBusNumber       6
#define CmResourceTypeMemoryLarge     7
#define CmResourceTypeConfigData      128
#define CmResourceTypeDevicePrivate   129

#define CmResourceShareDeviceExclusive 1
#define CmResourceShareDriverExclusive 2
#define CmResourceShareShared          3

#define IO_RESOURCE_PREFERRED         0x01
#define IO_RESOURCE_DEFAULT           0x02
#define IO_RESOURCE_ALTERNATIVE       0x08

#define CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE 0x0000
#define CM_RESOURCE_INTERRUPT_LATCHED         0x0001
#define CM_RESOURCE_INTERRUPT_MESSAGE         0x0002
#define CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN   ((ULONG)-2)

#define CM_RESOURCE_MEMORY_READ_WRITE         0x0000
#define CM_RESOURCE_MEMORY_PREFETCHABLE       0x0004
#define CM_RESOURCE_MEMORY_BAR                0x0080
#define CM_RESOURCE_MEMORY_WINDOW_DECODE      0x0400
#define CM_RESOURCE_MEMORY_LARGE              0x0E00
#define CM_RESOURCE_MEMORY_LARGE_40           0x0200
#define CM_RESOURCE_MEMORY_LARGE_48           0x0400
#define CM_RESOURCE_MEMORY_LARGE_64           0x0800
#define CM_RESOURCE_MEMORY_LARGE_40_MAXLEN    0x000000FFFFFFFF00ULL
#define CM_RESOURCE_MEMORY_LARGE_48_MAXLEN    0x0000FFFFFFFF0000ULL

#define CM_RESOURCE_PORT_MEMORY               0x0000
#define CM_RESOURCE_PORT_IO                   0x0001
#define CM_RESOURCE_PORT_16_BIT_DECODE        0x0010
#define CM_RESOURCE_PORT_POSITIVE_DECODE      0x0020
#define CM_RESOURCE_PORT_BAR                  0x0100
#define CM_RESOURCE_PORT_WINDOW_DECODE        0x0400

typedef struct _PCI_SLOT_NUMBER
{
    union
    {
        struct
        {
            ULONG DeviceNumber : 5;
            ULONG FunctionNumber : 3;
            ULONG Reserved : 24;
        } bits;
        ULONG AsULONG;
    } u;
} PCI_SLOT_NUMBER, *PPCI_SLOT_NUMBER;

typedef struct _PCI_COMMON_CONFIG
{
    USHORT VendorID;
    USHORT DeviceID;
    USHORT Command;
    USHORT Status;
    UCHAR RevisionID;
    UCHAR ProgIf;
    UCHAR SubClass;
    UCHAR BaseClass;
    UCHAR CacheLineSize;
    UCHAR LatencyTimer;
    UCHAR HeaderType;
    UCHAR BIST;
    union
    {
        struct
        {
            ULONG BaseAddresses[PCI_TYPE0_ADDRESSES];
            ULONG CIS;
            USHORT SubVendorID;
            USHORT SubSystemID;
            ULONG ROMBaseAddress;
            UCHAR CapabilitiesPtr;
            UCHAR Reserved1[3];
            ULONG Reserved2;
            UCHAR InterruptLine;
            UCHAR InterruptPin;
            UCHAR MinimumGrant;
            UCHAR MaximumLatency;
        } type0;
        struct
        {
            ULONG BaseAddresses[PCI_TYPE1_ADDRESSES];
            UCHAR PrimaryBus;
            UCHAR SecondaryBus;
            UCHAR SubordinateBus;
            UCHAR SecondaryLatency;
            UCHAR IOBase;
            UCHAR IOLimit;
            USHORT SecondaryStatus;
            USHORT MemoryBase;
            USHORT MemoryLimit;
            USHORT PrefetchBase;
            USHORT PrefetchLimit;
            ULONG PrefetchBaseUpper32;
            ULONG PrefetchLimitUpper32;
            USHORT IOBaseUpper16;
            USHORT IOLimitUpper16;
            UCHAR CapabilitiesPtr;
            UCHAR Reserved1[3];
            ULONG ROMBaseAddress;
            UCHAR InterruptLine;
            UCHAR InterruptPin;
            USHORT BridgeControl;
        } type1;
    } u;
} PCI_COMMON_CONFIG, *PPCI_COMMON_CONFIG;

typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR
{
    UCHAR Type;
    UCHAR ShareDisposition;
    USHORT Flags;
    union
    {
        struct
        {
            PHYSICAL_ADDRESS Start;
            ULONG Length;
        } Generic;
        struct
        {
            PHYSICAL_ADDRESS Start;
            ULONG Length;
        } Port;
        struct
        {
            ULONG Level;
            ULONG Vector;
            KAFFINITY Affinity;
        } Interrupt;
        struct
        {
            union
            {
                struct
                {
                    USHORT Reserved;
                    USHORT MessageCount;
                    ULONG Vector;
                    KAFFINITY Affinity;
                } Raw;
                struct
                {
                    ULONG Level;
                    ULONG Vector;
                    KAFFINITY Affinity;
                } Translated;
            };
        } MessageInterrupt;
        struct
        {
            PHYSICAL_ADDRESS Start;
            ULONG Length;
        } Memory;
        struct
        {
            PHYSICAL_ADDRESS Start;
            ULONG Length40;
        } Memory40;
        struct
        {
            PHYSICAL_ADDRESS Start;
            ULONG Length48;
        } Memory48;
        struct
        {
            PHYSICAL_ADDRESS Start;
            ULONG Length64;
        } Memory64;
        struct
        {
            ULONG Start;
            ULONG Length;
            ULONG Reserved;
        } BusNumber;
        struct
        {
            ULONG Data[3];
        } DevicePrivate;
        struct
        {
            ULONG DataSize;
            ULONG Reserved1;
            ULONG Reserved2;
        } DeviceSpecificData;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;

typedef struct _CM_PARTIAL_RESOURCE_LIST
{
    USHORT Version;
    USHORT Revision;
    ULONG Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1];
} CM_PARTIAL_RESOURCE_LIST, *PCM_PARTIAL_RESOURCE_LIST;

typedef struct _CM_FULL_RESOURCE_DESCRIPTOR
{
    INTERFACE_TYPE InterfaceType;
    ULONG BusNumber;
    CM_PARTIAL_RESOURCE_LIST PartialResourceList;
} CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;

typedef struct _CM_RESOURCE_LIST
{
    ULONG Count;
    CM_FULL_RESOURCE_DESCRIPTOR List[1];
} CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;

typedef struct _IO_RESOURCE_DESCRIPTOR
{
    UCHAR Option;
    UCHAR Type;
    UCHAR ShareDisposition;
    UCHAR Spare1;
    USHORT Flags;
    USHORT Spare2;
    union
    {
        struct
        {
            ULONG Length;
            ULONG Alignment;
            PHYSICAL_ADDRESS MinimumAddress;
            PHYSICAL_ADDRESS MaximumAddress;
        } Generic;
        struct
        {
            ULONG Length;
            ULONG Alignment;
            PHYSICAL_ADDRESS MinimumAddress;
            PHYSICAL_ADDRESS MaximumAddress;
        } Port;
        struct
        {
            ULONG Length;
            ULONG Alignment;
            PHYSICAL_ADDRESS MinimumAddress;
            PHYSICAL_ADDRESS MaximumAddress;
        } Memory;
        struct
        {
            ULONG Length40;
            ULONG Alignment40;
            PHYSICAL_ADDRESS MinimumAddress;
            PHYSICAL_ADDRESS MaximumAddress;
        } Memory40;
        struct
        {
            ULONG Length48;
            ULONG Alignment48;
            PHYSICAL_ADDRESS MinimumAddress;
            PHYSICAL_ADDRESS MaximumAddress;
        } Memory48;
        struct
        {
            ULONG Length64;
            ULONG Alignment64;
            PHYSICAL_ADDRESS MinimumAddress;
            PHYSICAL_ADDRESS MaximumAddress;
        } Memory64;
        struct
        {
            ULONG MinimumVector;
            ULONG MaximumVector;
            IRQ_DEVICE_POLICY AffinityPolicy;
            IRQ_PRIORITY PriorityPolicy;
            KAFFINITY TargetedProcessors;
        } Interrupt;
        struct
        {
            ULONG Length;
            ULONG MinBusNumber;
            ULONG MaxBusNumber;
            ULONG Reserved;
        } BusNumber;
        struct
        {
            ULONG Data[3];
        } DevicePrivate;
    } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;

typedef struct _IO_RESOURCE_LIST
{
    USHORT Version;
    USHORT Revision;
    ULONG Count;
    IO_RESOURCE_DESCRIPTOR Descriptors[1];
} IO_RESOURCE_LIST, *PIO_RESOURCE_LIST;

typedef struct _IO_RESOURCE_REQUIREMENTS_LIST
{
    ULONG ListSize;
    INTERFACE_TYPE InterfaceType;
    ULONG BusNumber;
    ULONG SlotNumber;
    ULONG Reserved[3];
    ULONG AlternativeLists;
    IO_RESOURCE_LIST List[1];
} IO_RESOURCE_REQUIREMENTS_LIST, *PIO_RESOURCE_REQUIREMENTS_LIST;

typedef struct _PNP_BUS_INFORMATION
{
    GUID BusTypeGuid;
    INTERFACE_TYPE LegacyBusType;
    ULONG BusNumber;
} PNP_BUS_INFORMATION, *PPNP_BUS_INFORMATION;

typedef struct _IO_STATUS_BLOCK
{
    NTSTATUS Status;
    ULONG_PTR Information;
} IO_STATUS_BLOCK;

typedef struct _IO_STACK_LOCATION
{
    union
    {
        struct
        {
            PCM_RESOURCE_LIST AllocatedResources;
            PCM_RESOURCE_LIST AllocatedResourcesTranslated;
        } StartDevice;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

typedef struct _IRP
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION CurrentStackLocation;
} IRP, *PIRP;

static inline PIO_STACK_LOCATION
IoGetCurrentIrpStackLocation(PIRP Irp)
{
    return Irp->CurrentStackLocation;
}

typedef struct _DEVICE_OBJECT
{
    PVOID DeviceExtension;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct _DEVICE_NODE
{
    ULONG Dummy;
} DEVICE_NODE, *PDEVICE_NODE;

typedef struct _PCI_ADDRESS_WINDOW
{
    ULONGLONG Start;
    ULONGLONG End;
    BOOLEAN Prefetchable;
} PCI_ADDRESS_WINDOW, *PPCI_ADDRESS_WINDOW;

typedef struct _TEST_BAR_DESC
{
    BOOLEAN Present;
    ULONGLONG Base;
    ULONGLONG Length;
    ULONG Flags;
    ULONGLONG MaximumAddress;
    UCHAR NextBar;
} TEST_BAR_DESC;

typedef struct _PCI_DEVICE
{
    ULONG BusNumber;
    USHORT Segment;
    PCI_SLOT_NUMBER SlotNumber;
    PCI_COMMON_CONFIG PciConfig;
    USHORT EnumeratedCommand;
    BOOLEAN EnableMemorySpace;
    BOOLEAN EnableIoSpace;
    BOOLEAN EnableBusMaster;
    UCHAR MsiCapability;
    UCHAR MsixCapability;
    UCHAR MsiMaxCount;
    USHORT MsixTableSize;
    TEST_BAR_DESC TestBars[PCI_TYPE0_ADDRESSES];
    UCHAR TestRoutedLine;
} PCI_DEVICE, *PPCI_DEVICE;

typedef struct _PDO_DEVICE_EXTENSION
{
    PDEVICE_OBJECT Fdo;
    PPCI_DEVICE PciDevice;
} PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;

typedef struct _FDO_DEVICE_EXTENSION
{
    LIST_ENTRY ListEntry;
    ULONG BusNumber;
    USHORT BusSegment;
    ULONG BusRangeStart;
    ULONG BusRangeEnd;
    ULONG IoWindowCount;
    ULONG IoWindowCapacity;
    PPCI_ADDRESS_WINDOW IoWindows;
    ULONG MemoryWindowCount;
    ULONG MemoryWindowCapacity;
    PPCI_ADDRESS_WINDOW MemoryWindows;
    BOOLEAN MsiSupported;
    ULONG OscStatusFlags;
    ULONG OscControlGranted;
    ULONG OscMasked;
    LIST_ENTRY ArbiterListHead;
    SYSTEM_POWER_STATE SystemPowerState;
    DEVICE_POWER_STATE StoD_PowerMapping[PowerSystemMaximum];
    KSPIN_LOCK WaitWakeSpinLock;
} FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;

typedef struct _PCI_DRIVER_EXTENSION
{
    LIST_ENTRY BusListHead;
    KSPIN_LOCK BusListLock;
} PCI_DRIVER_EXTENSION, *PPCI_DRIVER_EXTENSION;

#define HAL_MESSAGE_ROUTING_INFO_VERSION 1
typedef struct _HAL_MESSAGE_ROUTING_INFO
{
    ULONG Version;
    ULONG MessageCount;
    ULONG Vector;
    KAFFINITY TargetProcessors;
    KIRQL Irql;
} HAL_MESSAGE_ROUTING_INFO, *PHAL_MESSAGE_ROUTING_INFO;

static int Checks;
static int Failures;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

static inline LONG
ReadAcquire(const volatile LONG *Source)
{
    return __atomic_load_n(Source, __ATOMIC_ACQUIRE);
}

static inline void
WriteRelease(volatile LONG *Destination, LONG Value)
{
    __atomic_store_n(Destination, Value, __ATOMIC_RELEASE);
}

static inline PVOID
ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);
    if (NumberOfBytes == 0)
        return NULL;
    return malloc(NumberOfBytes);
}

static inline PVOID
ExAllocatePoolZero(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(Tag);
    if (NumberOfBytes == 0)
        return NULL;
    return calloc(1, NumberOfBytes);
}

static inline VOID
ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    UNREFERENCED_PARAMETER(Tag);
    free(P);
}

static inline VOID
InitializeListHead(PLIST_ENTRY Head)
{
    Head->Flink = Head;
    Head->Blink = Head;
}

static inline VOID
KeInitializeSpinLock(PKSPIN_LOCK Lock)
{
    *Lock = 0;
}

static inline PLIST_ENTRY
ExInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY ListEntry, PKSPIN_LOCK Lock)
{
    PLIST_ENTRY Prev = ListHead->Blink;
    UNREFERENCED_PARAMETER(Lock);
    ListEntry->Flink = ListHead;
    ListEntry->Blink = Prev;
    Prev->Flink = ListEntry;
    ListHead->Blink = ListEntry;
    return Prev;
}

/* Real ARM64 HAL state and functions */
#include "pci_arm64_hal_acpi_types.h"
#include "pci_arm64_hal_acpip_types.h"

static HALP_ARM64_PCI_WINDOW HalpArm64PciWindows[HALP_ARM64_MAX_PCI_WINDOWS];
static ULONG HalpArm64PciWindowCount;
static PHALP_ACPI_MCFG_ALLOCATION HalpAcpiMcfgAllocations;
static ULONG HalpAcpiMcfgAllocationCount;

#include "pci_arm64_hal_code.h"

/* Spy for HalQueryPciMsiSupport called by real FdoStartDevice */
static ULONG SpyMsiQueryCount;
static ULONG SpyMsiQuerySegment;
static UCHAR SpyMsiQueryBus;

static BOOLEAN
HalQueryPciMsiSupport(
    ULONG Segment,
    UCHAR Bus,
    PBOOLEAN Supported,
    PULONG OscStatusFlags,
    PULONG OscControlGranted,
    PUSHORT EffectiveSegment,
    PULONG OscMaskedControls)
{
    SpyMsiQueryCount++;
    SpyMsiQuerySegment = Segment;
    SpyMsiQueryBus = Bus;
    if (Supported) *Supported = TRUE;
    if (OscStatusFlags) *OscStatusFlags = 0;
    if (OscControlGranted) *OscControlGranted = 0;
    if (OscMaskedControls) *OscMaskedControls = 0;
    if (EffectiveSegment)
    {
        USHORT EffSeg = (USHORT)Segment;
        if (Segment == 0)
        {
            ULONG Index;
            BOOLEAN FoundSeg0 = FALSE;
            for (Index = 0; Index < HalpArm64PciRootBridgeCount; Index++)
            {
                if (HalpArm64PciRootBridges[Index].Present &&
                    HalpArm64PciRootBridges[Index].Segment == 0 &&
                    Bus >= HalpArm64PciRootBridges[Index].BusStart &&
                    Bus <= HalpArm64PciRootBridges[Index].BusEnd)
                {
                    FoundSeg0 = TRUE;
                    EffSeg = 0;
                    break;
                }
            }
            if (!FoundSeg0)
            {
                for (Index = 0; Index < HalpArm64PciRootBridgeCount; Index++)
                {
                    if (HalpArm64PciRootBridges[Index].Present &&
                        Bus >= HalpArm64PciRootBridges[Index].BusStart &&
                        Bus <= HalpArm64PciRootBridges[Index].BusEnd)
                    {
                        EffSeg = HalpArm64PciRootBridges[Index].Segment;
                        break;
                    }
                }
            }
        }
        *EffectiveSegment = EffSeg;
    }
    return TRUE;
}

/* Spy for HalGetInterruptVector called by real IopTranslateResourceList */
static ULONG SpyIntCallCount;
static INTERFACE_TYPE SpyIntInterface;
static ULONG SpyIntBusNumber;
static ULONG SpyIntLevel;
static ULONG SpyIntVector;

static ULONG
HalGetInterruptVector(
    INTERFACE_TYPE InterfaceType,
    ULONG BusNumber,
    ULONG BusInterruptLevel,
    ULONG BusInterruptVector,
    PKIRQL Irql,
    PKAFFINITY Affinity)
{
    SpyIntCallCount++;
    SpyIntInterface = InterfaceType;
    SpyIntBusNumber = BusNumber;
    SpyIntLevel = BusInterruptLevel;
    SpyIntVector = BusInterruptVector;

    /* Mirror strict HALs (such as RISC-V/legacy x86) that expect bare 8-bit PCI bus numbers. */
    if (InterfaceType == PCIBus && BusNumber > 0xFF)
        return 0;

    if (Irql) *Irql = 6;
    if (Affinity) *Affinity = 1;
    return BusInterruptLevel + 0x100;
}

/* Helpers used by extracted PCI PDO/FDO production functions */
static BOOLEAN PciMsiEnabledByPolicy = TRUE;
static PCI_DRIVER_EXTENSION TestDriverExtension;
static PPCI_DRIVER_EXTENSION DriverExtension = &TestDriverExtension;
static LIST_ENTRY PciFdoExtensionListHead;

static inline VOID
PciSetMemoryDescriptor(
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    ULONGLONG Start,
    ULONGLONG Length)
{
    Descriptor->u.Memory.Start.QuadPart = (LONGLONG)Start;
    if (Length <= MAXULONG)
    {
        Descriptor->Type = CmResourceTypeMemory;
        Descriptor->u.Memory.Length = (ULONG)Length;
        return;
    }
    Descriptor->Type = CmResourceTypeMemoryLarge;
    Descriptor->Flags |= CM_RESOURCE_MEMORY_LARGE_40;
    Descriptor->u.Memory40.Length40 = (ULONG)(Length >> 8);
}

static inline ULONGLONG
PciMemoryDescriptorLength(const CM_PARTIAL_RESOURCE_DESCRIPTOR *Descriptor)
{
    if (Descriptor->Type == CmResourceTypeMemory)
        return Descriptor->u.Memory.Length;
    if (Descriptor->Type == CmResourceTypeMemoryLarge)
    {
        USHORT LargeType = Descriptor->Flags & CM_RESOURCE_MEMORY_LARGE;
        if (LargeType == CM_RESOURCE_MEMORY_LARGE_40)
            return (ULONGLONG)Descriptor->u.Memory40.Length40 << 8;
        if (LargeType == CM_RESOURCE_MEMORY_LARGE_48)
            return (ULONGLONG)Descriptor->u.Memory48.Length48 << 16;
        if (LargeType == CM_RESOURCE_MEMORY_LARGE_64)
            return (ULONGLONG)Descriptor->u.Memory64.Length64 << 32;
    }
    return 0;
}

static ULONG
PciPdoGetBusData(
    PPDO_DEVICE_EXTENSION DeviceExtension,
    PVOID Buffer,
    ULONG Length)
{
    if (!DeviceExtension || !DeviceExtension->PciDevice || Length > sizeof(PCI_COMMON_CONFIG))
        return 0;
    memcpy(Buffer, &DeviceExtension->PciDevice->PciConfig, Length);
    return Length;
}

static BOOLEAN
PdoGetRangeLength(
    PPDO_DEVICE_EXTENSION DeviceExtension,
    UCHAR Offset,
    PULONGLONG Base,
    PULONGLONG Length,
    PULONG Flags,
    PUCHAR NextOffset,
    PULONGLONG MaximumAddress)
{
    const TEST_BAR_DESC *Bar;

    if (!DeviceExtension || !DeviceExtension->PciDevice || Offset >= PCI_TYPE0_ADDRESSES)
        return FALSE;

    Bar = &DeviceExtension->PciDevice->TestBars[Offset];
    if (!Bar->Present)
    {
        *Base = 0;
        *Length = 0;
        *Flags = 0;
        *NextOffset = (UCHAR)(Offset + 1);
        if (MaximumAddress) *MaximumAddress = 0xFFFFFFFFULL;
        return TRUE;
    }

    *Base = Bar->Base;
    *Length = Bar->Length;
    *Flags = Bar->Flags;
    *NextOffset = Bar->NextBar ? Bar->NextBar : (UCHAR)(Offset + 1);
    if (MaximumAddress)
        *MaximumAddress = Bar->MaximumAddress ? Bar->MaximumAddress : 0xFFFFFFFFULL;
    return TRUE;
}

static VOID
PciPdoDetermineInterruptPolicy(
    PPDO_DEVICE_EXTENSION DeviceExtension,
    PBOOLEAN AllowMsi,
    PBOOLEAN AllowMsix,
    PULONG MessageNumberLimit)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    *AllowMsi = FALSE;
    *AllowMsix = FALSE;
    if (MessageNumberLimit) *MessageNumberLimit = 0;
}

static VOID
PciPdoCacheMsiInfo(PPDO_DEVICE_EXTENSION DeviceExtension)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
}

static ULONG
PciPdoNormalizeMsiMessageCount(ULONG MessageCount)
{
    return MessageCount ? MessageCount : 1;
}

static UCHAR
PciPdoRoutedInterruptLine(
    PPDO_DEVICE_EXTENSION DeviceExtension,
    UCHAR InterruptPin,
    UCHAR ConfigInterruptLine)
{
    UNREFERENCED_PARAMETER(InterruptPin);
    if (DeviceExtension && DeviceExtension->PciDevice && DeviceExtension->PciDevice->TestRoutedLine)
        return DeviceExtension->PciDevice->TestRoutedLine;
    return ConfigInterruptLine;
}

static BOOLEAN
PciPdoSizeSecondaryMemory(
    PPDO_DEVICE_EXTENSION DeviceExtension,
    PPCI_COMMON_CONFIG BridgeConfig,
    PULONGLONG WindowLength,
    PULONGLONG WindowAlignment)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
    UNREFERENCED_PARAMETER(BridgeConfig);
    *WindowLength = 0;
    *WindowAlignment = 0;
    return FALSE;
}

static PIO_RESOURCE_DESCRIPTOR
PciPdoAppendBridgeWindowRequirements(
    PFDO_DEVICE_EXTENSION FdoExtension,
    PIO_RESOURCE_DESCRIPTOR Descriptor,
    PIO_RESOURCE_DESCRIPTOR DescriptorEnd,
    ULONGLONG WindowLength,
    ULONGLONG WindowAlignment)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    UNREFERENCED_PARAMETER(DescriptorEnd);
    UNREFERENCED_PARAMETER(WindowLength);
    UNREFERENCED_PARAMETER(WindowAlignment);
    return Descriptor;
}

static BOOLEAN
PciFdoReserveWindows(
    PPCI_ADDRESS_WINDOW *Windows,
    PULONG Capacity,
    ULONG Needed)
{
    if (Needed == 0)
        return TRUE;
    if (*Capacity >= Needed)
        return TRUE;
    free(*Windows);
    *Windows = (PPCI_ADDRESS_WINDOW)calloc(Needed, sizeof(PCI_ADDRESS_WINDOW));
    if (!*Windows)
        return FALSE;
    *Capacity = Needed;
    return TRUE;
}

static VOID
PciCreateFdoArbiters(PFDO_DEVICE_EXTENSION DeviceExtension)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
}

static VOID
FdoRegisterSlotNotifications(PFDO_DEVICE_EXTENSION DeviceExtension)
{
    UNREFERENCED_PARAMETER(DeviceExtension);
}

/* Helpers used by extracted PnP production functions */
static BOOLEAN
IopChoicesBeyondReach(PIO_RESOURCE_LIST List, ULONG First, ULONG Last)
{
    UNREFERENCED_PARAMETER(List);
    UNREFERENCED_PARAMETER(First);
    UNREFERENCED_PARAMETER(Last);
    return FALSE;
}

static BOOLEAN
IopRequirementHasSinglePlacement(PIO_RESOURCE_DESCRIPTOR Requirement)
{
    UNREFERENCED_PARAMETER(Requirement);
    return FALSE;
}

static VOID
IopReleaseMessageTokens(PCM_RESOURCE_LIST ResourceList)
{
    UNREFERENCED_PARAMETER(ResourceList);
}

static NTSTATUS
IopPickOneDescriptor(
    PIO_RESOURCE_DESCRIPTOR Requirement,
    PDEVICE_NODE DeviceNode,
    PVOID Claimant,
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Chosen,
    ULONG ChosenCount,
    BOOLEAN AllowBootConflict,
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    UNREFERENCED_PARAMETER(DeviceNode);
    UNREFERENCED_PARAMETER(Claimant);
    UNREFERENCED_PARAMETER(Chosen);
    UNREFERENCED_PARAMETER(ChosenCount);
    UNREFERENCED_PARAMETER(AllowBootConflict);

    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->Type = Requirement->Type;
    Descriptor->ShareDisposition = Requirement->ShareDisposition;
    Descriptor->Flags = Requirement->Flags;

    switch (Requirement->Type)
    {
        case CmResourceTypePort:
            Descriptor->u.Port.Start = Requirement->u.Port.MinimumAddress;
            Descriptor->u.Port.Length = Requirement->u.Port.Length;
            return STATUS_SUCCESS;

        case CmResourceTypeMemory:
            Descriptor->u.Memory.Start = Requirement->u.Memory.MinimumAddress;
            Descriptor->u.Memory.Length = Requirement->u.Memory.Length;
            return STATUS_SUCCESS;

        case CmResourceTypeMemoryLarge:
            Descriptor->u.Memory40.Start = Requirement->u.Memory40.MinimumAddress;
            Descriptor->u.Memory40.Length40 = Requirement->u.Memory40.Length40;
            return STATUS_SUCCESS;

        case CmResourceTypeInterrupt:
            Descriptor->u.Interrupt.Level = Requirement->u.Interrupt.MinimumVector;
            Descriptor->u.Interrupt.Vector = Requirement->u.Interrupt.MinimumVector;
            Descriptor->u.Interrupt.Affinity = 0xFFFFFFFF;
            return STATUS_SUCCESS;

        case CmResourceTypeBusNumber:
            Descriptor->u.BusNumber.Start = Requirement->u.BusNumber.MinBusNumber;
            Descriptor->u.BusNumber.Length = Requirement->u.BusNumber.Length;
            return STATUS_SUCCESS;

        case CmResourceTypeDevicePrivate:
            RtlCopyMemory(Descriptor->u.DevicePrivate.Data,
                          Requirement->u.DevicePrivate.Data,
                          sizeof(Descriptor->u.DevicePrivate.Data));
            return STATUS_SUCCESS;

        default:
            return STATUS_SUCCESS;
    }
}

static BOOLEAN
IopFindInterruptPolicy(PDEVICE_NODE DeviceNode, PULONG Policy, PKAFFINITY Override)
{
    UNREFERENCED_PARAMETER(DeviceNode);
    *Policy = IrqPolicyMachineDefault;
    *Override = 0;
    return FALSE;
}

static KAFFINITY
IopMessageAffinity(BOOLEAN Included, ULONG Policy, KAFFINITY Override, ULONG MessageIndex, PKAFFINITY RawAffinity)
{
    UNREFERENCED_PARAMETER(Included);
    UNREFERENCED_PARAMETER(Policy);
    UNREFERENCED_PARAMETER(Override);
    UNREFERENCED_PARAMETER(MessageIndex);
    *RawAffinity = 0;
    return 1;
}

static KAFFINITY
IopLineAffinity(ULONG Policy, KAFFINITY Override)
{
    UNREFERENCED_PARAMETER(Policy);
    UNREFERENCED_PARAMETER(Override);
    return 1;
}

static ULONG
IopMessageTokenToVector(ULONG Token)
{
    return Token;
}

static NTSTATUS
HalpGetMessageRoutingInfo(PHAL_MESSAGE_ROUTING_INFO RoutingInfo)
{
    RoutingInfo->Irql = 6;
    return STATUS_SUCCESS;
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR
PipGetNextCmPartialDescriptor(PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor)
{
    if (Descriptor->Type == CmResourceTypeDeviceSpecific)
    {
        return (PCM_PARTIAL_RESOURCE_DESCRIPTOR)((PUCHAR)(Descriptor + 1) +
                                                 Descriptor->u.DeviceSpecificData.DataSize);
    }
    return Descriptor + 1;
}

static ULONG
PnpDetermineResourceListSize(PCM_RESOURCE_LIST ResourceList)
{
    PCM_FULL_RESOURCE_DESCRIPTOR Full;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc;
    ULONG i, j;

    if (!ResourceList)
        return 0;

    Full = &ResourceList->List[0];
    for (i = 0; i < ResourceList->Count; i++)
    {
        Desc = Full->PartialResourceList.PartialDescriptors;
        for (j = 0; j < Full->PartialResourceList.Count; j++)
            Desc = PipGetNextCmPartialDescriptor(Desc);
        Full = (PCM_FULL_RESOURCE_DESCRIPTOR)Desc;
    }

    return (ULONG)((PUCHAR)Full - (PUCHAR)ResourceList);
}

#include "pci_pnp_resource_pdo_code.h"
#include "pci_pnp_resource_fdo_code.h"
#include "pci_pnp_resource_pci_inline.h"
#include "pci_pnp_resource_hookhal_code.h"
#include "pci_pnp_resource_pnp_code.h"

static void
ResetTestState(void)
{
    memset(HalpArm64PciWindows, 0, sizeof(HalpArm64PciWindows));
    HalpArm64PciWindowCount = 0;
    memset(HalpArm64PciRootBridges, 0, sizeof(HalpArm64PciRootBridges));
    HalpArm64PciRootBridgeCount = 0;
    HalpAcpiMcfgAllocations = NULL;
    HalpAcpiMcfgAllocationCount = 0;
    InitializeListHead(&TestDriverExtension.BusListHead);
    InitializeListHead(&PciFdoExtensionListHead);
    SpyMsiQueryCount = 0;
    SpyMsiQuerySegment = 0;
    SpyMsiQueryBus = 0;
    SpyIntCallCount = 0;
    SpyIntInterface = InterfaceTypeUndefined;
    SpyIntBusNumber = 0;
    SpyIntLevel = 0;
    SpyIntVector = 0;
}

static HAL_ACPI_PCI_ROOT_INFO
MakeRoot(
    ULONG Segment,
    ULONG BusStart,
    ULONG BusEnd,
    BOOLEAN HasMem,
    ULONGLONG MemBase,
    ULONGLONG MemLimit,
    ULONGLONG MemTranslation,
    BOOLEAN HasIo,
    ULONGLONG IoBase,
    ULONGLONG IoLimit,
    ULONGLONG IoTranslation)
{
    HAL_ACPI_PCI_ROOT_INFO Info;

    memset(&Info, 0, sizeof(Info));
    Info.Segment = Segment;
    Info.Bus = BusStart;
    Info.BusRangePresent = TRUE;
    Info.BusStart = BusStart;
    Info.BusEnd = BusEnd;
    if (HasMem)
    {
        Info.MemoryWindow.Present = TRUE;
        Info.MemoryWindow.HasTranslation = TRUE;
        Info.MemoryWindow.Base = MemBase;
        Info.MemoryWindow.Limit = MemLimit;
        Info.MemoryWindow.Translation = MemTranslation;
    }
    if (HasIo)
    {
        Info.IoWindow.Present = TRUE;
        Info.IoWindow.HasTranslation = TRUE;
        Info.IoWindow.Base = IoBase;
        Info.IoWindow.Limit = IoLimit;
        Info.IoWindow.Translation = IoTranslation;
    }
    return Info;
}

static void
InitType0Pdo(
    PDEVICE_OBJECT FdoObj,
    PFDO_DEVICE_EXTENSION FdoExt,
    PDEVICE_OBJECT PdoObj,
    PPDO_DEVICE_EXTENSION PdoExt,
    PPCI_DEVICE Dev,
    USHORT Segment,
    ULONG BusNumber,
    BOOLEAN AttachFdo)
{
    memset(FdoObj, 0, sizeof(*FdoObj));
    memset(FdoExt, 0, sizeof(*FdoExt));
    memset(PdoObj, 0, sizeof(*PdoObj));
    memset(PdoExt, 0, sizeof(*PdoExt));
    memset(Dev, 0, sizeof(*Dev));

    FdoExt->BusNumber = BusNumber;
    FdoExt->BusSegment = Segment;
    FdoExt->BusRangeStart = BusNumber;
    FdoExt->BusRangeEnd = BusNumber;
    FdoObj->DeviceExtension = FdoExt;

    Dev->Segment = Segment;
    Dev->BusNumber = BusNumber;
    Dev->PciConfig.VendorID = 0x1AF4;
    Dev->PciConfig.DeviceID = 0x1041;
    Dev->PciConfig.HeaderType = PCI_DEVICE_TYPE;
    Dev->PciConfig.Command = PCI_ENABLE_MEMORY_SPACE;

    PdoExt->Fdo = AttachFdo ? FdoObj : NULL;
    PdoExt->PciDevice = Dev;
    PdoObj->DeviceExtension = PdoExt;
}

static void
SetBar(PPCI_DEVICE Dev, UCHAR Index, ULONGLONG Base, ULONGLONG Length, ULONG Flags)
{
    Dev->TestBars[Index].Present = TRUE;
    Dev->TestBars[Index].Base = Base;
    Dev->TestBars[Index].Length = Length;
    Dev->TestBars[Index].Flags = Flags;
    Dev->TestBars[Index].MaximumAddress = (Flags & PCI_ADDRESS_IO_SPACE) ? 0xFFFFULL : 0xFFFFFFFFULL;
    Dev->TestBars[Index].NextBar = (UCHAR)(Index + (((Flags & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT) ? 2 : 1));
    if (Flags & PCI_ADDRESS_IO_SPACE)
        Dev->PciConfig.Command |= PCI_ENABLE_IO_SPACE;
    else
        Dev->PciConfig.Command |= PCI_ENABLE_MEMORY_SPACE;
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR
FindDescriptorByType(PCM_RESOURCE_LIST List, UCHAR Type, ULONG Occurrence)
{
    PCM_PARTIAL_RESOURCE_LIST Partial;
    ULONG i, Seen = 0;

    if (!List || List->Count == 0)
        return NULL;

    Partial = &List->List[0].PartialResourceList;
    for (i = 0; i < Partial->Count; i++)
    {
        if (Partial->PartialDescriptors[i].Type == Type)
        {
            if (Seen == Occurrence)
                return &Partial->PartialDescriptors[i];
            Seen++;
        }
    }
    return NULL;
}

static void
VerifyDeviceMemMatchesCallback(
    PDEVICE_OBJECT PdoObj,
    ULONGLONG RawBarBase,
    ULONGLONG ExpectedCpuAddr,
    ULONG ExpectedBusInfoNumber)
{
    IRP Irp;
    IO_STACK_LOCATION Sp;
    DEVICE_NODE DevNode;
    PCM_RESOURCE_LIST BootRaw = NULL;
    PCM_RESOURCE_LIST BootTranslated = NULL;
    PIO_RESOURCE_REQUIREMENTS_LIST Reqs = NULL;
    PCM_RESOURCE_LIST AssignedRaw = NULL;
    PCM_RESOURCE_LIST AssignedTranslated = NULL;
    PPNP_BUS_INFORMATION BusInfo = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR BootMem;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR AssignedMem;
    PHYSICAL_ADDRESS BusAddr;
    PHYSICAL_ADDRESS CallbackTranslated;
    ULONG AddressSpace = 0;

    memset(&Irp, 0, sizeof(Irp));
    memset(&Sp, 0, sizeof(Sp));
    memset(&DevNode, 0, sizeof(DevNode));

    /* 1. Real PdoQueryResources (boot list) -> real IopTranslateResourceList */
    CHECK(PdoQueryResources(PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    BootRaw = (PCM_RESOURCE_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(BootRaw != NULL);
    if (BootRaw)
    {
        CHECK(BootRaw->List[0].InterfaceType == PCIBus);
        CHECK(IopTranslateResourceList(&DevNode, BootRaw, &BootTranslated) == STATUS_SUCCESS);
        CHECK(BootTranslated != NULL);
    }
    BootMem = FindDescriptorByType(BootTranslated, CmResourceTypeMemory, 0);
    CHECK(BootMem != NULL);
    if (BootMem)
        CHECK((ULONGLONG)BootMem->u.Memory.Start.QuadPart == ExpectedCpuAddr);

    /* 2. Real PdoQueryResourceRequirements -> real IopFixupResourceListWithRequirements -> real IopTranslateResourceList */
    Irp.IoStatus.Information = 0;
    CHECK(PdoQueryResourceRequirements(PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    Reqs = (PIO_RESOURCE_REQUIREMENTS_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(Reqs != NULL);
    if (Reqs)
    {
        CHECK(Reqs->InterfaceType == PCIBus);
        CHECK(IopFixupResourceListWithRequirements(Reqs, &AssignedRaw, &DevNode, NULL) == STATUS_SUCCESS);
        CHECK(AssignedRaw != NULL);
    }
    if (AssignedRaw)
    {
        CHECK(AssignedRaw->List[0].InterfaceType == PCIBus);
        CHECK(IopTranslateResourceList(&DevNode, AssignedRaw, &AssignedTranslated) == STATUS_SUCCESS);
        CHECK(AssignedTranslated != NULL);
    }
    AssignedMem = FindDescriptorByType(AssignedTranslated, CmResourceTypeMemory, 0);
    CHECK(AssignedMem != NULL);
    if (AssignedMem)
        CHECK((ULONGLONG)AssignedMem->u.Memory.Start.QuadPart == ExpectedCpuAddr);

    /* 3. Real BUS_INTERFACE_STANDARD.TranslateBusAddress callback */
    BusAddr.QuadPart = (LONGLONG)RawBarBase;
    CallbackTranslated.QuadPart = 0;
    CHECK(InterfaceBusTranslateBusAddress(PdoObj, BusAddr, 0x1000, &AddressSpace, &CallbackTranslated) == TRUE);
    CHECK(AddressSpace == 0);
    CHECK((ULONGLONG)CallbackTranslated.QuadPart == ExpectedCpuAddr);

    /* 4. Three-way agreement: boot list == assigned list == bus interface */
    if (BootMem && AssignedMem)
    {
        CHECK(BootMem->u.Memory.Start.QuadPart == CallbackTranslated.QuadPart);
        CHECK(AssignedMem->u.Memory.Start.QuadPart == CallbackTranslated.QuadPart);
        CHECK(BootMem->u.Memory.Start.QuadPart == AssignedMem->u.Memory.Start.QuadPart);
    }

    /* 5. Real PdoQueryBusInformation keeps bare enumeration bus number intact */
    Irp.IoStatus.Information = 0;
    CHECK(PdoQueryBusInformation(PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    BusInfo = (PPNP_BUS_INFORMATION)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(BusInfo != NULL);
    if (BusInfo)
    {
        CHECK(BusInfo->LegacyBusType == PCIBus);
        CHECK(BusInfo->BusNumber == ExpectedBusInfoNumber);
    }

    free(BusInfo);
    free(AssignedTranslated);
    free(AssignedRaw);
    free(Reqs);
    free(BootTranslated);
    free(BootRaw);
}

/* Case 1: Ahmed's exact regression (single ARM64 root on seg 2, bus 0x45, mem 0x301e2000 + 0xe0000000000) */
static void
TestSingleRootSegment2Exact(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root2;
    DEVICE_OBJECT FdoObj, PdoObj;
    FDO_DEVICE_EXTENSION FdoExt;
    PDO_DEVICE_EXTENSION PdoExt;
    PCI_DEVICE Dev;

    ResetTestState();
    Root2 = MakeRoot(2, 0x45, 0x45,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xE0000000000ULL,
                     FALSE, 0, 0, 0);
    HalpConfigurePciRootBridge(&Root2);

    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, 2, 0x45, TRUE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&PdoObj, 0x301E2000ULL, 0xE00301E2000ULL, 0x45);

    /* Also verify Fdo == NULL fallback uses PciDevice->Segment consistently */
    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, 2, 0x45, FALSE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&PdoObj, 0x301E2000ULL, 0xE00301E2000ULL, 0x45);
}

/* Case 2: Segment-2 I/O BAR filtering + Memory BAR + Port descriptor translation through IopTranslateResourceList */
static void
TestSingleRootSegment2IoAndMem(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root2;
    DEVICE_OBJECT FdoObj, PdoObj;
    FDO_DEVICE_EXTENSION FdoExt;
    PDO_DEVICE_EXTENSION PdoExt;
    PCI_DEVICE Dev;
    IRP Irp;
    IO_STACK_LOCATION Sp;
    DEVICE_NODE DevNode;
    PCM_RESOURCE_LIST BootRaw = NULL, BootTranslated = NULL;
    PIO_RESOURCE_REQUIREMENTS_LIST Reqs = NULL;
    PCM_RESOURCE_LIST AssignedRaw = NULL, AssignedTranslated = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR BootMem0, AssignedMem0;
    PHYSICAL_ADDRESS BusAddr, CbMem, CbIo;
    ULONG SpaceMem = 0, SpaceIo = 1;

    ResetTestState();
    Root2 = MakeRoot(2, 0x45, 0x45,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xE0000000000ULL,
                     TRUE, 0x0ULL, 0xFFFFULL, 0x3EFF0000ULL);
    HalpConfigurePciRootBridge(&Root2);

    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, 2, 0x45, TRUE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    SetBar(&Dev, 1, 0x1000ULL, 0x100ULL, PCI_ADDRESS_IO_SPACE);

    memset(&Irp, 0, sizeof(Irp));
    memset(&Sp, 0, sizeof(Sp));
    memset(&DevNode, 0, sizeof(DevNode));

    /* On ARM64, MMIO-decoded I/O BARs are omitted by PciPdoIoBarReachable while the Memory BAR translates on seg 2. */
    CHECK(PdoQueryResources(&PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    BootRaw = (PCM_RESOURCE_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(BootRaw != NULL);
    if (BootRaw)
    {
        CHECK(FindDescriptorByType(BootRaw, CmResourceTypePort, 0) == NULL);
        CHECK(IopTranslateResourceList(&DevNode, BootRaw, &BootTranslated) == STATUS_SUCCESS);
    }

    Irp.IoStatus.Information = 0;
    CHECK(PdoQueryResourceRequirements(&PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    Reqs = (PIO_RESOURCE_REQUIREMENTS_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(Reqs != NULL);
    if (Reqs)
        CHECK(IopFixupResourceListWithRequirements(Reqs, &AssignedRaw, &DevNode, NULL) == STATUS_SUCCESS);
    if (AssignedRaw)
    {
        CHECK(FindDescriptorByType(AssignedRaw, CmResourceTypePort, 0) == NULL);
        CHECK(IopTranslateResourceList(&DevNode, AssignedRaw, &AssignedTranslated) == STATUS_SUCCESS);
    }

    BootMem0 = FindDescriptorByType(BootTranslated, CmResourceTypeMemory, 0);
    AssignedMem0 = FindDescriptorByType(AssignedTranslated, CmResourceTypeMemory, 0);

    BusAddr.QuadPart = 0x301E2000LL;
    CHECK(InterfaceBusTranslateBusAddress(&PdoObj, BusAddr, 0x1000, &SpaceMem, &CbMem) == TRUE);
    CHECK(SpaceMem == 0 && (ULONGLONG)CbMem.QuadPart == 0xE00301E2000ULL);

    BusAddr.QuadPart = 0x1000LL;
    CHECK(InterfaceBusTranslateBusAddress(&PdoObj, BusAddr, 0x100, &SpaceIo, &CbIo) == TRUE);
    CHECK(SpaceIo == 0 && (ULONGLONG)CbIo.QuadPart == 0x3EFF1000ULL);

    CHECK(BootMem0 != NULL && AssignedMem0 != NULL);
    if (BootMem0 && AssignedMem0)
    {
        CHECK(BootMem0->u.Memory.Start.QuadPart == CbMem.QuadPart);
        CHECK(AssignedMem0->u.Memory.Start.QuadPart == CbMem.QuadPart);
    }

    /* A raw CmResourceTypePort list carrying PCI's BusNumber translates via seg 2 to MMIO matching the callback. */
    if (BootRaw)
    {
        CM_RESOURCE_LIST PortList;
        PCM_RESOURCE_LIST PortTranslated = NULL;

        memset(&PortList, 0, sizeof(PortList));
        PortList.Count = 1;
        PortList.List[0].InterfaceType = BootRaw->List[0].InterfaceType;
        PortList.List[0].BusNumber = BootRaw->List[0].BusNumber;
        PortList.List[0].PartialResourceList.Version = 1;
        PortList.List[0].PartialResourceList.Revision = 1;
        PortList.List[0].PartialResourceList.Count = 1;
        PortList.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypePort;
        PortList.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart = 0x1000LL;
        PortList.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length = 0x100;

        CHECK(IopTranslateResourceList(&DevNode, &PortList, &PortTranslated) == STATUS_SUCCESS);
        CHECK(PortTranslated != NULL);
        if (PortTranslated)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = &PortTranslated->List[0].PartialResourceList.PartialDescriptors[0];
            CHECK(Desc->Type == CmResourceTypeMemory);
            CHECK(Desc->u.Memory.Start.QuadPart == CbIo.QuadPart);
        }
        free(PortTranslated);
    }

    free(AssignedTranslated);
    free(AssignedRaw);
    free(Reqs);
    free(BootTranslated);
    free(BootRaw);
}

/* Case 3: Segment-0 control preserves exact BusNumber and blocks cross-segment aliasing */
static void
TestSingleRootSegment0Control(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0;
    DEVICE_OBJECT FdoObj, PdoObj;
    FDO_DEVICE_EXTENSION FdoExt;
    PDO_DEVICE_EXTENSION PdoExt;
    PCI_DEVICE Dev;
    IRP Irp;
    IO_STACK_LOCATION Sp;
    PCM_RESOURCE_LIST BootRaw = NULL;
    PIO_RESOURCE_REQUIREMENTS_LIST Reqs = NULL;

    ResetTestState();
    Root0 = MakeRoot(0, 0x45, 0x45,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xE0000000000ULL,
                     FALSE, 0, 0, 0);
    HalpConfigurePciRootBridge(&Root0);

    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, 0, 0x45, TRUE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&PdoObj, 0x301E2000ULL, 0xE00301E2000ULL, 0x45);

    /* Confirm Segment-0 BusNumber header values remain bare 0x45 */
    memset(&Irp, 0, sizeof(Irp));
    memset(&Sp, 0, sizeof(Sp));
    CHECK(PdoQueryResources(&PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    BootRaw = (PCM_RESOURCE_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(BootRaw != NULL && BootRaw->List[0].BusNumber == 0x45);

    Irp.IoStatus.Information = 0;
    CHECK(PdoQueryResourceRequirements(&PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    Reqs = (PIO_RESOURCE_REQUIREMENTS_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(Reqs != NULL && Reqs->BusNumber == 0x45);

    free(Reqs);
    free(BootRaw);

    /* Unconfigured segment 2 must NOT alias segment 0's window */
    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, 2, 0x45, TRUE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&PdoObj, 0x301E2000ULL, 0x301E2000ULL, 0x45);
}

/* Case 4: Dual roots sharing bus 0x45 in BOTH registration orders (0 then 2, 2 then 0) */
static void
TestDualRootsSameBusBothOrders(BOOLEAN Seg2First)
{
    HAL_ACPI_PCI_ROOT_INFO Root0, Root2;
    DEVICE_OBJECT Fdo0, Pdo0, Fdo2, Pdo2;
    FDO_DEVICE_EXTENSION FdoExt0, FdoExt2;
    PDO_DEVICE_EXTENSION PdoExt0, PdoExt2;
    PCI_DEVICE Dev0, Dev2;

    ResetTestState();
    Root0 = MakeRoot(0, 0x45, 0x45,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0x10000000000ULL,
                     TRUE, 0x0ULL, 0xFFFFULL, 0x3EFF0000ULL);
    Root2 = MakeRoot(2, 0x45, 0x45,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xE0000000000ULL,
                     TRUE, 0x0ULL, 0xFFFFULL, 0x5EFF0000ULL);

    if (Seg2First)
    {
        HalpConfigurePciRootBridge(&Root2);
        HalpConfigurePciRootBridge(&Root0);
    }
    else
    {
        HalpConfigurePciRootBridge(&Root0);
        HalpConfigurePciRootBridge(&Root2);
    }

    InitType0Pdo(&Fdo0, &FdoExt0, &Pdo0, &PdoExt0, &Dev0, 0, 0x45, TRUE);
    SetBar(&Dev0, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&Pdo0, 0x301E2000ULL, 0x100301E2000ULL, 0x45);

    InitType0Pdo(&Fdo2, &FdoExt2, &Pdo2, &PdoExt2, &Dev2, 2, 0x45, TRUE);
    SetBar(&Dev2, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&Pdo2, 0x301E2000ULL, 0xE00301E2000ULL, 0x45);
}

/* Case 5: Type-1 PCI-to-PCI bridge on Segment 2 (and Segment 0) through real FdoStartDevice */
static void
TestType1BridgeAndFdoStartDevice(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root0, Root2;
    DEVICE_OBJECT ParentFdoObj, BridgePdoObj, ChildFdoObj;
    FDO_DEVICE_EXTENSION ParentFdoExt, ChildFdoExt;
    PDO_DEVICE_EXTENSION BridgePdoExt;
    PCI_DEVICE BridgeDev;
    IRP Irp;
    IO_STACK_LOCATION Sp;
    DEVICE_NODE DevNode;
    PCM_RESOURCE_LIST BootRaw = NULL, BootTranslated = NULL;
    PIO_RESOURCE_REQUIREMENTS_LIST Reqs = NULL;
    PCM_RESOURCE_LIST AssignedRaw = NULL, AssignedTranslated = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR BusDesc, Mem0, MemWin;
    PHYSICAL_ADDRESS BusAddr, CbAddr;
    ULONG Space = 0;

    ResetTestState();
    Root0 = MakeRoot(0, 0x40, 0x4F,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0x10000000000ULL,
                     FALSE, 0, 0, 0);
    Root2 = MakeRoot(2, 0x40, 0x4F,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xE0000000000ULL,
                     FALSE, 0, 0, 0);
    HalpConfigurePciRootBridge(&Root0);
    HalpConfigurePciRootBridge(&Root2);

    /* Type-1 bridge on Segment 2, PrimaryBus=0x40, SecondaryBus=0x45, BAR0=0x301e2000, MemWin=0x30200000..0x302fffff */
    memset(&ParentFdoObj, 0, sizeof(ParentFdoObj));
    memset(&ParentFdoExt, 0, sizeof(ParentFdoExt));
    memset(&BridgePdoObj, 0, sizeof(BridgePdoObj));
    memset(&BridgePdoExt, 0, sizeof(BridgePdoExt));
    memset(&BridgeDev, 0, sizeof(BridgeDev));

    ParentFdoExt.BusSegment = 2;
    ParentFdoExt.BusNumber = 0x40;
    ParentFdoExt.BusRangeStart = 0x40;
    ParentFdoExt.BusRangeEnd = 0x4F;
    ParentFdoObj.DeviceExtension = &ParentFdoExt;

    BridgeDev.Segment = 2;
    BridgeDev.BusNumber = 0x40;
    BridgeDev.PciConfig.VendorID = 0x1B36;
    BridgeDev.PciConfig.DeviceID = 0x000C;
    BridgeDev.PciConfig.BaseClass = PCI_CLASS_BRIDGE_DEV;
    BridgeDev.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    BridgeDev.PciConfig.Command = PCI_ENABLE_MEMORY_SPACE;
    BridgeDev.PciConfig.u.type1.PrimaryBus = 0x40;
    BridgeDev.PciConfig.u.type1.SecondaryBus = 0x45;
    BridgeDev.PciConfig.u.type1.SubordinateBus = 0x45;
    BridgeDev.PciConfig.u.type1.IOBase = 0xF0;
    BridgeDev.PciConfig.u.type1.IOLimit = 0x00;
    BridgeDev.PciConfig.u.type1.MemoryBase = 0x3020;
    BridgeDev.PciConfig.u.type1.MemoryLimit = 0x3020;
    BridgeDev.PciConfig.u.type1.PrefetchBase = 0xFFF0;
    BridgeDev.PciConfig.u.type1.PrefetchLimit = 0x0000;
    SetBar(&BridgeDev, 0, 0x301E2000ULL, 0x1000ULL, 0);

    BridgePdoExt.Fdo = &ParentFdoObj;
    BridgePdoExt.PciDevice = &BridgeDev;
    BridgePdoObj.DeviceExtension = &BridgePdoExt;

    memset(&Irp, 0, sizeof(Irp));
    memset(&Sp, 0, sizeof(Sp));
    memset(&DevNode, 0, sizeof(DevNode));

    /* Boot list */
    CHECK(PdoQueryResources(&BridgePdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    BootRaw = (PCM_RESOURCE_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(BootRaw != NULL);
    if (BootRaw)
    {
        CHECK(BootRaw->List[0].BusNumber == ((2UL << 8) | 0x45UL));
        BusDesc = FindDescriptorByType(BootRaw, CmResourceTypeBusNumber, 0);
        CHECK(BusDesc != NULL && BusDesc->u.BusNumber.Start == 0x45 && BusDesc->u.BusNumber.Length == 1);
        CHECK(IopTranslateResourceList(&DevNode, BootRaw, &BootTranslated) == STATUS_SUCCESS);
    }

    /* Assigned list */
    Irp.IoStatus.Information = 0;
    CHECK(PdoQueryResourceRequirements(&BridgePdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    Reqs = (PIO_RESOURCE_REQUIREMENTS_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(Reqs != NULL);
    if (Reqs)
    {
        CHECK(Reqs->BusNumber == ((2UL << 8) | 0x45UL));
        CHECK(IopFixupResourceListWithRequirements(Reqs, &AssignedRaw, &DevNode, NULL) == STATUS_SUCCESS);
    }
    if (AssignedRaw)
    {
        CHECK(AssignedRaw->List[0].BusNumber == ((2UL << 8) | 0x45UL));
        BusDesc = FindDescriptorByType(AssignedRaw, CmResourceTypeBusNumber, 0);
        CHECK(BusDesc != NULL && BusDesc->u.BusNumber.Start == 0x45 && BusDesc->u.BusNumber.Length == 1);
        CHECK(IopTranslateResourceList(&DevNode, AssignedRaw, &AssignedTranslated) == STATUS_SUCCESS);
    }

    /* Verify bridge BAR0 + memory window translate through Segment 2 and match bus interface */
    BusAddr.QuadPart = 0x301E2000LL;
    Space = 0;
    CHECK(InterfaceBusTranslateBusAddress(&BridgePdoObj, BusAddr, 0x1000, &Space, &CbAddr) == TRUE);
    CHECK((ULONGLONG)CbAddr.QuadPart == 0xE00301E2000ULL);

    Mem0 = FindDescriptorByType(BootTranslated, CmResourceTypeMemory, 0);
    MemWin = FindDescriptorByType(BootTranslated, CmResourceTypeMemory, 1);
    CHECK(Mem0 != NULL && (ULONGLONG)Mem0->u.Memory.Start.QuadPart == 0xE00301E2000ULL);
    CHECK(MemWin != NULL && (ULONGLONG)MemWin->u.Memory.Start.QuadPart == 0xE0030200000ULL);

    Mem0 = FindDescriptorByType(AssignedTranslated, CmResourceTypeMemory, 0);
    MemWin = FindDescriptorByType(AssignedTranslated, CmResourceTypeMemory, 1);
    CHECK(Mem0 != NULL && (ULONGLONG)Mem0->u.Memory.Start.QuadPart == 0xE00301E2000ULL);
    CHECK(MemWin != NULL && (ULONGLONG)MemWin->u.Memory.Start.QuadPart == 0xE0030200000ULL);

    /* Feed raw Assigned list into REAL FdoStartDevice: enumeration bus == 0x45, segment == 2! */
    memset(&ChildFdoObj, 0, sizeof(ChildFdoObj));
    memset(&ChildFdoExt, 0, sizeof(ChildFdoExt));
    ChildFdoObj.DeviceExtension = &ChildFdoExt;
    memset(&Irp, 0, sizeof(Irp));
    memset(&Sp, 0, sizeof(Sp));
    Sp.Parameters.StartDevice.AllocatedResources = AssignedRaw;
    Irp.CurrentStackLocation = &Sp;

    SpyMsiQueryCount = 0;
    CHECK(FdoStartDevice(&ChildFdoObj, &Irp) == STATUS_SUCCESS);
    CHECK(ChildFdoExt.BusNumber == 0x45);
    CHECK(ChildFdoExt.BusRangeStart == 0x45);
    CHECK(ChildFdoExt.BusRangeEnd == 0x45);
    CHECK(ChildFdoExt.BusSegment == 2);
    CHECK(SpyMsiQueryCount == 1);
    CHECK(SpyMsiQuerySegment == 2);
    CHECK(SpyMsiQueryBus == 0x45);
    free(ChildFdoExt.IoWindows);
    free(ChildFdoExt.MemoryWindows);

    /* Also test FdoStartDevice rejects invalid segment > MAXUSHORT on PCIBus */
    {
        CM_RESOURCE_LIST BadList;
        memset(&BadList, 0, sizeof(BadList));
        BadList.Count = 1;
        BadList.List[0].InterfaceType = PCIBus;
        BadList.List[0].BusNumber = 0x01000045UL;
        BadList.List[0].PartialResourceList.Version = 1;
        BadList.List[0].PartialResourceList.Revision = 1;
        BadList.List[0].PartialResourceList.Count = 0;

        memset(&ChildFdoExt, 0, sizeof(ChildFdoExt));
        Sp.Parameters.StartDevice.AllocatedResources = &BadList;
        CHECK(FdoStartDevice(&ChildFdoObj, &Irp) == STATUS_INVALID_PARAMETER);
    }

    free(AssignedTranslated);
    free(AssignedRaw);
    free(Reqs);
    free(BootTranslated);
    free(BootRaw);
}

/* Case 6: Line interrupt semantics on Segment 2 PCI AND untouched non-PCI (Internal / Isa) */
static void
TestInterruptAndNonPciSemantics(void)
{
    HAL_ACPI_PCI_ROOT_INFO Root2;
    DEVICE_OBJECT FdoObj, PdoObj;
    FDO_DEVICE_EXTENSION FdoExt;
    PDO_DEVICE_EXTENSION PdoExt;
    PCI_DEVICE Dev;
    IRP Irp;
    IO_STACK_LOCATION Sp;
    DEVICE_NODE DevNode;
    PCM_RESOURCE_LIST BootRaw = NULL, BootTranslated = NULL;
    PIO_RESOURCE_REQUIREMENTS_LIST Reqs = NULL;
    PCM_RESOURCE_LIST AssignedRaw = NULL, AssignedTranslated = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR MemDesc, IntDesc;

    ResetTestState();
    Root2 = MakeRoot(2, 0x45, 0x45,
                     TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xE0000000000ULL,
                     FALSE, 0, 0, 0);
    HalpConfigurePciRootBridge(&Root2);

    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, 2, 0x45, TRUE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    Dev.PciConfig.u.type0.InterruptPin = 1;
    Dev.PciConfig.u.type0.InterruptLine = 0x24;
    Dev.TestRoutedLine = 0x24;

    memset(&Irp, 0, sizeof(Irp));
    memset(&Sp, 0, sizeof(Sp));
    memset(&DevNode, 0, sizeof(DevNode));

    /* Boot path with Memory BAR + Line Interrupt */
    CHECK(PdoQueryResources(&PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    BootRaw = (PCM_RESOURCE_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(BootRaw != NULL);
    SpyIntCallCount = 0;
    CHECK(IopTranslateResourceList(&DevNode, BootRaw, &BootTranslated) == STATUS_SUCCESS);
    CHECK(SpyIntCallCount == 1);
    CHECK(SpyIntInterface == PCIBus);
    CHECK(SpyIntBusNumber == 0x45);
    CHECK(SpyIntLevel == 0x24);
    CHECK(SpyIntVector == 0x24);
    MemDesc = FindDescriptorByType(BootTranslated, CmResourceTypeMemory, 0);
    IntDesc = FindDescriptorByType(BootTranslated, CmResourceTypeInterrupt, 0);
    CHECK(MemDesc != NULL && (ULONGLONG)MemDesc->u.Memory.Start.QuadPart == 0xE00301E2000ULL);
    CHECK(IntDesc != NULL && IntDesc->u.Interrupt.Vector == 0x124 && IntDesc->u.Interrupt.Level == 6);

    /* Assigned path with Memory BAR + Line Interrupt */
    Irp.IoStatus.Information = 0;
    CHECK(PdoQueryResourceRequirements(&PdoObj, &Irp, &Sp) == STATUS_SUCCESS);
    Reqs = (PIO_RESOURCE_REQUIREMENTS_LIST)(ULONG_PTR)Irp.IoStatus.Information;
    CHECK(Reqs != NULL);
    CHECK(IopFixupResourceListWithRequirements(Reqs, &AssignedRaw, &DevNode, NULL) == STATUS_SUCCESS);
    SpyIntCallCount = 0;
    CHECK(IopTranslateResourceList(&DevNode, AssignedRaw, &AssignedTranslated) == STATUS_SUCCESS);
    CHECK(SpyIntCallCount == 1);
    CHECK(SpyIntInterface == PCIBus);
    CHECK(SpyIntBusNumber == 0x45);
    CHECK(SpyIntLevel == 0x24);
    CHECK(SpyIntVector == 0x24);
    MemDesc = FindDescriptorByType(AssignedTranslated, CmResourceTypeMemory, 0);
    IntDesc = FindDescriptorByType(AssignedTranslated, CmResourceTypeInterrupt, 0);
    CHECK(MemDesc != NULL && (ULONGLONG)MemDesc->u.Memory.Start.QuadPart == 0xE00301E2000ULL);
    CHECK(IntDesc != NULL && IntDesc->u.Interrupt.Vector == 0x124);

    free(AssignedTranslated);
    free(AssignedRaw);
    free(Reqs);
    free(BootTranslated);
    free(BootRaw);

    /* Non-PCI (Internal & Isa) must pass Full->BusNumber untouched and ignore PCI windows */
    {
        struct
        {
            CM_RESOURCE_LIST Base;
            CM_PARTIAL_RESOURCE_DESCRIPTOR Extra;
        } NonPci;
        PCM_RESOURCE_LIST NonPciTranslated = NULL;

        memset(&NonPci, 0, sizeof(NonPci));
        NonPci.Base.Count = 1;
        NonPci.Base.List[0].InterfaceType = Internal;
        NonPci.Base.List[0].BusNumber = 0x1234;
        NonPci.Base.List[0].PartialResourceList.Version = 1;
        NonPci.Base.List[0].PartialResourceList.Revision = 1;
        NonPci.Base.List[0].PartialResourceList.Count = 2;
        NonPci.Base.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
        NonPci.Base.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = 0x301E2000LL;
        NonPci.Base.List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Length = 0x1000;
        NonPci.Extra.Type = CmResourceTypeInterrupt;
        NonPci.Extra.u.Interrupt.Level = 0x30;
        NonPci.Extra.u.Interrupt.Vector = 0x30;

        SpyIntCallCount = 0;
        CHECK(IopTranslateResourceList(&DevNode, &NonPci.Base, &NonPciTranslated) == STATUS_SUCCESS);
        CHECK(SpyIntCallCount == 1);
        CHECK(SpyIntInterface == Internal);
        CHECK(SpyIntBusNumber == 0x1234);
        CHECK(SpyIntLevel == 0x30);
        CHECK(SpyIntVector == 0x30);
        MemDesc = FindDescriptorByType(NonPciTranslated, CmResourceTypeMemory, 0);
        CHECK(MemDesc != NULL && (ULONGLONG)MemDesc->u.Memory.Start.QuadPart == 0x301E2000ULL);
        free(NonPciTranslated);

        NonPci.Base.List[0].InterfaceType = Isa;
        NonPci.Base.List[0].BusNumber = 0x345;
        NonPci.Base.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypePort;
        NonPci.Base.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart = 0x3F8;
        NonPci.Base.List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length = 8;
        NonPciTranslated = NULL;
        SpyIntCallCount = 0;
        CHECK(IopTranslateResourceList(&DevNode, &NonPci.Base, &NonPciTranslated) == STATUS_SUCCESS);
        CHECK(SpyIntCallCount == 1);
        CHECK(SpyIntInterface == Isa);
        CHECK(SpyIntBusNumber == 0x345);
        CHECK(SpyIntLevel == 0x30);
        CHECK(SpyIntVector == 0x30);
        CHECK(NonPciTranslated->List[0].PartialResourceList.PartialDescriptors[0].Type == CmResourceTypePort);
        CHECK(NonPciTranslated->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Start.QuadPart == 0x3F8);
        free(NonPciTranslated);
    }
}

/* Case 7: MAXUSHORT segment (0xFFFF) and max bus (0xFF) boundary */
static void
TestMaxSegmentAndBusBoundary(void)
{
    HAL_ACPI_PCI_ROOT_INFO RootMax;
    DEVICE_OBJECT FdoObj, PdoObj;
    FDO_DEVICE_EXTENSION FdoExt;
    PDO_DEVICE_EXTENSION PdoExt;
    PCI_DEVICE Dev;

    ResetTestState();
    RootMax = MakeRoot(MAXUSHORT, 0xFF, 0xFF,
                       TRUE, 0x30000000ULL, 0x30FFFFFFULL, 0xF0000000000ULL,
                       FALSE, 0, 0, 0);
    HalpConfigurePciRootBridge(&RootMax);

    InitType0Pdo(&FdoObj, &FdoExt, &PdoObj, &PdoExt, &Dev, MAXUSHORT, 0xFF, TRUE);
    SetBar(&Dev, 0, 0x301E2000ULL, 0x1000ULL, 0);
    VerifyDeviceMemMatchesCallback(&PdoObj, 0x301E2000ULL, 0xF00301E2000ULL, 0xFF);
}

/* Case 8: Real hookhal.c PciFindFdoByBusNumber cross-segment lookup (both list orders, bounds, no 16-bit wrap) */
static void
TestHookHalFindFdoCrossSegment(void)
{
    FDO_DEVICE_EXTENSION FdoSeg0, FdoSeg2, FdoSegMax;
    KSPIN_LOCK DummyLock = 0;
    int Order;

    for (Order = 0; Order < 2; Order++)
    {
        ResetTestState();
        memset(&FdoSeg0, 0, sizeof(FdoSeg0));
        memset(&FdoSeg2, 0, sizeof(FdoSeg2));
        memset(&FdoSegMax, 0, sizeof(FdoSegMax));

        FdoSeg0.BusSegment = 0;
        FdoSeg0.BusNumber = 0x45;
        FdoSeg0.BusRangeStart = 0x40;
        FdoSeg0.BusRangeEnd = 0x4F;

        FdoSeg2.BusSegment = 2;
        FdoSeg2.BusNumber = 0x45;
        FdoSeg2.BusRangeStart = 0x40;
        FdoSeg2.BusRangeEnd = 0x4F;

        FdoSegMax.BusSegment = MAXUSHORT;
        FdoSegMax.BusNumber = 0xFF;
        FdoSegMax.BusRangeStart = 0xF0;
        FdoSegMax.BusRangeEnd = 0xFF;

        if (Order == 0)
        {
            ExInterlockedInsertTailList(&PciFdoExtensionListHead, &FdoSeg0.ListEntry, &DummyLock);
            ExInterlockedInsertTailList(&PciFdoExtensionListHead, &FdoSeg2.ListEntry, &DummyLock);
        }
        else
        {
            ExInterlockedInsertTailList(&PciFdoExtensionListHead, &FdoSeg2.ListEntry, &DummyLock);
            ExInterlockedInsertTailList(&PciFdoExtensionListHead, &FdoSeg0.ListEntry, &DummyLock);
        }
        ExInterlockedInsertTailList(&PciFdoExtensionListHead, &FdoSegMax.ListEntry, &DummyLock);

        /* Segment 0 and Segment 2 sharing bus 0x45 resolve to their distinct FDOs in both orders */
        CHECK(PciFindFdoByBusNumber(0x45UL) == &FdoSeg0);
        CHECK(PciFindFdoByBusNumber((2UL << 8) | 0x45UL) == &FdoSeg2);
        CHECK(PciFindFdoByBusNumber(((ULONG)MAXUSHORT << 8) | 0xFFUL) == &FdoSegMax);

        /* Unregistered segment or out-of-range bus returns NULL without cross-segment aliasing */
        CHECK(PciFindFdoByBusNumber((3UL << 8) | 0x45UL) == NULL);
        CHECK(PciFindFdoByBusNumber((2UL << 8) | 0x50UL) == NULL);
        CHECK(PciFindFdoByBusNumber((0UL << 8) | 0x3FUL) == NULL);

        /* Segment value > MAXUSHORT must not truncate/wrap onto Segment 0 */
        CHECK(PciFindFdoByBusNumber(0x01000045UL) == NULL);
    }
}

int
main(void)
{
    TestSingleRootSegment2Exact();
    TestSingleRootSegment2IoAndMem();
    TestSingleRootSegment0Control();
    TestDualRootsSameBusBothOrders(FALSE);
    TestDualRootsSameBusBothOrders(TRUE);
    TestType1BridgeAndFdoStartDevice();
    TestInterruptAndNonPciSemantics();
    TestMaxSegmentAndBusBoundary();
    TestHookHalFindFdoCrossSegment();

    printf("pci.pnp_resource_translate_arm64_hal: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
