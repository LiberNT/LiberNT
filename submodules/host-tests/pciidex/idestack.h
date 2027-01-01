/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A PCI bus, an IDE controller with a drive on each channel, and the kernel around the whole IDE bus driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "pciidex.h"
#include <acpiioct.h>
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

NTSTATUS NTAPI PciIdeXInitialize(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath,
                                 PCONTROLLER_PROPERTIES HwGetControllerProperties, ULONG ExtensionSize);

/* A case runs in a process of its own, so that it starts with a new controller and can fail alone */
#define RUN_CASE(Case) RunCase(#Case, Case)
#define TEST_CHANNELS 3

static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Pipe[2], Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }

    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: check failed: ended early, status %#x\n", Name, Status);
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

/* The drives: a command ends at once and raises the interrupt, unless the device control register holds it back */
#define TEST_BUS_MASTER 0xC040
#define TEST_NATIVE     0xD000

typedef struct
{
    USHORT Command, Control;
    UCHAR Registers[8];
    UCHAR DeviceControl, DmaCommand, DmaStatus;
    BOOLEAN Pending;
    ULONG Commands;
} TEST_DRIVE;

static TEST_DRIVE Drives[TEST_CHANNELS] = { { 0x1F0, 0x3F6 }, { 0x170, 0x376 } };
static USHORT LastStray;

static UCHAR *DriveRegister(USHORT Port, TEST_DRIVE **Owner, USHORT *Offset)
{
    ULONG i;

    for (i = 0; i < TEST_CHANNELS; i++)
    {
        TEST_DRIVE *Drive = &Drives[i];

        *Owner = Drive;
        if (Drive->Command && Port >= Drive->Command && Port < Drive->Command + 8)
        {
            *Offset = Port - Drive->Command;
            return &Drive->Registers[*Offset];
        }
        *Offset = 0x100 + Port;
        if (Port == Drive->Control)
            return &Drive->DeviceControl;
        if (Port == TEST_BUS_MASTER + i * 8)
            return &Drive->DmaCommand;
        if (Port == TEST_BUS_MASTER + i * 8 + 2)
            return &Drive->DmaStatus;
    }
    if (Port != LastStray)
        HOST_CHECK_MSG(FALSE, "port 0x%x belongs to nobody", Port);
    LastStray = Port;
    return NULL;
}

UCHAR __inbyte(USHORT Port)
{
    TEST_DRIVE *Drive;
    USHORT Offset;
    UCHAR *Register = DriveRegister(Port, &Drive, &Offset);

    if (!Register)
        return 0;
    if (Register == &Drive->DeviceControl)
        return Drive->Registers[7];
    return *Register;
}

VOID __outbyte(USHORT Port, UCHAR Data)
{
    TEST_DRIVE *Drive;
    USHORT Offset;
    UCHAR *Register = DriveRegister(Port, &Drive, &Offset);

    if (!Register)
        return;
    if (Register == &Drive->DmaStatus)
        Data = (*Register & ~Data & 6) | (*Register & 0x81) | (Data & 0x60);
    if (Offset != 7)
    {
        *Register = Data;
        return;
    }
    Drive->Commands++;
    if (!(Drive->DeviceControl & IDE_DC_DISABLE_INTERRUPTS))
    {
        Drive->Pending = TRUE;
        Drive->DmaStatus |= PCIIDE_DMA_STATUS_INTERRUPT;
    }
}

VOID __outdword(USHORT Port, ULONG Data)
{
    HOST_CHECK_MSG(Port == TEST_BUS_MASTER + 4 || Port == TEST_BUS_MASTER + 12, "port 0x%x takes no descriptor table", Port);
}

/* What the driver holds */
static struct
{
    LONG Adapters, CommonBuffers, Interrupts, Mappings, SyncObjects, BusReferences;
} Held;
static struct
{
    BOOLEAN Adapter, CommonBuffer, Interrupt, Mapping, SyncObject;
} Refuse;

typedef struct
{
    UCHAR Signature;
    PKSERVICE_ROUTINE Routine;
    PVOID Context;
    ULONG Vector;
    KINTERRUPT_MODE Mode;
    BOOLEAN Share;
} TEST_INTERRUPT;

