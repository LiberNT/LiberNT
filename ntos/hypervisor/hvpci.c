/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI devices of the machine that are given to a virtual machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "amd64/io/vlapic.h"
#include "hvrun.h"
#include <libernt/hvdevice.h>
#include <initguid.h>
#include <libernt/hvpci.h>

#define TAG_HV_PCI 'cPvH'

#define HV_CONFIG_SIZE 4096
#define HV_CONFIG_WORDS (HV_CONFIG_SIZE / sizeof(USHORT))
#define HV_PCI_CAPABILITY_ID_AF 0x13
#define HV_PCI_MAXIMUM_VIEWS 16
#define HV_PCI_DIRECT 0x10000
#define HV_PCI_DIRECT_TARGET(Processor, Vector) (HV_PCI_DIRECT | ((LONG)(Processor) << 8) | (LONG)(Vector))
/* From this size on a view only reserves its addresses */
#define HV_PCI_RESERVED_VIEW_SIZE (1ULL << 30)

typedef struct _HV_PCI_MESSAGE
{
    ULONG64 Address;
    ULONG Data;
    UCHAR Vector;
    BOOLEAN Mapped;
    BOOLEAN Missed;
    BOOLEAN Used;
    BOOLEAN Multicast;
    cpuset_t Targets;
    /* For the interrupt routine: the vector and the processor of a message with one target, or 0 */
    volatile LONG Direct;
} HV_PCI_MESSAGE, *PHV_PCI_MESSAGE;

typedef struct _HV_PCI_VIEW
{
    PVOID Address;
    ULONG64 Physical;
    ULONG64 Offset;
    ULONG64 Size;
    ULONG Bar;
} HV_PCI_VIEW, *PHV_PCI_VIEW;

struct _HV_PCI_DEVICE
{
    LIST_ENTRY Link;
    struct vm *vm;
    ULONG64 Id;
    PFILE_OBJECT FileObject;
    HV_PCI_PROXY Proxy;
    PIOMMU_DMA_DEVICE DmaDevice;
    BOOLEAN Attached;
    BOOLEAN Connected;
    EX_PUSH_LOCK AccessLock;
    USHORT *ConfigMask;
    UCHAR ExpressOffset;
    UCHAR MsixOffset;
    ULONG MsixBar;
    ULONG MsixTable;
    ULONG MsixTableSize;
    PUCHAR Window;
    ULONG64 WindowPage;
    KSPIN_LOCK MessageLock;
    KDPC MessageDpc;
    ULONG MessageCount;
    PHV_PCI_MESSAGE Messages;
    volatile LONG *Pending;
    volatile LONG64 SleepingVps;
    ULONG ViewCount;
    HV_PCI_VIEW Views[HV_PCI_MAXIMUM_VIEWS];
};

static
ULONG
HvpPciReadConfig(
    _In_ PHV_PCI_DEVICE Device,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    ULONG Read;

    RtlFillMemory(Buffer, Length, 0xFF);
    Read = Device->Proxy.Bus.GetBusData(Device->Proxy.Bus.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length);
    return Read;
}

static
VOID
HvpPciWriteConfig(
    _In_ PHV_PCI_DEVICE Device,
    _In_ ULONG Offset,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    Device->Proxy.Bus.SetBusData(Device->Proxy.Bus.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length);
}

static
USHORT
HvpPciReadConfig16(
    _In_ PHV_PCI_DEVICE Device,
    _In_ ULONG Offset)
{
    USHORT Value;

    HvpPciReadConfig(Device, Offset, &Value, sizeof(Value));
    return Value;
}

static
VOID
HvpPciSetBusMaster(
    _In_ PHV_PCI_DEVICE Device,
    _In_ BOOLEAN Enable)
{
    USHORT Command = HvpPciReadConfig16(Device, FIELD_OFFSET(PCI_COMMON_HEADER, Command));

    Command &= ~PCI_ENABLE_BUS_MASTER;
    if (Enable)
        Command |= PCI_ENABLE_BUS_MASTER;
    HvpPciWriteConfig(Device, FIELD_OFFSET(PCI_COMMON_HEADER, Command), &Command, sizeof(Command));
}

static
VOID
HvpPciAllow(
    _In_ PHV_PCI_DEVICE Device,
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _In_ USHORT Mask)
{
    for (Offset &= ~1UL; Length >= sizeof(USHORT) && Offset < HV_CONFIG_SIZE; Offset += 2, Length -= 2)
        Device->ConfigMask[Offset / 2] = Mask;
}

/*
 * Decides which configuration bits the virtual machine may change in the device. Addresses, interrupts, power and
 * the link belong to this system; the owner of the virtual machine shows the guest its own copy of them.
 */
