/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB interface switch that fails frees the interface handle it replaced
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/config.c"
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/streams.c"
#include "drivers/usb/usbport/complete.c"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include <hostrt.h>
#include <stdlib.h>
#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag

static int Live;
static BOOLEAN NoMemory;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    if (NoMemory)
        return NULL;
    Live++;
    return malloc(NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    Live--;
    free(Block);
}

#if DBG
PVOID USBPORT_AllocPoolWithTagDbg(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag, PCSTR File, ULONG Line)
{
    return ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag);
}

VOID USBPORT_FreePoolWithTagDbg(PVOID P, ULONG Tag, PCSTR File, ULONG Line)
{
    ExFreePoolWithTag(P, Tag);
}
#endif

static USBPORT_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Fdo;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_CONFIGURATION_HANDLE Configuration;

static VOID Select(const char *Step, UCHAR Interface, BOOLEAN Fail, NTSTATUS Expected, int Handles)
{
    static URB Urb;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    int Linked = 0, Pipes = 0;

    RtlZeroMemory(&Urb, sizeof(Urb));
    Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Urb.UrbSelectInterface.ConfigurationHandle = &Configuration;
    Urb.UrbSelectInterface.Interface.Length = sizeof(USBD_INTERFACE_INFORMATION);
    Urb.UrbSelectInterface.Interface.InterfaceNumber = Interface;
    NoMemory = Fail;
    Status = USBPORT_HandleSelectInterface(&Fdo, NULL, &Urb);
    NoMemory = FALSE;
    for (Entry = Configuration.InterfaceHandleList.Flink; Entry != &Configuration.InterfaceHandleList;
         Entry = Entry->Flink)
        Linked++;
    for (Entry = Device.PipeHandleList.Flink; Entry != &Device.PipeHandleList; Entry = Entry->Flink)
        Pipes++;
    HOST_CHECK_MSG(Status == Expected, "%s: status 0x%08X", Step, (unsigned)Status);
    HOST_CHECK_MSG(Linked == Handles && Pipes == Handles, "%s: %d interfaces and %d pipes are open, expected %d", Step,
                   Linked, Pipes, Handles);
    HOST_CHECK_MSG(Live == Handles, "%s: %d interface handles are allocated, expected %d", Step, Live, Handles);
}

int main(void)
{
#define INTERFACE(n) { sizeof(USB_INTERFACE_DESCRIPTOR), USB_INTERFACE_DESCRIPTOR_TYPE, n, 0, 1 }
#define ENDPOINT(n) { sizeof(USB_ENDPOINT_DESCRIPTOR), USB_ENDPOINT_DESCRIPTOR_TYPE, n, USB_ENDPOINT_TYPE_BULK }
#pragma pack(push, 1)
    static struct
    {
        USB_CONFIGURATION_DESCRIPTOR Configuration;
        struct
        {
            USB_INTERFACE_DESCRIPTOR Interface;
            USB_ENDPOINT_DESCRIPTOR Endpoint;
        } Functions[2];
    } Descriptors = {
        { sizeof(USB_CONFIGURATION_DESCRIPTOR), USB_CONFIGURATION_DESCRIPTOR_TYPE, sizeof(Descriptors), 2 },
        { { INTERFACE(0), ENDPOINT(0x81) }, { INTERFACE(1), ENDPOINT(0x02) } } };
#pragma pack(pop)
    static USBPORT_MINIPORT_INTERFACE Interface;

    Fdo.DeviceExtension = &Extension;
    Extension.Flags = USBPORT_FLAG_HC_STARTED;
    Extension.MiniPortInterface = &Interface;
    KeInitializeSemaphore(&Extension.DeviceSemaphore, 1, 1);
    InitializeListHead(&Device.PipeHandleList);
    InitializeListHead(&Configuration.InterfaceHandleList);
    Configuration.ConfigurationDescriptor = &Descriptors.Configuration;
    Device.ConfigHandle = &Configuration;
    Device.DeviceSpeed = UsbHighSpeed;

    Select("first interface", 0, FALSE, STATUS_SUCCESS, 1);
    Select("second interface", 1, FALSE, STATUS_SUCCESS, 2);
    Select("first interface again", 0, FALSE, STATUS_SUCCESS, 2);
    Select("no memory", 0, TRUE, STATUS_INSUFFICIENT_RESOURCES, 1);
    Select("still no memory", 0, TRUE, STATUS_INSUFFICIENT_RESOURCES, 1);
    Select("after the failure", 0, FALSE, STATUS_SUCCESS, 2);
    Select("no memory for the second", 1, TRUE, STATUS_INSUFFICIENT_RESOURCES, 1);
    return HOST_CHECK_DONE();
}
