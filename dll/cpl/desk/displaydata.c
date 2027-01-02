/*
 * PROJECT:     LiberNT Display Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data object that gives the pages of a display its names, modes and callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "desk.h"

#define MACHINE_PREFIX      L"\\Registry\\Machine\\"
#define PRUNING_VALUE       L"PruningMode"
#define DEVICE_ID_LENGTH    200

typedef struct _DISPLAY_MODE
{
    struct _DISPLAY_MODE *Next;
    BOOL Unsafe;
    DEVMODEW DevMode;
} DISPLAY_MODE, *PDISPLAY_MODE;

typedef struct _DISPLAY_DATA
{
    IDataObject Object;
    LONG References;
    DWORD StateFlags;
    WCHAR Device[32];
    WCHAR Name[128];
    WCHAR Key[128];
    WCHAR DeviceId[DEVICE_ID_LENGTH];
    WCHAR Monitor[128];
    WCHAR MonitorDevice[32];
    PDISPLAY_MODE Modes;
    PDISPLAY_MODE Selected;
    PDISPLAY_MODE Saved;
    SETTINGS_ENTRY SavedSettings;
    BOOL ModesPruned;
    BOOL KeyIsReadOnly;
    BOOL PruningOn;
} DISPLAY_DATA, *PDISPLAY_DATA;

typedef enum _DISPLAY_FORMAT
{
    FormatDevice,
    FormatName,
    FormatMonitorDevice,
    FormatMonitor,
    FormatInterface,
    FormatDeviceId,
    FormatKey,
    FormatStateFlags,
    FormatPruning,
    FormatCount
} DISPLAY_FORMAT;

static const PCWSTR FormatNames[FormatCount] =
{
    DESK_EXT_DISPLAYDEVICE,
    DESK_EXT_DISPLAYNAME,
    DESK_EXT_MONITORDEVICE,
    DESK_EXT_MONITORNAME,
    DESK_EXT_EXTINTERFACE,
    DESK_EXT_DISPLAYID,
    DESK_EXT_DISPLAYKEY,
    DESK_EXT_DISPLAYSTATEFLAGS,
    DESK_EXT_PRUNINGMODE
};

static PDISPLAY_DATA
DataFromObject(_In_ IDataObject *Object)
{
    return CONTAINING_RECORD(Object, DISPLAY_DATA, Object);
}

static DISPLAY_FORMAT
FindFormat(_In_ CLIPFORMAT ClipFormat)
{
    UINT Index;

    for (Index = 0; Index < FormatCount; Index++)
    {
        if (RegisterClipboardFormatW(FormatNames[Index]) == ClipFormat)
            break;
    }

    return (DISPLAY_FORMAT)Index;
}

static HKEY
OpenDisplayKey(_In_ const DISPLAY_DATA *Data, _In_ REGSAM Access)
{
    const SIZE_T PrefixLength = _countof(MACHINE_PREFIX) - 1;
    PCWSTR Path = Data->Key;
    HKEY Key;

    if (_wcsnicmp(Path, MACHINE_PREFIX, PrefixLength) == 0)
        Path += PrefixLength;

    if (Path[0] == UNICODE_NULL || RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access, &Key) != ERROR_SUCCESS)
        return NULL;

    return Key;
}

static BOOL
ReadNumber(_In_ HKEY Key, _In_ PCWSTR Name, _Out_ PDWORD Number)
{
    DWORD Type, Size = sizeof(*Number);

    return RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Number, &Size) == ERROR_SUCCESS &&
           (Type == REG_DWORD || Type == REG_BINARY) && Size == sizeof(*Number);
}

static VOID
ReadText(_In_ HKEY Key, _In_ PCWSTR Name, _Out_writes_(Length) PWSTR Text, _In_ SIZE_T Length)
{
    WCHAR Buffer[129] = L"";
    DWORD Type, Size = sizeof(Buffer) - sizeof(WCHAR);

    if (RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Buffer, &Size) == ERROR_SUCCESS &&
        (Type == REG_SZ || Type == REG_BINARY))
    {
        StringCchCopyW(Text, Length, Buffer);
    }
}

static VOID
ReadHardwareInformation(_In_ const DISPLAY_DATA *Data, _Inout_ PDESK_EXT_INTERFACE Interface)
{
    HKEY Key = OpenDisplayKey(Data, KEY_QUERY_VALUE);
    DWORD MemorySize;

    if (Key == NULL)
        return;

    if (ReadNumber(Key, L"HardwareInformation.MemorySize", &MemorySize))
    {
        if ((MemorySize >> 10) % 1024 != 0)
            StringCchPrintfW(Interface->MemorySize, _countof(Interface->MemorySize), L"%lu KB", MemorySize >> 10);
        else
            StringCchPrintfW(Interface->MemorySize, _countof(Interface->MemorySize), L"%lu MB", MemorySize >> 20);
    }

    ReadText(Key, L"HardwareInformation.ChipType", Interface->ChipType, _countof(Interface->ChipType));
    ReadText(Key, L"HardwareInformation.DacType", Interface->DacType, _countof(Interface->DacType));
    ReadText(Key, L"HardwareInformation.AdapterString", Interface->AdapterString, _countof(Interface->AdapterString));
    ReadText(Key, L"HardwareInformation.BiosString", Interface->BiosString, _countof(Interface->BiosString));

    RegCloseKey(Key);
}

static VOID
ReadPruningMode(_Inout_ PDISPLAY_DATA Data)
{
    HKEY Key = OpenDisplayKey(Data, KEY_QUERY_VALUE | KEY_SET_VALUE);
    DWORD Value;

    if (Key == NULL)
    {
        Data->KeyIsReadOnly = TRUE;
        Key = OpenDisplayKey(Data, KEY_QUERY_VALUE);
        if (Key == NULL)
            return;
    }

    Data->PruningOn = ReadNumber(Key, PRUNING_VALUE, &Value) && Value != 0;
    RegCloseKey(Key);
}

static VOID
ReadMonitor(_Inout_ PDISPLAY_DATA Data)
{
    const DWORD InUse = DISPLAY_DEVICE_ACTIVE | DISPLAY_DEVICE_ATTACHED;
    DISPLAY_DEVICEW Monitor;
    UINT Count = 0;
    DWORD Index;

    for (Index = 0; Count < 2; Index++)
    {
        ZeroMemory(&Monitor, sizeof(Monitor));
        Monitor.cb = sizeof(Monitor);
        if (!EnumDisplayDevicesW(Data->Device, Index, &Monitor, 0))
            break;

        if ((Monitor.StateFlags & InUse) != InUse)
            continue;

        if (Count++ == 0)
        {
            StringCchCopyW(Data->Monitor, _countof(Data->Monitor), Monitor.DeviceString);
            StringCchCopyW(Data->MonitorDevice, _countof(Data->MonitorDevice), Monitor.DeviceName);
        }
    }

    if (Count != 1)
    {
        LoadStringW(hApplet, Count == 0 ? IDS_UNKNOWNMONITOR : IDS_MULTIPLEMONITORS,
                    Data->Monitor, _countof(Data->Monitor));
    }
}

static VOID
ReadDeviceId(_Inout_ PDISPLAY_DATA Data, _In_opt_ PCWSTR HardwareId)
{
    SP_DEVINFO_DATA Device;
    HDEVINFO Devices;

    if (HardwareId == NULL || HardwareId[0] == UNICODE_NULL)
        return;

    Devices = SetupDiGetClassDevsW(NULL, HardwareId, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    /* FIXME: Two adapters with the same hardware id both get the id of the first one */
    ZeroMemory(&Device, sizeof(Device));
    Device.cbSize = sizeof(Device);
    if (!SetupDiEnumDeviceInfo(Devices, 0, &Device) ||
        !SetupDiGetDeviceInstanceIdW(Devices, &Device, Data->DeviceId, _countof(Data->DeviceId), NULL))
    {
        Data->DeviceId[0] = UNICODE_NULL;
    }

    SetupDiDestroyDeviceInfoList(Devices);
}

