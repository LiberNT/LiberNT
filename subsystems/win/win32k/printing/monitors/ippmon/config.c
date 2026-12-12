/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Persistent IPP endpoint configuration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

BOOL
IppMonIsValidPortName(PCWSTR PortName)
{
    size_t Length;
    size_t i;

    if (!PortName)
        return FALSE;

    Length = wcslen(PortName);
    if (!Length || Length >= IPPMON_PORT_NAME_CHARS)
        return FALSE;

    for (i = 0; i < Length; i++)
    {
        if (PortName[i] < 32 || PortName[i] == L'\\' || PortName[i] == L',')
            return FALSE;
    }

    return TRUE;
}

PIPPMON_ENDPOINT
IppMonFindEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName)
{
    PLIST_ENTRY Entry;
    PIPPMON_ENDPOINT Endpoint;

    for (Entry = Monitor->Endpoints.Flink; Entry != &Monitor->Endpoints; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, IPPMON_ENDPOINT, Entry);
        if (!_wcsicmp(Endpoint->PortName, PortName))
            return Endpoint;
    }

    return NULL;
}

VOID
IppMonFreeString(PWSTR String)
{
    if (String)
        DllFreeSplMem(String);
}

VOID
IppMonFreeEndpoint(PIPPMON_ENDPOINT Endpoint)
{
    IppMonFreeString(Endpoint->PortName);
    IppMonFreeString(Endpoint->PrinterUri);
    IppMonFreeString(Endpoint->DocumentFormats);
    IppMonFreeString(Endpoint->MediaSupported);
    IppMonFreeString(Endpoint->MediaIntersect);
    DllFreeSplMem(Endpoint);
}

static PWSTR
IppMonDuplicateString(PCWSTR String)
{
    size_t Bytes;
    PWSTR Copy;

    if (!String)
        return NULL;

    Bytes = (wcslen(String) + 1) * sizeof(WCHAR);
    Copy = DllAllocSplMem(Bytes);
    if (Copy)
        CopyMemory(Copy, String, Bytes);
    return Copy;
}

static PWSTR
IppMonDuplicateMultiSz(PCWSTR String)
{
    size_t Length = 0;
    PWSTR Copy;

    if (!String)
        return NULL;

    while (String[Length] || String[Length + 1])
        Length += wcslen(String + Length) + 1;
    Length += 2;

    Copy = DllAllocSplMem(Length * sizeof(WCHAR));
    if (Copy)
        CopyMemory(Copy, String, Length * sizeof(WCHAR));
    return Copy;
}

