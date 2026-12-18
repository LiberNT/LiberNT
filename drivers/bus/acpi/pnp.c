#include "precomp.h"

#include <libernt/drivers/reshubio.h>
#include <libernt/drivers/inteli2c.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
Bus_PlugInDevice (
    struct acpi_device *Device,
    PFDO_DEVICE_DATA    FdoData
    );

static const GUID *Bus_ControllerInterfaces[] =
{
    &GUID_DEVINTERFACE_RESOURCE_HUB_CONTROLLER,
    &GUID_DEVINTERFACE_INTEL_I2C,
};

C_ASSERT(RTL_NUMBER_OF(Bus_ControllerInterfaces) ==
         RTL_NUMBER_OF(((PFDO_DEVICE_DATA)NULL)->ControllerNotificationEntries));

VOID
Bus_InvalidateUnreportedRelations(
    PFDO_DEVICE_DATA FdoData)
{
    PLIST_ENTRY Entry;
    BOOLEAN Root = FALSE;

    ExAcquireFastMutex(&FdoData->Mutex);
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        if (PdoData->Enumerated && (!PdoData->Missing || PdoData->ReportedMissing))
            continue;
        if (!PdoData->ParentPciRoot)
            Root = TRUE;
        else if (((PPDO_DEVICE_DATA)PdoData->ParentPciRoot->DeviceExtension)->Reported)
            IoInvalidateDeviceRelations(PdoData->ParentPciRoot, BusRelations);
    }
    ExReleaseFastMutex(&FdoData->Mutex);

    if (Root)
        IoInvalidateDeviceRelations(FdoData->UnderlyingPDO, BusRelations);
}

static
VOID
Bus_UpdateReportedPdos(
    PFDO_DEVICE_DATA FdoData)
{
    PLIST_ENTRY Entry;
    PPDO_DEVICE_DATA *Pending;
    PBOOLEAN Ready;
    ULONG Count = 0;
    ULONG Index;

    ExAcquireFastMutex(&FdoData->Mutex);
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        if (!PdoData->Reported && !PdoData->Missing)
            Count++;
    }

    if (Count == 0)
    {
        ExReleaseFastMutex(&FdoData->Mutex);
        return;
    }

    Pending = ExAllocatePoolWithTag(PagedPool, Count * (sizeof(*Pending) + sizeof(*Ready)), 'IpcA');
    if (!Pending)
    {
        for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
        {
            PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

            if (!PdoData->Missing)
                PdoData->Reported = TRUE;
        }
        ExReleaseFastMutex(&FdoData->Mutex);
        return;
    }
    Ready = (PBOOLEAN)&Pending[Count];

    Index = 0;
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs && Index < Count; Entry = Entry->Flink)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        if (PdoData->Reported || PdoData->Missing)
            continue;
        ObReferenceObject(PdoData->Common.Self);
        Pending[Index++] = PdoData;
    }
    ASSERT(Index == Count);
    ExReleaseFastMutex(&FdoData->Mutex);

    for (Index = 0; Index < Count; Index++)
        Ready[Index] = BuspAreConnectionControllersReady(Pending[Index]);

    ExAcquireFastMutex(&FdoData->Mutex);
    for (Index = 0; Index < Count; Index++)
    {
        if (Ready[Index] && !Pending[Index]->Missing)
            Pending[Index]->Reported = TRUE;
    }
    ExReleaseFastMutex(&FdoData->Mutex);

    for (Index = 0; Index < Count; Index++)
        ObDereferenceObject(Pending[Index]->Common.Self);

    ExFreePoolWithTag(Pending, 'IpcA');
}

