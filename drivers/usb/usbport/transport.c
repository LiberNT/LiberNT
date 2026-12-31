/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What drivers ask about the speed of the bus and its frame clock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

static
ULONGLONG
USBPORT_QueryMaxBandwidth(IN PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    ULONG MiniportFlags = 0;

    if (FdoExtension->MiniPortInterface)
        MiniportFlags = FdoExtension->MiniPortInterface->Packet.MiniPortFlags;

    if (MiniportFlags & USB_MINIPORT_FLAGS_USB3)
        return 5000000000ULL;

    if (MiniportFlags & USB_MINIPORT_FLAGS_USB2)
        return 480000000ULL;

    return 12000000ULL;
}

static
ULONG
USBPORT_QueryDefaultLatency(IN PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    ULONG MiniportFlags = 0;

    if (FdoExtension->MiniPortInterface)
        MiniportFlags = FdoExtension->MiniPortInterface->Packet.MiniPortFlags;

    if (MiniportFlags & USB_MINIPORT_FLAGS_USB3)
        return 0;

    if (MiniportFlags & USB_MINIPORT_FLAGS_USB2)
        return 1;

    return 5;
}

static
VOID
USBPORT_FillTransportCharacteristics(IN PUSBPORT_DEVICE_EXTENSION FdoExtension,
                                     OUT PUSB_TRANSPORT_CHARACTERISTICS Characteristics)
{
    RtlZeroMemory(Characteristics, sizeof(*Characteristics));
    Characteristics->Version = USB_TRANSPORT_CHARACTERISTICS_VERSION_1;
    Characteristics->TransportCharacteristicsFlags =
        USB_TRANSPORT_CHARACTERISTICS_LATENCY_AVAILABLE |
        USB_TRANSPORT_CHARACTERISTICS_BANDWIDTH_AVAILABLE;

    Characteristics->CurrentRoundtripLatencyInMilliSeconds =
        USBPORT_QueryDefaultLatency(FdoExtension);
    Characteristics->MaxPotentialBandwidth =
        USBPORT_QueryMaxBandwidth(FdoExtension);
}

static
VOID
USBPORT_FillDeviceCharacteristics(IN PUSBPORT_DEVICE_EXTENSION FdoExtension,
                                  OUT PUSB_DEVICE_CHARACTERISTICS Characteristics)
{
    ULONG Latency = USBPORT_QueryDefaultLatency(FdoExtension);

    RtlZeroMemory(Characteristics, sizeof(*Characteristics));
    Characteristics->Version = USB_DEVICE_CHARACTERISTICS_VERSION_1;
    Characteristics->UsbDeviceCharacteristicsFlags =
        USB_DEVICE_CHARACTERISTICS_MAXIMUM_PATH_DELAYS_AVAILABLE;
    Characteristics->MaximumSendPathDelayInMilliSeconds = Latency;
    Characteristics->MaximumCompletionPathDelayInMilliSeconds = Latency;
}

static
VOID
NTAPI
USBPORT_CancelTransportNotificationIrp(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_TRANSPORT_REGISTRATION Registration;
    PLIST_ENTRY ListEntry;
    KIRQL OldIrql;

    FdoExtension = DeviceObject->DeviceExtension;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    /* The registration can be gone already, so look for it */
    KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);
    for (ListEntry = FdoExtension->Aux.TransportRegistrationList.Flink;
         ListEntry != &FdoExtension->Aux.TransportRegistrationList;
         ListEntry = ListEntry->Flink)
    {
        Registration = CONTAINING_RECORD(ListEntry,
                                         USBPORT_TRANSPORT_REGISTRATION,
                                         ListEntry);
        if (Registration->PendingIrp == Irp)
        {
            Registration->PendingIrp = NULL;
            break;
        }
    }
    KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);

    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
