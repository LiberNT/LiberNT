/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort device functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

static
VOID
USBPORT_FetchBosDescriptor(IN PUSBPORT_DEVICE_HANDLE DeviceHandle,
                           IN PDEVICE_OBJECT FdoDevice);

static
VOID
USBPORT_ComputeLpmPolicy(IN PUSBPORT_DEVICE_HANDLE DeviceHandle);

NTSTATUS
NTAPI
USBPORT_SendSetupPacket(IN PUSBPORT_DEVICE_HANDLE DeviceHandle,
                        IN PDEVICE_OBJECT FdoDevice,
                        IN PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
                        IN PVOID Buffer,
                        IN ULONG Length,
                        IN OUT PULONG TransferedLen,
                        IN OUT PUSBD_STATUS pUSBDStatus)
{
    PURB Urb;
    PMDL Mdl;
    USBD_STATUS USBDStatus = USBD_STATUS_SUCCESS;
    KEVENT Event;
    NTSTATUS Status;

    DPRINT("USBPORT_SendSetupPacket: DeviceHandle - %p, FdoDevice - %p, SetupPacket - %p, Buffer - %p, Length - %x, TransferedLen - %x, pUSBDStatus - %x\n",
           DeviceHandle,
           FdoDevice,
           SetupPacket,
           Buffer,
           Length,
           TransferedLen,
           pUSBDStatus);

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    Urb = ExAllocatePoolWithTag(NonPagedPool,
                                sizeof(struct _URB_CONTROL_TRANSFER),
                                USB_PORT_TAG);

    if (Urb)
    {
        InterlockedIncrement(&DeviceHandle->DeviceHandleLock);

        RtlZeroMemory(Urb, sizeof(struct _URB_CONTROL_TRANSFER));

        RtlCopyMemory(Urb->UrbControlTransfer.SetupPacket,
                      SetupPacket,
                      sizeof(USB_DEFAULT_PIPE_SETUP_PACKET));

        Urb->UrbHeader.Length = sizeof(struct _URB_CONTROL_TRANSFER);
        Urb->UrbHeader.Function = URB_FUNCTION_CONTROL_TRANSFER;
        Urb->UrbHeader.UsbdDeviceHandle = DeviceHandle;
        Urb->UrbHeader.UsbdFlags = 0;

        Urb->UrbControlTransfer.PipeHandle = &DeviceHandle->PipeHandle;
        Urb->UrbControlTransfer.TransferBufferLength = Length;
        Urb->UrbControlTransfer.TransferBuffer = Buffer;
        Urb->UrbControlTransfer.TransferBufferMDL = NULL;

        Urb->UrbControlTransfer.TransferFlags = USBD_SHORT_TRANSFER_OK |
                                                USBD_TRANSFER_DIRECTION;

        if (SetupPacket->bmRequestType.Dir != BMREQUEST_DEVICE_TO_HOST)
        {
            Urb->UrbControlTransfer.TransferFlags &= ~USBD_TRANSFER_DIRECTION_IN;
        }

        Status = STATUS_SUCCESS;

        if (Length)
        {
            Mdl = IoAllocateMdl(Buffer, Length, FALSE, FALSE, NULL);

            Urb->UrbControlTransfer.TransferBufferMDL = Mdl;

            if (Mdl)
            {
                Urb->UrbHeader.UsbdFlags |= USBD_FLAG_ALLOCATED_MDL;
                MmBuildMdlForNonPagedPool(Mdl);

                KeFlushIoBuffers(Mdl,
                                 (SetupPacket->bmRequestType.Dir == BMREQUEST_DEVICE_TO_HOST),
                                 TRUE);
            }
            else
            {
                USBDStatus = USBD_STATUS_INSUFFICIENT_RESOURCES;
                Status = USBPORT_USBDStatusToNtStatus(NULL,
                                                      USBDStatus);
            }
        }

        if (NT_SUCCESS(Status))
        {
            USBDStatus = USBPORT_AllocateTransfer(FdoDevice,
                                                  Urb,
                                                  NULL,
                                                  NULL,
                                                  &Event);

            if (USBD_SUCCESS(USBDStatus))
            {
                InterlockedIncrement(&DeviceHandle->DeviceHandleLock);

                USBPORT_QueueTransferUrb(Urb);

                /* The transfer core owns the deadline and cancellation. Keep
                 * caller-owned storage alive until hardware retirement completes. */
                KeWaitForSingleObject(&Event, Suspended, KernelMode, FALSE, NULL);
                USBDStatus = Urb->UrbHeader.Status;
            }

            Status = USBPORT_USBDStatusToNtStatus(Urb, USBDStatus);

            if (TransferedLen)
                *TransferedLen = Urb->UrbControlTransfer.TransferBufferLength;

            if (pUSBDStatus)
                *pUSBDStatus = USBDStatus;

            /* No additional cache maintenance required after completion */
        }

        InterlockedDecrement(&DeviceHandle->DeviceHandleLock);
        ExFreePoolWithTag(Urb, USB_PORT_TAG);
    }
    else
    {
        USBDStatus = USBD_STATUS_INSUFFICIENT_RESOURCES;

        if (pUSBDStatus)
            *pUSBDStatus = USBDStatus;

        Status = USBPORT_USBDStatusToNtStatus(NULL,
                                              USBDStatus);
    }

    DPRINT("USBPORT_SendSetupPacket: Status - %x\n", Status);
    return Status;
}