static
NTSTATUS
HvpPciReadCapabilities(
    _In_ PHV_PCI_DEVICE Device)
{
    ULONG Offset, Header, Hops, Length;
    UCHAR Id, Next;

    Device->ConfigMask = ExAllocatePoolWithTag(NonPagedPoolNx, HV_CONFIG_WORDS * sizeof(USHORT), TAG_HV_PCI);
    if (Device->ConfigMask == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Device->ConfigMask, HV_CONFIG_WORDS * sizeof(USHORT));
    if ((HvpPciReadConfig16(Device, FIELD_OFFSET(PCI_COMMON_HEADER, HeaderType)) & ~PCI_MULTIFUNCTION & 0xFF) != PCI_DEVICE_TYPE)
        return STATUS_NOT_SUPPORTED;

    HvpPciAllow(Device, FIELD_OFFSET(PCI_COMMON_HEADER, Command), 2, PCI_ENABLE_BUS_MASTER);
    HvpPciAllow(Device, FIELD_OFFSET(PCI_COMMON_HEADER, Status), 2, 0xF900);
    HvpPciAllow(Device, 0x40, 0xC0, 0xFFFF);

    if ((HvpPciReadConfig16(Device, FIELD_OFFSET(PCI_COMMON_HEADER, Status)) & PCI_STATUS_CAPABILITIES_LIST) != 0)
    {
        Offset = HvpPciReadConfig16(Device, FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.CapabilitiesPtr)) & 0xFC;
        for (Hops = 0; Offset >= 0x40 && Hops < 48; Hops++, Offset = Next)
        {
            Id = (UCHAR)HvpPciReadConfig16(Device, Offset);
            Next = (UCHAR)(HvpPciReadConfig16(Device, Offset) >> 8) & 0xFC;
            switch (Id)
            {
                case PCI_CAPABILITY_ID_VENDOR_SPECIFIC:
                    HvpPciAllow(Device, Offset, 2, 0);
                    break;

                case PCI_CAPABILITY_ID_VPD:
                    /* Bit 15 starts a write to the memory behind it */
                    HvpPciAllow(Device, Offset, 8, 0);
                    HvpPciAllow(Device, Offset + 2, 2, 0x7FFF);
                    break;

                case PCI_CAPABILITY_ID_MSI:
                    HvpPciAllow(Device, Offset, 24, 0);
                    break;

                case PCI_CAPABILITY_ID_MSIX:
                    HvpPciAllow(Device, Offset, 12, 0);
                    Device->MsixOffset = (UCHAR)Offset;
                    HvpPciReadConfig(Device, Offset + 4, &Header, sizeof(Header));
                    Device->MsixBar = Header & 7;
                    Device->MsixTable = Header & ~7UL;
                    Device->MsixTableSize = ((HvpPciReadConfig16(Device, Offset + 2) & 0x7FF) + 1) * 16;
                    if (Device->MsixBar >= HV_PCI_BARS)
                        return STATUS_DEVICE_CONFIGURATION_ERROR;
                    break;

                case PCI_CAPABILITY_ID_PCI_EXPRESS:
                    Device->ExpressOffset = (UCHAR)Offset;
                    HvpPciAllow(Device, Offset, 60, 0);
                    /* Relaxed ordering and the size of reads. Requests always look at the caches. */
                    HvpPciAllow(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), 2, 0x7010);
                    HvpPciAllow(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceStatus), 2, 0x000F);
                    if ((HvpPciReadConfig16(Device, Offset + 2) & 0xF) >= 2)
                        HvpPciAllow(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl2), 2, 0x001F);
                    break;

                default:
                    HvpPciAllow(Device, Offset, 8, 0);
                    break;
            }
        }
    }

    for (Offset = 0x100, Hops = 0; Device->ExpressOffset != 0 && Offset >= 0x100 && Hops < 960; Hops++, Offset = Header >> 20)
    {
        if (HvpPciReadConfig(Device, Offset, &Header, sizeof(Header)) != sizeof(Header) || Header == 0 || Header == MAXULONG)
            break;
        if ((Header & 0xFFFF) == 0x000B && HvpPciReadConfig(Device, Offset + 4, &Length, sizeof(Length)) == sizeof(Length))
        {
            Length >>= 20;
            if (Length > 8)
                HvpPciAllow(Device, Offset + 8, Length - 8, 0xFFFF);
        }
    }
    return STATUS_SUCCESS;
}

static
VOID
HvpPciGuestWritesConfig(
    _In_ PHV_PCI_DEVICE Device,
    _In_ ULONG Offset,
    _In_ ULONG Length,
    _In_ ULONG64 Data)
{
    PUCHAR Bytes = (PUCHAR)&Data;
    ULONG Index, Step;
    BOOLEAN Free = TRUE;
    USHORT Value, Mask;

    for (Index = Offset & ~1UL; Index < Offset + Length; Index += 2)
        Free = Free && Device->ConfigMask[Index / 2] == 0xFFFF;
    if (Free)
    {
        HvpPciWriteConfig(Device, Offset, Bytes, Length);
        return;
    }

    for (Index = 0; Index < Length; Index += Step)
    {
        ULONG Word = (Offset + Index) & ~1UL;

        Mask = Device->ConfigMask[Word / 2];
        Step = min(2 - ((Offset + Index) & 1), Length - Index);
        if (Step == 1)
            Mask &= ((Offset + Index) & 1) ? 0xFF00 : 0x00FF;
        if (Mask == 0)
            continue;
        Value = Step == 2 ? *(UNALIGNED USHORT *)&Bytes[Index] : (USHORT)(Bytes[Index] << (((Offset + Index) & 1) * 8));
        Value = (HvpPciReadConfig16(Device, Word) & ~Mask) | (Value & Mask);
        HvpPciWriteConfig(Device, Word, &Value, sizeof(Value));
    }
}

static
NTSTATUS
HvpPciReset(
    _In_ PHV_PCI_DEVICE Device)
{
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    PAGED_CODE();

    HvpPciSetBusMaster(Device, FALSE);
    if (Device->Proxy.Reset.DeviceReset != NULL)
        Status = Device->Proxy.Reset.DeviceReset(Device->Proxy.Reset.Context, FunctionLevelDeviceReset, 0, NULL);
    /* TODO: devices without a function level reset need one through their power state or their bridge */
    if (!NT_SUCCESS(Status))
        DPRINT1("Hypervisor: device %I64x was not reset, status 0x%08lx\n", Device->Id, Status);
    HvpPciSetBusMaster(Device, FALSE);
    return Status;
}

