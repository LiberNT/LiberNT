/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A debugger USB keyboard that times out is dropped and said so, so the other inputs keep working
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd/kdusbkbd.c"
#include <hostrt.h>
#include <stdio.h>

ULONG KeBugCheckActive;
BOOLEAN KdTermCrashMode;

static unsigned PrepareCalls, PollCalls, Messages;
static NTSTATUS PrepareStatus, PollStatus;
static UCHAR PollReport[ROS_USB_KEYBOARD_BOOT_REPORT_SIZE];
static char LastMessage[256];
static int FakeContext;

NTSTATUS ExCreateCallback(PCALLBACK_OBJECT *Callback, POBJECT_ATTRIBUTES Attributes, BOOLEAN Create, BOOLEAN AllowMultiple)
{
    (void)Attributes; (void)Create; (void)AllowMultiple;
    *Callback = (PCALLBACK_OBJECT)&FakeContext;
    return STATUS_SUCCESS;
}

PVOID ExRegisterCallback(PCALLBACK_OBJECT Callback, PCALLBACK_FUNCTION Function, PVOID Context)
{
    (void)Callback; (void)Function; (void)Context;
    return &FakeContext;
}

CHAR KdpScanCodeToChar(UCHAR ScanCode, BOOLEAN Shift)
{
    (void)Shift;
    return ScanCode == 0x30 ? 'b' : '?';
}

CHAR KdpControlChar(CHAR Char)
{
    return Char;
}

VOID __cdecl KdIoPrintf(PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(LastMessage, sizeof(LastMessage), Format, Arguments);
    va_end(Arguments);
    Messages++;
}

static NTSTATUS NTAPI FakePrepare(PVOID Context)
{
    (void)Context;
    PrepareCalls++;
    return PrepareStatus;
}

static NTSTATUS NTAPI FakePoll(PVOID Context, PUCHAR Report, ULONG Length, PULONG ReturnedLength)
{
    (void)Context;
    PollCalls++;
    *ReturnedLength = 0;
    if (PollStatus == STATUS_SUCCESS)
    {
        memcpy(Report, PollReport, Length);
        *ReturnedLength = Length;
    }
    return PollStatus;
}

static ROS_USB_KEYBOARD_INTERFACE Interface =
{
    ROS_USB_KEYBOARD_INTERFACE_VERSION, sizeof(ROS_USB_KEYBOARD_INTERFACE), NULL, NULL, 0, 0, { 0 },
    &FakeContext, FakePrepare, FakePoll, NULL
};

static void Start(NTSTATUS Prepare, NTSTATUS Poll)
{
    memset(KdpUsbKeyboards, 0, sizeof(KdpUsbKeyboards));
    KdpUsbKeyQueueHead = KdpUsbKeyQueueTail = 0;
    PrepareCalls = PollCalls = Messages = 0;
    LastMessage[0] = 0;
    PrepareStatus = Prepare;
    PollStatus = Poll;
    memset(PollReport, 0, sizeof(PollReport));
    KdTermCrashMode = TRUE;
    KdpUsbKeyboardNotify(NULL, &Interface, (PVOID)1);
}

static void TryThreeTimes(void)
{
    ULONG ScanCode;
    int i;

    for (i = 0; i < 3; i++)
        HOST_CHECK(KdpUsbKeyboardTryGetChar(&ScanCode) == (CHAR)-1);
}

static void TimeoutOnPrepareDrops(void)
{
    Start(STATUS_IO_TIMEOUT, STATUS_PENDING);
    TryThreeTimes();
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(PollCalls == 0);
    HOST_CHECK(Messages == 1);
    HOST_CHECK(strstr(LastMessage, "c00000b5") != NULL);
    HOST_CHECK(!KdpUsbKeyboardChordHeld());
    HOST_CHECK(PrepareCalls == 1 && PollCalls == 0);
}

static void TimeoutOnPollDrops(void)
{
    Start(STATUS_SUCCESS, STATUS_IO_TIMEOUT);
    TryThreeTimes();
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(PollCalls == 1);
    HOST_CHECK(Messages == 1);
    HOST_CHECK(strstr(LastMessage, "c00000b5") != NULL);
    HOST_CHECK(!KdpUsbKeyboardChordHeld());
    HOST_CHECK(PollCalls == 1);
}

static void QuietKeyboardIsKept(void)
{
    static const NTSTATUS Quiet[] = { STATUS_PENDING, STATUS_NO_DATA_DETECTED, STATUS_DEVICE_NOT_READY, STATUS_IO_DEVICE_ERROR };
    unsigned i;

    for (i = 0; i < RTL_NUMBER_OF(Quiet); i++)
    {
        Start(STATUS_SUCCESS, Quiet[i]);
        TryThreeTimes();
        HOST_CHECK(PrepareCalls == 1);
        HOST_CHECK(PollCalls == 3);
        HOST_CHECK(Messages == 0);
    }

    Start(STATUS_UNSUCCESSFUL, STATUS_PENDING);
    TryThreeTimes();
    HOST_CHECK(PrepareCalls == 1);
    HOST_CHECK(PollCalls == 3);
    HOST_CHECK(Messages == 0);
}

static void KeyIsRead(void)
{
    ULONG ScanCode = 0;

    Start(STATUS_SUCCESS, STATUS_SUCCESS);
    PollReport[KDP_USB_FIRST_KEY] = KDP_USB_USAGE_B;
    HOST_CHECK(KdpUsbKeyboardTryGetChar(&ScanCode) == 'b');
    HOST_CHECK(ScanCode == 0x30);
    HOST_CHECK(Messages == 0);
}

static void ReplugIsPolledAgain(void)
{
    ULONG ScanCode;

    Start(STATUS_SUCCESS, STATUS_IO_TIMEOUT);
    TryThreeTimes();
    HOST_CHECK(PollCalls == 1);
    KdpUsbKeyboardNotify(NULL, &Interface, NULL);
    PollStatus = STATUS_PENDING;
    KdpUsbKeyboardNotify(NULL, &Interface, (PVOID)1);
    HOST_CHECK(KdpUsbKeyboardTryGetChar(&ScanCode) == (CHAR)-1);
    HOST_CHECK(PrepareCalls == 2);
    HOST_CHECK(PollCalls == 2);
}

int main(void)
{
    TimeoutOnPrepareDrops();
    TimeoutOnPollDrops();
    QuietKeyboardIsKept();
    KeyIsRead();
    ReplugIsPolledAgain();
    return HOST_CHECK_DONE();
}
