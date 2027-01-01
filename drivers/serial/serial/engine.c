/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Byte-spaced UART interrupts, flow control and transfer arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engine.h"

static LONGLONG
SerialTicks(ULONG Multiplier, ULONG Constant, ULONG Length)
{
    ULONGLONG Ms = (ULONGLONG)Multiplier * Length + Constant;

    if (Ms > MAXLONGLONG / 10000)
        return MAXLONGLONG;
    return (LONGLONG)Ms * 10000;
}

LONGLONG
SerialDeadline(LONGLONG Now, LONGLONG Delay)
{
    ASSERT(Now >= 0);
    ASSERT(Delay >= 0);
    return Delay > MAXLONGLONG - Now ? MAXLONGLONG : Now + Delay;
}

SERIAL_LIMITS
SerialLimits(PSERIAL_TIMEOUTS T, ULONG Length, BOOLEAN Write)
{
    SERIAL_LIMITS L = {0};

    if (Write)
        L.Total = SerialTicks(T->WriteTotalTimeoutMultiplier, T->WriteTotalTimeoutConstant, Length);
    else
    {
        ULONG Interval = T->ReadIntervalTimeout;
        ULONG Factor = T->ReadTotalTimeoutMultiplier;
        ULONG Constant = T->ReadTotalTimeoutConstant;

        if (Interval == MAXULONG)
        {
            L.Immediate = !Factor && !Constant;
            L.First = Factor == MAXULONG && Constant && Constant != MAXULONG;
        }
        else
            L.Interval = SerialTicks(0, Interval, 0);
        L.Total = SerialTicks(L.First ? 0 : Factor, Constant, Length);
    }
    return L;
}

USHORT
SerialDivisor(ULONG Rate)
{
    const ULONG Base = 1843200 / 16;
    ULONG Divisor, Product, Difference;

    if (!Rate || Rate > Base)
        return 0;
    Divisor = (Base + Rate / 2) / Rate;
    ASSERT(Divisor != 0);
    if (Divisor >= MAXUSHORT)
        return MAXUSHORT;
    Product = Divisor * Rate;
    Difference = max(Product, Base) - min(Product, Base);
    if (Rate != 56000 && Difference * 1000 > 11 * Product)
        return 0;
    return (USHORT)Divisor;
}

BOOLEAN
SerialPush(SERIAL_RING *Ring, UCHAR Value)
{
    ULONG Index;

    ASSERT(Ring->Data);
    ASSERT(Ring->Head < Ring->Size);
    ASSERT(Ring->Count <= Ring->Size);
    if (Ring->Count == Ring->Size)
        return FALSE;
    Index = Ring->Size - Ring->Head;
    Index = Ring->Count >= Index ? Ring->Count - Index : Ring->Head + Ring->Count;
    ASSERT(Index < Ring->Size);
    Ring->Data[Index] = Value;
    ++Ring->Count;
    return TRUE;
}

BOOLEAN
SerialPop(SERIAL_RING *Ring, PUCHAR Value)
{
    ASSERT(Ring->Data);
    ASSERT(Ring->Head < Ring->Size);
    ASSERT(Ring->Count <= Ring->Size);
    if (!Ring->Count)
        return FALSE;
    *Value = Ring->Data[Ring->Head];
    if (++Ring->Head == Ring->Size)
        Ring->Head = 0;
    --Ring->Count;
    return TRUE;
}

BOOLEAN
SerialProbe(PSERIAL_ENGINE E)
{
    PSERIAL_REGISTERS R = &E->Registers;

    ASSERT(!E->Enabled);
    SerialWriteRegister(R, UartLine, 3);
    if (SerialReadRegister(R, UartLine) != 3)
        return FALSE;
    SerialWriteRegister(R, UartEnable, 0);
    SerialWriteRegister(R, UartLine, 0);
    if (SerialReadRegister(R, UartLine) != 0)
        return FALSE;
    SerialWriteRegister(R, UartControl, 0);
    SerialWriteRegister(R, UartInterrupt, SERIAL_IOC_FCR_FIFO_ENABLE);
    E->FifoCapable = (SerialReadRegister(R, UartInterrupt) & 0xc0) == 0xc0;
    E->Fifo = E->FifoCapable ? SERIAL_IOC_FCR_FIFO_ENABLE : 0;
    E->Burst = E->FifoCapable ? UART_FIFO_DEPTH : 1;
    SerialWriteRegister(R, UartInterrupt, E->Fifo);
    return TRUE;
}