static BOOL
ReadMode(_In_ const DISPLAY_DATA *Data, _In_ DWORD Index, _In_ DWORD Flags, _Out_ PDEVMODEW DevMode)
{
    ZeroMemory(DevMode, sizeof(*DevMode));
    DevMode->dmSize = sizeof(*DevMode);
    return EnumDisplaySettingsExW(Data->Device, Index, DevMode, Flags);
}

static BOOL
SameMode(_In_ const DEVMODEW *First, _In_ const DEVMODEW *Second)
{
    return First->dmPelsWidth == Second->dmPelsWidth &&
           First->dmPelsHeight == Second->dmPelsHeight &&
           First->dmBitsPerPel == Second->dmBitsPerPel &&
           First->dmDisplayFrequency == Second->dmDisplayFrequency &&
           ((First->dmDisplayFlags ^ Second->dmDisplayFlags) & DM_INTERLACED) == 0;
}

static PDISPLAY_MODE
FindMode(_In_ const DISPLAY_DATA *Data, _In_ const DEVMODEW *DevMode)
{
    PDISPLAY_MODE Mode = Data->Modes;

    while (Mode != NULL && !SameMode(&Mode->DevMode, DevMode))
        Mode = Mode->Next;

    return Mode;
}

static PDISPLAY_MODE
FindSettings(_In_ const DISPLAY_DATA *Data, _In_ const DEVMODEW *Settings)
{
    const DWORD Fields = Settings->dmFields;
    PDISPLAY_MODE Mode;

    for (Mode = Data->Modes; Mode != NULL; Mode = Mode->Next)
    {
        if ((!(Fields & DM_PELSWIDTH) || Mode->DevMode.dmPelsWidth == Settings->dmPelsWidth) &&
            (!(Fields & DM_PELSHEIGHT) || Mode->DevMode.dmPelsHeight == Settings->dmPelsHeight) &&
            (!(Fields & DM_BITSPERPEL) || Mode->DevMode.dmBitsPerPel == Settings->dmBitsPerPel) &&
            (!(Fields & DM_DISPLAYFREQUENCY) || Mode->DevMode.dmDisplayFrequency == Settings->dmDisplayFrequency))
        {
            break;
        }
    }

    return Mode;
}

