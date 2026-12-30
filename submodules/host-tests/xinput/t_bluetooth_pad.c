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
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

typedef ULONG POOL_TYPE;
#include <hidpddi.h>
#include "pad_descriptors.h"

#ifndef STATUS_CANCELLED
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#endif

static UINT Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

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

static UCHAR Written[64], Motors[2];
static ULONG WrittenLength, Writes, OutputReports, ReadLength, OpenHandles, Opened, HidSearches, Waits;
static BOOL HoldWrites, FailWrites, FailOutputReports, NoNotification;
static OVERLAPPED *PendingWrite, *CancelledWrite;
static DWORD LastError, ReadError;
static ULONGLONG Ticks;

/* The step of finding a gamepad that fails until it is cleared, and the time that passes while the update thread waits */
static enum { FailNone, FailOpen, FailDescriptor, FailRead, FailSearch, FailDetail } Failing;
static DWORD FailError;
static ULONG PassTicks;

typedef struct _TEST_EVENT
{
    BOOL Used, Manual, Signaled;
} TEST_EVENT;

static TEST_EVENT Events[32];
static jmp_buf ThreadIdle;
static ULONG WaitCalls;

/* What other threads do when the update thread starts to wait, or after it woke up but before it takes the lock */
static VOID (*WhileWaiting)(VOID), (*AfterWait)(VOID);

/* A read that is completing can no longer be cancelled, but still writes to its request */
static OVERLAPPED *CompletingRead;

static BOOL IsEvent(HANDLE Handle) { return (TEST_EVENT *)Handle >= Events && (TEST_EVENT *)Handle < Events + ARRAY_SIZE(Events); }

static HANDLE NewEvent(BOOL Manual, BOOL State)
{
    ULONG Index;

    for (Index = 0; Events[Index].Used; ++Index);
    Events[Index].Used = TRUE;
    Events[Index].Manual = Manual;
    Events[Index].Signaled = State;
    ++OpenHandles;
    return &Events[Index];
}

/* Runs the update thread until it has nothing left to do */
static VOID Pump(VOID)
{
    WaitCalls = 0;
    if (!setjmp(ThreadIdle))
        hid_update_thread_proc(NULL);
}

static VOID CompleteWrite(VOID)
{
    if (!FailWrites)
        memcpy(Motors, &Written[4], sizeof(Motors));
    PendingWrite->Internal = FailWrites ? WAIT_TIMEOUT : 0;
    SetEvent(PendingWrite->hEvent);
    PendingWrite = NULL;
}

static VOID CompleteRead(OVERLAPPED *Read, NTSTATUS Status)
{
    Read->Internal = Status;
    SetEvent(Read->hEvent);
}

static VOID Run(VOID (**Hook)(VOID))
{
    VOID (*Function)(VOID) = *Hook;

    *Hook = NULL;
    if (Function)
        Function();
}

static TEST_PAD *PadOf(HANDLE Handle)
{
    TEST_PAD *Pad = Handle;

    CHECK(Pad >= Pads && Pad < Pads + ARRAY_SIZE(Pads));
    return Pad;
}

DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
ULONGLONG WINAPI GetTickCount64(VOID) { return Ticks; }

