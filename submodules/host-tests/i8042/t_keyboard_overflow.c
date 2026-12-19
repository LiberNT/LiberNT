/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A full keyboard queue does not write outside its allocation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/keyboard.c"
#include <hostrt.h>
#include <stdio.h>

static int WrongSource, ReadCalls, Stalls, HookMode;
static unsigned DpcCalls;
static UCHAR InputByte = 0x1e;

NTSTATUS i8042ReadDeviceData(PPORT_DEVICE_EXTENSION DeviceExtension, BOOLEAN MouseInput, PUCHAR Data, PUCHAR PortStatus)
{
    (void)DeviceExtension;
    HOST_CHECK(!MouseInput);
    ReadCalls++;
    *PortStatus = 1;
    *Data = InputByte;
    return WrongSource ? STATUS_NOT_FOUND : STATUS_SUCCESS;
}

VOID KeStallExecutionProcessor(ULONG MicroSeconds)
{
    (void)MicroSeconds;
    Stalls++;
}

BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    (void)Dpc;
    (void)SystemArgument1;
    (void)SystemArgument2;
    DpcCalls++;
    return TRUE;
}

BOOLEAN i8042PacketIsr(PPORT_DEVICE_EXTENSION DeviceExtension, UCHAR Output, BOOLEAN MouseInput)
{
    (void)DeviceExtension;
    (void)Output;
    HOST_CHECK(!MouseInput);
    return FALSE;
}

static BOOLEAN NTAPI Hook(PVOID Context, PKEYBOARD_INPUT_DATA Input, POUTPUT_PACKET Packet, UCHAR Status, PUCHAR Byte, PBOOLEAN Continue, PKEYBOARD_SCAN_STATE State)
{
    (void)Packet;
    (void)Status;
    (void)Byte;
    (void)State;
    Input->Reserved = 0x5555;
    if (HookMode)
        i8042KbdQueuePacket(Context);
    *Continue = HookMode != 1;
    return TRUE;
}

int main(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_KEYBOARD_EXTENSION Device;
    KEYBOARD_INPUT_DATA Data[2] = { { 0, 1, 2, 3, 0 }, { 0x7777, 0x7777, 0x7777, 0x7777, 0x77777777 } };
    unsigned Before;

    Port.Settings.KeyboardDataQueueSize = 1;
    Port.Settings.PollStatusIterations = 1;
    Device.Common.PortDeviceExtension = &Port;
    Device.KeyboardBuffer = Data;
    Device.KeysInBuffer = 1;
    Device.KeyboardHook.IsrRoutine = Hook;
    Device.KeyboardHook.Context = &Device;
    Device.KeyboardHook.QueueKeyboardPacket = i8042KbdQueuePacket;
    Device.KeyboardHook.CallContext = &Device;

    /* A full queue hands the hook a record outside the buffer */
    HOST_CHECK(i8042KbdInterruptService(NULL, &Device));
    HOST_CHECK_MSG(Device.KeysInBuffer == 1 && Data[1].MakeCode == 0x7777 && Data[1].Flags == 0x7777 && Data[1].Reserved == 0x7777,
                   "full queue modified guard: %x %x %x", Data[1].MakeCode, Data[1].Flags, Data[1].Reserved);

    for (HookMode = 1; HookMode <= 2; ++HookMode)
    {
        Before = DpcCalls;
        Device.KeyComplete = FALSE;
        HOST_CHECK(i8042KbdInterruptService(NULL, &Device));
        HOST_CHECK(Device.KeysInBuffer == 1 && Device.KeyComplete && DpcCalls > Before);
        HOST_CHECK(Data[0].MakeCode == 1 && Data[0].Flags == 2 && Data[0].Reserved == 3);
        HOST_CHECK(Data[1].UnitId == 0x7777 && Data[1].MakeCode == 0x7777 && Data[1].Flags == 0x7777 &&
                   Data[1].Reserved == 0x7777 && Data[1].ExtraInformation == 0x77777777);
    }

    /* A queue with space keeps the record */
    HookMode = 0;
    Device.KeysInBuffer = 0;
    Device.KeyComplete = FALSE;
    HOST_CHECK(i8042KbdInterruptService(NULL, &Device));
    HOST_CHECK_MSG(Device.KeysInBuffer == 1 && Data[0].MakeCode == 0x1e && Data[0].Flags == KEY_MAKE &&
                   Data[0].Reserved == 0 && Device.KeyComplete && Data[1].MakeCode == 0x7777,
                   "queue with space did not retain the input record");

    /* The keyboard's error bytes 0x00 and 0xff produce no record */
    Device.KeysInBuffer = 0;
    for (InputByte = 0; ; InputByte = 0xff)
    {
        Before = DpcCalls;
        Device.KeyComplete = FALSE;
        Device.KeyboardScanState = GotE0;
        HOST_CHECK(i8042KbdInterruptService(NULL, &Device));
        HOST_CHECK_MSG(Device.KeysInBuffer == 0 && !Device.KeyComplete && Device.KeyboardScanState == Normal && DpcCalls == Before,
                       "keyboard error byte %#x produced an input record", InputByte);
        if (InputByte == 0xff)
            break;
    }

    /* 0xaa is the break of left shift, not a self-test reply */
    InputByte = 0xaa;
    Device.KeyboardScanState = Normal;
    Device.KeyComplete = FALSE;
    Before = DpcCalls;
    HOST_CHECK(i8042KbdInterruptService(NULL, &Device));
    HOST_CHECK(Device.KeysInBuffer == 1 && Device.KeyComplete && DpcCalls == Before + 1);
    HOST_CHECK(Data[0].MakeCode == 0x2a && Data[0].Flags == KEY_BREAK);

    /* A byte from the other device is not polled for */
    InputByte = 0x1e;
    Device.KeysInBuffer = 1;
    WrongSource = 1;
    ReadCalls = Stalls = 0;
    Port.Settings.PollStatusIterations = 100;
    Before = DpcCalls;
    HOST_CHECK(!i8042KbdInterruptService(NULL, &Device));
    HOST_CHECK(ReadCalls == 1 && Stalls == 0 && DpcCalls == Before && Device.KeysInBuffer == 1);

    /* The count stops at the queue size, even at the top of its range */
    WrongSource = 0;
    Port.Settings.KeyboardDataQueueSize = UINT32_MAX;
    Device.KeysInBuffer = UINT32_MAX - 1;
    i8042KbdQueuePacket(&Device);
    HOST_CHECK(Device.KeysInBuffer == UINT32_MAX);
    Device.KeyComplete = FALSE;
    Before = DpcCalls;
    i8042KbdQueuePacket(&Device);
    HOST_CHECK(Device.KeysInBuffer == UINT32_MAX && Device.KeyComplete && DpcCalls == Before + 1);

    return HOST_CHECK_DONE();
}
