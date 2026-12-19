/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Crash dump map registers of a PCI bus master's DMA adapter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static const GUID UsbHostControllerInterface =
    { 0x3ABF6F2D, 0x71C4, 0x462A, { 0x8A, 0x92, 0x1E, 0x68, 0x61, 0xE6, 0xAF, 0x27 } };

static
NTSTATUS
AllocateSet(
    _In_ PDMA_ADAPTER Adapter,
    _In_ ULONG Count,
    _In_ HAL_DMA_CRASH_DUMP_REGISTER_TYPE Type,
    _Out_ PVOID *Base,
    _Out_ PULONG Available)
{
    *Base = (PVOID)(ULONG_PTR)1;
    *Available = 0x5555;
    return HalDmaAllocateCrashDumpRegistersEx((PADAPTER_OBJECT)Adapter, Count, Type, Base, Available);
}

static
VOID
CheckRefused(
    _In_ PDMA_ADAPTER Adapter,
    _In_ ULONG Count,
    _In_ HAL_DMA_CRASH_DUMP_REGISTER_TYPE Type)
{
    PVOID Base;
    ULONG Available;

    ok_eq_hex(AllocateSet(Adapter, Count, Type, &Base, &Available), STATUS_INVALID_PARAMETER);
    ok(Base == (PVOID)(ULONG_PTR)1, "the base was written: %p\n", Base);
    ok_eq_ulong(Available, 0x5555UL);
}

static
VOID
TestAdapter(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ BOOLEAN Dma64)
{
    DEVICE_DESCRIPTION Description;
    PDMA_ADAPTER Adapter;
    ULONG MapRegisters = 0, Available;
    PVOID Base, First;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = TRUE;
    Description.Dma64BitAddresses = Dma64;
    Description.Dma32BitAddresses = TRUE;
    Description.InterfaceType = PCIBus;
    Description.MaximumLength = 0x100000;
    Adapter = IoGetDmaAdapter(Pdo, &Description, &MapRegisters);
    ok(Adapter != NULL, "IoGetDmaAdapter failed\n");
    if (Adapter == NULL)
        return;
    ok(MapRegisters > 16, "only %lu map registers\n", MapRegisters);

    ok_eq_hex(AllocateSet(Adapter, 1, HalDmaCrashDumpRegisterSet1, &First, &Available), STATUS_SUCCESS);
    ok(First != NULL && First != (PVOID)(ULONG_PTR)1, "the first set is %p\n", First);
    ok_eq_ulong(Available, 1UL);
    ok_eq_hex(AllocateSet(Adapter, 16, HalDmaCrashDumpRegisterSet2, &Base, &Available), STATUS_SUCCESS);
    ok(Base != NULL && Base != (PVOID)(ULONG_PTR)1 && Base != First, "the second set is %p\n", Base);
    ok_eq_ulong(Available, 16UL);
    ok_eq_hex(AllocateSet(Adapter, 1, HalDmaCrashDumpRegisterSet1, &Base, &Available), STATUS_SUCCESS);
    ok(Base == First, "the first set moved from %p to %p\n", First, Base);
    ok_eq_ulong(Available, 1UL);
    CheckRefused(Adapter, 1, HalDmaCrashDumpRegisterSetMax);
    ok_eq_hex(AllocateSet(Adapter, 16, HalDmaCrashDumpRegisterSet1, &Base, &Available), STATUS_SUCCESS);
    ok(Base != NULL && Base != (PVOID)(ULONG_PTR)1, "the grown first set is %p\n", Base);
    ok_eq_ulong(Available, 16UL);
    CheckRefused(Adapter, MapRegisters + 1, HalDmaCrashDumpRegisterSet1);
    CheckRefused(Adapter, 0x100000, HalDmaCrashDumpRegisterSet1);
    CheckRefused(Adapter, 0, HalDmaCrashDumpRegisterSet1);

    ok_eq_hex(HalDmaFreeCrashDumpRegistersEx((PADAPTER_OBJECT)Adapter, HalDmaCrashDumpRegisterSet1), STATUS_SUCCESS);
    ok_eq_hex(HalDmaFreeCrashDumpRegistersEx((PADAPTER_OBJECT)Adapter, HalDmaCrashDumpRegisterSet1), STATUS_SUCCESS);
    ok_eq_hex(HalDmaFreeCrashDumpRegistersEx((PADAPTER_OBJECT)Adapter, HalDmaCrashDumpRegisterSet2), STATUS_SUCCESS);
    ok_eq_hex(HalDmaFreeCrashDumpRegistersEx((PADAPTER_OBJECT)Adapter, HalDmaCrashDumpRegisterSetMax),
              STATUS_INVALID_PARAMETER);
    Adapter->DmaOperations->PutDmaAdapter(Adapter);
}

START_TEST(HalCrashDumpRegisters)
{
    PZZWSTR List = NULL;
    UNICODE_STRING Name;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    Status = IoGetDeviceInterfaces(&UsbHostControllerInterface, NULL, 0, &List);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || !List || !*List)
    {
        skip(FALSE, "No USB host controller interface\n");
        if (List)
            ExFreePool(List);
        return;
    }

    RtlInitUnicodeString(&Name, List);
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_ATTRIBUTES, &FileObject, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Pdo = IoGetDeviceAttachmentBaseRef(DeviceObject);
        ok(Pdo != NULL, "No physical device object under %wZ\n", &Name);
        if (Pdo)
        {
            TestAdapter(Pdo, TRUE);
            TestAdapter(Pdo, FALSE);
            ObDereferenceObject(Pdo);
        }
        ObDereferenceObject(FileObject);
    }
    ExFreePool(List);
}