static BOOL Fail(ULONG Step)
{
    if (Failing != Step)
        return FALSE;
    LastError = FailError;
    return TRUE;
}
BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Function, PVOID Parameter, PVOID *Context)
{
    static BOOL Started;

    if (Started)
        return TRUE;
    Started = TRUE;
    return Function(Once, Parameter, Context);
}
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { ++Section->RecursionCount; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { CHECK(--Section->RecursionCount >= 0); }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock) { }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock) { }
BOOL WINAPI SetEvent(HANDLE Event) { CHECK(IsEvent(Event)); ((TEST_EVENT *)Event)->Signaled = TRUE; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE Event) { CHECK(IsEvent(Event)); ((TEST_EVENT *)Event)->Signaled = FALSE; return TRUE; }
HANDLE WINAPI CreateEventA(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCSTR Name) { return NewEvent(Manual, State); }
HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL State, LPCWSTR Name) { return NewEvent(Manual, State); }
INT WINAPI MulDiv(INT Value, INT Factor, INT Divisor) { return Divisor ? (INT)(((LONGLONG)Value * Factor + Divisor / 2) / Divisor) : -1; }
LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Size) { wcsncpy(Target, Source, Size - 1); Target[Size - 1] = 0; return Target; }
BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module) { return TRUE; }
HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Attributes, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, LPVOID Parameter, DWORD Flags, LPDWORD Id) { ++OpenHandles; return &ThreadIdle; }
HANDLE WINAPI GetCurrentThread(VOID) { return NULL; }
HRESULT WINAPI SetThreadDescription(HANDLE Thread, PCWSTR Name) { return S_OK; }
ATOM WINAPI RegisterClassExW(const WNDCLASSEXW *Class) { return 1; }
HWND WINAPI CreateWindowExW(DWORD ExStyle, LPCWSTR Class, LPCWSTR Name, DWORD Style, INT X, INT Y, INT Width, INT Height, HWND Parent, HMENU Menu, HINSTANCE Instance, LPVOID Parameter) { return (HWND)&ThreadIdle; }
HDEVNOTIFY WINAPI RegisterDeviceNotificationW(HANDLE Recipient, LPVOID Filter, DWORD Flags) { return NoNotification ? NULL : (HDEVNOTIFY)&ThreadIdle; }
LRESULT WINAPI DefWindowProcW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam) { return 0; }

DWORD WINAPI MsgWaitForMultipleObjectsEx(DWORD Count, const HANDLE *Handles, DWORD Milliseconds, DWORD Mask, DWORD Flags)
{
    DWORD Index;

    CHECK(xinput_cs.RecursionCount == 0);
    if (PassTicks)
    {
        Ticks += PassTicks;
        PassTicks = 0;
        Failing = FailNone;
    }
    Run(&WhileWaiting);
    for (Index = 0; Index < Count; ++Index)
        CHECK(IsEvent(Handles[Index]) && ((TEST_EVENT *)Handles[Index])->Used);
    if (++WaitCalls > 100)
    {
        CHECK(!"the update thread never rests");
        longjmp(ThreadIdle, 1);
    }
    for (Index = 0; Index < Count; ++Index)
    {
        TEST_EVENT *Event = Handles[Index];

        if (Event->Signaled)
        {
            Event->Signaled = Event->Manual;
            Run(&AfterWait);
            return WAIT_OBJECT_0 + Index;
        }
    }
    longjmp(ThreadIdle, 1);
}

DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Milliseconds)
{
    TEST_EVENT *Event = Handle;

    CHECK(IsEvent(Event));
    if (CompletingRead && CompletingRead->hEvent == Handle)
    {
        CompleteRead(CompletingRead, 0);
        CompletingRead = NULL;
    }
    CHECK(xinput_cs.RecursionCount == 0 || Event->Signaled);
    if (!Event->Signaled)
        Pump();
    if (Event->Signaled)
        return WAIT_OBJECT_0;
    CHECK(Milliseconds != INFINITE);
    ++Waits;
    return WAIT_TIMEOUT;
}

BOOL WINAPI CancelIoEx(HANDLE File, LPOVERLAPPED Overlapped)
{
    if (Overlapped && Overlapped == PadOf(File)->ReadOverlapped)
    {
        if (Overlapped == CompletingRead || Overlapped->Internal != STATUS_PENDING)
            return FALSE;
        CompleteRead(Overlapped, STATUS_CANCELLED);
        return TRUE;
    }
    if (!Overlapped || Overlapped != PendingWrite)
        return FALSE;
    CancelledWrite = Overlapped;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    if (IsEvent(Handle))
    {
        CHECK(((TEST_EVENT *)Handle)->Used);
        ((TEST_EVENT *)Handle)->Used = FALSE;
    }
    CHECK(OpenHandles != 0);
    --OpenHandles;
    return TRUE;
}

HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Parent, DWORD Flags)
{
    if (IsEqualGUID(Class, &GUID_DEVINTERFACE_HID))
        ++HidSearches;
    CHECK(Flags == (DIGCF_DEVICEINTERFACE | DIGCF_PRESENT));
    if (Fail(FailSearch))
        return INVALID_HANDLE_VALUE;
    return IsEqualGUID(Class, &GUID_DEVINTERFACE_HID) ? (HDEVINFO)Pads : (HDEVINFO)&HidSearches;
}

BOOL WINAPI SetupDiEnumDeviceInterfaces(HDEVINFO Set, PSP_DEVINFO_DATA Device, const GUID *Class, DWORD Index, PSP_DEVICE_INTERFACE_DATA Interface)
{
    ULONG Pad;

    LastError = Set == INVALID_HANDLE_VALUE ? ERROR_INVALID_HANDLE : ERROR_NO_MORE_ITEMS;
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
    if (Fail(FailDetail))
        return FALSE;
    wcscpy(Detail->DevicePath, ((TEST_PAD *)Interface->Reserved)->Path);
    return TRUE;
}

BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO Set) { return TRUE; }

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attributes, DWORD Creation, DWORD Flags, HANDLE Template)
{
    ULONG Pad;

    CHECK((Flags & FILE_FLAG_OVERLAPPED) != 0);
    if (Fail(FailOpen))
        return INVALID_HANDLE_VALUE;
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
    if (Fail(FailRead))
        return FALSE;
    ResetEvent(Overlapped->hEvent);
    Overlapped->Internal = STATUS_PENDING;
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
    CHECK(!PendingWrite);
    ResetEvent(Overlapped->hEvent);
    Overlapped->Internal = STATUS_PENDING;
    PendingWrite = Overlapped;
    if (!HoldWrites)
        CompleteWrite();
    LastError = ERROR_IO_PENDING;
    return FALSE;
}

BOOL WINAPI GetOverlappedResult(HANDLE File, LPOVERLAPPED Overlapped, LPDWORD Length, BOOL Wait)
{
    TEST_PAD *Pad = PadOf(File);

    if (Overlapped != Pad->ReadOverlapped)
    {
        /* Waiting here would keep every other controller waiting too */
        CHECK(!Wait);
        *Length = WrittenLength;
        LastError = Overlapped->Internal == STATUS_PENDING ? ERROR_IO_INCOMPLETE : ERROR_GEN_FAILURE;
        return !Overlapped->Internal;
    }
    CHECK(Wait);
    CHECK(Overlapped->Internal != STATUS_PENDING);
    *Length = ReadLength;
    LastError = Overlapped->Internal == STATUS_CANCELLED ? ERROR_OPERATION_ABORTED : ReadError;
    return !LastError;
}

BOOLEAN NTAPI HidD_GetPreparsedData(HANDLE File, PHIDP_PREPARSED_DATA *Data)
{
    *Data = NULL;
    if (Fail(FailDescriptor))
        return FALSE;
    *Data = PadOf(File)->Description.CollectionDesc->PreparsedData;
    return TRUE;
}
BOOLEAN NTAPI HidD_FreePreparsedData(PHIDP_PREPARSED_DATA Data) { return TRUE; }
BOOLEAN NTAPI HidD_GetProductString(HANDLE File, PVOID Buffer, ULONG Length) { return FALSE; }
BOOLEAN NTAPI HidD_GetFeature(HANDLE File, PVOID Buffer, ULONG Length) { return FALSE; }
BOOLEAN NTAPI HidD_SetOutputReport(HANDLE File, PVOID Buffer, ULONG Length) { ++OutputReports; return !FailOutputReports; }
BOOLEAN NTAPI HidD_GetAttributes(HANDLE File, PHIDD_ATTRIBUTES Attributes)
{
    Attributes->VendorID = 0x045E;
    Attributes->ProductID = 0x02E0;
    Attributes->VersionNumber = 0x0903;
    return PadOf(File) != NULL;
}