static BOOL
IsModeOffered(_In_ const DEVMODEW *DevMode, _In_ const DEVMODEW *Settings)
{
    const DWORD Longer = max(DevMode->dmPelsWidth, DevMode->dmPelsHeight);
    const DWORD Shorter = min(DevMode->dmPelsWidth, DevMode->dmPelsHeight);

    if (Longer < 640 || Shorter < 480)
        return FALSE;

    if ((DevMode->dmFields & DM_DISPLAYORIENTATION) && (Settings->dmFields & DM_DISPLAYORIENTATION) &&
        DevMode->dmDisplayOrientation != Settings->dmDisplayOrientation)
    {
        return FALSE;
    }

    return !(DevMode->dmFields & DM_DISPLAYFIXEDOUTPUT) || !(Settings->dmFields & DM_DISPLAYFIXEDOUTPUT) ||
           Settings->dmDisplayFixedOutput == DMDFO_DEFAULT ||
           DevMode->dmDisplayFixedOutput == Settings->dmDisplayFixedOutput;
}

static BOOL
ReadModes(_Inout_ PDISPLAY_DATA Data, _In_ const DEVMODEW *Settings)
{
    PDISPLAY_MODE Mode, *Last = &Data->Modes;
    DEVMODEW DevMode;
    DWORD Index;

    for (Index = 0; ReadMode(Data, Index, EDS_RAWMODE, &DevMode); Index++)
    {
        if (!IsModeOffered(&DevMode, Settings) || FindMode(Data, &DevMode) != NULL)
            continue;

        Mode = LocalAlloc(LPTR, sizeof(*Mode));
        if (Mode == NULL)
            return FALSE;

        Mode->Unsafe = Data->ModesPruned;
        Mode->DevMode = DevMode;
        *Last = Mode;
        Last = &Mode->Next;
    }

    return TRUE;
}

static VOID
MarkSafeModes(_Inout_ PDISPLAY_DATA Data)
{
    PDISPLAY_MODE Mode;
    BOOL Found = FALSE;
    DEVMODEW DevMode;
    DWORD Index;

    for (Index = 0; ReadMode(Data, Index, 0, &DevMode); Index++)
    {
        Mode = FindMode(Data, &DevMode);
        if (Mode != NULL)
        {
            Mode->Unsafe = FALSE;
            Found = TRUE;
        }
    }

    if (!Found)
    {
        Data->ModesPruned = FALSE;
        Data->KeyIsReadOnly = TRUE;
        Data->PruningOn = FALSE;
    }
}

static BOOL
IsModeVisible(_In_ const DISPLAY_DATA *Data, _In_ const DISPLAY_MODE *Mode)
{
    return !(Data->ModesPruned && Data->PruningOn && Mode->Unsafe);
}

static PDISPLAY_MODE
GetVisibleMode(_In_ const DISPLAY_DATA *Data, _In_ DWORD Index)
{
    PDISPLAY_MODE Mode;

    for (Mode = Data->Modes; Mode != NULL; Mode = Mode->Next)
    {
        if (IsModeVisible(Data, Mode) && Index-- == 0)
            break;
    }

    return Mode;
}

