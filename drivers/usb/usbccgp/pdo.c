/*
 * PROJECT:     ReactOS Universal Serial Bus Bulk Enhanced Host Controller Interface
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        drivers/usb/usbccgp/pdo.c
 * PURPOSE:     USB  device driver.
 * PROGRAMMERS:
 *              Michael Martin (michael.martin@reactos.org)
 *              Johannes Anderwald (johannes.anderwald@reactos.org)
 *              Cameron Gutman
 */

#include "usbccgp.h"

#include <ntddk.h>

#define NDEBUG
#include <debug.h>

static NTSTATUS
USBCCGP_QueryGenericCompositeUSBDeviceString(
    OUT LPWSTR *OutString)
{
    NTSTATUS Status;
    RTL_QUERY_REGISTRY_TABLE QueryTable[2];
    UNICODE_STRING DeviceString;

    RtlInitUnicodeString(&DeviceString, NULL);

    RtlZeroMemory(QueryTable, sizeof(QueryTable));
    QueryTable[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED;
    QueryTable[0].Name = L"GenericCompositeUSBDeviceString";
    QueryTable[0].EntryContext = &DeviceString;
    QueryTable[0].DefaultType = REG_NONE;

    Status = RtlQueryRegistryValues(RTL_REGISTRY_CONTROL,
                                    L"usbflags",
                                    QueryTable,
                                    NULL,
                                    NULL);

    if (NT_SUCCESS(Status) && DeviceString.Length > 0 && DeviceString.Buffer)
    {
        *OutString = DeviceString.Buffer;
        return STATUS_SUCCESS;
    }

    if (DeviceString.Buffer)
    {
        RtlFreeUnicodeString(&DeviceString);
    }

    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS
USBCCGP_PdoHandleQueryDeviceText(
    IN PDEVICE_OBJECT DeviceObject,
    IN OUT PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    LPWSTR Buffer;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    LPWSTR GenericString = L"USB Composite Device";
    LPWSTR RegistryString = NULL;

    //
    // get current irp stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    //
    // get device extension
    //
    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    //
    // check if type is description
    //
    if (IoStack->Parameters.QueryDeviceText.DeviceTextType != DeviceTextDescription)
    {
        //
        // we only handle description
        //
        return Irp->IoStatus.Status;
    }

    //
    // is there a device description
    //
    if (PDODeviceExtension->FunctionDescriptor->FunctionDescription.Length)
    {
        //
        // allocate buffer
        //
        Buffer = AllocateItem(PagedPool, PDODeviceExtension->FunctionDescriptor->FunctionDescription.Length + sizeof(WCHAR));
        if (!Buffer)
        {
            //
            // no memory
            //
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        //
        // copy buffer
        //
        Irp->IoStatus.Information = (ULONG_PTR)Buffer;
        RtlCopyMemory(Buffer,
                      PDODeviceExtension->FunctionDescriptor->FunctionDescription.Buffer,
                      PDODeviceExtension->FunctionDescriptor->FunctionDescription.Length);
        Buffer[PDODeviceExtension->FunctionDescriptor->FunctionDescription.Length / sizeof(WCHAR)] = UNICODE_NULL;
        return STATUS_SUCCESS;
    }

    //
    // try reading GenericCompositeUSBDeviceString from registry
    //
    if (NT_SUCCESS(USBCCGP_QueryGenericCompositeUSBDeviceString(&RegistryString)))
    {
        //
        // allocate PnP buffer and copy registry string
        //
        Buffer = AllocateItem(PagedPool, (wcslen(RegistryString) + 1) * sizeof(WCHAR));
        if (Buffer)
        {
            RtlCopyMemory(Buffer, RegistryString, (wcslen(RegistryString) + 1) * sizeof(WCHAR));
            Irp->IoStatus.Information = (ULONG_PTR)Buffer;
            ExFreePool(RegistryString);
            return STATUS_SUCCESS;
        }
        ExFreePool(RegistryString);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    //
    // fall back to default generic string
    //
    Buffer = AllocateItem(PagedPool, (wcslen(GenericString) + 1) * sizeof(WCHAR));
    if (!Buffer)
    {
        //
        // no memory
        //
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(Buffer, GenericString, (wcslen(GenericString) + 1) * sizeof(WCHAR));
    Irp->IoStatus.Information = (ULONG_PTR)Buffer;

    return STATUS_SUCCESS;
}

NTSTATUS
USBCCGP_PdoHandleDeviceRelations(
    IN PDEVICE_OBJECT DeviceObject,
    IN OUT PIRP Irp)
{
    PDEVICE_RELATIONS DeviceRelations;
    PIO_STACK_LOCATION IoStack;

    DPRINT("USBCCGP_PdoHandleDeviceRelations\n");

    //
    // get current irp stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    //
    // check if relation type is BusRelations
    //
    if (IoStack->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
    {
        //
        // PDO handles only target device relation
        //
        return Irp->IoStatus.Status;
    }

    //
    // allocate device relations
    //
    DeviceRelations = (PDEVICE_RELATIONS)AllocateItem(PagedPool, sizeof(DEVICE_RELATIONS));
    if (!DeviceRelations)
    {
        //
        // no memory
        //
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    //
    // initialize device relations
    //
    DeviceRelations->Count = 1;
    DeviceRelations->Objects[0] = DeviceObject;
    ObReferenceObject(DeviceObject);

    //
    // store result
    //
    Irp->IoStatus.Information = (ULONG_PTR)DeviceRelations;

    //
    // completed successfully
    //
    return STATUS_SUCCESS;
}

NTSTATUS
USBCCGP_PdoAppendInterfaceNumber(
    IN LPWSTR DeviceId,
    IN ULONG InterfaceNumber,
    OUT LPWSTR *OutString)
{
    ULONG Length = 0, StringLength;
    LPWSTR String;

    //
    // count length of string
    //
    String = DeviceId;
    while (*String)
    {
        StringLength = wcslen(String) + 1;
        Length += StringLength;
        Length += 6; //&MI_XX
        String += StringLength;
    }

    //
    // now allocate the buffer
    //
    String = AllocateItem(NonPagedPool, (Length + 2) * sizeof(WCHAR));
    if (!String)
    {
        //
        // no memory
        //
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    //
    // store result
    //
    *OutString = String;

    while (*DeviceId)
    {
        StringLength = _swprintf(String, L"%s&MI_%02X", DeviceId, InterfaceNumber) + 1;
        Length = wcslen(DeviceId) + 1;
        DPRINT("String %p\n", String);

        //
        // next string
        //
        String += StringLength;
        DeviceId += Length;
    }

    //
    // success
    //
    return STATUS_SUCCESS;
}


NTSTATUS
USBCCGP_PdoHandleQueryId(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PUNICODE_STRING DeviceString = NULL;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    NTSTATUS Status;
    LPWSTR Buffer;

    //
    // get current irp stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    //
    // get device extension
    //
    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;


    if (IoStack->Parameters.QueryId.IdType == BusQueryDeviceID)
    {
        //
        // handle query device id
        //
        if (IoForwardIrpSynchronously(PDODeviceExtension->NextDeviceObject, Irp))
        {
            Status = Irp->IoStatus.Status;
        }
        else
        {
            Status = STATUS_UNSUCCESSFUL;
        }

        if (NT_SUCCESS(Status))
        {
            //
            // allocate buffer
            //
            Buffer = AllocateItem(NonPagedPool, (wcslen((LPWSTR)Irp->IoStatus.Information) + 7) * sizeof(WCHAR));
            if (Buffer)
            {
                //
                // append interface number
                //
                ASSERT(Irp->IoStatus.Information);
                _swprintf(Buffer, L"%s&MI_%02X", (LPWSTR)Irp->IoStatus.Information, PDODeviceExtension->FunctionDescriptor->FunctionNumber);
                DPRINT("BusQueryDeviceID %S\n", Buffer);

                ExFreePool((PVOID)Irp->IoStatus.Information);
                Irp->IoStatus.Information = (ULONG_PTR)Buffer;
            }
            else
            {
                //
                // no memory
                //
                ExFreePool((PVOID)Irp->IoStatus.Information);
                Irp->IoStatus.Information = 0;
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
        }
        return Status;
    }
    else if (IoStack->Parameters.QueryId.IdType == BusQueryHardwareIDs)
    {
        //
        // handle instance id
        //
        DeviceString = &PDODeviceExtension->FunctionDescriptor->HardwareId;
    }
    else if (IoStack->Parameters.QueryId.IdType == BusQueryInstanceID)
    {
        //
        // handle instance id
        //
        Buffer = AllocateItem(NonPagedPool, 5 * sizeof(WCHAR));
        if (!Buffer)
        {
            //
            // no memory
            //
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        //
        // use function number
        //
        _swprintf(Buffer, L"%04x", PDODeviceExtension->FunctionDescriptor->FunctionNumber);
        Irp->IoStatus.Information = (ULONG_PTR)Buffer;
        return STATUS_SUCCESS;
    }
    else if (IoStack->Parameters.QueryId.IdType == BusQueryCompatibleIDs)
    {
        //
        // handle instance id
        //
        DeviceString = &PDODeviceExtension->FunctionDescriptor->CompatibleId;
    }
    else
    {
        //
        // unsupported query
        //
        return Irp->IoStatus.Status;
    }

    //
    // sanity check
    //
    ASSERT(DeviceString != NULL);

    //
    // allocate buffer
    //
    Buffer = AllocateItem(NonPagedPool, DeviceString->Length + sizeof(WCHAR));
    if (!Buffer)
    {
        //
        // no memory
        //
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    //
    // copy buffer
    //
    RtlCopyMemory(Buffer, DeviceString->Buffer, DeviceString->Length);
    Buffer[DeviceString->Length / sizeof(WCHAR)] = UNICODE_NULL;
    Irp->IoStatus.Information = (ULONG_PTR)Buffer;

    return STATUS_SUCCESS;
}

static
PIRP
USBCCGP_PdoTakeIdleIrpLocked(
    IN PPDO_DEVICE_EXTENSION PDODeviceExtension,
    IN NTSTATUS Status)
{
    PIRP Irp = PDODeviceExtension->IdleIrp;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Irp == NULL)
        return NULL;

    if (PDODeviceExtension->IdleCallbackActive)
    {
        if (!PDODeviceExtension->IdleCompletionDeferred)
        {
            PDODeviceExtension->IdleCompletionDeferred = TRUE;
            PDODeviceExtension->IdleCompletionStatus = Status;
        }
        return NULL;
    }

    ASSERT(!PDODeviceExtension->IdleCompletionDeferred);
    PDODeviceExtension->IdleIrp = NULL;
    PDODeviceExtension->IdleCallbackInfo = NULL;
    PDODeviceExtension->IdleWorkItem = NULL;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    return Irp;
}

static
VOID
NTAPI
USBCCGP_PdoCancelIdleIrp(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PPDO_DEVICE_EXTENSION PDODeviceExtension = DeviceObject->DeviceExtension;
    PIRP CompleteIrp;
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    ASSERT(PDODeviceExtension->IdleIrp == Irp);
    CompleteIrp = USBCCGP_PdoTakeIdleIrpLocked(PDODeviceExtension, STATUS_CANCELLED);
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    if (CompleteIrp)
        IoCompleteRequest(CompleteIrp, IO_NO_INCREMENT);
}

static
VOID
USBCCGP_PdoCompleteIdleIrp(
    IN PPDO_DEVICE_EXTENSION PDODeviceExtension,
    IN NTSTATUS Status)
{
    PIRP Irp;
    KIRQL OldIrql;

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    Irp = PDODeviceExtension->IdleIrp;
    if (Irp != NULL && IoSetCancelRoutine(Irp, NULL) == NULL)
    {
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);
        return;
    }
    Irp = USBCCGP_PdoTakeIdleIrpLocked(PDODeviceExtension, Status);
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    if (Irp)
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
NTAPI
USBCCGP_PdoIdleWorker(
    IN PDEVICE_OBJECT DeviceObject,
    IN PVOID Context)
{
    PPDO_DEVICE_EXTENSION PDODeviceExtension = DeviceObject->DeviceExtension;
    PIO_WORKITEM WorkItem = Context;
    PUSB_IDLE_CALLBACK_INFO CallbackInfo = NULL;
    PIRP Irp = NULL;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    if (PDODeviceExtension->IdleIrp != NULL &&
        PDODeviceExtension->IdleWorkItem == WorkItem &&
        !PDODeviceExtension->IdleIrp->Cancel)
    {
        ASSERT(!PDODeviceExtension->IdleCallbackActive);
        ASSERT(!PDODeviceExtension->IdleCompletionDeferred);
        PDODeviceExtension->IdleCallbackActive = TRUE;
        CallbackInfo = PDODeviceExtension->IdleCallbackInfo;
    }
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    if (CallbackInfo)
    {
        /* TODO: suspend the whole device with an idle request to the hub once every function is idle */
        CallbackInfo->IdleCallback(CallbackInfo->IdleContext);

        KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
        ASSERT(PDODeviceExtension->IdleCallbackActive);
        ASSERT(PDODeviceExtension->IdleWorkItem == WorkItem);
        PDODeviceExtension->IdleCallbackActive = FALSE;
        if (PDODeviceExtension->IdleCompletionDeferred)
        {
            PDODeviceExtension->IdleCompletionDeferred = FALSE;
            Irp = USBCCGP_PdoTakeIdleIrpLocked(PDODeviceExtension, PDODeviceExtension->IdleCompletionStatus);
            ASSERT(Irp != NULL);
        }
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

        if (Irp)
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    IoFreeWorkItem(WorkItem);
}

static
NTSTATUS
USBCCGP_PdoSubmitIdleNotification(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PPDO_DEVICE_EXTENSION PDODeviceExtension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PUSB_IDLE_CALLBACK_INFO CallbackInfo = IoStack->Parameters.DeviceIoControl.Type3InputBuffer;
    PIO_WORKITEM WorkItem;
    PIRP CancelledIrp;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (CallbackInfo == NULL || CallbackInfo->IdleCallback == NULL)
    {
        Status = STATUS_NO_CALLBACK_ACTIVE;
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    WorkItem = IoAllocateWorkItem(DeviceObject);
    if (WorkItem == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    if (PDODeviceExtension->IdleIrp != NULL)
    {
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);
        IoFreeWorkItem(WorkItem);
        Status = STATUS_DEVICE_BUSY;
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    ASSERT(!PDODeviceExtension->IdleCallbackActive);
    ASSERT(!PDODeviceExtension->IdleCompletionDeferred);
    PDODeviceExtension->IdleIrp = Irp;
    PDODeviceExtension->IdleCallbackInfo = CallbackInfo;
    PDODeviceExtension->IdleWorkItem = WorkItem;
    IoMarkIrpPending(Irp);
    IoSetCancelRoutine(Irp, USBCCGP_PdoCancelIdleIrp);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL)
    {
        CancelledIrp = USBCCGP_PdoTakeIdleIrpLocked(PDODeviceExtension, STATUS_CANCELLED);
        ASSERT(CancelledIrp == Irp);
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);
        IoFreeWorkItem(WorkItem);
        IoCompleteRequest(CancelledIrp, IO_NO_INCREMENT);
        return STATUS_PENDING;
    }
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    IoQueueWorkItem(WorkItem, USBCCGP_PdoIdleWorker, DelayedWorkQueue, WorkItem);
    return STATUS_PENDING;
}

static
VOID
NTAPI
USBCCGP_PdoCancelWaitWake(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PPDO_DEVICE_EXTENSION PDODeviceExtension = DeviceObject->DeviceExtension;
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    ASSERT(PDODeviceExtension->WaitWakeIrp == Irp);
    PDODeviceExtension->WaitWakeIrp = NULL;
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    PoStartNextPowerIrp(Irp);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
USBCCGP_PdoCompleteWaitWake(
    IN PPDO_DEVICE_EXTENSION PDODeviceExtension,
    IN NTSTATUS Status)
{
    PIRP Irp;
    KIRQL OldIrql;

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    Irp = PDODeviceExtension->WaitWakeIrp;
    if (Irp == NULL || IoSetCancelRoutine(Irp, NULL) == NULL)
    {
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);
        return;
    }
    PDODeviceExtension->WaitWakeIrp = NULL;
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    PoStartNextPowerIrp(Irp);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
USBCCGP_PdoWaitWake(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PPDO_DEVICE_EXTENSION PDODeviceExtension = DeviceObject->DeviceExtension;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (PDODeviceExtension->Capabilities.DeviceWake == PowerDeviceUnspecified)
    {
        Status = STATUS_NOT_SUPPORTED;
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    KeAcquireSpinLock(&PDODeviceExtension->PowerLock, &OldIrql);
    if (PDODeviceExtension->WaitWakeIrp != NULL)
    {
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);
        Status = STATUS_DEVICE_BUSY;
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    PDODeviceExtension->WaitWakeIrp = Irp;
    IoMarkIrpPending(Irp);
    IoSetCancelRoutine(Irp, USBCCGP_PdoCancelWaitWake);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL)
    {
        PDODeviceExtension->WaitWakeIrp = NULL;
        KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = STATUS_CANCELLED;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_PENDING;
    }
    KeReleaseSpinLock(&PDODeviceExtension->PowerLock, OldIrql);

    /* TODO: arm remote wake with a wait-wake request to the hub once the whole device is suspended */
    return STATUS_PENDING;
}

NTSTATUS
PDO_HandlePnp(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Found;
    PFDO_DEVICE_EXTENSION FDODeviceExtension;
    PDEVICE_OBJECT FDODeviceObject;

    //
    // get current stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    //
    // get device extension
    //
    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    //
    // sanity check
    //
    ASSERT(PDODeviceExtension->Common.IsFDO == FALSE);

    switch(IoStack->MinorFunction)
    {
        case IRP_MN_QUERY_DEVICE_RELATIONS:
        {
            //
            // handle device relations
            //
            Status = USBCCGP_PdoHandleDeviceRelations(DeviceObject, Irp);
            break;
        }
        case IRP_MN_QUERY_DEVICE_TEXT:
        {
            //
            // handle query device text
            //
            Status = USBCCGP_PdoHandleQueryDeviceText(DeviceObject, Irp);
            break;
        }
        case IRP_MN_QUERY_ID:
        {
            //
            // handle request
            //
            Status = USBCCGP_PdoHandleQueryId(DeviceObject, Irp);
            break;
        }
        case IRP_MN_REMOVE_DEVICE:
        {
            FDODeviceExtension = PDODeviceExtension->FDODeviceExtension;
            FDODeviceObject = PDODeviceExtension->NextDeviceObject;

            USBCCGP_PdoCompleteIdleIrp(PDODeviceExtension, STATUS_CANCELLED);
            USBCCGP_PdoCompleteWaitWake(PDODeviceExtension, STATUS_CANCELLED);
            PDODeviceExtension->Removed = TRUE;
            if (PDODeviceExtension->Present && !FDODeviceExtension->Removing)
            {
                Status = STATUS_SUCCESS;
                break;
            }

            PDODeviceExtension->Present = FALSE;

            Found = FALSE;
            if (FDODeviceExtension->ChildPDO)
            {
                for(Index = 0; Index < FDODeviceExtension->ChildPDOCount; Index++)
                {
                    if (FDODeviceExtension->ChildPDO[Index] == DeviceObject)
                    {
                        FDODeviceExtension->ChildPDO[Index] = NULL;
                        Found = TRUE;
                        break;
                    }
                }
            }

            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);

            if (Found)
                USBCCGP_FdoReleaseResources(FDODeviceExtension, FALSE);

            IoDeleteDevice(DeviceObject);
            ObDereferenceObject(FDODeviceObject);
            return STATUS_SUCCESS;
        }
        case IRP_MN_SURPRISE_REMOVAL:
        {
            USBCCGP_PdoCompleteIdleIrp(PDODeviceExtension, STATUS_CANCELLED);
            USBCCGP_PdoCompleteWaitWake(PDODeviceExtension, STATUS_CANCELLED);
            PDODeviceExtension->Present = FALSE;
            Status = STATUS_SUCCESS;
            break;
        }
        case IRP_MN_QUERY_CAPABILITIES:
        {
            //
            // copy device capabilities
            //
            RtlCopyMemory(IoStack->Parameters.DeviceCapabilities.Capabilities, &PDODeviceExtension->Capabilities, sizeof(DEVICE_CAPABILITIES));

            /* Complete the IRP */
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_SUCCESS;
        }
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        {
            //
            // sure
            //
            Status = STATUS_SUCCESS;
            break;
        }
        case IRP_MN_START_DEVICE:
        {
            //
            // no-op for PDO
            //
            DPRINT("[USBCCGP] PDO IRP_MN_START\n");
            PDODeviceExtension->Removed = FALSE;
            USBCCGP_ApplyMsOs20Properties(DeviceObject, PDODeviceExtension);
            Status = STATUS_SUCCESS;
            break;
        }
        case IRP_MN_QUERY_INTERFACE:
        {
            //
            // forward to lower device object
            //
            IoSkipCurrentIrpStackLocation(Irp);
            return IoCallDriver(PDODeviceExtension->NextDeviceObject, Irp);
        }
        default:
        {
            //
            // do nothing
            //
            Status = Irp->IoStatus.Status;
            break;
        }
    }

    //
    // complete request
    //
    if (Status != STATUS_PENDING)
    {
        //
        // store result
        //
        Irp->IoStatus.Status = Status;

        //
        // complete request
        //
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    //
    // done processing
    //
    return Status;

}

NTSTATUS
USBCCGP_BuildConfigurationDescriptor(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor;
    PUSB_INTERFACE_DESCRIPTOR InterfaceDescriptor;
    ULONG TotalSize, Index;
    ULONG Size;
    PURB Urb;
    PVOID Buffer;
    PUCHAR BufferPtr;
    UCHAR InterfaceNumber;

    //
    // get current stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    DPRINT("USBCCGP_BuildConfigurationDescriptor\n");

    //
    // get device extension
    //
    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    //
    // get configuration descriptor
    //
    ConfigurationDescriptor = PDODeviceExtension->ConfigurationDescriptor;

    //
    // calculate size of configuration descriptor
    //
    TotalSize = sizeof(USB_CONFIGURATION_DESCRIPTOR);

    for (Index = 0; Index < PDODeviceExtension->FunctionDescriptor->NumberOfInterfaces; Index++)
    {
        //
        // get current interface descriptor
        //
        InterfaceDescriptor = PDODeviceExtension->FunctionDescriptor->InterfaceDescriptorList[Index];
        InterfaceNumber = InterfaceDescriptor->bInterfaceNumber;

        if (InterfaceDescriptor->bLength == 0)
            return STATUS_DEVICE_DATA_ERROR;

        //
        // add to size and move to next descriptor
        //
        TotalSize += InterfaceDescriptor->bLength;
        InterfaceDescriptor = (PUSB_INTERFACE_DESCRIPTOR)((ULONG_PTR)InterfaceDescriptor + InterfaceDescriptor->bLength);

        do
        {
            if ((ULONG_PTR)InterfaceDescriptor >= ((ULONG_PTR)ConfigurationDescriptor + ConfigurationDescriptor->wTotalLength))
            {
                //
                // reached end of configuration descriptor
                //
                break;
            }

            if (InterfaceDescriptor->bLength == 0)
                return STATUS_DEVICE_DATA_ERROR;

            //
            // association descriptors are removed
            //
            if (InterfaceDescriptor->bDescriptorType != USB_INTERFACE_ASSOCIATION_DESCRIPTOR_TYPE)
            {
                if (InterfaceDescriptor->bDescriptorType == USB_INTERFACE_DESCRIPTOR_TYPE)
                {
                    if (InterfaceNumber != InterfaceDescriptor->bInterfaceNumber)
                    {
                        //
                        // reached next descriptor
                        //
                        break;
                    }

                    //
                    // include alternate descriptor
                    //
                }

                //
                // append size
                //
                TotalSize += InterfaceDescriptor->bLength;
            }

            //
            // move to next descriptor
            //
            InterfaceDescriptor = (PUSB_INTERFACE_DESCRIPTOR)((ULONG_PTR)InterfaceDescriptor + InterfaceDescriptor->bLength);
        } while(TRUE);
    }

    //
    // now allocate temporary buffer for the configuration descriptor
    //
    Buffer = AllocateItem(NonPagedPool, TotalSize);
    if (!Buffer)
    {
        //
        // failed to allocate buffer
        //
        DPRINT1("[USBCCGP] Failed to allocate %lu Bytes\n", TotalSize);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    //
    // first copy the configuration descriptor
    //
    RtlCopyMemory(Buffer, ConfigurationDescriptor, sizeof(USB_CONFIGURATION_DESCRIPTOR));
    BufferPtr = (PUCHAR)((ULONG_PTR)Buffer + sizeof(USB_CONFIGURATION_DESCRIPTOR));

    for (Index = 0; Index < PDODeviceExtension->FunctionDescriptor->NumberOfInterfaces; Index++)
    {
        //
        // get current interface descriptor
        //
        InterfaceDescriptor = PDODeviceExtension->FunctionDescriptor->InterfaceDescriptorList[Index];
        InterfaceNumber = InterfaceDescriptor->bInterfaceNumber;

        if (InterfaceDescriptor->bLength == 0)
        {
            FreeItem(Buffer);
            return STATUS_DEVICE_DATA_ERROR;
        }

        //
        // copy descriptor and move to next descriptor
        //
        RtlCopyMemory(BufferPtr, InterfaceDescriptor, InterfaceDescriptor->bLength);
        BufferPtr += InterfaceDescriptor->bLength;
        InterfaceDescriptor = (PUSB_INTERFACE_DESCRIPTOR)((ULONG_PTR)InterfaceDescriptor + InterfaceDescriptor->bLength);

        do
        {
            if ((ULONG_PTR)InterfaceDescriptor >= ((ULONG_PTR)ConfigurationDescriptor + ConfigurationDescriptor->wTotalLength))
            {
                //
                // reached end of configuration descriptor
                //
                break;
            }

            if (InterfaceDescriptor->bLength == 0)
            {
                FreeItem(Buffer);
                return STATUS_DEVICE_DATA_ERROR;
            }

            //
            // association descriptors are removed
            //
            if (InterfaceDescriptor->bDescriptorType != USB_INTERFACE_ASSOCIATION_DESCRIPTOR_TYPE)
            {
                if (InterfaceDescriptor->bDescriptorType == USB_INTERFACE_DESCRIPTOR_TYPE)
                {
                    if (InterfaceNumber != InterfaceDescriptor->bInterfaceNumber)
                    {
                        //
                        // reached next descriptor
                        //
                        break;
                    }

                    //
                    // include alternate descriptor
                    //
                    DPRINT("InterfaceDescriptor %p Alternate %x InterfaceNumber %x\n", InterfaceDescriptor, InterfaceDescriptor->bAlternateSetting, InterfaceDescriptor->bInterfaceNumber);
                }

                //
                // copy descriptor
                //
                RtlCopyMemory(BufferPtr, InterfaceDescriptor, InterfaceDescriptor->bLength);
                BufferPtr += InterfaceDescriptor->bLength;
            }

            //
            // move to next descriptor
            //
            InterfaceDescriptor = (PUSB_INTERFACE_DESCRIPTOR)((ULONG_PTR)InterfaceDescriptor + InterfaceDescriptor->bLength);
        } while(TRUE);
    }

    //
    // modify configuration descriptor
    //
    ConfigurationDescriptor = Buffer;
    ConfigurationDescriptor->bLength = sizeof(USB_CONFIGURATION_DESCRIPTOR);
    ConfigurationDescriptor->wTotalLength = (USHORT)TotalSize;
    ConfigurationDescriptor->bNumInterfaces = PDODeviceExtension->FunctionDescriptor->NumberOfInterfaces;

    //
    // get urb
    //
    Urb = (PURB)IoStack->Parameters.Others.Argument1;
    ASSERT(Urb);

    //
    // copy descriptor
    //
    Size = min(TotalSize, Urb->UrbControlDescriptorRequest.TransferBufferLength);
    RtlCopyMemory(Urb->UrbControlDescriptorRequest.TransferBuffer, Buffer, Size);

    //
    // store final size
    //
    Urb->UrbControlDescriptorRequest.TransferBufferLength = Size;

    //
    // free buffer
    //
    FreeItem(Buffer);

    //
    // done
    //
    return STATUS_SUCCESS;
}

NTSTATUS
USBCCGP_PDOSelectConfiguration(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    PURB Urb, NewUrb;
    PUSBD_INTERFACE_INFORMATION InterfaceInformation, SelectedInterface;
    PUSB_INTERFACE_DESCRIPTOR AltDescriptor;
    ULONG InterfaceIndex, PipeIndex, InterfaceLength, Length;
    PUSBD_INTERFACE_LIST_ENTRY Entry;
    ULONG NeedSelect, FoundInterface;
    NTSTATUS Status;

    //
    // get current stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    //
    // get device extension
    //
    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    //
    // get urb
    //
    Urb = (PURB)IoStack->Parameters.Others.Argument1;
    ASSERT(Urb);

    //
    // is there already an configuration handle
    //
    if (Urb->UrbSelectConfiguration.ConfigurationHandle)
    {
        //
        // nothing to do
        //
        return STATUS_SUCCESS;
    }

    //
    // if there is no configuration descriptor, unconfigure the device
    //
    if (Urb->UrbSelectConfiguration.ConfigurationDescriptor == NULL)
    {
        return STATUS_SUCCESS;
    }

    // sanity checks
    //C_ASSERT(sizeof(struct _URB_HEADER) == 16);
    //C_ASSERT(FIELD_OFFSET(struct _URB_SELECT_CONFIGURATION, Interface.Length) == 24);
    //C_ASSERT(sizeof(USBD_INTERFACE_INFORMATION) == 36);
    //C_ASSERT(sizeof(struct _URB_SELECT_CONFIGURATION) == 0x3C);

    // available buffer length
    if (Urb->UrbSelectConfiguration.Hdr.Length < FIELD_OFFSET(struct _URB_SELECT_CONFIGURATION, Interface.Length))
        return STATUS_INVALID_PARAMETER;

    Length = Urb->UrbSelectConfiguration.Hdr.Length - FIELD_OFFSET(struct _URB_SELECT_CONFIGURATION, Interface.Length);

    //
    // check all interfaces
    //
    InterfaceInformation = &Urb->UrbSelectConfiguration.Interface;

    Entry = NULL;
    do
    {
        DPRINT("[USBCCGP] SelectConfiguration Function %x InterfaceNumber %x Alternative %x Length %lu InterfaceInformation->Length %lu\n",
               PDODeviceExtension->FunctionDescriptor->FunctionNumber, InterfaceInformation->InterfaceNumber, InterfaceInformation->AlternateSetting, Length, InterfaceInformation->Length);
        ASSERT(InterfaceInformation->Length);
        if (InterfaceInformation->Length == 0 || InterfaceInformation->Length > Length)
            return STATUS_INVALID_PARAMETER;
        //
        // search for the interface in the local interface list
        //
        FoundInterface = FALSE;
        for (InterfaceIndex = 0; InterfaceIndex < PDODeviceExtension->FunctionDescriptor->NumberOfInterfaces; InterfaceIndex++)
        {
            if (PDODeviceExtension->FunctionDescriptor->InterfaceDescriptorList[InterfaceIndex]->bInterfaceNumber == InterfaceInformation->InterfaceNumber)
            {
                // found interface entry
                FoundInterface = TRUE;
                break;
            }
        }

        if (!FoundInterface)
        {
            //
            // invalid parameter
            //
            DPRINT1("InterfaceInformation InterfaceNumber %x Alternative %x NumberOfPipes %x not found\n", InterfaceInformation->InterfaceNumber, InterfaceInformation->AlternateSetting, InterfaceInformation->NumberOfPipes);
            return STATUS_INVALID_PARAMETER;
        }

        //
        // now query the total interface list
        //
        Entry = NULL;
        for (InterfaceIndex = 0; InterfaceIndex < PDODeviceExtension->InterfaceListCount; InterfaceIndex++)
        {
            if (PDODeviceExtension->InterfaceList[InterfaceIndex].Interface->InterfaceNumber == InterfaceInformation->InterfaceNumber)
            {
                //
                // found entry
                //
                Entry = &PDODeviceExtension->InterfaceList[InterfaceIndex];
            }
        }

        //
        // sanity check
        //
        if (!Entry)
        {
            //
            // interface not found in global list
            //
            DPRINT1("[USBCCGP] Interface %u not found in interface list\n", InterfaceInformation->InterfaceNumber);
            return STATUS_UNSUCCESSFUL;
        }

        NeedSelect = FALSE;
        if (Entry->InterfaceDescriptor->bAlternateSetting == InterfaceInformation->AlternateSetting)
        {
            for(InterfaceIndex = 0; InterfaceIndex < InterfaceInformation->NumberOfPipes; InterfaceIndex++)
            {
                if (InterfaceInformation->Pipes[InterfaceIndex].MaximumTransferSize != Entry->Interface->Pipes[InterfaceIndex].MaximumTransferSize)
                {
                    //
                    // changed interface
                    //
                    NeedSelect = TRUE;
                }
            }
        }
        else
        {
            //
            // need select as the interface number differ
            //
            NeedSelect = TRUE;
        }

        if (!NeedSelect)
        {
            //
            // interface is already selected
            //
            ASSERT(Length >= Entry->Interface->Length);
            if (Entry->Interface->Length == 0 || Entry->Interface->Length > Length)
                return STATUS_INVALID_PARAMETER;
            RtlCopyMemory(InterfaceInformation, Entry->Interface, Entry->Interface->Length);

            //
            // adjust remaining buffer size
            //
            ASSERT(Entry->Interface->Length);
            Length -= Entry->Interface->Length;

            //
            // move to next output interface information
            //
            InterfaceInformation = (PUSBD_INTERFACE_INFORMATION)((ULONG_PTR)InterfaceInformation + Entry->Interface->Length);
        }
        else
        {
            //
            // select interface
            //
            DPRINT("Selecting InterfaceIndex %lu AlternateSetting %lu NumberOfPipes %lu\n", InterfaceInformation->InterfaceNumber, InterfaceInformation->AlternateSetting, InterfaceInformation->NumberOfPipes);

            AltDescriptor = USBD_ParseConfigurationDescriptorEx(PDODeviceExtension->ConfigurationDescriptor,
                                                                PDODeviceExtension->ConfigurationDescriptor,
                                                                InterfaceInformation->InterfaceNumber,
                                                                InterfaceInformation->AlternateSetting,
                                                                -1, -1, -1);
            if (!AltDescriptor)
            {
                DPRINT1("[USBCCGP] Interface %u has no alternate setting %u\n", InterfaceInformation->InterfaceNumber, InterfaceInformation->AlternateSetting);
                return STATUS_INVALID_PARAMETER;
            }
            ASSERT(AltDescriptor->bInterfaceNumber == InterfaceInformation->InterfaceNumber);
            ASSERT(AltDescriptor->bAlternateSetting == InterfaceInformation->AlternateSetting);

            InterfaceLength = GET_USBD_INTERFACE_SIZE(AltDescriptor->bNumEndpoints);
            if (InterfaceInformation->Length < InterfaceLength)
                return STATUS_INVALID_PARAMETER;

            //
            // build urb
            //
            NewUrb = AllocateItem(NonPagedPool, GET_SELECT_INTERFACE_REQUEST_SIZE(AltDescriptor->bNumEndpoints));
            if (!NewUrb)
            {
                //
                // no memory
                //
                return STATUS_INSUFFICIENT_RESOURCES;
            }

            //
            // now prepare interface urb
            //
            UsbBuildSelectInterfaceRequest(NewUrb, (USHORT)GET_SELECT_INTERFACE_REQUEST_SIZE(AltDescriptor->bNumEndpoints), PDODeviceExtension->ConfigurationHandle, InterfaceInformation->InterfaceNumber, InterfaceInformation->AlternateSetting);
            NewUrb->UrbSelectInterface.Interface.Length = (USHORT)InterfaceLength;
            for (PipeIndex = 0; PipeIndex < AltDescriptor->bNumEndpoints; PipeIndex++)
            {
                NewUrb->UrbSelectInterface.Interface.Pipes[PipeIndex].MaximumTransferSize = InterfaceInformation->Pipes[PipeIndex].MaximumTransferSize;
                NewUrb->UrbSelectInterface.Interface.Pipes[PipeIndex].PipeFlags = InterfaceInformation->Pipes[PipeIndex].PipeFlags;
                NewUrb->UrbSelectInterface.Interface.Pipes[PipeIndex].MaximumPacketSize = InterfaceInformation->Pipes[PipeIndex].MaximumPacketSize;
            }

            SelectedInterface = NULL;
            if (Entry->Interface->Length != InterfaceLength)
            {
                SelectedInterface = AllocateItem(NonPagedPool, InterfaceLength);
                if (!SelectedInterface)
                {
                    FreeItem(NewUrb);
                    return STATUS_INSUFFICIENT_RESOURCES;
                }
            }

            //
            // now select the interface
            //
            Status = USBCCGP_SyncUrbRequest(PDODeviceExtension->NextDeviceObject, NewUrb);
            DPRINT("SelectInterface Status %x\n", Status);

            if (!NT_SUCCESS(Status))
            {
                 //
                 // failed
                 //
                 if (SelectedInterface)
                     FreeItem(SelectedInterface);
                 FreeItem(NewUrb);
                 return Status;
            }

            //
            // update configuration info
            //
            ASSERT(NewUrb->UrbSelectInterface.Interface.Length == InterfaceLength);
            ASSERT(NewUrb->UrbSelectInterface.Interface.NumberOfPipes == AltDescriptor->bNumEndpoints);
            if (SelectedInterface)
            {
                FreeItem(Entry->Interface);
                Entry->Interface = SelectedInterface;
            }
            RtlCopyMemory(Entry->Interface, &NewUrb->UrbSelectInterface.Interface, NewUrb->UrbSelectInterface.Interface.Length);
            ASSERT(Entry->Interface->Length == InterfaceLength);
            Entry->InterfaceDescriptor = AltDescriptor;

            //
            // update provided interface information
            //
            ASSERT(Length >= Entry->Interface->Length);
            if (Entry->Interface->Length == 0 || Entry->Interface->Length > Length)
            {
                FreeItem(NewUrb);
                return STATUS_INVALID_PARAMETER;
            }
            RtlCopyMemory(InterfaceInformation, Entry->Interface, Entry->Interface->Length);

            //
            // decrement remaining buffer size
            //
            ASSERT(Entry->Interface->Length);
            Length -= Entry->Interface->Length;

            //
            // adjust output buffer offset
            //
            InterfaceInformation = (PUSBD_INTERFACE_INFORMATION)((ULONG_PTR)InterfaceInformation + Entry->Interface->Length);

            //
            // free urb
            //
            FreeItem(NewUrb);
        }

    } while(Length);

    //
    // store configuration handle
    //
    Urb->UrbSelectConfiguration.ConfigurationHandle = PDODeviceExtension->ConfigurationHandle;

    DPRINT("[USBCCGP] SelectConfiguration Function %x Completed\n", PDODeviceExtension->FunctionDescriptor->FunctionNumber);

    //
    // done
    //
    return STATUS_SUCCESS;
}

NTSTATUS
PDO_HandleInternalDeviceControl(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    NTSTATUS Status;
    PURB Urb;

    //
    // get current stack location
    //
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    //
    // get device extension
    //
    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

    if (PDODeviceExtension->Removed ||
        !PDODeviceExtension->Present ||
        PDODeviceExtension->FDODeviceExtension->Removing)
    {
        Irp->IoStatus.Status = STATUS_DEVICE_REMOVED;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_DEVICE_REMOVED;
    }

    if (IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB)
    {
        //
        // get urb
        //
        Urb = (PURB)IoStack->Parameters.Others.Argument1;
        ASSERT(Urb);
        DPRINT("IOCTL_INTERNAL_USB_SUBMIT_URB Function %x\n", Urb->UrbHeader.Function);

        if (Urb->UrbHeader.Function == URB_FUNCTION_SELECT_CONFIGURATION)
        {
            //
            // select configuration
            //
            Status = USBCCGP_PDOSelectConfiguration(DeviceObject, Irp);
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }
        else if (Urb->UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE)
        {
            if (Urb->UrbControlDescriptorRequest.DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE)
            {
                //
                // is the buffer big enough
                //
                if (Urb->UrbControlDescriptorRequest.TransferBufferLength < sizeof(USB_DEVICE_DESCRIPTOR))
                {
                    //
                    // invalid buffer size
                    //
                    DPRINT1("[USBCCGP] invalid device descriptor size %lu\n", Urb->UrbControlDescriptorRequest.TransferBufferLength);
                    Urb->UrbControlDescriptorRequest.TransferBufferLength = sizeof(USB_DEVICE_DESCRIPTOR);
                    Irp->IoStatus.Status = STATUS_INVALID_BUFFER_SIZE;
                    IoCompleteRequest(Irp, IO_NO_INCREMENT);
                    return STATUS_INVALID_BUFFER_SIZE;
                }

                //
                // copy device descriptor
                //
                ASSERT(Urb->UrbControlDescriptorRequest.TransferBuffer);
                RtlCopyMemory(Urb->UrbControlDescriptorRequest.TransferBuffer, &PDODeviceExtension->DeviceDescriptor, sizeof(USB_DEVICE_DESCRIPTOR));
                Irp->IoStatus.Status = STATUS_SUCCESS;
                IoCompleteRequest(Irp, IO_NO_INCREMENT);
                return STATUS_SUCCESS;
            }
            else if (Urb->UrbControlDescriptorRequest.DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE)
            {
                //
                // build configuration descriptor
                //
                Status = USBCCGP_BuildConfigurationDescriptor(DeviceObject, Irp);
                Irp->IoStatus.Status = Status;
                IoCompleteRequest(Irp, IO_NO_INCREMENT);
                return Status;
            }
            else if (Urb->UrbControlDescriptorRequest.DescriptorType == USB_STRING_DESCRIPTOR_TYPE)
            {
                PUSB_STRING_DESCRIPTOR StringDescriptor;

                //
                // get the requested string descriptor
                //
                ASSERT(Urb->UrbControlDescriptorRequest.TransferBuffer);
                Status = USBCCGP_GetDescriptor(PDODeviceExtension->FDODeviceExtension->NextDeviceObject,
                                               USB_STRING_DESCRIPTOR_TYPE,
                                               Urb->UrbControlDescriptorRequest.TransferBufferLength,
                                               Urb->UrbControlDescriptorRequest.Index,
                                               Urb->UrbControlDescriptorRequest.LanguageId,
                                               (PVOID*)&StringDescriptor);
                if (NT_SUCCESS(Status))
                {
                    if (StringDescriptor->bLength == 2)
                    {
                        FreeItem(StringDescriptor);
                        Status = STATUS_DEVICE_DATA_ERROR;
                    }
                    else
                    {
                        ULONG CopyLength;
                        if (StringDescriptor->bLength < sizeof(USB_STRING_DESCRIPTOR))
                        {
                            FreeItem(StringDescriptor);
                            Status = STATUS_DEVICE_DATA_ERROR;
                        }
                        else
                        {
                            CopyLength = min((ULONG)StringDescriptor->bLength,
                                             Urb->UrbControlDescriptorRequest.TransferBufferLength);
                            RtlCopyMemory(Urb->UrbControlDescriptorRequest.TransferBuffer,
                                          StringDescriptor,
                                          CopyLength);
                            Urb->UrbControlDescriptorRequest.TransferBufferLength = CopyLength;
                            FreeItem(StringDescriptor);
                            Status = STATUS_SUCCESS;
                        }
                    }
                }
                Irp->IoStatus.Status = Status;
                IoCompleteRequest(Irp, IO_NO_INCREMENT);
                return Status;
            }
        }
        else
        {
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(PDODeviceExtension->NextDeviceObject, Irp);
            return Status;
        }
    }
    else if (IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_GET_PORT_STATUS)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(PDODeviceExtension->NextDeviceObject, Irp);
        return Status;
    }
    else if (IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_RESET_PORT)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(PDODeviceExtension->NextDeviceObject, Irp);
        return Status;
    }
    else if (IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_CYCLE_PORT)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(PDODeviceExtension->NextDeviceObject, Irp);
        return Status;
    }
    else if (IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_REACTOS_USB_GET_KEYBOARD_INTERFACE ||
             IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_REACTOS_USB_QUERY_CAPABILITY)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(PDODeviceExtension->NextDeviceObject, Irp);
        return Status;
    }
    else if (IoStack->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION)
    {
        return USBCCGP_PdoSubmitIdleNotification(DeviceObject, Irp);
    }

    DPRINT1("[USBCCGP] Unhandled IOCTL %x\n", IoStack->Parameters.DeviceIoControl.IoControlCode);

    Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
PDO_HandlePower(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    NTSTATUS Status;
    PIO_STACK_LOCATION IoStack;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;

    IoStack = IoGetCurrentIrpStackLocation(Irp);

    if (IoStack->MinorFunction == IRP_MN_WAIT_WAKE)
        return USBCCGP_PdoWaitWake(DeviceObject, Irp);

    if (IoStack->MinorFunction == IRP_MN_SET_POWER)
    {
        PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
        if (IoStack->Parameters.Power.Type == DevicePowerState)
        {
            if (IoStack->Parameters.Power.State.DeviceState == PowerDeviceD0)
            {
                USBCCGP_PdoCompleteIdleIrp(PDODeviceExtension, STATUS_SUCCESS);
            }
            else if (IoStack->Parameters.Power.State.DeviceState == PowerDeviceD3)
            {
                USBCCGP_PdoCompleteIdleIrp(PDODeviceExtension, STATUS_POWER_STATE_INVALID);
            }
        }
        else if (IoStack->Parameters.Power.Type == SystemPowerState &&
                 IoStack->Parameters.Power.State.SystemState != PowerSystemWorking)
        {
            USBCCGP_PdoCompleteIdleIrp(PDODeviceExtension, STATUS_CANCELLED);
        }
    }

    switch (IoStack->MinorFunction)
    {
        case IRP_MN_SET_POWER:
        case IRP_MN_QUERY_POWER:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;
    }

    Status = Irp->IoStatus.Status;
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}


NTSTATUS
PDO_Dispatch(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;

    /* get stack location */
    IoStack = IoGetCurrentIrpStackLocation(Irp);

    switch(IoStack->MajorFunction)
    {
        case IRP_MJ_PNP:
            return PDO_HandlePnp(DeviceObject, Irp);
        case IRP_MJ_INTERNAL_DEVICE_CONTROL:
            return PDO_HandleInternalDeviceControl(DeviceObject, Irp);
        case IRP_MJ_POWER:
            return PDO_HandlePower(DeviceObject, Irp);
        case IRP_MJ_DEVICE_CONTROL:
            DPRINT1("[USBCCGP] PDO_Dispatch: unknown device control request %lx\n",
                    IoStack->Parameters.DeviceIoControl.IoControlCode);
            Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_INVALID_DEVICE_REQUEST;
        default:
            DPRINT1("[USBCCGP] PDO_Dispatch: unhandled major function %x\n", IoStack->MajorFunction);
            Status = Irp->IoStatus.Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
    }
}
