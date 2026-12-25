/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a PCI function reaches by DMA through an IOMMU domain
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <wdmguid.h>

#define TAG_TEST 'mDoI'
#define LOGICAL 0x3000000ULL

/* The educational device of QEMU copies between system memory and a page of its own */
#define EDU_ID 0x11E81234UL
#define EDU_LENGTH 0x100000
#define EDU_BUFFER 0x40000
#define EDU_SOURCE 0x80
#define EDU_TARGET 0x88
#define EDU_COUNT 0x90
#define EDU_COMMAND 0x98
#define EDU_START 1
#define EDU_TO_MEMORY 2

typedef struct _TEST_CONTEXT
{
    PDEVICE_OBJECT Pdo;
    PUCHAR Registers;
    DMA_IOMMU_INTERFACE_EX Iommu;
    PIOMMU_DMA_DOMAIN Domain;
    PIOMMU_DMA_DEVICE Device;
    PUCHAR Memory;
} TEST_CONTEXT, *PTEST_CONTEXT;

static
BOOLEAN
OpenFunction(
    _In_ PDEVICE_OBJECT Pdo,
    _Inout_ PTEST_CONTEXT Test)
{
    USHORT Command = PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    PCI_SLOT_NUMBER Slot = {0};
    PHYSICAL_ADDRESS Base;
    ULONG Bus, Address, Length, Id = 0, Bar = 0;

    if (!NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length)) ||
        !NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyAddress, sizeof(Address), &Address, &Length)))
    {
        return FALSE;
    }
    Slot.u.bits.DeviceNumber = Address >> 16;
    Slot.u.bits.FunctionNumber = Address & 7;
    HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Id, 0, sizeof(Id));
    if (Id != EDU_ID)
        return FALSE;
    HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Bar,
                          FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses), sizeof(Bar));
    Base.QuadPart = Bar & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    if (Base.QuadPart == 0)
        return FALSE;
    HalSetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command),
                          sizeof(Command));
    Test->Registers = MmMapIoSpace(Base, EDU_LENGTH, MmNonCached);
    if (Test->Registers == NULL)
        return FALSE;
    ObReferenceObject(Pdo);
    Test->Pdo = Pdo;
    return TRUE;
}

static
BOOLEAN
FindFunction(
    _Inout_ PTEST_CONTEXT Test)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDRIVER_OBJECT PciDriver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, Index;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    if (!NT_SUCCESS(Status))
        return FALSE;
    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), TAG_TEST);
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (Test->Pdo == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0)
                OpenFunction(List[Index], Test);
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, TAG_TEST);
    }
    ObDereferenceObject(PciDriver);
    return Test->Pdo != NULL;
}

/* The device clears the start bit when the copy is over, whether it was let through or not */
static
VOID
Copy(
    _In_ PTEST_CONTEXT Test,
    _In_ ULONG64 Logical,
    _In_ BOOLEAN ToMemory)
{
    PULONG Command = (PULONG)(Test->Registers + EDU_COMMAND);

    WRITE_REGISTER_ULONG((PULONG)(Test->Registers + (ToMemory ? EDU_TARGET : EDU_SOURCE)), (ULONG)Logical);
    WRITE_REGISTER_ULONG((PULONG)(Test->Registers + (ToMemory ? EDU_SOURCE : EDU_TARGET)), EDU_BUFFER);
    WRITE_REGISTER_ULONG((PULONG)(Test->Registers + EDU_COUNT), PAGE_SIZE);
    WRITE_REGISTER_ULONG(Command, EDU_START | (ToMemory ? EDU_TO_MEMORY : 0));
    while (READ_REGISTER_ULONG(Command) & EDU_START)
        YieldProcessor();
}

static
NTSTATUS
Map(
    _In_ PTEST_CONTEXT Test,
    _In_ ULONG64 Logical,
    _In_ PVOID Page,
    _In_ ULONG Count,
    _In_ ULONG Access)
{
    IOMMU_MAP_PHYSICAL_ADDRESS Memory;
    IOMMU_DMA_LOGICAL_ADDRESS Mapped;
    PFN_NUMBER Frames[3];
    ULONG Index;

    ASSERT(Count <= RTL_NUMBER_OF(Frames));
    for (Index = 0; Index < Count; Index++)
        Frames[Index] = (PFN_NUMBER)(MmGetPhysicalAddress(Page).QuadPart >> PAGE_SHIFT) + Index;
    Memory.MapType = MapPhysicalAddressTypePfn;
    Memory.PfnArray.PageFrame = Frames;
    Memory.PfnArray.NumberOfPages = Count;
    return Test->Iommu.V2.MapLogicalRangeEx(Test->Domain, Access, &Memory, &Logical, NULL, NULL, &Mapped);
}

static
BOOLEAN
IsFilled(
    _In_ PUCHAR Page,
    _In_ UCHAR Value)
{
    return RtlCompareMemoryUlong(Page, PAGE_SIZE, Value * 0x01010101UL) == PAGE_SIZE;
}

