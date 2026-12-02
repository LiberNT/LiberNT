/*
 * PROJECT:     LiberNT Broadcom BCM7271 UART driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SerCx2 controller driver for the BCM7271-style UART of the BCM2712
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include <SerCx.h>
#include <reshub.h>

#define NDEBUG
#include <debug.h>

#define BCMUART_TAG             'tUcB'
#define BCMUART_SIZE            0x20
#define BCMUART_CLOCK_HZ        96000000
#define BCMUART_TX_LOAD         16
#define BCMUART_FIFO_DEPTH      32
#define BCMUART_RX_RING_SIZE    4096
#define BCMUART_DEFAULT_BAUD    115200

#define BCMUART_RBR             0x00
#define BCMUART_THR             0x00
#define BCMUART_DLL             0x00
#define BCMUART_IER             0x04
#define BCMUART_DLH             0x04
#define BCMUART_IIR             0x08
#define BCMUART_FCR             0x08
#define BCMUART_LCR             0x0C
#define BCMUART_MCR             0x10
#define BCMUART_LSR             0x14
#define BCMUART_MSR             0x18

#define BCMUART_IER_RDI         0x01
#define BCMUART_IER_THRI        0x02
#define BCMUART_IER_RLSI        0x04
#define BCMUART_IER_RX          (BCMUART_IER_RDI | BCMUART_IER_RLSI)

#define BCMUART_IIR_NO_INT      0x01
#define BCMUART_IIR_ID_MASK     0x0E
#define BCMUART_IIR_THRE        0x02

#define BCMUART_FCR_ENABLE      0x01
#define BCMUART_FCR_CLEAR_RX    0x02
#define BCMUART_FCR_CLEAR_TX    0x04
#define BCMUART_FCR_RX_TRIG     0x40

#define BCMUART_LCR_STOP        0x04
#define BCMUART_LCR_PARITY      0x08
#define BCMUART_LCR_EVEN        0x10
#define BCMUART_LCR_STICK       0x20
#define BCMUART_LCR_BREAK       0x40
#define BCMUART_LCR_DLAB        0x80

#define BCMUART_MCR_DTR         0x01
#define BCMUART_MCR_RTS         0x02
#define BCMUART_MCR_OUT2        0x08
#define BCMUART_MCR_AFE         0x20

#define BCMUART_LSR_DR          0x01
#define BCMUART_LSR_THRE        0x20
#define BCMUART_LSR_TEMT        0x40

typedef struct _BCMUART
{
    WDFDEVICE Device;
    PUCHAR Base;
    ULONG Length;
    ULONG64 PhysicalBase;
    WDFINTERRUPT Interrupt;
    SERCX2PIORECEIVE PioReceive;
    SERCX2PIOTRANSMIT PioTransmit;
    WDFTIMER DrainTimer;
    ULONG BaudRate;
    SERIAL_LINE_CONTROL LineControl;
    SERIAL_HANDFLOW HandFlow;
    SERIAL_CHARS Chars;
    UCHAR Ier;
    UCHAR Mcr;
    UCHAR Lcr;
    BOOLEAN RxPending;
    BOOLEAN RxNotify;
    BOOLEAN TxPending;
    BOOLEAN Draining;
    ULONG RxHead;
    ULONG RxCount;
    UCHAR RxRing[BCMUART_RX_RING_SIZE];
} BCMUART, *PBCMUART;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BCMUART, BcmUartGetContext)

typedef struct _BCMUART_PIO
{
    PBCMUART Uart;
} BCMUART_PIO, *PBCMUART_PIO;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BCMUART_PIO, BcmUartGetPio)

#pragma pack(push, 1)
typedef struct _BCMUART_ACPI_UART_DESCRIPTOR
{
    UCHAR Tag;
    USHORT Length;
    UCHAR RevisionId;
    UCHAR ResourceSourceIndex;
    UCHAR SerialBusType;
    UCHAR GeneralFlags;
    USHORT TypeSpecificFlags;
    UCHAR TypeSpecificRevisionId;
    USHORT TypeDataLength;
    ULONG BaudRate;
    USHORT RxFifoSize;
    USHORT TxFifoSize;
    UCHAR Parity;
    UCHAR SerialLinesEnabled;
} BCMUART_ACPI_UART_DESCRIPTOR, *PBCMUART_ACPI_UART_DESCRIPTOR;
#pragma pack(pop)

#define BCMUART_ACPI_SERIAL_BUS_TAG     0x8E
#define BCMUART_ACPI_SERIAL_BUS_UART    3

static
UCHAR
BcmUartRead(
    _In_ PBCMUART Uart,
    _In_ ULONG Register)
{
    ASSERT(Register < BCMUART_SIZE);
    return (UCHAR)READ_REGISTER_ULONG((PULONG)(Uart->Base + Register));
}

static
VOID
BcmUartWrite(
    _In_ PBCMUART Uart,
    _In_ ULONG Register,
    _In_ UCHAR Value)
{
    ASSERT(Register < BCMUART_SIZE);
    WRITE_REGISTER_ULONG((PULONG)(Uart->Base + Register), Value);
}

static
VOID
BcmUartSetIer(
    _In_ PBCMUART Uart,
    _In_ UCHAR Set,
    _In_ UCHAR Clear)
{
    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->Ier = (UCHAR)((Uart->Ier & ~Clear) | Set);
    BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
VOID
BcmUartDrainRx(
    _In_ PBCMUART Uart)
{
    UCHAR Data;

    while (BcmUartRead(Uart, BCMUART_LSR) & BCMUART_LSR_DR)
    {
        Data = BcmUartRead(Uart, BCMUART_RBR);
        if (Uart->RxCount < BCMUART_RX_RING_SIZE)
        {
            Uart->RxRing[(Uart->RxHead + Uart->RxCount) % BCMUART_RX_RING_SIZE] = Data;
            Uart->RxCount++;
        }
    }
    ASSERT(Uart->RxHead < BCMUART_RX_RING_SIZE);
    ASSERT(Uart->RxCount <= BCMUART_RX_RING_SIZE);
}

static
NTSTATUS
BcmUartProgramLine(
    _In_ PBCMUART Uart,
    _In_ ULONG BaudRate,
    _In_ PSERIAL_LINE_CONTROL LineControl)
{
    ULONG Divisor, Actual;
    UCHAR Lcr;

    if (!BaudRate)
        return STATUS_INVALID_PARAMETER;
    Divisor = (BCMUART_CLOCK_HZ + 8 * BaudRate) / (16 * BaudRate);
    if (!Divisor || Divisor > 0xFFFF)
        return STATUS_NOT_SUPPORTED;
    Actual = BCMUART_CLOCK_HZ / (16 * Divisor);
    if ((Actual > BaudRate ? Actual - BaudRate : BaudRate - Actual) > BaudRate / 33)
        return STATUS_NOT_SUPPORTED;
    if (LineControl->WordLength < 5 || LineControl->WordLength > 8 ||
        LineControl->StopBits > STOP_BITS_2 || LineControl->Parity > SPACE_PARITY ||
        (LineControl->StopBits == STOP_BITS_1_5 && LineControl->WordLength != 5))
        return STATUS_INVALID_PARAMETER;

    Lcr = (UCHAR)(LineControl->WordLength - 5);
    if (LineControl->StopBits != STOP_BIT_1)
        Lcr |= BCMUART_LCR_STOP;
    switch (LineControl->Parity)
    {
        case ODD_PARITY:   Lcr |= BCMUART_LCR_PARITY; break;
        case EVEN_PARITY:  Lcr |= BCMUART_LCR_PARITY | BCMUART_LCR_EVEN; break;
        case MARK_PARITY:  Lcr |= BCMUART_LCR_PARITY | BCMUART_LCR_STICK; break;
        case SPACE_PARITY: Lcr |= BCMUART_LCR_PARITY | BCMUART_LCR_EVEN | BCMUART_LCR_STICK; break;
        default: break;
    }
    Lcr |= Uart->Lcr & BCMUART_LCR_BREAK;

    WdfInterruptAcquireLock(Uart->Interrupt);
    BcmUartWrite(Uart, BCMUART_LCR, Lcr | BCMUART_LCR_DLAB);
    BcmUartWrite(Uart, BCMUART_DLL, (UCHAR)Divisor);
    BcmUartWrite(Uart, BCMUART_DLH, (UCHAR)(Divisor >> 8));
    BcmUartWrite(Uart, BCMUART_LCR, Lcr);
    BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);

    Uart->Lcr = Lcr;
    Uart->BaudRate = BaudRate;
    Uart->LineControl = *LineControl;
    return STATUS_SUCCESS;
}

static
VOID
BcmUartProgramHandFlow(
    _In_ PBCMUART Uart,
    _In_ PSERIAL_HANDFLOW HandFlow)
{
    UCHAR Mcr = Uart->Mcr & ~(BCMUART_MCR_AFE | BCMUART_MCR_RTS | BCMUART_MCR_DTR);

    if ((HandFlow->ControlHandShake & SERIAL_CTS_HANDSHAKE) &&
        (HandFlow->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_HANDSHAKE)
        Mcr |= BCMUART_MCR_AFE | BCMUART_MCR_RTS;
    else if ((HandFlow->FlowReplace & SERIAL_RTS_MASK) == SERIAL_RTS_CONTROL)
        Mcr |= BCMUART_MCR_RTS;
    if ((HandFlow->ControlHandShake & SERIAL_DTR_MASK) == SERIAL_DTR_CONTROL)
        Mcr |= BCMUART_MCR_DTR;
    Uart->Mcr = Mcr;
    Uart->HandFlow = *HandFlow;
    BcmUartWrite(Uart, BCMUART_MCR, Mcr);
}

static
VOID
BcmUartResetHardware(
    _In_ PBCMUART Uart)
{
    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->Ier = 0;
    Uart->RxPending = FALSE;
    Uart->RxNotify = FALSE;
    Uart->TxPending = FALSE;
    Uart->RxHead = 0;
    Uart->RxCount = 0;
    BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    BcmUartWrite(Uart, BCMUART_FCR, BCMUART_FCR_ENABLE | BCMUART_FCR_CLEAR_RX | BCMUART_FCR_CLEAR_TX);
    BcmUartWrite(Uart, BCMUART_FCR, BCMUART_FCR_ENABLE | BCMUART_FCR_RX_TRIG);
    (VOID)BcmUartRead(Uart, BCMUART_LSR);
    (VOID)BcmUartRead(Uart, BCMUART_RBR);
    (VOID)BcmUartRead(Uart, BCMUART_IIR);
    (VOID)BcmUartRead(Uart, BCMUART_MSR);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
NTSTATUS
BcmUartApplyDefaults(
    _In_ PBCMUART Uart)
{
    SERIAL_LINE_CONTROL LineControl = { STOP_BIT_1, NO_PARITY, 8 };
    SERIAL_HANDFLOW HandFlow;

    RtlZeroMemory(&HandFlow, sizeof(HandFlow));
    HandFlow.ControlHandShake = SERIAL_DTR_CONTROL;
    HandFlow.FlowReplace = SERIAL_RTS_CONTROL;
    BcmUartProgramHandFlow(Uart, &HandFlow);
    return BcmUartProgramLine(Uart, BCMUART_DEFAULT_BAUD, &LineControl);
}

static
NTSTATUS
BcmUartEvtApplyConfig(
    _In_ WDFDEVICE Device,
    _In_ PVOID ConnectionParameters)
{
    PBCMUART Uart = BcmUartGetContext(Device);
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties = ConnectionParameters;
    PBCMUART_ACPI_UART_DESCRIPTOR Descriptor;
    SERIAL_LINE_CONTROL LineControl;
    SERIAL_HANDFLOW HandFlow;
    USHORT Flags;

    if (!Properties || Properties->PropertiesLength < sizeof(*Descriptor))
        return STATUS_INVALID_PARAMETER;
    Descriptor = (PBCMUART_ACPI_UART_DESCRIPTOR)Properties->ConnectionProperties;
    if (Descriptor->Tag != BCMUART_ACPI_SERIAL_BUS_TAG || Descriptor->SerialBusType != BCMUART_ACPI_SERIAL_BUS_UART)
        return STATUS_NOT_SUPPORTED;

    Flags = Descriptor->TypeSpecificFlags;
    LineControl.WordLength = (UCHAR)(5 + ((Flags >> 4) & 7));
    LineControl.StopBits = ((Flags >> 2) & 3) == 3 ? STOP_BITS_2 : (((Flags >> 2) & 3) == 2 ? STOP_BITS_1_5 : STOP_BIT_1);
    switch (Descriptor->Parity)
    {
        case 1:  LineControl.Parity = EVEN_PARITY; break;
        case 2:  LineControl.Parity = ODD_PARITY; break;
        case 3:  LineControl.Parity = MARK_PARITY; break;
        case 4:  LineControl.Parity = SPACE_PARITY; break;
        default: LineControl.Parity = NO_PARITY; break;
    }
    RtlZeroMemory(&HandFlow, sizeof(HandFlow));
    if ((Flags & 3) == 1)
    {
        HandFlow.ControlHandShake = SERIAL_CTS_HANDSHAKE;
        HandFlow.FlowReplace = SERIAL_RTS_HANDSHAKE;
    }
    else
    {
        HandFlow.FlowReplace = SERIAL_RTS_CONTROL;
    }
    BcmUartProgramHandFlow(Uart, &HandFlow);
    return BcmUartProgramLine(Uart, Descriptor->BaudRate ? Descriptor->BaudRate : BCMUART_DEFAULT_BAUD, &LineControl);
}

static
NTSTATUS
BcmUartEvtControl(
    _In_ WDFDEVICE Device,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode)
{
    PBCMUART Uart = BcmUartGetContext(Device);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;
    PVOID Buffer;

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    switch (IoControlCode)
    {
        case IOCTL_SERIAL_SET_BAUD_RATE:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &Buffer, NULL);
            if (NT_SUCCESS(Status))
                Status = BcmUartProgramLine(Uart, ((PSERIAL_BAUD_RATE)Buffer)->BaudRate, &Uart->LineControl);
            break;

        case IOCTL_SERIAL_GET_BAUD_RATE:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                ((PSERIAL_BAUD_RATE)Buffer)->BaudRate = Uart->BaudRate;
                Information = sizeof(SERIAL_BAUD_RATE);
            }
            break;

        case IOCTL_SERIAL_SET_LINE_CONTROL:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &Buffer, NULL);
            if (NT_SUCCESS(Status))
                Status = BcmUartProgramLine(Uart, Uart->BaudRate, Buffer);
            break;

        case IOCTL_SERIAL_GET_LINE_CONTROL:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                *(PSERIAL_LINE_CONTROL)Buffer = Uart->LineControl;
                Information = sizeof(SERIAL_LINE_CONTROL);
            }
            break;

        case IOCTL_SERIAL_SET_HANDFLOW:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_HANDFLOW), &Buffer, NULL);
            if (NT_SUCCESS(Status))
                BcmUartProgramHandFlow(Uart, Buffer);
            break;

        case IOCTL_SERIAL_GET_HANDFLOW:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_HANDFLOW), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                *(PSERIAL_HANDFLOW)Buffer = Uart->HandFlow;
                Information = sizeof(SERIAL_HANDFLOW);
            }
            break;

        case IOCTL_SERIAL_SET_CHARS:
            Status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_CHARS), &Buffer, NULL);
            if (NT_SUCCESS(Status))
                Uart->Chars = *(PSERIAL_CHARS)Buffer;
            break;

        case IOCTL_SERIAL_GET_CHARS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_CHARS), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                *(PSERIAL_CHARS)Buffer = Uart->Chars;
                Information = sizeof(SERIAL_CHARS);
            }
            break;

        case IOCTL_SERIAL_SET_DTR:
        case IOCTL_SERIAL_CLR_DTR:
        case IOCTL_SERIAL_SET_RTS:
        case IOCTL_SERIAL_CLR_RTS:
        {
            UCHAR Bit = (IoControlCode == IOCTL_SERIAL_SET_DTR || IoControlCode == IOCTL_SERIAL_CLR_DTR) ?
                        BCMUART_MCR_DTR : BCMUART_MCR_RTS;

            if (IoControlCode == IOCTL_SERIAL_SET_DTR || IoControlCode == IOCTL_SERIAL_SET_RTS)
                Uart->Mcr |= Bit;
            else
                Uart->Mcr &= ~Bit;
            BcmUartWrite(Uart, BCMUART_MCR, Uart->Mcr);
            break;
        }

        case IOCTL_SERIAL_GET_DTRRTS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                *(PULONG)Buffer = ((Uart->Mcr & BCMUART_MCR_DTR) ? SERIAL_DTR_STATE : 0) |
                                  ((Uart->Mcr & BCMUART_MCR_RTS) ? SERIAL_RTS_STATE : 0);
                Information = sizeof(ULONG);
            }
            break;

        case IOCTL_SERIAL_GET_MODEMSTATUS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                *(PULONG)Buffer = BcmUartRead(Uart, BCMUART_MSR);
                Information = sizeof(ULONG);
            }
            break;

        case IOCTL_SERIAL_SET_BREAK_ON:
        case IOCTL_SERIAL_SET_BREAK_OFF:
            if (IoControlCode == IOCTL_SERIAL_SET_BREAK_ON)
                Uart->Lcr |= BCMUART_LCR_BREAK;
            else
                Uart->Lcr &= ~BCMUART_LCR_BREAK;
            BcmUartWrite(Uart, BCMUART_LCR, Uart->Lcr);
            break;

        case IOCTL_SERIAL_GET_COMMSTATUS:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_STATUS), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                RtlZeroMemory(Buffer, sizeof(SERIAL_STATUS));
                Information = sizeof(SERIAL_STATUS);
            }
            break;

        case IOCTL_SERIAL_GET_PROPERTIES:
            Status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_COMMPROP), &Buffer, NULL);
            if (NT_SUCCESS(Status))
            {
                PSERIAL_COMMPROP Properties = Buffer;

                RtlZeroMemory(Properties, sizeof(*Properties));
                Properties->PacketLength = sizeof(*Properties);
                Properties->PacketVersion = 2;
                Properties->ServiceMask = SERIAL_SP_SERIALCOMM;
                Properties->MaxTxQueue = BCMUART_FIFO_DEPTH;
                Properties->MaxRxQueue = BCMUART_FIFO_DEPTH;
                Properties->MaxBaud = SERIAL_BAUD_USER;
                Properties->ProvSubType = SERIAL_SP_RS232;
                Properties->ProvCapabilities = SERIAL_PCF_DTRDSR | SERIAL_PCF_RTSCTS | SERIAL_PCF_TOTALTIMEOUTS |
                                               SERIAL_PCF_INTTIMEOUTS | SERIAL_PCF_PARITY_CHECK;
                Properties->SettableParams = SERIAL_SP_PARITY | SERIAL_SP_BAUD | SERIAL_SP_DATABITS |
                                             SERIAL_SP_STOPBITS | SERIAL_SP_HANDSHAKING;
                Properties->SettableBaud = SERIAL_BAUD_USER | SERIAL_BAUD_9600 | SERIAL_BAUD_19200 |
                                           SERIAL_BAUD_38400 | SERIAL_BAUD_57600 | SERIAL_BAUD_115200;
                Properties->SettableData = SERIAL_DATABITS_5 | SERIAL_DATABITS_6 | SERIAL_DATABITS_7 | SERIAL_DATABITS_8;
                Properties->SettableStopParity = SERIAL_STOPBITS_10 | SERIAL_STOPBITS_15 | SERIAL_STOPBITS_20 |
                                                 SERIAL_PARITY_NONE | SERIAL_PARITY_ODD | SERIAL_PARITY_EVEN |
                                                 SERIAL_PARITY_MARK | SERIAL_PARITY_SPACE;
                Properties->CurrentTxQueue = BCMUART_FIFO_DEPTH;
                Properties->CurrentRxQueue = BCMUART_FIFO_DEPTH;
                Information = sizeof(*Properties);
            }
            break;

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    WdfRequestCompleteWithInformation(Request, Status, Information);
    return Status;
}

static
VOID
BcmUartEvtPurgeFifos(
    _In_ WDFDEVICE Device,
    _In_ BOOLEAN PurgeRxFifo,
    _In_ BOOLEAN PurgeTxFifo)
{
    PBCMUART Uart = BcmUartGetContext(Device);
    UCHAR Fcr = BCMUART_FCR_ENABLE | BCMUART_FCR_RX_TRIG;

    if (PurgeRxFifo)
        Fcr |= BCMUART_FCR_CLEAR_RX;
    if (PurgeTxFifo)
        Fcr |= BCMUART_FCR_CLEAR_TX;
    WdfInterruptAcquireLock(Uart->Interrupt);
    BcmUartWrite(Uart, BCMUART_FCR, Fcr);
    if (PurgeRxFifo)
    {
        Uart->RxHead = 0;
        Uart->RxCount = 0;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
NTSTATUS
BcmUartEvtFileOpen(
    _In_ WDFDEVICE Device)
{
    PBCMUART Uart = BcmUartGetContext(Device);
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Uart->BaudRate)
        Status = BcmUartApplyDefaults(Uart);
    if (!NT_SUCCESS(Status))
        return Status;
    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->RxHead = 0;
    Uart->RxCount = 0;
    Uart->RxNotify = FALSE;
    Uart->Ier |= BCMUART_IER_RX;
    BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);
    return STATUS_SUCCESS;
}

static
VOID
BcmUartEvtFileClose(
    _In_ WDFDEVICE Device)
{
    PBCMUART Uart = BcmUartGetContext(Device);

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->RxNotify = FALSE;
    WdfInterruptReleaseLock(Uart->Interrupt);
    BcmUartSetIer(Uart, 0, BCMUART_IER_RX | BCMUART_IER_THRI);
    Uart->BaudRate = 0;
}

static
ULONG
BcmUartEvtPioReceiveReadBuffer(
    _In_ SERCX2PIORECEIVE PioReceive,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PBCMUART Uart = BcmUartGetPio(PioReceive)->Uart;
    ULONG Read = 0;

    WdfInterruptAcquireLock(Uart->Interrupt);
    BcmUartDrainRx(Uart);
    while (Read < Length && Uart->RxCount)
    {
        Buffer[Read++] = Uart->RxRing[Uart->RxHead];
        Uart->RxHead = (Uart->RxHead + 1) % BCMUART_RX_RING_SIZE;
        Uart->RxCount--;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);
    return Read;
}

static
VOID
BcmUartEvtPioReceiveEnableReady(
    _In_ SERCX2PIORECEIVE PioReceive)
{
    PBCMUART Uart = BcmUartGetPio(PioReceive)->Uart;

    WdfInterruptAcquireLock(Uart->Interrupt);
    BcmUartDrainRx(Uart);
    if (Uart->RxCount)
    {
        Uart->RxPending = TRUE;
        WdfInterruptQueueDpcForIsr(Uart->Interrupt);
    }
    else
    {
        Uart->RxNotify = TRUE;
    }
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
BOOLEAN
BcmUartEvtPioReceiveCancelReady(
    _In_ SERCX2PIORECEIVE PioReceive)
{
    PBCMUART Uart = BcmUartGetPio(PioReceive)->Uart;
    BOOLEAN Cancelled;

    WdfInterruptAcquireLock(Uart->Interrupt);
    Cancelled = Uart->RxNotify;
    Uart->RxNotify = FALSE;
    WdfInterruptReleaseLock(Uart->Interrupt);
    return Cancelled;
}

static
ULONG
BcmUartEvtPioTransmitWriteBuffer(
    _In_ SERCX2PIOTRANSMIT PioTransmit,
    _In_reads_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PBCMUART Uart = BcmUartGetPio(PioTransmit)->Uart;
    ULONG Space, Written = 0;

    Space = (BcmUartRead(Uart, BCMUART_LSR) & BCMUART_LSR_THRE) ? BCMUART_TX_LOAD : 0;
    while (Written < Length && Written < Space)
        BcmUartWrite(Uart, BCMUART_THR, Buffer[Written++]);
    return Written;
}

static
VOID
BcmUartEvtPioTransmitEnableReady(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PBCMUART Uart = BcmUartGetPio(PioTransmit)->Uart;

    WdfInterruptAcquireLock(Uart->Interrupt);
    Uart->TxPending = FALSE;
    Uart->Ier |= BCMUART_IER_THRI;
    BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);
}

static
BOOLEAN
BcmUartEvtPioTransmitCancelReady(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PBCMUART Uart = BcmUartGetPio(PioTransmit)->Uart;
    BOOLEAN Cancelled;

    WdfInterruptAcquireLock(Uart->Interrupt);
    Cancelled = (Uart->Ier & BCMUART_IER_THRI) != 0;
    Uart->Ier &= ~BCMUART_IER_THRI;
    BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    WdfInterruptReleaseLock(Uart->Interrupt);
    return Cancelled;
}

static
VOID
BcmUartEvtDrainTimer(
    _In_ WDFTIMER Timer)
{
    PBCMUART Uart = BcmUartGetContext(WdfTimerGetParentObject(Timer));

    if (!Uart->Draining)
        return;
    if (BcmUartRead(Uart, BCMUART_LSR) & BCMUART_LSR_TEMT)
    {
        Uart->Draining = FALSE;
        SerCx2PioTransmitDrainFifoComplete(Uart->PioTransmit);
        return;
    }
    WdfTimerStart(Timer, WDF_REL_TIMEOUT_IN_MS(1));
}

static
VOID
BcmUartEvtPioTransmitDrainFifo(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PBCMUART Uart = BcmUartGetPio(PioTransmit)->Uart;

    Uart->Draining = TRUE;
    WdfTimerStart(Uart->DrainTimer, 0);
}

static
BOOLEAN
BcmUartEvtPioTransmitCancelDrainFifo(
    _In_ SERCX2PIOTRANSMIT PioTransmit)
{
    PBCMUART Uart = BcmUartGetPio(PioTransmit)->Uart;
    BOOLEAN Cancelled = Uart->Draining;

    Uart->Draining = FALSE;
    WdfTimerStop(Uart->DrainTimer, FALSE);
    return Cancelled;
}

static
VOID
BcmUartEvtPioTransmitPurgeFifo(
    _In_ SERCX2PIOTRANSMIT PioTransmit,
    _In_ ULONG BytesAlreadyTransmittedToFifo)
{
    PBCMUART Uart = BcmUartGetPio(PioTransmit)->Uart;

    UNREFERENCED_PARAMETER(BytesAlreadyTransmittedToFifo);
    BcmUartWrite(Uart, BCMUART_FCR, BCMUART_FCR_ENABLE | BCMUART_FCR_RX_TRIG | BCMUART_FCR_CLEAR_TX);
    SerCx2PioTransmitPurgeFifoComplete(PioTransmit, 0);
}

static
BOOLEAN
BcmUartEvtInterruptIsr(
    _In_ WDFINTERRUPT Interrupt,
    _In_ ULONG MessageId)
{
    PBCMUART Uart = BcmUartGetContext(WdfInterruptGetDevice(Interrupt));
    BOOLEAN Claimed = FALSE;
    UCHAR Iir;

    UNREFERENCED_PARAMETER(MessageId);
    for (;;)
    {
        Iir = BcmUartRead(Uart, BCMUART_IIR);
        if (Iir & BCMUART_IIR_NO_INT)
            break;
        Claimed = TRUE;
        switch (Iir & BCMUART_IIR_ID_MASK)
        {
            case BCMUART_IIR_THRE:
                Uart->Ier &= ~BCMUART_IER_THRI;
                Uart->TxPending = TRUE;
                break;
            case 0x00:
                (VOID)BcmUartRead(Uart, BCMUART_MSR);
                break;
            default:
                BcmUartDrainRx(Uart);
                (VOID)BcmUartRead(Uart, BCMUART_LSR);
                if (Uart->RxCount && Uart->RxNotify)
                {
                    Uart->RxNotify = FALSE;
                    Uart->RxPending = TRUE;
                }
                break;
        }
        BcmUartWrite(Uart, BCMUART_IER, Uart->Ier);
    }
    if (Uart->RxPending || Uart->TxPending)
        WdfInterruptQueueDpcForIsr(Interrupt);
    return Claimed;
}

static
VOID
BcmUartEvtInterruptDpc(
    _In_ WDFINTERRUPT Interrupt,
    _In_ WDFOBJECT AssociatedObject)
{
    PBCMUART Uart = BcmUartGetContext(WdfInterruptGetDevice(Interrupt));
    BOOLEAN Rx, Tx;

    UNREFERENCED_PARAMETER(AssociatedObject);
    WdfInterruptAcquireLock(Interrupt);
    Rx = Uart->RxPending;
    Tx = Uart->TxPending;
    Uart->RxPending = FALSE;
    Uart->TxPending = FALSE;
    WdfInterruptReleaseLock(Interrupt);
    if (Rx)
        SerCx2PioReceiveReady(Uart->PioReceive);
    if (Tx)
        SerCx2PioTransmitReady(Uart->PioTransmit);
}

static
NTSTATUS
BcmUartEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PBCMUART Uart = BcmUartGetContext(Device);
    ULONG Index;

    UNREFERENCED_PARAMETER(ResourcesRaw);
    for (Index = 0; Index < WdfCmResourceListGetCount(ResourcesTranslated); Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);

        if (!Resource || Resource->Type != CmResourceTypeMemory || Uart->Base)
            continue;
        if (Resource->u.Memory.Length < BCMUART_SIZE)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Uart->PhysicalBase = (ULONG64)Resource->u.Memory.Start.QuadPart;
        Uart->Base = MmMapIoSpace(Resource->u.Memory.Start, Resource->u.Memory.Length, MmNonCached);
        if (!Uart->Base)
            return STATUS_INSUFFICIENT_RESOURCES;
        Uart->Length = Resource->u.Memory.Length;
    }
    return Uart->Base ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static
NTSTATUS
BcmUartEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PBCMUART Uart = BcmUartGetContext(Device);

    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (Uart->Base)
        MmUnmapIoSpace(Uart->Base, Uart->Length);
    Uart->Base = NULL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
BcmUartEvtD0Entry(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE PreviousState)
{
    PBCMUART Uart = BcmUartGetContext(Device);

    UNREFERENCED_PARAMETER(PreviousState);
    ASSERT(Uart->Base != NULL);
    Uart->Mcr = BCMUART_MCR_OUT2;
    BcmUartWrite(Uart, BCMUART_MCR, Uart->Mcr);
    BcmUartResetHardware(Uart);
    DPRINT1("BCM7271UART: %I64x ready, %lu Hz clock\n", Uart->PhysicalBase, (ULONG)BCMUART_CLOCK_HZ);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BcmUartEvtD0Exit(
    _In_ WDFDEVICE Device,
    _In_ WDF_POWER_DEVICE_STATE TargetState)
{
    PBCMUART Uart = BcmUartGetContext(Device);

    UNREFERENCED_PARAMETER(TargetState);
    BcmUartSetIer(Uart, 0, 0xFF);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BcmUartEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS PnpPower;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_INTERRUPT_CONFIG InterruptConfig;
    WDF_TIMER_CONFIG TimerConfig;
    SERCX2_CONFIG Config;
    SERCX2_PIO_RECEIVE_CONFIG ReceiveConfig;
    SERCX2_PIO_TRANSMIT_CONFIG TransmitConfig;
    WDFDEVICE Device;
    PBCMUART Uart;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);
    Status = SerCx2InitializeDeviceInit(DeviceInit);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&PnpPower);
    PnpPower.EvtDevicePrepareHardware = BcmUartEvtPrepareHardware;
    PnpPower.EvtDeviceReleaseHardware = BcmUartEvtReleaseHardware;
    PnpPower.EvtDeviceD0Entry = BcmUartEvtD0Entry;
    PnpPower.EvtDeviceD0Exit = BcmUartEvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &PnpPower);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, BCMUART);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    Uart = BcmUartGetContext(Device);
    Uart->Device = Device;
    Uart->LineControl.StopBits = STOP_BIT_1;
    Uart->LineControl.Parity = NO_PARITY;
    Uart->LineControl.WordLength = 8;

    SERCX2_CONFIG_INIT(&Config, BcmUartEvtApplyConfig, BcmUartEvtControl, BcmUartEvtPurgeFifos);
    Config.EvtSerCx2FileOpen = BcmUartEvtFileOpen;
    Config.EvtSerCx2FileClose = BcmUartEvtFileClose;
    Status = SerCx2InitializeDevice(Device, &Config);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_INTERRUPT_CONFIG_INIT(&InterruptConfig, BcmUartEvtInterruptIsr, BcmUartEvtInterruptDpc);
    Status = WdfInterruptCreate(Device, &InterruptConfig, WDF_NO_OBJECT_ATTRIBUTES, &Uart->Interrupt);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_TIMER_CONFIG_INIT(&TimerConfig, BcmUartEvtDrainTimer);
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Attributes.ParentObject = Device;
    Status = WdfTimerCreate(&TimerConfig, &Attributes, &Uart->DrainTimer);
    if (!NT_SUCCESS(Status))
        return Status;

    SERCX2_PIO_RECEIVE_CONFIG_INIT(&ReceiveConfig, BcmUartEvtPioReceiveReadBuffer,
                                   BcmUartEvtPioReceiveEnableReady, BcmUartEvtPioReceiveCancelReady);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, BCMUART_PIO);
    Status = SerCx2PioReceiveCreate(Device, &ReceiveConfig, &Attributes, &Uart->PioReceive);
    if (!NT_SUCCESS(Status))
        return Status;
    BcmUartGetPio(Uart->PioReceive)->Uart = Uart;

    SERCX2_PIO_TRANSMIT_CONFIG_INIT(&TransmitConfig, BcmUartEvtPioTransmitWriteBuffer,
                                    BcmUartEvtPioTransmitEnableReady, BcmUartEvtPioTransmitCancelReady);
    TransmitConfig.EvtSerCx2PioTransmitDrainFifo = BcmUartEvtPioTransmitDrainFifo;
    TransmitConfig.EvtSerCx2PioTransmitCancelDrainFifo = BcmUartEvtPioTransmitCancelDrainFifo;
    TransmitConfig.EvtSerCx2PioTransmitPurgeFifo = BcmUartEvtPioTransmitPurgeFifo;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, BCMUART_PIO);
    Status = SerCx2PioTransmitCreate(Device, &TransmitConfig, &Attributes, &Uart->PioTransmit);
    if (!NT_SUCCESS(Status))
        return Status;
    BcmUartGetPio(Uart->PioTransmit)->Uart = Uart;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, BcmUartEvtDeviceAdd);
    Config.DriverPoolTag = BCMUART_TAG;
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, WDF_NO_HANDLE);
}
