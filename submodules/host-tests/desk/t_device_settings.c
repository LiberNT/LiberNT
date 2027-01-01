/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The settings object of a display gives extensions its names, modes and callbacks and leaves nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/cpl/desk/displaydata.c"
#include <hostcheck.h>

#define DISPLAY L"\\\\.\\DISPLAY1"
#define VIDEO_KEY L"System\\CurrentControlSet\\Control\\Video\\{A}\\0000"
#define HARDWARE_ID L"PCI\\VEN_1234&DEV_0001"
#define INSTANCE_ID HARDWARE_ID L"\\3&1"
#define FORMATS 0xC001

const IID IID_IUnknown = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IDataObject = { 0x10E, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
HINSTANCE hApplet;

static const WCHAR *Formats[] =
{
    DESK_EXT_DISPLAYDEVICE, DESK_EXT_DISPLAYNAME, DESK_EXT_MONITORDEVICE, DESK_EXT_MONITORNAME, DESK_EXT_EXTINTERFACE,
    DESK_EXT_DISPLAYID, DESK_EXT_DISPLAYKEY, DESK_EXT_DISPLAYSTATEFLAGS, DESK_EXT_PRUNINGMODE,
};

enum { DEVICE, NAME, MONITOR_DEVICE, MONITOR_NAME, INTERFACE, DISPLAY_ID, KEY, STATE, PRUNING };

/* Width, height, depth, frequency, orientation, and whether the monitor can show the mode */
static const struct
{
    DWORD Width, Height, Bits, Frequency, Orientation;
    BOOL Safe;
} Modes[] =
{
    { 1920, 1080, 32, 60, 0, TRUE },
    { 320, 200, 32, 60, 0, TRUE },
    { 1920, 1080, 32, 60, 0, TRUE },
    { 1280, 720, 32, 75, 0, FALSE },
    { 1080, 1920, 32, 60, 1, TRUE },
    { 1024, 768, 32, 60, 0, TRUE },
    { 480, 640, 32, 60, 0, TRUE },
};

static UINT Blocks, Heaps, Globals, Keys, DeviceLists, FailAt, Allocations;
static UINT Monitors, Unused, KeyAccess, PruningValue, PruningWrites, MemorySize, ChipLength, Current;
static BOOL NoDevice, NoCurrent;
static UINT Switches;
static LONG SwitchResult;
static BOOL SwitchKept;
static SETTINGS_ENTRY From, To;
static UINT Enumerated;

static void *Allocate(SIZE_T Size, UINT *Count, BOOL Clear)
{
    void *Block;

    if (++Allocations == FailAt)
        return NULL;
    Block = malloc(Size);
    memset(Block, Clear ? 0 : 0x5A, Size);
    ++*Count;
    return Block;
}

static void Free(void *Block, UINT *Count)
{
    if (!Block)
        return;
    HOST_CHECK(*Count > 0);
    --*Count;
    free(Block);
}

HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Size) { return Allocate(Size, &Blocks, (Flags & LMEM_ZEROINIT) != 0); }
HLOCAL WINAPI LocalFree(HLOCAL Block) { Free(Block, &Blocks); return NULL; }
HGLOBAL WINAPI GlobalAlloc(UINT Flags, SIZE_T Size) { return Allocate(Size, &Globals, (Flags & GMEM_ZEROINIT) != 0); }
HGLOBAL WINAPI GlobalFree(HGLOBAL Block) { Free(Block, &Globals); return NULL; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { (void)Heap; return Allocate(Size, &Heaps, (Flags & HEAP_ZERO_MEMORY) != 0); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { (void)Heap; (void)Flags; Free(Block, &Heaps); return TRUE; }

UINT WINAPI RegisterClipboardFormatW(LPCWSTR Name)
{
    UINT Index = 0;

    while (Index < _countof(Formats) && _wcsicmp(Name, Formats[Index]))
        Index++;
    HOST_CHECK(Index < _countof(Formats) || !_wcsicmp(Name, L"Monitor ID"));
    return FORMATS + Index;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Length)
{
    (void)Instance;
    HOST_CHECK(Id == IDS_MULTIPLEMONITORS || Id == IDS_UNKNOWNMONITOR);
    return _snwprintf(Buffer, Length, L"%s", Id == IDS_MULTIPLEMONITORS ? L"(Several)" : L"(Unknown)");
}

BOOL WINAPI EnumDisplayDevicesW(LPCWSTR Device, DWORD Index, PDISPLAY_DEVICEW Found, DWORD Flags)
{
    HOST_CHECK(Device && !_wcsicmp(Device, DISPLAY) && !Flags && Found->cb == sizeof(*Found));
    if (Index >= Monitors)
        return FALSE;
    Found->StateFlags = DISPLAY_DEVICE_ATTACHED | (Index < Unused ? 0 : DISPLAY_DEVICE_ACTIVE);
    _snwprintf(Found->DeviceName, _countof(Found->DeviceName), DISPLAY L"\\Monitor%u", Index);
    _snwprintf(Found->DeviceString, _countof(Found->DeviceString), L"Monitor %u", Index);
    return TRUE;
}

static void DescribeMode(UINT Index, DEVMODEW *Mode)
{
    Mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_DISPLAYORIENTATION;
    Mode->dmPelsWidth = Modes[Index].Width;
    Mode->dmPelsHeight = Modes[Index].Height;
    Mode->dmBitsPerPel = Modes[Index].Bits;
    Mode->dmDisplayFrequency = Modes[Index].Frequency;
    Mode->dmDisplayOrientation = Modes[Index].Orientation;
}

BOOL WINAPI EnumDisplaySettingsExW(LPCWSTR Device, DWORD Index, DEVMODEW *Mode, DWORD Flags)
{
    UINT Place;

    HOST_CHECK(Device && !_wcsicmp(Device, DISPLAY) && Mode->dmSize == sizeof(*Mode) && !Mode->dmDriverExtra);
    if (Index == ENUM_CURRENT_SETTINGS)
    {
        if (!NoCurrent)
            DescribeMode(Current, Mode);
        return !NoCurrent;
    }
    if (Index == ENUM_REGISTRY_SETTINGS)
        return FALSE;
    for (Place = 0; Place < _countof(Modes); Place++)
    {
        if (!(Flags & EDS_RAWMODE) && !Modes[Place].Safe)
            continue;
        if (Index-- == 0)
        {
            DescribeMode(Place, Mode);
            return TRUE;
        }
    }
    return FALSE;
}

HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Window, DWORD Flags)
{
    HOST_CHECK(!Class && !Window && Flags == (DIGCF_ALLCLASSES | DIGCF_PRESENT) && !_wcsicmp(Enumerator, HARDWARE_ID));
    DeviceLists++;
    return (HDEVINFO)2;
}

BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO List)
{
    HOST_CHECK(List == (HDEVINFO)2 && DeviceLists > 0);
    DeviceLists--;
    return TRUE;
}

