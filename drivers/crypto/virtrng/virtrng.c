/*
 * PROJECT:     LiberNT VirtIO entropy driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Give the random bytes of a VirtIO entropy device to the system random number generator
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <osdep.h>
#include <initguid.h>
#include <wdmguid.h>
#include <virtio_pci.h>
#include <VirtIO.h>
#include <kdebugprint.h>
#include <entropy.h>

#define NDEBUG
#include <debug.h>

#define TAG_VIRTRNG 'gnrV'
#define VIRTRNG_SEED_SIZE 64
#define VIRTRNG_TIMEOUT_MS 1000
#define VIRTRNG_PORT_MASK ((ULONG_PTR)0xFFFF)

typedef struct _VIRTRNG_BAR
{
    PHYSICAL_ADDRESS Base;
    ULONG Length;
    BOOLEAN Port;
    PVOID Mapping;
} VIRTRNG_BAR, *PVIRTRNG_BAR;

typedef struct _VIRTRNG_EXTENSION
{
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT PhysicalDevice;
    IO_REMOVE_LOCK RemoveLock;
    BUS_INTERFACE_STANDARD Bus;
    ENTROPY_SOURCE_HANDLE Source;
    VIRTRNG_BAR Bars[PCI_TYPE0_ADDRESSES];
    VirtIODevice Device;
} VIRTRNG_EXTENSION, *PVIRTRNG_EXTENSION;

DRIVER_INITIALIZE DriverEntry;
static DRIVER_ADD_DEVICE VirtRngAddDevice;
static DRIVER_UNLOAD VirtRngUnload;
static DRIVER_DISPATCH VirtRngPassDown;
static DRIVER_DISPATCH VirtRngPower;
static DRIVER_DISPATCH VirtRngPnp;

int virtioDebugLevel;
int bDebugPrint;
tDebugPrintFunc VirtioDebugPrintProc;

static
u8
VirtRngRead8(
    _In_ ULONG_PTR Register)
{
    if (Register & ~VIRTRNG_PORT_MASK)
        return READ_REGISTER_UCHAR((PUCHAR)Register);
    return READ_PORT_UCHAR((PUCHAR)Register);
}

static
u16
VirtRngRead16(
    _In_ ULONG_PTR Register)
{
    if (Register & ~VIRTRNG_PORT_MASK)
        return READ_REGISTER_USHORT((PUSHORT)Register);
    return READ_PORT_USHORT((PUSHORT)Register);
}

static
u32
VirtRngRead32(
    _In_ ULONG_PTR Register)
{
    if (Register & ~VIRTRNG_PORT_MASK)
        return READ_REGISTER_ULONG((PULONG)Register);
    return READ_PORT_ULONG((PULONG)Register);
}

static
void
VirtRngWrite8(
    _In_ ULONG_PTR Register,
    _In_ u8 Value)
{
    if (Register & ~VIRTRNG_PORT_MASK)
        WRITE_REGISTER_UCHAR((PUCHAR)Register, Value);
    else
        WRITE_PORT_UCHAR((PUCHAR)Register, Value);
}

static
void
VirtRngWrite16(
    _In_ ULONG_PTR Register,
    _In_ u16 Value)
{
    if (Register & ~VIRTRNG_PORT_MASK)
        WRITE_REGISTER_USHORT((PUSHORT)Register, Value);
    else
        WRITE_PORT_USHORT((PUSHORT)Register, Value);
}

static
void
VirtRngWrite32(
    _In_ ULONG_PTR Register,
    _In_ u32 Value)
{
    if (Register & ~VIRTRNG_PORT_MASK)
        WRITE_REGISTER_ULONG((PULONG)Register, Value);
    else
        WRITE_PORT_ULONG((PULONG)Register, Value);
}

static
void *
VirtRngAllocatePages(
    _In_ void *Context,
    _In_ size_t Size)
{
    PHYSICAL_ADDRESS Highest;
    PVOID Pages;

    UNREFERENCED_PARAMETER(Context);
    Highest.QuadPart = MAXLONGLONG;
    Pages = MmAllocateContiguousMemory(Size, Highest);
    if (Pages != NULL)
        RtlZeroMemory(Pages, Size);
    return Pages;
}

static
void
VirtRngFreePages(
    _In_ void *Context,
    _In_ void *Pages)
{
    UNREFERENCED_PARAMETER(Context);
    MmFreeContiguousMemory(Pages);
}

static
ULONGLONG
VirtRngPhysicalAddress(
    _In_ void *Context,
    _In_ void *Address)
{
    UNREFERENCED_PARAMETER(Context);
    return MmGetPhysicalAddress(Address).QuadPart;
}

static
void *
VirtRngAllocateBlock(
    _In_ void *Context,
    _In_ size_t Size)
{
    PVOID Block;

    UNREFERENCED_PARAMETER(Context);
    Block = ExAllocatePoolWithTag(NonPagedPoolNx, Size, TAG_VIRTRNG);
    if (Block != NULL)
        RtlZeroMemory(Block, Size);
    return Block;
}

static
void
VirtRngFreeBlock(
    _In_ void *Context,
    _In_ void *Block)
{
    UNREFERENCED_PARAMETER(Context);
    ExFreePoolWithTag(Block, TAG_VIRTRNG);
}

static
int
VirtRngReadConfig(
    _In_ void *Context,
    _In_ int Offset,
    _Out_writes_bytes_(Length) void *Buffer,
    _In_ ULONG Length)
{
    PVIRTRNG_EXTENSION Extension = Context;

    return Extension->Bus.GetBusData(Extension->Bus.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length) == Length ? 0 : -1;
}

static
int
VirtRngReadConfig8(
    _In_ void *Context,
    _In_ int Offset,
    _Out_ u8 *Value)
{
    return VirtRngReadConfig(Context, Offset, Value, sizeof(*Value));
}

static
int
VirtRngReadConfig16(
    _In_ void *Context,
    _In_ int Offset,
    _Out_ u16 *Value)
{
    return VirtRngReadConfig(Context, Offset, Value, sizeof(*Value));
}

static
int
VirtRngReadConfig32(
    _In_ void *Context,
    _In_ int Offset,
    _Out_ u32 *Value)
{
    return VirtRngReadConfig(Context, Offset, Value, sizeof(*Value));
}

static
size_t
VirtRngBarLength(
    _In_ void *Context,
    _In_ int Bar)
{
    PVIRTRNG_EXTENSION Extension = Context;

    return (ULONG)Bar < RTL_NUMBER_OF(Extension->Bars) ? Extension->Bars[Bar].Length : 0;
}

static
void *
VirtRngMapBar(
    _In_ void *Context,
    _In_ int Index,
    _In_ size_t Offset,
    _In_ size_t MaximumLength)
{
    PVIRTRNG_EXTENSION Extension = Context;
    PVIRTRNG_BAR Bar;

    UNREFERENCED_PARAMETER(MaximumLength);
    if ((ULONG)Index >= RTL_NUMBER_OF(Extension->Bars))
        return NULL;

    Bar = &Extension->Bars[Index];
    if (Offset >= Bar->Length)
        return NULL;
    if (Bar->Port)
        return (PUCHAR)(ULONG_PTR)Bar->Base.LowPart + Offset;
    if (Bar->Mapping == NULL)
        Bar->Mapping = MmMapIoSpace(Bar->Base, Bar->Length, MmNonCached);
    return Bar->Mapping != NULL ? (PUCHAR)Bar->Mapping + Offset : NULL;
}

static
u16
VirtRngMessageVector(
    _In_ void *Context,
    _In_ int Queue)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Queue);
    return VIRTIO_MSI_NO_VECTOR;
}

static
void
VirtRngSleep(
    _In_ void *Context,
    _In_ unsigned int Milliseconds)
{
    LARGE_INTEGER Interval;

    UNREFERENCED_PARAMETER(Context);
    Interval.QuadPart = Int32x32To64(Milliseconds, -10000);
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

static const VirtIOSystemOps VirtRngSystemOps =
{
    VirtRngRead8,
    VirtRngRead16,
    VirtRngRead32,
    VirtRngWrite8,
    VirtRngWrite16,
    VirtRngWrite32,
    VirtRngAllocatePages,
    VirtRngFreePages,
    VirtRngPhysicalAddress,
    VirtRngAllocateBlock,
    VirtRngFreeBlock,
    VirtRngReadConfig8,
    VirtRngReadConfig16,
    VirtRngReadConfig32,
    VirtRngBarLength,
    VirtRngMapBar,
    VirtRngMessageVector,
    VirtRngSleep
};

static
NTSTATUS
VirtRngForwardAndWait(
    _In_ PVIRTRNG_EXTENSION Extension,
    _Inout_ PIRP Irp)
{
    if (!IoForwardIrpSynchronously(Extension->LowerDevice, Irp))
        Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
    return Irp->IoStatus.Status;
}

static
NTSTATUS
VirtRngQueryBusInterface(
    _In_ PVIRTRNG_EXTENSION Extension)
{
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Extension->LowerDevice, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Stack->Parameters.QueryInterface.Size = sizeof(Extension->Bus);
    Stack->Parameters.QueryInterface.Version = 1;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)&Extension->Bus;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Extension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
VirtRngFindBars(
    _Inout_ PVIRTRNG_EXTENSION Extension,
    _In_opt_ PCM_RESOURCE_LIST Raw,
    _In_opt_ PCM_RESOURCE_LIST Translated)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR RawEntry, Entry;
    PCI_COMMON_HEADER Header;
    ULONG i;
    int Bar;

    if (Raw == NULL || Translated == NULL || Raw->Count == 0 || Translated->Count == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (VirtRngReadConfig(Extension, 0, &Header, sizeof(Header)) != 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    ASSERT(Raw->List[0].PartialResourceList.Count == Translated->List[0].PartialResourceList.Count);
    RtlZeroMemory(Extension->Bars, sizeof(Extension->Bars));
    for (i = 0; i < Translated->List[0].PartialResourceList.Count; i++)
    {
        RawEntry = &Raw->List[0].PartialResourceList.PartialDescriptors[i];
        Entry = &Translated->List[0].PartialResourceList.PartialDescriptors[i];
        if (RawEntry->Type != CmResourceTypeMemory && RawEntry->Type != CmResourceTypePort)
            continue;

        Bar = virtio_get_bar_index(&Header, RawEntry->u.Generic.Start);
        if (Bar < 0)
            continue;

        ASSERT(Bar < PCI_TYPE0_ADDRESSES);
        Extension->Bars[Bar].Base = Entry->u.Generic.Start;
        Extension->Bars[Bar].Length = Entry->u.Generic.Length;
        Extension->Bars[Bar].Port = Entry->Type == CmResourceTypePort;
    }
    return STATUS_SUCCESS;
}

static
VOID
VirtRngUnmapBars(
    _Inout_ PVIRTRNG_EXTENSION Extension)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Extension->Bars); i++)
    {
        if (Extension->Bars[i].Mapping != NULL)
            MmUnmapIoSpace(Extension->Bars[i].Mapping, Extension->Bars[i].Length);
    }
    RtlZeroMemory(Extension->Bars, sizeof(Extension->Bars));
}

static
NTSTATUS
VirtRngReadSeed(
    _Inout_ PVIRTRNG_EXTENSION Extension,
    _Out_writes_bytes_(VIRTRNG_SEED_SIZE) PUCHAR Seed)
{
    struct virtqueue *Queue = NULL;
    struct scatterlist Segment;
    unsigned int Length, Total = 0;
    ULONGLONG Deadline;
    PUCHAR Buffer;
    NTSTATUS Status;
    u64 Features;

    Buffer = VirtRngAllocatePages(Extension, PAGE_SIZE);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = virtio_device_initialize(&Extension->Device, &VirtRngSystemOps, Extension, false);
    if (!NT_SUCCESS(Status))
        goto Free;

    Features = virtio_get_features(&Extension->Device) & (1ULL << VIRTIO_F_VERSION_1);
    Status = virtio_set_features(&Extension->Device, Features);
    if (NT_SUCCESS(Status))
        Status = virtio_find_queues(&Extension->Device, 1, &Queue);
    if (!NT_SUCCESS(Status))
        goto Shutdown;

    virtqueue_disable_cb(Queue);
    virtio_device_ready(&Extension->Device);
    Deadline = KeQueryInterruptTime() + VIRTRNG_TIMEOUT_MS * 10000ULL;

    while (Total < VIRTRNG_SEED_SIZE)
    {
        Segment.physAddr = MmGetPhysicalAddress(Buffer + Total);
        Segment.length = VIRTRNG_SEED_SIZE - Total;
        if (virtqueue_add_buf(Queue, &Segment, 0, 1, Buffer, NULL, 0) < 0)
        {
            Status = STATUS_IO_DEVICE_ERROR;
            break;
        }
        virtqueue_kick(Queue);

        while (virtqueue_get_buf(Queue, &Length) == NULL)
        {
            if (KeQueryInterruptTime() >= Deadline)
            {
                Status = STATUS_IO_TIMEOUT;
                break;
            }
            VirtRngSleep(Extension, 1);
        }
        if (!NT_SUCCESS(Status))
            break;
        if (Length == 0 || Length > VIRTRNG_SEED_SIZE - Total)
        {
            Status = STATUS_IO_DEVICE_ERROR;
            break;
        }
        Total += Length;
    }

    if (NT_SUCCESS(Status))
        RtlCopyMemory(Seed, Buffer, VIRTRNG_SEED_SIZE);

    virtio_device_reset(&Extension->Device);
    virtio_delete_queues(&Extension->Device);

Shutdown:
    virtio_device_shutdown(&Extension->Device);
Free:
    RtlSecureZeroMemory(Buffer, VIRTRNG_SEED_SIZE);
    VirtRngFreePages(Extension, Buffer);
    return Status;
}

static
VOID
VirtRngStop(
    _Inout_ PVIRTRNG_EXTENSION Extension)
{
    if (Extension->Source != NULL)
    {
        EntropyUnregisterSource(Extension->Source);
        Extension->Source = NULL;
    }
}

static
NTSTATUS
VirtRngStart(
    _Inout_ PVIRTRNG_EXTENSION Extension,
    _In_ PIO_STACK_LOCATION Stack)
{
    UCHAR Seed[VIRTRNG_SEED_SIZE];
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Extension->Source == NULL);

    Status = VirtRngQueryBusInterface(Extension);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = VirtRngFindBars(Extension,
                             Stack->Parameters.StartDevice.AllocatedResources,
                             Stack->Parameters.StartDevice.AllocatedResourcesTranslated);
    if (NT_SUCCESS(Status))
        Status = VirtRngReadSeed(Extension, Seed);
    VirtRngUnmapBars(Extension);
    Extension->Bus.InterfaceDereference(Extension->Bus.Context);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("No random bytes from the device: 0x%08lx\n", Status);
        return Status;
    }

    Status = EntropyRegisterSource(&Extension->Source, ENTROPY_SOURCE_TYPE_HIGH_PUSH, L"VirtIO entropy device");
    if (NT_SUCCESS(Status))
    {
        Status = EntropyProvideData(Extension->Source, Seed, sizeof(Seed), sizeof(Seed) * 8 * 1000);
        if (!NT_SUCCESS(Status))
            VirtRngStop(Extension);
    }
    RtlSecureZeroMemory(Seed, sizeof(Seed));
    return Status;
}

static
NTSTATUS
NTAPI
VirtRngPassDown(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVIRTRNG_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Extension->LowerDevice, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
VirtRngPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVIRTRNG_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    Status = PoCallDriver(Extension->LowerDevice, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
VirtRngPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVIRTRNG_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    PAGED_CODE();

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
            if (NT_SUCCESS(Status))
            {
                Status = VirtRngForwardAndWait(Extension, Irp);
                if (NT_SUCCESS(Status))
                    Status = VirtRngStart(Extension, Stack);
                IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
            }
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            VirtRngStop(Extension);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
            ASSERT(NT_SUCCESS(Status));
            IoReleaseRemoveLockAndWait(&Extension->RemoveLock, Irp);
            VirtRngStop(Extension);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Extension->LowerDevice, Irp);
            IoDetachDevice(Extension->LowerDevice);
            IoDeleteDevice(DeviceObject);
            return Status;
    }

    return VirtRngPassDown(DeviceObject, Irp);
}

static
NTSTATUS
NTAPI
VirtRngAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDevice)
{
    PVIRTRNG_EXTENSION Extension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoCreateDevice(DriverObject, sizeof(*Extension), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Extension = DeviceObject->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->PhysicalDevice = PhysicalDevice;
    IoInitializeRemoveLock(&Extension->RemoveLock, TAG_VIRTRNG, 0, 0);
    Extension->LowerDevice = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDevice);
    if (Extension->LowerDevice == NULL)
    {
        IoDeleteDevice(DeviceObject);
        return STATUS_NO_SUCH_DEVICE;
    }

    DeviceObject->Flags |= Extension->LowerDevice->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
VirtRngUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        DriverObject->MajorFunction[i] = VirtRngPassDown;
    DriverObject->MajorFunction[IRP_MJ_PNP] = VirtRngPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = VirtRngPower;
    DriverObject->DriverExtension->AddDevice = VirtRngAddDevice;
    DriverObject->DriverUnload = VirtRngUnload;
    return STATUS_SUCCESS;
}