VOID
SerialProgramLine(PSERIAL_ENGINE E)
{
    PSERIAL_REGISTERS R = &E->Registers;
    USHORT Divisor = SerialDivisor(E->Baud);
    UCHAR Bits = E->Line.WordLength - 5;

    ASSERT(Divisor);
    ASSERT(Bits <= 3);
    ASSERT(E->Line.Parity <= SPACE_PARITY);
    if (E->Line.StopBits)
        Bits |= 4;
    if (E->Line.Parity)
        Bits |= 8 | ((E->Line.Parity - 1) << 4);
    if (E->Breaking)
        Bits |= UART_BREAK;
    SerialWriteRegister(R, UartLine, Bits | UART_DIVISOR);
    SerialWriteRegister(R, UartData, (UCHAR)Divisor);
    SerialWriteRegister(R, UartEnable, (UCHAR)(Divisor >> 8));
    SerialWriteRegister(R, UartLine, Bits);
}

ULONG
SerialHolds(PSERIAL_ENGINE E)
{
    ULONG Holds = 0;
    ULONG Hand = E->Flow.ControlHandShake;

    if (!(E->Modem & SERIAL_CTS_STATE) && (Hand & SERIAL_CTS_HANDSHAKE))
        Holds |= SERIAL_TX_WAITING_FOR_CTS;
    if (!(E->Modem & SERIAL_DSR_STATE))
    {
        if (Hand & SERIAL_DSR_HANDSHAKE)
            Holds |= SERIAL_TX_WAITING_FOR_DSR;
        if (Hand & SERIAL_DSR_SENSITIVITY)
            Holds |= SERIAL_RX_WAITING_FOR_DSR;
    }
    if (!(E->Modem & SERIAL_DCD_STATE) && (Hand & SERIAL_DCD_HANDSHAKE))
        Holds |= SERIAL_TX_WAITING_FOR_DCD;
    if (E->Breaking)
        Holds |= SERIAL_TX_WAITING_ON_BREAK;
    if (E->Paused)
        Holds |= SERIAL_TX_WAITING_FOR_XON;
    if (E->Throttled && (E->Flow.FlowReplace & SERIAL_AUTO_RECEIVE) && !(E->Flow.FlowReplace & SERIAL_XOFF_CONTINUE))
        Holds |= SERIAL_TX_WAITING_XOFF_SENT;
    return Holds;
}

static BOOLEAN
SerialCanSend(PSERIAL_ENGINE E)
{
    ULONG Holds = SerialHolds(E) & ~SERIAL_RX_WAITING_FOR_DSR;

    if (E->SendFlow)
        Holds &= ~(SERIAL_TX_WAITING_FOR_XON | SERIAL_TX_WAITING_XOFF_SENT);
    return !Holds && (E->Remaining || E->Immediate || E->SendFlow);
}

VOID
SerialKick(PSERIAL_ENGINE E)
{
    UCHAR Enable = UART_RX | UART_LINE | UART_MODEM;

    if (SerialCanSend(E) || E->Transmitting)
        Enable |= UART_TX;
    if (E->Enabled)
        SerialWriteRegister(&E->Registers, UartEnable, Enable);
}