static VOID
Notify(WPARAM Event, ULONG Pad)
{
    union
    {
        DEV_BROADCAST_DEVICEINTERFACE_W Interface;
        WCHAR Space[MAX_PATH];
    } Message = {{ sizeof(Message), DBT_DEVTYP_DEVICEINTERFACE }};

    Pads[Pad].Present = Event == DBT_DEVICEARRIVAL;
    Message.Interface.dbcc_classguid = GUID_DEVINTERFACE_HID;
    wcscpy(Message.Interface.dbcc_name, Pads[Pad].Path);
    xinput_devnotify_wndproc(NULL, WM_DEVICECHANGE, Event, (LPARAM)&Message);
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
    controllers[Index].hid.read_ovl.Internal = 0;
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
        Pump();
        CHECK(Writes == Index + 1);
        CHECK(WrittenLength == sizeof(Report) && !memcmp(Written, Report, sizeof(Report)));
        CHECK(XInputSetState(0, &Vibration) == ERROR_SUCCESS);
        Pump();
        CHECK(Writes == Index + 1);
    }
}

static BOOL
Sent(UCHAR Strong, UCHAR Weak)
{
    return Written[4] == Strong && Written[5] == Weak;
}

static VOID
TestLostStop(VOID)
{
    XINPUT_VIBRATION Full = { 65535, 65535 }, Stop = {0};
    struct xinput_controller Usb = {{0}}, Empty;

    CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
    Pump();
    CHECK(Sent(100, 100));
    Writes = 0;
    FailWrites = TRUE;
    CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
    CHECK(Writes == 1);
    FailWrites = FALSE;
    memset(Written, 0xCC, sizeof(Written));
    CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
    CHECK(Writes == 2 && Sent(0, 0));
    CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
    CHECK(Writes == 2);

    Usb.enabled = TRUE;
    Usb.caps.Flags = XINPUT_CAPS_FFB_SUPPORTED;
    Usb.hid.caps = (HIDP_CAPS){ .OutputReportByteLength = sizeof(Written) };
    Usb.hid.preparsed = Pads[0].Description.CollectionDesc->PreparsedData;
    Usb.hid.output_report_buf = calloc(1, sizeof(Written));
    CHECK(HID_set_state(&Usb, &Full) == ERROR_SUCCESS);
    FailOutputReports = TRUE;
    CHECK(HID_set_state(&Usb, &Stop) == ERROR_SUCCESS);
    FailOutputReports = FALSE;
    CHECK(OutputReports == 2);
    CHECK(HID_set_state(&Usb, &Stop) == ERROR_SUCCESS);
    CHECK(OutputReports == 3);
    CHECK(HID_set_state(&Usb, &Stop) == ERROR_SUCCESS);
    CHECK(OutputReports == 3);

    CHECK(HID_set_state(&Usb, &Full) == ERROR_SUCCESS);

    /* A USB gamepad in an empty slot, with the events of that slot */
    Empty = controllers[2];
    controllers[2].device = &Pads[2];
    controllers[2].enabled = TRUE;
    controllers[2].vibration = Full;
    controllers[2].caps = Usb.caps;
    controllers[2].hid = Usb.hid;
    FailOutputReports = TRUE;
    XInputEnable(FALSE);
    FailOutputReports = FALSE;
    CHECK(OutputReports == 5);
    XInputEnable(FALSE);
    CHECK(OutputReports == 6);
    XInputEnable(FALSE);
    CHECK(OutputReports == 6);
    controllers[2] = Empty;
    XInputEnable(TRUE);
    Pump();
    free(Usb.hid.output_report_buf);
}

static VOID
TestSlowWrite(VOID)
{
    XINPUT_VIBRATION Full = { 65535, 65535 }, Half = { 32768, 32768 }, Weak = { 0, 65535 }, Stop = {0};

    Writes = Waits = 0;
    HoldWrites = TRUE;
    CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
    Pump();
    CHECK(Writes == 1 && !Waits);
    CHECK(XInputSetState(0, &Half) == ERROR_SUCCESS);
    CHECK(XInputSetState(0, &Weak) == ERROR_SUCCESS);
    Pump();
    CHECK(Writes == 1 && !Waits);
    if (PendingWrite)
        CompleteWrite();
    Pump();
    CHECK(Writes == 2 && Sent(0, 100));
    CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
    CHECK(Writes == 2 && Waits == 1);
    if (PendingWrite)
        CompleteWrite();
    HoldWrites = FALSE;
    Pump();
    CHECK(Writes == 3 && Sent(0, 0));
}

