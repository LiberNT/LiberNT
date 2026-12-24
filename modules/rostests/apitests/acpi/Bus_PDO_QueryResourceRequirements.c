/*
 * PROJECT:     ReactOS API Tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Unit Tests for acpi!Bus_PDO_QueryResourceRequirements
 * COPYRIGHT:   Copyright 2017-2023 Thomas Faber (thomas.faber@reactos.org)
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <ndk/rtlfuncs.h>
#define UNIT_TEST
#include <acpi.h>

/* Kernel definitions (mock) */
#define PAGED_CODE()
#define DPRINT(...)  do { if (0) DbgPrint(__VA_ARGS__); } while (0)
#define DPRINT1(...) do { if (0) DbgPrint(__VA_ARGS__); } while (0)

typedef struct _IRP
{
    IO_STATUS_BLOCK IoStatus;
} IRP, *PIRP;

#define PagedPool 1
static
PVOID
ExAllocatePoolWithTag(ULONG PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID *Mem;

    Mem = HeapAlloc(GetProcessHeap(), 0, NumberOfBytes + 2 * sizeof(PVOID));
    Mem[0] = (PVOID)NumberOfBytes;
    Mem[1] = (PVOID)(ULONG_PTR)Tag;
    return Mem + 2;
}

static
VOID
ExFreePoolWithTag(PVOID MemPtr, ULONG Tag)
{
    PVOID *Mem = MemPtr;

    Mem -= 2;
    ok(Mem[1] == (PVOID)(ULONG_PTR)Tag, "Tag is %lx, expected %p\n", Tag, Mem[1]);
    HeapFree(GetProcessHeap(), 0, Mem);
}

static
PVOID
ExAllocatePoolZero(ULONG PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Mem = ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag);

    if (Mem)
        RtlZeroMemory(Mem, NumberOfBytes);
    return Mem;
}

static
SIZE_T
GetPoolAllocSize(PVOID MemPtr)
{
    PVOID *Mem = MemPtr;

    Mem -= 2;
    return (SIZE_T)Mem[0];
}

/* ACPI driver definitions */
typedef struct _PDO_DEVICE_DATA
{
    HANDLE AcpiHandle;
    PWCHAR HardwareIDs;
    ULONG CachedBusNumber;
    BOOLEAN HasCachedBusNumber;
    BOOLEAN HasPciRootBusRange;
    BOOLEAN HasPciRootSegment;
    ULONG PciRootSegment;
    ULONG PciRootMinBus;
    ULONG PciRootMaxBus;
#define ACPI_PCI_MAX_WINDOWS 8
    ULONG PciRootIoWindowCount;
    struct { ULONGLONG Start; ULONGLONG End; } PciRootIoWindows[ACPI_PCI_MAX_WINDOWS];
    BOOLEAN PciRootLogged;
} PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;

struct acpi_device_flags
{
    unsigned int dynamic_status:1;
    unsigned int removable:1;
    unsigned int ejectable:1;
    unsigned int lockable:1;
    unsigned int suprise_removal_ok:1;
    unsigned int power_manageable:1;
    unsigned int performance_manageable:1;
    unsigned int wake_capable:1;
    unsigned int force_power_state:1;
    unsigned int bus_address:1;
    unsigned int unique_id:1;
};

struct acpi_device_pnp
{
    char unique_id[9];
    ULONG bus_address;
    char *hardware_id;
};

struct acpi_device
{
    struct acpi_device_flags flags;
    struct acpi_device_pnp pnp;
};

/* ACPICA functions (mock) */
static BOOLEAN AcpiCallExpected;
static ACPI_HANDLE CorrectHandle = &CorrectHandle;
static ACPI_BUFFER CurrentBuffer;
static ACPI_BUFFER PossibleBuffer;

ACPI_STATUS
AcpiGetCurrentResources (
    ACPI_HANDLE             Device,
    ACPI_BUFFER             *RetBuffer)
{
    ok(AcpiCallExpected, "Unexpected call to AcpiGetCurrentResources\n");
    ok(Device == CorrectHandle, "Device = %p, expected %p\n", Device, CorrectHandle);
    if (RetBuffer->Length < CurrentBuffer.Length)
    {
        RetBuffer->Length = CurrentBuffer.Length;
        return AE_BUFFER_OVERFLOW;
    }
    RetBuffer->Length = CurrentBuffer.Length;
    CopyMemory(RetBuffer->Pointer, CurrentBuffer.Pointer, CurrentBuffer.Length);
    return AE_OK;
}