NTSTATUS NTAPI IoConnectInterrupt(PKINTERRUPT *InterruptObject, PKSERVICE_ROUTINE ServiceRoutine, PVOID ServiceContext,
                                  PKSPIN_LOCK SpinLock, ULONG Vector, KIRQL Irql, KIRQL SynchronizeIrql,
                                  KINTERRUPT_MODE InterruptMode, BOOLEAN ShareVector, KAFFINITY ProcessorEnableMask,
                                  BOOLEAN FloatingSave)
{
    TEST_INTERRUPT *Interrupt;

    *InterruptObject = NULL;
    if (Refuse.Interrupt)
        return STATUS_INVALID_PARAMETER;
    Interrupt = calloc(1, 4096);
    Interrupt->Signature = 'I';
    Interrupt->Routine = ServiceRoutine;
    Interrupt->Context = ServiceContext;
    Interrupt->Vector = Vector;
    Interrupt->Mode = InterruptMode;
    Interrupt->Share = ShareVector;
    *InterruptObject = (PKINTERRUPT)Interrupt;
    Held.Interrupts++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoDisconnectInterrupt(PKINTERRUPT InterruptObject)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && ((TEST_INTERRUPT *)InterruptObject)->Signature == 'I');
    Held.Interrupts--;
    free(InterruptObject);
}

KIRQL NTAPI KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt)
{
    HOST_CHECK(((TEST_INTERRUPT *)Interrupt)->Signature == 'I');
    return KfRaiseIrql(HIGH_LEVEL);
}

VOID NTAPI KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql)
{
    HOST_CHECK(((TEST_INTERRUPT *)Interrupt)->Signature == 'I');
    KeLowerIrql(OldIrql);
}

static ULONG AdapterPages = 33;
static ULONG CommonBufferLength;

static VOID NTAPI PutAdapter(PDMA_ADAPTER DmaAdapter)
{
    HOST_CHECK(!Held.CommonBuffers || Held.CommonBuffers < Held.Adapters);
    Held.Adapters--;
    free(DmaAdapter);
}

static PVOID NTAPI AllocateBuffer(PDMA_ADAPTER DmaAdapter, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress, BOOLEAN Cached)
{
    PULONG Buffer;

    HOST_CHECK(DmaAdapter->Version == 1);
    if (Refuse.CommonBuffer)
        return NULL;
    Buffer = malloc(Length);
    CommonBufferLength = Length;
    LogicalAddress->QuadPart = 0x100000;
    Held.CommonBuffers++;
    return Buffer;
}

static VOID NTAPI FreeBuffer(PDMA_ADAPTER DmaAdapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress,
                             BOOLEAN Cached)
{
    HOST_CHECK(DmaAdapter->Version == 1 && LogicalAddress.QuadPart == 0x100000);
    HOST_CHECK_MSG(Length == CommonBufferLength, "0x%x bytes given back, 0x%x taken", (unsigned)Length,
                   (unsigned)CommonBufferLength);
    Held.CommonBuffers--;
    free(VirtualAddress);
}

PDMA_ADAPTER NTAPI IoGetDmaAdapter(PDEVICE_OBJECT PhysicalDeviceObject, PDEVICE_DESCRIPTION DeviceDescription,
                                   PULONG NumberOfMapRegisters)
{
    static DMA_OPERATIONS Operations = { .Size = sizeof(DMA_OPERATIONS), .PutDmaAdapter = PutAdapter,
                                         .AllocateCommonBuffer = AllocateBuffer, .FreeCommonBuffer = FreeBuffer };
    PDMA_ADAPTER Adapter;

    HOST_CHECK(DeviceDescription->Master && DeviceDescription->ScatterGather && DeviceDescription->Dma32BitAddresses);
    HOST_CHECK(DeviceDescription->MaximumLength == ATA_MAX_TRANSFER_LENGTH);
    if (Refuse.Adapter)
        return NULL;
    Adapter = calloc(1, sizeof(*Adapter));
    Adapter->Version = 1;
    Adapter->Size = sizeof(*Adapter);
    Adapter->DmaOperations = &Operations;
    *NumberOfMapRegisters = AdapterPages;
    Held.Adapters++;
    return Adapter;
}