/* A stop is repeated before the update thread knows how the first one ended */
static VOID
TestRepeatedStop(VOID)
{
    XINPUT_VIBRATION Full = { 65535, 65535 }, Stop = {0};
    ULONG Failed;

    for (Failed = 0; Failed < 2; ++Failed)
    {
        CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
        Pump();
        Writes = 0;
        HoldWrites = TRUE;
        CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
        CHECK(Writes == 1 && PendingWrite);
        HoldWrites = FALSE;
        FailWrites = Failed;
        if (PendingWrite)
            CompleteWrite();
        FailWrites = FALSE;
        memset(Written, 0xCC, sizeof(Written));
        CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
        Pump();
        CHECK(Writes == 1 + Failed);
        CHECK(!Failed || Sent(0, 0));
        CHECK(!Motors[0] && !Motors[1]);
        CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
        CHECK(Writes == 1 + Failed);

        /* The other order: the update thread collects the first write after the second request */
        CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
        Pump();
        Writes = 0;
        HoldWrites = TRUE;
        CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
        CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
        CHECK(Writes == 1 && PendingWrite);
        HoldWrites = FALSE;
        FailWrites = Failed;
        if (PendingWrite)
            CompleteWrite();
        FailWrites = FALSE;
        Pump();
        CHECK(Writes == 1 + Failed && Sent(0, 0));
        CHECK(!Motors[0] && !Motors[1]);
    }
}

/* XInputEnable(FALSE) must be able to repeat its stop as well */
static VOID
TestRepeatedDisable(VOID)
{
    XINPUT_VIBRATION Full = { 65535, 65535 }, Stop = {0};
    ULONG Order;

    for (Order = 0; Order < 2; ++Order)
    {
        CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
        Pump();
        Writes = 0;
        HoldWrites = Order;
        FailWrites = TRUE;
        XInputEnable(FALSE);
        CHECK(Writes == 1);
        HoldWrites = FALSE;
        if (PendingWrite)
            CompleteWrite();
        FailWrites = FALSE;
        memset(Written, 0xCC, sizeof(Written));
        XInputEnable(FALSE);
        CHECK(Writes == 2 && Sent(0, 0));
        XInputEnable(FALSE);
        CHECK(Writes == 2);
        XInputEnable(TRUE);
        Pump();
        CHECK(Writes == 3 && Sent(100, 100));
        CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
    }
}

static VOID
TestEnable(VOID)
{
    XINPUT_VIBRATION Full = { 65535, 65535 }, Weak = { 0, 65535 }, Stop = {0};

    CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
    Pump();
    XInputEnable(FALSE);
    CHECK(Sent(0, 0));
    Writes = 0;
    CHECK(XInputSetState(0, &Weak) == ERROR_SUCCESS);
    Pump();
    CHECK(Writes == 0);
    XInputEnable(TRUE);
    Pump();
    CHECK(Writes == 1 && Sent(0, 100));
    CHECK(XInputSetState(0, &Stop) == ERROR_SUCCESS);
    CHECK(Sent(0, 0));
}