ACPI_STATUS
AcpiGetPossibleResources (
    ACPI_HANDLE             Device,
    ACPI_BUFFER             *RetBuffer)
{
    ok(AcpiCallExpected, "Unexpected call to AcpiGetPossibleResources\n");
    ok(Device == CorrectHandle, "Device = %p, expected %p\n", Device, CorrectHandle);
    if (RetBuffer->Length < PossibleBuffer.Length)
    {
        RetBuffer->Length = PossibleBuffer.Length;
        return AE_BUFFER_OVERFLOW;
    }
    RetBuffer->Length = PossibleBuffer.Length;
    CopyMemory(RetBuffer->Pointer, PossibleBuffer.Pointer, PossibleBuffer.Length);
    return AE_OK;
}

/* HAL functions (mock) */
#ifndef NTHALAPI
#define NTHALAPI
#endif
#include <libernt/hal/acpi_pci.h>

static ULONG InterruptShapeCount;
static struct
{
    ULONG Gsi;
    UCHAR Polarity;
    UCHAR TriggerMode;
} InterruptShapes[8];

VOID
NTAPI
HalpSetAcpiInterruptShape(
    _In_ ULONG Gsi,
    _In_ UCHAR Polarity,
    _In_ UCHAR TriggerMode)
{
    ok(InterruptShapeCount < RTL_NUMBER_OF(InterruptShapes), "Unexpected interrupt shape for GSI 0x%lx\n", Gsi);
    if (InterruptShapeCount >= RTL_NUMBER_OF(InterruptShapes))
        return;
    InterruptShapes[InterruptShapeCount].Gsi = Gsi;
    InterruptShapes[InterruptShapeCount].Polarity = Polarity;
    InterruptShapes[InterruptShapeCount].TriggerMode = TriggerMode;
    InterruptShapeCount++;
}

#define END_TAG_LENGTH ((12 + sizeof(ACPI_SIZE) - 1) & ~(sizeof(ACPI_SIZE) - 1))
#define BuspGetCurrentResources AcpiGetCurrentResources
#define BuspGetPossibleResources AcpiGetPossibleResources
#define BuspGpioInterruptCount(DeviceData, Resource) 0
#define BuspGpioInterruptVector(DeviceData, Resource, ResourceIndex, PinIndex, Gsiv) FALSE

#undef stat
#include "../../../../drivers/bus/acpi/buspdo.c"

/* ACPI_RESOURCE builder helpers */
#define MAKE_IRQ(Resource, _DescriptorLength, _Triggering, _Polarity, _Shareable, _WakeCapable) \
    do {                                                                                        \
    Resource->Data.Irq.DescriptorLength = _DescriptorLength;                                    \
    Resource->Data.Irq.Triggering = _Triggering;                                                \
    Resource->Data.Irq.Polarity = _Polarity;                                                    \
    Resource->Data.Irq.Shareable = _Shareable;                                                  \
    Resource->Data.Irq.WakeCapable = _WakeCapable;                                              \
    } while (0)

/* IO_RESOURCE_DESCRIPTOR expectations */
#define expect_irq(Desc, ExpectedOption, ExpectedShare, ExpectedMin, ExpectedMax)                                                       \
    do {                                                                                                                                \
    ok((Desc)->Option == ExpectedOption, "Desc->Option = %u\n", (Desc)->Option);                                                        \
    ok((Desc)->Type == CmResourceTypeInterrupt, "Desc->Type = %u\n", (Desc)->Type);                                                     \
    ok((Desc)->ShareDisposition == ExpectedShare, "Desc->ShareDisposition = %u\n", (Desc)->ShareDisposition);                           \
    ok((Desc)->u.Interrupt.MinimumVector == ExpectedMin, "Desc->u.Interrupt.MinimumVector = %lu\n", (Desc)->u.Interrupt.MinimumVector); \
    ok((Desc)->u.Interrupt.MaximumVector == ExpectedMax, "Desc->u.Interrupt.MaximumVector = %lu\n", (Desc)->u.Interrupt.MaximumVector); \
    } while (0)