NTAPI
USBPORT_CompleteTransportNotificationIrp(
    IN PUSBPORT_DEVICE_EXTENSION FdoExtension,
    IN PIRP Irp,
    IN NTSTATUS Status,
    IN BOOLEAN UpdateData)
{
    KIRQL CancelIrql;

    if (!Irp)
        return;

    IoAcquireCancelSpinLock(&CancelIrql);
    if (!IoSetCancelRoutine(Irp, NULL))
    {
        IoReleaseCancelSpinLock(CancelIrql);
        return;
    }

    if (Irp->Cancel)
        Status = STATUS_CANCELLED;

    IoReleaseCancelSpinLock(CancelIrql);

    if (Status == STATUS_SUCCESS && UpdateData)
    {
        PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION Notification;
        PIO_STACK_LOCATION IoStack;

        IoStack = IoGetCurrentIrpStackLocation(Irp);
        Notification = Irp->AssociatedIrp.SystemBuffer;

        if (Notification &&
            IoStack->Parameters.DeviceIoControl.InputBufferLength >= sizeof(*Notification))
        {
            USBPORT_FillTransportCharacteristics(FdoExtension,
                                                 &Notification->UsbTransportCharacteristics);
            Irp->IoStatus.Information = sizeof(*Notification);
        }
        else
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            Irp->IoStatus.Information = 0;
        }
    }
    else
    {
        Irp->IoStatus.Information = 0;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

VOID
NTAPI
USBPORT_SignalTransportChange(
    IN PUSBPORT_DEVICE_EXTENSION FdoExtension,
    IN ULONG ChangeFlags)
{
    PLIST_ENTRY ListEntry;
    PUSBPORT_TRANSPORT_REGISTRATION Registration;
    KIRQL OldIrql;

    if (ChangeFlags == 0)
    {
        ChangeFlags = USB_REGISTER_FOR_TRANSPORT_LATENCY_CHANGE |
                      USB_REGISTER_FOR_TRANSPORT_BANDWIDTH_CHANGE;
    }

    KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);

RestartScan:
    ListEntry = FdoExtension->Aux.TransportRegistrationList.Flink;
    while (ListEntry != &FdoExtension->Aux.TransportRegistrationList)
    {
        Registration = CONTAINING_RECORD(ListEntry,
                                         USBPORT_TRANSPORT_REGISTRATION,
                                         ListEntry);

        if (Registration->PendingIrp)
        {
            ULONG Flags = Registration->Flags;

            if (Flags == 0)
            {
                Flags = USB_REGISTER_FOR_TRANSPORT_LATENCY_CHANGE |
                        USB_REGISTER_FOR_TRANSPORT_BANDWIDTH_CHANGE;
            }

            if ((Flags & ChangeFlags) != 0)
            {
                PIRP Irp = Registration->PendingIrp;
                Registration->PendingIrp = NULL;

                KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);

                USBPORT_CompleteTransportNotificationIrp(FdoExtension,
                                                         Irp,
                                                         STATUS_SUCCESS,
                                                         TRUE);

                KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);
                goto RestartScan;
            }
        }

        ListEntry = ListEntry->Flink;
    }

    KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);
}

VOID
NTAPI
USBPORT_InvalidateTimeSyncGeneration(
    IN PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PLIST_ENTRY ListEntry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, &OldIrql);
    FdoExtension->Aux.NextTimeSyncId++;
    if (FdoExtension->Aux.NextTimeSyncId == 0)
        FdoExtension->Aux.NextTimeSyncId = 1;

    ListEntry = FdoExtension->Aux.TimeSyncTrackingList.Flink;
    while (ListEntry != &FdoExtension->Aux.TimeSyncTrackingList)
    {
        PUSBPORT_TIMESYNC_CONTEXT Context;

        Context = CONTAINING_RECORD(ListEntry,
                                    USBPORT_TIMESYNC_CONTEXT,
                                    ListEntry);
        Context->GenerationID = FdoExtension->Aux.NextTimeSyncId;
        ListEntry = ListEntry->Flink;
    }

    KeReleaseSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, OldIrql);
}

static
BOOLEAN
USBPORT_IsClientDriverIoctl(IN ULONG ControlCode)
{
    return ControlCode == IOCTL_USB_GET_TRANSPORT_CHARACTERISTICS ||
           ControlCode == IOCTL_USB_REGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE ||
           ControlCode == IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE ||
           ControlCode == IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE ||
           ControlCode == IOCTL_USB_GET_DEVICE_CHARACTERISTICS;
}

/*
 * Returns STATUS_PENDING for a request that is completed later, all others the caller completes. *Information is 0
 * before the call.
 */
