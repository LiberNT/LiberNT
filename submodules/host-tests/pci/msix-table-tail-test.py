# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A PCI function starts although its MSI-X table does not hold the entries past its messages
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

import argparse
from pathlib import Path
import subprocess
import tempfile


def function(source: str, name: str) -> str:
    signature = source.index("\n" + name + "(\n")
    while source[source.index(")\n", signature):].startswith(");"):
        signature = source.index("\n" + name + "(\n", signature + 1)
    start = source.rfind("\n\n", 0, signature) + 2
    return source[start:source.index("\n}\n", signature) + 3]


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
pdo = (args.root / "drivers/bus/pci/pdo.c").read_text()

fixture = r"""
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, KIRQL;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef uint64_t ULONGLONG, KAFFINITY;
typedef union { struct { ULONG LowPart, HighPart; }; int64_t QuadPart; } PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS;
#define TRUE 1
#define FALSE 0
#define IN
#define _In_
#define _Out_
#define _Inout_
#define _In_reads_(n)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DBGPRINT(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)

static int Failures;
static const char *Case;
#define CHECK(x) do { if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)
#define ASSERT(x) CHECK(x)

#define PASSIVE_LEVEL 0
#define NonPagedPool 0
#define MmNonCached 0
#define TAG_PCI 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define KeMemoryBarrier() ((void)0)
#define KeQueryActiveProcessors() ((KAFFINITY)0xF)
#define ExAllocatePoolWithTag(Type, Size, Tag) malloc(Size)
#define ExFreePoolWithTag(Pointer, Tag) free(Pointer)
static PVOID InterlockedExchangePointer(PVOID *Target, PVOID Value) { PVOID Old = *Target; *Target = Value; return Old; }

#define PCI_INVALID_VENDORID 0xFFFF
#define PCI_COMMON_HDR_LENGTH 64
#define PCI_TYPE0_ADDRESSES 6
#define PCI_DEVICE_TYPE 0
#define PCI_CONFIGURATION_TYPE(c) ((c)->HeaderType & 0x7F)
#define PCI_CLASS_MASS_STORAGE_CTLR 0x01
#define PCI_CLASS_DISPLAY_CTLR 0x03
#define PCI_ENABLE_IO_SPACE 0x0001
#define PCI_ENABLE_MEMORY_SPACE 0x0002
#define PCI_ENABLE_BUS_MASTER 0x0004
#define PCI_COMMAND_INTX_DISABLE 0x0400
#define PCI_ADDRESS_IO_SPACE 0x00000001
#define PCI_ADDRESS_MEMORY_TYPE_MASK 0x00000006
#define PCI_TYPE_64BIT 4
#define PCI_ADDRESS_MEMORY_ADDRESS_MASK_64 0xFFFFFFFFFFFFFFF0ULL
#define PCI_MSI_FLAGS 2
#define PCI_MSI_FLAGS_ENABLE 0x0001
#define PCI_MSIX_FLAGS 2
#define PCI_MSIX_FLAGS_ENABLE 0x8000
#define PCI_MSIX_FLAGS_MASKALL 0x4000

typedef struct
{
    USHORT VendorID, DeviceID, Command, Status;
    UCHAR RevisionID, ProgIf, SubClass, BaseClass, CacheLineSize, LatencyTimer, HeaderType, BIST;
    union { struct { ULONG BaseAddresses[PCI_TYPE0_ADDRESSES]; } type0; } u;
    ULONG Rest[6];
} PCI_COMMON_CONFIG;
_Static_assert(sizeof(PCI_COMMON_CONFIG) == PCI_COMMON_HDR_LENGTH, "configuration header");
typedef struct { union { struct { ULONG DeviceNumber : 5, FunctionNumber : 3, Reserved : 24; } bits; ULONG AsULONG; } u; } PCI_SLOT_NUMBER;
typedef struct
{
    PCI_COMMON_CONFIG PciConfig;
    ULONG BusNumber;
    PCI_SLOT_NUMBER SlotNumber;
    UCHAR MsiCapability, MsixCapability, MsixTableBir;
    USHORT MsixControl, MsixTableSize;
    ULONG MsixTableOffset, MsixRouteCount;
    PVOID MsixRoutes, MsixConfigTable;
    PULONG MsixEntryMessages;
    BOOLEAN EnableBusMaster, EnableMemorySpace, EnableIoSpace;
} PCI_DEVICE, *PPCI_DEVICE;

typedef enum { PowerDeviceUnspecified, PowerDeviceD0 } DEVICE_POWER_STATE;
typedef union { DEVICE_POWER_STATE DeviceState; } POWER_STATE;
typedef enum { SystemPowerState, DevicePowerState } POWER_STATE_TYPE;
#define ACPI_PCI_SET_POWER_FLAG_FORCE 1
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { struct { DEVICE_POWER_STATE DevicePowerState; } Common; PPCI_DEVICE PciDevice; PDEVICE_OBJECT Fdo; } PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;
typedef struct { USHORT BusSegment; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;

#define CmResourceTypePort 1
#define CmResourceTypeInterrupt 2
#define CmResourceTypeMemory 3
#define CmResourceTypeMemoryLarge 7
#define CM_RESOURCE_INTERRUPT_MESSAGE 2
#define TEST_ENTRIES 32
typedef struct
{
    UCHAR Type;
    USHORT Flags;
    union
    {
        struct { ULONG Level, Vector; KAFFINITY Affinity; } Interrupt;
        struct { struct { USHORT MessageCount; ULONG Vector; KAFFINITY Affinity; } Raw; } MessageInterrupt;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { struct { ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[TEST_ENTRIES + 1]; } PartialResourceList; } CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;
typedef struct { ULONG Count; CM_FULL_RESOURCE_DESCRIPTOR List[1]; } CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;
#define PCI_MSG_RAW(d) (&(d)->u.MessageInterrupt.Raw)
#define CmiGetNextResourceDescriptor(d) ((d) + 1)
typedef struct { int Unused; } IRP, *PIRP;
typedef struct { struct { struct { PCM_RESOURCE_LIST AllocatedResources, AllocatedResourcesTranslated; } StartDevice; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define TEST_MSIX_CAPABILITY 0x40
#define TEST_BAR 0xFEBF0000U
#define TEST_TABLE_OFFSET 0x2000
#define TEST_FIRST_VECTOR 0xA0
#define TEST_MESSAGES 5
#define TEST_HELD_ENTRIES 17

/* The modelled function holds only the first HeldEntries of the TEST_ENTRIES its capability reports */
static _Alignas(ULONG) UCHAR Config[256];
static ULONG Table[TEST_ENTRIES][4];
static ULONG HeldEntries;
static ULONG Mappings;

static ULONG ReadTable(const ULONG *Register)
{
    size_t Index = (size_t)(Register - &Table[0][0]);

    CHECK(Mappings == 1 && Index < TEST_ENTRIES * 4);
    return Table[Index / 4][Index % 4];
}

static void WriteTable(ULONG *Register, ULONG Value)
{
    size_t Index = (size_t)(Register - &Table[0][0]);

    CHECK(Mappings == 1 && Index < TEST_ENTRIES * 4);
    CHECK(!(*(USHORT *)&Config[TEST_MSIX_CAPABILITY + PCI_MSIX_FLAGS] & PCI_MSIX_FLAGS_ENABLE));
    if (Index / 4 < HeldEntries)
        Table[Index / 4][Index % 4] = Value;
}
#define READ_REGISTER_ULONG(r) ReadTable(r)
#define WRITE_REGISTER_ULONG(r, v) WriteTable((r), (v))

static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Address, size_t Size, int Type)
{
    (void)Type;
    CHECK(Address.QuadPart == TEST_BAR + TEST_TABLE_OFFSET && Size == sizeof(Table));
    Mappings++;
    return Table;
}

static void MmUnmapIoSpace(PVOID Address, size_t Size)
{
    CHECK(Address == Table && Size == sizeof(Table));
    Mappings--;
}

static ULONG PciReadDeviceConfig(PPCI_DEVICE Device, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Device;
    memcpy(Buffer, &Config[Offset], Length);
    return Length;
}

static ULONG PciPdoGetBusDataByOffset(PPDO_DEVICE_EXTENSION Extension, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return PciReadDeviceConfig(Extension->PciDevice, Buffer, Offset, Length);
}

static ULONG PciPdoSetBusDataByOffset(PPDO_DEVICE_EXTENSION Extension, PVOID Buffer, ULONG Offset, ULONG Length)
{
    (void)Extension;
    memcpy(&Config[Offset], Buffer, Length);
    return Length;
}

static void PciPdoClearConfigBit(PPDO_DEVICE_EXTENSION Extension, ULONG Offset, USHORT Bit)
{
    (void)Extension;
    *(USHORT *)&Config[Offset] &= ~Bit;
}

#define PciPdoGetBusData(Extension, Buffer, Length) PciPdoGetBusDataByOffset((Extension), (Buffer), 0, (Length))
#define PciPdoCacheMsiInfo(Extension) ((void)0)
#define PciGetPowerLevel(Device) PowerDeviceD0
#define PciSetPowerLevel(Device, State) ((void)0)
#define PciPdoAlignMaxPayloadSize(Extension) ((void)0)
#define PciPdoProgramType0Bars(Extension, List) STATUS_SUCCESS
#define PciPdoProgramBridgeWindows(Extension, List) STATUS_SUCCESS
#define PciPdoPublishDeviceProperties(Extension) ((void)0)
#define PciPdoEnableMsi(Extension, Raw, Translated) STATUS_NOT_SUPPORTED

static NTSTATUS PciAcpiSetPower(USHORT Segment, ULONG Bus, ULONG Device, ULONG Function, ULONG State, ULONG Flags, PVOID Result)
{
    (void)Segment; (void)Bus; (void)Device; (void)Function; (void)State; (void)Result;
    CHECK(Flags == 0);
    return STATUS_SUCCESS;
}

static void PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    (void)Object; (void)Type; (void)State;
    CHECK(FALSE);
}

static void PciPdoDetermineInterruptPolicy(PPDO_DEVICE_EXTENSION Extension, BOOLEAN *AllowMsi, BOOLEAN *AllowMsix, PULONG Limit)
{
    (void)Extension;
    (void)Limit;
    *AllowMsi = FALSE;
    *AllowMsix = TRUE;
}

#if defined(_M_ARM64)
static NTSTATUS PciPdoGetArm64MsiMessage(PPCI_DEVICE Device, ULONG Vector, KAFFINITY Affinity, ULONG Index, ULONG Count,
                                         PULONG AddressLow, PULONG AddressHigh, PUSHORT Data)
{
    (void)Device;
    CHECK(Vector == TEST_FIRST_VECTOR + Index && Affinity == 0xF && Count == TEST_ENTRIES);
    *AddressLow = 0x08020040;
    *AddressHigh = 0x1;
    *Data = (USHORT)Vector;
    return STATUS_SUCCESS;
}
#else
#define HAL_MESSAGE_ROUTING_INFO_VERSION 1
typedef struct { ULONG Version; KAFFINITY TargetProcessors; ULONG Vector; KIRQL Irql; ULONG MessageCount; PHYSICAL_ADDRESS MessageAddress; USHORT MessageData; } HAL_MESSAGE_ROUTING_INFO;
static NTSTATUS HalpGetMessageRoutingInfo(HAL_MESSAGE_ROUTING_INFO *Info)
{
    CHECK(Info->TargetProcessors == 0xF && Info->MessageCount == 1);
    Info->MessageAddress.LowPart = 0x08020040;
    Info->MessageAddress.HighPart = 0x1;
    Info->MessageData = (USHORT)Info->Vector;
    return STATUS_SUCCESS;
}
#endif
"""
fixture += pdo[pdo.index("typedef struct _PCI_MSIX_TABLE_ENTRY"):pdo.index("/*\n * Message interrupt resource overlay")]
fixture += function(pdo, "PciPdoGetMsixTableAddress")
fixture += pdo[pdo.index("typedef struct _PCI_MSIX_ROUTE"):pdo.index("static\nVOID\nPciPdoFreeMsixConfig(")]
for name in ("PciPdoFreeMsixConfig", "PciPdoRecordMsixRoutes", "PciPdoPointMsixTailAtFirst", "PciPdoEnableMsix", "PdoStartDevice"):
    fixture += function(pdo, name) + "\n"