/* The firmware's screen may lie in the memory of the device; this system must not draw there once a guest has it */
static
NTSTATUS
HvpPciTakeScreen(
    _In_ PHV_PCI_DEVICE Device)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PHV_PCI_BAR Entry;
    ULONG Bar;

    PAGED_CODE();

    for (Bar = 0; Bar < HV_PCI_BARS && NT_SUCCESS(Status); Bar++)
    {
        Entry = &Device->Proxy.Bars[Bar];
        if (Entry->Length != 0 && !(Entry->Flags & HV_PCI_BAR_IO))
            Status = InbvGiveUpScreenMemory(Entry->Address, Entry->Length);
    }
    return Status;
}

/* Reads or writes a register behind a base address, for what the guest does not reach by itself */
static
NTSTATUS
HvpPciAccessBar(
    _In_ PHV_PCI_DEVICE Device,
    _In_ ULONG Bar,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Inout_ PULONG64 Data,
    _In_ BOOLEAN Write)
{
    PHV_PCI_BAR Entry = &Device->Proxy.Bars[Bar];
    PHYSICAL_ADDRESS Page;
    PUCHAR Address;
    ULONG_PTR Port;

    if (Offset >= Entry->Length || Length > Entry->Length - Offset || (Offset & (Length - 1)) != 0)
        return STATUS_INVALID_PARAMETER;

    if (Entry->Flags & HV_PCI_BAR_IO)
    {
        Port = (ULONG_PTR)(Entry->Address + Offset);
        switch (Length)
        {
            case 1:
                if (Write)
                    WRITE_PORT_UCHAR((PUCHAR)Port, (UCHAR)*Data);
                else
                    *Data = READ_PORT_UCHAR((PUCHAR)Port);
                return STATUS_SUCCESS;
            case 2:
                if (Write)
                    WRITE_PORT_USHORT((PUSHORT)Port, (USHORT)*Data);
                else
                    *Data = READ_PORT_USHORT((PUSHORT)Port);
                return STATUS_SUCCESS;
            case 4:
                if (Write)
                    WRITE_PORT_ULONG((PULONG)Port, (ULONG)*Data);
                else
                    *Data = READ_PORT_ULONG((PULONG)Port);
                return STATUS_SUCCESS;
            default:
                return STATUS_INVALID_PARAMETER;
        }
    }

    if (Write && Device->MsixOffset != 0 && Bar == Device->MsixBar &&
        Offset < (ULONG64)Device->MsixTable + Device->MsixTableSize && Offset + Length > Device->MsixTable)
    {
        return STATUS_ACCESS_DENIED;
    }

    Page.QuadPart = (Entry->Address + Offset) & ~(ULONG64)(PAGE_SIZE - 1);
    if (Device->Window == NULL || Device->WindowPage != (ULONG64)Page.QuadPart)
    {
        if (Device->Window != NULL)
            MmUnmapIoSpace(Device->Window, PAGE_SIZE);
        Device->Window = MmMapIoSpace(Page, PAGE_SIZE, MmNonCached);
        if (Device->Window == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Device->WindowPage = Page.QuadPart;
    }
    Address = Device->Window + BYTE_OFFSET(Entry->Address + Offset);
    switch (Length)
    {
        case 1:
            if (Write)
                WRITE_REGISTER_UCHAR(Address, (UCHAR)*Data);
            else
                *Data = READ_REGISTER_UCHAR(Address);
            return STATUS_SUCCESS;
        case 2:
            if (Write)
                WRITE_REGISTER_USHORT((PUSHORT)Address, (USHORT)*Data);
            else
                *Data = READ_REGISTER_USHORT((PUSHORT)Address);
            return STATUS_SUCCESS;
        case 4:
            if (Write)
                WRITE_REGISTER_ULONG((PULONG)Address, (ULONG)*Data);
            else
                *Data = READ_REGISTER_ULONG((PULONG)Address);
            return STATUS_SUCCESS;
        case 8:
            if (Write)
                WRITE_REGISTER_ULONG64((PULONG64)Address, *Data);
            else
                *Data = READ_REGISTER_ULONG64((PULONG64)Address);
            return STATUS_SUCCESS;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static
VOID
HvpPciDeliver(
    _In_ struct vm *vm,
    _In_ PHV_PCI_MESSAGE Message)
{
    struct vcpu *vcpu;
    int Index;

    CPU_FOREACH_ISSET(Index, &Message->Targets)
    {
        vcpu = vm->vcpu[Index];
        if (vcpu == NULL || vcpu->Deleted)
            continue;
        if (vlapic_set_intr_ready(vcpu->vlapic, Message->Vector, false))
            vcpu_notify_event(vcpu);
        if (!Message->Multicast)
            break;
    }
}

static KDEFERRED_ROUTINE HvpPciMessageDpc;

static
VOID
NTAPI
HvpPciMessageDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PHV_PCI_DEVICE Device = DeferredContext;
    PHV_PCI_MESSAGE Message;
    ULONG Word, Bits, Index;
    ULONG64 Sleeping;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    Sleeping = InterlockedExchange64(&Device->SleepingVps, 0);
    while (BitScanForward64(&Index, Sleeping))
    {
        Sleeping &= Sleeping - 1;
        vcpu_notify_event(Device->vm->vcpu[Index]);
    }

    KeAcquireSpinLockAtDpcLevel(&Device->MessageLock);
    for (Word = 0; Word * 32 < Device->MessageCount; Word++)
    {
        Bits = InterlockedExchange(&Device->Pending[Word], 0);
        while (BitScanForward(&Index, Bits))
        {
            Bits &= Bits - 1;
            Message = &Device->Messages[Word * 32 + Index];
            if (Message->Mapped)
                HvpPciDeliver(Device->vm, Message);
            else
                Message->Missed = Message->Used;
        }
    }
    KeReleaseSpinLockFromDpcLevel(&Device->MessageLock);
}

static
VOID
NTAPI
HvpPciMessage(
    _In_ PVOID Context,
    _In_ ULONG MessageId)
{
    PHV_PCI_DEVICE Device = Context;
    struct vcpu *vcpu;
    LONG Direct;

    ASSERT(MessageId < Device->MessageCount);

    /* Virtual processors outlive the devices of their virtual machine */
    Direct = ReadAcquire(&Device->Messages[MessageId].Direct);
    if (Direct != 0)
    {
        vcpu = Device->vm->vcpu[(Direct >> 8) & 0xFF];
        if (vlapic_set_intr_ready(vcpu->vlapic, Direct & 0xFF, false) && !HvpNotifyFromInterrupt(vcpu))
        {
            InterlockedOr64(&Device->SleepingVps, 1LL << vcpu->vcpuid);
            KeInsertQueueDpc(&Device->MessageDpc, NULL, NULL);
        }
        return;
    }

    InterlockedOr(&Device->Pending[MessageId / 32], 1L << (MessageId % 32));
    KeInsertQueueDpc(&Device->MessageDpc, NULL, NULL);
}

static
NTSTATUS
HvpPciConnectMessages(
    _In_ PHV_PCI_DEVICE Device)
{
    PIO_INTERRUPT_MESSAGE_INFO Info;
    NTSTATUS Status;
    ULONG Index;

    /* The size comes with the connection, and the first interrupt can come with it as well */
    Device->MessageCount = 2048;
    Device->Messages = ExAllocatePoolWithTag(NonPagedPoolNx, Device->MessageCount * sizeof(*Device->Messages), TAG_HV_PCI);
    Device->Pending = ExAllocatePoolWithTag(NonPagedPoolNx, Device->MessageCount / 8, TAG_HV_PCI);
    if (Device->Messages == NULL || Device->Pending == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Device->Messages, Device->MessageCount * sizeof(*Device->Messages));
    RtlZeroMemory((PVOID)Device->Pending, Device->MessageCount / 8);

    Status = Device->Proxy.Connect(Device->Proxy.Context, HvpPciMessage, Device, &Info);
    if (!NT_SUCCESS(Status))
    {
        Device->MessageCount = 0;
        /* A device without messages is still of use, as a plain display adapter is */
        return Status == STATUS_NOT_SUPPORTED ? STATUS_SUCCESS : Status;
    }
    Device->Connected = TRUE;
    for (Index = 0; Index < Info->MessageCount; Index++)
    {
        Device->Messages[Index].Address = Info->MessageInfo[Index].MessageAddress.QuadPart;
        Device->Messages[Index].Data = Info->MessageInfo[Index].MessageData;
    }
    Device->MessageCount = Info->MessageCount;
    return STATUS_SUCCESS;
}

static
VOID
HvpPciRemoveViews(
    _In_ PHV_PCI_DEVICE Device)
{
    KAPC_STATE ApcState;
    BOOLEAN Attach = PsGetCurrentProcess() != Device->vm->Process;

    if (Device->ViewCount == 0)
        return;
    if (Attach)
        KeStackAttachProcess(&Device->vm->Process->Pcb, &ApcState);
    while (Device->ViewCount != 0)
    {
        PHV_PCI_VIEW View = &Device->Views[--Device->ViewCount];
        SIZE_T Size = 0;

        if (View->Size >= HV_PCI_RESERVED_VIEW_SIZE)
            ZwFreeVirtualMemory(NtCurrentProcess(), &View->Address, &Size, MEM_RELEASE);
        else
            ZwUnmapViewOfSection(NtCurrentProcess(), View->Address);
    }
    if (Attach)
        KeUnstackDetachProcess(&ApcState);
}

static
NTSTATUS
HvpPciCallProxy(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Code,
    _Out_opt_ PHV_PCI_PROXY Proxy)
{
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(Code,
                                        DeviceObject,
                                        NULL,
                                        0,
                                        Proxy,
                                        Proxy != NULL ? sizeof(*Proxy) : 0,
                                        TRUE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->FileObject = FileObject;
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
BOOLEAN
HvpPciIsProxy(
    _In_ PFILE_OBJECT FileObject)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(HV_PCI_DRIVER_NAME);
    PDEVICE_OBJECT DeviceObject = IoGetRelatedDeviceObject(FileObject);

    return RtlEqualUnicodeString(&DeviceObject->DriverObject->DriverName, &Name, TRUE);
}

static
VOID
HvpPciDestroy(
    _In_ PHV_PCI_DEVICE Device)
{
    struct vm *vm = Device->vm;

    PAGED_CODE();

    HvpPciSetBusMaster(Device, FALSE);
    HvpPciRemoveViews(Device);
    if (Device->Attached)
        HvpPciReset(Device);
    if (Device->Connected)
    {
        Device->Proxy.Disconnect(Device->Proxy.Context);
        KeRemoveQueueDpc(&Device->MessageDpc);
        KeFlushQueuedDpcs();
    }
    if (Device->Attached)
        vm->Iommu.V2.DetachDeviceEx(Device->DmaDevice);
    if (Device->DmaDevice != NULL)
        vm->Iommu.V2.DeleteDevice(Device->DmaDevice);
    if (Device->Window != NULL)
        MmUnmapIoSpace(Device->Window, PAGE_SIZE);
    HvpPciCallProxy(Device->FileObject, IOCTL_INTERNAL_HV_PCI_RELEASE, NULL);
    ObDereferenceObject(Device->FileObject);
    if (Device->Pending != NULL)
        ExFreePoolWithTag((PVOID)Device->Pending, TAG_HV_PCI);
    if (Device->Messages != NULL)
        ExFreePoolWithTag(Device->Messages, TAG_HV_PCI);
    if (Device->ConfigMask != NULL)
        ExFreePoolWithTag(Device->ConfigMask, TAG_HV_PCI);
    ExFreePoolWithTag(Device, TAG_HV_PCI);
}

static
PHV_PCI_DEVICE
HvpPciFind(
    _In_ struct vm *vm,
    _In_ ULONG64 Id)
{
    PHV_PCI_DEVICE Device;
    PLIST_ENTRY Entry;

    for (Entry = vm->PciDevices.Flink; Entry != &vm->PciDevices; Entry = Entry->Flink)
    {
        Device = CONTAINING_RECORD(Entry, HV_PCI_DEVICE, Link);
        if (Device->Id == Id)
            return Device;
    }
    return NULL;
}

/*
 * Without interrupt remapping a device can write any interrupt message it likes, and with it disturb this system.
 * The administrator has to accept that.
 */
static
BOOLEAN
HvpPciInterruptsAreSafe(VOID)
{
    if (IopIommuRemapsInterrupts())
        return TRUE;
    if (HvpReadSetting(L"AllowUnsafeInterrupts") != 0)
        return TRUE;
    DPRINT1("Hypervisor: no interrupt remapping; AllowUnsafeInterrupts has to be set to assign devices\n");
    return FALSE;
}

static
NTSTATUS
HvpPciSetUp(
    _In_ struct vm *vm,
    _In_ PHV_PCI_DEVICE Device)
{
    NTSTATUS Status;

    Status = HvpPciReadCapabilities(Device);
    if (!NT_SUCCESS(Status))
        return Status;

    /* FIXME: devices that share a bridge without access control can still reach each other */
    Status = HvpAttachGuestMemory(vm);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = vm->Iommu.V2.CreateDevice(Device->Proxy.PhysicalDeviceObject, NULL, &Device->DmaDevice);
    if (!NT_SUCCESS(Status))
    {
        Device->DmaDevice = NULL;
        return Status;
    }
    Status = HvpPciTakeScreen(Device);
    if (!NT_SUCCESS(Status))
        return Status;
    HvpPciReset(Device);
    Status = vm->Iommu.V2.AttachDeviceEx(vm->DmaDomain, Device->DmaDevice);
    if (!NT_SUCCESS(Status))
        return Status;
    Device->Attached = TRUE;
    return HvpPciConnectMessages(Device);
}

static
NTSTATUS
HvpPciCreate(
    _In_ struct vm *vm,
    _In_ const HV_PCI_REQUEST *Request)
{
    PFILE_OBJECT FileObject;
    PHV_PCI_DEVICE Device;
    NTSTATUS Status;

    if (HvpPciFind(vm, Request->DeviceId) != NULL)
        return STATUS_OBJECT_NAME_COLLISION;
    if (!vm->LocalApic)
        return STATUS_INVALID_DEVICE_STATE;
    if (!HvpPciInterruptsAreSafe())
        return STATUS_NOT_SUPPORTED;

    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Request->Create.Resource,
                                       FILE_READ_DATA | FILE_WRITE_DATA,
                                       IoFileObjectType,
                                       UserMode,
                                       (PVOID *)&FileObject,
                                       NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!HvpPciIsProxy(FileObject))
    {
        ObDereferenceObject(FileObject);
        return STATUS_OBJECT_TYPE_MISMATCH;
    }

    Device = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Device), TAG_HV_PCI);
    if (Device == NULL)
    {
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Device, sizeof(*Device));
    Device->vm = vm;
    Device->Id = Request->DeviceId;
    Device->FileObject = FileObject;
    ExInitializePushLock(&Device->AccessLock);
    KeInitializeSpinLock(&Device->MessageLock);
    KeInitializeDpc(&Device->MessageDpc, HvpPciMessageDpc, Device);

    Status = HvpPciCallProxy(FileObject, IOCTL_INTERNAL_HV_PCI_CLAIM, &Device->Proxy);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(FileObject);
        ExFreePoolWithTag(Device, TAG_HV_PCI);
        return Status;
    }
    ASSERT(Device->Proxy.Size == sizeof(Device->Proxy));

    Status = HvpPciSetUp(vm, Device);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Hypervisor: device %I64x cannot be assigned, status 0x%08lx\n", Device->Id, Status);
        HvpPciDestroy(Device);
        return Status;
    }
    InsertTailList(&vm->PciDevices, &Device->Link);
    DPRINT1("Hypervisor: device %I64x assigned, %lu message(s)\n", Device->Id, Device->MessageCount);
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpPciAddView(
    _In_ PHV_PCI_DEVICE Device,
    _In_ HANDLE Section,
    _In_ ULONG Bar,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Size)
{
    PHV_PCI_VIEW View = &Device->Views[Device->ViewCount];
    LARGE_INTEGER SectionOffset;
    PVOID Address = NULL;
    SIZE_T ViewSize = (SIZE_T)Size;
    NTSTATUS Status;

    if (Size == 0)
        return STATUS_SUCCESS;
    if (Device->ViewCount == HV_PCI_MAXIMUM_VIEWS)
        return STATUS_INSUFFICIENT_RESOURCES;
    SectionOffset.QuadPart = Device->Proxy.Bars[Bar].Address + Offset;
    /*
     * FIXME: the process cannot touch a view this large. The guest reaches the memory without it, but page tables
     * for all of it would cost megabytes.
     */
    if (Size >= HV_PCI_RESERVED_VIEW_SIZE)
        Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Address, 0, &ViewSize, MEM_RESERVE, PAGE_NOACCESS);
    else
        Status = ZwMapViewOfSection(Section,
                                    NtCurrentProcess(),
                                    &Address,
                                    0,
                                    ViewSize,
                                    &SectionOffset,
                                    &ViewSize,
                                    ViewUnmap,
                                    0,
                                    PAGE_READWRITE | PAGE_NOCACHE);
    if (!NT_SUCCESS(Status))
        return Status;
    View->Address = Address;
    View->Physical = Device->Proxy.Bars[Bar].Address + Offset;
    View->Offset = Offset;
    View->Size = Size;
    View->Bar = Bar;
    Device->ViewCount++;
    return STATUS_SUCCESS;
}