static UCHAR MappedMemory[PCI_TYPE0_ADDRESSES][256];
static ULONG MapCalls;

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    MapCalls++;
    if (Refuse.Mapping)
        return NULL;
    Held.Mappings++;
    HOST_CHECK(PhysicalAddress.QuadPart >= 0xFE000000 && NumberOfBytes <= 256);
    return MappedMemory[(PhysicalAddress.QuadPart >> 12) & 7];
}

VOID NTAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
    HOST_CHECK_MSG((PUCHAR)BaseAddress >= MappedMemory[0] && (PUCHAR)BaseAddress < MappedMemory[PCI_TYPE0_ADDRESSES],
                   "%p was unmapped, which was never mapped", BaseAddress);
    Held.Mappings--;
}

PCONTROLLER_OBJECT NTAPI IoCreateController(ULONG Size)
{
    if (Refuse.SyncObject)
        return NULL;
    Held.SyncObjects++;
    return calloc(1, sizeof(CONTROLLER_OBJECT));
}

VOID NTAPI IoDeleteController(PCONTROLLER_OBJECT ControllerObject)
{
    Held.SyncObjects--;
    free(ControllerObject);
}

static CONFIGURATION_INFORMATION Configuration;

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

static ULONG Translators;

static NTSTATUS NTAPI GetTranslator(INTERFACE_TYPE ParentInterfaceType, ULONG ParentBusNumber,
                                    INTERFACE_TYPE BridgeInterfaceType, USHORT Size, USHORT Version,
                                    PTRANSLATOR_INTERFACE Translator, PULONG BridgeBusNumber)
{
    HOST_CHECK(ParentInterfaceType == PCIBus && !ParentBusNumber && BridgeInterfaceType == InterfaceTypeUndefined);
    HOST_CHECK(Size == sizeof(TRANSLATOR_INTERFACE) && Version == 7);
    Translators++;
    return STATUS_SUCCESS;
}

#undef HalGetInterruptTranslator
static HAL_DISPATCH HalTable = { .HalGetInterruptTranslator = GetTranslator };
PHAL_DISPATCH HalDispatchTable = &HalTable;

ULONG NTAPI HalGetBusDataByOffset(BUS_DATA_TYPE BusDataType, ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset,
                                  ULONG Length)
{
    return 0;
}

ULONG InitSafeBootMode;

NTSTATUS NTAPI ZwCreateDirectoryObject(PHANDLE DirectoryHandle, ACCESS_MASK DesiredAccess,
                                       POBJECT_ATTRIBUTES ObjectAttributes)
{
    return STATUS_OBJECT_NAME_COLLISION;
}

static PVOID DriverContext;

NTSTATUS NTAPI IoAllocateDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress, ULONG Size,
                                               PVOID *DriverObjectExtension)
{
    *DriverObjectExtension = DriverContext = calloc(1, Size);
    return STATUS_SUCCESS;
}

PVOID NTAPI IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress)
{
    return DriverContext;
}

/* The I/O manager frees a request that it has built */
static NTSTATUS NTAPI EndBuiltRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    *Irp->UserIosb = Irp->IoStatus;
    KeSetEvent(Irp->UserEvent, IO_NO_INCREMENT, FALSE);
    IoFreeIrp(Irp);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)MajorFunction;
    IoSetCompletionRoutine(Irp, EndBuiltRequest, NULL, TRUE, TRUE, TRUE);
    return Irp;
}

static NTSTATUS NTAPI KeepIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    return STATUS_MORE_PROCESSING_REQUIRED;
}

BOOLEAN NTAPI IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, KeepIrp, NULL, TRUE, TRUE, TRUE);
    IoCallDriver(DeviceObject, Irp);
    return TRUE;
}

static ULONG StateChanges;

VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT PhysicalDeviceObject)
{
    StateChanges++;
}

/* Only the holder of a remove lock may give it back and wait for the others */
VOID NTAPI IoReleaseRemoveLockAndWaitEx(PIO_REMOVE_LOCK RemoveLock, PVOID Tag, ULONG RemlockSize)
{
    BOOLEAN IsHeld = RemoveLock->Common.IoCount == 2;

    HOST_CHECK_MSG(IsHeld, "a remove lock with %d holders is given back", (int)RemoveLock->Common.IoCount - 1);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RemoveLock->Common.Removed = TRUE;
    RemoveLock->Common.IoCount = 0;
}

