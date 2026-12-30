/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UART interrupt sequencing, flow control, buffering and timeouts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <ntddk.h>

static unsigned Checks;

#undef ASSERT
#define ASSERT(x) do { \
    ++Checks; \
    if (!(x)) { \
        fprintf(stderr, "serial failure on line %d\n", __LINE__); \
        exit(1); \
    } \
} while (0)

#undef KeQueryInterruptTime
#define KeQueryInterruptTime() 0ULL

static UCHAR Registers[8], Cause[16], Input[16], Output[32], Flags[16];
static unsigned Reason, Taken, Sent, Available;
static UCHAR Fifo;

static UCHAR
ReadByte(PUCHAR Address)
{
    switch (Address - Registers)
    {
        case 0:
            ASSERT(Taken < Available);
            return Input[Taken++];
        case 2:
            ASSERT(Reason < sizeof(Cause));
            return Fifo | Cause[Reason++];
        case 5:
            return 0x60 | (Taken < Available ? 1 | Flags[Taken] : 0);
        default:
            return *Address;
    }
}

static VOID
WriteByte(PUCHAR Address, UCHAR Value)
{
    if (Address == Registers && !(Registers[3] & 0x80))
    {
        ASSERT(Sent < sizeof(Output));
        Output[Sent++] = Value;
    }
    else
        *Address = Value;
}

#undef READ_PORT_UCHAR
#undef WRITE_PORT_UCHAR
#define READ_PORT_UCHAR(p) ReadByte(p)
#define WRITE_PORT_UCHAR(p,v) WriteByte(p,v)
#include "drivers/serial/serial/engine.c"

static void
CheckTimes(void)
{
    SERIAL_TIMEOUTS T = {0};
    SERIAL_LIMITS L = SerialLimits(&T, 4, FALSE);

    ASSERT(!L.Total && !L.Interval && !L.Immediate && !L.First);
    T.ReadIntervalTimeout = MAXULONG;
    L = SerialLimits(&T, 4, FALSE);
    ASSERT(L.Immediate && !L.Interval && !L.Total);
    T.ReadTotalTimeoutMultiplier = MAXULONG;
    T.ReadTotalTimeoutConstant = 123;
    L = SerialLimits(&T, 4, FALSE);
    ASSERT(!L.Immediate && L.First && !L.Interval);
    ASSERT(L.Total == 1230000);
    T.ReadIntervalTimeout = 2;
    T.ReadTotalTimeoutMultiplier = 7;
    L = SerialLimits(&T, 4, FALSE);
    ASSERT(L.Total == 1510000 && L.Interval == 20000);
    T.WriteTotalTimeoutMultiplier = 6;
    T.WriteTotalTimeoutConstant = 3;
    L = SerialLimits(&T, 4, TRUE);
    ASSERT(L.Total == 270000 && !L.Interval && !L.First);
    T.WriteTotalTimeoutMultiplier = MAXULONG;
    T.WriteTotalTimeoutConstant = MAXULONG;
    L = SerialLimits(&T, MAXULONG, TRUE);
    ASSERT(L.Total == MAXLONGLONG);
    ASSERT(SerialDeadline(MAXLONGLONG - 2, 4) == MAXLONGLONG);
    ASSERT(!SerialDivisor(0));
    ASSERT(SerialDivisor(1) == MAXUSHORT);
    ASSERT(SerialDivisor(56000) == 2);
    ASSERT(!SerialDivisor(100000));
    ASSERT(!SerialDivisor(12345));
    ASSERT(SerialDivisor(9600) == 12);
    ASSERT(SerialDivisor(115200) == 1);
    ASSERT(!SerialDivisor(230400));
}