static
VOID
Bus_UpdateGsbRegions(
    PFDO_DEVICE_DATA FdoData)
{
    PLIST_ENTRY Entry;
    PPDO_DEVICE_DATA *Pdos;
    ULONG Count = 0;
    ULONG Index;

    ExAcquireFastMutex(&FdoData->Mutex);
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
        Count++;
    if (Count == 0)
    {
        ExReleaseFastMutex(&FdoData->Mutex);
        return;
    }
    Pdos = ExAllocatePoolWithTag(NonPagedPool, Count * sizeof(*Pdos), 'GpcA');
    if (!Pdos)
    {
        ExReleaseFastMutex(&FdoData->Mutex);
        DPRINT1("ACPI: GenericSerialBus handlers not updated, out of memory\n");
        return;
    }
    Index = 0;
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        ASSERT(Index < Count);
        ObReferenceObject(PdoData->Common.Self);
        Pdos[Index++] = PdoData;
    }
    ASSERT(Index == Count);
    ExReleaseFastMutex(&FdoData->Mutex);

    for (Index = 0; Index < Count; Index++)
    {
        PPDO_DEVICE_DATA PdoData = Pdos[Index];

        AcpiGsbRegionUpdate(PdoData, BuspControllerHasInterface(PdoData->Common.Self, &GUID_DEVINTERFACE_RESOURCE_HUB_CONTROLLER));
        ObDereferenceObject(PdoData->Common.Self);
    }

    ExFreePoolWithTag(Pdos, 'GpcA');
}

static
NTSTATUS
NTAPI
Bus_ControllerInterfaceChange(
    PVOID NotificationStructure,
    PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;
    PFDO_DEVICE_DATA FdoData = Context;

    Bus_UpdateGsbRegions(FdoData);

    if (IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        Bus_InvalidateUnreportedRelations(FdoData);

    return STATUS_SUCCESS;
}

static
VOID
Bus_RegisterControllerNotifications(
    PFDO_DEVICE_DATA FdoData)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Bus_ControllerInterfaces); Index++)
    {
        NTSTATUS Status;

        if (FdoData->ControllerNotificationEntries[Index])
            continue;

        Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                                0,
                                                (PVOID)Bus_ControllerInterfaces[Index],
                                                FdoData->Common.Self->DriverObject,
                                                Bus_ControllerInterfaceChange,
                                                FdoData,
                                                &FdoData->ControllerNotificationEntries[Index]);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("ACPI: Failed to register controller notification (0x%08lx)\n", Status);
            FdoData->ControllerNotificationEntries[Index] = NULL;
        }
    }
}

static
VOID
Bus_UnregisterControllerNotifications(
    PFDO_DEVICE_DATA FdoData)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(FdoData->ControllerNotificationEntries); Index++)
    {
        if (FdoData->ControllerNotificationEntries[Index])
        {
            IoUnregisterPlugPlayNotification(FdoData->ControllerNotificationEntries[Index]);
            FdoData->ControllerNotificationEntries[Index] = NULL;
        }
    }
}

#ifdef ALLOC_PRAGMA
#pragma alloc_text (PAGE, Bus_PnP)
#pragma alloc_text (PAGE, Bus_QueryChildRelations)
#pragma alloc_text (PAGE, Bus_PlugInDevice)
#pragma alloc_text (PAGE, Bus_InitializePdo)
#pragma alloc_text (PAGE, Bus_DestroyPdo)
#pragma alloc_text (PAGE, Bus_FDO_PnP)
#pragma alloc_text (PAGE, Bus_StartFdo)
#pragma alloc_text (PAGE, Bus_SendIrpSynchronously)
#endif

static
VOID
Bus_DestroyUnlinkedPdos(
    _Inout_ PLIST_ENTRY Gone)
{
    while (!IsListEmpty(Gone))
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(RemoveHeadList(Gone), PDO_DEVICE_DATA, Link);

        InitializeListHead(&PdoData->Link);
        Bus_DestroyPdo(PdoData->Common.Self, PdoData);
    }
}