NTSTATUS
NTAPI
USBPORT_CreateDevice(IN OUT PUSB_DEVICE_HANDLE *pUsbdDeviceHandle,
                     IN PDEVICE_OBJECT FdoDevice,
                     IN PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
                     IN USHORT PortStatus,
                     IN USHORT Port)
{
    USB_PORT_STATUS PortStatusUnion;
    PUSBPORT_DEVICE_HANDLE TtDeviceHandle = NULL;
    PUSB2_TT_EXTENSION TtExtension = NULL;
    USHORT port;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    PUSBPORT_PIPE_HANDLE PipeHandle;
    PUSBPORT_ENDPOINT Endpoint;
    BOOL IsOpenedPipe;
    PVOID DeviceDescriptor;
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    ULONG TransferedLen;
    ULONG DescriptorMinSize;
    USHORT MaxPacketSize;
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;
    NTSTATUS Status;

    DPRINT("USBPORT_CreateDevice: PortStatus - %p, Port - %x\n",
           PortStatus,
           Port);

    FdoExtension = FdoDevice->DeviceExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore,
                          Executive,
                          KernelMode,
                          FALSE,
                          NULL);

    if (!USBPORT_ValidateDeviceHandle(FdoDevice, HubDeviceHandle))
    {
        KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                           LOW_REALTIME_PRIORITY,
                           1,
                           FALSE);

        DPRINT1("USBPORT_CreateDevice: Not valid hub DeviceHandle\n");
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    /* The hub has reset the port. Reset an existing controller slot before
     * opening EP0 and reading the descriptor at the default address. */
    if (Packet->ResetDevice && HubDeviceHandle->IsRootHub)
    {
        MPSTATUS MpStatus = Packet->ResetDevice(FdoExtension->MiniPortExt, Port);
        if (MpStatus != MP_STATUS_SUCCESS)
        {
            KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                               LOW_REALTIME_PRIORITY,
                               1,
                               FALSE);
            return STATUS_DEVICE_DATA_ERROR;
        }
    }

    port = Port;

    if (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2 &&
        !(PortStatus & USB_PORT_STATUS_HIGH_SPEED))
    {
        DPRINT1("USBPORT_CreateDevice: USB1 device connected to USB2 port\n");

        TtExtension = USBPORT_GetTt(FdoDevice,
                                    HubDeviceHandle,
                                    &port,
                                    &TtDeviceHandle);

        DPRINT("USBPORT_CreateDevice: TtDeviceHandle - %p, port - %x\n",
               TtDeviceHandle,
               port);
    }

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                       LOW_REALTIME_PRIORITY,
                       1,
                       FALSE);

    DeviceHandle = ExAllocatePoolWithTag(NonPagedPool,
                                         sizeof(USBPORT_DEVICE_HANDLE),
                                         USB_PORT_TAG);

    if (!DeviceHandle)
    {
        DPRINT1("USBPORT_CreateDevice: Not allocated DeviceHandle\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(DeviceHandle, sizeof(USBPORT_DEVICE_HANDLE));

    *pUsbdDeviceHandle = NULL;

    DeviceHandle->TtExtension = TtExtension;
    DeviceHandle->PortNumber = Port;
    DeviceHandle->HubDeviceHandle = HubDeviceHandle;

    /*
     * Derive the initial device speed from the port status. USB 2.0 and USB
     * 3.0 port status fields overlap, so only treat NegotiatedDeviceSpeed as
     * authoritative for SuperSpeed. Otherwise fall back to the classic LOW/HIGH
     * bits used by USB 2.0 ports, including xHCI companion USB 2.0 ports.
     */
    PortStatusUnion.AsUshort16 = PortStatus;
    if ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) &&
        PortStatusUnion.Usb30PortStatus.NegotiatedDeviceSpeed >= 4)
    {
        DeviceHandle->DeviceSpeed = UsbSuperSpeed;
    }
    else if (PortStatus & USB_PORT_STATUS_LOW_SPEED)
    {
        DeviceHandle->DeviceSpeed = UsbLowSpeed;
    }
    else if (PortStatus & USB_PORT_STATUS_HIGH_SPEED)
    {
        DeviceHandle->DeviceSpeed = UsbHighSpeed;
    }
    else
    {
        DeviceHandle->DeviceSpeed = UsbFullSpeed;
    }

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore,
                          Executive,
                          KernelMode,
                          FALSE,
                          NULL);

    PipeHandle = &DeviceHandle->PipeHandle;
    Endpoint = NULL;

    PipeHandle->Flags = PIPE_HANDLE_FLAG_CLOSED;

    PipeHandle->EndpointDescriptor.bLength = sizeof(PipeHandle->EndpointDescriptor);
    PipeHandle->EndpointDescriptor.bDescriptorType = USB_ENDPOINT_DESCRIPTOR_TYPE;

    /*
     * Initial EP0 max-packet size before we have seen the device descriptor.
     *
     * The USB 2.0 / 3.x specs fix EP0 MPS to:
     *  - 64 bytes for all High-Speed devices.
     *  - 512 bytes for all SuperSpeed devices (bMaxPacketSize0 == 9 encoding).
     *
     * Full-/Low-Speed devices still report their literal EP0 MPS in the
     * device descriptor (8/16/32/64), so until we have fetched at least
     * the bMaxPacketSize0 field we start them at 8 bytes here and remap
     * once the descriptor is available.
     *
     * NOTE: The "first 8 bytes only" rule for the initial GET_DESCRIPTOR
     * is enforced via the transfer length, not by programming an invalid
     * EP0 MPS into the controller. High-Speed devices must always use 64
     * and SuperSpeed devices must always use 512 at the hardware level.
     */
    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed)
    {
        PipeHandle->EndpointDescriptor.wMaxPacketSize = 512;
    }
    else if (DeviceHandle->DeviceSpeed == UsbHighSpeed)
    {
        PipeHandle->EndpointDescriptor.wMaxPacketSize = USB_DEFAULT_MAX_PACKET;
    }
    else
    {
        PipeHandle->EndpointDescriptor.wMaxPacketSize = 8;
    }

    InitializeListHead(&DeviceHandle->PipeHandleList);
    InitializeListHead(&DeviceHandle->TtList);

    Status = USBPORT_OpenPipe(FdoDevice,
                              DeviceHandle,
                              PipeHandle,
                              NULL);

    IsOpenedPipe = NT_SUCCESS(Status);

    if (NT_ERROR(Status))
    {
        DPRINT1("USBPORT_CreateDevice: USBPORT_OpenPipe return - %lx\n", Status);

        KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                           LOW_REALTIME_PRIORITY,
                           1,
                           FALSE);

        ExFreePoolWithTag(DeviceHandle, USB_PORT_TAG);

        return Status;
    }

    Endpoint = PipeHandle->Endpoint;

    /* Allocate enough space for the full device descriptor, not just MPS0. */
    DeviceDescriptor = ExAllocatePoolWithTag(NonPagedPool,
                                             sizeof(USB_DEVICE_DESCRIPTOR),
                                             USB_PORT_TAG);

    if (!DeviceDescriptor)
    {
        DPRINT1("USBPORT_CreateDevice: Not allocated DeviceDescriptor\n");
        goto ErrorExit;
    }

    RtlZeroMemory(DeviceDescriptor, sizeof(USB_DEVICE_DESCRIPTOR));
    RtlZeroMemory(&SetupPacket, sizeof(USB_DEFAULT_PIPE_SETUP_PACKET));

    DescriptorMinSize = RTL_SIZEOF_THROUGH_FIELD(USB_DEVICE_DESCRIPTOR,
                                                 bMaxPacketSize0);

    SetupPacket.bmRequestType.Dir = BMREQUEST_DEVICE_TO_HOST;
    SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    SetupPacket.wValue.HiByte = USB_DEVICE_DESCRIPTOR_TYPE;
    SetupPacket.wLength = DescriptorMinSize;

    TransferedLen = 0;

    Status = USBPORT_SendSetupPacket(DeviceHandle,
                                     FdoDevice,
                                     &SetupPacket,
                                     DeviceDescriptor,
                                     DescriptorMinSize,
                                     &TransferedLen,
                                     NULL);

    if (!NT_SUCCESS(Status) || TransferedLen < DescriptorMinSize)
        goto PostDescriptor;

    RtlZeroMemory(&DeviceHandle->DeviceDescriptor,
                  sizeof(USB_DEVICE_DESCRIPTOR));
    RtlCopyMemory(&DeviceHandle->DeviceDescriptor,
                  DeviceDescriptor,
                  (TransferedLen < sizeof(USB_DEVICE_DESCRIPTOR)) ?
                  TransferedLen : sizeof(USB_DEVICE_DESCRIPTOR));

    /*
     * Map bMaxPacketSize0 to an actual max packet size for EP0.
     * For USB 1.x/2.0 this is the literal size (8/16/32/64).
     * For USB 3.x SuperSpeed devices, the encoding is 9 -> 512 bytes.
     *
     * In debug builds we have seen cases where DeviceHandle->DeviceDescriptor
     * remained all zeros even though the transfer for the first 8 bytes of
     * the descriptor completed successfully (e.g. QEMU xHCI SW‑ENUM). To
     * avoid treating those as bogus devices, re-synchronize the cached
     * descriptor from the temporary buffer if it still looks empty here and
     * fall back to a spec‑compliant EP0 MPS whenever the raw value is zero.
     */
    {
        ULONG RawMaxPacketSize;

        if (DeviceHandle->DeviceDescriptor.bLength == 0 &&
            TransferedLen >= DescriptorMinSize &&
            DeviceDescriptor != NULL)
        {
            RtlCopyMemory(&DeviceHandle->DeviceDescriptor,
                          DeviceDescriptor,
                          (TransferedLen < sizeof(USB_DEVICE_DESCRIPTOR)) ?
                          TransferedLen : sizeof(USB_DEVICE_DESCRIPTOR));
        }

        RawMaxPacketSize = DeviceHandle->DeviceDescriptor.bMaxPacketSize0;

        /*
         * Treat a raw value of zero as a malformed descriptor and substitute
         * the minimum legal EP0 size for the negotiated device speed so that
         * enumeration can continue. This mirrors how Windows tolerates some
         * emulated controllers that do not fill bMaxPacketSize0 correctly.
         */
        if (RawMaxPacketSize == 0)
        {
            switch (DeviceHandle->DeviceSpeed)
            {
                case UsbHighSpeed:
                    MaxPacketSize = USB_DEFAULT_MAX_PACKET;
                    break;

                case UsbSuperSpeed:
                    MaxPacketSize = 512;
                    break;

                default:
                    /* Low-/Full-speed: start from 8 bytes for EP0. */
                    MaxPacketSize = 8;
                    break;
            }
        }
        else if (DeviceHandle->DeviceDescriptor.bcdUSB >= 0x0300 &&
                 RawMaxPacketSize == 9)
        {
            MaxPacketSize = 512;
        }
        else
        {
            MaxPacketSize = RawMaxPacketSize;
        }
    }

    if (MaxPacketSize != 8 &&
        MaxPacketSize != 16 &&
        MaxPacketSize != 32 &&
        MaxPacketSize != 64 &&
        MaxPacketSize != 512)
    {
        DPRINT1("USBPORT_CreateDevice: invalid EP0 MPS %u from descriptor\n",
                MaxPacketSize);
        goto PostDescriptor;
    }

    if (DeviceHandle->DeviceSpeed == UsbHighSpeed &&
        MaxPacketSize != USB_DEFAULT_MAX_PACKET)
    {
        DPRINT1("USBPORT_CreateDevice: HS device reported illegal EP0 MPS %u (expected 64)\n",
                MaxPacketSize);
        goto PostDescriptor;
    }

    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed &&
        MaxPacketSize != 512)
    {
        DPRINT1("USBPORT_CreateDevice: SS device reported illegal EP0 MPS %u (expected 512)\n",
                MaxPacketSize);
        goto PostDescriptor;
    }

    PipeHandle->EndpointDescriptor.wMaxPacketSize = (USHORT)MaxPacketSize;

    if (Endpoint)
    {
        Endpoint->EndpointProperties.TotalMaxPacketSize = MaxPacketSize;
        Endpoint->EndpointProperties.MaxPacketSize = MaxPacketSize;
    }

    Status = USBPORT_ReopenPipe(FdoDevice, Endpoint);

    if (!NT_SUCCESS(Status))
        goto PostDescriptor;

    USBPORT_Wait(FdoDevice, 10);

    {
        NTSTATUS InitialStatus = Status;
        ULONG InitialTransferLen = TransferedLen;

        RtlZeroMemory(&SetupPacket, sizeof(USB_DEFAULT_PIPE_SETUP_PACKET));

        SetupPacket.bmRequestType.Dir = BMREQUEST_DEVICE_TO_HOST;
        SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
        SetupPacket.wValue.HiByte = USB_DEVICE_DESCRIPTOR_TYPE;
        SetupPacket.wLength = sizeof(USB_DEVICE_DESCRIPTOR);

        TransferedLen = 0;

        Status = USBPORT_SendSetupPacket(DeviceHandle,
                                         FdoDevice,
                                         &SetupPacket,
                                         DeviceDescriptor,
                                         sizeof(USB_DEVICE_DESCRIPTOR),
                                         &TransferedLen,
                                         NULL);

        /*
         * Some emulated controllers (notably the QEMU/xHCI SW-ENUM path)
         * can complete the full-device GET_DESCRIPTOR with a short length
         * even though the buffer contains a complete, well-formed device
         * descriptor.  Accept any successful transfer that returned at
         * least through bMaxPacketSize0 and copy whatever was delivered.
         */
        if (NT_SUCCESS(Status) &&
            TransferedLen >= DescriptorMinSize)
        {
            ULONG CopyLength =
                (TransferedLen < sizeof(USB_DEVICE_DESCRIPTOR)) ?
                TransferedLen : sizeof(USB_DEVICE_DESCRIPTOR);

            RtlCopyMemory(&DeviceHandle->DeviceDescriptor,
                          DeviceDescriptor,
                          CopyLength);
        }
        else if (!NT_SUCCESS(Status) &&
                 NT_SUCCESS(InitialStatus) &&
                 InitialTransferLen >= DescriptorMinSize)
        {
            Status = STATUS_SUCCESS;
            TransferedLen = InitialTransferLen;
        }
    }