static VOID
CopySettings(_Out_ PSETTINGS_ENTRY Settings, _In_ const DEVMODEW *DevMode)
{
    ZeroMemory(Settings, sizeof(*Settings));
    Settings->dmPelsWidth = DevMode->dmPelsWidth;
    Settings->dmPelsHeight = DevMode->dmPelsHeight;
    Settings->dmBitsPerPel = DevMode->dmBitsPerPel;
    Settings->dmDisplayFrequency = DevMode->dmDisplayFrequency;
}

static BOOL
InitializeModes(_Inout_ PDISPLAY_DATA Data)
{
    DEVMODEW Settings;
    BOOL Known;

    Known = ReadMode(Data, ENUM_CURRENT_SETTINGS, 0, &Settings) ||
            ReadMode(Data, ENUM_REGISTRY_SETTINGS, 0, &Settings);
    if (!Known)
    {
        ZeroMemory(&Settings, sizeof(Settings));
        Settings.dmFields = DM_DISPLAYORIENTATION;
    }

    if (!ReadModes(Data, &Settings))
        return FALSE;

    if (Data->ModesPruned)
        MarkSafeModes(Data);

    if (Known)
        Data->Selected = FindSettings(Data, &Settings);

    if (Data->Selected != NULL)
        Data->Selected->Unsafe = FALSE;
    else
        Data->Selected = GetVisibleMode(Data, 0);

    Data->Saved = Data->Selected;
    if (Known)
        CopySettings(&Data->SavedSettings, &Settings);
    else if (Data->Saved != NULL)
        CopySettings(&Data->SavedSettings, &Data->Saved->DevMode);

    return TRUE;
}

static PDEVMODEW DESK_EXT_CALLBACK
EnumAllModes(PVOID Context, DWORD Index)
{
    PDISPLAY_MODE Mode = GetVisibleMode(DataFromObject(Context), Index);

    return Mode != NULL ? &Mode->DevMode : NULL;
}

static PDEVMODEW DESK_EXT_CALLBACK
GetCurrentMode(PVOID Context)
{
    PDISPLAY_MODE Mode = DataFromObject(Context)->Selected;

    return Mode != NULL ? &Mode->DevMode : NULL;
}

static BOOL DESK_EXT_CALLBACK
SetCurrentMode(PVOID Context, DEVMODEW *DevMode)
{
    PDISPLAY_DATA Data = DataFromObject(Context);
    PDISPLAY_MODE Mode;

    for (Mode = Data->Modes; Mode != NULL; Mode = Mode->Next)
    {
        if (&Mode->DevMode == DevMode && IsModeVisible(Data, Mode))
        {
            Data->Selected = Mode;
            return TRUE;
        }
    }

    return FALSE;
}

static VOID DESK_EXT_CALLBACK
GetPruningMode(PVOID Context, PBOOL ModesPruned, PBOOL KeyIsReadOnly, PBOOL PruningOn)
{
    PDISPLAY_DATA Data = DataFromObject(Context);

    *ModesPruned = Data->ModesPruned;
    *KeyIsReadOnly = Data->KeyIsReadOnly;
    *PruningOn = Data->PruningOn;
}

static VOID DESK_EXT_CALLBACK
SetPruningMode(PVOID Context, BOOL PruningOn)
{
    PDISPLAY_DATA Data = DataFromObject(Context);
    DWORD Value = PruningOn != FALSE;
    HKEY Key;

    if (!Data->ModesPruned || Data->KeyIsReadOnly || Data->PruningOn == (BOOL)Value)
        return;

    Key = OpenDisplayKey(Data, KEY_SET_VALUE);
    if (Key == NULL)
        return;

    /* TODO: Tell the display driver with CDS_ENABLE_UNSAFE_MODES and CDS_DISABLE_UNSAFE_MODES, only the registry knows it */
    if (RegSetValueExW(Key, PRUNING_VALUE, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value)) == ERROR_SUCCESS)
        Data->PruningOn = (BOOL)Value;

    /* TODO: Select the nearest mode that is left when the selected one gets hidden */
    RegCloseKey(Key);
}

static HRESULT
StoreData(_Out_ STGMEDIUM *Medium, _In_reads_bytes_(Size) const VOID *Source, _In_ SIZE_T Size)
{
    HGLOBAL Block = GlobalAlloc(GPTR, Size);

    if (Block == NULL)
        return E_OUTOFMEMORY;

    CopyMemory(Block, Source, Size);
    Medium->tymed = TYMED_HGLOBAL;
    Medium->hGlobal = Block;
    return S_OK;
}