/* The PCI bus */
static union
{
    PCI_COMMON_HEADER Header;
    UCHAR Bytes[256];
} Config;

static DRIVER_OBJECT Bus, Driver;
static DRIVER_EXTENSION Extension;
static DEVICE_OBJECT Pdo;
static ULONG BusRequests[32];
static NTSTATUS BusStartStatus, BusUsageStatus;

static ULONG NTAPI ReadConfig(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    RtlCopyMemory(Buffer, &Config.Bytes[Offset], Length);
    return Length;
}

static ULONG NTAPI WriteConfig(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    RtlCopyMemory(&Config.Bytes[Offset], Buffer, Length);
    return Length;
}

static VOID NTAPI ReferenceBus(PVOID Context)
{
    Held.BusReferences++;
}

static VOID NTAPI DereferenceBus(PVOID Context)
{
    Held.BusReferences--;
}

static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    BusRequests[Stack->MinorFunction]++;
    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = BusStartStatus;
            break;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            HOST_CHECK_MSG(Status == STATUS_SUCCESS, "request %u reached the bus with status 0x%x", Stack->MinorFunction,
                           (unsigned)Status);
            break;

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            Status = BusUsageStatus;
            break;

        case IRP_MN_QUERY_CAPABILITIES:
            Stack->Parameters.DeviceCapabilities.Capabilities->Address = 0x00010001;
            Stack->Parameters.DeviceCapabilities.Capabilities->UniqueID = TRUE;
            Stack->Parameters.DeviceCapabilities.Capabilities->DeviceState[PowerSystemSleeping3] = PowerDeviceD3;
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_INTERFACE:
            if (IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_BUS_INTERFACE_STANDARD))
            {
                PBUS_INTERFACE_STANDARD Interface = (PBUS_INTERFACE_STANDARD)Stack->Parameters.QueryInterface.Interface;

                Interface->Context = &Config;
                Interface->InterfaceReference = ReferenceBus;
                Interface->InterfaceDereference = DereferenceBus;
                Interface->GetBusData = ReadConfig;
                Interface->SetBusData = WriteConfig;
                ReferenceBus(&Config);
                Status = STATUS_SUCCESS;
            }
            break;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* The ACPI methods of a channel, which the filter above the channel device evaluates */
static BOOLEAN HasTimingMethods, RefuseTiming;
static IDE_ACPI_TIMING_MODE_BLOCK Timing;
static ULONG GetTimingCalls, SetTimingCalls;

static NTSTATUS NTAPI AcpiControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PACPI_EVAL_INPUT_BUFFER_COMPLEX Input = Irp->AssociatedIrp.SystemBuffer;
    PACPI_EVAL_OUTPUT_BUFFER Output = Irp->AssociatedIrp.SystemBuffer;
    NTSTATUS Status = STATUS_OBJECT_NAME_NOT_FOUND;

    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "an ACPI method is evaluated at IRQL %u", KeGetCurrentIrql());
    Irp->IoStatus.Information = 0;
    if (HasTimingMethods && Input->MethodNameAsUlong == 'MTG_')
    {
        GetTimingCalls++;
        RtlZeroMemory(Output, sizeof(*Output));
        Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
        Output->Count = 1;
        Output->Argument[0].Type = ACPI_METHOD_ARGUMENT_BUFFER;
        Output->Argument[0].DataLength = sizeof(Timing);
        RtlCopyMemory(Output->Argument[0].Data, &Timing, sizeof(Timing));
        Irp->IoStatus.Information = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) +
                                    ACPI_METHOD_ARGUMENT_LENGTH(sizeof(Timing));
        Status = STATUS_SUCCESS;
    }
    else if (HasTimingMethods && Input->MethodNameAsUlong == 'MTS_')
    {
        SetTimingCalls++;
        Status = RefuseTiming ? STATUS_ACPI_INVALID_DATA : STATUS_SUCCESS;
        if (!RefuseTiming)
            RtlCopyMemory(&Timing, Input->Argument[0].Data, sizeof(Timing));
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* Requests, as the PnP manager sends them */
static NTSTATUS SendPnp(PDEVICE_OBJECT DeviceObject, PIO_STACK_LOCATION Request, PULONG_PTR Information)
{
    PDEVICE_OBJECT Top = IoGetAttachedDevice(DeviceObject);
    PIRP Irp = IoAllocateIrp(Top->StackSize, FALSE);
    NTSTATUS Status;

    Request->MajorFunction = IRP_MJ_PNP;
    *IoGetNextIrpStackLocation(Irp) = *Request;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Status = IoCallDriver(Top, Irp);
    HOST_CHECK_MSG(Status == Irp->IoStatus.Status, "request %u returned 0x%x and completed with 0x%x", Request->MinorFunction,
                   (unsigned)Status, (unsigned)Irp->IoStatus.Status);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Information)
        *Information = Irp->IoStatus.Information;
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS SendMinor(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction)
{
    IO_STACK_LOCATION Request = { .MinorFunction = MinorFunction };

    return SendPnp(DeviceObject, &Request, NULL);
}

static NTSTATUS Start(PDEVICE_OBJECT DeviceObject, PCM_RESOURCE_LIST Resources)
{
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_START_DEVICE };

    Request.Parameters.StartDevice.AllocatedResources = Resources;
    Request.Parameters.StartDevice.AllocatedResourcesTranslated = Resources;
    return SendPnp(DeviceObject, &Request, NULL);
}