#define expect_port(Desc, ExpectedOption, ExpectedShare, ExpectedLength, ExpectedAlign, ExpectedMin, ExpectedMax)                                   \
    do {                                                                                                                                            \
    ok((Desc)->Option == ExpectedOption, "Desc->Option = %u\n", (Desc)->Option);                                                                    \
    ok((Desc)->Type == CmResourceTypePort, "Desc->Type = %u\n", (Desc)->Type);                                                                      \
    ok((Desc)->ShareDisposition == ExpectedShare, "Desc->ShareDisposition = %u\n", (Desc)->ShareDisposition);                                       \
    ok((Desc)->u.Port.Length == ExpectedLength, "Desc->u.Port.Length = %lu\n", (Desc)->u.Port.Length);                                              \
    ok((Desc)->u.Port.Alignment == ExpectedAlign, "Desc->u.Port.Alignment = %lu\n", (Desc)->u.Port.Alignment);                                      \
    ok((Desc)->u.Port.MinimumAddress.QuadPart == ExpectedMin, "Desc->u.Port.MinimumAddress = 0x%I64x\n", (Desc)->u.Port.MinimumAddress.QuadPart);   \
    ok((Desc)->u.Port.MaximumAddress.QuadPart == ExpectedMax, "Desc->u.Port.MaximumAddress = 0x%I64x\n", (Desc)->u.Port.MaximumAddress.QuadPart);   \
    } while (0)

#define expect_mem(Desc, ExpectedOption, ExpectedShare, ExpectedLength, ExpectedAlign, ExpectedMin, ExpectedMax)                                         \
    do {                                                                                                                                                  \
    ok((Desc)->Option == ExpectedOption, "Desc->Option = %u\n", (Desc)->Option);                                                                          \
    ok((Desc)->Type == CmResourceTypeMemory, "Desc->Type = %u\n", (Desc)->Type);                                                                          \
    ok((Desc)->ShareDisposition == ExpectedShare, "Desc->ShareDisposition = %u\n", (Desc)->ShareDisposition);                                             \
    ok((Desc)->u.Memory.Length == ExpectedLength, "Desc->u.Memory.Length = %lu\n", (Desc)->u.Memory.Length);                                              \
    ok((Desc)->u.Memory.Alignment == ExpectedAlign, "Desc->u.Memory.Alignment = %lu\n", (Desc)->u.Memory.Alignment);                                      \
    ok((Desc)->u.Memory.MinimumAddress.QuadPart == ExpectedMin, "Desc->u.Memory.MinimumAddress = 0x%I64x\n", (Desc)->u.Memory.MinimumAddress.QuadPart);   \
    ok((Desc)->u.Memory.MaximumAddress.QuadPart == ExpectedMax, "Desc->u.Memory.MaximumAddress = 0x%I64x\n", (Desc)->u.Memory.MaximumAddress.QuadPart);   \
    } while (0)

