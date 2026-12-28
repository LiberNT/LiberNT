/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows.Gaming.Input finds, reads and rumbles Xbox gamepads connected over USB and Bluetooth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#define WIN32_LEAN_AND_MEAN
#define WINE_NO_TRACE_MSGS
#define WINE_NO_DEBUG_MSGS
#include "dll/win32/windows.gaming.input/provider.c"
#include "dll/directx/wine/dinput/device_private.h"
#define __WINE_WINTERNL_H
#include "wine/hid.h"
#include <stdio.h>
#include <stdlib.h>

typedef ULONG POOL_TYPE;
#include <hidpddi.h>
#include "pad_descriptors.h"

static UINT Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

/* What the extracted functions of DirectInput use of its private structures */
struct hid_joystick
{
    struct dinput_device base;
    PHIDP_PREPARSED_DATA preparsed;
    HIDP_CAPS caps;
    struct pid_effect_update
    {
        ULONG axis_count;
        struct hid_value_caps *axis_caps[6];
        struct hid_value_caps *trigger_button_caps;
    } pid_effect_update;
};

static const WCHAR *object_usage_to_string(DIDEVICEOBJECTINSTANCEW *instance) { return NULL; }
static const char *debugstr_diobjectdataformat(const DIOBJECTDATAFORMAT *data) { return ""; }
#include "dinput_objects.h"
#include "dinput_match.h"

/* The XInput collection of drivers/hid/xboxhid: signed sticks with up positive, four in one item */
static UCHAR UsbPad[] =
{
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34,
    0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x04, 0x81, 0x02,
    0x09, 0x32, 0x09, 0x35, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    HAT(0x42), BUTTONS(10), 0xC0
};

typedef struct _TEST_PAD
{
    PCWSTR Path;
    PUCHAR Descriptor;
    ULONG DescriptorLength;
    BOOL Listed;
    WineGameControllerType Type;
    HIDP_DEVICE_DESC Description;
} TEST_PAD;

static TEST_PAD Pads[] =
{
    { CLASSIC L"&IG_00#8&1&0&0000" HID_INTERFACE, PedalPad, sizeof(PedalPad), TRUE, WineGameControllerType_Gamepad },
    { LOW_ENERGY L"&ig_00#9&1&0&0000" HID_INTERFACE, AxisPad, sizeof(AxisPad), TRUE, WineGameControllerType_Gamepad },
    { L"\\\\?\\hid#vid_045e&pid_028e&xi_00&col02#7&1&0&0001" XINPUT_INTERFACE, UsbPad, sizeof(UsbPad), TRUE, WineGameControllerType_Gamepad },
    { L"\\\\?\\HID#VID_045E&PID_028E&XI_00#7&1&0&0001" XINPUT_INTERFACE, UsbPad, sizeof(UsbPad), TRUE, WineGameControllerType_Gamepad },
    { L"\\\\?\\hid#vid_045e&pid_028e&ig_00&col01#7&1&0&0000" HID_INTERFACE, AxisPad, sizeof(AxisPad), FALSE },
    { L"\\\\?\\hid#vid_045e&pid_028e&ig_00#7&1&0&0000" HID_INTERFACE, AxisPad, sizeof(AxisPad), FALSE },
    { CLASSIC L"&IG_00#8&3&0&0000" HID_INTERFACE, SharedTriggerPad, sizeof(SharedTriggerPad), TRUE, WineGameControllerType_Joystick },
    { CLASSIC L"#8&2&0&0000" HID_INTERFACE, PedalPad, sizeof(PedalPad), TRUE, WineGameControllerType_Joystick }
};

static struct dinput Dinput = { .dwVersion = DIRECTINPUT_VERSION };
static struct hid_joystick Device;
static TEST_PAD *Current;
static IGameControllerProvider *Created;
static UCHAR Report[64], Written[64];
static ULONG ReportLength, WrittenLength, Writes, OpenEvents;
static BOOL FailWrites, HoldWrites, Cancelled;
static DWORD LastError;
HINSTANCE windows_gaming_input;