static void
CheckRing(void)
{
    UCHAR Data[3], Byte;
    SERIAL_RING Ring = {Data, sizeof(Data)};

    ASSERT(!SerialPop(&Ring, &Byte));
    ASSERT(SerialPush(&Ring, 1));
    ASSERT(SerialPush(&Ring, 2));
    ASSERT(SerialPush(&Ring, 3));
    ASSERT(!SerialPush(&Ring, 4));
    ASSERT(SerialPop(&Ring, &Byte) && Byte == 1);
    ASSERT(SerialPush(&Ring, 5));
    ASSERT(SerialPop(&Ring, &Byte) && Byte == 2);
    ASSERT(SerialPop(&Ring, &Byte) && Byte == 3);
    ASSERT(SerialPop(&Ring, &Byte) && Byte == 5);
    ASSERT(!Ring.Count);
}

static void
CheckInterrupts(void)
{
    SERIAL_ENGINE E = {0};
    UCHAR Data[8], Byte;

    E.Registers.Base = Registers;
    E.Rx.Data = Data;
    E.Rx.Size = sizeof(Data);
    E.Mask = MAXULONG;
    E.Chars.EventChar = 'z';
    E.Chars.XonChar = 17;
    E.Chars.XoffChar = 19;
    E.Line.WordLength = 8;
    E.Baud = 9600;
    Cause[0] = Cause[1] = 1;
    Fifo = 0x80;
    ASSERT(SerialProbe(&E));
    ASSERT(!E.FifoCapable && !(Registers[2] & 1));
    Fifo = 0xc0;
    Reason = 0;
    ASSERT(SerialProbe(&E));
    ASSERT(E.FifoCapable && (Registers[2] & 1));
    SerialRestore(&E);
    ASSERT(Registers[0] == 12 && Registers[3] == 3);
    ASSERT(Registers[2] & 1);
    Reason = 0;
    ASSERT(!SerialService(&E));
    Cause[1] = 0xff;
    ASSERT(!SerialService(&E));
    Reason = 0;
    Cause[0] = 6;
    Cause[1] = 12;
    Cause[2] = 2;
    Cause[3] = 0;
    Cause[4] = 1;
    Flags[0] = 0x0e;
    Input[0] = 'a';
    Input[1] = 'z';
    Available = 2;
    Registers[6] = 0xff;
    ASSERT(SerialService(&E));
    ASSERT(Reason == 5 && Taken == 2);
    ASSERT(E.Stats.ReceivedCount == 2 && E.Stats.FrameErrorCount == 1);
    ASSERT(E.Stats.ParityErrorCount == 1 && E.Stats.SerialOverrunErrorCount == 1);
    ASSERT((E.Events & 0xbb) == 0xbb);
    ASSERT(SerialPop(&E.Rx, &Byte) && Byte == 'a');
    ASSERT(SerialPop(&E.Rx, &Byte) && Byte == 'z');
    E.Flow.FlowReplace = SERIAL_AUTO_TRANSMIT;
    Cause[0] = 4;
    Cause[1] = 1;
    Reason = 0;
    Input[2] = 19;
    Available = 3;
    ASSERT(SerialService(&E));
    ASSERT(SerialHolds(&E) & SERIAL_TX_WAITING_FOR_XON);
    ASSERT(!E.Rx.Count);
    Reason = 0;
    Input[3] = 17;
    Available = 4;
    ASSERT(SerialService(&E));
    ASSERT(!SerialHolds(&E));
    E.Flow.ControlHandShake = SERIAL_CTS_HANDSHAKE;
    E.Modem = 0;
    ASSERT(SerialHolds(&E) == SERIAL_TX_WAITING_FOR_CTS);
    E.Tx = Input;
    E.Remaining = sizeof(Input);
    Reason = 0;
    Cause[0] = 2;
    ASSERT(SerialService(&E));
    ASSERT(!Sent && E.Remaining == sizeof(Input));
    Registers[6] = 0x11;
    Reason = 0;
    Cause[0] = 0;
    Cause[1] = 2;
    Cause[2] = 2;
    Cause[3] = 1;
    ASSERT(SerialService(&E));
    ASSERT(!E.Remaining && Sent == sizeof(Input));
    ASSERT(!memcmp(Input, Output, Sent));
    ASSERT(E.Events & SERIAL_EV_TXEMPTY);
    ASSERT(!(Registers[1] & UART_TX));
    E.Flow.ControlHandShake = SERIAL_DTR_HANDSHAKE;
    E.Flow.FlowReplace = SERIAL_AUTO_RECEIVE | SERIAL_RTS_HANDSHAKE;
    E.Flow.XonLimit = 3;
    E.Flow.XoffLimit = 2;
    E.Control = SERIAL_IOC_MCR_OUT2;
    SerialFlow(&E);
    ASSERT(Registers[4] == 11);
    for (unsigned I = 0; I < 6; ++I)
        ASSERT(SerialPush(&E.Rx, (UCHAR)I));
    SerialFlow(&E);
    ASSERT(E.Throttled && E.SendFlow && E.FlowByte == 19);
    ASSERT(Registers[4] == 8);
    Reason = 0;
    Cause[0] = 2;
    Cause[1] = 1;
    ASSERT(SerialService(&E));
    ASSERT(Sent == 17 && Output[16] == 19);
    for (unsigned I = 0; I < 4; ++I)
        ASSERT(SerialPop(&E.Rx, &Byte) && Byte == I);
    SerialFlow(&E);
    ASSERT(!E.Throttled && E.SendFlow && E.FlowByte == 17);
    Reason = 0;
    ASSERT(SerialService(&E));
    ASSERT(Sent == 18 && Output[17] == 17);
    ASSERT(Registers[4] == 11);
    E.Baud = 57600;
    E.Line.WordLength = 7;
    E.Line.StopBits = STOP_BITS_2;
    E.Line.Parity = EVEN_PARITY;
    E.Breaking = TRUE;
    SerialDisable(&E);
    ASSERT(!Registers[1] && !Registers[4]);
    Reason = 0;
    ASSERT(!SerialService(&E) && !Reason);
    memset(Registers, 0, sizeof(Registers));
    SerialRestore(&E);
    ASSERT(Registers[0] == 2 && Registers[3] == 0x5e);
    ASSERT(Registers[4] == 11 && Registers[1] == 13 && (Registers[2] & 1));
    ASSERT(E.Rx.Count == 2);
    E.Breaking = FALSE;
    E.Flow.ControlHandShake = 0;
    E.Flow.FlowReplace = 0;
    E.Escape = 0x7d;
    E.Rx.Count = 0;
    Flags[4] = 0x10;
    Input[4] = 0;
    Input[5] = E.Escape;
    Available = 6;
    Reason = 0;
    Cause[0] = 6;
    ASSERT(SerialService(&E));
    ASSERT((E.Events & SERIAL_EV_BREAK) && (E.Errors & SERIAL_ERROR_BREAK));
    ASSERT(E.Rx.Count == 6);
    ASSERT(SerialPop(&E.Rx, &Byte) && Byte == E.Escape);
    ASSERT(SerialPop(&E.Rx, &Byte) && Byte == SERIAL_LSRMST_LSR_DATA);
    ASSERT(SerialPop(&E.Rx, &Byte) && (Byte & 0x10));
    ASSERT(SerialPop(&E.Rx, &Byte) && !Byte);
    ASSERT(SerialPop(&E.Rx, &Byte) && Byte == E.Escape);
    ASSERT(SerialPop(&E.Rx, &Byte) && Byte == SERIAL_LSRMST_ESCAPE);
    E.Rx.Size = 1;
    Input[6] = E.Escape;
    Available = 7;
    Reason = 0;
    Cause[0] = 12;
    ASSERT(SerialService(&E));
    ASSERT(!E.Rx.Count && E.Stats.BufferOverrunErrorCount == 1);
    ASSERT(E.Errors & SERIAL_ERROR_QUEUEOVERRUN);
}

int main(void)
{
    CheckTimes();
    CheckRing();
    CheckInterrupts();
    printf("serial.uart %u checks, 0 failures\n", Checks);
    return 0;
}
