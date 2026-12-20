/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a short packet ends only its own read when more reads are queued on the pipe
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "winusb_test.h"

DEFINE_GUID(GUID_WINUSB_TABLET, 0x5d4a3d8e, 0x91f2, 0x4c6b, 0x8e, 0x1a, 0x7b, 0x2c, 0x3d, 0x4e, 0x5f, 0x62);

#define TABLET_IN 0x81
#define TABLET_PACKET 8
#define TABLET_REPORT 6
#define HID_SET_IDLE 0x0A

typedef struct _QUEUED_READ
{
    OVERLAPPED Overlapped;
    UCHAR Buffer[256];
} QUEUED_READ, *PQUEUED_READ;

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
    if (Read->Overlapped.hEvent == NULL)
        return FALSE;
    memset(Read->Buffer, 0xCC, sizeof(Read->Buffer));
    SetLastError(0xdeadbeef);
    if (WinUsb_ReadPipe(Device->Interface, TABLET_IN, Read->Buffer, Length, NULL, &Read->Overlapped))
        return FALSE;
    return GetLastError() == ERROR_IO_PENDING;
}

static DWORD CancelRead(PTEST_DEVICE Device, PQUEUED_READ Read, PULONG Transferred)
{
    DWORD Error;

    *Transferred = 0;
    CancelIoEx(Device->File, &Read->Overlapped);
    Error = WinUsb_GetOverlappedResult(Device->Interface, &Read->Overlapped, Transferred, TRUE) ? ERROR_SUCCESS
                                                                                                : GetLastError();
    CloseHandle(Read->Overlapped.hEvent);
    return Error;
}

static VOID DropRead(PTEST_DEVICE Device, PQUEUED_READ Read, BOOL Posted)
{
    ULONG Transferred;

    if (Posted)
        CancelRead(Device, Read, &Transferred);
    else if (Read->Overlapped.hEvent != NULL)
        CloseHandle(Read->Overlapped.hEvent);
}

static DWORD FinishRead(PTEST_DEVICE Device, PQUEUED_READ Read, PULONG Transferred)
{
    DWORD Error;

    *Transferred = 0;
    if (WaitForSingleObject(Read->Overlapped.hEvent, 10000) != WAIT_OBJECT_0)
    {
        CancelRead(Device, Read, Transferred);
        return TEST_TIMEOUT_ERROR;
    }
    Error = WinUsb_GetOverlappedResult(Device->Interface, &Read->Overlapped, Transferred, FALSE) ? ERROR_SUCCESS
                                                                                                 : GetLastError();
    CloseHandle(Read->Overlapped.hEvent);
    return Error;
}

static VOID TestCancelledReads(PTEST_DEVICE Device, ULONG Length)
{
    QUEUED_READ First, Second;
    ULONG FirstLength, SecondLength;
    DWORD FirstError, SecondError;
    BOOL FirstPosted, SecondPosted;

    if (!SetIdle(Device->Interface, 0))
    {
        ok(0, "SET_IDLE(0) failed: %lu\n", GetLastError());
        return;
    }
    FirstPosted = PostRead(Device, &First, Length);
    ok(FirstPosted, "First read of %lu did not pend: %lu\n", Length, GetLastError());
    SecondPosted = PostRead(Device, &Second, Length);
    ok(SecondPosted, "Second read of %lu did not pend: %lu\n", Length, GetLastError());
    if (!FirstPosted || !SecondPosted)
    {
        DropRead(Device, &First, FirstPosted);
        DropRead(Device, &Second, SecondPosted);
        return;
    }

    FirstError = CancelRead(Device, &First, &FirstLength);
    SecondError = CancelRead(Device, &Second, &SecondLength);
    ok(FirstError == ERROR_OPERATION_ABORTED && FirstLength == 0, "Cancelled first read of %lu: error %lu, %lu bytes\n",
       Length, FirstError, FirstLength);
    ok(First.Buffer[0] == 0xCC, "Cancelled first read of %lu wrote data\n", Length);
    ok(SecondError == ERROR_OPERATION_ABORTED && SecondLength == 0,
       "Cancelled second read of %lu: error %lu, %lu bytes\n", Length, SecondError, SecondLength);
    ok(Second.Buffer[0] == 0xCC, "Cancelled second read of %lu wrote data\n", Length);
}

static VOID TestQueuedReads(PTEST_DEVICE Device, ULONG Length)
{
    QUEUED_READ First, Second;
    ULONG FirstLength, SecondLength;
    DWORD FirstError, SecondError;
    BOOL FirstPosted, SecondPosted, Reporting;

    if (!SetIdle(Device->Interface, 0))
    {
        ok(0, "SET_IDLE(0) failed: %lu\n", GetLastError());
        return;
    }
    FirstPosted = PostRead(Device, &First, Length);
    ok(FirstPosted, "First read of %lu did not pend: %lu\n", Length, GetLastError());
    SecondPosted = PostRead(Device, &Second, Length);
    ok(SecondPosted, "Second read of %lu did not pend: %lu\n", Length, GetLastError());
    if (!FirstPosted || !SecondPosted)
    {
        DropRead(Device, &First, FirstPosted);
        DropRead(Device, &Second, SecondPosted);
        return;
    }
    ok(WaitForSingleObject(First.Overlapped.hEvent, 0) == WAIT_TIMEOUT, "First read of %lu ended before any report\n",
       Length);
    ok(WaitForSingleObject(Second.Overlapped.hEvent, 0) == WAIT_TIMEOUT, "Second read of %lu ended before any report\n",
       Length);

    Reporting = SetIdle(Device->Interface, 1);
    ok(Reporting, "SET_IDLE(1) failed: %lu\n", GetLastError());
    if (!Reporting)
    {
        DropRead(Device, &First, TRUE);
        DropRead(Device, &Second, TRUE);
        return;
    }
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

static VOID RunQueuedReads(VOID (*Test)(PTEST_DEVICE, ULONG), ULONG Length)
{
    TEST_DEVICE Device;
    UCHAR RawIo = TRUE;

    if (!OpenTestDevice(&GUID_WINUSB_TABLET, &Device))
    {
        skip("No usb-tablet bound to WinUSB through winusb_tablet.inf: %lu\n", GetLastError());
        return;
    }

    if (!WinUsb_SetPipePolicy(Device.Interface, TABLET_IN, RAW_IO, sizeof(RawIo), &RawIo))
    {
        ok(0, "RAW_IO failed: %lu\n", GetLastError());
        CloseTestDevice(&Device);
        return;
    }
    Test(&Device, Length);
    CloseTestDevice(&Device);
}

START_TEST(ShortQueueCancel)
{
    RunQueuedReads(TestCancelledReads, 9 * TABLET_PACKET);
}

START_TEST(ShortQueueSplit)
{
    RunQueuedReads(TestQueuedReads, 9 * TABLET_PACKET);
}