/* Maps what the guest may use directly: the memory behind the base addresses without the pages of the interrupt table */
static
NTSTATUS
HvpPciMapViews(
    _In_ PHV_PCI_DEVICE Device)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\PhysicalMemory");
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    HANDLE Section;
    ULONG Bar;

    if (Device->ViewCount != 0)
        return STATUS_SUCCESS;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenSection(&Section, SECTION_MAP_READ | SECTION_MAP_WRITE, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Bar = 0; NT_SUCCESS(Status) && Bar < HV_PCI_BARS; Bar++)
    {
        PHV_PCI_BAR Entry = &Device->Proxy.Bars[Bar];
        ULONG64 Start, End;

        if ((Entry->Flags & HV_PCI_BAR_IO) != 0 || Entry->Length < PAGE_SIZE || BYTE_OFFSET(Entry->Address) != 0)
            continue;
        if (Device->MsixOffset != 0 && Device->MsixBar == Bar)
        {
            Start = min((ULONG64)Device->MsixTable & ~(ULONG64)(PAGE_SIZE - 1), Entry->Length);
            End = min(ROUND_TO_PAGES((ULONG64)Device->MsixTable + Device->MsixTableSize), Entry->Length);
            Status = HvpPciAddView(Device, Section, Bar, 0, Start);
            if (NT_SUCCESS(Status))
                Status = HvpPciAddView(Device, Section, Bar, End, Entry->Length - End);
        }
        else
        {
            Status = HvpPciAddView(Device, Section, Bar, 0, Entry->Length);
        }
    }
    ZwClose(Section);
    if (!NT_SUCCESS(Status))
        HvpPciRemoveViews(Device);
    return Status;
}

