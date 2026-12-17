//
// Copyright (c) Microsoft Corporation.  All rights reserved.
//
// Module Name:
//
//     init.c
//
// Abstract:
//
//     This file contain early initialization related definition
//     such as setting up MAC address.
//

#include "precomp.h"

#include "trace.h"
#include "init.tmh"

#include "register.h"
#include "device.h"
#include "mailbox.h"
#include "init.h"
#include <libernt/rpiq_mailbox.h>

RPIQ_PAGED_SEGMENT_BEGIN

/*++

Routine Description:

    RpiqInitOperation is responsible to run initialize any mailbox
    related operation before the rest of the OS is booted.

Arguments:

    Device - A handle to a framework device object.

Return Value:

    NTSTATUS value

--*/
_Use_decl_annotations_
NTSTATUS RpiqInitOperation (
    WDFDEVICE Device,
    WDF_POWER_DEVICE_STATE PreviousState
    )
{
    NTSTATUS status;

    PAGED_CODE();

    // Only perform initialize if this is the first boot
    if (PreviousState != WdfPowerDeviceD3Final) {
        RPIQ_LOG_INFORMATION(
            "This is not first boot %d do nothing",
            PreviousState);
        status = STATUS_SUCCESS;
        goto End;
    }

    DEVICE_CONTEXT* deviceContextPtr = RpiqGetContext(Device);

    // Proceed to boot even if we fail to set MAC address
    status = RpiSetDeviceMacAddress(deviceContextPtr);
    if(!NT_SUCCESS(status)) {
        RPIQ_LOG_ERROR(
            "Failed to set initialize MAC Address %!STATUS!", 
            status);
    }
    status = STATUS_SUCCESS;
    
End:
    
    return status;
}

/*++

Routine Description:

    RpiSetDeviceMacAddress would query the mailbox interface for the MAC 
    address and save it into registry. The GUID and device ID is based on RPi.
    Setting this early in boot time before network driver is loaded and before
    enabling mailbox interrupt.

Arguments:

    Device - A handle to a framework device object.

Return Value:
    
    NTSTATUS value

--*/

WCHAR macAddrStrGlobal[13] = { 0 };

_Use_decl_annotations_
NTSTATUS RpiSetDeviceMacAddress (
    DEVICE_CONTEXT* DeviceContextPtr
    )
{
    NTSTATUS status;
    MAILBOX_GET_MAC_ADDRESS Property = {0};
    MAILBOX_GET_MAC_ADDRESS* macAddrProperty = &Property;

    PAGED_CODE();

    INIT_MAILBOX_GET_BOARD_MAC_ADDRESS(macAddrProperty);
    status = RpiqFirmwareProperty(DeviceContextPtr->FirmwareMailbox, macAddrProperty, sizeof(Property));
    if (!NT_SUCCESS(status)) {
        RPIQ_LOG_ERROR(
            "Failed to set query MAC address %!STATUS!",
            status);
        goto End;
    }

    if (macAddrProperty->Header.RequestResponse != RESPONSE_SUCCESS) {
        RPIQ_LOG_ERROR("Firmware rejected MAC address query");
        status = STATUS_UNSUCCESSFUL;
        goto End;
    }

    // The next step is to save this mac address into global.
    // When got a notification of NDIS interface ready, this mac address will 
    // be write into registry.
    status = RtlStringCchPrintfW(
        macAddrStrGlobal,
        ARRAYSIZE(macAddrStrGlobal),
        L"%02X%02X%02X%02X%02X%02X",
        macAddrProperty->MACAddress[0],
        macAddrProperty->MACAddress[1],
        macAddrProperty->MACAddress[2],
        macAddrProperty->MACAddress[3],
        macAddrProperty->MACAddress[4],
        macAddrProperty->MACAddress[5]);
    if (!NT_SUCCESS(status)) {
        RPIQ_LOG_ERROR(
            "Failed to save MAC address global %!STATUS!",
            status);
        goto End;
    }

	RPIQ_LOG_INFORMATION("Save MAC addres %S in global", macAddrStrGlobal);

End:

    return status;
}

RPIQ_PAGED_SEGMENT_END