static BOOL StoreObject(struct dinput_device *Impl, UINT Index, struct hid_value_caps *Caps, const DIDEVICEOBJECTINSTANCEW *Instance, void *Data)
{
    DIOBJECTDATAFORMAT *Object = Impl->device_format.rgodf + Impl->device_format.dwNumObjs++;

    Object->dwOfs = Instance->dwOfs;
    Object->dwType = Instance->dwType;
    return DIENUM_CONTINUE;
}

typedef struct _ENUM_CONTEXT
{
    LPDIENUMDEVICEOBJECTSCALLBACKW Callback;
    PVOID Context;
} ENUM_CONTEXT;

static BOOL ReportObject(struct dinput_device *Impl, UINT Index, struct hid_value_caps *Caps, const DIDEVICEOBJECTINSTANCEW *Instance, void *Data)
{
    ENUM_CONTEXT *Context = Data;

    return Context->Callback(Instance, Context->Context) ? DIENUM_CONTINUE : DIENUM_STOP;
}

typedef struct _STATE_CONTEXT
{
    PUCHAR State;
    ULONG Index;
} STATE_CONTEXT;

static BOOL StoreValue(struct dinput_device *Impl, UINT Index, struct hid_value_caps *Caps, const DIDEVICEOBJECTINSTANCEW *Instance, void *Data)
{
    STATE_CONTEXT *Context = Data;
    DWORD Offset = Device.base.user_format.rgodf[Context->Index++].dwOfs;
    USAGE Usages[64];
    ULONG Value = 0, Count = ARRAY_SIZE(Usages), i;

    if (Instance->dwType & DIDFT_BUTTON)
    {
        if (HidP_GetUsages(HidP_Input, Instance->wUsagePage, 0, Usages, &Count, Device.preparsed, (PCHAR)Report, ReportLength) != HIDP_STATUS_SUCCESS)
            return DIENUM_CONTINUE;
        for (i = 0; i < Count; ++i)
        {
            if (Usages[i] == Instance->wUsage)
                Context->State[Offset] = 0x80;
        }
        return DIENUM_CONTINUE;
    }
    if (HidP_GetUsageValue(HidP_Input, Instance->wUsagePage, Instance->wCollectionNumber, Instance->wUsage, &Value,
                           Device.preparsed, (PCHAR)Report, ReportLength) != HIDP_STATUS_SUCCESS)
    {
        return DIENUM_CONTINUE;
    }
    if (Instance->dwType & DIDFT_POV)
        *(LONG *)(Context->State + Offset) = Value >= 1 && Value <= 8 ? (Value - 1) * 4500 : -1;
    else
    {
        LONG Signed = Caps->logical_min < 0 ? (SHORT)Value : (LONG)Value;

        *(LONG *)(Context->State + Offset) = (LONG)((LONGLONG)(Signed - Caps->logical_min) * 65535 / (Caps->logical_max - Caps->logical_min));
    }
    return DIENUM_CONTINUE;
}

static const DIPROPHEADER WholeDevice = { sizeof(DIPROPHEADER), sizeof(DIPROPHEADER), 0, DIPH_DEVICE };
#define INPUTS (DIDFT_AXIS | DIDFT_POV | DIDFT_BUTTON)

