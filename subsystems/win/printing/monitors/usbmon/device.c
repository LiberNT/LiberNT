/*
 * PROJECT:     LiberNT USB print monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Discover WinUSB printer interfaces and check their IEEE 1284 command set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "usbport.h"
#include <setupapi.h>
#include <string.h>

static const GUID UsbPrinter = {0x536897d7, 0xd789, 0x48ee, {0x8e,0xb3,0x7c,0x01,0xe7,0xe4,0x8f,0x8b}};

BOOL
UsbPortName(PCWSTR Name)
{
    return Name && lstrlenW(Name) == 6 && !wcsncmp(Name, L"USB", 3) &&
           wcsspn(Name + 3, L"0123456789") == 3 && wcscmp(Name + 3, L"000") != 0;
}

DWORD
UsbPortPath(PCWSTR Name, PWSTR Path)
{
    DWORD Size = USBMON_PATH * sizeof(WCHAR), Type, Error;
    HKEY Key;

    if (!UsbPortName(Name))
        return ERROR_INVALID_NAME;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, USBMON_KEY, 0, KEY_QUERY_VALUE, &Key);
    if (Error)
        return Error;
    Error = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)Path, &Size);
    RegCloseKey(Key);
    if (Error)
        return Error;
    if (Type != REG_SZ || Size < 2 * sizeof(WCHAR) || Size % sizeof(WCHAR) ||
        Path[Size / sizeof(WCHAR) - 1] || !Path[0])
        return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

DWORD
UsbDevicePath(DWORD Index, PWSTR Path)
{
    SP_DEVICE_INTERFACE_DATA Data = {0};
    union
    {
        SP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
        BYTE Bytes[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + USBMON_PATH * sizeof(WCHAR)];
    } Buffer;
    HDEVINFO Set;
    DWORD Error = ERROR_SUCCESS;

    Set = SetupDiGetClassDevsW(&UsbPrinter, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Set == INVALID_HANDLE_VALUE)
        return GetLastError();
    Data.cbSize = sizeof(Data);
    Buffer.Detail.cbSize = sizeof(Buffer.Detail);
    if (!SetupDiEnumDeviceInterfaces(Set, NULL, &UsbPrinter, Index, &Data) ||
        !SetupDiGetDeviceInterfaceDetailW(Set, &Data, &Buffer.Detail, sizeof(Buffer), NULL, NULL))
        Error = GetLastError();
    else if (lstrlenW(Buffer.Detail.DevicePath) >= USBMON_PATH)
        Error = ERROR_BUFFER_OVERFLOW;
    else
        lstrcpyW(Path, Buffer.Detail.DevicePath);
    SetupDiDestroyDeviceInfoList(Set);
    return Error;
}

static BOOL
HasToken(const BYTE *Id, DWORD Count, const char *Field, const char *Format, DWORD Length)
{
    DWORD End, Key, Start, EndToken, Pos = 2;

    if (Count < 2)
        return FALSE;
    End = (Id[0] << 8) | Id[1];
    if (End > Count || End < 2)
        return FALSE;
    while (Pos < End)
    {
        Key = Pos;
        while (Pos < End && Id[Pos] != ':' && Id[Pos] != ';')
            ++Pos;
        if (Pos == End)
            break;
        if (Id[Pos] == ':' && ((Pos - Key == 3 && !memcmp(Id + Key, Field, 3)) ||
            (!strcmp(Field, "CMD") && Pos - Key == 11 && !memcmp(Id + Key, "COMMAND SET", 11))))
        {
            do
            {
                ++Pos;
                while (Pos < End && Id[Pos] == ' ')
                    ++Pos;
                Start = Pos;
                while (Pos < End && Id[Pos] != ',' && Id[Pos] != ';')
                    ++Pos;
                EndToken = Pos;
                while (EndToken > Start && Id[EndToken - 1] == ' ')
                    --EndToken;
                if (EndToken - Start == Length && !_strnicmp((const char *)Id + Start, Format, Length))
                    return TRUE;
            } while (Pos < End && Id[Pos] == ',');
        }
        while (Pos < End && Id[Pos] != ';')
            ++Pos;
        ++Pos;
    }
    return FALSE;
}

DWORD
UsbStatus(USB_DEVICE *Device)
{
    WINUSB_SETUP_PACKET Request = {0xa1, 1, 0, Device->Interface, 1};
    ULONG Count;
    BYTE Status;

    if (!WinUsb_ControlTransfer(Device->Usb, Request, &Status, 1, &Count, NULL))
        return GetLastError();
    if (Count != 1)
        return ERROR_INVALID_DATA;
    if (Status & 0x20)
        return ERROR_OUT_OF_PAPER;
    if (!(Status & 0x10))
        return ERROR_NOT_READY;
    return (Status & 8) ? ERROR_SUCCESS : ERROR_GEN_FAILURE;
}

VOID
UsbDisconnect(USB_DEVICE *Device)
{
    if (Device->Usb)
        WinUsb_Free(Device->Usb);
    if (Device->File != INVALID_HANDLE_VALUE)
        CloseHandle(Device->File);
    Device->File = INVALID_HANDLE_VALUE;
    Device->Usb = NULL;
}

static DWORD
SelectPrinter(USB_DEVICE *Device)
{
    USB_INTERFACE_DESCRIPTOR Interface;
    WINUSB_PIPE_INFORMATION Pipe;
    BYTE Id[1024];
    WINUSB_SETUP_PACKET Request = {0xa1, 0, 0, 0, sizeof(Id)};
    ULONG Count, Timeout = 30000;
    UCHAR Index;

    if (!WinUsb_QueryInterfaceSettings(Device->Usb, 0, &Interface))
        return GetLastError();
    if (Interface.bInterfaceClass != 7 || Interface.bInterfaceSubClass != 1 ||
        (Interface.bInterfaceProtocol != 1 && Interface.bInterfaceProtocol != 2))
        return ERROR_NOT_SUPPORTED;
    Device->Interface = Interface.bInterfaceNumber;
    Request.Index = (USHORT)(Device->Interface << 8) | Interface.bAlternateSetting;
    if (!WinUsb_ControlTransfer(Device->Usb, Request, Id, sizeof(Id), &Count, NULL))
        return GetLastError();
    if (Count > sizeof(Id))
        return ERROR_INVALID_DATA;
    Device->Pclm = !HasToken(Id, Count, "CMD", "PDF", 3);
    if (Device->Pclm && !HasToken(Id, Count, "CMD", "PCLm", 4))
        return ERROR_NOT_SUPPORTED;
    Device->Ticket = Device->Pclm && HasToken(Id, Count, "CID", "HPLJPCLMSMV1", 12);
    for (Index = 0; Index < Interface.bNumEndpoints; ++Index)
    {
        if (!WinUsb_QueryPipe(Device->Usb, 0, Index, &Pipe))
            return GetLastError();
        if (Pipe.PipeType == UsbdPipeTypeBulk && !(Pipe.PipeId & 0x80))
        {
            Device->Pipe = Pipe.PipeId;
            if (!WinUsb_SetPipePolicy(Device->Usb, Device->Pipe, PIPE_TRANSFER_TIMEOUT,
                                      sizeof(Timeout), &Timeout))
                return GetLastError();
            return ERROR_SUCCESS;
        }
    }
    return ERROR_INVALID_DATA;
}

DWORD
UsbConnect(USB_DEVICE *Device, PCWSTR Path)
{
    WCHAR Candidate[USBMON_PATH];
    DWORD Index, Error;

    for (Index = 0; ; ++Index)
    {
        Error = UsbDevicePath(Index, Candidate);
        if (Error)
            return Error == ERROR_NO_MORE_ITEMS ? ERROR_DEVICE_NOT_CONNECTED : Error;
        if (!lstrcmpiW(Path, Candidate))
            break;
    }
    Device->File = CreateFileW(Candidate, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (Device->File == INVALID_HANDLE_VALUE)
        return GetLastError();
    Device->Usb = NULL;
    Error = WinUsb_Initialize(Device->File, &Device->Usb) ? SelectPrinter(Device) : GetLastError();
    if (Error)
        UsbDisconnect(Device);
    return Error;
}
