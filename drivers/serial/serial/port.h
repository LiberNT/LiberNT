/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device and queue state for a PnP serial port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "engine.h"

#define PORT_TAG 'traU'
#define PORT_BUFFER_SIZE 4096

typedef enum _PORT_QUEUE
{
    PortRead,
    PortWrite,
    PortWait,
    PortImmediate,
    PortRejected,
    PortQueues
} PORT_QUEUE;

typedef struct _PORT_REQUESTS
{
    LIST_ENTRY List;
    SERIAL_LIMITS Limits;
    LONGLONG End;
    LONGLONG Gap;
    BOOLEAN Active;
    BOOLEAN Counting;
} PORT_REQUESTS, *PPORT_REQUESTS;

typedef struct _SERIAL_PORT
{
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT Lower;
    IO_REMOVE_LOCK Remove;
    UNICODE_STRING Interface;
    WCHAR DeviceName[40];
    WCHAR LinkName[40];
    BOOLEAN Published;
    BOOLEAN Linked;
    BOOLEAN Registered;
    BOOLEAN Started;
    BOOLEAN PendingStop;
    BOOLEAN StoppedPower;
    BOOLEAN Closing;
    PFILE_OBJECT Owner;
    PKINTERRUPT Interrupt;
    KIRQL Irql;
    KSPIN_LOCK Lock;
    IO_CSQ Csq;
    PORT_REQUESTS Requests[PortQueues];
    KSPIN_LOCK CancelLock;
    LIST_ENTRY Cancelled;
    KDPC Work;
    KTIMER Timer;
    SERIAL_TIMEOUTS Timeouts;
    SERIAL_ENGINE Engine;
    PIO_WORKITEM WakeWork;
} SERIAL_PORT, *PSERIAL_PORT;

VOID SerialInitQueue(PSERIAL_PORT Port);
NTSTATUS SerialQueue(PSERIAL_PORT Port, PIRP Irp, PORT_QUEUE Queue);
VOID SerialAbort(PSERIAL_PORT Port, PORT_QUEUE Queue, NTSTATUS Status);
VOID SerialDrain(PSERIAL_PORT Port);
VOID SerialChangeMask(PSERIAL_PORT Port, ULONG Mask);
ULONG SerialOutstanding(PSERIAL_PORT Port);
NTSTATUS SerialControl(PSERIAL_PORT Port, PIRP Irp);
NTSTATUS SerialComplete(PSERIAL_PORT Port, PIRP Irp, NTSTATUS Status, ULONG_PTR Bytes);