NTSTATUS
Bus_QueryChildRelations(
    _In_ PFDO_DEVICE_DATA FdoData,
    _In_opt_ PDEVICE_OBJECT ParentPciRoot,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS OldRelations = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    PDEVICE_RELATIONS Relations = NULL;
    PLIST_ENTRY Entry, Next;
    LIST_ENTRY Gone;
    ULONG PrevCount = OldRelations ? OldRelations->Count : 0;
    ULONG Count = 0;
    NTSTATUS Status;

    PAGED_CODE();

    ASSERT(FdoData->Common.IsFDO);
    ASSERT(ParentPciRoot == NULL ||
           ((PPDO_DEVICE_DATA)ParentPciRoot->DeviceExtension)->ParentFdo == FdoData->Common.Self);

    Bus_UpdateReportedPdos(FdoData);

    InitializeListHead(&Gone);
    ExAcquireFastMutex(&FdoData->Mutex);
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Next)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        Next = Entry->Flink;
        if (PdoData->ParentPciRoot != ParentPciRoot)
            continue;

        /* The PnP manager never saw it: nothing but this driver holds it */
        if (PdoData->Missing && !PdoData->Enumerated)
        {
            ASSERT(FdoData->NumPDOs > 0);
            RemoveEntryList(&PdoData->Link);
            InsertTailList(&Gone, &PdoData->Link);
            FdoData->NumPDOs--;
            continue;
        }

        if (PdoData->Reported && !PdoData->Missing)
            Count++;
    }

    if (Count == 0 && (OldRelations || ParentPciRoot))
    {
        Status = ParentPciRoot ? Irp->IoStatus.Status : STATUS_SUCCESS;
        goto Done;
    }

    Relations = ExAllocatePoolWithTag(PagedPool,
                                      FIELD_OFFSET(DEVICE_RELATIONS, Objects) +
                                          max(PrevCount + Count, 1) * sizeof(PDEVICE_OBJECT),
                                      'IpcA');
    if (!Relations)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    if (PrevCount)
        RtlCopyMemory(Relations->Objects, OldRelations->Objects, PrevCount * sizeof(PDEVICE_OBJECT));
    Relations->Count = PrevCount;

    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        if (!PdoData->Reported || PdoData->Missing || PdoData->ParentPciRoot != ParentPciRoot)
            continue;
        ASSERT(Relations->Count < PrevCount + Count);
        Relations->Objects[Relations->Count++] = PdoData->Common.Self;
        ObReferenceObject(PdoData->Common.Self);
    }
    ASSERT(Relations->Count == PrevCount + Count);
    Status = STATUS_SUCCESS;

Done:
    if (NT_SUCCESS(Status))
    {
        for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
        {
            PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

            if (PdoData->ParentPciRoot != ParentPciRoot)
                continue;
            if (PdoData->Missing)
            {
                ASSERT(PdoData->Reported);
                ASSERT(PdoData->Enumerated);
                PdoData->ReportedMissing = TRUE;
            }
            else if (PdoData->Reported)
            {
                ASSERT(Relations != NULL);
                PdoData->Enumerated = TRUE;
            }
        }
    }
    ExReleaseFastMutex(&FdoData->Mutex);

    if (Relations)
    {
        if (OldRelations)
            ExFreePool(OldRelations);
        Irp->IoStatus.Information = (ULONG_PTR)Relations;
    }

    Bus_DestroyUnlinkedPdos(&Gone);

    return Status;
}

/* A PDO reported missing goes with this IRP_MN_REMOVE_DEVICE; one still present stays for the next enumeration */
BOOLEAN
Bus_UnlinkMissingPdo(
    _In_ PPDO_DEVICE_DATA PdoData)
{
    PFDO_DEVICE_DATA FdoData = PdoData->ParentFdo->DeviceExtension;
    BOOLEAN Unlink;

    PAGED_CODE();

    ExAcquireFastMutex(&FdoData->Mutex);
    Unlink = PdoData->ReportedMissing && !IsListEmpty(&PdoData->Link);
    if (Unlink)
    {
        ASSERT(PdoData->Missing);
        ASSERT(PdoData->Reported);
        ASSERT(PdoData->Enumerated);
        ASSERT(FdoData->NumPDOs > 0);
        RemoveEntryList(&PdoData->Link);
        InitializeListHead(&PdoData->Link);
        FdoData->NumPDOs--;
    }
    ExReleaseFastMutex(&FdoData->Mutex);

    return Unlink;
}

NTSTATUS
NTAPI
Bus_PnP (
    PDEVICE_OBJECT   DeviceObject,
    PIRP             Irp
    )
{
    PIO_STACK_LOCATION      irpStack;
    NTSTATUS                status;
    PCOMMON_DEVICE_DATA     commonData;

    PAGED_CODE();

    irpStack = IoGetCurrentIrpStackLocation(Irp);
    ASSERT(IRP_MJ_PNP == irpStack->MajorFunction);

    commonData = (PCOMMON_DEVICE_DATA)DeviceObject->DeviceExtension;

    if (commonData->IsFDO)
    {
        DPRINT("FDO %s IRP:0x%p\n",
               PnPMinorFunctionString(irpStack->MinorFunction), Irp);

        status = Bus_FDO_PnP(
                     DeviceObject,
                     Irp,
                     irpStack,
                     (PFDO_DEVICE_DATA)commonData);
    }
    else
    {
        DPRINT("PDO %s IRP: 0x%p\n",
               PnPMinorFunctionString(irpStack->MinorFunction), Irp);

        status = Bus_PDO_PnP(
                     DeviceObject,
                     Irp,
                     irpStack,
                     (PPDO_DEVICE_DATA)commonData);
    }

    return status;
}