PostDescriptor:

    ExFreePoolWithTag(DeviceDescriptor, USB_PORT_TAG);

    if (NT_SUCCESS(Status) && (TransferedLen >= DescriptorMinSize))
    {
        if ((DeviceHandle->DeviceDescriptor.bLength >= sizeof(USB_DEVICE_DESCRIPTOR)) &&
            (DeviceHandle->DeviceDescriptor.bDescriptorType == USB_DEVICE_DESCRIPTOR_TYPE))
        {
            /*
             * Re-evaluate EP0 max-packet size using the same mapping as
             * above so that SuperSpeed devices (bcdUSB >= 0x0300 with
             * bMaxPacketSize0 == 9 -> 512 bytes) and emulated devices
             * with a bogus zero value are accepted here too.
             */
            {
                ULONG RawMaxPacketSize = DeviceHandle->DeviceDescriptor.bMaxPacketSize0;

                if (RawMaxPacketSize == 0)
                {
                    switch (DeviceHandle->DeviceSpeed)
                    {
                        case UsbHighSpeed:
                            MaxPacketSize = USB_DEFAULT_MAX_PACKET;
                            break;

                        case UsbSuperSpeed:
                            MaxPacketSize = 512;
                            break;

                        default:
                            MaxPacketSize = 8;
                            break;
                    }
                }
                else if (DeviceHandle->DeviceDescriptor.bcdUSB >= 0x0300 &&
                         RawMaxPacketSize == 9)
                {
                    MaxPacketSize = 512;
                }
                else
                {
                    MaxPacketSize = RawMaxPacketSize;
                }
            }

            if (MaxPacketSize == 8 ||
                MaxPacketSize == 16 ||
                MaxPacketSize == 32 ||
                MaxPacketSize == 64 ||
                MaxPacketSize == 512)
            {
                USBPORT_AddDeviceHandle(FdoDevice, DeviceHandle);

                *pUsbdDeviceHandle = DeviceHandle;

                KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                                   LOW_REALTIME_PRIORITY,
                                   1,
                                   FALSE);

                return Status;
            }
        }
    }

    DPRINT1("USBPORT_CreateDevice: ERROR!!! TransferedLen - %x, Status - %lx\n",
            TransferedLen,
            Status);

    /* Keep the structured dump for anyone building with URB tracing enabled */
    USBPORT_DumpingDeviceDescriptor(&DeviceHandle->DeviceDescriptor);

