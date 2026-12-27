/*
 * PROJECT:     LiberNT serial driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serial port configuration, status and control requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.h"

static NTSTATUS
SerialBuffer(ULONG Code, ULONG Input, ULONG Output, PULONG Bytes)
{
    ULONG Need = 0;

    *Bytes = 0;
    switch (Code)
    {
        case IOCTL_SERIAL_GET_BAUD_RATE: *Bytes = sizeof(SERIAL_BAUD_RATE); break;
        case IOCTL_SERIAL_GET_CHARS: *Bytes = sizeof(SERIAL_CHARS); break;
        case IOCTL_SERIAL_GET_COMMSTATUS: *Bytes = sizeof(SERIAL_STATUS); break;
        case IOCTL_SERIAL_GET_HANDFLOW: *Bytes = sizeof(SERIAL_HANDFLOW); break;
        case IOCTL_SERIAL_GET_LINE_CONTROL: *Bytes = sizeof(SERIAL_LINE_CONTROL); break;
        case IOCTL_SERIAL_GET_PROPERTIES: *Bytes = sizeof(SERIAL_COMMPROP); break;
        case IOCTL_SERIAL_GET_STATS: *Bytes = sizeof(SERIALPERF_STATS); break;
        case IOCTL_SERIAL_GET_TIMEOUTS: *Bytes = sizeof(SERIAL_TIMEOUTS); break;
        case IOCTL_SERIAL_GET_DTRRTS:
        case IOCTL_SERIAL_GET_MODEM_CONTROL:
        case IOCTL_SERIAL_GET_MODEMSTATUS:
        case IOCTL_SERIAL_GET_WAIT_MASK:
        case IOCTL_SERIAL_CONFIG_SIZE:
        case IOCTL_SERIAL_WAIT_ON_MASK:
            *Bytes = sizeof(ULONG);
            break;
        case IOCTL_SERIAL_SET_BAUD_RATE: Need = sizeof(SERIAL_BAUD_RATE); break;
        case IOCTL_SERIAL_SET_CHARS: Need = sizeof(SERIAL_CHARS); break;
        case IOCTL_SERIAL_SET_HANDFLOW: Need = sizeof(SERIAL_HANDFLOW); break;
        case IOCTL_SERIAL_SET_LINE_CONTROL: Need = sizeof(SERIAL_LINE_CONTROL); break;
        case IOCTL_SERIAL_SET_QUEUE_SIZE: Need = sizeof(SERIAL_QUEUE_SIZE); break;
        case IOCTL_SERIAL_SET_TIMEOUTS: Need = sizeof(SERIAL_TIMEOUTS); break;
        case IOCTL_SERIAL_XOFF_COUNTER: Need = sizeof(SERIAL_XOFF_COUNTER); break;
        case IOCTL_SERIAL_SET_FIFO_CONTROL:
        case IOCTL_SERIAL_SET_MODEM_CONTROL:
        case IOCTL_SERIAL_SET_WAIT_MASK:
        case IOCTL_SERIAL_PURGE:
            Need = sizeof(ULONG);
            break;
        case IOCTL_SERIAL_IMMEDIATE_CHAR:
        case IOCTL_SERIAL_LSRMST_INSERT:
            Need = sizeof(UCHAR);
            break;
        case IOCTL_SERIAL_SET_BREAK_ON:
        case IOCTL_SERIAL_SET_BREAK_OFF:
        case IOCTL_SERIAL_SET_DTR:
        case IOCTL_SERIAL_CLR_DTR:
        case IOCTL_SERIAL_SET_RTS:
        case IOCTL_SERIAL_CLR_RTS:
        case IOCTL_SERIAL_SET_XON:
        case IOCTL_SERIAL_SET_XOFF:
        case IOCTL_SERIAL_CLEAR_STATS:
        case IOCTL_SERIAL_RESET_DEVICE:
            break;
        case IOCTL_SERIAL_GET_COMMCONFIG:
        case IOCTL_SERIAL_SET_COMMCONFIG:
        case IOCTL_SERIAL_APPLY_DEFAULT_CONFIGURATION:
        case IOCTL_SERIAL_SET_INTERVAL_TIMER_RESOLUTION:
        default:
            return STATUS_INVALID_PARAMETER;
    }
    return Input < Need || Output < *Bytes ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
}

static VOID
SerialProperties(PSERIAL_ENGINE E, PSERIAL_COMMPROP Prop)
{
    RtlZeroMemory(Prop, sizeof(*Prop));
    Prop->PacketLength = sizeof(*Prop);
    Prop->PacketVersion = 2;
    Prop->ServiceMask = SERIAL_SP_SERIALCOMM;
    Prop->MaxBaud = SERIAL_BAUD_USER;
    Prop->ProvSubType = SERIAL_SP_RS232;
    Prop->ProvCapabilities = SERIAL_PCF_DTRDSR | SERIAL_PCF_RTSCTS | SERIAL_PCF_CD | SERIAL_PCF_PARITY_CHECK |
                             SERIAL_PCF_XONXOFF | SERIAL_PCF_SETXCHAR | SERIAL_PCF_TOTALTIMEOUTS | SERIAL_PCF_INTTIMEOUTS;
    Prop->SettableParams = SERIAL_SP_PARITY | SERIAL_SP_BAUD | SERIAL_SP_DATABITS | SERIAL_SP_STOPBITS |
                           SERIAL_SP_HANDSHAKING | SERIAL_SP_PARITY_CHECK | SERIAL_SP_CARRIER_DETECT;
    Prop->SettableBaud = SERIAL_BAUD_075 | SERIAL_BAUD_110 | SERIAL_BAUD_134_5 | SERIAL_BAUD_150 |
                         SERIAL_BAUD_300 | SERIAL_BAUD_600 | SERIAL_BAUD_1200 | SERIAL_BAUD_1800 |
                         SERIAL_BAUD_2400 | SERIAL_BAUD_4800 | SERIAL_BAUD_7200 | SERIAL_BAUD_9600 |
                         SERIAL_BAUD_14400 | SERIAL_BAUD_19200 | SERIAL_BAUD_38400 | SERIAL_BAUD_56K |
                         SERIAL_BAUD_57600 | SERIAL_BAUD_115200 | SERIAL_BAUD_USER;
    Prop->SettableData = SERIAL_DATABITS_5 | SERIAL_DATABITS_6 | SERIAL_DATABITS_7 | SERIAL_DATABITS_8;
    Prop->SettableStopParity = SERIAL_STOPBITS_10 | SERIAL_STOPBITS_15 | SERIAL_STOPBITS_20 | SERIAL_PARITY_NONE |
                               SERIAL_PARITY_ODD | SERIAL_PARITY_EVEN | SERIAL_PARITY_MARK | SERIAL_PARITY_SPACE;
    Prop->CurrentRxQueue = E->Rx.Size;
}

static VOID
SerialSetPins(PSERIAL_ENGINE E, UCHAR Value)
{
    E->Control = Value;
    SerialWriteRegister(&E->Registers, UartControl, Value);
}

static NTSTATUS
SerialHandshake(PSERIAL_ENGINE E, PSERIAL_HANDFLOW Flow)
{
    ULONG Dtr = Flow->ControlHandShake & SERIAL_DTR_MASK;
    ULONG Rts = Flow->FlowReplace & SERIAL_RTS_MASK;
    UCHAR Pins = E->Control;

    if ((Flow->ControlHandShake & SERIAL_CONTROL_INVALID) || (Flow->FlowReplace & SERIAL_FLOW_INVALID) ||
        Dtr == SERIAL_DTR_MASK || (ULONG)Flow->XonLimit > E->Rx.Size || (ULONG)Flow->XoffLimit > E->Rx.Size ||
        (E->Escape && (Flow->FlowReplace & SERIAL_ERROR_CHAR)))
        return STATUS_INVALID_PARAMETER;
    if (Dtr != SERIAL_DTR_HANDSHAKE)
        Pins = (Pins & ~SERIAL_IOC_MCR_DTR) | (Dtr ? SERIAL_IOC_MCR_DTR : 0);
    if (Rts == 0 || Rts == SERIAL_RTS_CONTROL)
        Pins = (Pins & ~SERIAL_IOC_MCR_RTS) | (Rts ? SERIAL_IOC_MCR_RTS : 0);
    if (!(Flow->FlowReplace & SERIAL_AUTO_TRANSMIT))
        E->Paused = FALSE;
    if (!(Flow->FlowReplace & SERIAL_AUTO_RECEIVE))
        E->SendFlow = FALSE;
    E->Flow = *Flow;
    E->Throttled = FALSE;
    SerialSetPins(E, Pins);
    SerialFlow(E);
    return STATUS_SUCCESS;
}

static NTSTATUS
SerialPurge(PSERIAL_PORT Port, ULONG Flags)
{
    PSERIAL_ENGINE E = &Port->Engine;
    UCHAR Fifo = E->Fifo;

    if (!Flags || (Flags & ~(SERIAL_PURGE_RXABORT | SERIAL_PURGE_TXABORT | SERIAL_PURGE_RXCLEAR | SERIAL_PURGE_TXCLEAR)))
        return STATUS_INVALID_PARAMETER;
    if (Flags & SERIAL_PURGE_RXABORT)
        SerialAbort(Port, PortRead, STATUS_CANCELLED);
    if (Flags & SERIAL_PURGE_TXABORT)
    {
        SerialAbort(Port, PortWrite, STATUS_CANCELLED);
        SerialAbort(Port, PortImmediate, STATUS_CANCELLED);
    }
    if (Flags & SERIAL_PURGE_RXCLEAR)
    {
        E->Rx.Count = 0;
        E->Rx.Head = 0;
        Fifo |= SERIAL_IOC_FCR_RCVR_RESET;
    }
    if (Flags & SERIAL_PURGE_TXCLEAR)
        Fifo |= SERIAL_IOC_FCR_XMIT_RESET;
    if (Fifo != E->Fifo && (Fifo & SERIAL_IOC_FCR_FIFO_ENABLE))
        SerialWriteRegister(&E->Registers, UartInterrupt, Fifo);
    SerialFlow(E);
    return STATUS_SUCCESS;
}

static NTSTATUS
SerialSettings(PSERIAL_PORT Port, ULONG Code, PSERIAL_BASIC_SETTINGS Settings, PULONG Bytes)
{
    PSERIAL_ENGINE E = &Port->Engine;
    NTSTATUS Status;
    SERIAL_HANDFLOW Flow = {0};

    switch (Code)
    {
        case IOCTL_SERIAL_INTERNAL_BASIC_SETTINGS:
            Settings->HandFlow = E->Flow;
            Settings->Timeouts = Port->Timeouts;
            Settings->RxFifo = E->Fifo & (SERIAL_IOC_FCR_RCVR_TRIGGER_LSB | SERIAL_IOC_FCR_RCVR_TRIGGER_MSB);
            Settings->TxFifo = E->Burst;
            *Bytes = sizeof(*Settings);
            RtlZeroMemory(&Port->Timeouts, sizeof(Port->Timeouts));
            E->Fifo &= SERIAL_IOC_FCR_FIFO_ENABLE;
            E->Burst = 1;
            Status = SerialHandshake(E, &Flow);
            break;
        case IOCTL_SERIAL_INTERNAL_RESTORE_SETTINGS:
            if (!Settings->TxFifo || Settings->TxFifo > UART_FIFO_DEPTH)
                return STATUS_INVALID_PARAMETER;
            Status = SerialHandshake(E, &Settings->HandFlow);
            if (!NT_SUCCESS(Status))
                return Status;
            Port->Timeouts = Settings->Timeouts;
            E->Fifo = (E->Fifo & SERIAL_IOC_FCR_FIFO_ENABLE) | (Settings->RxFifo & 0xc0);
            E->Burst = Settings->TxFifo;
            break;
        case IOCTL_SERIAL_INTERNAL_CANCEL_WAIT_WAKE:
            return STATUS_SUCCESS;
        case IOCTL_SERIAL_INTERNAL_DO_WAIT_WAKE:
        default:
            return STATUS_NOT_SUPPORTED;
    }
    SerialWriteRegister(&E->Registers, UartInterrupt, E->Fifo);
    return Status;
}

static VOID
SerialResize(SERIAL_RING *Rx, ULONG Size, PUCHAR *Storage)
{
    ULONG First;

    if (Size <= Rx->Size)
        return;
    ASSERT(*Storage);
    ASSERT(Rx->Head < Rx->Size);
    ASSERT(Rx->Count <= Rx->Size);
    First = min(Rx->Count, Rx->Size - Rx->Head);
    RtlCopyMemory(*Storage, Rx->Data + Rx->Head, First);
    RtlCopyMemory(*Storage + First, Rx->Data, Rx->Count - First);
    PUCHAR Previous = Rx->Data;
    Rx->Data = *Storage;
    Rx->Head = 0;
    Rx->Size = Size;
    *Storage = Previous;
}

static NTSTATUS
SerialApply(PSERIAL_PORT Port, ULONG Code, PVOID Buffer, PUCHAR *Storage)
{
    PSERIAL_ENGINE E = &Port->Engine;
    PSERIAL_LINE_CONTROL Line = Buffer;
    PSERIAL_TIMEOUTS T = Buffer;
    PSERIAL_CHARS Chars = Buffer;
    PULONG Value = Buffer;

    ASSERT(KeGetCurrentIrql() == Port->Irql);
    ASSERT(!KeTestSpinLock(&Port->Lock));
    ASSERT(E->Enabled);
    switch (Code)
    {
        case IOCTL_SERIAL_SET_BAUD_RATE:
            if (!SerialDivisor(*Value))
                return STATUS_INVALID_PARAMETER;
            E->Baud = *Value;
            SerialProgramLine(E);
            break;
        case IOCTL_SERIAL_GET_BAUD_RATE:
            *Value = E->Baud;
            break;
        case IOCTL_SERIAL_SET_LINE_CONTROL:
            if (Line->WordLength < 5 || Line->WordLength > 8 || Line->Parity > SPACE_PARITY ||
                Line->StopBits > STOP_BITS_2 || (Line->StopBits == STOP_BITS_1_5 && Line->WordLength != 5) ||
                (Line->StopBits == STOP_BITS_2 && Line->WordLength == 5))
                return STATUS_INVALID_PARAMETER;
            E->Line = *Line;
            SerialProgramLine(E);
            break;
        case IOCTL_SERIAL_GET_LINE_CONTROL:
            *Line = E->Line;
            break;
        case IOCTL_SERIAL_SET_TIMEOUTS:
            if (T->ReadIntervalTimeout == MAXULONG && T->ReadTotalTimeoutMultiplier == MAXULONG &&
                T->ReadTotalTimeoutConstant == MAXULONG)
                return STATUS_INVALID_PARAMETER;
            Port->Timeouts = *T;
            break;
        case IOCTL_SERIAL_GET_TIMEOUTS:
            *T = Port->Timeouts;
            break;
        case IOCTL_SERIAL_SET_CHARS:
            if (E->Escape && (Chars->XonChar == E->Escape || Chars->XoffChar == E->Escape))
                return STATUS_INVALID_PARAMETER;
            E->Chars = *Chars;
            break;
        case IOCTL_SERIAL_GET_CHARS:
            *Chars = E->Chars;
            break;
        case IOCTL_SERIAL_SET_HANDFLOW:
            return SerialHandshake(E, Buffer);
        case IOCTL_SERIAL_GET_HANDFLOW:
            *(PSERIAL_HANDFLOW)Buffer = E->Flow;
            break;
        case IOCTL_SERIAL_SET_DTR:
        case IOCTL_SERIAL_CLR_DTR:
            if ((E->Flow.ControlHandShake & SERIAL_DTR_MASK) == SERIAL_DTR_HANDSHAKE)
                return STATUS_INVALID_PARAMETER;
            SerialSetPins(E, (E->Control & ~SERIAL_IOC_MCR_DTR) | (Code == IOCTL_SERIAL_SET_DTR ? SERIAL_IOC_MCR_DTR : 0));
            break;
        case IOCTL_SERIAL_SET_RTS:
        case IOCTL_SERIAL_CLR_RTS:
            if ((E->Flow.FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_HANDSHAKE)
                return STATUS_INVALID_PARAMETER;
            SerialSetPins(E, (E->Control & ~SERIAL_IOC_MCR_RTS) | (Code == IOCTL_SERIAL_SET_RTS ? SERIAL_IOC_MCR_RTS : 0));
            break;
        case IOCTL_SERIAL_GET_DTRRTS:
            *Value = E->Control & (SERIAL_DTR_STATE | SERIAL_RTS_STATE);
            break;
        case IOCTL_SERIAL_SET_BREAK_ON:
        case IOCTL_SERIAL_SET_BREAK_OFF:
            E->Breaking = Code == IOCTL_SERIAL_SET_BREAK_ON;
            SerialProgramLine(E);
            break;
        case IOCTL_SERIAL_SET_XON:
        case IOCTL_SERIAL_SET_XOFF:
            E->Paused = Code == IOCTL_SERIAL_SET_XOFF;
            break;
        case IOCTL_SERIAL_GET_MODEMSTATUS:
            SerialModemChange(E);
            *Value = E->Modem;
            break;
        case IOCTL_SERIAL_SET_MODEM_CONTROL:
            /* Windows 11 clears the five 16550 MCR bits even for a loopback request. */
            SerialSetPins(E, 0);
            break;
        case IOCTL_SERIAL_GET_MODEM_CONTROL:
            *Value = SerialReadRegister(&E->Registers, UartControl);
            break;
        case IOCTL_SERIAL_SET_FIFO_CONTROL:
            E->Fifo = E->FifoCapable ? (UCHAR)(*Value & ~(SERIAL_IOC_FCR_XMIT_RESET | SERIAL_IOC_FCR_RCVR_RESET)) : 0;
            SerialWriteRegister(&E->Registers, UartInterrupt, E->FifoCapable ? (UCHAR)*Value : 0);
            break;
        case IOCTL_SERIAL_SET_QUEUE_SIZE:
            SerialResize(&E->Rx, ((PSERIAL_QUEUE_SIZE)Buffer)->InSize, Storage);
            break;
        case IOCTL_SERIAL_SET_WAIT_MASK:
            if (*Value & ~(SERIAL_EV_EVENT2 * 2 - 1))
                return STATUS_INVALID_PARAMETER;
            SerialChangeMask(Port, *Value);
            break;
        case IOCTL_SERIAL_GET_WAIT_MASK:
            *Value = E->Mask;
            break;
        case IOCTL_SERIAL_PURGE:
            return SerialPurge(Port, *Value);
        case IOCTL_SERIAL_GET_STATS:
            *(PSERIALPERF_STATS)Buffer = E->Stats;
            break;
        case IOCTL_SERIAL_CLEAR_STATS:
            RtlZeroMemory(&E->Stats, sizeof(E->Stats));
            break;
        case IOCTL_SERIAL_GET_COMMSTATUS:
        {
            PSERIAL_STATUS Status = Buffer;

            RtlZeroMemory(Status, sizeof(*Status));
            Status->Errors = E->Errors;
            E->Errors = 0;
            Status->AmountInInQueue = E->Rx.Count;
            Status->AmountInOutQueue = SerialOutstanding(Port);
            Status->HoldReasons = SerialHolds(E);
            Status->WaitForImmediate = E->Immediate;
            break;
        }
        case IOCTL_SERIAL_GET_PROPERTIES:
            SerialProperties(E, Buffer);
            break;
        case IOCTL_SERIAL_CONFIG_SIZE:
            *Value = 0;
            break;
        case IOCTL_SERIAL_LSRMST_INSERT:
        {
            UCHAR Escape = *(PUCHAR)Buffer;

            if (Escape && ((E->Flow.FlowReplace & SERIAL_ERROR_CHAR) ||
                           Escape == E->Chars.XonChar || Escape == E->Chars.XoffChar))
                return STATUS_INVALID_PARAMETER;
            E->Escape = Escape;
            break;
        }
        case IOCTL_SERIAL_RESET_DEVICE:
            break;
        default:
            return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
