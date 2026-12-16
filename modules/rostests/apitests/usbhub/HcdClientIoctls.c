/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program cannot send the USB client driver requests to a host controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <usbiodef.h>
#include <usbioctl.h>

typedef union _CLIENT_BUFFER
{
    USB_TRANSPORT_CHARACTERISTICS Transport;
    USB_TRANSPORT_CHARACTERISTICS_CHANGE_REGISTRATION Registration;
    USB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION Notification;
    USB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION Unregistration;
    USB_DEVICE_CHARACTERISTICS Device;
} CLIENT_BUFFER;

static const struct
{
    ULONG Code;
    PCSTR Name;
    ULONG Size;
} Requests[] =
{
    { IOCTL_USB_GET_TRANSPORT_CHARACTERISTICS, "IOCTL_USB_GET_TRANSPORT_CHARACTERISTICS", sizeof(USB_TRANSPORT_CHARACTERISTICS) },
    { IOCTL_USB_REGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE, "IOCTL_USB_REGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE", sizeof(USB_TRANSPORT_CHARACTERISTICS_CHANGE_REGISTRATION) },
    { IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE, "IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE", sizeof(USB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION) },
    { IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE, "IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE", sizeof(USB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION) },
    { IOCTL_USB_GET_DEVICE_CHARACTERISTICS, "IOCTL_USB_GET_DEVICE_CHARACTERISTICS", sizeof(USB_DEVICE_CHARACTERISTICS) },
};

static
VOID
TestController(
    _In_ HANDLE Controller)
{
    CLIENT_BUFFER Buffer;
    DWORD Returned, Error;
    ULONG Index;
    BOOL Result;

    for (Index = 0; Index < _countof(Requests); Index++)
    {
        ZeroMemory(&Buffer, sizeof(Buffer));
        Buffer.Transport.Version = 1;
        Buffer.Registration.ChangeNotificationInputFlags = USB_REGISTER_FOR_TRANSPORT_LATENCY_CHANGE;
        Returned = 0;
        Result = DeviceIoControl(Controller, Requests[Index].Code, &Buffer, Requests[Index].Size,
                                 &Buffer, Requests[Index].Size, &Returned, NULL);
        Error = Result ? ERROR_SUCCESS : GetLastError();
        ok(!Result && Error == ERROR_INVALID_FUNCTION, "%s: %s, error %lu, %lu bytes\n",
           Requests[Index].Name, Result ? "accepted" : "refused", Error, Returned);
    }
}

START_TEST(HcdClientIoctls)
{
    SP_DEVICE_INTERFACE_DATA Interface;
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
    HDEVINFO Set;
    DWORD Index, Size;
    HANDLE Controller;
    ULONG Controllers = 0;

    Set = SetupDiGetClassDevsW(&GUID_DEVINTERFACE_USB_HOST_CONTROLLER, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    for (Index = 0; ; Index++)
    {
        Interface.cbSize = sizeof(Interface);
        if (!SetupDiEnumDeviceInterfaces(Set, NULL, &GUID_DEVINTERFACE_USB_HOST_CONTROLLER, Index, &Interface))
            break;
        Size = 0;
        SetupDiGetDeviceInterfaceDetailW(Set, &Interface, NULL, 0, &Size, NULL);
        Detail = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        Detail->cbSize = sizeof(*Detail);
        if (SetupDiGetDeviceInterfaceDetailW(Set, &Interface, Detail, Size, NULL, NULL))
        {
            Controller = CreateFileW(Detail->DevicePath, GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            ok(Controller != INVALID_HANDLE_VALUE, "%ls cannot be opened: %lu\n", Detail->DevicePath, GetLastError());
            if (Controller != INVALID_HANDLE_VALUE)
            {
                Controllers++;
                TestController(Controller);
                CloseHandle(Controller);
            }
        }
        HeapFree(GetProcessHeap(), 0, Detail);
    }
    SetupDiDestroyDeviceInfoList(Set);
    ok(Controllers != 0, "no USB host controller was found\n");
}
