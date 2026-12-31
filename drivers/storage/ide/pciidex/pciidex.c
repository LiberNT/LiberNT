/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of the driver and of its controllers, and what both kinds of devices do alike
 * COPYRIGHT:   Copyright 2005 Hervé Poussineau <hpoussin@reactos.org>
 *              Copyright 2026 LiberNT
 */

#include "channels.h"

#define CONTROLLER_NAME         L"\\Device\\Ide\\PciIde%lu"
#define CONTROLLER_NAME_LENGTH  (RTL_NUMBER_OF(CONTROLLER_NAME) + 10)

/* The number of the next controller */
static ULONG ControllerCount;

/* PCI BUS ********************************************************************/

/* A device without a function 0 does not exist, and only function 0 says whether there are others */
BOOLEAN
PciFindDevice(
    _In_ __callback PATA_PCI_MATCH_FN Match,
    _In_ PVOID MatchContext)
{
    const ULONG Length = RTL_SIZEOF_THROUGH_FIELD(PCI_COMMON_HEADER, HeaderType);
    const ULONG PlacesOnBus = PCI_MAX_DEVICES * PCI_MAX_FUNCTION;
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot;
    ULONG Place, Function;
    BOOLEAN IsPresent, HasMore = FALSE;

    for (Place = 0; Place < (MAXUCHAR + 1) * PlacesOnBus; ++Place)
    {
        Function = Place % PCI_MAX_FUNCTION;
        if (Function && !HasMore)
            continue;

        Slot.u.AsULONG = 0;
        Slot.u.bits.FunctionNumber = Function;
        Slot.u.bits.DeviceNumber = Place % PlacesOnBus / PCI_MAX_FUNCTION;

        IsPresent = HalGetBusDataByOffset(PCIConfiguration, Place / PlacesOnBus, Slot.u.AsULONG, &Header, 0,
                                          Length) == Length;
        IsPresent = IsPresent && Header.VendorID && Header.VendorID != PCI_INVALID_VENDORID;
        if (!Function)
            HasMore = IsPresent && PCI_MULTIFUNCTION_DEVICE(&Header);

        if (IsPresent && Match(MatchContext, Place / PlacesOnBus, Slot, &Header))
            return TRUE;
    }

    return FALSE;
}

VOID
PciRead(
    _In_ PATA_CONTROLLER Controller,
    _Out_writes_bytes_all_(Length) PVOID Data,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PVOID Bus = Controller->BusInterfaceContext;

    Controller->GetBusData(Bus, PCI_WHICHSPACE_CONFIG, Data, Offset, Length);
}

VOID
PciWrite(
    _In_ PATA_CONTROLLER Controller,
    _In_reads_bytes_(Length) PVOID Data,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PVOID Bus = Controller->BusInterfaceContext;

    Controller->SetBusData(Bus, PCI_WHICHSPACE_CONFIG, Data, Offset, Length);
}

/* The bus keeps the interface for the controller until it is given back, when the device is removed */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXGetBusInterface(
    _Inout_ PFDO_DEVICE_EXTENSION FdoExt)
{
    PATA_CONTROLLER Controller = &FdoExt->Controller;
    PDEVICE_OBJECT Bus = FdoExt->Common.LowerDeviceObject;
    BUS_INTERFACE_STANDARD Interface = { 0 };
    PIO_STACK_LOCATION Request;
    IO_STATUS_BLOCK Answer;
    KEVENT IsAnswered;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&IsAnswered, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Bus, NULL, 0, NULL, &IsAnswered, &Answer);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Request = IoGetNextIrpStackLocation(Irp);
    Request->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Request->Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    Request->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Request->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Request->Parameters.QueryInterface.Size = sizeof(Interface);
    Request->Parameters.QueryInterface.Version = 1;

    Status = IoCallDriver(Bus, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&IsAnswered, Executive, KernelMode, FALSE, NULL);
        Status = Answer.Status;
    }

    if (!NT_SUCCESS(Status))
        return Status;

    Controller->GetBusData = Interface.GetBusData;
    Controller->SetBusData = Interface.SetBusData;
    Controller->BusInterfaceContext = Interface.Context;
    Controller->BusInterfaceDereference = Interface.InterfaceDereference;
    ASSERT(Controller->BusInterfaceDereference);

    return STATUS_SUCCESS;
}