/* Says which device memory is behind an address that HvpPciMapViews handed out; the caller holds the device lock */
BOOLEAN
HvpPciTranslateView(
    struct vm *vm,
    ULONG_PTR Address,
    ULONG64 Size,
    ULONG64 *Physical)
{
    PHV_PCI_DEVICE Device;
    PLIST_ENTRY Entry;
    ULONG Index;

    for (Entry = vm->PciDevices.Flink; Entry != &vm->PciDevices; Entry = Entry->Flink)
    {
        Device = CONTAINING_RECORD(Entry, HV_PCI_DEVICE, Link);
        for (Index = 0; Index < Device->ViewCount; Index++)
        {
            PHV_PCI_VIEW View = &Device->Views[Index];
            ULONG_PTR Offset = Address - (ULONG_PTR)View->Address;

            if (Address >= (ULONG_PTR)View->Address && Offset < View->Size && Size <= View->Size - Offset)
            {
                *Physical = View->Physical + Offset;
                return TRUE;
            }
        }
    }
    return FALSE;
}

static
NTSTATUS
HvpPciMapMessage(
    _In_ PHV_PCI_DEVICE Device,
    _In_ PHV_PCI_REQUEST Request,
    _In_ BOOLEAN Retarget)
{
    ULONG First = Request->Interrupt.Index, Count = Request->Interrupt.Count, Index;
    PHV_PCI_MESSAGE Message;
    cpuset_t Targets;
    KIRQL OldIrql;

    if (Retarget)
    {
        for (First = 0; First < Device->MessageCount; First++)
        {
            Message = &Device->Messages[First];
            if (Message->Mapped && Message->Address == Request->Interrupt.Address && Message->Data == Request->Interrupt.Data)
                break;
        }
        Count = 1;
    }
    if (First >= Device->MessageCount || Count == 0 || Count > Device->MessageCount - First)
        return STATUS_INVALID_PARAMETER;
    if (Request->Interrupt.Vector < 16 || Request->Interrupt.Vector + Count > 0x100 || Request->Interrupt.Processors == 0)
        return STATUS_INVALID_PARAMETER;

    CPU_ZERO(&Targets);
    for (Index = 0; Index < HV_MAXIMUM_VPS; Index++)
    {
        if ((Request->Interrupt.Processors & (1ULL << Index)) == 0)
            continue;
        if (Device->vm->vcpu[Index] == NULL)
            return STATUS_INVALID_PARAMETER;
        CPU_SET(Index, &Targets);
    }

    KeAcquireSpinLock(&Device->MessageLock, &OldIrql);
    for (Index = 0; Index < Count; Index++)
    {
        Message = &Device->Messages[First + Index];
        Message->Vector = (UCHAR)(Request->Interrupt.Vector + Index);
        Message->Multicast = (Request->Interrupt.Flags & WHvVpciInterruptTargetFlagMulticast) != 0;
        Message->Targets = Targets;
        Message->Mapped = TRUE;
        Message->Used = TRUE;
        if (!Message->Multicast)
            WriteRelease(&Message->Direct, HV_PCI_DIRECT_TARGET(CPU_FFS(&Targets) - 1, Message->Vector));
        else
            WriteRelease(&Message->Direct, 0);
        if (Message->Missed)
        {
            Message->Missed = FALSE;
            HvpPciDeliver(Device->vm, Message);
        }
    }
    KeReleaseSpinLock(&Device->MessageLock, OldIrql);
    Request->Interrupt.Address = Device->Messages[First].Address;
    Request->Interrupt.Data = Device->Messages[First].Data;
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpPciUnmapMessage(
    _In_ PHV_PCI_DEVICE Device,
    _In_ const HV_PCI_REQUEST *Request)
{
    KIRQL OldIrql;

    if (Request->Interrupt.Index >= Device->MessageCount)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&Device->MessageLock, &OldIrql);
    WriteRelease(&Device->Messages[Request->Interrupt.Index].Direct, 0);
    Device->Messages[Request->Interrupt.Index].Mapped = FALSE;
    KeReleaseSpinLock(&Device->MessageLock, OldIrql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
HvpPciRaiseMessage(
    _In_ PHV_PCI_DEVICE Device,
    _In_ const HV_PCI_REQUEST *Request)
{
    NTSTATUS Status = STATUS_NOT_FOUND;
    KIRQL OldIrql;
    ULONG Index;

    KeAcquireSpinLock(&Device->MessageLock, &OldIrql);
    for (Index = 0; Index < Device->MessageCount; Index++)
    {
        PHV_PCI_MESSAGE Message = &Device->Messages[Index];

        if (Message->Mapped && Message->Address == Request->Interrupt.Address && Message->Data == Request->Interrupt.Data)
        {
            HvpPciDeliver(Device->vm, Message);
            Status = STATUS_SUCCESS;
            break;
        }
    }
    KeReleaseSpinLock(&Device->MessageLock, OldIrql);
    return Status;
}

static
NTSTATUS
HvpPciAccess(
    _In_ PHV_PCI_DEVICE Device,
    _Inout_ PHV_PCI_REQUEST Request,
    _In_ BOOLEAN Write)
{
    ULONG Length = Request->Register.Length;
    ULONG64 Offset = Request->Register.Offset;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Length == 0 || Length > sizeof(ULONG64) || (Length & (Length - 1)) != 0)
        return STATUS_INVALID_PARAMETER;
    if (!Write)
        Request->Register.Data = 0;

    ExAcquirePushLockExclusive(&Device->AccessLock);
    if (Request->Register.Location == WHvVpciConfigSpace)
    {
        if (Length > sizeof(ULONG) || Offset >= HV_CONFIG_SIZE || (Offset & (Length - 1)) != 0)
            Status = STATUS_INVALID_PARAMETER;
        else if (!Write)
            HvpPciReadConfig(Device, (ULONG)Offset, &Request->Register.Data, Length);
        else if (Device->ExpressOffset != 0 && Length >= 2 &&
                 Offset == Device->ExpressOffset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl) &&
                 (Request->Register.Data & 0x8000) != 0)
            HvpPciReset(Device);
        else
            HvpPciGuestWritesConfig(Device, (ULONG)Offset, Length, Request->Register.Data);
    }
    else if ((ULONG)Request->Register.Location < HV_PCI_BARS)
    {
        Status = HvpPciAccessBar(Device, Request->Register.Location, Offset, Length, &Request->Register.Data, Write);
    }
    else
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    ExReleasePushLockExclusive(&Device->AccessLock);
    return Status;
}