static HRESULT
StoreText(_Out_ STGMEDIUM *Medium, _In_ PCWSTR Text)
{
    return StoreData(Medium, Text, (wcslen(Text) + 1) * sizeof(WCHAR));
}

static HRESULT
StoreInterface(_In_ PDISPLAY_DATA Data, _Out_ STGMEDIUM *Medium)
{
    DESK_EXT_INTERFACE Interface;

    ZeroMemory(&Interface, sizeof(Interface));
    Interface.cbSize = sizeof(Interface);
    Interface.Context = &Data->Object;
    Interface.EnumAllModes = EnumAllModes;
    Interface.SetCurrentMode = SetCurrentMode;
    Interface.GetCurrentMode = GetCurrentMode;
    Interface.SetPruningMode = SetPruningMode;
    Interface.GetPruningMode = GetPruningMode;
    ReadHardwareInformation(Data, &Interface);

    return StoreData(Medium, &Interface, sizeof(Interface));
}

static HRESULT STDMETHODCALLTYPE
DisplayData_QueryInterface(IDataObject *Object, REFIID InterfaceId, void **Interface)
{
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IDataObject))
    {
        *Interface = NULL;
        return E_NOINTERFACE;
    }

    IDataObject_AddRef(Object);
    *Interface = Object;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE
DisplayData_AddRef(IDataObject *Object)
{
    return InterlockedIncrement(&DataFromObject(Object)->References);
}

