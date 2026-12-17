/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Mixed keyboard and mouse interrupts keep input while a keyboard command is sent
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/readwrite.c"
#include "drivers/input/i8042prt/i8042prt.c"
#include "drivers/input/i8042prt/keyboard.c"
#include "drivers/input/i8042prt/mouse.c"
#include <hostrt.h>
#include <stdio.h>

static struct { UCHAR Value; BOOLEAN Mouse; } Queue[4];
static unsigned Head, Count, DataReads, Writes, Stalls, HookCalls;
static UCHAR ControlPort, DataPort, LastWrite, SeenMouse, SeenStatus;

UCHAR READ_PORT_UCHAR(PUCHAR Port)
{
    if (Port == &ControlPort)
        return Count ? (UCHAR)(KBD_OBF | (Queue[Head].Mouse ? MOU_OBF : 0)) : 0;
    HOST_CHECK(Port == &DataPort && Count);
    Count--;
    DataReads++;
    return Queue[Head++].Value;
}

VOID WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    HOST_CHECK(Port == &DataPort);
    Writes++;
    LastWrite = Value;
}

VOID KeStallExecutionProcessor(ULONG MicroSeconds)
{
    (void)MicroSeconds;
    Stalls++;
}

/* The mouse hook sees what the reset check is given, and lets the byte go on */
static BOOLEAN NTAPI MouseHook(PVOID Context, PMOUSE_INPUT_DATA CurrentInput, POUTPUT_PACKET CurrentOutput, UCHAR StatusByte, PUCHAR Byte,
                               PBOOLEAN ContinueProcessing, PMOUSE_STATE MouseState, PMOUSE_RESET_SUBSTATE ResetSubState)
{
    (void)Context;
    (void)CurrentInput;
    (void)CurrentOutput;
    (void)MouseState;
    (void)ResetSubState;
    HookCalls++;
    SeenStatus = StatusByte;
    SeenMouse = *Byte;
    *ContinueProcessing = TRUE;
    return FALSE;
}

int main(void)
{
    static PORT_DEVICE_EXTENSION Port;
    static I8042_KEYBOARD_EXTENSION Keyboard;
    static I8042_MOUSE_EXTENSION Mouse;
    static KEYBOARD_INPUT_DATA Keys[4];
    static MOUSE_INPUT_DATA Moves[4];
    UCHAR Command[2] = { 0xed, 7 };

    Port.ControlPort = &ControlPort;
    Port.DataPort = &DataPort;
    Port.Settings.KeyboardDataQueueSize = 4;
    Port.Settings.MouseDataQueueSize = 4;
    Port.Settings.PollStatusIterations = 100;
    Port.Settings.PollingIterations = 100;
    Port.Settings.ResendIterations = 2;
    Port.Packet.Bytes = Command;
    Port.Packet.ByteCount = 2;
    Port.Packet.CurrentByte = 1;
    Port.Packet.State = SendingBytes;
    Port.PacketPort = 0;
    Keyboard.Common.PortDeviceExtension = &Port;
    Keyboard.KeyboardBuffer = Keys;
    Keyboard.KeyboardHook.QueueKeyboardPacket = i8042KbdQueuePacket;
    Keyboard.KeyboardHook.CallContext = &Keyboard;
    Mouse.Common.PortDeviceExtension = &Port;
    Mouse.MouseType = GenericPS2;
    Mouse.MouseState = MouseIdle;
    Mouse.MouseBuffer = Moves;
    Mouse.MouseHook.IsrRoutine = MouseHook;
    Queue[0].Value = 0xfa;
    Queue[0].Mouse = TRUE;
    Queue[1].Value = 0x1e;
    Queue[2].Value = 0xfa;
    Queue[3].Value = 0xfa;
    Count = 4;

    /* The keyboard interrupt leaves a mouse byte where it is */
    HOST_CHECK(!i8042KbdInterruptService(NULL, &Keyboard));
    HOST_CHECK(Count == 4 && DataReads == 0 && Stalls == 0 && Port.Packet.CurrentByte == 1);

    /* The mouse takes it as mouse input, not as the reply to the keyboard command */
    HOST_CHECK(i8042MouInterruptService(NULL, &Mouse));
    HOST_CHECK(HookCalls == 1 && SeenStatus == (KBD_OBF | MOU_OBF) && SeenMouse == 0xfa);
    HOST_CHECK(Mouse.MouseState != MouseIdle);
    HOST_CHECK(Port.Packet.CurrentByte == 1 && !Port.PacketComplete && Writes == 0);

    /* A key in the middle of the command is kept */
    HOST_CHECK(i8042KbdInterruptService(NULL, &Keyboard));
    HOST_CHECK(Keyboard.KeysInBuffer == 1 && Keys[0].MakeCode == 0x1e && Port.Packet.CurrentByte == 1);

    /* The keyboard's acknowledgements move the command on */
    HOST_CHECK(i8042KbdInterruptService(NULL, &Keyboard));
    HOST_CHECK(Port.Packet.CurrentByte == 2 && Writes == 1 && LastWrite == 7);
    HOST_CHECK(i8042KbdInterruptService(NULL, &Keyboard));
    HOST_CHECK(Port.Packet.State == Idle && Port.PacketComplete && Port.PacketResult == STATUS_SUCCESS && Count == 0);
    return HOST_CHECK_DONE();
}