static DWORD
IppMonQueryValueAlloc(PIPPMON_HANDLE Monitor, HKEYMONITOR Key, PCWSTR ValueName,
                      DWORD ExpectedType, PBYTE *Data, PDWORD DataSize)
{
    LONG Status;
    DWORD Type;
    DWORD Size = 0;
    PBYTE Buffer;

    *Data = NULL;
    *DataSize = 0;

    Status = Monitor->MonitorReg->fpQueryValue(Key, ValueName, &Type, NULL, &Size, Monitor->Spooler);
    if (Status == ERROR_FILE_NOT_FOUND)
        return ERROR_FILE_NOT_FOUND;
    if (Status != ERROR_SUCCESS && Status != ERROR_MORE_DATA)
        return Status;
    if (Type != ExpectedType || !Size)
        return ERROR_INVALID_DATA;

    if (Size > MAXDWORD - 2 * sizeof(WCHAR))
        return ERROR_INVALID_DATA;
    Buffer = DllAllocSplMem(Size + 2 * sizeof(WCHAR));
    if (!Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;

    Status = Monitor->MonitorReg->fpQueryValue(Key, ValueName, &Type, Buffer, &Size, Monitor->Spooler);
    if (Status != ERROR_SUCCESS || Type != ExpectedType)
    {
        DllFreeSplMem(Buffer);
        return Status == ERROR_SUCCESS ? ERROR_INVALID_DATA : Status;
    }

    *Data = Buffer;
    *DataSize = Size;
    return ERROR_SUCCESS;
}

static BOOL
IppMonValidateSz(PBYTE Data, DWORD Size)
{
    PWSTR String = (PWSTR)Data;
    DWORD Chars = Size / sizeof(WCHAR);

    return Chars && !(Size % sizeof(WCHAR)) && String[Chars - 1] == 0;
}

static BOOL
IppMonValidateMultiSz(PBYTE Data, DWORD Size)
{
    PWSTR String = (PWSTR)Data;
    DWORD Chars = Size / sizeof(WCHAR);

    return Chars >= 2 && !(Size % sizeof(WCHAR)) && String[Chars - 1] == 0 && String[Chars - 2] == 0;
}

DWORD
IppMonReadEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName, PWSTR *PrinterUri,
                   PWSTR *DocumentFormats, PWSTR *MediaSupported, PWSTR *MediaIntersect)
{
    HKEYMONITOR Key = NULL;
    LONG Status;
    DWORD Error = ERROR_SUCCESS;
    PBYTE UriData = NULL;
    PBYTE FormatsData = NULL;
    PBYTE MediaData = NULL;
    PBYTE IntersectData = NULL;
    DWORD UriSize = 0;
    DWORD FormatsSize = 0;
    DWORD MediaSize = 0;
    DWORD IntersectSize = 0;

    *PrinterUri = NULL;
    *DocumentFormats = NULL;
    *MediaSupported = NULL;
    *MediaIntersect = NULL;

    Status = Monitor->MonitorReg->fpOpenKey(Monitor->PortsKey, PortName, KEY_READ, (PHANDLE)&Key, Monitor->Spooler);
    if (Status != ERROR_SUCCESS)
        return Status;

    Error = IppMonQueryValueAlloc(Monitor, Key, IPPMONITOR_VALUE_PRINTER_URI_W, REG_SZ,
                                  &UriData, &UriSize);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        Error = ERROR_SUCCESS;
        goto Done;
    }
    if (Error != ERROR_SUCCESS)
        goto Done;
    if (!IppMonValidateSz(UriData, UriSize) || !*(PWSTR)UriData)
    {
        Error = ERROR_INVALID_DATA;
        goto Done;
    }

    Error = IppMonQueryValueAlloc(Monitor, Key, IPPMONITOR_VALUE_DOCUMENT_FORMATS_W, REG_MULTI_SZ,
                                  &FormatsData, &FormatsSize);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        goto Done;
    if (FormatsData && !IppMonValidateMultiSz(FormatsData, FormatsSize))
    {
        Error = ERROR_INVALID_DATA;
        goto Done;
    }

    Error = IppMonQueryValueAlloc(Monitor, Key, IPPMONITOR_VALUE_MEDIA_SUPPORTED_W, REG_MULTI_SZ,
                                  &MediaData, &MediaSize);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        goto Done;
    if (MediaData && !IppMonValidateMultiSz(MediaData, MediaSize))
    {
        Error = ERROR_INVALID_DATA;
        goto Done;
    }

    Error = IppMonQueryValueAlloc(Monitor, Key, IPPMONITOR_VALUE_MEDIA_INTERSECT_W, REG_MULTI_SZ,
                                  &IntersectData, &IntersectSize);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        goto Done;
    if (IntersectData && !IppMonValidateMultiSz(IntersectData, IntersectSize))
    {
        Error = ERROR_INVALID_DATA;
        goto Done;
    }

    *PrinterUri = (PWSTR)UriData;
    UriData = NULL;
    *DocumentFormats = (PWSTR)FormatsData;
    FormatsData = NULL;
    *MediaSupported = (PWSTR)MediaData;
    MediaData = NULL;
    *MediaIntersect = (PWSTR)IntersectData;
    IntersectData = NULL;

Done:
    if (UriData)
        DllFreeSplMem(UriData);
    if (FormatsData)
        DllFreeSplMem(FormatsData);
    if (MediaData)
        DllFreeSplMem(MediaData);
    if (IntersectData)
        DllFreeSplMem(IntersectData);
    Monitor->MonitorReg->fpCloseKey(Key, Monitor->Spooler);
    return Error;
}

