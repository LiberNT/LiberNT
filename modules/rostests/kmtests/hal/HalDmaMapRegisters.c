/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Map registers for a receive ring filled at DISPATCH_LEVEL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define TAG_TEST 'RmDH'
#define RING_BUFFERS 32
#define MAX_BUFFERS 1024

typedef struct _RING_BUFFER
{
    PDMA_ADAPTER Adapter;
    PMDL Mdl;
    PVOID MapRegisterBase;
    ULONG Length;
    BOOLEAN Mapped;
    KEVENT MappedEvent;
} RING_BUFFER, *PRING_BUFFER;

static const GUID UsbHostControllerInterface =
    { 0x3ABF6F2D, 0x71C4, 0x462A, { 0x8A, 0x92, 0x1E, 0x68, 0x61, 0xE6, 0xAF, 0x27 } };

static DRIVER_CONTROL MapBuffer;

static
IO_ALLOCATION_ACTION
NTAPI
MapBuffer(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    PRING_BUFFER Buffer = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    Buffer->MapRegisterBase = MapRegisterBase;
    Buffer->Length = PAGE_SIZE;
    Buffer->Adapter->DmaOperations->MapTransfer(Buffer->Adapter,
                                                Buffer->Mdl,
                                                MapRegisterBase,
                                                MmGetMdlVirtualAddress(Buffer->Mdl),
                                                &Buffer->Length,
                                                FALSE);
    Buffer->Mapped = TRUE;
    KeSetEvent(&Buffer->MappedEvent, IO_NO_INCREMENT, FALSE);
    return DeallocateObjectKeepRegisters;
}

static
VOID
UnmapBuffer(
    _In_ PRING_BUFFER Buffer,
    _In_ ULONG MapRegisters)
{
    PDMA_OPERATIONS Operations = Buffer->Adapter->DmaOperations;

    Operations->FlushAdapterBuffers(Buffer->Adapter,
                                    Buffer->Mdl,
                                    Buffer->MapRegisterBase,
                                    MmGetMdlVirtualAddress(Buffer->Mdl),
                                    Buffer->Length,
                                    FALSE);
    Operations->FreeMapRegisters(Buffer->Adapter, Buffer->MapRegisterBase, MapRegisters);
}

static
BOOLEAN
TestRing(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PMDL Mdl,
    _In_ PRING_BUFFER Ring,
    _In_ ULONG Count)
{
    DEVICE_DESCRIPTION Description;
    PDMA_ADAPTER Adapter;
    ULONG MapRegisters = 0, Requested, Mapped = 0, Whole = 0, i;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.Dma32BitAddresses = TRUE;
    Description.Dma64BitAddresses = TRUE;
    Description.InterfaceType = InterfaceTypeUndefined;
    Description.MaximumLength = PAGE_SIZE;
    Adapter = IoGetDmaAdapter(Pdo, &Description, &MapRegisters);
    ok(Adapter != NULL, "IoGetDmaAdapter failed\n");
    if (!Adapter)
        return FALSE;
    ok_eq_ulong(MapRegisters, 2UL);

    RtlZeroMemory(Ring, Count * sizeof(*Ring));
    for (i = 0; i < Count; i++)
    {
        Ring[i].Adapter = Adapter;
        Ring[i].Mdl = Mdl;
        KeInitializeEvent(&Ring[i].MappedEvent, NotificationEvent, FALSE);
    }

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (Requested = 0; Requested < Count; Requested++)
    {
        Status = Adapter->DmaOperations->AllocateAdapterChannel(Adapter, Pdo, MapRegisters, MapBuffer, &Ring[Requested]);
        if (!NT_SUCCESS(Status) || !Ring[Requested].Mapped)
            break;
        Mapped++;
        if (Ring[Requested].Length == PAGE_SIZE)
            Whole++;
    }
    KeLowerIrql(OldIrql);

    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Mapped, Count);
    ok_eq_ulong(Whole, Count);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (i = 0; i < Mapped; i++)
        UnmapBuffer(&Ring[i], MapRegisters);
    KeLowerIrql(OldIrql);

    if (NT_SUCCESS(Status) && Requested < Count)
    {
        KeWaitForSingleObject(&Ring[Requested].MappedEvent, Executive, KernelMode, FALSE, NULL);
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        UnmapBuffer(&Ring[Requested], MapRegisters);
        KeLowerIrql(OldIrql);
        /* The HAL may still have a work item for the parked request that uses the adapter */
        return FALSE;
    }

    Adapter->DmaOperations->PutDmaAdapter(Adapter);
    return Mapped == Count;
}

static
VOID
TestDevice(
    _In_ PDEVICE_OBJECT Pdo)
{
    PRING_BUFFER Ring;
    PUCHAR Pages;
    PMDL Mdl;

    Ring = ExAllocatePoolWithTag(NonPagedPool, MAX_BUFFERS * sizeof(*Ring), TAG_TEST);
    Pages = ExAllocatePoolWithTag(NonPagedPool, 2 * PAGE_SIZE, TAG_TEST);
    Mdl = Pages ? IoAllocateMdl(Pages + PAGE_SIZE / 2, PAGE_SIZE, FALSE, FALSE, NULL) : NULL;
    if (!skip(Ring && Mdl, "Out of memory\n"))
    {
        MmBuildMdlForNonPagedPool(Mdl);
        if (TestRing(Pdo, Mdl, Ring, RING_BUFFERS) && TestRing(Pdo, Mdl, Ring, MAX_BUFFERS))
            TestRing(Pdo, Mdl, Ring, MAX_BUFFERS);
    }
    if (Mdl)
        IoFreeMdl(Mdl);
    if (Pages)
        ExFreePoolWithTag(Pages, TAG_TEST);
    if (Ring)
        ExFreePoolWithTag(Ring, TAG_TEST);
}

START_TEST(HalDmaMapRegisters)
{
    PZZWSTR List = NULL;
    UNICODE_STRING Name;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject, Pdo;
    NTSTATUS Status;

    Status = IoGetDeviceInterfaces(&UsbHostControllerInterface, NULL, 0, &List);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status) && List && *List, "No USB host controller interface\n"))
    {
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
            TestDevice(Pdo);
            ObDereferenceObject(Pdo);
        }
        ObDereferenceObject(FileObject);
    }
    ExFreePool(List);
}