/* Lets the thread wait for one period of the channel timer */
VOID
AtaSleep(VOID)
{
    LARGE_INTEGER Period;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);

    Period.QuadPart = Int32x32To64(PORT_TIMER_TICK_MS, -10000);
    KeDelayExecutionThread(KernelMode, FALSE, &Period);
}

/* REQUESTS *******************************************************************/

/* A channel has no data for WMI */
CODE_SEG("PAGE")
NTSTATUS
NTAPI
PciIdeXDispatchWmi(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PCOMMON_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;

    PAGED_CODE();

    if (!IS_FDO(Device))
        return PciIdeXCompleteIrp(Irp, Irp->IoStatus.Status);

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Device->LowerDeviceObject, Irp);
}

/* The sender of the request waits for it only when it is pending, and frees it */
NTSTATUS
NTAPI
PciIdeXPdoCompletionRoutine(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context)
{
    PKEVENT IsAnswered = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (IsAnswered && Irp->PendingReturned)
        KeSetEvent(IsAnswered, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXPnpRepeatRequest(
    _In_ PCOMMON_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp,
    _In_opt_ PDEVICE_CAPABILITIES Capabilities)
{
    PCOMMON_DEVICE_EXTENSION Controller = DeviceExtension->FdoExt;
    PIO_STACK_LOCATION Request;
    PDEVICE_OBJECT Top;
    KEVENT IsAnswered;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    PIRP Repeated;

    PAGED_CODE();
    ASSERT(!IS_FDO(DeviceExtension));

    Top = IoGetAttachedDeviceReference(Controller->Self);
    Repeated = IoAllocateIrp(Top->StackSize, FALSE);
    if (Repeated)
    {
        Request = IoGetNextIrpStackLocation(Repeated);
        *Request = *IoGetCurrentIrpStackLocation(Irp);
        if (Capabilities)
            Request->Parameters.DeviceCapabilities.Capabilities = Capabilities;

        KeInitializeEvent(&IsAnswered, NotificationEvent, FALSE);
        IoSetCompletionRoutine(Repeated, PciIdeXPdoCompletionRoutine, &IsAnswered, TRUE, TRUE, TRUE);
        Repeated->IoStatus.Status = STATUS_NOT_SUPPORTED;

        if (IoCallDriver(Top, Repeated) == STATUS_PENDING)
            KeWaitForSingleObject(&IsAnswered, Executive, KernelMode, FALSE, NULL);

        Status = Repeated->IoStatus.Status;
        IoFreeIrp(Repeated);
    }

    ObDereferenceObject(Top);
    return Status;
}

/* The devices above have to agree before a file is counted */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXPnpQueryDeviceUsageNotification(
    _In_ PCOMMON_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp)
{
    BOOLEAN IsController = IS_FDO(DeviceExtension);
    LONG volatile *Files = NULL;
    PIO_STACK_LOCATION Request;
    NTSTATUS Status;

    PAGED_CODE();

    if (!IsController)
        Status = PciIdeXPnpRepeatRequest(DeviceExtension, Irp, NULL);
    else if (IoForwardIrpSynchronously(DeviceExtension->LowerDeviceObject, Irp))
        Status = Irp->IoStatus.Status;
    else
        Status = STATUS_UNSUCCESSFUL;

    if (!NT_SUCCESS(Status))
        return Status;

    Request = IoGetCurrentIrpStackLocation(Irp);
    if (Request->Parameters.UsageNotification.Type == DeviceUsageTypePaging)
        Files = &DeviceExtension->PageFiles;
    else if (Request->Parameters.UsageNotification.Type == DeviceUsageTypeHibernation)
        Files = &DeviceExtension->HibernateFiles;
    else if (Request->Parameters.UsageNotification.Type == DeviceUsageTypeDumpFile)
        Files = &DeviceExtension->DumpFiles;

    if (!Files)
        return Status;

    IoAdjustPagingPathCount(Files, Request->Parameters.UsageNotification.InPath);
    if (!IsController)
        IoInvalidateDeviceState(DeviceExtension->Self);

    return STATUS_SUCCESS;
}

/* A device with a file that the system needs cannot be disabled */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXPnpQueryPnpDeviceState(
    _In_ PCOMMON_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp)
{
    PIO_STATUS_BLOCK Answer = &Irp->IoStatus;

    PAGED_CODE();

    if (DeviceExtension->PageFiles + DeviceExtension->HibernateFiles + DeviceExtension->DumpFiles)
        Answer->Information |= PNP_DEVICE_NOT_DISABLEABLE;
    if (IS_FDO(DeviceExtension))
        Answer->Status = STATUS_SUCCESS;

    return STATUS_SUCCESS;
}

/* CONTROLLERS ****************************************************************/

static
CODE_SEG("PAGE")
VOID
PciIdeXSetUpController(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PFDO_DEVICE_EXTENSION FdoExt = DeviceObject->DeviceExtension;

    PAGED_CODE();

    RtlZeroMemory(FdoExt, sizeof(*FdoExt));
    FdoExt->Pdo = PhysicalDeviceObject;
    FdoExt->DriverObject = DeviceObject->DriverObject;
    FdoExt->ControllerNumber = ControllerCount++;

    FdoExt->Common.Self = DeviceObject;
    FdoExt->Common.Flags = DO_IS_FDO;
    IoInitializeRemoveLock(&FdoExt->Common.Users, TAG_PCIIDEX, 0, 0);

    InitializeListHead(&FdoExt->PdoListHead);
    ExInitializeFastMutex(&FdoExt->ChannelsMutex);
    KeInitializeSpinLock(&FdoExt->Controller.Lock);
}

/* LegacyController is for a controller of an ISA bus: it gets the context, and there is no bus to ask */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeXAddController(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_opt_ PVOID *LegacyController)
{
    PPCIIDEX_DRIVER_EXTENSION Miniport = IoGetDriverObjectExtension(DriverObject, DriverObject);
    WCHAR NameBuffer[CONTROLLER_NAME_LENGTH];
    PFDO_DEVICE_EXTENSION FdoExt;
    PDEVICE_OBJECT Device;
    UNICODE_STRING Name;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Miniport);

    if (!NT_SUCCESS(RtlULongAdd(sizeof(*FdoExt), Miniport->MiniControllerExtensionSize, &Length)))
    {
        ERR("The miniport driver asks for 0x%lx bytes\n", Miniport->MiniControllerExtensionSize);
        return STATUS_INTEGER_OVERFLOW;
    }

    RtlStringCchPrintfW(NameBuffer, RTL_NUMBER_OF(NameBuffer), CONTROLLER_NAME, ControllerCount);
    RtlInitUnicodeString(&Name, NameBuffer);
    Status = IoCreateDevice(DriverObject, Length, &Name, FILE_DEVICE_BUS_EXTENDER, FILE_DEVICE_SECURE_OPEN, FALSE,
                            &Device);
    if (!NT_SUCCESS(Status))
    {
        ERR("No device '%wZ': 0x%lx\n", &Name, Status);
        return Status;
    }

    PciIdeXSetUpController(Device, PhysicalDeviceObject);
    FdoExt = Device->DeviceExtension;

    Status = IoAttachDeviceToDeviceStackSafe(Device, PhysicalDeviceObject, &FdoExt->Common.LowerDeviceObject);
    if (NT_SUCCESS(Status))
    {
        if (LegacyController)
        {
            FdoExt->Controller.Flags |= CTRL_FLAG_NON_PNP;
            *LegacyController = FdoExt;
        }
        else
        {
            Status = PciIdeXGetBusInterface(FdoExt);
            if (!NT_SUCCESS(Status))
                IoDetachDevice(FdoExt->Common.LowerDeviceObject);
        }
    }

    if (!NT_SUCCESS(Status))
    {
        ERR("'%wZ' cannot be used: 0x%lx\n", &Name, Status);
        IoDeleteDevice(Device);
        return Status;
    }

    Device->AlignmentRequirement = max(FdoExt->Common.LowerDeviceObject->AlignmentRequirement,
                                       ATA_MIN_BUFFER_ALIGNMENT);
    Device->Flags &= ~DO_DEVICE_INITIALIZING;
    INFO("'%wZ' is device %p on %p\n", &Name, Device, PhysicalDeviceObject);

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
PciIdeXAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PAGED_CODE();

    return PciIdeXAddController(DriverObject, PhysicalDeviceObject, NULL);
}

/* DRIVER *********************************************************************/

/* Another driver can have made the directory. Without it no controller gets its device, so the result does not count */
static
CODE_SEG("PAGE")
VOID
PciIdeXMakeDirectory(VOID)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Device\\Ide");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Directory;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, &Path, OBJ_PERMANENT | OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL,
                               NULL);
    if (NT_SUCCESS(ZwCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &Attributes)))
        ZwClose(Directory);
}