static VOID
TestPolling(VOID)
{
    XINPUT_STATE State;
    ULONG Index, Before = Opened;

    HidSearches = 0;
    for (Index = 0; Index < 100; ++Index)
        CHECK(XInputGetState(3, &State) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(HidSearches == 0);
    CHECK(Opened == Before);
}

/* A gamepad that could not be opened once is found without another arrival */
static VOID
TestFailedOpen(VOID)
{
    static const struct { ULONG Step; DWORD Error; } Steps[] =
    {
        { FailDescriptor, ERROR_NOT_ENOUGH_MEMORY },
        { FailOpen, ERROR_SHARING_VIOLATION },
        { FailOpen, ERROR_NOT_ENOUGH_MEMORY },
        { FailRead, ERROR_NOT_ENOUGH_MEMORY },
        { FailSearch, ERROR_NOT_ENOUGH_MEMORY },
        { FailDetail, ERROR_NOT_ENOUGH_MEMORY }
    };
    XINPUT_STATE State;
    ULONG Index, Poll, Handles = OpenHandles;

    for (Index = 0; Index < ARRAY_SIZE(Steps); ++Index)
    {
        Failing = Steps[Index].Step;
        FailError = Steps[Index].Error;
        if (Failing == FailSearch || Failing == FailDetail)
            Pads[0].Present = TRUE;
        else
            Notify(DBT_DEVICEARRIVAL, 0);
        CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(OpenHandles == Handles);
        Failing = FailNone;
        HidSearches = 0;
        for (Poll = 0; Poll < 100; ++Poll)
            CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(HidSearches == 0);
        Pump();
        CHECK(HidSearches == 1);
        CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
        Pump();
        CHECK(HidSearches == 1);
        Notify(DBT_DEVICEREMOVECOMPLETE, 0);
        CHECK(OpenHandles == Handles);
    }
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
}

/* The reports of one gamepad keep the update thread awake, but don't hold back the search for another one */
static VOID
TestFailedOpenWithTraffic(VOID)
{
    XINPUT_STATE State;

    Notify(DBT_DEVICEREMOVECOMPLETE, 0);
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    Failing = FailDescriptor;
    FailError = ERROR_NOT_ENOUGH_MEMORY;
    Notify(DBT_DEVICEARRIVAL, 0);

    /* The update thread searches twice when it starts */
    HidSearches = 0;
    PassTicks = 1000;
    ReadLength = 16;
    CompleteRead(&controllers[1].hid.read_ovl, 0);
    Pump();
    CHECK(HidSearches == 2);
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);

    Failing = FailDescriptor;
    HidSearches = 0;
    PassTicks = 2000;
    CompleteRead(&controllers[1].hid.read_ovl, 0);
    Pump();
    CHECK(HidSearches == 3);
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
    CHECK(XInputGetState(1, &State) == ERROR_SUCCESS);
}

/* The system still writes to the request of a removed gamepad until the request is done */
static VOID
TestRemovalDuringWrite(ULONG Handles)
{
    XINPUT_VIBRATION Full = { 65535, 65535 };
    XINPUT_STATE State;

    HoldWrites = TRUE;
    CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
    Pump();
    Notify(DBT_DEVICEREMOVECOMPLETE, 0);
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(CancelledWrite && CancelledWrite == PendingWrite);
    CHECK(OpenHandles == Handles + 2);
    if (PendingWrite)
        CompleteWrite();
    HoldWrites = FALSE;
    /* The update thread may still wait for the write */
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(OpenHandles == Handles + 2);
    Pump();
    CHECK(OpenHandles == Handles + 1);
}

static VOID
RemoveDuringWait(VOID)
{
    XINPUT_STATE State;

    CHECK(PendingWrite != NULL);
    Failing = FailRead;
    FailError = ERROR_DEVICE_NOT_CONNECTED;
    Pads[0].Present = FALSE;
    XInputEnable(TRUE);
    CHECK(!controllers[0].device);
    if (PendingWrite)
        CompleteWrite();
    Failing = FailNone;
    CHECK(XInputGetState(3, &State) == ERROR_DEVICE_NOT_CONNECTED);
}

/* The update thread waits for a write while another thread closes the gamepad */
static VOID
TestRemovalDuringWait(VOID)
{
    XINPUT_VIBRATION Full = { 65535, 65535 };
    ULONG Handles = OpenHandles;

    Notify(DBT_DEVICEARRIVAL, 0);
    CHECK(XInputSetState(0, &Full) == ERROR_SUCCESS);
    Pump();
    HoldWrites = TRUE;
    WhileWaiting = RemoveDuringWait;
    XInputEnable(FALSE);
    CHECK(!WhileWaiting);
    HoldWrites = FALSE;
    Pump();
    CHECK(OpenHandles == Handles);
}

static VOID
RestartRead(VOID)
{
    EnterCriticalSection(&xinput_cs);
    controller_disable(&controllers[0]);
    CHECK(controller_enable(&controllers[0]));
    LeaveCriticalSection(&xinput_cs);
}