static
VOID
TestDomain(
    _In_ PTEST_CONTEXT Test)
{
    PUCHAR Source = Test->Memory, Target = Test->Memory + PAGE_SIZE;
    IOMMU_DMA_LOGICAL_ADDRESS Logical = LOGICAL + 0x20000, Mapped = 0;
    IOMMU_MAP_PHYSICAL_ADDRESS Range;

    RtlFillMemory(Source, PAGE_SIZE, 0x5A);
    RtlFillMemory(Target, 3 * PAGE_SIZE, 0);

    ok_eq_hex(Map(Test, LOGICAL, Source, 1, IOMMU_ACCESS_READ), STATUS_SUCCESS);
    ok_eq_hex(Map(Test, LOGICAL + 0x10000, Target, 1, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE), STATUS_SUCCESS);
    Copy(Test, LOGICAL, FALSE);
    Copy(Test, LOGICAL + 0x10000, TRUE);
    ok(IsFilled(Target, 0x5A), "The device did not copy the page\n");

    /* The source was mapped for reading only */
    RtlFillMemory(Source, PAGE_SIZE, 0x11);
    Copy(Test, LOGICAL, TRUE);
    ok(IsFilled(Source, 0x11), "The device wrote to a page it may only read\n");

    ok_eq_hex(Test->Iommu.V2.UnmapLogicalRange(Test->Domain, LOGICAL + 0x10000, 1), STATUS_SUCCESS);
    RtlFillMemory(Target, PAGE_SIZE, 0x22);
    Copy(Test, LOGICAL + 0x10000, TRUE);
    ok(IsFilled(Target, 0x22), "The device wrote to a page that is not mapped any more\n");

    /* The third page is taken, so the first two of a failed mapping must not stay */
    ok_eq_hex(Map(Test, LOGICAL + 0x12000, Target + 2 * PAGE_SIZE, 1, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE),
              STATUS_SUCCESS);
    ok_eq_hex(Map(Test, LOGICAL + 0x10000, Target, 3, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE), STATUS_RESOURCE_IN_USE);
    Copy(Test, LOGICAL + 0x10000, TRUE);
    ok(IsFilled(Target, 0x22), "The device wrote to a page whose mapping failed\n");
    ok_eq_hex(Test->Iommu.V2.UnmapLogicalRange(Test->Domain, LOGICAL, 0x13), STATUS_SUCCESS);

    Range.MapType = MapPhysicalAddressTypeContiguousRange;
    Range.ContiguousRange.Base = MmGetPhysicalAddress(Target);
    Range.ContiguousRange.Size = PAGE_SIZE;
    ok_eq_hex(Test->Iommu.V2.MapLogicalRangeEx(Test->Domain, IOMMU_ACCESS_READ | IOMMU_ACCESS_WRITE, &Range, &Logical, NULL,
                                               NULL, &Mapped),
              STATUS_SUCCESS);
    ok_eq_ulonglong(Mapped, Logical);
    Copy(Test, Logical, TRUE);
    ok(IsFilled(Target, 0x5A), "The device did not reach the contiguous range\n");
    ok_eq_hex(Test->Iommu.V2.UnmapLogicalRange(Test->Domain, Logical, 1), STATUS_SUCCESS);
}

START_TEST(IoIommuDma)
{
    IOMMU_DMA_DOMAIN_CREATION_FLAGS Flags = {0};
    PHYSICAL_ADDRESS Highest;
    TEST_CONTEXT Test;
    NTSTATUS Status;

    RtlZeroMemory(&Test, sizeof(Test));
    if (skip(FindFunction(&Test), "No educational device\n"))
        return;

    Highest.QuadPart = MAXULONG;
    Test.Memory = MmAllocateContiguousMemory(4 * PAGE_SIZE, Highest);
    Status = IoGetIommuInterfaceEx(2, 0, &Test.Iommu);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Test.Memory != NULL)
        Status = Test.Iommu.V2.CreateDomainEx(DomainTypeTranslate, Flags, NULL, NULL, &Test.Domain);
    if (!skip(NT_SUCCESS(Status) && Test.Memory != NULL, "No IOMMU in use: %lx\n", Status))
    {
        Status = Test.Iommu.V2.CreateDevice(Test.Pdo, NULL, &Test.Device);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = Test.Iommu.V2.AttachDeviceEx(Test.Domain, Test.Device);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                TestDomain(&Test);
                ok_eq_hex(Test.Iommu.V2.DetachDeviceEx(Test.Device), STATUS_SUCCESS);
            }
            ok_eq_hex(Test.Iommu.V2.DeleteDevice(Test.Device), STATUS_SUCCESS);
        }
        ok_eq_hex(Test.Iommu.V2.DeleteDomain(Test.Domain), STATUS_SUCCESS);
    }

    if (Test.Memory != NULL)
        MmFreeContiguousMemory(Test.Memory);
    MmUnmapIoSpace(Test.Registers, EDU_LENGTH);
    ObDereferenceObject(Test.Pdo);
}
