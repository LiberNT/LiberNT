/*
 * PROJECT:     LiberNT USB print monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Persistent USB ports and per-job bulk transfers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "usbport.h"
#include "pclm.h"
#include <stdlib.h>
#include <winspool.h>
#include <winsplp.h>

typedef struct
{
    WCHAR Path[USBMON_PATH];
    USB_DEVICE Device;
    HANDLE Printer;
    DWORD Job;
    DWORD WriteError;
    PRINT_BUFFER Raster;
} USB_PORT;

static BOOL
Fail(DWORD Error)
{
    SetLastError(Error);
    return FALSE;
}

static PWSTR
PutString(PBYTE *End, PCWSTR String)
{
    DWORD Bytes = (lstrlenW(String) + 1) * sizeof(WCHAR);
    *End -= Bytes;
    CopyMemory(*End, String, Bytes);
    return (PWSTR)*End;
}

static BOOL WINAPI
UsbEnumPorts(HANDLE Monitor, PWSTR Server, DWORD Level, PBYTE Buffer, DWORD Size,
             PDWORD Needed, PDWORD Returned)
{
    HKEY Key;
    WCHAR Name[8];
    DWORD Index, Chars, Count = 0, Error, Unit;
    PBYTE End = Buffer ? Buffer + Size : NULL;
    static const WCHAR Description[] = L"USB printer";

    *Needed = *Returned = 0;
    if (Level != 1 && Level != 2)
        return Fail(ERROR_INVALID_LEVEL);
    Unit = 7 * sizeof(WCHAR) + (Level == 1 ? sizeof(PORT_INFO_1W) :
           sizeof(PORT_INFO_2W) + sizeof(USBMON_NAME) + sizeof(Description));
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, USBMON_KEY, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return TRUE;
    if (Error)
        return Fail(Error);
    for (Index = 0; ; ++Index)
    {
        Chars = ARRAYSIZE(Name);
        Error = RegEnumValueW(Key, Index, Name, &Chars, NULL, NULL, NULL, NULL);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error)
            break;
        if (!UsbPortName(Name))
            continue;
        *Needed += Unit;
        if (Buffer && Size >= *Needed)
        {
            if (Level == 1)
                ((PORT_INFO_1W *)Buffer)[Count].pName = PutString(&End, Name);
            else
            {
                PORT_INFO_2W *Port = &((PORT_INFO_2W *)Buffer)[Count];
                Port->pPortName = PutString(&End, Name);
                Port->pMonitorName = PutString(&End, USBMON_NAME);
                Port->pDescription = PutString(&End, Description);
                Port->fPortType = PORT_TYPE_WRITE;
                Port->Reserved = 0;
            }
        }
        ++Count;
    }
    RegCloseKey(Key);
    if (Error != ERROR_NO_MORE_ITEMS)
        return Fail(Error);
    if (*Needed > Size || (*Needed && !Buffer))
        return Fail(ERROR_INSUFFICIENT_BUFFER);
    *Returned = Count;
    return TRUE;
}

static BOOL WINAPI
UsbOpenPort(HANDLE Monitor, PWSTR Name, PHANDLE Handle)
{
    USB_PORT *Port = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Port));
    DWORD Error;
    if (!Port)
        return Fail(ERROR_NOT_ENOUGH_MEMORY);
    Error = UsbPortPath(Name, Port->Path);
    if (Error)
    {
        HeapFree(GetProcessHeap(), 0, Port);
        return Fail(Error);
    }
    Port->Device.File = INVALID_HANDLE_VALUE;
    *Handle = Port;
    return TRUE;
}

static BOOL WINAPI
UsbStartDoc(HANDLE Handle, PWSTR Printer, DWORD Job, DWORD Level, PBYTE Info)
{
    USB_PORT *Port = Handle;
    DWORD Error;
    if (Port->Device.Usb)
        return Fail(ERROR_BUSY);
    Error = UsbConnect(&Port->Device, Port->Path);
    if (Error)
        return Fail(Error);
    Error = UsbStatus(&Port->Device);
    if (!Error && !OpenPrinterW(Printer, &Port->Printer, NULL))
        Error = GetLastError();
    if (Error)
    {
        UsbDisconnect(&Port->Device);
        return Fail(Error);
    }
    Port->Job = Job;
    Port->WriteError = ERROR_SUCCESS;
    return TRUE;
}

static BOOL WINAPI
UsbBulkWrite(HANDLE Handle, PBYTE Data, DWORD Length, PDWORD Written)
{
    USB_PORT *Port = Handle;
    ULONG Count, Size;
    *Written = 0;
    if (!Port->Device.Usb)
        return Fail(ERROR_INVALID_HANDLE);
    if (Port->WriteError)
        return Fail(Port->WriteError);
    while (*Written < Length)
    {
        Size = min(Length - *Written, 32768);
        if (!WinUsb_WritePipe(Port->Device.Usb, Port->Device.Pipe,
                              Data + *Written, Size, &Count, NULL))
        {
            Port->WriteError = GetLastError();
            if (!Port->WriteError)
                Port->WriteError = ERROR_WRITE_FAULT;
            /* Clear a halted pipe for the next job while retaining this failure. */
            if (Port->WriteError == ERROR_GEN_FAILURE)
                WinUsb_ResetPipe(Port->Device.Usb, Port->Device.Pipe);
            return Fail(Port->WriteError);
        }
        if (!Count || Count > Size)
        {
            Port->WriteError = ERROR_WRITE_FAULT;
            return Fail(Port->WriteError);
        }
        *Written += Count;
    }
    return TRUE;
}

