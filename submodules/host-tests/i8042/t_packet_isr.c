/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A PS/2 command takes replies only from the device it was sent to, and resends and fails as it should
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/i8042prt.c"
#include <hostrt.h>
#include <stdio.h>

static int Writes;
static UCHAR WriteValues[8];

BOOLEAN i8042Write(PPORT_DEVICE_EXTENSION DeviceExtension, PUCHAR Port, UCHAR Value)
{
    (void)DeviceExtension;
    (void)Port;
    if (Writes >= 8)
        HostFail("too many writes");
    WriteValues[Writes++] = Value;
    return TRUE;
}

static void Start(PPORT_DEVICE_EXTENSION Port, PUCHAR Bytes, ULONG Count, ULONG Resends)
{
    memset(Port, 0, sizeof(*Port));
    Port->Packet.Bytes = Bytes;
    Port->Packet.ByteCount = Count;
    Port->Packet.CurrentByte = 1;
    Port->Packet.State = SendingBytes;
    Port->Settings.ResendIterations = Resends;
    Writes = 0;
}

static void KeyboardSource(void)
{
    static PORT_DEVICE_EXTENSION Port;
    UCHAR Bytes[2] = { 0xed, 7 };
    Start(&Port, Bytes, 2, 2);
    HOST_CHECK_MSG(!i8042PacketIsr(&Port, 0x08, TRUE) && Port.Packet.CurrentByte == 1 && !Writes && !Port.PacketComplete,
                   "mouse input changed an active keyboard command");
    HOST_CHECK(!i8042PacketIsr(&Port, KBD_ACK, TRUE) && Port.Packet.CurrentByte == 1 && !Writes);
    HOST_CHECK(!i8042PacketIsr(&Port, KBD_RESEND, TRUE) && Port.Packet.CurrentByte == 1 && !Port.PacketResends && !Writes);
    HOST_CHECK(!i8042PacketIsr(&Port, KBD_NACK, TRUE) && Port.Packet.State == SendingBytes && !Port.PacketComplete);
    HOST_CHECK(!i8042PacketIsr(&Port, 0x1e, FALSE) && Port.Packet.CurrentByte == 1 && !Writes);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_ACK, FALSE) && Port.Packet.CurrentByte == 2 && Writes == 1 && WriteValues[0] == 7);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_ACK, FALSE) && Port.Packet.State == Idle && Port.PacketComplete && Port.PacketResult == STATUS_SUCCESS);
}

static void ResendAndFailure(void)
{
    static PORT_DEVICE_EXTENSION Port;
    UCHAR Bytes[1] = { 0xf3 };
    Start(&Port, Bytes, 1, 1);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_RESEND, FALSE));
    HOST_CHECK(Writes == 1 && WriteValues[0] == 0xf3 && Port.Packet.CurrentByte == 1 && Port.PacketResends == 1);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_RESEND, FALSE));
    HOST_CHECK(Port.Packet.State == Idle && Port.PacketComplete && Port.PacketResult == STATUS_IO_TIMEOUT && Writes == 1);
}

static void SecondByteAndNack(void)
{
    static PORT_DEVICE_EXTENSION Port;
    UCHAR Bytes[2] = { 0xed, 7 };
    Start(&Port, Bytes, 2, 2);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_ACK, FALSE) && Port.Packet.CurrentByte == 2 && Writes == 1);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_RESEND, FALSE) && Port.Packet.CurrentByte == 2 && Writes == 2);
    HOST_CHECK(WriteValues[1] == 7 && Port.PacketResends == 1);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_NACK, FALSE) && Port.Packet.State == Idle && Port.PacketComplete);
    HOST_CHECK(Port.PacketResult == STATUS_UNEXPECTED_IO_ERROR && Port.PacketResends == 0);
}

static void InvalidPacketState(void)
{
    static PORT_DEVICE_EXTENSION Port;
    UCHAR Bytes[1] = { 0xf3 };
    Start(&Port, Bytes, 1, 2);
    Port.Packet.CurrentByte = 0;
    HOST_CHECK(i8042PacketIsr(&Port, KBD_RESEND, FALSE));
    HOST_CHECK_MSG(Port.PacketComplete && Port.PacketResult == STATUS_UNEXPECTED_IO_ERROR && !Writes, "invalid packet index accepted as success");
    Port.Packet.State = SendingBytes;
    Port.PacketComplete = FALSE;
    Port.Packet.CurrentByte = 2;
    HOST_CHECK(i8042PacketIsr(&Port, KBD_ACK, FALSE));
    HOST_CHECK(Port.PacketComplete && Port.PacketResult == STATUS_UNEXPECTED_IO_ERROR && !Writes);
    Port.Packet.State = SendingBytes;
    Port.PacketComplete = FALSE;
    Port.Packet.CurrentByte = 0;
    Port.Packet.ByteCount = 0;
    Port.Packet.Bytes = NULL;
    HOST_CHECK(i8042PacketIsr(&Port, KBD_ACK, FALSE));
    HOST_CHECK(Port.PacketComplete && Port.PacketResult == STATUS_UNEXPECTED_IO_ERROR && !Writes);
}

static void MouseSource(void)
{
    static PORT_DEVICE_EXTENSION Port;
    UCHAR Bytes[2] = { 0xf3, 100 };
    Start(&Port, Bytes, 2, 0);
    Port.PacketPort = CTRL_WRITE_MOUSE;
    HOST_CHECK(!i8042PacketIsr(&Port, KBD_ACK, FALSE) && Port.Packet.CurrentByte == 1 && !Writes);
    HOST_CHECK(i8042PacketIsr(&Port, KBD_ACK, TRUE) && Port.Packet.CurrentByte == 2 && Writes == 2);
    HOST_CHECK(WriteValues[0] == CTRL_WRITE_MOUSE && WriteValues[1] == 100);
}

int main(void)
{
    KeyboardSource();
    ResendAndFailure();
    SecondByteAndNack();
    InvalidPacketState();
    MouseSource();
    return HOST_CHECK_DONE();
}
