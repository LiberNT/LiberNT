/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a short packet ends only its own read when more reads are queued on the pipe
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "winusb_test.h"
#include <newdev.h>

DEFINE_GUID(GUID_WINUSB_TABLET, 0x5d4a3d8e, 0x91f2, 0x4c6b, 0x8e, 0x1a, 0x7b, 0x2c, 0x3d, 0x4e, 0x5f, 0x62);

#define TABLET_HARDWARE_ID L"USB\\VID_0627&PID_0001"
#define TABLET_IN 0x81
#define TABLET_PACKET 8
#define TABLET_REPORT 6
#define HID_SET_IDLE 0x0A

typedef struct _QUEUED_READ
{
    OVERLAPPED Overlapped;
    UCHAR Buffer[256];
} QUEUED_READ, *PQUEUED_READ;

static BOOL InstallTabletDriver(VOID)
{
    WCHAR Inf[MAX_PATH];
    PWSTR Name;
    BOOL Reboot = FALSE;

    if (!GetModuleFileNameW(NULL, Inf, ARRAYSIZE(Inf)) || !(Name = wcsrchr(Inf, L'\\')))
        return FALSE;
    lstrcpynW(Name + 1, L"winusb_tablet.inf", (int)(ARRAYSIZE(Inf) - (Name + 1 - Inf)));
    if (GetFileAttributesW(Inf) == INVALID_FILE_ATTRIBUTES)
        return FALSE;
    return UpdateDriverForPlugAndPlayDevicesW(NULL, TABLET_HARDWARE_ID, Inf, INSTALLFLAG_FORCE, &Reboot);
}

static BOOL SetIdle(WINUSB_INTERFACE_HANDLE Interface, UCHAR Duration)
{
    WINUSB_SETUP_PACKET Setup;
    ULONG Transferred = 0;

    Setup.RequestType = 0x21;
    Setup.Request = HID_SET_IDLE;
    Setup.Value = (USHORT)(Duration << 8);
    Setup.Index = 0;
    Setup.Length = 0;
    return WinUsb_ControlTransfer(Interface, Setup, NULL, 0, &Transferred, NULL);
}

static BOOL PostRead(PTEST_DEVICE Device, PQUEUED_READ Read, ULONG Length)
{
    ZeroMemory(&Read->Overlapped, sizeof(Read->Overlapped));
    Read->Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    memset(Read->Buffer, 0xCC, sizeof(Read->Buffer));
    SetLastError(0xdeadbeef);
    if (WinUsb_ReadPipe(Device->Interface, TABLET_IN, Read->Buffer, Length, NULL, &Read->Overlapped))
        return FALSE;
    return GetLastError() == ERROR_IO_PENDING;
}

static DWORD FinishRead(PTEST_DEVICE Device, PQUEUED_READ Read, PULONG Transferred)
{
    DWORD Error;

    *Transferred = 0;
    if (WaitForSingleObject(Read->Overlapped.hEvent, 10000) != WAIT_OBJECT_0)
    {
        CancelIoEx(Device->File, &Read->Overlapped);
        WaitForSingleObject(Read->Overlapped.hEvent, INFINITE);
        WinUsb_GetOverlappedResult(Device->Interface, &Read->Overlapped, Transferred, FALSE);
        CloseHandle(Read->Overlapped.hEvent);
        return TEST_TIMEOUT_ERROR;
    }
    Error = WinUsb_GetOverlappedResult(Device->Interface, &Read->Overlapped, Transferred, FALSE) ? ERROR_SUCCESS
                                                                                                 : GetLastError();
    CloseHandle(Read->Overlapped.hEvent);
    return Error;
}

static VOID TestQueuedReads(PTEST_DEVICE Device, ULONG Length)
{
    QUEUED_READ First, Second;
    ULONG FirstLength, SecondLength;
    DWORD FirstError, SecondError;
    BOOL FirstPosted, SecondPosted;

    ok(SetIdle(Device->Interface, 0), "SET_IDLE(0) failed: %lu\n", GetLastError());
    FirstPosted = PostRead(Device, &First, Length);
    ok(FirstPosted, "First read of %lu did not pend: %lu\n", Length, GetLastError());
    SecondPosted = PostRead(Device, &Second, Length);
    ok(SecondPosted, "Second read of %lu did not pend: %lu\n", Length, GetLastError());
    if (!FirstPosted || !SecondPosted)
    {
        SetIdle(Device->Interface, 1);
        if (FirstPosted)
            FinishRead(Device, &First, &FirstLength);
        else
            CloseHandle(First.Overlapped.hEvent);
        if (SecondPosted)
            FinishRead(Device, &Second, &SecondLength);
        else
            CloseHandle(Second.Overlapped.hEvent);
        SetIdle(Device->Interface, 0);
        return;
    }
    ok(WaitForSingleObject(First.Overlapped.hEvent, 0) == WAIT_TIMEOUT, "First read of %lu ended before any report\n",
       Length);
    ok(WaitForSingleObject(Second.Overlapped.hEvent, 0) == WAIT_TIMEOUT, "Second read of %lu ended before any report\n",
       Length);

    ok(SetIdle(Device->Interface, 1), "SET_IDLE(1) failed: %lu\n", GetLastError());
    FirstError = FinishRead(Device, &First, &FirstLength);
    SecondError = FinishRead(Device, &Second, &SecondLength);
    ok(SetIdle(Device->Interface, 0), "SET_IDLE(0) failed: %lu\n", GetLastError());

    ok(FirstError == ERROR_SUCCESS && FirstLength == TABLET_REPORT, "First read of %lu: error %lu, %lu bytes\n",
       Length, FirstError, FirstLength);
    ok(First.Buffer[TABLET_REPORT] == 0xCC, "First read of %lu wrote past the report\n", Length);
    ok(SecondError == ERROR_SUCCESS && SecondLength == TABLET_REPORT, "Second read of %lu: error %lu, %lu bytes\n",
       Length, SecondError, SecondLength);
    ok(Second.Buffer[TABLET_REPORT] == 0xCC, "Second read of %lu wrote past the report\n", Length);
}

static VOID RunQueuedReads(ULONG Length)
{
    TEST_DEVICE Device;
    UCHAR RawIo = TRUE;

    if (!OpenTestDevice(&GUID_WINUSB_TABLET, &Device))
    {
        if (!InstallTabletDriver() || !OpenTestDevice(&GUID_WINUSB_TABLET, &Device))
        {
            skip("No usb-tablet bound to WinUSB: %lu\n", GetLastError());
            return;
        }
    }

    ok(WinUsb_SetPipePolicy(Device.Interface, TABLET_IN, RAW_IO, sizeof(RawIo), &RawIo), "RAW_IO failed: %lu\n",
       GetLastError());
    TestQueuedReads(&Device, Length);
    CloseTestDevice(&Device);
}

START_TEST(ShortQueueSplit)
{
    RunQueuedReads(9 * TABLET_PACKET);
}