START_TEST(Bus_PDO_QueryResourceRequirements)
{
    NTSTATUS Status;
    PDO_DEVICE_DATA DeviceData;
    IRP Irp;
    ACPI_RESOURCE ResourcesBuffer[20];
    ACPI_RESOURCE *Resource;
    PIO_RESOURCE_REQUIREMENTS_LIST ReqList;
    PIO_RESOURCE_LIST ReqList2;

    RtlZeroMemory(&DeviceData, sizeof(DeviceData));

    /* Invalid AcpiHandle */
    AcpiCallExpected = FALSE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    DeviceData.AcpiHandle = NULL;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_WAIT_0 + 17, "Status = 0x%lx\n", Status);

    /* PCI Bus device */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0A03\0";
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_WAIT_0 + 17, "Status = 0x%lx\n", Status);

    /* PCI Bus device #2 */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0A08\0";
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_WAIT_0 + 17, "Status = 0x%lx\n", Status);

    /* Empty buffer */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0501\0";
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_WAIT_0 + 17, "Status = 0x%lx\n", Status);

    /* Simple single-resource list */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0501\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_IRQ;
    Resource->Length = sizeof(*Resource);
    MAKE_IRQ(Resource, 3, ACPI_LEVEL_SENSITIVE, ACPI_ACTIVE_HIGH, ACPI_EXCLUSIVE, ACPI_NOT_WAKE_CAPABLE);
    Resource->Data.Irq.InterruptCount = 1;
    Resource->Data.Irq.Interrupts[0] = 7;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(Irp.IoStatus.Status == STATUS_WAIT_0 + 17, "IoStatus.Status = 0x%lx\n", Irp.IoStatus.Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->InterfaceType == Internal, "InterfaceType = %u\n", ReqList->InterfaceType);
    ok(ReqList->BusNumber == 0, "BusNumber = %lu\n", ReqList->BusNumber);
    ok(ReqList->SlotNumber == 0, "SlotNumber = %lu\n", ReqList->SlotNumber);
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Version == 1, "List[0].Version = %u\n", ReqList->List[0].Version);
    ok(ReqList->List[0].Revision == 1, "List[0].Revision = %u\n", ReqList->List[0].Revision);
    ok(ReqList->List[0].Count == 1, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_irq(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 7, 7);
    ok_int(ReqList->ListSize, GetPoolAllocSize(ReqList));
    ok_int(ReqList->ListSize, (ULONG_PTR)&ReqList->List[0].Descriptors[1] - (ULONG_PTR)ReqList);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* Two IRQs */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0501\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_IRQ, Interrupts[2]);
    MAKE_IRQ(Resource, 3, ACPI_LEVEL_SENSITIVE, ACPI_ACTIVE_HIGH, ACPI_EXCLUSIVE, ACPI_NOT_WAKE_CAPABLE);
    Resource->Data.Irq.InterruptCount = 2;
    Resource->Data.Irq.Interrupts[0] = 3;
    Resource->Data.Irq.Interrupts[1] = 7;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(Irp.IoStatus.Status == STATUS_WAIT_0 + 17, "IoStatus.Status = 0x%lx\n", Irp.IoStatus.Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->InterfaceType == Internal, "InterfaceType = %u\n", ReqList->InterfaceType);
    ok(ReqList->BusNumber == 0, "BusNumber = %lu\n", ReqList->BusNumber);
    ok(ReqList->SlotNumber == 0, "SlotNumber = %lu\n", ReqList->SlotNumber);
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Version == 1, "List[0].Version = %u\n", ReqList->List[0].Version);
    ok(ReqList->List[0].Revision == 1, "List[0].Revision = %u\n", ReqList->List[0].Revision);
    ok(ReqList->List[0].Count == 2, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_irq(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 3, 3);
    expect_irq(&ReqList->List[0].Descriptors[1], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 7, 7);
    ok_int(ReqList->ListSize, GetPoolAllocSize(ReqList));
    ok_int(ReqList->ListSize, (ULONG_PTR)&ReqList->List[0].Descriptors[2] - (ULONG_PTR)ReqList);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* Port */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0501\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_IO;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Io.IoDecode = ACPI_DECODE_16;
    Resource->Data.Io.Alignment = 8;
    Resource->Data.Io.AddressLength = 8;
    Resource->Data.Io.Minimum = 0x3F8;
    Resource->Data.Io.Maximum = 0x3F8;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(Irp.IoStatus.Status == STATUS_WAIT_0 + 17, "IoStatus.Status = 0x%lx\n", Irp.IoStatus.Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->InterfaceType == Internal, "InterfaceType = %u\n", ReqList->InterfaceType);
    ok(ReqList->BusNumber == 0, "BusNumber = %lu\n", ReqList->BusNumber);
    ok(ReqList->SlotNumber == 0, "SlotNumber = %lu\n", ReqList->SlotNumber);
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Version == 1, "List[0].Version = %u\n", ReqList->List[0].Version);
    ok(ReqList->List[0].Revision == 1, "List[0].Revision = %u\n", ReqList->List[0].Revision);
    ok(ReqList->List[0].Count == 1, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_port(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDriverExclusive, 8, 8, 0x3F8, 0x3FF);
    ok_int(ReqList->List[0].Descriptors[0].Flags, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE);
    ok_int(ReqList->ListSize, GetPoolAllocSize(ReqList));
    ok_int(ReqList->ListSize, (ULONG_PTR)&ReqList->List[0].Descriptors[1] - (ULONG_PTR)ReqList);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* Port + two IRQs */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0501\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_IO;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Io.IoDecode = ACPI_DECODE_16;
    Resource->Data.Io.Alignment = 8;
    Resource->Data.Io.AddressLength = 8;
    Resource->Data.Io.Minimum = 0x3F8;
    Resource->Data.Io.Maximum = 0x3F8;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_IRQ, Interrupts[2]);
    MAKE_IRQ(Resource, 3, ACPI_LEVEL_SENSITIVE, ACPI_ACTIVE_HIGH, ACPI_EXCLUSIVE, ACPI_NOT_WAKE_CAPABLE);
    Resource->Data.Irq.InterruptCount = 2;
    Resource->Data.Irq.Interrupts[0] = 3;
    Resource->Data.Irq.Interrupts[1] = 7;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(Irp.IoStatus.Status == STATUS_WAIT_0 + 17, "IoStatus.Status = 0x%lx\n", Irp.IoStatus.Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->InterfaceType == Internal, "InterfaceType = %u\n", ReqList->InterfaceType);
    ok(ReqList->BusNumber == 0, "BusNumber = %lu\n", ReqList->BusNumber);
    ok(ReqList->SlotNumber == 0, "SlotNumber = %lu\n", ReqList->SlotNumber);
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Version == 1, "List[0].Version = %u\n", ReqList->List[0].Version);
    ok(ReqList->List[0].Revision == 1, "List[0].Revision = %u\n", ReqList->List[0].Revision);
    ok(ReqList->List[0].Count == 3, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_port(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDriverExclusive, 8, 8, 0x3F8, 0x3FF);
    expect_irq(&ReqList->List[0].Descriptors[1], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 3, 3);
    expect_irq(&ReqList->List[0].Descriptors[2], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 7, 7);
    ok_int(ReqList->ListSize, GetPoolAllocSize(ReqList));
    ok_int(ReqList->ListSize, (ULONG_PTR)&ReqList->List[0].Descriptors[3] - (ULONG_PTR)ReqList);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* Multiple alternatives for ports + IRQs (VMware COM port, simplified) */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0501\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_START_DEPENDENT;
    Resource->Length = sizeof(*Resource);

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_IO;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Io.IoDecode = ACPI_DECODE_16;
    Resource->Data.Io.Alignment = 8;
    Resource->Data.Io.AddressLength = 8;
    Resource->Data.Io.Minimum = 0x3E8;
    Resource->Data.Io.Maximum = 0x3E8;

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_IRQ, Interrupts[5]);
    MAKE_IRQ(Resource, 3, ACPI_LEVEL_SENSITIVE, ACPI_ACTIVE_HIGH, ACPI_EXCLUSIVE, ACPI_NOT_WAKE_CAPABLE);
    Resource->Data.Irq.InterruptCount = 5;
    Resource->Data.Irq.Interrupts[0] = 3;
    Resource->Data.Irq.Interrupts[1] = 4;
    Resource->Data.Irq.Interrupts[2] = 5;
    Resource->Data.Irq.Interrupts[3] = 6;
    Resource->Data.Irq.Interrupts[4] = 7;

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_START_DEPENDENT;
    Resource->Length = sizeof(*Resource);

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_IO;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Io.IoDecode = ACPI_DECODE_16;
    Resource->Data.Io.Alignment = 8;
    Resource->Data.Io.AddressLength = 8;
    Resource->Data.Io.Minimum = 0x2E8;
    Resource->Data.Io.Maximum = 0x2E8;

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_IRQ, Interrupts[5]);
    MAKE_IRQ(Resource, 3, ACPI_LEVEL_SENSITIVE, ACPI_ACTIVE_HIGH, ACPI_EXCLUSIVE, ACPI_NOT_WAKE_CAPABLE);
    Resource->Data.Irq.InterruptCount = 5;
    Resource->Data.Irq.Interrupts[0] = 3;
    Resource->Data.Irq.Interrupts[1] = 4;
    Resource->Data.Irq.Interrupts[2] = 5;
    Resource->Data.Irq.Interrupts[3] = 6;
    Resource->Data.Irq.Interrupts[4] = 7;

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_DEPENDENT;
    Resource->Length = sizeof(*Resource);

    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(Irp.IoStatus.Status == STATUS_WAIT_0 + 17, "IoStatus.Status = 0x%lx\n", Irp.IoStatus.Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->InterfaceType == Internal, "InterfaceType = %u\n", ReqList->InterfaceType);
    ok(ReqList->BusNumber == 0, "BusNumber = %lu\n", ReqList->BusNumber);
    ok(ReqList->SlotNumber == 0, "SlotNumber = %lu\n", ReqList->SlotNumber);
    ok(ReqList->AlternativeLists == 2, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Version == 1, "List[0].Version = %u\n", ReqList->List[0].Version);
    ok(ReqList->List[0].Revision == 1, "List[0].Revision = %u\n", ReqList->List[0].Revision);
    ok(ReqList->List[0].Count == 6, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_port(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDriverExclusive, 8, 8, 0x3E8, 0x3EF);
    expect_irq(&ReqList->List[0].Descriptors[1], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 3, 3);
    expect_irq(&ReqList->List[0].Descriptors[2], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 4, 4);
    expect_irq(&ReqList->List[0].Descriptors[3], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 5, 5);
    expect_irq(&ReqList->List[0].Descriptors[4], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 6, 6);
    expect_irq(&ReqList->List[0].Descriptors[5], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 7, 7);
    ReqList2 = (PVOID)&ReqList->List[0].Descriptors[6];
    if (ReqList->ListSize > (ULONG_PTR)ReqList2 - (ULONG_PTR)ReqList)
    {
        ok(ReqList2->Version == 1, "List[1].Version = %u\n", ReqList->List[0].Version);
        ok(ReqList2->Revision == 1, "List[1].Revision = %u\n", ReqList->List[0].Revision);
        ok(ReqList2->Count == 6, "List[1].Count = %lu\n", ReqList->List[0].Count);
        expect_port(&ReqList2->Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDriverExclusive, 8, 8, 0x2E8, 0x2EF);
        expect_irq(&ReqList2->Descriptors[1], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 3, 3);
        expect_irq(&ReqList2->Descriptors[2], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 4, 4);
        expect_irq(&ReqList2->Descriptors[3], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 5, 5);
        expect_irq(&ReqList2->Descriptors[4], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 6, 6);
        expect_irq(&ReqList2->Descriptors[5], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 7, 7);
    }
    ok_int(ReqList->ListSize, GetPoolAllocSize(ReqList));
    ok_int(ReqList->ListSize, (ULONG_PTR)&ReqList2->Descriptors[6] - (ULONG_PTR)ReqList);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* Address space descriptors: _MAX is the highest address of the range */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"ACPI0004\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_ADDRESS64;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Address64.ResourceType = ACPI_MEMORY_RANGE;
    Resource->Data.Address64.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.Address64.Info.Mem.WriteProtect = ACPI_READ_WRITE_MEMORY;
    Resource->Data.Address64.Info.Mem.Caching = ACPI_NON_CACHEABLE_MEMORY;
    Resource->Data.Address64.Address.Granularity = 0;
    Resource->Data.Address64.Address.Minimum = 0x10000000;
    Resource->Data.Address64.Address.Maximum = 0x3EFEFFFF;
    Resource->Data.Address64.Address.AddressLength = 0x2EFF0000;
    Resource->Data.Address64.Address.TranslationOffset = 0;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_ADDRESS16;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Address16.ResourceType = ACPI_IO_RANGE;
    Resource->Data.Address16.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.Address16.Address.Granularity = 0;
    Resource->Data.Address16.Address.Minimum = 0x1000;
    Resource->Data.Address16.Address.Maximum = 0x1FFF;
    Resource->Data.Address16.Address.AddressLength = 0x1000;
    Resource->Data.Address16.Address.TranslationOffset = 0;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Count == 2, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_mem(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x2EFF0000, 1, 0x10000000, 0x3EFEFFFF);
    expect_port(&ReqList->List[0].Descriptors[1], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x1000, 1, 0x1000, 0x1FFF);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* A PCI root bus forwards the ports its IO and FixedIO descriptors name, as the window of a bridge */
    RtlZeroMemory(&DeviceData, sizeof(DeviceData));
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0A08\0";
    Resource = ResourcesBuffer;
    Resource->Type = ACPI_RESOURCE_TYPE_IO;
    Resource->Length = sizeof(*Resource);
    Resource->Data.Io.IoDecode = ACPI_DECODE_16;
    Resource->Data.Io.Alignment = 1;
    Resource->Data.Io.AddressLength = 8;
    Resource->Data.Io.Minimum = 0x70;
    Resource->Data.Io.Maximum = 0x70;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_FIXED_IO;
    Resource->Length = sizeof(*Resource);
    Resource->Data.FixedIo.Address = 0x80;
    Resource->Data.FixedIo.AddressLength = 0x10;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    CurrentBuffer.Pointer = ResourcesBuffer;
    CurrentBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->InterfaceType == PCIBus, "InterfaceType = %u\n", ReqList->InterfaceType);
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Count == 3, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_port(&ReqList->List[0].Descriptors[0], 0, CmResourceShareDriverExclusive, 8, 1, 0x70, 0x77);
    ok_int(ReqList->List[0].Descriptors[0].Flags, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE);
    expect_port(&ReqList->List[0].Descriptors[1], 0, CmResourceShareDriverExclusive, 0x10, 1, 0x80, 0x8F);
    ok_int(ReqList->List[0].Descriptors[1].Flags, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_WINDOW_DECODE);
    ok(ReqList->List[0].Descriptors[2].Type == CmResourceTypeBusNumber, "Desc->Type = %u\n", ReqList->List[0].Descriptors[2].Type);
    ExFreePoolWithTag(ReqList, 'RpcA');
    CurrentBuffer.Pointer = NULL;
    CurrentBuffer.Length = 0;

    /* Every interrupt of a current extended interrupt descriptor is consumed */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"BCM2845\0";
    Resource = ResourcesBuffer;
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_EXTENDED_IRQ, Interrupts[4]);
    Resource->Data.ExtendedIrq.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.ExtendedIrq.Triggering = ACPI_LEVEL_SENSITIVE;
    Resource->Data.ExtendedIrq.Polarity = ACPI_ACTIVE_HIGH;
    Resource->Data.ExtendedIrq.Shareable = ACPI_SHARED;
    Resource->Data.ExtendedIrq.InterruptCount = 4;
    Resource->Data.ExtendedIrq.Interrupts[0] = 0x51;
    Resource->Data.ExtendedIrq.Interrupts[1] = 0x52;
    Resource->Data.ExtendedIrq.Interrupts[2] = 0x53;
    Resource->Data.ExtendedIrq.Interrupts[3] = 0x54;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = NULL;
    PossibleBuffer.Length = 0;
    CurrentBuffer.Pointer = ResourcesBuffer;
    CurrentBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->AlternativeLists == 1, "AlternativeLists = %lu\n", ReqList->AlternativeLists);
    ok(ReqList->List[0].Count == 4, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_irq(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareShared, 0x51, 0x51);
    expect_irq(&ReqList->List[0].Descriptors[1], IO_RESOURCE_PREFERRED, CmResourceShareShared, 0x52, 0x52);
    expect_irq(&ReqList->List[0].Descriptors[2], IO_RESOURCE_PREFERRED, CmResourceShareShared, 0x53, 0x53);
    expect_irq(&ReqList->List[0].Descriptors[3], IO_RESOURCE_PREFERRED, CmResourceShareShared, 0x54, 0x54);
    ok_int(ReqList->ListSize, (ULONG_PTR)&ReqList->List[0].Descriptors[4] - (ULONG_PTR)ReqList);
    ExFreePoolWithTag(ReqList, 'RpcA');

    /* A possible extended interrupt descriptor offers its interrupts as alternatives */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    Resource = ResourcesBuffer;
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_EXTENDED_IRQ, Interrupts[2]);
    Resource->Data.ExtendedIrq.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.ExtendedIrq.Triggering = ACPI_LEVEL_SENSITIVE;
    Resource->Data.ExtendedIrq.Shareable = ACPI_EXCLUSIVE;
    Resource->Data.ExtendedIrq.InterruptCount = 2;
    Resource->Data.ExtendedIrq.Interrupts[0] = 0x40;
    Resource->Data.ExtendedIrq.Interrupts[1] = 0x41;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    CurrentBuffer.Pointer = NULL;
    CurrentBuffer.Length = 0;
    PossibleBuffer.Pointer = ResourcesBuffer;
    PossibleBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->List[0].Count == 2, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_irq(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x40, 0x40);
    expect_irq(&ReqList->List[0].Descriptors[1], IO_RESOURCE_ALTERNATIVE, CmResourceShareDeviceExclusive, 0x41, 0x41);
    ExFreePoolWithTag(ReqList, 'RpcA');
    PossibleBuffer.Pointer = NULL;
    PossibleBuffer.Length = 0;

    /* The HAL is given the polarity and trigger of every interrupt a device consumes */
    AcpiCallExpected = TRUE;
    Irp.IoStatus.Status = STATUS_WAIT_0 + 17;
    Irp.IoStatus.Information = 0;
    DeviceData.AcpiHandle = CorrectHandle;
    DeviceData.HardwareIDs = L"PNP0C50\0";
    Resource = ResourcesBuffer;
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_EXTENDED_IRQ, Interrupts[1]);
    Resource->Data.ExtendedIrq.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.ExtendedIrq.Triggering = ACPI_LEVEL_SENSITIVE;
    Resource->Data.ExtendedIrq.Polarity = ACPI_ACTIVE_HIGH;
    Resource->Data.ExtendedIrq.Shareable = ACPI_EXCLUSIVE;
    Resource->Data.ExtendedIrq.InterruptCount = 1;
    Resource->Data.ExtendedIrq.Interrupts[0] = 0x5c;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_EXTENDED_IRQ, Interrupts[2]);
    Resource->Data.ExtendedIrq.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.ExtendedIrq.Triggering = ACPI_EDGE_SENSITIVE;
    Resource->Data.ExtendedIrq.Polarity = ACPI_ACTIVE_LOW;
    Resource->Data.ExtendedIrq.Shareable = ACPI_EXCLUSIVE;
    Resource->Data.ExtendedIrq.InterruptCount = 2;
    Resource->Data.ExtendedIrq.Interrupts[0] = 0x5d;
    Resource->Data.ExtendedIrq.Interrupts[1] = 0x5e;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_EXTENDED_IRQ, Interrupts[1]);
    Resource->Data.ExtendedIrq.ProducerConsumer = ACPI_PRODUCER;
    Resource->Data.ExtendedIrq.Triggering = ACPI_LEVEL_SENSITIVE;
    Resource->Data.ExtendedIrq.Polarity = ACPI_ACTIVE_LOW;
    Resource->Data.ExtendedIrq.InterruptCount = 1;
    Resource->Data.ExtendedIrq.Interrupts[0] = 0x5f;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_EXTENDED_IRQ;
    Resource->Length = FIELD_OFFSET(ACPI_RESOURCE, Data) + FIELD_OFFSET(ACPI_RESOURCE_EXTENDED_IRQ, Interrupts[1]);
    Resource->Data.ExtendedIrq.ProducerConsumer = ACPI_CONSUMER;
    Resource->Data.ExtendedIrq.Triggering = ACPI_LEVEL_SENSITIVE;
    Resource->Data.ExtendedIrq.Polarity = ACPI_ACTIVE_LOW;
    Resource->Data.ExtendedIrq.Shareable = ACPI_EXCLUSIVE;
    Resource->Data.ExtendedIrq.ResourceSource.StringLength = 6;
    Resource->Data.ExtendedIrq.ResourceSource.StringPtr = "\\GIO0";
    Resource->Data.ExtendedIrq.InterruptCount = 1;
    Resource->Data.ExtendedIrq.Interrupts[0] = 0x10;
    Resource = ACPI_NEXT_RESOURCE(Resource);
    Resource->Type = ACPI_RESOURCE_TYPE_END_TAG;
    Resource->Length = END_TAG_LENGTH;
    Resource++;
    PossibleBuffer.Pointer = NULL;
    PossibleBuffer.Length = 0;
    CurrentBuffer.Pointer = ResourcesBuffer;
    CurrentBuffer.Length = (ULONG_PTR)Resource - (ULONG_PTR)ResourcesBuffer;
    InterruptShapeCount = 0;
    Status = Bus_PDO_QueryResourceRequirements(&DeviceData, &Irp);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ReqList = (PVOID)Irp.IoStatus.Information;
    ok(ReqList != NULL, "ReqList is NULL\n");
    if (ReqList == NULL)
    {
        skip("No ReqList\n");
        return;
    }
    ok(ReqList->List[0].Count == 4, "List[0].Count = %lu\n", ReqList->List[0].Count);
    expect_irq(&ReqList->List[0].Descriptors[0], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x5c, 0x5c);
    expect_irq(&ReqList->List[0].Descriptors[1], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x5d, 0x5d);
    expect_irq(&ReqList->List[0].Descriptors[2], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x5e, 0x5e);
    expect_irq(&ReqList->List[0].Descriptors[3], IO_RESOURCE_PREFERRED, CmResourceShareDeviceExclusive, 0x10, 0x10);
    ExFreePoolWithTag(ReqList, 'RpcA');
    CurrentBuffer.Pointer = NULL;
    CurrentBuffer.Length = 0;
    ok(InterruptShapeCount == 3, "InterruptShapeCount = %lu\n", InterruptShapeCount);
    ok_hex(InterruptShapes[0].Gsi, 0x5c);
    ok_int(InterruptShapes[0].Polarity, HAL_ACPI_POLARITY_HIGH);
    ok_int(InterruptShapes[0].TriggerMode, HAL_ACPI_TRIGGER_LEVEL);
    ok_hex(InterruptShapes[1].Gsi, 0x5d);
    ok_int(InterruptShapes[1].Polarity, HAL_ACPI_POLARITY_LOW);
    ok_int(InterruptShapes[1].TriggerMode, HAL_ACPI_TRIGGER_EDGE);
    ok_hex(InterruptShapes[2].Gsi, 0x5e);
    ok_int(InterruptShapes[2].Polarity, HAL_ACPI_POLARITY_LOW);
    ok_int(InterruptShapes[2].TriggerMode, HAL_ACPI_TRIGGER_EDGE);
}