static BOOL WINAPI
UsbWrite(HANDLE Handle, PBYTE Data, DWORD Length, PDWORD Written)
{
    USB_PORT *Port = Handle;
    if (!Port->Device.Pclm)
        return UsbBulkWrite(Handle, Data, Length, Written);
    *Written = 0;
    if (!Port->Device.Usb)
        return Fail(ERROR_INVALID_HANDLE);
    if (!Port->WriteError && !PrintAppend(&Port->Raster, Data, Length))
        Port->WriteError = ERROR_NOT_ENOUGH_MEMORY;
    if (Port->WriteError)
        return Fail(Port->WriteError);
    *Written = Length;
    return TRUE;
}

static VOID
FreeRaster(USB_PORT *Port)
{
    free(Port->Raster.Data);
    ZeroMemory(&Port->Raster, sizeof(Port->Raster));
}

static BOOL WINAPI
UsbRead(HANDLE Port, PBYTE Data, DWORD Size, PDWORD Read)
{
    *Read = 0;
    return Fail(ERROR_NOT_SUPPORTED);
}

static BOOL WINAPI
UsbEndDoc(HANDLE Handle)
{
    USB_PORT *Port = Handle;
    DWORD Error = Port->WriteError;

    if (!Port->Printer)
        return TRUE;
    if (!Error && Port->Device.Pclm)
    {
        PRINT_BUFFER Output = {0};
        DWORD Written;
        if (!PclmConvert(&Port->Raster, &Output, Port->Device.Ticket ? 64 : 0))
            Error = ERROR_INVALID_DATA;
        else
        {
            Error = UsbStatus(&Port->Device);
            if (!Error && !UsbBulkWrite(Port, Output.Data, (DWORD)Output.Length, &Written))
                Error = Port->WriteError;
        }
        free(Output.Data);
    }
    FreeRaster(Port);
    UsbDisconnect(&Port->Device);
    if (!Error && !SetJobW(Port->Printer, Port->Job, 0, NULL, JOB_CONTROL_SENT_TO_PRINTER))
        Error = GetLastError();
    ClosePrinter(Port->Printer);
    Port->Printer = NULL;
    return Error ? Fail(Error) : TRUE;
}

static BOOL WINAPI
UsbClose(HANDLE Handle)
{
    USB_PORT *Port = Handle;
    UsbDisconnect(&Port->Device);
    FreeRaster(Port);
    if (Port->Printer)
        ClosePrinter(Port->Printer);
    return HeapFree(GetProcessHeap(), 0, Handle);
}

static BOOL WINAPI
UsbAddPort(HANDLE Monitor, PWSTR Server, DWORD Level, PBYTE Buffer, PWSTR Name)
{
    WCHAR Path[USBMON_PATH];
    DWORD Error;
    if (Level != 1 || !Buffer)
        return Fail(ERROR_INVALID_PARAMETER);
    Error = UsbPortPath(((PORT_INFO_1W *)Buffer)->pName, Path);
    return Error ? Fail(Error) : TRUE;
}

static BOOL WINAPI
UsbXcvOpen(HANDLE Monitor, PCWSTR Name, ACCESS_MASK Access, PHANDLE Handle)
{
    return Fail(ERROR_NOT_SUPPORTED);
}

static VOID WINAPI
UsbShutdown(HANDLE Monitor)
{
}

static MONITOR2 MonitorTable =
{
    .cbSize = sizeof(MONITOR2),
    .pfnEnumPorts = UsbEnumPorts,
    .pfnOpenPort = UsbOpenPort,
    .pfnStartDocPort = UsbStartDoc,
    .pfnWritePort = UsbWrite,
    .pfnReadPort = UsbRead,
    .pfnEndDocPort = UsbEndDoc,
    .pfnClosePort = UsbClose,
    .pfnAddPortEx = UsbAddPort,
    .pfnXcvOpenPort = UsbXcvOpen,
    .pfnShutdown = UsbShutdown
};

LPMONITOR2 WINAPI
InitializePrintMonitor2(PMONITORINIT Init, PHANDLE Handle)
{
    *Handle = &MonitorTable;
    return &MonitorTable;
}