DWORD
IppMonLoadEndpoints(PIPPMON_HANDLE Monitor)
{
    DWORD Count = 0;
    DWORD MaxName = 0;
    DWORD Index;
    DWORD Error;
    PWSTR Name;
    PWSTR Uri;
    PWSTR Formats;
    PWSTR Media;
    PWSTR Intersect;
    PIPPMON_ENDPOINT Endpoint;

    Error = Monitor->MonitorReg->fpQueryInfoKey(Monitor->PortsKey, &Count, &MaxName, NULL,
                                                NULL, NULL, NULL, NULL, Monitor->Spooler);
    if (Error != ERROR_SUCCESS)
        return Error;

    Name = DllAllocSplMem((MaxName + 1) * sizeof(WCHAR));
    if (!Name)
        return ERROR_NOT_ENOUGH_MEMORY;

    for (Index = 0; Index < Count; Index++)
    {
        DWORD NameChars = MaxName + 1;

        Error = Monitor->MonitorReg->fpEnumKey(Monitor->PortsKey, Index, Name, &NameChars,
                                               NULL, Monitor->Spooler);
        if (Error != ERROR_SUCCESS)
            continue;
        Name[NameChars] = 0;
        if (!IppMonIsValidPortName(Name))
            continue;

        Uri = NULL;
        Formats = NULL;
        Media = NULL;
        Intersect = NULL;
        Error = IppMonReadEndpoint(Monitor, Name, &Uri, &Formats, &Media, &Intersect);
        if (Error != ERROR_SUCCESS)
        {
            IppMonFreeString(Uri);
            IppMonFreeString(Formats);
            IppMonFreeString(Media);
            IppMonFreeString(Intersect);
            continue;
        }

        Endpoint = DllAllocSplMem(sizeof(*Endpoint));
        if (!Endpoint)
        {
            IppMonFreeString(Uri);
            IppMonFreeString(Formats);
            IppMonFreeString(Media);
            IppMonFreeString(Intersect);
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }

        Endpoint->PortName = IppMonDuplicateString(Name);
        Endpoint->PrinterUri = Uri;
        Endpoint->DocumentFormats = Formats;
        Endpoint->MediaSupported = Media;
        Endpoint->MediaIntersect = Intersect;
        if (!Endpoint->PortName)
        {
            IppMonFreeEndpoint(Endpoint);
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }

        InsertTailList(&Monitor->Endpoints, &Endpoint->Entry);
    }

    DllFreeSplMem(Name);
    return IsListEmpty(&Monitor->Endpoints) && Count ? Error : ERROR_SUCCESS;
}

DWORD
IppMonCreatePortKey(PIPPMON_HANDLE Monitor, PCWSTR PortName)
{
    HKEYMONITOR Key = NULL;
    DWORD Disposition;
    LONG Status;

    if (!IppMonIsValidPortName(PortName))
        return ERROR_INVALID_NAME;

    Status = Monitor->MonitorReg->fpCreateKey(Monitor->PortsKey, PortName, 0, KEY_READ | KEY_WRITE,
                                              NULL, (PHANDLE)&Key, &Disposition, Monitor->Spooler);
    if (Status != ERROR_SUCCESS)
        return Status;
    Monitor->MonitorReg->fpCloseKey(Key, Monitor->Spooler);

    return Disposition == REG_CREATED_NEW_KEY ? ERROR_SUCCESS : ERROR_ALREADY_EXISTS;
}

DWORD
IppMonDeletePortKey(PIPPMON_HANDLE Monitor, PCWSTR PortName)
{
    if (!IppMonIsValidPortName(PortName))
        return ERROR_INVALID_NAME;

    return Monitor->MonitorReg->fpDeleteKey(Monitor->PortsKey, PortName, Monitor->Spooler);
}

static DWORD
IppMonSetOrDeleteMultiSz(PIPPMON_HANDLE Monitor, HKEYMONITOR Key, PCWSTR ValueName, PCWSTR Value)
{
    size_t Length = 0;

    if (!Value)
    {
        DWORD Error = Monitor->MonitorReg->fpDeleteValue(Key, ValueName, Monitor->Spooler);
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
    }

    while (Value[Length] || Value[Length + 1])
        Length += wcslen(Value + Length) + 1;
    Length += 2;

    return Monitor->MonitorReg->fpSetValue(Key, ValueName, REG_MULTI_SZ, (const BYTE *)Value,
                                           Length * sizeof(WCHAR), Monitor->Spooler);
}

DWORD
IppMonStoreEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName, PCWSTR PrinterUri,
                    PCWSTR DocumentFormats, PCWSTR MediaSupported, PCWSTR MediaIntersect)
{
    HKEYMONITOR Key = NULL;
    DWORD Disposition;
    DWORD Error;

    Error = Monitor->MonitorReg->fpCreateKey(Monitor->PortsKey, PortName, 0, KEY_READ | KEY_WRITE,
                                             NULL, (PHANDLE)&Key, &Disposition, Monitor->Spooler);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = Monitor->MonitorReg->fpSetValue(Key, IPPMONITOR_VALUE_PRINTER_URI_W, REG_SZ,
                                            (const BYTE *)PrinterUri,
                                            (wcslen(PrinterUri) + 1) * sizeof(WCHAR), Monitor->Spooler);
    if (Error == ERROR_SUCCESS)
        Error = IppMonSetOrDeleteMultiSz(Monitor, Key, IPPMONITOR_VALUE_DOCUMENT_FORMATS_W, DocumentFormats);
    if (Error == ERROR_SUCCESS)
        Error = IppMonSetOrDeleteMultiSz(Monitor, Key, IPPMONITOR_VALUE_MEDIA_SUPPORTED_W, MediaSupported);
    if (Error == ERROR_SUCCESS)
        Error = IppMonSetOrDeleteMultiSz(Monitor, Key, IPPMONITOR_VALUE_MEDIA_INTERSECT_W, MediaIntersect);

    Monitor->MonitorReg->fpCloseKey(Key, Monitor->Spooler);
    return Error;
}

