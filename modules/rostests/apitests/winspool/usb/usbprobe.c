/*
 * PROJECT:     LiberNT printing tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Probe only the virtual USB printer and send a known bulk stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include <usbprint.h>
#include <winusb.h>
#include <stdio.h>
#include <string.h>

static const GUID NativePrinter = {0x28d78fad, 0x5a12, 0x11d1, {0xae,0x5b,0,0,0xf8,3,0xa8,0xc2}};
static const GUID WinUsbPrinter = {0x536897d7, 0xd789, 0x48ee, {0x8e,0xb3,0x7c,0x01,0xe7,0xe4,0x8f,0x8b}};
static const char Expected[] = "MFG:LiberNT;MDL:USB Test Printer;CLS:PRINTER;CMD:PDF;DES:LiberNT USB Test Printer;";
static const char Marker[] = "LiberNT virtual USB printer bulk test\r\n";

static HANDLE
OpenFixture(const GUID *Class, DWORD Flags)
{
    HDEVINFO Set;
    SP_DEVICE_INTERFACE_DATA Data = {0};
    union
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        BYTE Bytes[4096];
    } Buffer;
    WCHAR Instance[512];
    SP_DEVINFO_DATA Device = {0};
    HANDLE File = INVALID_HANDLE_VALUE;
    DWORD Index;

    Set = SetupDiGetClassDevsW(Class, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return File;
    Data.cbSize = sizeof(Data);
    Device.cbSize = sizeof(Device);
    Buffer.Detail.cbSize = sizeof(Buffer.Detail);
    for (Index = 0; SetupDiEnumDeviceInterfaces(Set, NULL, Class, Index, &Data); ++Index)
    {
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Data, &Buffer.Detail, sizeof(Buffer), NULL, &Device) ||
            !SetupDiGetDeviceInstanceIdW(Set, &Device, Instance, ARRAYSIZE(Instance), NULL))
            continue;
        printf("Interface %ls\n", Instance);
        if (lstrcmpiW(Instance, L"USB\\VID_1209&PID_0001\\LNTUSB001"))
            continue;
        File = CreateFileW(Buffer.Detail.DevicePath, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, Flags, NULL);
        if (File == INVALID_HANDLE_VALUE)
            printf("Open failed %lu\n", GetLastError());
        break;
    }
    SetupDiDestroyDeviceInfoList(Set);
    return File;
}

int main(void)
{
    WINUSB_INTERFACE_HANDLE Usb = NULL;
    HANDLE File;
    WINUSB_SETUP_PACKET Request = {0xa1, 0, 0, 0, 1024};
    BYTE Buffer[1024];
    ULONG Count = 0;
    DWORD Passed = 0;
    BOOL Result;

    File = OpenFixture(&NativePrinter, 0);
    if (File == INVALID_HANDLE_VALUE)
    {
        File = OpenFixture(&WinUsbPrinter, FILE_FLAG_OVERLAPPED);
        if (File == INVALID_HANDLE_VALUE || !WinUsb_Initialize(File, &Usb))
            goto Done;
    }
    ++Passed;
    if (Usb)
        Result = WinUsb_ControlTransfer(Usb, Request, Buffer, sizeof(Buffer), &Count, NULL);
    else
        Result = DeviceIoControl(File, IOCTL_USBPRINT_GET_1284_ID, NULL, 0,
                                 Buffer, sizeof(Buffer), &Count, NULL);
    printf("Device ID result %d, bytes %lu, error %lu\n", Result, Count, Result ? 0 : GetLastError());
    if (!Result || Count < 2 + sizeof(Expected) - 1 || memcmp(Buffer + 2, Expected, sizeof(Expected) - 1) != 0)
        goto Done;
    ++Passed;
    Request.Request = 1;
    Request.Length = 1;
    if (Usb)
        Result = WinUsb_ControlTransfer(Usb, Request, Buffer, 1, &Count, NULL);
    else
        Result = DeviceIoControl(File, IOCTL_USBPRINT_GET_LPT_STATUS, NULL, 0,
                                 Buffer, sizeof(Buffer), &Count, NULL);
    printf("Status result %d, bytes %lu, value %#x\n", Result, Count, Buffer[0]);
    if (!Result || !Count || Buffer[0] != 0x18)
        goto Done;
    ++Passed;
    if (Usb)
        Result = WinUsb_WritePipe(Usb, 1, (PUCHAR)Marker, sizeof(Marker) - 1, &Count, NULL);
    else
        Result = WriteFile(File, Marker, sizeof(Marker) - 1, &Count, NULL);
    printf("Bulk result %d, bytes %lu, error %lu\n", Result, Count, Result ? 0 : GetLastError());
    if (Result && Count == sizeof(Marker) - 1)
        ++Passed;
Done:
    if (Usb)
        WinUsb_Free(Usb);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    printf("USB printer checks passed: %lu/4\n", Passed);
    return 4 - Passed;
}