/* The update thread must not wait for a read inside the lock, nor lose one */
static VOID
TestReads(VOID)
{
    OVERLAPPED *Read = &controllers[0].hid.read_ovl;
    XINPUT_STATE State;

    Notify(DBT_DEVICEARRIVAL, 0);
    ReadLength = 17;
    CompleteRead(Read, 0);
    AfterWait = RestartRead;
    Pump();
    CHECK(!AfterWait);
    CHECK(Read->Internal == STATUS_PENDING);

    /* The system cancels a read when the thread that started it ends */
    CompleteRead(Read, STATUS_CANCELLED);
    Pump();
    CHECK(Read->Internal == STATUS_PENDING);
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);

    /* The buffer must stay until the read is done */
    CompletingRead = Read;
    EnterCriticalSection(&xinput_cs);
    controller_disable(&controllers[0]);
    LeaveCriticalSection(&xinput_cs);
    CHECK(!CompletingRead);
    CompletingRead = NULL;
    Notify(DBT_DEVICEREMOVECOMPLETE, 0);
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
}

int
main(void)
{
    UCHAR Report[17];
    XINPUT_STATE State;
    ULONG Index, Handles;

    setvbuf(stdout, NULL, _IONBF, 0);
    for (Index = 0; Index < ARRAY_SIZE(Pads); ++Index)
    {
        CHECK(HidP_GetCollectionDescription(Pads[Index].Descriptor, Pads[Index].DescriptorLength, 0, &Pads[Index].Description) == 0);
        CHECK(Pads[Index].Description.CollectionDescLength == 1);
        CHECK(Pads[Index].Description.CollectionDesc->InputLength == (Pads[Index].Descriptor == PedalPad ? 17 : Pads[Index].Descriptor == AxisPad ? 16 : 14));
    }

    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    Handles = OpenHandles;
    for (Index = 2; Index < ARRAY_SIZE(Pads); ++Index)
        Notify(DBT_DEVICEARRIVAL, Index);
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    CHECK(OpenHandles == Handles);

    /* Unsupported gamepads are not opened again */
    HidSearches = 0;
    Index = Opened;
    Pump();
    CHECK(HidSearches == 0 && Opened == Index);
    TestFailedOpen();

    Notify(DBT_DEVICEARRIVAL, 0);
    Notify(DBT_DEVICEARRIVAL, 1);
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
    CHECK(XInputGetState(1, &State) == ERROR_SUCCESS);
    CHECK(XInputGetState(2, &State) == ERROR_DEVICE_NOT_CONNECTED);
    if (controllers[0].device && controllers[1].device)
    {
        TestPedalPad();
        TestAxisPad();
        TestRumble();
        TestLostStop();
        TestEnable();
        TestPolling();
        TestFailedOpenWithTraffic();
        TestSlowWrite();
        TestRepeatedStop();
        TestRepeatedDisable();

        ReadError = ERROR_DEVICE_NOT_CONNECTED;
        Pads[0].Present = FALSE;
        Rest(Report);
        Deliver(0, Report, sizeof(Report));
        CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(XInputGetState(1, &State) == ERROR_SUCCESS);
        CHECK(OpenHandles == Handles + 1);
        ReadError = 0;
        Failing = FailOpen;
        FailError = ERROR_SHARING_VIOLATION;
        Notify(DBT_DEVICEARRIVAL, 0);
        CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
        Failing = FailNone;
        Pump();
        CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
        TestRemovalDuringWrite(Handles);
        ReadError = ERROR_DEVICE_NOT_CONNECTED;
        Pads[1].Present = FALSE;
        Deliver(1, Report, 16);
        CHECK(XInputGetState(1, &State) == ERROR_DEVICE_NOT_CONNECTED);
        CHECK(OpenHandles == Handles);
    }
    ReadError = 0;
    TestRemovalDuringWait();
    TestReads();
    xinput_devnotify_wndproc(NULL, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);

    /* Without notifications the update thread keeps searching */
    NoNotification = TRUE;
    Pump();
    Pads[0].Present = TRUE;
    CHECK(XInputGetState(0, &State) == ERROR_DEVICE_NOT_CONNECTED);
    Pump();
    CHECK(XInputGetState(0, &State) == ERROR_SUCCESS);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