ErrorExit:

    if (TtExtension && TtDeviceHandle)
    {
        SetupPacket.bmRequestType.Recipient = BMREQUEST_TO_OTHER;
        SetupPacket.bmRequestType.Reserved = 0;
        SetupPacket.bmRequestType.Type = BMREQUEST_CLASS;
        SetupPacket.bmRequestType.Dir = BMREQUEST_HOST_TO_DEVICE;

        /* Table 11-15.  Hub Class Requests */
        if (TtDeviceHandle == HubDeviceHandle)
        {
            SetupPacket.bRequest = USB_REQUEST_RESET_TT;
        }
        else
        {
            SetupPacket.bRequest = USB_REQUEST_CLEAR_TT_BUFFER;
        }

        SetupPacket.wValue.LowByte = 0;
        SetupPacket.wValue.HiByte = 0;
        SetupPacket.wIndex.W = port;
        SetupPacket.wLength = 0;

        USBPORT_SendSetupPacket(TtDeviceHandle,
                                FdoDevice,
                                &SetupPacket,
                                NULL,
                                0,
                                NULL,
                                NULL);
    }

    DPRINT1("USBPORT_CreateDevice: Failed with Status %x, masking to STATUS_DEVICE_DATA_ERROR\n", Status);
    Status = STATUS_DEVICE_DATA_ERROR;

    if (IsOpenedPipe)
    {
        USBPORT_NotifyMiniportRemoveDevice(FdoDevice, DeviceHandle);
        USBPORT_ClosePipe(DeviceHandle, FdoDevice, PipeHandle);
    }

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                       LOW_REALTIME_PRIORITY,
                       1,
                       FALSE);

    ExFreePoolWithTag(DeviceHandle, USB_PORT_TAG);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_InitializeDevice(IN PUSBPORT_DEVICE_HANDLE DeviceHandle,
                         IN PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_ENDPOINT Endpoint;
    USB_DEFAULT_PIPE_SETUP_PACKET CtrlSetup;
    ULONG EffectiveMaxPacketSize;
    ULONG TransferedLen;
    USHORT DeviceAddress = 0;
    UCHAR MaxPacketSize;
    NTSTATUS Status;
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_REGISTRATION_PACKET Packet;
    MPSTATUS MpStatus;

    DPRINT("USBPORT_InitializeDevice: ... \n");

    ASSERT(DeviceHandle != NULL);

    FdoExtension = FdoDevice->DeviceExtension;
    Packet = &FdoExtension->MiniPortInterface->Packet;

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore,
                          Executive,
                          KernelMode,
                          FALSE,
                          NULL);

    /* The miniport ResetDevice callback takes a ROOT port number. For a
     * device behind an external hub, PortNumber is hub-relative and would
     * alias an unrelated root-attached slot; those devices get a fresh slot
     * per enumeration and the hub-port reset was already done by usbhub, so
     * no controller-side device reset is needed. */
    if (Packet->ResetDevice && DeviceHandle->HubDeviceHandle && DeviceHandle->HubDeviceHandle->IsRootHub)
    {
        MpStatus = Packet->ResetDevice(FdoExtension->MiniPortExt,
                                       DeviceHandle->PortNumber);
        if (MpStatus != MP_STATUS_SUCCESS)
        {
            DPRINT1("USBPORT_InitializeDevice: ResetDevice failed on port %u (MpStatus=%lu)\n",
                    DeviceHandle->PortNumber,
                    MpStatus);
            Status = STATUS_DEVICE_DATA_ERROR;
            goto ExitError;
        }
    }

    DeviceAddress = USBPORT_AllocateUsbAddress(FdoDevice);
    ASSERT(DeviceHandle->DeviceAddress == USB_DEFAULT_DEVICE_ADDRESS);

    RtlZeroMemory(&CtrlSetup, sizeof(USB_DEFAULT_PIPE_SETUP_PACKET));

    CtrlSetup.bRequest = USB_REQUEST_SET_ADDRESS;
    CtrlSetup.wValue.W = DeviceAddress;

    Status = USBPORT_SendSetupPacket(DeviceHandle,
                                     FdoDevice,
                                     &CtrlSetup,
                                     NULL,
                                     0,
                                     NULL,
                                     NULL);

    DPRINT("USBPORT_InitializeDevice: DeviceAddress - %x. SendSetupPacket Status - %x\n",
           DeviceAddress,
           Status);

    if (!NT_SUCCESS(Status))
        goto ExitError;

    DeviceHandle->DeviceAddress = DeviceAddress;
    Endpoint = DeviceHandle->PipeHandle.Endpoint;

    Endpoint->EndpointProperties.TotalMaxPacketSize = DeviceHandle->DeviceDescriptor.bMaxPacketSize0;
    Endpoint->EndpointProperties.DeviceAddress = DeviceAddress;

    Status = USBPORT_ReopenPipe(FdoDevice, Endpoint);

    if (!NT_SUCCESS(Status))
        goto ExitError;

    USBPORT_Wait(FdoDevice, 10);

    RtlZeroMemory(&CtrlSetup, sizeof(USB_DEFAULT_PIPE_SETUP_PACKET));

    CtrlSetup.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    CtrlSetup.wValue.HiByte = USB_DEVICE_DESCRIPTOR_TYPE;
    CtrlSetup.wLength = sizeof(USB_DEVICE_DESCRIPTOR);
    CtrlSetup.bmRequestType.B = 0x80;

    /*
     * Issue the final full‑descriptor GET_DESCRIPTOR(DEVICE) with a
     * small retry budget for SuperSpeed devices. Some USB 3.x devices
     * are slow to respond immediately after SET_ADDRESS; giving them
     * a couple of extra attempts here avoids spurious enumeration
     * failures while still failing quickly on real errors.
     */
    TransferedLen = 0;
    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed)
    {
        ULONG attempt;

        for (attempt = 0; attempt < 3; attempt++)
        {
            TransferedLen = 0;

            Status = USBPORT_SendSetupPacket(DeviceHandle,
                                             FdoDevice,
                                             &CtrlSetup,
                                             &DeviceHandle->DeviceDescriptor,
                                             sizeof(USB_DEVICE_DESCRIPTOR),
                                             &TransferedLen,
                                             NULL);

            if (NT_SUCCESS(Status) &&
                TransferedLen == sizeof(USB_DEVICE_DESCRIPTOR))
            {
                break;
            }

            DPRINT1("USBPORT_InitializeDevice: GET_DESCRIPTOR(DEVICE) attempt %lu failed (Status=%x, Len=%lu)\n",
                    attempt + 1,
                    Status,
                    TransferedLen);

            USBPORT_Wait(FdoDevice, 10);
        }
    }
    else
    {
        Status = USBPORT_SendSetupPacket(DeviceHandle,
                                         FdoDevice,
                                         &CtrlSetup,
                                         &DeviceHandle->DeviceDescriptor,
                                         sizeof(USB_DEVICE_DESCRIPTOR),
                                         &TransferedLen,
                                         NULL);
    }

    if (NT_SUCCESS(Status) &&
        TransferedLen == sizeof(USB_DEVICE_DESCRIPTOR))
    {
        ASSERT(DeviceHandle->DeviceDescriptor.bLength >= sizeof(USB_DEVICE_DESCRIPTOR));
        ASSERT(DeviceHandle->DeviceDescriptor.bDescriptorType == USB_DEVICE_DESCRIPTOR_TYPE);
        /*
         * Map bMaxPacketSize0 to the actual EP0 max-packet size.
         * For USB 1.x/2.0 this is the literal value (8/16/32/64).
         * For USB 3.x SuperSpeed devices the encoding is 9 -> 512 bytes.
         * Keep the Endpoint properties in sync with this mapping so that
         * the miniport and USBPORT agree on EP0 transfer sizes.
         */
        MaxPacketSize = DeviceHandle->DeviceDescriptor.bMaxPacketSize0;
        if (DeviceHandle->DeviceDescriptor.bcdUSB >= 0x0300 &&
            MaxPacketSize == 9)
        {
            EffectiveMaxPacketSize = 512;
        }
        else
        {
            EffectiveMaxPacketSize = MaxPacketSize;
        }

        ASSERT((EffectiveMaxPacketSize == 8)  ||
               (EffectiveMaxPacketSize == 16) ||
               (EffectiveMaxPacketSize == 32) ||
               (EffectiveMaxPacketSize == 64) ||
               (EffectiveMaxPacketSize == 512));

        if (DeviceHandle->DeviceSpeed == UsbHighSpeed &&
            EffectiveMaxPacketSize != USB_DEFAULT_MAX_PACKET)
        {
            DPRINT1("USBPORT_InitializeDevice: HS device has illegal EP0 MPS %lu (expected 64)\n",
                    EffectiveMaxPacketSize);
            goto ExitError;
        }

        if (DeviceHandle->DeviceSpeed == UsbSuperSpeed &&
            EffectiveMaxPacketSize != 512)
        {
            DPRINT1("USBPORT_InitializeDevice: SS device has illegal EP0 MPS %lu (expected 512)\n",
                    EffectiveMaxPacketSize);
            goto ExitError;
        }

        if (DeviceHandle->DeviceSpeed == UsbHighSpeed &&
            DeviceHandle->DeviceDescriptor.bDeviceClass == USB_DEVICE_CLASS_HUB)
        {
            DeviceHandle->Flags |= DEVICE_HANDLE_FLAG_USB2HUB;
        }

        Endpoint->EndpointProperties.TotalMaxPacketSize = EffectiveMaxPacketSize;
        Endpoint->EndpointProperties.MaxPacketSize = EffectiveMaxPacketSize;

        /*
         * For devices that support a BOS, retrieve and parse it so that
         * USB 2.0 LPM, SuperSpeed capabilities and Container ID are
         * available in the device handle for later policy and IOCTLs.
         * Failure to retrieve or parse BOS is non-fatal.
         */
        USBPORT_FetchBosDescriptor(DeviceHandle, FdoDevice);

        /*
         * Compute a basic link power management policy for SuperSpeed devices
         * based on the BOS SuperSpeed capability (U1/U2 exit latencies).
         * This only derives per-device flags; actual link state programming
         * is handled separately in the xHCI / hub policy code.
         */
        USBPORT_ComputeLpmPolicy(DeviceHandle);
    }
    else
    {
ExitError:
        DPRINT1("USBPORT_InitializeDevice: ExitError. Status - %x\n", Status);

        USBPORT_RemoveDeviceHandle(FdoDevice, DeviceHandle);
        USBPORT_NotifyMiniportRemoveDevice(FdoDevice, DeviceHandle);
        USBPORT_ClosePipe(DeviceHandle, FdoDevice, &DeviceHandle->PipeHandle);

        if (DeviceAddress)
            USBPORT_FreeUsbAddress(FdoDevice, DeviceAddress);

        KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                           LOW_REALTIME_PRIORITY,
                           1,
                           FALSE);

        ExFreePoolWithTag(DeviceHandle, USB_PORT_TAG);

        return NT_SUCCESS(Status) ? STATUS_DEVICE_DATA_ERROR : Status;
    }

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore,
                       LOW_REALTIME_PRIORITY,
                       1,
                       FALSE);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_GetUsbDescriptor(IN PUSBPORT_DEVICE_HANDLE DeviceHandle,
                         IN PDEVICE_OBJECT FdoDevice,
                         IN UCHAR Type,
                         IN PUCHAR ConfigDesc,
                         IN PULONG ConfigDescSize)
{
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    NTSTATUS Status;

    DPRINT("USBPORT_GetUsbDescriptor: Type - %x\n");

    RtlZeroMemory(&SetupPacket, sizeof(USB_DEFAULT_PIPE_SETUP_PACKET));

    SetupPacket.bmRequestType.Dir = BMREQUEST_DEVICE_TO_HOST;
    SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    SetupPacket.wValue.HiByte = Type;
    SetupPacket.wLength = (USHORT)*ConfigDescSize;

    Status = USBPORT_SendSetupPacket(DeviceHandle,
                                     FdoDevice,
                                     &SetupPacket,
                                     ConfigDesc,
                                     *ConfigDescSize,
                                     ConfigDescSize,
                                     NULL);

    return Status;
}