typedef struct
{
    CM_RESOURCE_LIST List;
    CM_PARTIAL_RESOURCE_DESCRIPTOR More[7];
} TEST_RESOURCES;

static VOID AddResource(TEST_RESOURCES *Resources, UCHAR Type, ULONGLONG Start, ULONG Length)
{
    PCM_PARTIAL_RESOURCE_LIST List = &Resources->List.List[0].PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &List->PartialDescriptors[List->Count++];

    Resources->List.Count = 1;
    Descriptor->Type = Type;
    if (Type == CmResourceTypeInterrupt)
    {
        Descriptor->u.Interrupt.Vector = Descriptor->u.Interrupt.Level = (ULONG)Start;
        Descriptor->u.Interrupt.Affinity = 1;
        Descriptor->Flags = Length ? CM_RESOURCE_INTERRUPT_LATCHED : CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
        Descriptor->ShareDisposition = Length ? CmResourceShareDeviceExclusive : CmResourceShareShared;
        return;
    }
    Descriptor->u.Port.Start.QuadPart = Start;
    Descriptor->u.Port.Length = Length;
}

/* The controllers: one on the legacy addresses, one with address ranges of its own */
static PCM_RESOURCE_LIST LegacyController(USHORT VendorId, USHORT DeviceId)
{
    static TEST_RESOURCES Resources;

    RtlZeroMemory(&Config, sizeof(Config));
    RtlZeroMemory(&Resources, sizeof(Resources));
    Config.Header.VendorID = VendorId;
    Config.Header.DeviceID = DeviceId;
    Config.Header.Command = PCI_ENABLE_IO_SPACE | PCI_ENABLE_BUS_MASTER;
    Config.Header.ProgIf = PCIIDE_PROGIF_DMA_CAPABLE;
    Config.Header.SubClass = PCI_SUBCLASS_MSC_IDE_CTLR;
    Config.Header.BaseClass = PCI_CLASS_MASS_STORAGE_CTLR;
    Config.Header.u.type0.BaseAddresses[4] = TEST_BUS_MASTER | PCI_ADDRESS_IO_SPACE;
    Config.Bytes[0x41] = Config.Bytes[0x43] = 0x80;
    AddResource(&Resources, CmResourceTypePort, TEST_BUS_MASTER, 16);
    Drives[0].Registers[7] = Drives[1].Registers[7] = IDE_STATUS_DRDY;
    Drives[0].DmaStatus = PCIIDE_DMA_STATUS_DRIVE0_DMA_CAPABLE | PCIIDE_DMA_STATUS_DRIVE1_DMA_CAPABLE;
    Drives[1].DmaStatus = PCIIDE_DMA_STATUS_DRIVE1_DMA_CAPABLE;
    return &Resources.List;
}