NTSTATUS
Bus_FDO_PnP (
    PDEVICE_OBJECT       DeviceObject,
    PIRP                 Irp,
    PIO_STACK_LOCATION   IrpStack,
    PFDO_DEVICE_DATA     DeviceData
    )
{
    NTSTATUS            status = STATUS_SUCCESS;

    PAGED_CODE();

    switch (IrpStack->MinorFunction)
    {
    case IRP_MN_START_DEVICE:
        //
        // Start the FDO (Bus_StartFdo will forward START down first).
        //
        status = Bus_StartFdo(DeviceData, Irp);

        //
        // We must complete the IRP here (Bus_StartFdo returned and we don't
        // want it to go further down the stack again).
        //
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;

    case IRP_MN_QUERY_STOP_DEVICE:
        SET_NEW_PNP_STATE(DeviceData->Common, StopPending);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_CANCEL_STOP_DEVICE:
        if (StopPending == DeviceData->Common.DevicePnPState)
        {
            RESTORE_PREVIOUS_PNP_STATE(DeviceData->Common);
            ASSERT(DeviceData->Common.DevicePnPState == Started);
        }
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_STOP_DEVICE:
        //
        // Disable the PCI interface before stopping.
        // The interface will be re-enabled on next start.
        //
        if (DeviceData->PciInterfaceEnabled)
        {
            NTSTATUS InterfaceStatus = IoSetDeviceInterfaceState(&DeviceData->PciInterfaceName, FALSE);
            if (!NT_SUCCESS(InterfaceStatus))
            {
                DPRINT1("ACPI: Failed to disable PCI interface (0x%08lx)\n", InterfaceStatus);
            }
            DeviceData->PciInterfaceEnabled = FALSE;
        }

        if (DeviceData->SystemInterfaceEnabled)
        {
            NTSTATUS InterfaceStatus = IoSetDeviceInterfaceState(&DeviceData->SystemInterfaceName, FALSE);
            if (!NT_SUCCESS(InterfaceStatus))
                DPRINT1("ACPI: Failed to disable system interface (0x%08lx)\n", InterfaceStatus);
            DeviceData->SystemInterfaceEnabled = FALSE;
        }

        SET_NEW_PNP_STATE(DeviceData->Common, Stopped);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_REMOVE_DEVICE:
        Bus_UnregisterControllerNotifications(DeviceData);

        //
        // Clean up the PCI device interface.
        //
        if (DeviceData->PciInterfaceEnabled)
        {
            NTSTATUS InterfaceStatus = IoSetDeviceInterfaceState(&DeviceData->PciInterfaceName, FALSE);
            if (!NT_SUCCESS(InterfaceStatus))
            {
                DPRINT1("ACPI: Failed to disable PCI interface on remove (0x%08lx)\n", InterfaceStatus);
            }
            DeviceData->PciInterfaceEnabled = FALSE;
        }

        if (DeviceData->PciInterfaceRegistered)
        {
            RtlFreeUnicodeString(&DeviceData->PciInterfaceName);
            DeviceData->PciInterfaceRegistered = FALSE;
            RtlInitUnicodeString(&DeviceData->PciInterfaceName, NULL);
        }

        if (DeviceData->SystemInterfaceEnabled)
        {
            NTSTATUS InterfaceStatus = IoSetDeviceInterfaceState(&DeviceData->SystemInterfaceName, FALSE);
            if (!NT_SUCCESS(InterfaceStatus))
                DPRINT1("ACPI: Failed to disable system interface on remove (0x%08lx)\n", InterfaceStatus);
            DeviceData->SystemInterfaceEnabled = FALSE;
        }

        if (DeviceData->SystemInterfaceRegistered)
        {
            RtlFreeUnicodeString(&DeviceData->SystemInterfaceName);
            DeviceData->SystemInterfaceRegistered = FALSE;
            RtlInitUnicodeString(&DeviceData->SystemInterfaceName, NULL);
        }

        //
        // Terminate ACPI subsystem.
        // Note: AcpiTerminate() should be safe to call multiple times.
        //
        AcpiTerminate();

        SET_NEW_PNP_STATE(DeviceData->Common, Stopped);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_QUERY_DEVICE_RELATIONS:
        DPRINT("\tQueryDeviceRelation Type: %s\n",
               DbgDeviceRelationString(IrpStack->Parameters.QueryDeviceRelations.Type));

        if (BusRelations != IrpStack->Parameters.QueryDeviceRelations.Type)
        {
            // Not ours; just pass down.
            break;
        }

        status = Bus_QueryChildRelations(DeviceData, NULL, Irp);
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;

    default:
        //
        // Not explicitly handled here; we'll just pass down.
        //
        break;
    }

    //
    // Pass-through: do not overwrite IoStatus; return lower status.
    //
    IoSkipCurrentIrpStackLocation(Irp);
    status = IoCallDriver(DeviceData->NextLowerDriver, Irp);
    return status;
}