NTSTATUS
USBPORT_TransportDeviceControl(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PULONG_PTR Information)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG ControlCode = IoStack->Parameters.DeviceIoControl.IoControlCode;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    if (Irp->RequestorMode != KernelMode && USBPORT_IsClientDriverIoctl(ControlCode))
        return STATUS_INVALID_DEVICE_REQUEST;

    switch (ControlCode)
    {
        case IOCTL_USB_GET_TRANSPORT_CHARACTERISTICS:
        {
            PUSB_TRANSPORT_CHARACTERISTICS Transport;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Transport))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Transport = Irp->AssociatedIrp.SystemBuffer;
            USBPORT_FillTransportCharacteristics(FdoExtension, Transport);
            *Information = sizeof(*Transport);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_USB_REGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE:
        {
            PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_REGISTRATION Registration;
            PUSBPORT_TRANSPORT_REGISTRATION Entry;
            KIRQL OldIrql;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Registration))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Registration = Irp->AssociatedIrp.SystemBuffer;

            Entry = ExAllocatePoolWithTag(NonPagedPool,
                                          sizeof(*Entry),
                                          USB_PORT_TAG);
            if (!Entry)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }

            Entry->Handle = (USB_CHANGE_REGISTRATION_HANDLE)Entry;
            Entry->Flags = Registration->ChangeNotificationInputFlags;
            Entry->PendingIrp = NULL;

            KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);
            InsertTailList(&FdoExtension->Aux.TransportRegistrationList, &Entry->ListEntry);
            KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);

            Registration->Handle = Entry->Handle;
            USBPORT_FillTransportCharacteristics(FdoExtension,
                                                 &Registration->UsbTransportCharacteristics);

            *Information = sizeof(*Registration);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE:
        {
            PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION Notification;
            PLIST_ENTRY ListEntry;
            PUSBPORT_TRANSPORT_REGISTRATION Entry;
            KIRQL OldIrql;
            KIRQL CancelIrql;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Notification))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Notification = Irp->AssociatedIrp.SystemBuffer;
            Status = STATUS_INVALID_PARAMETER;

            KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);
            ListEntry = FdoExtension->Aux.TransportRegistrationList.Flink;
            while (ListEntry != &FdoExtension->Aux.TransportRegistrationList)
            {
                Entry = CONTAINING_RECORD(ListEntry,
                                          USBPORT_TRANSPORT_REGISTRATION,
                                          ListEntry);
                if (Entry->Handle == Notification->Handle)
                {
                    if (Entry->PendingIrp)
                    {
                        Status = STATUS_DEVICE_BUSY;
                        break;
                    }

                    /* The IRP can be completed as soon as both locks are released */
                    IoAcquireCancelSpinLock(&CancelIrql);
                    if (Irp->Cancel)
                    {
                        Status = STATUS_CANCELLED;
                    }
                    else
                    {
                        Irp->IoStatus.Status = STATUS_PENDING;
                        Irp->IoStatus.Information = 0;
                        IoMarkIrpPending(Irp);
                        IoSetCancelRoutine(Irp, USBPORT_CancelTransportNotificationIrp);
                        Entry->PendingIrp = Irp;
                        Status = STATUS_PENDING;
                    }
                    IoReleaseCancelSpinLock(CancelIrql);
                    break;
                }

                ListEntry = ListEntry->Flink;
            }
            KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);

            if (Status == STATUS_PENDING)
                return Status;

            break;
        }

        case IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE:
        {
            PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION Unregister;
            PLIST_ENTRY ListEntry;
            PUSBPORT_TRANSPORT_REGISTRATION Entry;
            BOOLEAN Found = FALSE;
            KIRQL OldIrql;
            PIRP PendingIrp = NULL;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Unregister))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Unregister = Irp->AssociatedIrp.SystemBuffer;

            KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);
            ListEntry = FdoExtension->Aux.TransportRegistrationList.Flink;
            while (ListEntry != &FdoExtension->Aux.TransportRegistrationList)
            {
                Entry = CONTAINING_RECORD(ListEntry,
                                          USBPORT_TRANSPORT_REGISTRATION,
                                          ListEntry);
                if (Entry->Handle == Unregister->Handle)
                {
                    RemoveEntryList(&Entry->ListEntry);
                    PendingIrp = Entry->PendingIrp;
                    Entry->PendingIrp = NULL;
                    Found = TRUE;
                    break;
                }

                ListEntry = ListEntry->Flink;
            }
            KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);

            if (!Found)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            if (PendingIrp)
            {
                USBPORT_CompleteTransportNotificationIrp(FdoExtension,
                                                         PendingIrp,
                                                         STATUS_CANCELLED,
                                                         FALSE);
            }

            ExFreePoolWithTag(Entry, USB_PORT_TAG);
            *Information = sizeof(*Unregister);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_USB_GET_DEVICE_CHARACTERISTICS:
        {
            PUSB_DEVICE_CHARACTERISTICS Characteristics;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Characteristics))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Characteristics = Irp->AssociatedIrp.SystemBuffer;
            USBPORT_FillDeviceCharacteristics(FdoExtension, Characteristics);
            *Information = sizeof(*Characteristics);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_USB_START_TRACKING_FOR_TIME_SYNC:
        {
            PUSB_START_TRACKING_FOR_TIME_SYNC_INFORMATION TrackingInfo;
            PUSBPORT_TIMESYNC_CONTEXT Context;
            KIRQL OldIrql;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*TrackingInfo))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            TrackingInfo = Irp->AssociatedIrp.SystemBuffer;

            Context = ExAllocatePoolWithTag(NonPagedPool,
                                            sizeof(*Context),
                                            USB_PORT_TAG);
            if (!Context)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }

            Context->Handle = (HANDLE)Context;
            if (FdoExtension->Aux.NextTimeSyncId == 0)
                FdoExtension->Aux.NextTimeSyncId = 1;
            Context->GenerationID = FdoExtension->Aux.NextTimeSyncId;

            KeAcquireSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, &OldIrql);
            InsertTailList(&FdoExtension->Aux.TimeSyncTrackingList, &Context->ListEntry);
            KeReleaseSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, OldIrql);

            TrackingInfo->TimeTrackingHandle = Context->Handle;
            *Information = sizeof(*TrackingInfo);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_USB_STOP_TRACKING_FOR_TIME_SYNC:
        {
            PUSB_STOP_TRACKING_FOR_TIME_SYNC_INFORMATION StopInfo;
            PLIST_ENTRY ListEntry;
            PUSBPORT_TIMESYNC_CONTEXT Context = NULL;
            KIRQL OldIrql;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*StopInfo))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            StopInfo = Irp->AssociatedIrp.SystemBuffer;

            KeAcquireSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, &OldIrql);
            ListEntry = FdoExtension->Aux.TimeSyncTrackingList.Flink;
            while (ListEntry != &FdoExtension->Aux.TimeSyncTrackingList)
            {
                Context = CONTAINING_RECORD(ListEntry,
                                            USBPORT_TIMESYNC_CONTEXT,
                                            ListEntry);
                if (Context->Handle == StopInfo->TimeTrackingHandle)
                {
                    RemoveEntryList(&Context->ListEntry);
                    break;
                }

                Context = NULL;
                ListEntry = ListEntry->Flink;
            }
            KeReleaseSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, OldIrql);

            if (!Context)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            ExFreePoolWithTag(Context, USB_PORT_TAG);
            *Information = sizeof(*StopInfo);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_USB_GET_FRAME_NUMBER_AND_QPC_FOR_TIME_SYNC:
        {
            PUSB_FRAME_NUMBER_AND_QPC_FOR_TIME_SYNC_INFORMATION FrameInfo;
            PLIST_ENTRY ListEntry;
            PUSBPORT_TIMESYNC_CONTEXT Context = NULL;
            ULONG GenerationId = 0;
            KIRQL OldIrql;
            LARGE_INTEGER PerfFreq;
            LARGE_INTEGER Counter;
            ULONG FrameNumber = 0;
            ULONG MicroFrame = 0;
            PUSBPORT_REGISTRATION_PACKET Packet;

            if (!Irp->AssociatedIrp.SystemBuffer ||
                IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*FrameInfo))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            FrameInfo = Irp->AssociatedIrp.SystemBuffer;

            KeAcquireSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, &OldIrql);
            ListEntry = FdoExtension->Aux.TimeSyncTrackingList.Flink;
            while (ListEntry != &FdoExtension->Aux.TimeSyncTrackingList)
            {
                Context = CONTAINING_RECORD(ListEntry,
                                            USBPORT_TIMESYNC_CONTEXT,
                                            ListEntry);
                if (Context->Handle == FrameInfo->TimeTrackingHandle)
                {
                    GenerationId = Context->GenerationID;
                    break;
                }

                Context = NULL;
                ListEntry = ListEntry->Flink;
            }
            KeReleaseSpinLock(&FdoExtension->Aux.TimeSyncSpinLock, OldIrql);

            if (!Context)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            Counter = KeQueryPerformanceCounter(&PerfFreq);

            Packet = FdoExtension->MiniPortInterface ?
                     &FdoExtension->MiniPortInterface->Packet :
                     NULL;

            /* FIXME: the miniport is asked while the controller sleeps too */
            if (Packet && Packet->Get32BitFrameNumber)
            {
                KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
                FrameNumber = Packet->Get32BitFrameNumber(FdoExtension->MiniPortExt);
                KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);
            }

            if (Packet &&
                (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2))
            {
                MicroFrame = FrameNumber & 0x7;
            }

            FrameInfo->QueryPerformanceCounterAtInputFrameOrMicroFrame = Counter;
            FrameInfo->QueryPerformanceCounterFrequency = PerfFreq;
            FrameInfo->PredictedAccuracyInMicroSeconds = 50;
            FrameInfo->CurrentGenerationID = GenerationId;
            FrameInfo->CurrentQueryPerformanceCounter = Counter;
            FrameInfo->CurrentHardwareFrameNumber = FrameNumber & 0x7FF;
            FrameInfo->CurrentHardwareMicroFrameNumber = MicroFrame;
            FrameInfo->CurrentUSBFrameNumber = FrameNumber;

            *Information = sizeof(*FrameInfo);
            Status = STATUS_SUCCESS;
            break;
        }
    }

    return Status;
}