static PCM_RESOURCE_LIST NativeController(BOOLEAN Memory)
{
    static TEST_RESOURCES Resources;
    ULONG i;

    LegacyController(0x1234, 0x1111);
    RtlZeroMemory(&Resources, sizeof(Resources));
    Config.Header.ProgIf |= PCIIDE_PROGIF_PRIMARY_CHANNEL_NATIVE_MODE | PCIIDE_PROGIF_SECONDARY_CHANNEL_NATIVE_MODE;
    for (i = 0; i < 4; i++)
    {
        ULONG Base = Memory ? 0xFE000000 + i * 0x1000 : TEST_NATIVE + i * 0x10;

        Config.Header.u.type0.BaseAddresses[i] = Memory ? Base : Base | PCI_ADDRESS_IO_SPACE;
        AddResource(&Resources, Memory ? CmResourceTypeMemory : CmResourceTypePort, Base, i % 2 ? 4 : 8);
    }
    AddResource(&Resources, CmResourceTypePort, TEST_BUS_MASTER, 16);
    AddResource(&Resources, CmResourceTypeInterrupt, 11, 0);
    if (!Memory)
    {
        Drives[0].Command = TEST_NATIVE;
        Drives[0].Control = TEST_NATIVE + 0x12;
        Drives[1].Command = TEST_NATIVE + 0x20;
        Drives[1].Control = TEST_NATIVE + 0x32;
    }
    for (i = 0; i < 4; i++)
        MappedMemory[i][7] = IDE_STATUS_DRDY;
    return &Resources.List;
}

static PCM_RESOURCE_LIST ChannelResources(ULONG Channel)
{
    static TEST_RESOURCES Resources[2];

    RtlZeroMemory(&Resources[Channel], sizeof(Resources[Channel]));
    AddResource(&Resources[Channel], CmResourceTypePort, Channel ? 0x170 : 0x1F0, 8);
    AddResource(&Resources[Channel], CmResourceTypePort, Channel ? 0x376 : 0x3F6, 1);
    AddResource(&Resources[Channel], CmResourceTypeInterrupt, 14 + Channel, 1);
    return &Resources[Channel].List;
}

static PDEVICE_OBJECT AddController(VOID)
{
    UNICODE_STRING Path = { 0 };

    if (!DriverContext)
    {
        Driver.DriverExtension = &Extension;
        HOST_CHECK(PciIdeXInitialize(&Driver, &Path, NULL, 0) == STATUS_SUCCESS);
        Driver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = AcpiControl;
    }
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Pdo.DriverObject = &Bus;
    Pdo.StackSize = 1;
    HOST_CHECK(Extension.AddDevice(&Driver, &Pdo) == STATUS_SUCCESS);
    HOST_CHECK(Pdo.AttachedDevice != NULL);
    return Pdo.AttachedDevice;
}

/* The channel devices, with the reference of the list given back */
static ULONG GetChannels(PDEVICE_OBJECT Controller, PDEVICE_OBJECT Channels[TEST_CHANNELS])
{
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS };
    ULONG_PTR Information = 0;
    PDEVICE_RELATIONS Relations;
    ULONG i, Count;

    Request.Parameters.QueryDeviceRelations.Type = BusRelations;
    HOST_CHECK(SendPnp(Controller, &Request, &Information) == STATUS_SUCCESS && Information);
    Relations = (PDEVICE_RELATIONS)Information;
    Count = Relations->Count;
    HOST_CHECK(Count <= TEST_CHANNELS);
    RtlZeroMemory(Channels, TEST_CHANNELS * sizeof(Channels[0]));
    for (i = 0; i < Count; i++)
    {
        Channels[i] = Relations->Objects[i];
        ObDereferenceObject(Relations->Objects[i]);
    }
    ExFreePool(Relations);
    return Count;
}

static PCIIDEX_CHANNEL_INTERFACE GetInterface(PDEVICE_OBJECT Channel)
{
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_INTERFACE };
    PCIIDEX_CHANNEL_INTERFACE Interface;

    RtlZeroMemory(&Interface, sizeof(Interface));
    Request.Parameters.QueryInterface.InterfaceType = &GUID_PCIIDE_INTERFACE_ROS;
    Request.Parameters.QueryInterface.Size = sizeof(Interface);
    Request.Parameters.QueryInterface.Version = PCIIDEX_INTERFACE_VERSION;
    Request.Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    HOST_CHECK(SendPnp(Channel, &Request, NULL) == STATUS_SUCCESS);
    return Interface;
}