fixture += r"""
static void TestStart(const char *Name, UCHAR BaseClass, ULONG Messages, ULONG Held)
{
    static CM_RESOURCE_LIST Resources;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptors = Resources.List[0].PartialResourceList.PartialDescriptors;
    PCI_COMMON_CONFIG *Header = (PCI_COMMON_CONFIG *)Config;
    PCI_DEVICE Device = {0};
    PDO_DEVICE_EXTENSION Extension = { { PowerDeviceD0 }, &Device, NULL };
    DEVICE_OBJECT Object = { &Extension };
    IO_STACK_LOCATION Stack = {0};
    IRP Irp = {0};
    USHORT Control;
    ULONG Index;

    Case = Name;
    HeldEntries = Held;
    memset(Config, 0, sizeof(Config));
    memset(Table, 0, sizeof(Table));
    for (Index = 0; Index < TEST_ENTRIES; Index++)
        Table[Index][3] = PCI_MSIX_VECTOR_CONTROL_MASK;
    Header->VendorID = 0x14A4;
    Header->BaseClass = BaseClass;
    Header->u.type0.BaseAddresses[0] = TEST_BAR;
    Device.MsixCapability = TEST_MSIX_CAPABILITY;
    Device.MsixControl = TEST_ENTRIES - 1;
    Device.MsixTableSize = TEST_ENTRIES;
    Device.MsixTableOffset = TEST_TABLE_OFFSET;

    memset(&Resources, 0, sizeof(Resources));
    Resources.Count = 1;
    Resources.List[0].PartialResourceList.Count = Messages + 1;
    Descriptors[0].Type = CmResourceTypeMemory;
    for (Index = 1; Index <= Messages; Index++)
    {
        Descriptors[Index].Type = CmResourceTypeInterrupt;
        Descriptors[Index].Flags = CM_RESOURCE_INTERRUPT_MESSAGE;
        Descriptors[Index].u.Interrupt.Vector = TEST_FIRST_VECTOR + Index - 1;
        Descriptors[Index].u.Interrupt.Affinity = 0xF;
    }
    Stack.Parameters.StartDevice.AllocatedResources = &Resources;
    Stack.Parameters.StartDevice.AllocatedResourcesTranslated = &Resources;

    CHECK(PdoStartDevice(&Object, &Irp, &Stack) == STATUS_SUCCESS);

    Control = *(USHORT *)&Config[TEST_MSIX_CAPABILITY + PCI_MSIX_FLAGS];
    CHECK((Control & (PCI_MSIX_FLAGS_ENABLE | PCI_MSIX_FLAGS_MASKALL)) == PCI_MSIX_FLAGS_ENABLE);
    CHECK(Header->Command == (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_COMMAND_INTX_DISABLE));
    CHECK(Mappings == 0);
    for (Index = 0; Index < TEST_ENTRIES; Index++)
    {
        if (Index >= Held)
        {
            CHECK(Table[Index][0] == 0 && Table[Index][1] == 0 && Table[Index][2] == 0);
            continue;
        }
        CHECK(Table[Index][0] == 0x08020040 && Table[Index][1] == 0x1);
        CHECK(Table[Index][2] == TEST_FIRST_VECTOR + (Index < Messages ? Index : 0));
        CHECK(Table[Index][3] == 0);
    }

    PciPdoFreeMsixConfig(&Device);
}

int main(void)
{
    TestStart("storage, whole table held", PCI_CLASS_MASS_STORAGE_CTLR, TEST_MESSAGES, TEST_ENTRIES);
    TestStart("storage, a message for every entry", PCI_CLASS_MASS_STORAGE_CTLR, TEST_ENTRIES, TEST_ENTRIES);
    TestStart("storage, tail not held", PCI_CLASS_MASS_STORAGE_CTLR, TEST_MESSAGES, TEST_HELD_ENTRIES);
    TestStart("storage, only the messages held", PCI_CLASS_MASS_STORAGE_CTLR, TEST_MESSAGES, TEST_MESSAGES);
    TestStart("display, whole table held", PCI_CLASS_DISPLAY_CTLR, TEST_MESSAGES, TEST_ENTRIES);
    TestStart("display, tail not held", PCI_CLASS_DISPLAY_CTLR, TEST_MESSAGES, TEST_HELD_ENTRIES);
    return Failures != 0;
}
"""

failed = False
with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "msix-table-tail.c"
    source.write_text(fixture)
    for architecture in ("_M_AMD64", "_M_ARM64"):
        program = Path(directory) / ("msix-table-tail" + architecture)
        subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-D" + architecture, str(source), "-o", str(program)], check=True)
        print(architecture, flush=True)
        failed |= subprocess.run([str(program)]).returncode != 0
if failed:
    raise SystemExit("pci: a function did not start with the MSI-X table entries its messages need")
print("pci: the MSI-X table entries past the last message do not decide whether a function starts")
