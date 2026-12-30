/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     16550 register state and serial transfer primitives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntddk.h>
#include <ntddser.h>
#include "uart.h"

enum
{
    UartData, UartEnable, UartInterrupt, UartLine, UartControl, UartStatus, UartModem, UartScratch
};

#define UART_RX 0x01
#define UART_TX 0x02
#define UART_LINE 0x04
#define UART_MODEM 0x08
#define UART_BREAK 0x40
#define UART_DIVISOR 0x80
#define UART_FIFO_DEPTH 16

typedef struct _SERIAL_LIMITS
{
    LONGLONG Total;
    LONGLONG Interval;
    BOOLEAN First;
    BOOLEAN Immediate;
} SERIAL_LIMITS;

typedef struct _SERIAL_RING
{
    PUCHAR Data;
    ULONG Size;
    ULONG Head;
    ULONG Count;
} SERIAL_RING;

typedef struct _SERIAL_ENGINE
{
    SERIAL_REGISTERS Registers;
    SERIAL_RING Rx;
    SERIAL_LINE_CONTROL Line;
    SERIAL_CHARS Chars;
    SERIAL_HANDFLOW Flow;
    SERIALPERF_STATS Stats;
    ULONG Baud;
    ULONG Mask;
    ULONG Events;
    ULONG Errors;
    ULONG Received;
    ULONG AtTransmit;
    LONGLONG SentAt;
    PUCHAR Tx;
    ULONG Remaining;
    ULONG Burst;
    UCHAR Modem;
    UCHAR Control;
    UCHAR Fifo;
    UCHAR Escape;
    UCHAR Urgent;
    UCHAR FlowByte;
    BOOLEAN FifoCapable;
    BOOLEAN Breaking;
    BOOLEAN Paused;
    BOOLEAN Throttled;
    BOOLEAN SendFlow;
    BOOLEAN Immediate;
    BOOLEAN Counter;
    BOOLEAN Transmitting;
    BOOLEAN Enabled;
} SERIAL_ENGINE, *PSERIAL_ENGINE;

BOOLEAN SerialProbe(PSERIAL_ENGINE E);
VOID SerialRestore(PSERIAL_ENGINE E);
VOID SerialDisable(PSERIAL_ENGINE E);
BOOLEAN SerialService(PSERIAL_ENGINE E);
VOID SerialProgramLine(PSERIAL_ENGINE E);
VOID SerialModemChange(PSERIAL_ENGINE E);
VOID SerialFlow(PSERIAL_ENGINE E);
VOID SerialKick(PSERIAL_ENGINE E);
ULONG SerialHolds(PSERIAL_ENGINE E);
USHORT SerialDivisor(ULONG Rate);
BOOLEAN SerialPop(SERIAL_RING *Ring, PUCHAR Value);
BOOLEAN SerialPush(SERIAL_RING *Ring, UCHAR Value);
SERIAL_LIMITS SerialLimits(PSERIAL_TIMEOUTS T, ULONG Length, BOOLEAN Write);
LONGLONG SerialDeadline(LONGLONG Now, LONGLONG Delay);
