/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     XInput finds, reads and rumbles a gamepad connected over Bluetooth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WINE_NO_TRACE_MSGS
#define WINE_NO_DEBUG_MSGS
#include "dll/win32/xinput1_3/main.c"
#include "ddk/hidclass.h"
#include <stdio.h>

typedef ULONG POOL_TYPE;
#include <hidpddi.h>

static UINT Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

#define PAD_BASE \
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01
#define STICK(First, Second) \
    0x05, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x09, First, 0x09, Second, 0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, \
    0x75, 0x10, 0x95, 0x02, 0x81, 0x02, 0xC0
#define TRIGGER(Page, Usage) \
    0x05, Page, 0x09, Usage, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x0A, 0x95, 0x01, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03
#define HAT(Null) \
    0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x75, 0x04, 0x95, 0x01, 0x81, Null, 0x75, 0x04, 0x95, 0x01, 0x81, 0x03
#define BUTTONS(Count) \
    0x05, 0x09, 0x19, 0x01, 0x29, Count, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, Count, 0x81, 0x02, \
    0x75, 0x01, 0x95, 16 - Count, 0x81, 0x03
#define ONE_BUTTON(Page, Low, High) \
    0x05, Page, 0x0A, Low, High, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x07, 0x95, 0x01, 0x81, 0x03
#define EXTRA_REPORT(Page, Usage, Button) \
    0x05, Page, 0x09, Usage, 0xA1, 0x01, 0x85, 0x02, Button, 0xC0
#define RUMBLE \
    0x05, 0x0F, 0x09, 0x21, 0xA1, 0x02, 0x85, 0x03, 0x09, 0x97, 0x15, 0x00, 0x25, 0x01, 0x75, 0x04, 0x95, 0x01, 0x91, 0x02, \
    0x75, 0x04, 0x95, 0x01, 0x91, 0x03, 0x09, 0x70, 0x15, 0x00, 0x25, 0x64, 0x75, 0x08, 0x95, 0x04, 0x91, 0x02, \
    0x09, 0x50, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x01, 0x91, 0x02, 0x09, 0xA7, 0x91, 0x02, 0x09, 0x7C, 0x91, 0x02, 0xC0
#define BATTERY \
    0x05, 0x06, 0x09, 0x20, 0x85, 0x04, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02

static UCHAR PedalPad[] =
{
    PAD_BASE, STICK(0x30, 0x31), STICK(0x32, 0x35), TRIGGER(0x02, 0xC5), TRIGGER(0x02, 0xC4), HAT(0x42), BUTTONS(15),
    ONE_BUTTON(0x0C, 0x24, 0x02), EXTRA_REPORT(0x0C, 0x01, ONE_BUTTON(0x0C, 0x23, 0x02)), RUMBLE, BATTERY, 0xC0
};

static UCHAR AxisPad[] =
{
    PAD_BASE, STICK(0x30, 0x31), STICK(0x33, 0x34), TRIGGER(0x01, 0x32), TRIGGER(0x01, 0x35), HAT(0x42), BUTTONS(10),
    EXTRA_REPORT(0x01, 0x80, ONE_BUTTON(0x01, 0x85, 0x00)), 0xC0
};

/* Both triggers share one axis: XInput has another way to such a device */
static UCHAR SharedTriggerPad[] =
{
    PAD_BASE, STICK(0x30, 0x31), STICK(0x33, 0x34), TRIGGER(0x01, 0x32), HAT(0x42), BUTTONS(10), 0xC0
};

#define HID_INTERFACE L"#{4d1e55b2-f16f-11cf-88cb-001111000030}"
#define CLASSIC L"\\\\?\\hid#{00001124-0000-1000-8000-00805f9b34fb}_vid&0002045e_pid&02e0"
#define LOW_ENERGY L"\\\\?\\HID#{00001812-0000-1000-8000-00805F9B34FB}_Dev_VID&02045e_PID&0b13"

typedef struct _TEST_PAD
{
    PCWSTR Path;
    PUCHAR Descriptor;
    ULONG DescriptorLength;
    HIDP_DEVICE_DESC Description;
    PVOID ReadBuffer;
    OVERLAPPED *ReadOverlapped;
    BOOL Present;
} TEST_PAD;