static ULONG WINAPI Device_AddRef(IDirectInputDevice8W *Iface) { return ++Device.base.ref; }
static ULONG WINAPI Device_Release(IDirectInputDevice8W *Iface)
{
    if (!--Device.base.ref)
    {
        free(Device.base.device_format.rgodf);
        free(Device.base.user_format.rgodf);
        free(Device.base.object_properties);
    }
    return Device.base.ref;
}
static HRESULT WINAPI Device_EnumObjects(IDirectInputDevice8W *Iface, LPDIENUMDEVICEOBJECTSCALLBACKW Callback, void *Data, DWORD Flags)
{
    ENUM_CONTEXT Context = { Callback, Data };

    enum_objects(&Device, &WholeDevice, Flags, ReportObject, &Context);
    return DI_OK;
}
static HRESULT WINAPI Device_SetCooperativeLevel(IDirectInputDevice8W *Iface, HWND Window, DWORD Flags) { return DI_OK; }
static HRESULT WINAPI Device_SetDataFormat(IDirectInputDevice8W *Iface, const DIDATAFORMAT *Format)
{
    CHECK(Device.base.user_format.rgodf == NULL);
    return dinput_device_init_user_format(&Device.base, Format);
}
static HRESULT WINAPI Device_Acquire(IDirectInputDevice8W *Iface) { return Device.base.user_format.rgodf ? DI_OK : DIERR_INVALIDPARAM; }
static HRESULT WINAPI Device_GetDeviceInfo(IDirectInputDevice8W *Iface, DIDEVICEINSTANCEW *Instance) { Instance->dwDevType = DI8DEVTYPE_GAMEPAD; return DI_OK; }
static HRESULT WINAPI Device_GetDeviceState(IDirectInputDevice8W *Iface, DWORD Size, void *State)
{
    STATE_CONTEXT Context = { State };

    CHECK(Size == Device.base.user_format.dwDataSize);
    memset(State, 0, Size);
    enum_objects(&Device, &WholeDevice, INPUTS, StoreValue, &Context);
    return DI_OK;
}

static IDirectInputDevice8WVtbl DeviceVtbl =
{
    .AddRef = Device_AddRef, .Release = Device_Release, .EnumObjects = Device_EnumObjects,
    .SetCooperativeLevel = Device_SetCooperativeLevel, .SetDataFormat = Device_SetDataFormat, .Acquire = Device_Acquire,
    .GetDeviceInfo = Device_GetDeviceInfo, .GetDeviceState = Device_GetDeviceState
};

static ULONG WINAPI Input_Release(IDirectInput8W *Iface) { return 0; }
static HRESULT WINAPI Input_CreateDevice(IDirectInput8W *Iface, REFGUID Guid, IDirectInputDevice8W **Out, IUnknown *Outer)
{
    CHECK(*(const WCHAR **)Guid == Current->Path);
    memset(&Device, 0, sizeof(Device));
    Device.base.IDirectInputDevice8W_iface.lpVtbl = &DeviceVtbl;
    Device.base.dinput = &Dinput;
    Device.base.ref = 1;
    Device.preparsed = Current->Description.CollectionDesc->PreparsedData;
    CHECK(HidP_GetCaps(Device.preparsed, &Device.caps) == HIDP_STATUS_SUCCESS);
    Device.base.device_format.rgodf = calloc(64, sizeof(DIOBJECTDATAFORMAT));
    Device.base.object_properties = calloc(64, sizeof(struct object_properties));
    enum_objects(&Device, &WholeDevice, INPUTS, StoreObject, NULL);
    *Out = &Device.base.IDirectInputDevice8W_iface;
    return DI_OK;
}
static IDirectInput8WVtbl Input8Vtbl = { .Release = Input_Release, .CreateDevice = Input_CreateDevice };
static IDirectInput8W Input8 = { &Input8Vtbl };

HRESULT WINAPI DirectInput8Create(HINSTANCE Instance, DWORD Version, REFIID Iid, LPVOID *Out, LPUNKNOWN Outer) { *Out = &Input8; return DI_OK; }
void manager_on_provider_created(IGameControllerProvider *Provider) { CHECK(!Created); Created = Provider; }
void manager_on_provider_removed(IGameControllerProvider *Provider) { CHECK(Created == Provider); Created = NULL; }
HRESULT weak_reference_source_init(struct weak_reference_source *Source, IUnknown *Object) { Source->weak_reference = (IWeakReference *)1; return S_OK; }
ULONG weak_reference_strong_add_ref(struct weak_reference_source *Source) { return (ULONG)(ULONG_PTR)(Source->weak_reference = (IWeakReference *)((ULONG_PTR)Source->weak_reference + 1)); }
ULONG weak_reference_strong_release(struct weak_reference_source *Source) { return (ULONG)(ULONG_PTR)(Source->weak_reference = (IWeakReference *)((ULONG_PTR)Source->weak_reference - 1)); }

DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
ULONGLONG WINAPI GetTickCount64(void) { return 1; }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attributes, DWORD Creation, DWORD Flags, HANDLE Template) { return Current; }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR Name) { ++OpenEvents; return &OpenEvents; }
BOOL WINAPI CloseHandle(HANDLE Handle) { if (Handle == &OpenEvents) --OpenEvents; return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds) { CHECK(Milliseconds != INFINITE); return HoldWrites ? WAIT_TIMEOUT : WAIT_OBJECT_0; }
BOOL WINAPI CancelIoEx(HANDLE File, LPOVERLAPPED Overlapped) { Cancelled = TRUE; return TRUE; }
BOOL WINAPI WriteFile(HANDLE File, LPCVOID Buffer, DWORD Length, LPDWORD Done, LPOVERLAPPED Overlapped)
{
    CHECK(File == Current && Length == Device.caps.OutputReportByteLength);
    memcpy(Written, Buffer, min(Length, sizeof(Written)));
    WrittenLength = Length;
    ++Writes;
    LastError = ERROR_IO_PENDING;
    return FALSE;
}
BOOL WINAPI GetOverlappedResult(HANDLE File, LPOVERLAPPED Overlapped, LPDWORD Length, BOOL Wait)
{
    CHECK(!HoldWrites || Cancelled);
    *Length = WrittenLength;
    LastError = Cancelled ? ERROR_OPERATION_ABORTED : ERROR_GEN_FAILURE;
    return !FailWrites && !Cancelled;
}
BOOLEAN NTAPI HidD_GetPreparsedData(HANDLE File, PHIDP_PREPARSED_DATA *Data) { *Data = Current->Description.CollectionDesc->PreparsedData; return TRUE; }
BOOLEAN NTAPI HidD_FreePreparsedData(PHIDP_PREPARSED_DATA Data) { return TRUE; }
BOOLEAN NTAPI HidD_GetFeature(HANDLE File, PVOID Buffer, ULONG Length) { return FALSE; }
BOOLEAN NTAPI HidD_SetOutputReport(HANDLE File, PVOID Buffer, ULONG Length) { CHECK(!"rumble uses the interrupt channel"); return FALSE; }

typedef struct _READING
{
    ULONG Buttons;
    GameControllerSwitchPosition Hat;
    DOUBLE LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger;
} READING;

/* The places where gamepad_GetCurrentReading looks */
static READING
Read(IWineGameControllerProvider *Provider)
{
    WineGameControllerState State = {0};
    READING Reading = {0};
    ULONG Index;

    CHECK(IWineGameControllerProvider_get_State(Provider, &State) == S_OK);
    for (Index = 0; Index < 32; ++Index)
        Reading.Buttons |= State.buttons[Index] ? 1u << Index : 0;
    Reading.Hat = State.switches[0];
    Reading.LeftX = State.axes[1];
    Reading.LeftY = State.axes[0];
    Reading.RightX = State.axes[3];
    Reading.RightY = State.axes[2];
    Reading.LeftTrigger = State.axes[4];
    Reading.RightTrigger = State.axes[5];
    return Reading;
}

static VOID
PutShort(ULONG Offset, USHORT Value)
{
    Report[Offset] = (UCHAR)Value;
    Report[Offset + 1] = Value >> 8;
}