BOOL WINAPI SetupDiEnumDeviceInfo(HDEVINFO List, DWORD Index, PSP_DEVINFO_DATA Data)
{
    (void)List;
    HOST_CHECK(Data->cbSize == sizeof(*Data));
    return Index == 0 && !NoDevice;
}

static DWORD LastError;
DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

BOOL WINAPI SetupDiGetDeviceInstanceIdW(HDEVINFO List, PSP_DEVINFO_DATA Data, PWSTR Id, DWORD Size, PDWORD Needed)
{
    (void)List; (void)Data;
    if (Needed)
        *Needed = _countof(INSTANCE_ID);
    if (Size < _countof(INSTANCE_ID))
    {
        LastError = ERROR_INSUFFICIENT_BUFFER;
        return FALSE;
    }
    memcpy(Id, INSTANCE_ID, sizeof(INSTANCE_ID));
    return TRUE;
}

LONG WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Key)
{
    (void)Options;
    HOST_CHECK(Root == HKEY_LOCAL_MACHINE && !_wcsicmp(Name, VIDEO_KEY));
    if ((Access & KEY_SET_VALUE) ? KeyAccess < 2 : KeyAccess < 1)
        return ERROR_ACCESS_DENIED;
    Keys++;
    *Key = (HKEY)(ULONG_PTR)((Access & KEY_SET_VALUE) ? 4 : 3);
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(Keys-- > 0 && Key);
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    static const WCHAR Dac[] = L"Internal";
    UINT Index;

    (void)Reserved;
    HOST_CHECK(Key == (HKEY)3 || Key == (HKEY)4);
    if (!_wcsicmp(Name, L"PruningMode") || (!_wcsicmp(Name, L"HardwareInformation.MemorySize") && MemorySize))
    {
        HOST_CHECK(*Size == sizeof(DWORD));
        *(DWORD *)Data = _wcsicmp(Name, L"PruningMode") ? MemorySize : PruningValue;
        *Type = REG_DWORD;
        return ERROR_SUCCESS;
    }
    if (!_wcsicmp(Name, L"HardwareInformation.DacType"))
    {
        HOST_CHECK(*Size >= sizeof(Dac));
        memcpy(Data, Dac, sizeof(Dac));
        *Size = sizeof(Dac);
        *Type = REG_SZ;
        return ERROR_SUCCESS;
    }
    if (!_wcsicmp(Name, L"HardwareInformation.ChipType") && ChipLength)
    {
        if (*Size < ChipLength * sizeof(WCHAR))
            return ERROR_MORE_DATA;
        for (Index = 0; Index < ChipLength; Index++)
            ((WCHAR *)Data)[Index] = L'C';
        *Size = ChipLength * sizeof(WCHAR);
        *Type = REG_BINARY;
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    (void)Reserved;
    HOST_CHECK(Key == (HKEY)4 && !_wcsicmp(Name, L"PruningMode") && Type == REG_DWORD && Size == sizeof(DWORD));
    PruningValue = *(const DWORD *)Data;
    PruningWrites++;
    return ERROR_SUCCESS;
}

HRESULT WINAPI SHCreateStdEnumFmtEtc(UINT Count, const FORMATETC *Entries, IEnumFORMATETC **Enumerator)
{
    UINT Index, Seen = 0;

    for (Index = 0; Index < Count; Index++)
    {
        HOST_CHECK(Entries[Index].dwAspect == DVASPECT_CONTENT && Entries[Index].lindex == -1 && !Entries[Index].ptd);
        HOST_CHECK(Entries[Index].tymed == TYMED_HGLOBAL);
        if (Entries[Index].cfFormat < FORMATS + _countof(Formats))
            Seen |= 1 << (Entries[Index].cfFormat - FORMATS);
    }
    HOST_CHECK(Seen == (1 << _countof(Formats)) - 1);
    Enumerated++;
    *Enumerator = (IEnumFORMATETC *)5;
    return S_OK;
}

BOOL SwitchDisplayMode(HWND Window, PWSTR Device, PSETTINGS_ENTRY Before, PSETTINGS_ENTRY After, OUT PLONG Result)
{
    HOST_CHECK(Window == (HWND)6 && !_wcsicmp(Device, DISPLAY));
    Switches++;
    From = *Before;
    To = *After;
    *Result = SwitchResult;
    return SwitchKept;
}

static IDataObject *Create(DWORD StateFlags)
{
    static DISPLAY_DEVICE_ENTRY Entry;

    Entry.DeviceName = DISPLAY;
    Entry.DeviceDescription = L"Adapter";
    Entry.DeviceKey = L"\\REGISTRY\\Machine\\" VIDEO_KEY;
    Entry.DeviceID = HARDWARE_ID;
    Entry.DeviceStateFlags = StateFlags;
    Allocations = 0;
    return CreateDevSettings(&Entry);
}

static void Reset(void)
{
    Monitors = 1;
    KeyAccess = 2;
    Unused = PruningValue = PruningWrites = MemorySize = ChipLength = Current = Switches = FailAt = 0;
    NoDevice = NoCurrent = FALSE;
    Blocks = Heaps = Globals = Keys = DeviceLists = 0;
}

static void CheckNothingLeft(const char *Name)
{
    HOST_CHECK_MSG(!Blocks && !Heaps && !Globals, "%s: %u local blocks, %u heap blocks and %u global blocks are left", Name, Blocks, Heaps, Globals);
    HOST_CHECK_MSG(!Keys && !DeviceLists, "%s: %u keys and %u device lists are open", Name, Keys, DeviceLists);
}

static FORMATETC Format(UINT Which)
{
    FORMATETC Result = { (CLIPFORMAT)(FORMATS + Which), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };

    return Result;
}

static HRESULT Get(IDataObject *Object, UINT Which, STGMEDIUM *Medium)
{
    FORMATETC Wanted = Format(Which);
    HRESULT Result;

    memset(Medium, 0xA5, sizeof(*Medium));
    Result = IDataObject_GetData(Object, &Wanted, Medium);
    HOST_CHECK(Result != S_OK || (Medium->tymed == TYMED_HGLOBAL && Medium->hGlobal && !Medium->pUnkForRelease));
    HOST_CHECK(Result == S_OK || (!Medium->tymed && !Medium->hGlobal));
    return Result;
}

static void CheckText(IDataObject *Object, UINT Which, PCWSTR Expected)
{
    STGMEDIUM Medium;
    HRESULT Result = Get(Object, Which, &Medium);

    HOST_CHECK_MSG(Result == (Expected ? S_OK : E_UNEXPECTED), "text %u: 0x%x", Which, (unsigned)Result);
    if (Result == S_OK)
        HOST_CHECK_MSG(!_wcsicmp(Medium.hGlobal, Expected ? Expected : L""), "text %u is wrong", Which);
    GlobalFree(Medium.hGlobal);
}

static DESK_EXT_INTERFACE GetInterface(IDataObject *Object)
{
    DESK_EXT_INTERFACE Interface = { 0 };
    STGMEDIUM Medium;

    HOST_CHECK(Get(Object, INTERFACE, &Medium) == S_OK);
    if (Medium.hGlobal)
        Interface = *(DESK_EXT_INTERFACE *)Medium.hGlobal;
    GlobalFree(Medium.hGlobal);
    HOST_CHECK(Interface.cbSize == sizeof(Interface));
    return Interface;
}

static void TestData(void)
{
    DESK_EXT_INTERFACE Interface;
    IDataObject *Object;
    STGMEDIUM Medium;

    Reset();
    MemorySize = 64 * 1024 * 1024;
    Object = Create(DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
    HOST_CHECK(Object);
    CheckText(Object, DEVICE, DISPLAY);
    CheckText(Object, NAME, L"Adapter");
    CheckText(Object, KEY, L"\\REGISTRY\\Machine\\" VIDEO_KEY);
    CheckText(Object, DISPLAY_ID, INSTANCE_ID);
    CheckText(Object, MONITOR_NAME, L"Monitor 0");
    CheckText(Object, MONITOR_DEVICE, DISPLAY L"\\Monitor0");
    HOST_CHECK(Get(Object, STATE, &Medium) == S_OK && *(DWORD *)Medium.hGlobal == DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
    GlobalFree(Medium.hGlobal);
    HOST_CHECK(Get(Object, PRUNING, &Medium) == S_OK && !*(BYTE *)Medium.hGlobal);
    GlobalFree(Medium.hGlobal);
    HOST_CHECK(Get(Object, _countof(Formats) + 5, &Medium) == DV_E_FORMATETC);

    Interface = GetInterface(Object);
    HOST_CHECK(!_wcsicmp(Interface.MemorySize, L"64 MB") && !_wcsicmp(Interface.DacType, L"Internal"));
    HOST_CHECK(!Interface.ChipType[0] && !Interface.AdapterString[0] && !Interface.BiosString[0]);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("data");

    Reset();
    Monitors = 3;
    NoDevice = TRUE;
    MemorySize = 3584 * 1024;
    ChipLength = 128;
    Object = Create(0);
    CheckText(Object, MONITOR_NAME, L"(Several)");
    CheckText(Object, DISPLAY_ID, NULL);
    Interface = GetInterface(Object);
    HOST_CHECK_MSG(!_wcsicmp(Interface.MemorySize, L"3584 KB"), "3.5 MB of memory have the wrong text");
    HOST_CHECK_MSG(!Interface.ChipType[127], "a value without an end runs into the next one");
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("no device");

    Reset();
    Monitors = 0;
    KeyAccess = 0;
    Object = Create(0);
    CheckText(Object, MONITOR_NAME, L"(Unknown)");
    CheckText(Object, MONITOR_DEVICE, L"");
    Interface = GetInterface(Object);
    HOST_CHECK(!Interface.MemorySize[0] && !Interface.DacType[0]);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("no monitor");

    Reset();
    Monitors = 2;
    Unused = 1;
    Object = Create(0);
    CheckText(Object, MONITOR_NAME, L"Monitor 1");
    CheckText(Object, MONITOR_DEVICE, DISPLAY L"\\Monitor1");
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("a monitor that is not in use");
}

static void TestMethods(void)
{
    static const IID Other = { 1 };
    IEnumFORMATETC *Enumerator = NULL;
    IEnumSTATDATA *Sinks = (IEnumSTATDATA *)7;
    IDataObject *Object;
    FORMATETC Wanted, Result;
    STGMEDIUM Medium;
    void *Found = NULL;
    DWORD Connection = 9;
    ULONG Count;

    Reset();
    Object = Create(0);
    HOST_CHECK(IDataObject_AddRef(Object) == 2 && IDataObject_Release(Object) == 1);
    HOST_CHECK(IDataObject_QueryInterface(Object, &IID_IUnknown, &Found) == S_OK && Found == Object);
    Count = IDataObject_AddRef(Object);
    HOST_CHECK_MSG(Count == 3, "%u references after a query", (unsigned)Count);
    HOST_CHECK(IDataObject_QueryInterface(Object, &IID_IDataObject, &Found) == S_OK && Found == Object);
    HOST_CHECK(IDataObject_QueryInterface(Object, &Other, &Found) == E_NOINTERFACE && !Found);
    while (IDataObject_AddRef(Object) != 10);
    while (IDataObject_Release(Object) != 1);

    Wanted = Format(NAME);
    HOST_CHECK(IDataObject_QueryGetData(Object, &Wanted) == S_OK);
    Wanted.lindex = 0;
    HOST_CHECK(IDataObject_QueryGetData(Object, &Wanted) == DV_E_LINDEX);
    Wanted.cfFormat = 1;
    HOST_CHECK_MSG(IDataObject_QueryGetData(Object, &Wanted) == DV_E_FORMATETC, "an index is looked at before the format");
    Wanted.tymed = TYMED_FILE;
    HOST_CHECK_MSG(IDataObject_QueryGetData(Object, &Wanted) == DV_E_TYMED, "an index is looked at before the medium");
    Wanted.dwAspect = DVASPECT_ICON;
    HOST_CHECK(IDataObject_QueryGetData(Object, &Wanted) == DV_E_DVASPECT);
    memset(&Result, 0xA5, sizeof(Result));
    HOST_CHECK(IDataObject_GetCanonicalFormatEtc(Object, &Wanted, &Result) == DV_E_DVASPECT && !Result.cfFormat && !Result.tymed);

    Wanted = Format(NAME);
    HOST_CHECK(IDataObject_GetCanonicalFormatEtc(Object, &Wanted, &Result) == DATA_S_SAMEFORMATETC && Result.cfFormat == Wanted.cfFormat);
    Wanted.ptd = (DVTARGETDEVICE *)8;
    HOST_CHECK(IDataObject_GetCanonicalFormatEtc(Object, &Wanted, &Result) == S_OK && !Result.ptd && Result.lindex == -1);

    HOST_CHECK(IDataObject_GetDataHere(Object, &Wanted, &Medium) == E_NOTIMPL);
    HOST_CHECK(IDataObject_SetData(Object, &Wanted, &Medium, FALSE) == E_NOTIMPL);
    HOST_CHECK(IDataObject_DAdvise(Object, &Wanted, 0, NULL, &Connection) == OLE_E_ADVISENOTSUPPORTED && !Connection);
    HOST_CHECK(IDataObject_DUnadvise(Object, 1) == OLE_E_ADVISENOTSUPPORTED);
    HOST_CHECK(IDataObject_EnumDAdvise(Object, &Sinks) == OLE_E_ADVISENOTSUPPORTED && !Sinks);
    HOST_CHECK(IDataObject_EnumFormatEtc(Object, DATADIR_GET, &Enumerator) == S_OK && Enumerator && Enumerated == 1);
    HOST_CHECK(IDataObject_EnumFormatEtc(Object, DATADIR_SET, &Enumerator) == E_NOTIMPL && !Enumerator && Enumerated == 1);

    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("methods");
}

static void CheckModes(DESK_EXT_INTERFACE *Interface, const char *Name, UINT Count, const UINT *Expected)
{
    PDEVMODEW Mode;
    UINT Index;

    for (Index = 0; Index < Count; Index++)
    {
        Mode = Interface->EnumAllModes(Interface->Context, Index);
        HOST_CHECK_MSG(Mode && Mode->dmPelsWidth == Modes[Expected[Index]].Width && Mode->dmPelsHeight == Modes[Expected[Index]].Height &&
                       Mode->dmDisplayFrequency == Modes[Expected[Index]].Frequency, "%s: mode %u is %ux%u", Name, Index,
                       Mode ? (unsigned)Mode->dmPelsWidth : 0, Mode ? (unsigned)Mode->dmPelsHeight : 0);
    }
    HOST_CHECK_MSG(!Interface->EnumAllModes(Interface->Context, Count), "%s: more than %u modes", Name, Count);
}

static void TestModes(void)
{
    static const UINT All[] = { 0, 3, 5, 6 }, Safe[] = { 0, 5, 6 };
    BOOL Pruned = 9, ReadOnly = 9, On = 9;
    DESK_EXT_INTERFACE Interface;
    IDataObject *Object;
    PDEVMODEW Mode;

    Reset();
    PruningValue = 1;
    Object = Create(0);
    Interface = GetInterface(Object);
    CheckModes(&Interface, "all modes", _countof(All), All);
    Mode = Interface.GetCurrentMode(Interface.Context);
    HOST_CHECK(Mode && Mode == Interface.EnumAllModes(Interface.Context, 0));
    HOST_CHECK(!Interface.SetCurrentMode(Interface.Context, (PDEVMODEW)&Pruned) && Interface.GetCurrentMode(Interface.Context) == Mode);
    HOST_CHECK(!Interface.SetCurrentMode(Interface.Context, NULL));
    Interface.GetPruningMode(Interface.Context, &Pruned, &ReadOnly, &On);
    HOST_CHECK_MSG(!Pruned && !ReadOnly && !On, "a display that hides nothing: pruned %d, read only %d, on %d", Pruned, ReadOnly, On);
    Interface.SetPruningMode(Interface.Context, TRUE);
    HOST_CHECK(!PruningWrites);

    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && !Switches);
    HOST_CHECK(Interface.SetCurrentMode(Interface.Context, Interface.EnumAllModes(Interface.Context, 1)));
    SwitchResult = DISP_CHANGE_FAILED;
    SwitchKept = FALSE;
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_FAILED && Switches == 1);
    HOST_CHECK(Interface.GetCurrentMode(Interface.Context) == Interface.EnumAllModes(Interface.Context, 1));
    HOST_CHECK(From.dmPelsWidth == 1920 && From.dmPelsHeight == 1080 && From.dmBitsPerPel == 32 && From.dmDisplayFrequency == 60);
    HOST_CHECK(To.dmPelsWidth == Interface.EnumAllModes(Interface.Context, 1)->dmPelsWidth && To.dmBitsPerPel == 32);
    SwitchResult = DISP_CHANGE_SUCCESSFUL;
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && Switches == 2);
    HOST_CHECK(Interface.GetCurrentMode(Interface.Context) == Mode);
    HOST_CHECK(Interface.SetCurrentMode(Interface.Context, Interface.EnumAllModes(Interface.Context, 1)));
    SwitchKept = TRUE;
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && Switches == 3);
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && Switches == 3);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("modes");

    Reset();
    PruningValue = 1;
    Object = Create(DISPLAY_DEVICE_MODESPRUNED);
    Interface = GetInterface(Object);
    Interface.GetPruningMode(Interface.Context, &Pruned, &ReadOnly, &On);
    HOST_CHECK(Pruned == 1 && !ReadOnly && On == 1);
    CheckModes(&Interface, "safe modes", _countof(Safe), Safe);
    Interface.SetPruningMode(Interface.Context, 5);
    HOST_CHECK(!PruningWrites);
    Interface.SetPruningMode(Interface.Context, FALSE);
    HOST_CHECK(PruningWrites == 1 && !PruningValue);
    CheckModes(&Interface, "unsafe modes", _countof(All), All);
    Interface.SetPruningMode(Interface.Context, 5);
    HOST_CHECK(PruningWrites == 2 && PruningValue == 1);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("pruned modes");

    Reset();
    KeyAccess = 1;
    PruningValue = 1;
    Object = Create(DISPLAY_DEVICE_MODESPRUNED);
    Interface = GetInterface(Object);
    Interface.GetPruningMode(Interface.Context, &Pruned, &ReadOnly, &On);
    HOST_CHECK_MSG(Pruned && ReadOnly && On, "a key that can only be read: pruned %d, read only %d, on %d", Pruned, ReadOnly, On);
    Interface.SetPruningMode(Interface.Context, FALSE);
    HOST_CHECK(!PruningWrites);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("a key that can only be read");

    Reset();
    PruningValue = 1;
    Current = 3;
    Object = Create(DISPLAY_DEVICE_MODESPRUNED);
    Interface = GetInterface(Object);
    CheckModes(&Interface, "an unsafe mode is in use", _countof(All), All);
    HOST_CHECK(Interface.GetCurrentMode(Interface.Context) == Interface.EnumAllModes(Interface.Context, 1));
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("an unsafe mode is in use");

    Reset();
    Current = 1;
    SwitchKept = FALSE;
    Object = Create(0);
    Interface = GetInterface(Object);
    HOST_CHECK(Interface.SetCurrentMode(Interface.Context, Interface.EnumAllModes(Interface.Context, 2)));
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && Switches == 1);
    HOST_CHECK_MSG(From.dmPelsWidth == 320 && From.dmPelsHeight == 200, "goes back to %ux%u", (unsigned)From.dmPelsWidth, (unsigned)From.dmPelsHeight);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("a mode that is not offered is in use");

    Reset();
    NoCurrent = TRUE;
    Object = Create(0);
    Interface = GetInterface(Object);
    Mode = Interface.GetCurrentMode(Interface.Context);
    HOST_CHECK_MSG(Mode && Mode == Interface.EnumAllModes(Interface.Context, 0), "no mode is selected when the current one is not known");
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && !Switches);
    HOST_CHECK(IDataObject_Release(Object) == 0);
    CheckNothingLeft("no current mode");
}

static void TestNoMemory(void)
{
    IDataObject *Object;
    UINT Fail;

    for (Fail = 1; Fail < 60; Fail++)
    {
        Reset();
        FailAt = Fail;
        Object = Create(0);
        if (Object)
        {
            FailAt = 0;
            IDataObject_Release(Object);
        }
        CheckNothingLeft("no memory");
    }
}

int main(void)
{
    DESK_EXT_INTERFACE Interface;
    IDataObject *Object;

    TestData();
    TestMethods();
    TestModes();
    TestNoMemory();

    /* No current mode is known, but the user has chosen one */
    Reset();
    NoCurrent = TRUE;
    SwitchKept = TRUE;
    Object = Create(0);
    Interface = GetInterface(Object);
    HOST_CHECK(Interface.SetCurrentMode(Interface.Context, Interface.EnumAllModes(Interface.Context, 2)));
    HOST_CHECK(DisplaySaveSettings(Interface.Context, (HWND)6) == DISP_CHANGE_SUCCESSFUL && Switches == 1);
    HOST_CHECK(To.dmPelsWidth == 1024 && To.dmPelsHeight == 768);
    IDataObject_Release(Object);
    CheckNothingLeft("first mode");
    return HOST_CHECK_DONE();
}