static TEST_PAD Pads[] =
{
    { CLASSIC L"&IG_00#8&1&0&0000" HID_INTERFACE, PedalPad, sizeof(PedalPad) },
    { LOW_ENERGY L"&ig_00#9&1&0&0000" HID_INTERFACE, AxisPad, sizeof(AxisPad) },
    { CLASSIC L"&IG_00#8&3&0&0000" HID_INTERFACE, SharedTriggerPad, sizeof(SharedTriggerPad) },
    { CLASSIC L"#8&2&0&0000" HID_INTERFACE, PedalPad, sizeof(PedalPad) },
    { L"\\\\?\\hid#vid_045e&pid_028e&ig_00#7&1&0&0000" HID_INTERFACE, AxisPad, sizeof(AxisPad) }
};

static UCHAR Written[64];
static ULONG WrittenLength, Writes, ReadLength, OpenHandles, Opened, Searches;
static DWORD LastError, ReadError;

static TEST_PAD *PadOf(HANDLE Handle)
{
    TEST_PAD *Pad = Handle;

    CHECK(Pad >= Pads && Pad < Pads + ARRAY_SIZE(Pads));
    return Pad;
}

DWORD WINAPI GetLastError(void) { return LastError; }
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, PVOID *Context) { return TRUE; }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { ++Section->RecursionCount; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { CHECK(Section->RecursionCount-- >= 0); }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { }
BOOL WINAPI SetEvent(HANDLE Event) { return TRUE; }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR Name) { ++OpenHandles; return &OpenHandles; }
INT WINAPI MulDiv(INT Value, INT Factor, INT Divisor) { return Divisor ? (INT)(((LONGLONG)Value * Factor + Divisor / 2) / Divisor) : -1; }
LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Size) { wcsncpy(Target, Source, Size - 1); Target[Size - 1] = 0; return Target; }
BOOL WINAPI CancelIoEx(HANDLE File, LPOVERLAPPED Overlapped) { return FALSE; }

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    CHECK(OpenHandles != 0);
    --OpenHandles;
    return TRUE;
}

HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Parent, DWORD Flags)
{
    ++Searches;
    CHECK(Flags == (DIGCF_DEVICEINTERFACE | DIGCF_PRESENT));
    return IsEqualGUID(Class, &GUID_DEVINTERFACE_HID) ? (HDEVINFO)Pads : (HDEVINFO)&Searches;
}

BOOL WINAPI SetupDiEnumDeviceInterfaces(HDEVINFO Set, PSP_DEVINFO_DATA Device, const GUID *Class, DWORD Index, PSP_DEVICE_INTERFACE_DATA Interface)
{
    ULONG Pad;

    if (Set != (HDEVINFO)Pads)
        return FALSE;
    for (Pad = 0; Pad < ARRAY_SIZE(Pads); ++Pad)
    {
        if (Pads[Pad].Present && !Index--)
        {
            Interface->Reserved = (ULONG_PTR)&Pads[Pad];
            return TRUE;
        }
    }
    return FALSE;
}

BOOL WINAPI SetupDiGetDeviceInterfaceDetailW(HDEVINFO Set, PSP_DEVICE_INTERFACE_DATA Interface, PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail,
                                             DWORD Size, PDWORD Required, PSP_DEVINFO_DATA Device)
{
    wcscpy(Detail->DevicePath, ((TEST_PAD *)Interface->Reserved)->Path);
    return TRUE;
}

BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO Set) { return TRUE; }

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attributes, DWORD Creation, DWORD Flags, HANDLE Template)
{
    ULONG Pad;

    CHECK((Flags & FILE_FLAG_OVERLAPPED) != 0);
    for (Pad = 0; Pad < ARRAY_SIZE(Pads); ++Pad)
    {
        if (Pads[Pad].Present && !_wcsicmp(Name, Pads[Pad].Path))
        {
            ++OpenHandles;
            ++Opened;
            return &Pads[Pad];
        }
    }
    LastError = ERROR_FILE_NOT_FOUND;
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI ReadFile(HANDLE File, LPVOID Buffer, DWORD Length, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    TEST_PAD *Pad = PadOf(File);

    CHECK(Length == Pad->Description.CollectionDesc->InputLength);
    Pad->ReadBuffer = Buffer;
    Pad->ReadOverlapped = Overlapped;
    LastError = ERROR_IO_PENDING;
    return FALSE;
}

BOOL WINAPI WriteFile(HANDLE File, LPCVOID Buffer, DWORD Length, LPDWORD Done, LPOVERLAPPED Overlapped)
{
    TEST_PAD *Pad = PadOf(File);

    CHECK(Length == Pad->Description.CollectionDesc->OutputLength);
    CHECK(Overlapped != Pad->ReadOverlapped);
    CHECK(Overlapped->hEvent != NULL);
    memcpy(Written, Buffer, min(Length, sizeof(Written)));
    WrittenLength = Length;
    ++Writes;
    LastError = ERROR_IO_PENDING;
    return FALSE;
}

BOOL WINAPI GetOverlappedResult(HANDLE File, LPOVERLAPPED Overlapped, LPDWORD Length, BOOL Wait)
{
    TEST_PAD *Pad = PadOf(File);

    CHECK(Wait);
    if (Overlapped != Pad->ReadOverlapped)
    {
        *Length = WrittenLength;
        return TRUE;
    }
    *Length = ReadLength;
    LastError = ReadError;
    return !ReadError;
}

BOOLEAN NTAPI HidD_GetPreparsedData(HANDLE File, PHIDP_PREPARSED_DATA *Data) { *Data = PadOf(File)->Description.CollectionDesc->PreparsedData; return TRUE; }
BOOLEAN NTAPI HidD_FreePreparsedData(PHIDP_PREPARSED_DATA Data) { return TRUE; }
BOOLEAN NTAPI HidD_GetProductString(HANDLE File, PVOID Buffer, ULONG Length) { return FALSE; }
BOOLEAN NTAPI HidD_GetFeature(HANDLE File, PVOID Buffer, ULONG Length) { return FALSE; }
BOOLEAN NTAPI HidD_SetOutputReport(HANDLE File, PVOID Buffer, ULONG Length) { CHECK(!"rumble uses the interrupt channel"); return FALSE; }
BOOLEAN NTAPI HidD_GetAttributes(HANDLE File, PHIDD_ATTRIBUTES Attributes)
{
    Attributes->VendorID = 0x045E;
    Attributes->ProductID = 0x02E0;
    Attributes->VersionNumber = 0x0903;
    return PadOf(File) != NULL;
}

static VOID
Deliver(ULONG Index, const UCHAR *Report, ULONG Length)
{
    if (!controllers[Index].device)
    {
        CHECK(!"no controller");
        return;
    }
    CHECK(PadOf(controllers[Index].device)->ReadBuffer == controllers[Index].hid.input_report_buf);
    memcpy(controllers[Index].hid.input_report_buf, Report, Length);
    ReadLength = Length;
    PadOf(controllers[Index].device)->ReadBuffer = NULL;
    read_controller_state(&controllers[Index]);
}

static VOID
Expect(ULONG Index, UINT Line, WORD Buttons, BYTE Left, BYTE Right, SHORT LeftX, SHORT LeftY, SHORT RightX, SHORT RightY)
{
    XINPUT_STATE State = {0};
    DWORD Status = XInputGetStateEx(Index, &State);
    UINT Before = Failures;

    CHECK(Status == ERROR_SUCCESS);
    CHECK(State.Gamepad.wButtons == Buttons);
    CHECK(State.Gamepad.bLeftTrigger == Left);
    CHECK(State.Gamepad.bRightTrigger == Right);
    CHECK(State.Gamepad.sThumbLX == LeftX);
    CHECK(State.Gamepad.sThumbLY == LeftY);
    CHECK(State.Gamepad.sThumbRX == RightX);
    CHECK(State.Gamepad.sThumbRY == RightY);
    if (Failures != Before)
        printf("  from line %u: buttons %04x triggers %u %u sticks %d %d %d %d\n", Line, State.Gamepad.wButtons, State.Gamepad.bLeftTrigger,
               State.Gamepad.bRightTrigger, State.Gamepad.sThumbLX, State.Gamepad.sThumbLY, State.Gamepad.sThumbRX, State.Gamepad.sThumbRY);
}
#define EXPECT(Index, ...) Expect(Index, __LINE__, __VA_ARGS__)

static VOID
Rest(PUCHAR Report)
{
    static const UCHAR Centered[17] = { 1, 0x00, 0x80, 0x00, 0x80, 0x00, 0x80, 0x00, 0x80 };

    memcpy(Report, Centered, sizeof(Centered));
}

static VOID
TestPedalPad(VOID)
{
    static const WORD Expected[15] =
    {
        XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, 0, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, 0, XINPUT_GAMEPAD_LEFT_SHOULDER,
        XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_GUIDE,
        XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB
    };
    static const WORD Hat[16] =
    {
        0, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT,
        XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN,
        XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_UP
    };
    UCHAR Report[17], Extra[2] = { 2, 1 }, Battery[2] = { 4, 0x83 };
    XINPUT_STATE State = {0};
    DWORD Packet;
    ULONG Index;

    Rest(Report);
    Deliver(0, Report, sizeof(Report));
    EXPECT(0, 0, 0, 0, 0, -1, 0, -1);
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
    Packet = State.dwPacketNumber;
    Deliver(0, Report, sizeof(Report));
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS && State.dwPacketNumber == Packet);

    for (Index = 0; Index < 15; ++Index)
    {
        Rest(Report);
        Report[14 + Index / 8] = 1 << (Index % 8);
        Deliver(0, Report, sizeof(Report));
        EXPECT(0, Expected[Index], 0, 0, 0, -1, 0, -1);
    }
    for (Index = 0; Index < 16; ++Index)
    {
        Rest(Report);
        Report[13] = (UCHAR)Index;
        Deliver(0, Report, sizeof(Report));
        EXPECT(0, Hat[Index], 0, 0, 0, -1, 0, -1);
    }

    Rest(Report);
    Report[16] = 1;
    Report[14] = 0x01;
    Deliver(0, Report, sizeof(Report));
    EXPECT(0, XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_A, 0, 0, 0, -1, 0, -1);

    memset(Report + 1, 0, 8);
    memset(Report + 9, 0xFF, 4);
    Report[10] = Report[12] = 0x03;
    Report[14] = Report[16] = 0;
    Deliver(0, Report, sizeof(Report));
    EXPECT(0, 0, 255, 255, -32768, 32767, -32768, 32767);
    memset(Report + 1, 0xFF, 8);
    Report[9] = 0x00;
    Report[10] = 0x02;
    Report[11] = 0x04;
    Report[12] = 0x00;
    Report[13] = 3;
    Report[14] = 0x12;
    Deliver(0, Report, sizeof(Report));
    EXPECT(0, XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_Y, 128, 1, 32767, -32768, 32767, -32768);

    Deliver(0, Battery, sizeof(Battery));
    EXPECT(0, XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_Y, 128, 1, 32767, -32768, 32767, -32768);
    Deliver(0, Extra, sizeof(Extra));
    EXPECT(0, XINPUT_GAMEPAD_GUIDE | XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_Y, 128, 1, 32767, -32768, 32767, -32768);
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS && !(State.Gamepad.wButtons & XINPUT_GAMEPAD_GUIDE));
    Rest(Report);
    Deliver(0, Report, sizeof(Report));
    EXPECT(0, XINPUT_GAMEPAD_GUIDE, 0, 0, 0, -1, 0, -1);
    Extra[1] = 0;
    Deliver(0, Extra, sizeof(Extra));
    EXPECT(0, 0, 0, 0, 0, -1, 0, -1);
}