/* All that the driver has belongs to its devices */
CODE_SEG("PAGE")
VOID
NTAPI
PciIdeXUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(DriverObject);
}

/* A miniport driver calls this from its DriverEntry */
CODE_SEG("PAGE")
NTSTATUS
NTAPI
PciIdeXInitialize(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath,
    _In_ PCONTROLLER_PROPERTIES HwGetControllerProperties,
    _In_ ULONG ExtensionSize)
{
    PDRIVER_DISPATCH *Dispatch = DriverObject->MajorFunction;
    PPCIIDEX_DRIVER_EXTENSION Miniport;
    NTSTATUS Status;

    PAGED_CODE();

    INFO("'%wZ' starts with 0x%lx bytes for each controller\n", RegistryPath, ExtensionSize);

    if (ExtensionSize == PCIIDEX_GET_CONTROLLER_INTERFACE_SIGNATURE)
    {
#if defined(ATA_DETECT_LEGACY_DEVICES)
        PPCIIDEX_LEGACY_CONTROLLER_INTERFACE Legacy = (PVOID)HwGetControllerProperties;

        /* The caller finds ISA controllers and passes a table to fill */
        Legacy->RemoveDevice = PciIdeXFdoRemoveDevice;
        Legacy->StartDevice = PciIdeXFdoStartDevice;
        Legacy->AddDevice = PciIdeXAddController;
        Legacy->Version = PCIIDEX_INTERFACE_VERSION;
        ExtensionSize = 0;
#else
        return STATUS_NOT_SUPPORTED;
#endif
    }

    Status = IoAllocateDriverObjectExtension(DriverObject, DriverObject, sizeof(*Miniport), (PVOID *)&Miniport);
    if (!NT_SUCCESS(Status))
        return Status;

    Miniport->HwGetControllerProperties = HwGetControllerProperties;
    Miniport->MiniControllerExtensionSize = ExtensionSize;

    Dispatch[IRP_MJ_SYSTEM_CONTROL] = PciIdeXDispatchWmi;
    Dispatch[IRP_MJ_POWER] = PciIdeXDispatchPower;
    Dispatch[IRP_MJ_PNP] = PciIdeXDispatchPnp;
    DriverObject->DriverUnload = PciIdeXUnload;
    DriverObject->DriverExtension->AddDevice = PciIdeXAddDevice;

    PciIdeXMakeDirectory();
    return STATUS_SUCCESS;
}

/* The driver is loaded as a library of the miniport drivers */
CODE_SEG("PAGE")
NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(DriverObject);

    return STATUS_SUCCESS;
}