VOID
SerialFlow(PSERIAL_ENGINE E)
{
    PSERIAL_HANDFLOW F = &E->Flow;
    BOOLEAN Stop = E->Throttled;
    UCHAR Control = E->Control;

    ASSERT(E->Rx.Count <= E->Rx.Size);
    if (!E->Rx.Count || E->Rx.Count < (ULONG)F->XonLimit)
        Stop = FALSE;
    else if (E->Rx.Size - E->Rx.Count <= (ULONG)F->XoffLimit)
        Stop = TRUE;
    if (Stop != E->Throttled && (F->FlowReplace & SERIAL_AUTO_RECEIVE))
    {
        E->FlowByte = Stop ? E->Chars.XoffChar : E->Chars.XonChar;
        E->SendFlow = TRUE;
    }
    E->Throttled = Stop;
    if ((F->ControlHandShake & SERIAL_DTR_MASK) == SERIAL_DTR_HANDSHAKE)
        Control = (Control & ~SERIAL_IOC_MCR_DTR) | (Stop ? 0 : SERIAL_IOC_MCR_DTR);
    if ((F->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_HANDSHAKE)
        Control = (Control & ~SERIAL_IOC_MCR_RTS) | (Stop ? 0 : SERIAL_IOC_MCR_RTS);
    if ((F->FlowReplace & SERIAL_RTS_MASK) == SERIAL_TRANSMIT_TOGGLE)
    {
        BOOLEAN Sending = E->Transmitting || SerialCanSend(E);

        Control = (Control & ~SERIAL_IOC_MCR_RTS) | (Sending ? SERIAL_IOC_MCR_RTS : 0);
    }
    if (Control != E->Control)
    {
        E->Control = Control;
        if (E->Enabled)
            SerialWriteRegister(&E->Registers, UartControl, Control);
    }
    SerialKick(E);
}

VOID
SerialRestore(PSERIAL_ENGINE E)
{
    PSERIAL_REGISTERS R = &E->Registers;

    ASSERT(!E->Enabled);
    SerialProgramLine(E);
    SerialWriteRegister(R, UartEnable, 0);
    SerialWriteRegister(R, UartInterrupt, E->Fifo);
    if (E->Fifo & SERIAL_IOC_FCR_FIFO_ENABLE)
        SerialWriteRegister(R, UartInterrupt, E->Fifo | SERIAL_IOC_FCR_RCVR_RESET | SERIAL_IOC_FCR_XMIT_RESET);
    SerialWriteRegister(R, UartControl, E->Control);
    E->Modem = SerialReadRegister(R, UartModem) & 0xf0;
    E->Enabled = TRUE;
    SerialFlow(E);
}

VOID
SerialDisable(PSERIAL_ENGINE E)
{
    ASSERT(E->Enabled);
    SerialWriteRegister(&E->Registers, UartEnable, 0);
    SerialWriteRegister(&E->Registers, UartControl, 0);
    E->Enabled = FALSE;
    E->Transmitting = FALSE;
}

static VOID
SerialInput(PSERIAL_ENGINE E, UCHAR *Data, ULONG Count)
{
    ULONG I;

    ASSERT(Count > 0);
    if (Count > E->Rx.Size - E->Rx.Count)
    {
        ++E->Stats.BufferOverrunErrorCount;
        E->Errors |= SERIAL_ERROR_QUEUEOVERRUN;
        E->Events |= E->Mask & SERIAL_EV_ERR;
        return;
    }
    for (I = 0; I < Count; ++I)
    {
        BOOLEAN Added = SerialPush(&E->Rx, Data[I]);

        ASSERT(Added);
        UNREFERENCED_PARAMETER(Added);
    }
    E->Events |= E->Mask & SERIAL_EV_RXCHAR;
    if (E->Rx.Count >= E->Rx.Size - E->Rx.Size / 5)
        E->Events |= E->Mask & SERIAL_EV_RX80FULL;
}

VOID
SerialModemChange(PSERIAL_ENGINE E)
{
    UCHAR Status = SerialReadRegister(&E->Registers, UartModem);
    UCHAR Record[] = {E->Escape, SERIAL_LSRMST_MST, Status};
    ULONG Changes = 0;

    E->Modem = Status & 0xf0;
    if (Status & 1)
        Changes |= SERIAL_EV_CTS;
    if (Status & 2)
        Changes |= SERIAL_EV_DSR;
    if (Status & 4)
        Changes |= SERIAL_EV_RING;
    if (Status & 8)
        Changes |= SERIAL_EV_RLSD;
    E->Events |= Changes & E->Mask;
    if (Changes && E->Escape)
        SerialInput(E, Record, sizeof(Record));
    SerialFlow(E);
}

static VOID
SerialReceive(PSERIAL_ENGINE E, UCHAR Status)
{
    UCHAR Record[4] = {E->Escape, SERIAL_LSRMST_LSR_NODATA, Status, 0};
    ULONG Errors = 0;
    UCHAR Byte;

    if (Status & 2)
    {
        Errors |= SERIAL_ERROR_OVERRUN;
        ++E->Stats.SerialOverrunErrorCount;
    }
    if (Status & 4)
    {
        Errors |= SERIAL_ERROR_PARITY;
        ++E->Stats.ParityErrorCount;
    }
    if (Status & 8)
    {
        Errors |= SERIAL_ERROR_FRAMING;
        ++E->Stats.FrameErrorCount;
    }
    if (Errors)
        E->Events |= E->Mask & SERIAL_EV_ERR;
    if (Status & 16)
    {
        Errors |= SERIAL_ERROR_BREAK;
        E->Events |= E->Mask & SERIAL_EV_BREAK;
    }
    E->Errors |= Errors;
    if (!(Status & 1))
    {
        if (Errors && E->Escape)
            SerialInput(E, Record, 3);
        return;
    }
    Byte = SerialReadRegister(&E->Registers, UartData);
    ++E->Stats.ReceivedCount;
    ++E->Received;
    if (SerialHolds(E) & SERIAL_RX_WAITING_FOR_DSR)
        return;
    ASSERT(E->Line.WordLength >= 5);
    ASSERT(E->Line.WordLength <= 8);
    Byte &= (1u << E->Line.WordLength) - 1;
    if (E->Escape && Errors)
    {
        Record[1] = SERIAL_LSRMST_LSR_DATA;
        Record[3] = Byte;
        SerialInput(E, Record, sizeof(Record));
        return;
    }
    if ((Errors & SERIAL_ERROR_BREAK) && (E->Flow.FlowReplace & SERIAL_BREAK_CHAR))
        Byte = E->Chars.BreakChar;
    else if ((Errors & SERIAL_ERROR_PARITY) && (E->Flow.FlowReplace & SERIAL_ERROR_CHAR))
        Byte = E->Chars.ErrorChar;
    if (!Byte && (E->Flow.FlowReplace & SERIAL_NULL_STRIPPING))
        return;
    if ((E->Flow.FlowReplace & SERIAL_AUTO_TRANSMIT) && (Byte == E->Chars.XonChar || Byte == E->Chars.XoffChar))
    {
        E->Paused = Byte == E->Chars.XoffChar;
        return;
    }
    if (Byte == E->Chars.EventChar)
        E->Events |= E->Mask & SERIAL_EV_RXFLAG;
    if (E->Escape && Byte == E->Escape)
    {
        Record[1] = SERIAL_LSRMST_ESCAPE;
        SerialInput(E, Record, 2);
    }
    else
        SerialInput(E, &Byte, 1);
}

static VOID
SerialTransmit(PSERIAL_ENGINE E)
{
    ULONG Slots = (E->Fifo & SERIAL_IOC_FCR_FIFO_ENABLE) ? E->Burst : 1;

    ASSERT(Slots >= 1);
    ASSERT(Slots <= UART_FIFO_DEPTH);
    if (E->Transmitting && !E->Remaining && !E->Immediate && !E->SendFlow)
        E->Events |= E->Mask & SERIAL_EV_TXEMPTY;
    E->Transmitting = FALSE;
    while (Slots-- && SerialCanSend(E))
    {
        UCHAR Byte;

        if (E->SendFlow)
        {
            Byte = E->FlowByte;
            E->SendFlow = FALSE;
        }
        else if (E->Immediate)
        {
            Byte = E->Urgent;
            E->Immediate = FALSE;
        }
        else
        {
            ASSERT(E->Tx);
            ASSERT(E->Remaining);
            Byte = *E->Tx++;
            --E->Remaining;
            if (E->Counter)
            {
                ASSERT(!E->Remaining);
                E->AtTransmit = E->Received;
                E->SentAt = KeQueryInterruptTime();
            }
        }
        SerialWriteRegister(&E->Registers, UartData, Byte);
        ++E->Stats.TransmittedCount;
        E->Transmitting = TRUE;
    }
    SerialFlow(E);
}

BOOLEAN
SerialService(PSERIAL_ENGINE E)
{
    ULONG Budget = 256;
    BOOLEAN Handled = FALSE;

    if (!E->Enabled)
        return FALSE;
    while (Budget--)
    {
        UCHAR Id = SerialReadRegister(&E->Registers, UartInterrupt);

        if (Id & 1)
            break;
        switch (Id & 15)
        {
            case 0:
                SerialModemChange(E);
                break;
            case 2:
                SerialTransmit(E);
                break;
            case 4:
            case 6:
            case 12:
            {
                UCHAR Status;
                ULONG Slots = UART_FIFO_DEPTH;

                do
                {
                    Status = SerialReadRegister(&E->Registers, UartStatus);
                    if (Status == 0xff)
                        return Handled;
                    SerialReceive(E, Status);
                } while ((Status & 1) && --Slots);
                SerialFlow(E);
                break;
            }
            default:
                return Handled;
        }
        Handled = TRUE;
    }
    return Handled;
}