static VOID
TestAxisPad(VOID)
{
    static const WORD Expected[10] =
    {
        XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_LEFT_SHOULDER,
        XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB
    };
    UCHAR Report[17], Extra[2] = { 2, 1 };
    XINPUT_CAPABILITIES Caps = {0};
    XINPUT_VIBRATION Vibration = { 65535, 65535 };
    ULONG Index, Before = Writes;

    for (Index = 0; Index < 10; ++Index)
    {
        Rest(Report);
        Report[14 + Index / 8] = 1 << (Index % 8);
        Deliver(1, Report, 16);
        EXPECT(1, Expected[Index], 0, 0, 0, -1, 0, -1);
    }
    Rest(Report);
    Report[5] = 0xFF;
    Report[6] = 0xFF;
    Report[7] = 0;
    Report[8] = 0;
    Report[9] = 0xFF;
    Report[10] = 0x03;
    Deliver(1, Report, 16);
    Deliver(1, Extra, sizeof(Extra));
    EXPECT(1, XINPUT_GAMEPAD_GUIDE, 255, 0, 0, -1, 32767, 32767);
    CHECK(XInputGetCapabilities(1, 0, &Caps) == ERROR_SUCCESS);
    CHECK(Caps.Flags == XINPUT_CAPS_WIRELESS);
    CHECK(XInputSetState(1, &Vibration) == ERROR_SUCCESS);
    CHECK(Writes == Before);
}

