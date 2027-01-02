/*
 * PROJECT:     LiberNT USB print monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Classic USB printer transport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once
#include <windows.h>
#include <winusb.h>

#define USBMON_NAME L"USB Monitor"
#define USBMON_KEY L"SYSTEM\\CurrentControlSet\\Control\\Print\\Monitors\\USB Monitor\\Ports"
#define USBMON_PATH 1024
#define USBMON_MAX_PORTS 999

typedef struct
{
    HANDLE File;
    WINUSB_INTERFACE_HANDLE Usb;
    UCHAR Pipe;
    UCHAR Interface;
    BOOL Pclm;
    BOOL Ticket;
} USB_DEVICE;

DWORD UsbDevicePath(DWORD Index, PWSTR Path);
DWORD UsbConnect(USB_DEVICE *Device, PCWSTR Path);
DWORD UsbStatus(USB_DEVICE *Device);
VOID UsbDisconnect(USB_DEVICE *Device);
DWORD UsbPortPath(PCWSTR Name, PWSTR Path);
BOOL UsbPortName(PCWSTR Name);