DWORD
IppMonUpdateEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName, PCWSTR PrinterUri,
                     PCWSTR DocumentFormats, PCWSTR MediaSupported, PCWSTR MediaIntersect)
{
    PIPPMON_ENDPOINT Endpoint;
    PWSTR UriCopy = NULL;
    PWSTR FormatsCopy = NULL;
    PWSTR MediaCopy = NULL;
    PWSTR IntersectCopy = NULL;
    DWORD Error;

    UriCopy = IppMonDuplicateString(PrinterUri);
    FormatsCopy = IppMonDuplicateMultiSz(DocumentFormats);
    MediaCopy = IppMonDuplicateMultiSz(MediaSupported);
    IntersectCopy = IppMonDuplicateMultiSz(MediaIntersect);
    if (!UriCopy || (DocumentFormats && !FormatsCopy) || (MediaSupported && !MediaCopy) ||
        (MediaIntersect && !IntersectCopy))
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }

    EnterCriticalSection(&Monitor->Section);
    Endpoint = IppMonFindEndpoint(Monitor, PortName);
    if (!Endpoint)
    {
        Endpoint = DllAllocSplMem(sizeof(*Endpoint));
        if (Endpoint)
        {
            Endpoint->PortName = IppMonDuplicateString(PortName);
            Endpoint->PrinterUri = NULL;
            Endpoint->DocumentFormats = NULL;
            Endpoint->MediaSupported = NULL;
            Endpoint->MediaIntersect = NULL;
            if (Endpoint->PortName)
                InsertTailList(&Monitor->Endpoints, &Endpoint->Entry);
            else
            {
                DllFreeSplMem(Endpoint);
                Endpoint = NULL;
            }
        }
    }

    if (Endpoint)
    {
        IppMonFreeString(Endpoint->PrinterUri);
        IppMonFreeString(Endpoint->DocumentFormats);
        IppMonFreeString(Endpoint->MediaSupported);
        IppMonFreeString(Endpoint->MediaIntersect);
        Endpoint->PrinterUri = UriCopy;
        Endpoint->DocumentFormats = FormatsCopy;
        Endpoint->MediaSupported = MediaCopy;
        Endpoint->MediaIntersect = IntersectCopy;
        UriCopy = NULL;
        FormatsCopy = NULL;
        MediaCopy = NULL;
        IntersectCopy = NULL;
        Error = ERROR_SUCCESS;
    }
    else
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    LeaveCriticalSection(&Monitor->Section);

Done:
    IppMonFreeString(UriCopy);
    IppMonFreeString(FormatsCopy);
    IppMonFreeString(MediaCopy);
    IppMonFreeString(IntersectCopy);
    return Error;
}

DWORD
IppMonAddUnconfiguredEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName)
{
    PIPPMON_ENDPOINT Endpoint;
    DWORD Error = ERROR_SUCCESS;

    EnterCriticalSection(&Monitor->Section);
    if (IppMonFindEndpoint(Monitor, PortName))
    {
        Error = ERROR_ALREADY_EXISTS;
    }
    else
    {
        Endpoint = DllAllocSplMem(sizeof(*Endpoint));
        if (!Endpoint)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
        }
        else
        {
            ZeroMemory(Endpoint, sizeof(*Endpoint));
            Endpoint->PortName = IppMonDuplicateString(PortName);
            if (!Endpoint->PortName)
            {
                DllFreeSplMem(Endpoint);
                Error = ERROR_NOT_ENOUGH_MEMORY;
            }
            else
            {
                InsertTailList(&Monitor->Endpoints, &Endpoint->Entry);
            }
        }
    }
    LeaveCriticalSection(&Monitor->Section);
    return Error;
}

DWORD
IppMonRemoveEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName)
{
    PIPPMON_ENDPOINT Endpoint;
    DWORD Error = ERROR_FILE_NOT_FOUND;

    EnterCriticalSection(&Monitor->Section);
    Endpoint = IppMonFindEndpoint(Monitor, PortName);
    if (Endpoint)
    {
        RemoveEntryList(&Endpoint->Entry);
        IppMonFreeEndpoint(Endpoint);
        Error = ERROR_SUCCESS;
    }
    LeaveCriticalSection(&Monitor->Section);
    return Error;
}