static ULONG STDMETHODCALLTYPE
DisplayData_Release(IDataObject *Object)
{
    PDISPLAY_DATA Data = DataFromObject(Object);
    LONG References = InterlockedDecrement(&Data->References);
    PDISPLAY_MODE Mode;

    if (References != 0)
        return References;

    while ((Mode = Data->Modes) != NULL)
    {
        Data->Modes = Mode->Next;
        LocalFree(Mode);
    }

    LocalFree(Data);
    return 0;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_QueryGetData(IDataObject *Object, FORMATETC *Format)
{
    UNREFERENCED_PARAMETER(Object);

    if (Format->dwAspect != DVASPECT_CONTENT)
        return DV_E_DVASPECT;

    if (!(Format->tymed & TYMED_HGLOBAL))
        return DV_E_TYMED;

    if (FindFormat(Format->cfFormat) == FormatCount)
        return DV_E_FORMATETC;

    return Format->lindex == -1 ? S_OK : DV_E_LINDEX;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_GetData(IDataObject *Object, FORMATETC *Format, STGMEDIUM *Medium)
{
    PDISPLAY_DATA Data = DataFromObject(Object);
    HRESULT Result;
    BYTE Pruning;

    ZeroMemory(Medium, sizeof(*Medium));
    Result = IDataObject_QueryGetData(Object, Format);
    if (Result != S_OK)
        return Result;

    switch (FindFormat(Format->cfFormat))
    {
        case FormatDevice:
            return StoreText(Medium, Data->Device);

        case FormatName:
            return StoreText(Medium, Data->Name);

        case FormatMonitorDevice:
            return StoreText(Medium, Data->MonitorDevice);

        case FormatMonitor:
            return StoreText(Medium, Data->Monitor);

        case FormatInterface:
            return StoreInterface(Data, Medium);

        case FormatDeviceId:
            return Data->DeviceId[0] != UNICODE_NULL ? StoreText(Medium, Data->DeviceId) : E_UNEXPECTED;

        case FormatKey:
            return StoreText(Medium, Data->Key);

        case FormatStateFlags:
            return StoreData(Medium, &Data->StateFlags, sizeof(Data->StateFlags));

        case FormatPruning:
            Pruning = Data->ModesPruned && Data->PruningOn;
            return StoreData(Medium, &Pruning, sizeof(Pruning));

        default:
            return DV_E_FORMATETC;
    }
}

static HRESULT STDMETHODCALLTYPE
DisplayData_GetDataHere(IDataObject *Object, FORMATETC *Format, STGMEDIUM *Medium)
{
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Medium);

    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_GetCanonicalFormatEtc(IDataObject *Object, FORMATETC *Format, FORMATETC *Canonical)
{
    HRESULT Result = IDataObject_QueryGetData(Object, Format);

    if (Result != S_OK)
    {
        ZeroMemory(Canonical, sizeof(*Canonical));
        return Result;
    }

    *Canonical = *Format;
    if (Format->ptd == NULL)
        return DATA_S_SAMEFORMATETC;

    Canonical->ptd = NULL;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_SetData(IDataObject *Object, FORMATETC *Format, STGMEDIUM *Medium, BOOL Release)
{
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Medium);
    UNREFERENCED_PARAMETER(Release);

    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_EnumFormatEtc(IDataObject *Object, DWORD Direction, IEnumFORMATETC **Enumerator)
{
    FORMATETC Formats[FormatCount];
    UINT Index;

    UNREFERENCED_PARAMETER(Object);

    *Enumerator = NULL;
    if (Direction != DATADIR_GET)
        return E_NOTIMPL;

    for (Index = 0; Index < FormatCount; Index++)
    {
        Formats[Index].cfFormat = (CLIPFORMAT)RegisterClipboardFormatW(FormatNames[Index]);
        Formats[Index].ptd = NULL;
        Formats[Index].dwAspect = DVASPECT_CONTENT;
        Formats[Index].lindex = -1;
        Formats[Index].tymed = TYMED_HGLOBAL;
    }

    return SHCreateStdEnumFmtEtc(FormatCount, Formats, Enumerator);
}

static HRESULT STDMETHODCALLTYPE
DisplayData_DAdvise(IDataObject *Object, FORMATETC *Format, DWORD Flags, IAdviseSink *Sink, DWORD *Connection)
{
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Sink);

    *Connection = 0;
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_DUnadvise(IDataObject *Object, DWORD Connection)
{
    UNREFERENCED_PARAMETER(Object);
    UNREFERENCED_PARAMETER(Connection);

    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE
DisplayData_EnumDAdvise(IDataObject *Object, IEnumSTATDATA **Enumerator)
{
    UNREFERENCED_PARAMETER(Object);

    *Enumerator = NULL;
    return OLE_E_ADVISENOTSUPPORTED;
}

static IDataObjectVtbl DisplayDataMethods =
{
    DisplayData_QueryInterface,
    DisplayData_AddRef,
    DisplayData_Release,
    DisplayData_GetData,
    DisplayData_GetDataHere,
    DisplayData_QueryGetData,
    DisplayData_GetCanonicalFormatEtc,
    DisplayData_SetData,
    DisplayData_EnumFormatEtc,
    DisplayData_DAdvise,
    DisplayData_DUnadvise,
    DisplayData_EnumDAdvise
};

IDataObject *
CreateDevSettings(PDISPLAY_DEVICE_ENTRY DisplayDeviceInfo)
{
    PDISPLAY_DATA Data = LocalAlloc(LPTR, sizeof(*Data));

    if (Data == NULL)
        return NULL;

    Data->Object.lpVtbl = &DisplayDataMethods;
    Data->References = 1;
    Data->StateFlags = DisplayDeviceInfo->DeviceStateFlags;
    Data->ModesPruned = (Data->StateFlags & DISPLAY_DEVICE_MODESPRUNED) != 0;
    StringCchCopyW(Data->Device, _countof(Data->Device), DisplayDeviceInfo->DeviceName);
    StringCchCopyW(Data->Name, _countof(Data->Name), DisplayDeviceInfo->DeviceDescription);
    StringCchCopyW(Data->Key, _countof(Data->Key), DisplayDeviceInfo->DeviceKey);

    ReadMonitor(Data);
    ReadDeviceId(Data, DisplayDeviceInfo->DeviceID);
    if (Data->ModesPruned)
        ReadPruningMode(Data);

    if (!InitializeModes(Data))
    {
        IDataObject_Release(&Data->Object);
        return NULL;
    }

    return &Data->Object;
}

LONG WINAPI
DisplaySaveSettings(PVOID pContext, HWND hwndPropSheet)
{
    PDISPLAY_DATA Data = DataFromObject(pContext);
    LONG Result = DISP_CHANGE_SUCCESSFUL;
    SETTINGS_ENTRY Settings;
    BOOL Kept;

    if (Data->Selected == Data->Saved)
        return Result;

    CopySettings(&Settings, &Data->Selected->DevMode);
    Kept = SwitchDisplayMode(hwndPropSheet, Data->Device, &Data->SavedSettings, &Settings, &Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return Result;

    if (Kept)
    {
        Data->Saved = Data->Selected;
        Data->SavedSettings = Settings;
    }
    else
    {
        Data->Selected = Data->Saved;
    }

    return Result;
}