SerialControl(PSERIAL_PORT Port, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG Input = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG Output = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    BOOLEAN Private = Stack->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    ULONG Bytes = 0;
    NTSTATUS Status;
    PUCHAR Storage = NULL;
    KIRQL Old, Sync;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Private)
    {
        if ((Code == IOCTL_SERIAL_INTERNAL_BASIC_SETTINGS && Output < sizeof(SERIAL_BASIC_SETTINGS)) ||
            (Code == IOCTL_SERIAL_INTERNAL_RESTORE_SETTINGS && Input < sizeof(SERIAL_BASIC_SETTINGS)))
            return SerialComplete(Port, Irp, STATUS_BUFFER_TOO_SMALL, 0);
    }
    else
    {
        Status = SerialBuffer(Code, Input, Output, &Bytes);
        if (!NT_SUCCESS(Status))
            return SerialComplete(Port, Irp, Status, 0);
    }
    if ((Input || Output) && !Buffer)
        return SerialComplete(Port, Irp, STATUS_INVALID_PARAMETER, 0);
    if (!Private)
    {
        if (Code == IOCTL_SERIAL_WAIT_ON_MASK)
            return SerialQueue(Port, Irp, PortWait);
        if (Code == IOCTL_SERIAL_IMMEDIATE_CHAR)
            return SerialQueue(Port, Irp, PortImmediate);
        if (Code == IOCTL_SERIAL_XOFF_COUNTER)
        {
            if (((PSERIAL_XOFF_COUNTER)Buffer)->Counter <= 0)
                return SerialComplete(Port, Irp, STATUS_INVALID_PARAMETER, 0);
            return SerialQueue(Port, Irp, PortWrite);
        }
        if (Code == IOCTL_SERIAL_SET_QUEUE_SIZE)
        {
            ULONG Size = ((PSERIAL_QUEUE_SIZE)Buffer)->InSize;
            ULONG Current;

            KeAcquireSpinLock(&Port->Lock, &Old);
            Current = Port->Engine.Rx.Size;
            KeReleaseSpinLock(&Port->Lock, Old);
            if (Size > Current)
            {
                if (Size > MAXLONG)
                    return SerialComplete(Port, Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
                Storage = ExAllocatePoolWithTag(NonPagedPoolNx, Size, PORT_TAG);
                if (!Storage)
                    return SerialComplete(Port, Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
            }
        }
    }
    KeAcquireSpinLock(&Port->Lock, &Old);
    if (!Port->Started || Port->StoppedPower || !Port->Owner || Port->Closing ||
        (Stack->FileObject && Port->Owner != Stack->FileObject))
        Status = STATUS_DEVICE_NOT_READY;
    else
    {
        Sync = KeAcquireInterruptSpinLock(Port->Interrupt);
        if (Private)
            Status = SerialSettings(Port, Code, Buffer, &Bytes);
        else
            Status = SerialApply(Port, Code, Buffer, &Storage);
        SerialFlow(&Port->Engine);
        KeReleaseInterruptSpinLock(Port->Interrupt, Sync);
        if (!Private && (Code == IOCTL_SERIAL_PURGE || Code == IOCTL_SERIAL_SET_WAIT_MASK ||
                         Code == IOCTL_SERIAL_GET_MODEMSTATUS))
            KeInsertQueueDpc(&Port->Work, NULL, NULL);
    }
    KeReleaseSpinLock(&Port->Lock, Old);
    if (Storage)
        ExFreePoolWithTag(Storage, PORT_TAG);
    if (!Private && (Code == IOCTL_SERIAL_PURGE || Code == IOCTL_SERIAL_SET_WAIT_MASK))
        SerialDrain(Port);
    return SerialComplete(Port, Irp, Status, NT_SUCCESS(Status) ? Bytes : 0);
}
