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

#define READ_TIMEOUT 10000

typedef struct _QUEUED_READ
{
    OVERLAPPED Overlapped;
    BOOL Pending;
    UCHAR Buffer[256];
} QUEUED_READ, *PQUEUED_READ;

typedef struct _READ_QUEUE
{
    TEST_DEVICE Device;
    QUEUED_READ First;
    QUEUED_READ Second;
} READ_QUEUE, *PREAD_QUEUE;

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
    Read->Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Read->Overlapped.hEvent == NULL)
        return FALSE;
    memset(Read->Buffer, 0xCC, sizeof(Read->Buffer));
    SetLastError(0xdeadbeef);
    if (WinUsb_ReadPipe(Device->Interface, TABLET_IN, Read->Buffer, Length, NULL, &Read->Overlapped))
        return FALSE;
    Read->Pending = GetLastError() == ERROR_IO_PENDING;
    return Read->Pending;
}

static DWORD FinishRead(PTEST_DEVICE Device, PQUEUED_READ Read, PULONG Transferred)
{
    *Transferred = 0;
    if (WaitForSingleObject(Read->Overlapped.hEvent, READ_TIMEOUT) != WAIT_OBJECT_0)
        return TEST_TIMEOUT_ERROR;
    Read->Pending = FALSE;
    return WinUsb_GetOverlappedResult(Device->Interface, &Read->Overlapped, Transferred, FALSE) ? ERROR_SUCCESS
                                                                                                : GetLastError();
}

static DWORD CancelRead(PTEST_DEVICE Device, PQUEUED_READ Read, PULONG Transferred)
{
    if (!CancelIoEx(Device->File, &Read->Overlapped) && GetLastError() != ERROR_NOT_FOUND)
        ok(0, "CancelIoEx failed: %lu\n", GetLastError());
    return FinishRead(Device, Read, Transferred);
}

static BOOL EndRead(PTEST_DEVICE Device, PQUEUED_READ Read)
{
    ULONG Transferred;

    if (Read->Pending && CancelRead(Device, Read, &Transferred) == TEST_TIMEOUT_ERROR)
        return FALSE;
    if (Read->Overlapped.hEvent != NULL)
        CloseHandle(Read->Overlapped.hEvent);
    Read->Overlapped.hEvent = NULL;
    return TRUE;
}

static BOOL PostReads(PREAD_QUEUE Queue, ULONG Length)
{
    BOOL FirstPosted, SecondPosted;

    if (!SetIdle(Queue->Device.Interface, 0))
    {
        ok(0, "SET_IDLE(0) failed: %lu\n", GetLastError());
        return FALSE;
    }
    FirstPosted = PostRead(&Queue->Device, &Queue->First, Length);
    ok(FirstPosted, "First read of %lu did not pend: %lu\n", Length, GetLastError());
    SecondPosted = PostRead(&Queue->Device, &Queue->Second, Length);
    ok(SecondPosted, "Second read of %lu did not pend: %lu\n", Length, GetLastError());
    return FirstPosted && SecondPosted;
}

static VOID TestCancelledReads(PREAD_QUEUE Queue, ULONG Length)
{
    ULONG FirstLength, SecondLength;
    DWORD FirstError, SecondError;

    if (!PostReads(Queue, Length))
        return;

    FirstError = CancelRead(&Queue->Device, &Queue->First, &FirstLength);
    SecondError = CancelRead(&Queue->Device, &Queue->Second, &SecondLength);
    ok(FirstError == ERROR_OPERATION_ABORTED && FirstLength == 0, "Cancelled first read of %lu: error %lu, %lu bytes\n",
       Length, FirstError, FirstLength);
    ok(Queue->First.Buffer[0] == 0xCC, "Cancelled first read of %lu wrote data\n", Length);
    ok(SecondError == ERROR_OPERATION_ABORTED && SecondLength == 0,
       "Cancelled second read of %lu: error %lu, %lu bytes\n", Length, SecondError, SecondLength);
    ok(Queue->Second.Buffer[0] == 0xCC, "Cancelled second read of %lu wrote data\n", Length);
}

static VOID TestQueuedReads(PREAD_QUEUE Queue, ULONG Length)
{
    ULONG FirstLength, SecondLength;
    DWORD FirstError, SecondError;
    BOOL Reporting;

    if (!PostReads(Queue, Length))
        return;
    ok(WaitForSingleObject(Queue->First.Overlapped.hEvent, 0) == WAIT_TIMEOUT,
       "First read of %lu ended before any report\n", Length);
    ok(WaitForSingleObject(Queue->Second.Overlapped.hEvent, 0) == WAIT_TIMEOUT,
       "Second read of %lu ended before any report\n", Length);

    Reporting = SetIdle(Queue->Device.Interface, 1);
    ok(Reporting, "SET_IDLE(1) failed: %lu\n", GetLastError());
    if (!Reporting)
        return;
    FirstError = FinishRead(&Queue->Device, &Queue->First, &FirstLength);
    SecondError = FinishRead(&Queue->Device, &Queue->Second, &SecondLength);
    ok(SetIdle(Queue->Device.Interface, 0), "SET_IDLE(0) failed: %lu\n", GetLastError());

    ok(FirstError == ERROR_SUCCESS && FirstLength == TABLET_REPORT, "First read of %lu: error %lu, %lu bytes\n",
       Length, FirstError, FirstLength);
    ok(Queue->First.Buffer[TABLET_REPORT] == 0xCC, "First read of %lu wrote past the report\n", Length);
    ok(SecondError == ERROR_SUCCESS && SecondLength == TABLET_REPORT, "Second read of %lu: error %lu, %lu bytes\n",
       Length, SecondError, SecondLength);
    ok(Queue->Second.Buffer[TABLET_REPORT] == 0xCC, "Second read of %lu wrote past the report\n", Length);
}

static VOID RunQueuedReads(VOID (*Test)(PREAD_QUEUE, ULONG), ULONG Length)
{
    PREAD_QUEUE Queue;
    BOOL FirstEnded, SecondEnded;
    UCHAR RawIo = TRUE;

    Queue = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Queue));
    if (Queue == NULL)
    {
        ok(0, "No memory for the reads\n");
        return;
    }
    if (!OpenTestDevice(&GUID_WINUSB_TABLET, &Queue->Device))
    {
        skip("No usb-tablet bound to WinUSB through winusb_tablet.inf: %lu\n", GetLastError());
        HeapFree(GetProcessHeap(), 0, Queue);
        return;
    }

    if (WinUsb_SetPipePolicy(Queue->Device.Interface, TABLET_IN, RAW_IO, sizeof(RawIo), &RawIo))
        Test(Queue, Length);
    else
        ok(0, "RAW_IO failed: %lu\n", GetLastError());

    FirstEnded = EndRead(&Queue->Device, &Queue->First);
    SecondEnded = EndRead(&Queue->Device, &Queue->Second);
    if (!FirstEnded || !SecondEnded)
    {
        ok(0, "A cancelled read of %lu is still pending, its memory and the device stay open\n", Length);
        return;
    }
    CloseTestDevice(&Queue->Device);
    HeapFree(GetProcessHeap(), 0, Queue);
}

START_TEST(ShortQueueCancel)
{
    RunQueuedReads(TestCancelledReads, 9 * TABLET_PACKET);
}

START_TEST(ShortQueueSplit)
{
    RunQueuedReads(TestQueuedReads, 9 * TABLET_PACKET);
}