NTSTATUS
Bus_StartFdo (
    PFDO_DEVICE_DATA FdoData,
    PIRP             Irp
    )
{
    NTSTATUS     status;
    POWER_STATE  powerState;
    ACPI_STATUS  AcpiStatus;

    PAGED_CODE();

    //
    // IMPORTANT: Forward IRP_MN_START_DEVICE to the next lower driver
    // and wait for it to succeed before we do ACPI/enum work.
    //
    status = Bus_SendIrpSynchronously(FdoData->NextLowerDriver, Irp);
    if (!NT_SUCCESS(status))
    {
        DPRINT1("Lower driver START_DEVICE failed: 0x%08lx\n", status);
        return status;
    }

    FdoData->Common.DevicePowerState = PowerDeviceD0;
    powerState.DeviceState = PowerDeviceD0;
    PoSetPowerState(FdoData->Common.Self, DevicePowerState, powerState);

    SET_NEW_PNP_STATE(FdoData->Common, Started);

    //
    // Register device interface for PCI ACPI services.
    // This allows the PCI driver to send IOCTLs without importing acpi.sys.
    //
    if (!FdoData->PciInterfaceRegistered)
    {
        RtlInitUnicodeString(&FdoData->PciInterfaceName, NULL);
        status = IoRegisterDeviceInterface(FdoData->UnderlyingPDO, &GUID_ACPI_PCI_INTERFACE, NULL, &FdoData->PciInterfaceName);
        if (NT_SUCCESS(status))
            FdoData->PciInterfaceRegistered = TRUE;
        else
            DPRINT1("ACPI: Failed to register PCI interface (0x%08lx)\n", status);
    }
    if (FdoData->PciInterfaceRegistered && !FdoData->PciInterfaceEnabled)
    {
        status = IoSetDeviceInterfaceState(&FdoData->PciInterfaceName, TRUE);
        if (NT_SUCCESS(status))
        {
            FdoData->PciInterfaceEnabled = TRUE;
            DPRINT("ACPI: Registered PCI interface: %wZ\n", &FdoData->PciInterfaceName);
        }
        else
            DPRINT1("ACPI: Failed to enable PCI interface (0x%08lx)\n", status);
    }

    if (!FdoData->SystemInterfaceRegistered)
    {
        RtlInitUnicodeString(&FdoData->SystemInterfaceName, NULL);
        status = IoRegisterDeviceInterface(FdoData->UnderlyingPDO, &GUID_ACPI_SYSTEM_INTERFACE, NULL, &FdoData->SystemInterfaceName);
        if (NT_SUCCESS(status))
            FdoData->SystemInterfaceRegistered = TRUE;
        else
            DPRINT1("ACPI: Failed to register system interface (0x%08lx)\n", status);
    }
    if (FdoData->SystemInterfaceRegistered && !FdoData->SystemInterfaceEnabled)
    {
        status = IoSetDeviceInterfaceState(&FdoData->SystemInterfaceName, TRUE);
        if (NT_SUCCESS(status))
        {
            FdoData->SystemInterfaceEnabled = TRUE;
            DPRINT("ACPI: Registered system interface: %wZ\n", &FdoData->SystemInterfaceName);
        }
        else
            DPRINT1("ACPI: Failed to enable system interface (0x%08lx)\n", status);
    }

    // Continue with ACPI initialization even if interface registration fails
    status = STATUS_SUCCESS;

    if (!OslInitializeExecQueue())
    {
        DPRINT1("Unable to initialize the ACPI deferred execution queue\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    //
    // Windows' AML interpreter tolerates the sloppiness that shipping firmware
    // is full of: a control method that falls off the end returns an implicit
    // zero, and an uninitialized LocalX/ArgX reads as zero. ACPICA is strict by
    // default and expects the host to opt in, which Linux also does. Without
    // this, a method that every other OS runs aborts with
    // AE_AML_UNINITIALIZED_LOCAL and the firmware takes an untested branch.
    //
    AcpiGbl_EnableInterpreterSlack = TRUE;

    AcpiDeviceCheckInitialize(FdoData);

    DPRINT("Bus_StartFdo: Calling AcpiInitializeSubsystem\n");
    //
    // Initialize ACPICA robustly (let it allocate as needed).
    //
    AcpiStatus = AcpiInitializeSubsystem();
    if (ACPI_FAILURE(AcpiStatus))
    {
        DPRINT1("Unable to AcpiInitializeSubsystem\n");
        return STATUS_UNSUCCESSFUL;
    }

    AcpiStatus = AcpiInitializeTables(NULL, 16, 0);
    if (ACPI_FAILURE(AcpiStatus)){
        DPRINT1("Unable to AcpiInitializeTables: %s (0x%08X)\n",
                AcpiFormatException(AcpiStatus),
                AcpiStatus);
        return STATUS_UNSUCCESSFUL;
    }

    DPRINT("Bus_StartFdo: Calling AcpiLoadTables\n");
    AcpiStatus = AcpiLoadTables();
    if (ACPI_FAILURE(AcpiStatus))
    {
        DPRINT1("Unable to AcpiLoadTables\n");
        AcpiTerminate();
        return STATUS_UNSUCCESSFUL;
    }

    status = acpi_create_volatile_registry_tables();
    if (!NT_SUCCESS(status))
    {
        DPRINT1("Unable to create ACPI tables in registry (0x%08lx)\n", status);
        // Non-fatal for bring-up; continue.
    }

    DPRINT("Bus_StartFdo: Calling acpi_init\n");

    AcpiStatus = acpi_init();
    if (!ACPI_SUCCESS(AcpiStatus))
    {
        DPRINT1("acpi_init() failed with status 0x%X\n", AcpiStatus);
        AcpiTerminate();
        return STATUS_UNSUCCESSFUL;
    }

    Bus_RegisterControllerNotifications(FdoData);
    AcpiPmRegisterWithHal();

    DPRINT("Bus_StartFdo: Calling ACPIEnumerateDevices\n");
    status = ACPIEnumerateDevices(FdoData);
    DPRINT("Bus_StartFdo: ACPIEnumerateDevices done (Status 0x%x)\n", status);
    if (NT_SUCCESS(status))
        AcpiDeviceCheckStart();
    return status;
}

NTSTATUS
Bus_SendIrpSynchronously (
    PDEVICE_OBJECT DeviceObject,
    PIRP           Irp
    )
{
    KEVENT   event;
    NTSTATUS status;

    PAGED_CODE();

    KeInitializeEvent(&event, NotificationEvent, FALSE);

    IoCopyCurrentIrpStackLocationToNext(Irp);

    IoSetCompletionRoutine(Irp,
                           Bus_CompletionRoutine,
                           &event,
                           TRUE,
                           TRUE,
                           TRUE);

    status = IoCallDriver(DeviceObject, Irp);

    if (status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&event,
                              Executive,
                              KernelMode,
                              FALSE,
                              NULL);
        status = Irp->IoStatus.Status;
    }

    return status;
}

NTSTATUS
NTAPI
Bus_CompletionRoutine(
    PDEVICE_OBJECT  DeviceObject,
    PIRP            Irp,
    PVOID           Context
    )
{
    UNREFERENCED_PARAMETER(DeviceObject);

    if (Irp->PendingReturned != FALSE)
    {
        KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    }
    return STATUS_MORE_PROCESSING_REQUIRED; // Keep this IRP
}

NTSTATUS
Bus_DestroyPdo (
    PDEVICE_OBJECT      Device,
    PPDO_DEVICE_DATA    PdoData
    )
{
    PFDO_DEVICE_DATA FdoData = PdoData->ParentFdo->DeviceExtension;
    PLIST_ENTRY Entry, Next;
    LIST_ENTRY Children;

    PAGED_CODE();

    ASSERT(PdoData->Common.Self == Device);
    ASSERT(PdoData->Missing);
    ASSERT(PdoData->AcpiHandle == AcpiDepartedHandle);
    ASSERT(IsListEmpty(&PdoData->Link));

    /* The PDOs reported under a PCI root went with it */
    InitializeListHead(&Children);
    ExAcquireFastMutex(&FdoData->Mutex);
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Next)
    {
        PPDO_DEVICE_DATA Child = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        Next = Entry->Flink;
        if (Child->ParentPciRoot != Device)
            continue;
        ASSERT(Child->Missing);
        ASSERT(FdoData->NumPDOs > 0);
        RemoveEntryList(&Child->Link);
        InsertTailList(&Children, &Child->Link);
        FdoData->NumPDOs--;
    }
    ExReleaseFastMutex(&FdoData->Mutex);
    Bus_DestroyUnlinkedPdos(&Children);

    if (PdoData->HardwareIDs)
    {
        ExFreePoolWithTag(PdoData->HardwareIDs, 'DpcA');
        PdoData->HardwareIDs = NULL;
    }

    AcpiInterfaceResetNotifications(PdoData);
    AcpiGsbRegionClose(PdoData);
    AcpiGpioEventsFree(PdoData);

    DPRINT("\tDeleting PDO: 0x%p\n", Device);
    IoDeleteDevice(Device);
    return STATUS_SUCCESS;
}