static
VOID
USBPORT_FetchBosDescriptor(IN PUSBPORT_DEVICE_HANDLE DeviceHandle,
                           IN PDEVICE_OBJECT FdoDevice)
{
    USB_BOS_DESCRIPTOR BosHeader;
    ULONG Length;
    NTSTATUS Status;
    PUCHAR BosBuffer = NULL;
    ULONG BosTotalLength;
    PUCHAR Ptr;
    PUCHAR End;

    /*
     * BOS (Binary Object Store) descriptor is only mandatory for USB 3.0+
     * devices. USB 2.1 (0x0210) devices MAY have BOS for LPM support, but
     * USB 2.0 (0x0200) and below devices typically do not support BOS and
     * will STALL the request, causing the endpoint to halt and triggering
     * expensive reset sequences with 5-second timeouts.
     *
     * Skip BOS fetch for USB 2.0 and below to avoid unnecessary stalls.
     */
    if (DeviceHandle->DeviceDescriptor.bcdUSB < 0x0201)
        return;

    RtlZeroMemory(&BosHeader, sizeof(BosHeader));
    Length = sizeof(BosHeader);

    Status = USBPORT_GetUsbDescriptor(DeviceHandle,
                                      FdoDevice,
                                      USB_BOS_DESCRIPTOR_TYPE,
                                      (PUCHAR)&BosHeader,
                                      &Length);

    if (!NT_SUCCESS(Status) ||
        Length < sizeof(USB_BOS_DESCRIPTOR) ||
        BosHeader.bLength < sizeof(USB_BOS_DESCRIPTOR) ||
        BosHeader.bDescriptorType != USB_BOS_DESCRIPTOR_TYPE ||
        BosHeader.wTotalLength < sizeof(USB_BOS_DESCRIPTOR))
    {
        return;
    }

    BosTotalLength = BosHeader.wTotalLength;

    if (BosTotalLength > 512)
        BosTotalLength = 512;

    BosBuffer = ExAllocatePoolWithTag(NonPagedPool,
                                      BosTotalLength,
                                      USB_PORT_TAG);
    if (!BosBuffer)
        return;

    RtlZeroMemory(BosBuffer, BosTotalLength);
    Length = BosTotalLength;

    Status = USBPORT_GetUsbDescriptor(DeviceHandle,
                                      FdoDevice,
                                      USB_BOS_DESCRIPTOR_TYPE,
                                      BosBuffer,
                                      &Length);

    if (!NT_SUCCESS(Status) ||
        Length < sizeof(USB_BOS_DESCRIPTOR))
        goto Done;

    if (Length > BosTotalLength)
        Length = BosTotalLength;

    DeviceHandle->HasBosDescriptor = TRUE;

    Ptr = BosBuffer;
    End = BosBuffer + Length;

    if ((ULONG)(End - Ptr) < sizeof(USB_BOS_DESCRIPTOR))
        goto Done;

    Ptr += ((PUSB_BOS_DESCRIPTOR)Ptr)->bLength;

    while (Ptr + sizeof(USB_COMMON_DESCRIPTOR) <= End)
    {
        PUSB_COMMON_DESCRIPTOR Common;

        Common = (PUSB_COMMON_DESCRIPTOR)Ptr;

        if (Common->bLength < sizeof(USB_COMMON_DESCRIPTOR) ||
            Ptr + Common->bLength > End)
        {
            break;
        }

        if (Common->bDescriptorType == 0x10) /* Device Capability */
        {
            if (Common->bLength >= sizeof(USB_DEVICE_CAPABILITY_USB20_EXTENSION_DESCRIPTOR) &&
                !DeviceHandle->HasUsb20Extension)
            {
                const USB_DEVICE_CAPABILITY_USB20_EXTENSION_DESCRIPTOR *Ext =
                    (const USB_DEVICE_CAPABILITY_USB20_EXTENSION_DESCRIPTOR *)Common;

                if (Ext->bDevCapabilityType == USB_DEVICE_CAPABILITY_USB20_EXTENSION)
                {
                    DeviceHandle->HasUsb20Extension = TRUE;
                    DeviceHandle->Usb20LpmCapable = Ext->bmAttributes.LPMCapable ? TRUE : FALSE;
                    DeviceHandle->Usb20BeslSupported =
                        Ext->bmAttributes.BESLAndAlternateHIRDSupported ? TRUE : FALSE;
                    DeviceHandle->Usb20BaselineBesl = (UCHAR)Ext->bmAttributes.BaselineBESL;
                    DeviceHandle->Usb20DeepBesl = (UCHAR)Ext->bmAttributes.DeepBESL;
                }
            }
            else if (Common->bLength >= sizeof(USB_DEVICE_CAPABILITY_SUPERSPEED_USB_DESCRIPTOR) &&
                     !DeviceHandle->HasSsCapability)
            {
                const USB_DEVICE_CAPABILITY_SUPERSPEED_USB_DESCRIPTOR *Ss =
                    (const USB_DEVICE_CAPABILITY_SUPERSPEED_USB_DESCRIPTOR *)Common;

                if (Ss->bDevCapabilityType == USB_DEVICE_CAPABILITY_SUPERSPEED_USB)
                {
                    DeviceHandle->HasSsCapability = TRUE;
                    DeviceHandle->SsSpeedsSupported = Ss->wSpeedsSupported;
                    DeviceHandle->SsFunctionalitySupport = Ss->bFunctionalitySupport;
                    DeviceHandle->SsU1ExitLatency = Ss->bU1DevExitLat;
                    DeviceHandle->SsU2ExitLatency = Ss->wU2DevExitLat;
                }
            }
            else if (Common->bLength >= sizeof(USB_DEVICE_CAPABILITY_CONTAINER_ID_DESCRIPTOR) &&
                     !DeviceHandle->HasContainerId)
            {
                const USB_DEVICE_CAPABILITY_CONTAINER_ID_DESCRIPTOR *Cid =
                    (const USB_DEVICE_CAPABILITY_CONTAINER_ID_DESCRIPTOR *)Common;

                if (Cid->bDevCapabilityType == USB_DEVICE_CAPABILITY_CONTAINER_ID)
                {
                    DeviceHandle->HasContainerId = TRUE;
                    RtlCopyMemory(DeviceHandle->ContainerId,
                                  Cid->ContainerID,
                                  sizeof(DeviceHandle->ContainerId));
                }
            }
        }

        Ptr += Common->bLength;
    }

Done:
    ExFreePoolWithTag(BosBuffer, USB_PORT_TAG);
}

static
VOID
USBPORT_ComputeLpmPolicy(IN PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    BOOLEAN allowU1 = FALSE;
    BOOLEAN allowU2 = FALSE;

    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed &&
        DeviceHandle->HasSsCapability)
    {
        if (DeviceHandle->SsU1ExitLatency <= USB_DEVICE_CAPABILITY_SUPERSPEED_U1_DEVICE_EXIT_MAX_VALUE)
        {
            allowU1 = TRUE;
        }

        if (DeviceHandle->SsU2ExitLatency <= USB_DEVICE_CAPABILITY_SUPERSPEED_U2_DEVICE_EXIT_MAX_VALUE)
        {
            allowU2 = TRUE;
        }
    }

    DeviceHandle->LpmPolicyComputed = TRUE;
    DeviceHandle->LpmAllowU1 = allowU1;
    DeviceHandle->LpmAllowU2 = allowU2;
}