static VOID
TestRumble(VOID)
{
    static const struct
    {
        WORD Left, Right;
        UCHAR Strong, Weak;
    } Cases[] = { { 65535, 0, 100, 0 }, { 0, 65535, 0, 100 }, { 32768, 6554, 50, 10 }, { 0, 0, 0, 0 } };
    XINPUT_CAPABILITIES_EX Extended = {0};
    XINPUT_CAPABILITIES Caps = {0};
    XINPUT_VIBRATION Vibration;
    ULONG Index;

    CHECK(XInputGetCapabilities(0, XINPUT_FLAG_GAMEPAD, &Caps) == ERROR_SUCCESS);
    CHECK(Caps.Type == XINPUT_DEVTYPE_GAMEPAD && Caps.SubType == XINPUT_DEVSUBTYPE_GAMEPAD);
    CHECK(Caps.Flags == (XINPUT_CAPS_FFB_SUPPORTED | XINPUT_CAPS_WIRELESS));
    CHECK(Caps.Gamepad.wButtons == 0xF3FF);
    CHECK(Caps.Gamepad.bLeftTrigger == 255 && Caps.Gamepad.bRightTrigger == 255);
    CHECK(Caps.Vibration.wLeftMotorSpeed && Caps.Vibration.wRightMotorSpeed);
    CHECK(XInputGetCapabilitiesEx(1, 0, 0, &Extended) == ERROR_SUCCESS);
    CHECK(Extended.VendorId == 0x045E && Extended.ProductId == 0x02E0 && Extended.VersionNumber == 0x0903);

    Writes = 0;
    for (Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        const UCHAR Report[9] = { 3, 3, 0, 0, Cases[Index].Strong, Cases[Index].Weak, 0xFF, 0, 0xFF };

        Vibration.wLeftMotorSpeed = Cases[Index].Left;
        Vibration.wRightMotorSpeed = Cases[Index].Right;
        CHECK(XInputSetState(0, &Vibration) == ERROR_SUCCESS);
        CHECK(Writes == Index + 1);
        CHECK(WrittenLength == sizeof(Report) && !memcmp(Written, Report, sizeof(Report)));
        CHECK(XInputSetState(0, &Vibration) == ERROR_SUCCESS);
        CHECK(Writes == Index + 1);
    }
}

int
main(void)
{
    UCHAR Report[17];
    XINPUT_STATE State;
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(Pads); ++Index)
    {
        CHECK(HidP_GetCollectionDescription(Pads[Index].Descriptor, Pads[Index].DescriptorLength, 0, &Pads[Index].Description) == 0);
        CHECK(Pads[Index].Description.CollectionDescLength == 1);
        CHECK(Pads[Index].Description.CollectionDesc->InputLength == (Pads[Index].Descriptor == PedalPad ? 17 : Pads[Index].Descriptor == AxisPad ? 16 : 14));
    }

    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    for (Index = 2; Index < ARRAY_SIZE(Pads); ++Index)
        Pads[Index].Present = TRUE;
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(OpenHandles == 0);
    CHECK(Opened == 1);

    Pads[0].Present = Pads[1].Present = TRUE;
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
    CHECK(XInputGetState(1, &State) == ERROR_SUCCESS);
    CHECK(XInputGetState(2, &State) == ERROR_DEVICE_NOT_CONNECTED);
    if (controllers[0].device && controllers[1].device)
    {
        TestPedalPad();
        TestAxisPad();
        TestRumble();

        ReadError = ERROR_DEVICE_NOT_CONNECTED;
        Pads[0].Present = FALSE;
        Rest(Report);
        Deliver(0, Report, sizeof(Report));
        CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(XInputGetState(1, &State) == ERROR_SUCCESS);
        Pads[1].Present = FALSE;
        Deliver(1, Report, 16);
        CHECK(XInputGetState(1, &State) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(OpenHandles == 0);
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