VOID
Bus_InitializePdo (
    PDEVICE_OBJECT      Pdo,
    PFDO_DEVICE_DATA    FdoData
    )
{
    PPDO_DEVICE_DATA pdoData;
    int              acpistate = ACPI_STATE_UNKNOWN;
    DEVICE_POWER_STATE ntState;
    ACPI_HANDLE      handle = 0;
    ACPI_STATUS      status = 0;

    PAGED_CODE();

    pdoData = (PPDO_DEVICE_DATA)Pdo->DeviceExtension;

    DPRINT("pdo 0x%p, extension 0x%p\n", Pdo, pdoData);

    if (pdoData->AcpiHandle)
        acpi_bus_get_power(pdoData->AcpiHandle, &acpistate);
    else
        acpistate = ACPI_STATE_D0;

    switch (acpistate)
    {
    case ACPI_STATE_UNKNOWN:
    case ACPI_STATE_D0: ntState = PowerDeviceD0; break;
    case ACPI_STATE_D1: ntState = PowerDeviceD1; break;
    case ACPI_STATE_D2: ntState = PowerDeviceD2; break;
    case ACPI_STATE_D3_HOT: ntState = PowerDeviceD3; break;
    default:
        DPRINT1("Unknown power state (%d) returned by acpi\n", acpistate);
        ntState = PowerDeviceUnspecified;
        break;
    }

    //
    // Initialize the rest
    //
    pdoData->Common.IsFDO = FALSE;
    pdoData->Common.Self  = Pdo;

    pdoData->ParentFdo = FdoData->Common.Self;

    INITIALIZE_PNP_STATE(pdoData->Common);

    pdoData->Common.DevicePowerState = ntState;
    pdoData->Common.SystemPowerState = FdoData->Common.SystemPowerState;

    /* Identify the dock device */
    if (pdoData->AcpiHandle)
    {
        status = AcpiGetHandle(pdoData->AcpiHandle, "_DCK", &handle);
        if (ACPI_SUCCESS(status))
        {
            DPRINT("Found _DCK method!");
            pdoData->DockDevice = TRUE;
        }
    }

    Pdo->Flags &= ~DO_DEVICE_INITIALIZING;

    ExAcquireFastMutex(&FdoData->Mutex);
    InsertTailList(&FdoData->ListOfPDOs, &pdoData->Link);
    FdoData->NumPDOs++;
    ExReleaseFastMutex(&FdoData->Mutex);
}