static
NTSTATUS
HvpPciQueryProperty(
    _In_ PHV_PCI_DEVICE Device,
    _Inout_ PHV_PCI_REQUEST Request)
{
    ULONG Bar;

    RtlZeroMemory(&Request->Property.Value, sizeof(Request->Property.Value));
    switch (Request->Property.Code)
    {
        case WHvVpciDevicePropertyCodeHardwareIDs:
        {
            WHV_VPCI_HARDWARE_IDS *Ids = &Request->Property.Value.Ids;

            Ids->VendorID = HvpPciReadConfig16(Device, 0x00);
            Ids->DeviceID = HvpPciReadConfig16(Device, 0x02);
            Ids->RevisionID = (UINT8)HvpPciReadConfig16(Device, 0x08);
            Ids->ProgIf = (UINT8)(HvpPciReadConfig16(Device, 0x08) >> 8);
            Ids->SubClass = (UINT8)HvpPciReadConfig16(Device, 0x0A);
            Ids->BaseClass = (UINT8)(HvpPciReadConfig16(Device, 0x0A) >> 8);
            Ids->SubVendorID = HvpPciReadConfig16(Device, 0x2C);
            Ids->SubSystemID = HvpPciReadConfig16(Device, 0x2E);
            return STATUS_SUCCESS;
        }

        case WHvVpciDevicePropertyCodeProbedBARs:
            for (Bar = 0; Bar < HV_PCI_BARS; Bar++)
            {
                PHV_PCI_BAR Entry = &Device->Proxy.Bars[Bar];
                ULONG64 Size = ~(Entry->Length - 1);

                if (Entry->Length == 0)
                    continue;
                Request->Property.Value.Bars.Value[Bar] = (UINT32)Size;
                if (Entry->Flags & HV_PCI_BAR_IO)
                    Request->Property.Value.Bars.Value[Bar] |= PCI_ADDRESS_IO_SPACE;
                if (Entry->Flags & HV_PCI_BAR_PREFETCHABLE)
                    Request->Property.Value.Bars.Value[Bar] |= PCI_ADDRESS_MEMORY_PREFETCHABLE;
                if (Entry->Flags & HV_PCI_BAR_64BIT)
                {
                    Request->Property.Value.Bars.Value[Bar] |= PCI_TYPE_64BIT;
                    Request->Property.Value.Bars.Value[++Bar] = (UINT32)(Size >> 32);
                }
            }
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
HvpPciControl(
    struct vm *vm,
    ULONG ControlCode,
    HV_PCI_REQUEST *Request)
{
    BOOLEAN Exclusive = ControlCode == IOCTL_HV_PCI_CREATE || ControlCode == IOCTL_HV_PCI_DELETE ||
                        ControlCode == IOCTL_HV_PCI_MAP_VIEWS || ControlCode == IOCTL_HV_PCI_UNMAP_VIEWS;
    PHV_PCI_DEVICE Device = NULL;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    if (PsGetCurrentProcess() != vm->Process)
        return STATUS_ACCESS_DENIED;

    KeEnterCriticalRegion();
    if (Exclusive)
        ExAcquirePushLockExclusive(&vm->PciLock);
    else
        ExAcquirePushLockShared(&vm->PciLock);

    if (ControlCode != IOCTL_HV_PCI_CREATE)
        Device = HvpPciFind(vm, Request->DeviceId);
    if (Device == NULL && ControlCode != IOCTL_HV_PCI_CREATE)
    {
        Status = STATUS_NOT_FOUND;
    }
    else switch (ControlCode)
    {
        case IOCTL_HV_PCI_CREATE:
            Status = HvpPciCreate(vm, Request);
            break;

        case IOCTL_HV_PCI_DELETE:
            RemoveEntryList(&Device->Link);
            HvpUnmapDeviceRanges(vm, Device->Proxy.Bars, HV_PCI_BARS);
            HvpPciDestroy(Device);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_HV_PCI_QUERY:
            Status = HvpPciQueryProperty(Device, Request);
            break;

        case IOCTL_HV_PCI_MAP_VIEWS:
            Status = HvpPciMapViews(Device);
            if (!NT_SUCCESS(Status))
                break;
            Request->Views.Count = Device->ViewCount;
            for (Index = 0; Index < Device->ViewCount; Index++)
            {
                Request->Views.Mapping[Index].Location = Device->Views[Index].Bar;
                Request->Views.Mapping[Index].Flags = WHvVpciMmioRangeFlagReadAccess | WHvVpciMmioRangeFlagWriteAccess;
                Request->Views.Mapping[Index].SizeInBytes = Device->Views[Index].Size;
                Request->Views.Mapping[Index].OffsetInBytes = Device->Views[Index].Offset;
                Request->Views.Mapping[Index].VirtualAddress = Device->Views[Index].Address;
            }
            break;

        case IOCTL_HV_PCI_UNMAP_VIEWS:
            HvpUnmapDeviceRanges(vm, Device->Proxy.Bars, HV_PCI_BARS);
            HvpPciRemoveViews(Device);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_HV_PCI_READ:
            Status = HvpPciAccess(Device, Request, FALSE);
            break;

        case IOCTL_HV_PCI_WRITE:
            Status = HvpPciAccess(Device, Request, TRUE);
            break;

        case IOCTL_HV_PCI_MAP_INTERRUPT:
            Status = HvpPciMapMessage(Device, Request, FALSE);
            break;

        case IOCTL_HV_PCI_RETARGET_INTERRUPT:
            Status = HvpPciMapMessage(Device, Request, TRUE);
            break;

        case IOCTL_HV_PCI_UNMAP_INTERRUPT:
            Status = HvpPciUnmapMessage(Device, Request);
            break;

        case IOCTL_HV_PCI_RAISE_INTERRUPT:
            Status = HvpPciRaiseMessage(Device, Request);
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

    if (Exclusive)
        ExReleasePushLockExclusive(&vm->PciLock);
    else
        ExReleasePushLockShared(&vm->PciLock);
    KeLeaveCriticalRegion();
    return Status;
}

void
HvpPciDeleteAll(
    struct vm *vm)
{
    PAGED_CODE();

    while (vm->PciDevices.Flink != NULL && !IsListEmpty(&vm->PciDevices))
        HvpPciDestroy(CONTAINING_RECORD(RemoveHeadList(&vm->PciDevices), HV_PCI_DEVICE, Link));
}
