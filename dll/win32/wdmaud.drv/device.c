/*
 * PROJECT:     LiberNT Multimedia Driver for Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MIDI pins of the kernel streaming filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdmaud.h"

static const GUID AudioCategory = { STATIC_KSCATEGORY_AUDIO };
static const GUID PinSet = { STATIC_KSPROPSETID_Pin };
static const GUID ConnectionSet = { STATIC_KSPROPSETID_Connection };
static const GUID TypeMusic = { STATIC_KSDATAFORMAT_TYPE_MUSIC };
static const GUID SubtypeMidi = { STATIC_KSDATAFORMAT_SUBTYPE_MIDI };
static const GUID SpecifierNone = { STATIC_KSDATAFORMAT_SPECIFIER_NONE };
static const GUID StandardInterface = { STATIC_KSINTERFACESETID_Standard };
static const GUID StandardMedium = { STATIC_KSMEDIUMSETID_Standard };

static CRITICAL_SECTION DevicesLock;
static PMIDI_DEVICE Devices[2];
static UINT DevicesCount[2];

static
BOOL
KsRequest(
    _In_ HANDLE Object,
    _In_reads_bytes_(InputSize) PVOID Input,
    _In_ DWORD InputSize,
    _Inout_updates_bytes_opt_(OutputSize) PVOID Output,
    _In_ DWORD OutputSize,
    _Out_ PDWORD Returned)
{
    OVERLAPPED Overlapped;
    DWORD Error = ERROR_SUCCESS;

    *Returned = 0;
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Overlapped.hEvent == NULL)
        return FALSE;
    if (!DeviceIoControl(Object, IOCTL_KS_PROPERTY, Input, InputSize, Output, OutputSize, Returned, &Overlapped))
    {
        Error = GetLastError();
        if (Error == ERROR_IO_PENDING)
            Error = GetOverlappedResult(Object, &Overlapped, Returned, TRUE) ? ERROR_SUCCESS : GetLastError();
    }
    CloseHandle(Overlapped.hEvent);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static
BOOL
PinProperty(
    _In_ HANDLE Filter,
    _In_ ULONG Id,
    _In_ ULONG PinId,
    _Out_writes_bytes_opt_(Size) PVOID Data,
    _In_ DWORD Size,
    _Out_ PDWORD Returned)
{
    KSP_PIN Request;

    ZeroMemory(&Request, sizeof(Request));
    Request.Property.Set = PinSet;
    Request.Property.Id = Id;
    Request.Property.Flags = KSPROPERTY_TYPE_GET;
    Request.PinId = PinId;
    return KsRequest(Filter, &Request, sizeof(Request), Data, Size, Returned);
}

static
BOOL
TakesMidi(
    _In_ HANDLE Filter,
    _In_ ULONG PinId)
{
    const KSDATARANGE *Range;
    PKSMULTIPLE_ITEM List;
    DWORD Size = 0, Offset;
    BOOL Found = FALSE;
    ULONG i;

    if (PinProperty(Filter, KSPROPERTY_PIN_DATARANGES, PinId, NULL, 0, &Size) || GetLastError() != ERROR_MORE_DATA || Size < sizeof(*List))
        return FALSE;
    List = HeapAlloc(GetProcessHeap(), 0, Size);
    if (List == NULL)
        return FALSE;
    if (PinProperty(Filter, KSPROPERTY_PIN_DATARANGES, PinId, List, Size, &Size) && Size >= sizeof(*List))
    {
        Offset = sizeof(*List);
        for (i = 0; i < List->Count && Offset <= Size - sizeof(*Range) && !Found; i++)
        {
            Range = (const KSDATARANGE *)((const BYTE *)List + Offset);
            if (Range->FormatSize < sizeof(*Range) || Range->FormatSize > Size - Offset)
                break;
            Found = IsEqualGUID(&Range->MajorFormat, &TypeMusic) && IsEqualGUID(&Range->SubFormat, &SubtypeMidi) &&
                    IsEqualGUID(&Range->Specifier, &SpecifierNone);
            Offset += (Range->FormatSize + 7) & ~7;
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Found;
}

static
VOID
AddDevice(
    _In_ HANDLE Filter,
    _In_ PCWSTR Path,
    _In_ ULONG PinId,
    _In_ PCWSTR Fallback)
{
    KSPIN_COMMUNICATION Communication;
    KSPIN_DATAFLOW Flow;
    PMIDI_DEVICE Grown;
    DWORD Returned;
    BOOL Capture;

    if (!PinProperty(Filter, KSPROPERTY_PIN_COMMUNICATION, PinId, &Communication, sizeof(Communication), &Returned) ||
        (Communication != KSPIN_COMMUNICATION_SINK && Communication != KSPIN_COMMUNICATION_BOTH) ||
        !PinProperty(Filter, KSPROPERTY_PIN_DATAFLOW, PinId, &Flow, sizeof(Flow), &Returned) || !TakesMidi(Filter, PinId))
        return;
    Capture = Flow == KSPIN_DATAFLOW_OUT;
    if (Devices[Capture] == NULL)
        Grown = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Grown));
    else
        Grown = HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Devices[Capture], (DevicesCount[Capture] + 1) * sizeof(*Grown));
    if (Grown == NULL)
        return;
    Devices[Capture] = Grown;
    Grown += DevicesCount[Capture]++;
    lstrcpynW(Grown->Path, Path, _countof(Grown->Path));
    Grown->PinId = PinId;
    if (!PinProperty(Filter, KSPROPERTY_PIN_NAME, PinId, Grown->Name, sizeof(Grown->Name) - sizeof(WCHAR), &Returned) || Grown->Name[0] == 0)
        lstrcpynW(Grown->Name, Fallback, _countof(Grown->Name));
}

static
VOID
AddFilter(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVICE_INTERFACE_DATA Interface)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) + MAX_PATH * sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    WCHAR Name[MAXPNAMELEN] = L"MIDI";
    SP_DEVINFO_DATA Device;
    ULONG Pins, PinId;
    DWORD Returned;
    HANDLE Filter;

    Detail->cbSize = sizeof(*Detail);
    Device.cbSize = sizeof(Device);
    if (!SetupDiGetDeviceInterfaceDetailW(Set, Interface, Detail, sizeof(Buffer), NULL, &Device))
        return;
    SetupDiGetDeviceRegistryPropertyW(Set, &Device, SPDRP_DEVICEDESC, NULL, (PBYTE)Name, sizeof(Name) - sizeof(WCHAR), NULL);
    Filter = CreateFileW(Detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (Filter == INVALID_HANDLE_VALUE)
        return;
    if (PinProperty(Filter, KSPROPERTY_PIN_CTYPES, 0, &Pins, sizeof(Pins), &Returned))
    {
        for (PinId = 0; PinId < Pins; PinId++)
            AddDevice(Filter, Detail->DevicePath, PinId, Name);
    }
    CloseHandle(Filter);
}

/* A device keeps its number, so the list is made once for a process */
static
VOID
FindDevices(VOID)
{
    static BOOL Done;
    SP_DEVICE_INTERFACE_DATA Interface;
    HDEVINFO Set;
    DWORD i;

    if (Done)
        return;
    Done = TRUE;
    Set = SetupDiGetClassDevsW(&AudioCategory, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (Set == INVALID_HANDLE_VALUE)
        return;
    Interface.cbSize = sizeof(Interface);
    for (i = 0; SetupDiEnumDeviceInterfaces(Set, NULL, &AudioCategory, i, &Interface); i++)
        AddFilter(Set, &Interface);
    SetupDiDestroyDeviceInfoList(Set);
}

VOID
DeviceInit(VOID)
{
    InitializeCriticalSection(&DevicesLock);
}

VOID
DeviceExit(VOID)
{
    HeapFree(GetProcessHeap(), 0, Devices[FALSE]);
    HeapFree(GetProcessHeap(), 0, Devices[TRUE]);
    DeleteCriticalSection(&DevicesLock);
}

UINT
DeviceCount(
    _In_ BOOL Capture)
{
    UINT Count;

    EnterCriticalSection(&DevicesLock);
    FindDevices();
    Count = DevicesCount[Capture];
    LeaveCriticalSection(&DevicesLock);
    return Count;
}

BOOL
DeviceGet(
    _In_ BOOL Capture,
    _In_ UINT Index,
    _Out_ PMIDI_DEVICE Device)
{
    BOOL Found;

    EnterCriticalSection(&DevicesLock);
    FindDevices();
    Found = Index < DevicesCount[Capture];
    if (Found)
        *Device = Devices[Capture][Index];
    LeaveCriticalSection(&DevicesLock);
    return Found;
}

MMRESULT
DeviceOpen(
    _In_ const MIDI_DEVICE *Device,
    _In_ BOOL Capture,
    _Out_ PHANDLE Pin)
{
    struct
    {
        KSPIN_CONNECT Connect;
        KSDATAFORMAT Format;
    } Request;
    HANDLE Filter;
    DWORD Error;

    *Pin = NULL;
    Filter = CreateFileW(Device->Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (Filter == INVALID_HANDLE_VALUE)
        return MMSYSERR_NODRIVER;
    ZeroMemory(&Request, sizeof(Request));
    Request.Connect.Interface.Set = StandardInterface;
    Request.Connect.Interface.Id = KSINTERFACE_STANDARD_STREAMING;
    Request.Connect.Medium.Set = StandardMedium;
    Request.Connect.Medium.Id = KSMEDIUM_TYPE_ANYINSTANCE;
    Request.Connect.PinId = Device->PinId;
    Request.Connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    Request.Connect.Priority.PrioritySubClass = 1;
    Request.Format.FormatSize = sizeof(Request.Format);
    Request.Format.MajorFormat = TypeMusic;
    Request.Format.SubFormat = SubtypeMidi;
    Request.Format.Specifier = SpecifierNone;
    Error = KsCreatePin(Filter, &Request.Connect, Capture ? GENERIC_READ : GENERIC_WRITE, Pin);
    CloseHandle(Filter);
    if (Error == ERROR_SUCCESS)
        return MMSYSERR_NOERROR;
    *Pin = NULL;
    return MMSYSERR_ALLOCATED;
}

BOOL
DeviceSetState(
    _In_ HANDLE Pin,
    _In_ KSSTATE State)
{
    KSPROPERTY Request;
    DWORD Returned;

    Request.Set = ConnectionSet;
    Request.Id = KSPROPERTY_CONNECTION_STATE;
    Request.Flags = KSPROPERTY_TYPE_SET;
    return KsRequest(Pin, &Request, sizeof(Request), &State, sizeof(State), &Returned);
}