#if DBG

PCHAR
PnPMinorFunctionString (
    UCHAR MinorFunction
)
{
    switch (MinorFunction)
    {
    case IRP_MN_START_DEVICE:
        return "IRP_MN_START_DEVICE";
    case IRP_MN_QUERY_REMOVE_DEVICE:
        return "IRP_MN_QUERY_REMOVE_DEVICE";
    case IRP_MN_REMOVE_DEVICE:
        return "IRP_MN_REMOVE_DEVICE";
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        return "IRP_MN_CANCEL_REMOVE_DEVICE";
    case IRP_MN_STOP_DEVICE:
        return "IRP_MN_STOP_DEVICE";
    case IRP_MN_QUERY_STOP_DEVICE:
        return "IRP_MN_QUERY_STOP_DEVICE";
    case IRP_MN_CANCEL_STOP_DEVICE:
        return "IRP_MN_CANCEL_STOP_DEVICE";
    case IRP_MN_QUERY_DEVICE_RELATIONS:
        return "IRP_MN_QUERY_DEVICE_RELATIONS";
    case IRP_MN_QUERY_INTERFACE:
        return "IRP_MN_QUERY_INTERFACE";
    case IRP_MN_QUERY_CAPABILITIES:
        return "IRP_MN_QUERY_CAPABILITIES";
    case IRP_MN_QUERY_RESOURCES:
        return "IRP_MN_QUERY_RESOURCES";
    case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
        return "IRP_MN_QUERY_RESOURCE_REQUIREMENTS";
    case IRP_MN_QUERY_DEVICE_TEXT:
        return "IRP_MN_QUERY_DEVICE_TEXT";
    case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
        return "IRP_MN_FILTER_RESOURCE_REQUIREMENTS";
    case IRP_MN_READ_CONFIG:
        return "IRP_MN_READ_CONFIG";
    case IRP_MN_WRITE_CONFIG:
        return "IRP_MN_WRITE_CONFIG";
    case IRP_MN_EJECT:
        return "IRP_MN_EJECT";
    case IRP_MN_SET_LOCK:
        return "IRP_MN_SET_LOCK";
    case IRP_MN_QUERY_ID:
        return "IRP_MN_QUERY_ID";
    case IRP_MN_QUERY_PNP_DEVICE_STATE:
        return "IRP_MN_QUERY_PNP_DEVICE_STATE";
    case IRP_MN_QUERY_BUS_INFORMATION:
        return "IRP_MN_QUERY_BUS_INFORMATION";
    case IRP_MN_DEVICE_USAGE_NOTIFICATION:
        return "IRP_MN_DEVICE_USAGE_NOTIFICATION";
    case IRP_MN_SURPRISE_REMOVAL:
        return "IRP_MN_SURPRISE_REMOVAL";
    case IRP_MN_QUERY_LEGACY_BUS_INFORMATION:
        return "IRP_MN_QUERY_LEGACY_BUS_INFORMATION";
    default:
        return "unknown_pnp_irp";
    }
}

PCHAR
DbgDeviceRelationString(
    DEVICE_RELATION_TYPE Type
    )
{
    switch (Type)
    {
    case BusRelations:
        return "BusRelations";
    case EjectionRelations:
        return "EjectionRelations";
    case RemovalRelations:
        return "RemovalRelations";
    case TargetDeviceRelation:
        return "TargetDeviceRelation";
    default:
        return "UnKnown Relation";
    }
}

PCHAR
DbgDeviceIDString(
    BUS_QUERY_ID_TYPE Type
    )
{
    switch (Type)
    {
    case BusQueryDeviceID:
        return "BusQueryDeviceID";
    case BusQueryHardwareIDs:
        return "BusQueryHardwareIDs";
    case BusQueryCompatibleIDs:
        return "BusQueryCompatibleIDs";
    case BusQueryInstanceID:
        return "BusQueryInstanceID";
    case BusQueryDeviceSerialNumber:
        return "BusQueryDeviceSerialNumber";
    default:
        return "UnKnown ID";
    }
}

#endif
