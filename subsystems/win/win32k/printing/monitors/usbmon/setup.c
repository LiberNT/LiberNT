/*
 * PROJECT:     LiberNT USB print monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Install a USB queue for each attached compatible USB printer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "usbport.h"
#include <stdio.h>
#include <winspool.h>
#include <strsafe.h>

BOOL WINAPI AddPortExW(PWSTR Server, DWORD Level, PBYTE Data, PWSTR Monitor);

static DWORD
RegisterPort(PCWSTR Path, PWSTR Name)
{
    DWORD Index, Error, Available = 0;
    HKEY Key;
    WCHAR Current[USBMON_PATH];
    PORT_INFO_1W Info = {Name};

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, USBMON_KEY, 0, NULL, 0,
                            KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error)
        return Error;
    for (Index = 1; Index <= USBMON_MAX_PORTS; ++Index)
    {
        StringCchPrintfW(Name, 7, L"USB%03lu", Index);
        Error = UsbPortPath(Name, Current);
        if (Error == ERROR_FILE_NOT_FOUND)
        {
            if (!Available)
                Available = Index;
            continue;
        }
        if (Error || !lstrcmpiW(Current, Path))
            goto Done;
    }
    if (!Available)
    {
        Error = ERROR_TOO_MANY_NAMES;
        goto Done;
    }
    StringCchPrintfW(Name, 7, L"USB%03lu", Available);
    Error = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Path, (lstrlenW(Path) + 1) * sizeof(WCHAR));
    if (!Error && !AddPortExW(NULL, 1, (PBYTE)&Info, USBMON_NAME))
    {
        Error = GetLastError();
        RegDeleteValueW(Key, Name);
    }
Done:
    RegCloseKey(Key);
    return Error;
}

static DWORD
InstallQueue(PCWSTR Path)
{
    USB_DEVICE Device;
    WCHAR Port[7], Name[64];
    HANDLE Queue;
    PRINTER_INFO_2W Info = {0};
    DWORD Error;

    Error = UsbConnect(&Device, Path);
    if (Error)
        return Error;
    UsbDisconnect(&Device);
    Error = RegisterPort(Path, Port);
    if (Error)
        return Error;
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"USB %s Printer (%s)", Device.Pclm ? L"PCLm" : L"PDF", Port);
    Info.pPrinterName = Name;
    Info.pPortName = Port;
    Info.pDriverName = L"LiberNT Print to File";
    Info.pPrintProcessor = L"winprint";
    Info.pDatatype = L"RAW";
    Queue = AddPrinterW(NULL, 2, (PBYTE)&Info);
    if (!Queue)
    {
        Error = GetLastError();
        if (Error != ERROR_PRINTER_ALREADY_EXISTS)
            return Error;
    }
    else
        ClosePrinter(Queue);
    wprintf(L"%s\n", Name);
    return ERROR_SUCCESS;
}

int wmain(void)
{
    WCHAR Path[USBMON_PATH];
    DWORD Index, Error, Result = ERROR_SUCCESS;
    HANDLE Mutex;

    Mutex = CreateMutexW(NULL, FALSE, L"Global\\LiberNT.UsbPrinter.Setup");
    if (!Mutex)
        return GetLastError();
    if (WaitForSingleObject(Mutex, 30000) > WAIT_ABANDONED)
    {
        CloseHandle(Mutex);
        return ERROR_BUSY;
    }
    for (Index = 0; ; ++Index)
    {
        Error = UsbDevicePath(Index, Path);
        if (Error)
        {
            if (Error != ERROR_NO_MORE_ITEMS || !Index)
                Result = Error;
            break;
        }
        Error = InstallQueue(Path);
        if (Error)
        {
            wprintf(L"USB printer %lu: error %lu\n", Index, Error);
            Result = Error;
        }
    }
    ReleaseMutex(Mutex);
    CloseHandle(Mutex);
    return Result;
}