static VOID
TestReading(IWineGameControllerProvider *Provider)
{
    static const UCHAR PedalButtons[10] = { 0, 1, 3, 4, 6, 7, 10, 11, 13, 14 };
    BOOL Signed = Current->Descriptor == UsbPad;
    READING Reading;
    ULONG Axis, Index;

    ReportLength = Device.caps.InputReportByteLength;
    for (Axis = 0; Axis < 6; ++Axis)
    {
        const DOUBLE *Values = &Reading.LeftX;

        memset(Report, 0, sizeof(Report));
        Report[0] = 1;
        for (Index = 0; Index < 4; ++Index)
            PutShort(1 + 2 * Index, Signed ? 0x8000 : (Index & 1) ? 0xFFFF : 0);
        PutShort(1 + 2 * Axis, Axis >= 4 ? 0x3FF : Signed ? 0x7FFF : (Axis & 1) ? 0 : 0xFFFF);
        Reading = Read(Provider);
        for (Index = 0; Index < 6; ++Index)
            CHECK(Values[Index] == (Index == Axis ? 1. : 0.));
        CHECK(!Reading.Buttons && Reading.Hat == GameControllerSwitchPosition_Center);
    }
    for (Index = 0; Index < 10; ++Index)
    {
        ULONG Bit = Current->Descriptor == PedalPad ? PedalButtons[Index] : Index;

        memset(Report, 0, sizeof(Report));
        Report[0] = 1;
        Report[14 + Bit / 8] = 1 << (Bit % 8);
        CHECK(Read(Provider).Buttons == 1u << Index);
    }
    memset(Report, 0, sizeof(Report));
    Report[0] = 1;
    Report[13] = 3;
    CHECK(Read(Provider).Hat == GameControllerSwitchPosition_Right);
    if (Current->Descriptor == PedalPad)
    {
        Report[16] = 1;
        CHECK(Read(Provider).Buttons == 1u << 6);
    }
}

static VOID
TestRumble(IWineGameControllerProvider *Provider)
{
    static const UCHAR Full[9] = { 3, 15, 50, 10, 100, 0, 0xFF, 0, 0xFF }, Off[9] = { 3, 15, 0, 0, 0, 0, 0xFF, 0, 0xFF };
    WineGameControllerVibration Vibration = { 65535, 0, 32768, 6554 }, Stop = {0}, Stored;

    Writes = 0;
    CHECK(IWineGameControllerProvider_put_Vibration(Provider, Vibration) == S_OK);
    CHECK(Writes == 1 && WrittenLength == sizeof(Full) && !memcmp(Written, Full, sizeof(Full)));
    CHECK(IWineGameControllerProvider_put_Vibration(Provider, Vibration) == S_OK);
    CHECK(Writes == 1);

    FailWrites = TRUE;
    CHECK(IWineGameControllerProvider_put_Vibration(Provider, Stop) == S_OK);
    CHECK(Writes == 2);
    FailWrites = FALSE;
    HoldWrites = TRUE;
    CHECK(IWineGameControllerProvider_put_Vibration(Provider, Stop) == S_OK);
    CHECK(Writes == 3 && Cancelled);
    HoldWrites = Cancelled = FALSE;
    memset(Written, 0xCC, sizeof(Written));
    CHECK(IWineGameControllerProvider_put_Vibration(Provider, Stop) == S_OK);
    CHECK(Writes == 4 && !memcmp(Written, Off, sizeof(Off)));
    CHECK(IWineGameControllerProvider_get_Vibration(Provider, &Stored) == S_OK && !memcmp(&Stored, &Stop, sizeof(Stop)));
    CHECK(!OpenEvents);
}

int
main(void)
{
    IWineGameControllerProvider *Provider;
    WineGameControllerType Type;
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(Pads); ++Index)
    {
        UINT Before = Failures;

        Current = &Pads[Index];
        CHECK(HidP_GetCollectionDescription(Current->Descriptor, Current->DescriptorLength, 0, &Current->Description) == 0);
        provider_create(Current->Path);
        CHECK(!Created == !Current->Listed);
        if (Created)
        {
            CHECK(IGameControllerProvider_QueryInterface(Created, &IID_IWineGameControllerProvider, (void **)&Provider) == S_OK);
            CHECK(IWineGameControllerProvider_get_Type(Provider, &Type) == S_OK && Type == Current->Type);
            if (Current->Type == WineGameControllerType_Gamepad)
                TestReading(Provider);
            if (Current->Type == WineGameControllerType_Gamepad && Current->Descriptor == PedalPad)
                TestRumble(Provider);
            IWineGameControllerProvider_Release(Provider);
            provider_remove(Current->Path);
            CHECK(!Created && !Device.base.ref);
        }
        if (Failures != Before)
            printf("  %u failures with %ls\n", Failures - Before, Current->Path);
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
