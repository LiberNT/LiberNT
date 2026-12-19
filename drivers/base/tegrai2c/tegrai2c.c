/*
 * PROJECT:     LiberNT Tegra I2C driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SpbCx controller driver for the Tegra 3 I2C controllers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <wdf.h>
#include <spb.h>
#include <spbcx.h>
#include <reshub.h>

#define NDEBUG
#include <debug.h>

#define TEGRAI2C_TAG                    'cIgT'
#define TEGRAI2C_SIZE                   0x100

#define TEGRAI2C_CNFG                   0x000
#define TEGRAI2C_TX_PACKET_FIFO         0x050
#define TEGRAI2C_RX_FIFO                0x054
#define TEGRAI2C_PACKET_TRANSFER_STATUS 0x058
#define TEGRAI2C_FIFO_CONTROL           0x05C
#define TEGRAI2C_FIFO_STATUS            0x060
#define TEGRAI2C_INTERRUPT_MASK         0x064
#define TEGRAI2C_INTERRUPT_STATUS       0x068

#define TEGRAI2C_CNFG_PACKET_MODE_EN    (1UL << 10)
#define TEGRAI2C_CNFG_NEW_MASTER_FSM    (1UL << 11)
#define TEGRAI2C_PTS_NOACK_FOR_ADDR     (1UL << 3)
#define TEGRAI2C_FIFO_RX_FULL(s)        ((s) & 0xF)
#define TEGRAI2C_FIFO_TX_EMPTY(s)       (((s) >> 4) & 0xF)
#define TEGRAI2C_FIFO_DEPTH             8
#define TEGRAI2C_FIFO_RX_TRIG(words)    ((ULONG)((words) - 1) << 2)
#define TEGRAI2C_RX_TRIGGER_WORDS       (TEGRAI2C_FIFO_DEPTH / 2)
#define TEGRAI2C_INT_RFIFO_DATA_REQ     (1UL << 0)
#define TEGRAI2C_INT_TFIFO_DATA_REQ     (1UL << 1)
#define TEGRAI2C_INT_ARB_LOST           (1UL << 2)
#define TEGRAI2C_INT_NOACK              (1UL << 3)
#define TEGRAI2C_INT_RFIFO_UNF          (1UL << 4)
#define TEGRAI2C_INT_TFIFO_OVF          (1UL << 5)
#define TEGRAI2C_INT_PACKET_XFER_COMPLETE (1UL << 7)
#define TEGRAI2C_INT_ERRORS             (TEGRAI2C_INT_ARB_LOST | TEGRAI2C_INT_NOACK | \
                                         TEGRAI2C_INT_RFIFO_UNF | TEGRAI2C_INT_TFIFO_OVF)
#define TEGRAI2C_INT_MASTER             0x7FCUL

#define TEGRAI2C_HEADER_PROTOCOL_I2C    (1UL << 4)
#define TEGRAI2C_HEADER_CONTROLLER(id)  ((ULONG)(id) << 12)
#define TEGRAI2C_HEADER_PACKET_ID(id)   ((ULONG)(id) << 16)
#define TEGRAI2C_HEADER_CONTINUE_XFER   (1UL << 15)
#define TEGRAI2C_HEADER_REPEAT_START    (1UL << 16)
#define TEGRAI2C_HEADER_IE              (1UL << 17)
#define TEGRAI2C_HEADER_10BIT_ADDR      (1UL << 18)
#define TEGRAI2C_HEADER_READ            (1UL << 19)
#define TEGRAI2C_MAX_PACKET             4096

#define TEGRAI2C_CAR_BASE               0x60006000ULL
#define TEGRAI2C_CAR_SIZE               0x1000
#define TEGRAI2C_PLLP_HZ                408000000UL
#define TEGRAI2C_SCL_MULTIPLIER         8
#define TEGRAI2C_MAX_SPEED              400000UL
#define TEGRAI2C_MIN_SPEED              ((TEGRAI2C_PLLP_HZ + TEGRAI2C_SCL_MULTIPLIER * 0x10000 - 1) / \
                                         (TEGRAI2C_SCL_MULTIPLIER * 0x10000))
#define TEGRAI2C_DEFAULT_SPEED          100000UL
#define TEGRAI2C_RESET_US               10
#define TEGRAI2C_TIMEOUT_BASE_US        100000UL
#define TEGRAI2C_ICTLR_BASE             0x60004000ULL
#define TEGRAI2C_ICTLR_SIZE             0x1000
#define TEGRAI2C_ICTLR_STRIDE           0x100
#define TEGRAI2C_ICTLR_COUNT            5
#define TEGRAI2C_ICTLR_CPU_IER_SET      0x024
#define TEGRAI2C_GIC_SPI_BASE           32

#define TEGRAI2C_ACPI_SERIAL_BUS_TAG    0x8E
#define TEGRAI2C_ACPI_SERIAL_BUS_I2C    1
#define TEGRAI2C_ACPI_I2C_FLAGS         7
#define TEGRAI2C_ACPI_I2C_10BIT         0x01
#define TEGRAI2C_ACPI_I2C_SPEED         12
#define TEGRAI2C_ACPI_I2C_ADDRESS       16
#define TEGRAI2C_ACPI_I2C_LENGTH        18

typedef struct _TEGRAI2C_PERIPHERAL
{
    ULONG64 PhysicalBase;
    UCHAR Id;
    USHORT ClockSource;
    USHORT ResetSet;
    USHORT ResetClear;
    USHORT ClockEnableSet;
    ULONG Bit;
} TEGRAI2C_PERIPHERAL, *PTEGRAI2C_PERIPHERAL;

static const TEGRAI2C_PERIPHERAL TegraI2cPeripherals[] =
{
    { 0x7000C000, 0, 0x124, 0x300, 0x304, 0x320, 1UL << 12 },
    { 0x7000C400, 1, 0x198, 0x308, 0x30C, 0x328, 1UL << 22 },
    { 0x7000C500, 2, 0x1B8, 0x310, 0x314, 0x330, 1UL << 3 },
    { 0x7000C700, 3, 0x3C4, 0x430, 0x434, 0x440, 1UL << 7 },
    { 0x7000D000, 4, 0x128, 0x308, 0x30C, 0x328, 1UL << 15 },
};

typedef struct _TEGRAI2C_TARGET
{
    USHORT Address;
    BOOLEAN TenBit;
    ULONG Speed;
} TEGRAI2C_TARGET, *PTEGRAI2C_TARGET;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRAI2C_TARGET, TegraI2cGetTarget)

typedef struct _TEGRAI2C_CURSOR
{
    PMDL Mdl;
    PUCHAR Buffer;
    ULONG Remaining;
} TEGRAI2C_CURSOR, *PTEGRAI2C_CURSOR;

typedef enum _TEGRAI2C_STATE
{
    TegraI2cIdle,
    TegraI2cActive,
    TegraI2cDone,
} TEGRAI2C_STATE;

typedef struct _TEGRAI2C
{
    PUCHAR Base;
    ULONG Length;
    ULONG64 PhysicalBase;
    PUCHAR Car;
    const TEGRAI2C_PERIPHERAL *Peripheral;
    ULONG Speed;
    UCHAR PacketId;
    WDFINTERRUPT Interrupt;
    WDFTIMER Timer;
    ULONG Vector;
    KSPIN_LOCK Lock;
    volatile LONG Latched;
    volatile TEGRAI2C_STATE State;
    NTSTATUS Status;
    ULONG64 Deadline;
    SPBREQUEST Request;
    PTEGRAI2C_TARGET Target;
    ULONG TransferCount;
    ULONG TransferIndex;
    size_t Transferred;
    ULONG InFlight;
    SPB_TRANSFER_DIRECTION Direction;
    TEGRAI2C_CURSOR Cursor;
    ULONG End;
    ULONG Remaining;
    ULONG Chunk;
    ULONG Words;
    ULONG WordsSent;
    ULONG BytesRead;
    ULONG Header[3];
} TEGRAI2C, *PTEGRAI2C;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRAI2C, TegraI2cGetContext)

static
ULONG
TegraI2cRead(
    _In_ PTEGRAI2C I2c,
    _In_ ULONG Offset)
{
    return READ_REGISTER_ULONG((PULONG)(I2c->Base + Offset));
}

static
VOID
TegraI2cWrite(
    _In_ PTEGRAI2C I2c,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    WRITE_REGISTER_ULONG((PULONG)(I2c->Base + Offset), Value);
}

static
VOID
TegraI2cCarWrite(
    _In_ PTEGRAI2C I2c,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    WRITE_REGISTER_ULONG((PULONG)(I2c->Car + Offset), Value);
}

static
VOID
TegraI2cStartTimer(
    _In_ PTEGRAI2C I2c,
    _In_ ULONG Microseconds)
{
    WdfTimerStart(I2c->Timer, WDF_REL_TIMEOUT_IN_US(Microseconds));
}

static
VOID
TegraI2cStopTimer(
    _In_ PTEGRAI2C I2c)
{
    WdfTimerStop(I2c->Timer, FALSE);
}

static
BOOLEAN
TegraI2cIctlrSource(
    _In_ ULONG Vector,
    _Out_ PULONG Offset,
    _Out_ PULONG Bit)
{
    ULONG Source;

    if (Vector < TEGRAI2C_GIC_SPI_BASE)
        return FALSE;
    Source = Vector - TEGRAI2C_GIC_SPI_BASE;
    if (Source / 32 >= TEGRAI2C_ICTLR_COUNT)
        return FALSE;
    *Offset = (Source / 32) * TEGRAI2C_ICTLR_STRIDE + TEGRAI2C_ICTLR_CPU_IER_SET;
    *Bit = 1UL << (Source % 32);
    return TRUE;
}

static
const TEGRAI2C_PERIPHERAL *
TegraI2cPeripheralOf(
    _In_ ULONG64 PhysicalBase)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(TegraI2cPeripherals); Index++)
    {
        if (TegraI2cPeripherals[Index].PhysicalBase == PhysicalBase)
            return &TegraI2cPeripherals[Index];
    }
    return NULL;
}

static
ULONG
TegraI2cClockSource(
    _In_ ULONG Speed)
{
    ULONG Rate, Divisor;

    ASSERT(Speed >= TEGRAI2C_MIN_SPEED);
    if (Speed > TEGRAI2C_MAX_SPEED)
        Speed = TEGRAI2C_MAX_SPEED;
    Rate = Speed * TEGRAI2C_SCL_MULTIPLIER;
    Divisor = (TEGRAI2C_PLLP_HZ + Rate - 1) / Rate;
    ASSERT(Divisor >= 1);
    ASSERT(Divisor <= 0x10000);
    ASSERT(TEGRAI2C_PLLP_HZ / (Divisor * TEGRAI2C_SCL_MULTIPLIER) <= Speed);
    return Divisor - 1;
}

static
VOID
TegraI2cSetSpeed(
    _In_ PTEGRAI2C I2c,
    _In_ ULONG Speed)
{
    ASSERT(I2c->Car);
    ASSERT(I2c->Peripheral);
    ASSERT(Speed >= TEGRAI2C_MIN_SPEED);
    if (I2c->Speed == Speed)
        return;
    TegraI2cCarWrite(I2c, I2c->Peripheral->ClockSource, TegraI2cClockSource(Speed));
    I2c->Speed = Speed;
}

static
NTSTATUS
TegraI2cResetController(
    _In_ PTEGRAI2C I2c)
{
    ASSERT(I2c->Base);
    ASSERT(I2c->Car);
    ASSERT(I2c->Peripheral);
    TegraI2cCarWrite(I2c, I2c->Peripheral->ResetSet, I2c->Peripheral->Bit);
    KeStallExecutionProcessor(TEGRAI2C_RESET_US);
    TegraI2cCarWrite(I2c, I2c->Peripheral->ResetClear, I2c->Peripheral->Bit);
    KeStallExecutionProcessor(TEGRAI2C_RESET_US);

    TegraI2cWrite(I2c, TEGRAI2C_CNFG, TEGRAI2C_CNFG_NEW_MASTER_FSM);
    TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_MASK, 0);
    TegraI2cWrite(I2c, TEGRAI2C_CNFG, TEGRAI2C_CNFG_NEW_MASTER_FSM | TEGRAI2C_CNFG_PACKET_MODE_EN);
    if (TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS) & TEGRAI2C_INT_ERRORS)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegraI2cError(
    _In_ PTEGRAI2C I2c,
    _In_ ULONG Interrupts)
{
    if (!(Interrupts & TEGRAI2C_INT_ERRORS))
        return STATUS_SUCCESS;
    if ((Interrupts & TEGRAI2C_INT_NOACK) &&
        (TegraI2cRead(I2c, TEGRAI2C_PACKET_TRANSFER_STATUS) & TEGRAI2C_PTS_NOACK_FOR_ADDR))
    {
        return STATUS_NO_SUCH_DEVICE;
    }
    return STATUS_DEVICE_PROTOCOL_ERROR;
}

static
NTSTATUS
TegraI2cCursorNext(
    _Inout_ PTEGRAI2C_CURSOR Cursor,
    _Out_ PUCHAR *Byte)
{
    while (!Cursor->Remaining)
    {
        if (!Cursor->Mdl)
            return STATUS_INVALID_PARAMETER;
        Cursor->Buffer = MmGetSystemAddressForMdlSafe(Cursor->Mdl, NormalPagePriority | MdlMappingNoExecute);
        if (!Cursor->Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;
        Cursor->Remaining = MmGetMdlByteCount(Cursor->Mdl);
        Cursor->Mdl = Cursor->Mdl->Next;
    }
    ASSERT(Cursor->Buffer);
    *Byte = Cursor->Buffer++;
    Cursor->Remaining--;
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegraI2cNextWord(
    _Inout_ PTEGRAI2C I2c,
    _Out_ PULONG Value)
{
    ULONG Index = I2c->WordsSent, Byte;
    PUCHAR Data;
    NTSTATUS Status;

    if (Index < 3)
    {
        *Value = I2c->Header[Index];
        return STATUS_SUCCESS;
    }
    *Value = 0;
    for (Byte = 0; Byte < 4 && (Index - 3) * 4 + Byte < I2c->Chunk; Byte++)
    {
        Status = TegraI2cCursorNext(&I2c->Cursor, &Data);
        if (!NT_SUCCESS(Status))
            return Status;
        *Value |= (ULONG)*Data << (Byte * 8);
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegraI2cPump(
    _Inout_ PTEGRAI2C I2c)
{
    BOOLEAN Read = I2c->Direction == SpbTransferDirectionFromDevice;
    ULONG Count, Byte, Value;
    PUCHAR Data;
    NTSTATUS Status;

    ASSERT(I2c->WordsSent <= I2c->Words);
    ASSERT(I2c->BytesRead <= I2c->Chunk);
    Count = TEGRAI2C_FIFO_TX_EMPTY(TegraI2cRead(I2c, TEGRAI2C_FIFO_STATUS));
    ASSERT(Count <= TEGRAI2C_FIFO_DEPTH);
    while (Count-- && I2c->WordsSent < I2c->Words)
    {
        Status = TegraI2cNextWord(I2c, &Value);
        if (!NT_SUCCESS(Status))
            return Status;
        TegraI2cWrite(I2c, TEGRAI2C_TX_PACKET_FIFO, Value);
        I2c->WordsSent++;
    }

    if (!Read)
        return STATUS_SUCCESS;
    Count = TEGRAI2C_FIFO_RX_FULL(TegraI2cRead(I2c, TEGRAI2C_FIFO_STATUS));
    ASSERT(Count <= TEGRAI2C_FIFO_DEPTH);
    while (Count-- && I2c->BytesRead < I2c->Chunk)
    {
        Value = TegraI2cRead(I2c, TEGRAI2C_RX_FIFO);
        for (Byte = 0; Byte < 4 && I2c->BytesRead < I2c->Chunk; Byte++, I2c->BytesRead++)
        {
            Status = TegraI2cCursorNext(&I2c->Cursor, &Data);
            if (!NT_SUCCESS(Status))
                return Status;
            *Data = (UCHAR)(Value >> (Byte * 8));
        }
    }
    return STATUS_SUCCESS;
}

static
ULONG
TegraI2cWantedInterrupts(
    _In_ PTEGRAI2C I2c)
{
    ULONG Mask = TEGRAI2C_INT_ERRORS;

    if (I2c->WordsSent < I2c->Words)
        Mask |= TEGRAI2C_INT_TFIFO_DATA_REQ;
    if (I2c->Direction == SpbTransferDirectionFromDevice && I2c->BytesRead < I2c->Chunk)
        Mask |= TEGRAI2C_INT_RFIFO_DATA_REQ;
    return Mask;
}

static
NTSTATUS
TegraI2cStartPacket(
    _Inout_ PTEGRAI2C I2c)
{
    BOOLEAN Read = I2c->Direction == SpbTransferDirectionFromDevice;
    PTEGRAI2C_TARGET Target = I2c->Target;
    ULONG Interrupts, End;

    ASSERT(I2c->Peripheral);
    ASSERT(I2c->Remaining >= 1);
    ASSERT(Target->Address <= (Target->TenBit ? 0x3FF : 0x7F));
    I2c->Chunk = min(I2c->Remaining, TEGRAI2C_MAX_PACKET);
    I2c->Remaining -= I2c->Chunk;
    End = I2c->Remaining ? TEGRAI2C_HEADER_CONTINUE_XFER : I2c->End;
    ASSERT(End == 0 || End == TEGRAI2C_HEADER_CONTINUE_XFER || End == TEGRAI2C_HEADER_REPEAT_START);
    I2c->Header[0] = TEGRAI2C_HEADER_PACKET_ID(I2c->PacketId++) |
                     TEGRAI2C_HEADER_CONTROLLER(I2c->Peripheral->Id) |
                     TEGRAI2C_HEADER_PROTOCOL_I2C;
    I2c->Header[1] = I2c->Chunk - 1;
    I2c->Header[2] = TEGRAI2C_HEADER_IE | End | (Read ? TEGRAI2C_HEADER_READ : 0) |
                     (Target->TenBit ? (TEGRAI2C_HEADER_10BIT_ADDR | Target->Address) :
                                       ((ULONG)Target->Address << 1));
    I2c->Words = 3 + (Read ? 0 : (I2c->Chunk + 3) / 4);
    I2c->WordsSent = 0;
    I2c->BytesRead = 0;
    I2c->Latched = 0;

    /* At one word the RX request re-fires for every word the bus shifts in: half the FIFO leaves the rest of it as slack */
    TegraI2cWrite(I2c, TEGRAI2C_FIFO_CONTROL, TEGRAI2C_FIFO_RX_TRIG(TEGRAI2C_RX_TRIGGER_WORDS));

    /* Writing 1 to a clear NOACK bit sets it on Tegra 3, so only bits that are set are written back, never NOACK */
    Interrupts = TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS) & TEGRAI2C_INT_MASTER & ~TEGRAI2C_INT_NOACK;
    if (Interrupts)
        TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_STATUS, Interrupts);
    return TegraI2cPump(I2c);
}

static
NTSTATUS
TegraI2cStartTransfer(
    _Inout_ PTEGRAI2C I2c,
    _In_ PTEGRAI2C_TARGET Target,
    _In_ SPB_TRANSFER_DIRECTION Direction,
    _In_opt_ PMDL Mdl,
    _In_ ULONG Length,
    _In_ BOOLEAN Stop)
{
    ULONG Budget;
    KIRQL Irql;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(I2c->State == TegraI2cIdle);
    ASSERT(Direction == SpbTransferDirectionFromDevice || Direction == SpbTransferDirectionToDevice);
    ASSERT(I2c->Speed != 0);
    /* Packet mode has no zero-byte transfer: the payload size field holds the byte count minus one */
    if (!Length)
        return STATUS_NOT_SUPPORTED;

    I2c->Target = Target;
    I2c->Direction = Direction;
    I2c->Cursor.Mdl = Mdl;
    I2c->Cursor.Buffer = NULL;
    I2c->Cursor.Remaining = 0;
    I2c->Remaining = Length;
    I2c->InFlight = Length;
    I2c->End = Stop ? 0 : TEGRAI2C_HEADER_REPEAT_START;

    /* A short packet can complete on another processor before this one is done: the transfer is active from the first header word on */
    Budget = TEGRAI2C_TIMEOUT_BASE_US + (Length + 1) * 9 * 2 * (1000000 / I2c->Speed + 1);
    KeAcquireSpinLock(&I2c->Lock, &Irql);
    I2c->Deadline = KeQueryInterruptTime() + (ULONG64)Budget * 10;
    I2c->State = TegraI2cActive;
    KeMemoryBarrier();
    Status = TegraI2cStartPacket(I2c);
    if (!NT_SUCCESS(Status))
    {
        I2c->State = TegraI2cIdle;
        KeReleaseSpinLock(&I2c->Lock, Irql);
        return Status;
    }
    TegraI2cStartTimer(I2c, Budget);
    TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_MASK, TegraI2cWantedInterrupts(I2c));
    KeReleaseSpinLock(&I2c->Lock, Irql);
    return STATUS_SUCCESS;
}

static
VOID
TegraI2cFinish(
    _Inout_ PTEGRAI2C I2c,
    _In_ NTSTATUS Status)
{
    ASSERT(I2c->State == TegraI2cActive);
    TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_MASK, 0);
    I2c->Status = Status;
    I2c->State = TegraI2cDone;
}

static
BOOLEAN
TegraI2cService(
    _Inout_ PTEGRAI2C I2c)
{
    BOOLEAN Read = I2c->Direction == SpbTransferDirectionFromDevice;
    ULONG Interrupts;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(KeTestSpinLock(&I2c->Lock) == FALSE);
    if (I2c->State != TegraI2cActive)
        return I2c->State == TegraI2cDone;

    Interrupts = TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS) | (ULONG)InterlockedExchange(&I2c->Latched, 0);
    Status = TegraI2cError(I2c, Interrupts);
    if (NT_SUCCESS(Status))
        Status = TegraI2cPump(I2c);
    if (NT_SUCCESS(Status) && (Interrupts & TEGRAI2C_INT_PACKET_XFER_COMPLETE))
    {
        if (I2c->WordsSent != I2c->Words || (Read && I2c->BytesRead != I2c->Chunk))
        {
            Status = STATUS_DEVICE_PROTOCOL_ERROR;
        }
        else
        {
            TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_STATUS, TEGRAI2C_INT_PACKET_XFER_COMPLETE);
            if (!I2c->Remaining)
            {
                TegraI2cFinish(I2c, STATUS_SUCCESS);
                return TRUE;
            }
            Status = TegraI2cStartPacket(I2c);
        }
    }
    if (!NT_SUCCESS(Status))
    {
        TegraI2cFinish(I2c, Status);
        return TRUE;
    }
    TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_MASK, TegraI2cWantedInterrupts(I2c));
    return FALSE;
}

static
BOOLEAN
TegraI2cExpire(
    _Inout_ PTEGRAI2C I2c,
    _In_ ULONG64 Now)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(KeTestSpinLock(&I2c->Lock) == FALSE);
    if (I2c->State != TegraI2cActive || Now < I2c->Deadline)
        return FALSE;
    TegraI2cFinish(I2c, STATUS_IO_TIMEOUT);
    return TRUE;
}

static
BOOLEAN
TegraI2cMaskInterrupt(
    _Inout_ PTEGRAI2C I2c,
    _Out_ PBOOLEAN Queue)
{
    ULONG Status;

    *Queue = FALSE;
    if (!I2c->Base)
        return FALSE;
    /* PACKET_XFER_COMPLETE has no mask bit: the IE field of the packet header alone raises its interrupt */
    Status = TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS);
    if (!(Status & (TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_MASK) | TEGRAI2C_INT_PACKET_XFER_COMPLETE)))
        return FALSE;
    TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_MASK, 0);
    if (Status & TEGRAI2C_INT_PACKET_XFER_COMPLETE)
    {
        TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_STATUS, TEGRAI2C_INT_PACKET_XFER_COMPLETE);
        if (I2c->State == TegraI2cActive)
            InterlockedOr(&I2c->Latched, TEGRAI2C_INT_PACKET_XFER_COMPLETE);
    }
    *Queue = I2c->State == TegraI2cActive;
    return TRUE;
}

static
VOID
TegraI2cAdvance(
    _Inout_ PTEGRAI2C I2c)
{
    SPBREQUEST Request;
    NTSTATUS Status;
    size_t Transferred;

    ASSERT(I2c->Request);
    ASSERT(I2c->State != TegraI2cActive);
    if (I2c->State == TegraI2cDone)
    {
        if (NT_SUCCESS(I2c->Status))
        {
            I2c->Transferred += I2c->InFlight;
            I2c->TransferIndex++;
        }
        I2c->InFlight = 0;
        I2c->State = TegraI2cIdle;
    }

    while (NT_SUCCESS(I2c->Status) && I2c->TransferIndex < I2c->TransferCount)
    {
        SPB_TRANSFER_DESCRIPTOR Descriptor;
        PMDL Mdl = NULL;

        SPB_TRANSFER_DESCRIPTOR_INIT(&Descriptor);
        SpbRequestGetTransferParameters(I2c->Request, I2c->TransferIndex, &Descriptor, &Mdl);
        if (Descriptor.TransferLength && !Mdl)
        {
            I2c->Status = STATUS_INVALID_PARAMETER;
            break;
        }
        if (Descriptor.DelayInUs)
            KeStallExecutionProcessor(Descriptor.DelayInUs);
        Status = TegraI2cStartTransfer(I2c, I2c->Target, Descriptor.Direction, Mdl,
                                       (ULONG)Descriptor.TransferLength,
                                       I2c->TransferIndex + 1 == I2c->TransferCount);
        if (NT_SUCCESS(Status))
            return;
        I2c->Status = Status;
    }

    Status = I2c->Status;
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("TEGRAI2C: %I64x address 0x%x transfer failed 0x%08lx\n", I2c->PhysicalBase, I2c->Target->Address, Status);
        ASSERT(I2c->Speed != 0);
        /* The NACK interrupt comes before the controller has sent the STOP condition */
        KeStallExecutionProcessor((2 * 1000000 + I2c->Speed - 1) / I2c->Speed);
        TegraI2cResetController(I2c);
    }
    Request = I2c->Request;
    Transferred = NT_SUCCESS(Status) ? I2c->Transferred : 0;
    I2c->Request = NULL;
    I2c->Target = NULL;
    I2c->State = TegraI2cIdle;
    TegraI2cStopTimer(I2c);
    WdfRequestSetInformation((WDFREQUEST)Request, Transferred);
    SpbRequestComplete(Request, Status);
}

static
VOID
TegraI2cDeferred(
    _Inout_ PTEGRAI2C I2c)
{
    BOOLEAN Done;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    KeAcquireSpinLockAtDpcLevel(&I2c->Lock);
    Done = TegraI2cService(I2c);
    KeReleaseSpinLockFromDpcLevel(&I2c->Lock);
    if (Done)
        TegraI2cAdvance(I2c);
}

static
NTSTATUS
TegraI2cEvtTargetConnect(
    _In_ WDFDEVICE Device,
    _In_ SPBTARGET Target)
{
    PTEGRAI2C_TARGET Context = TegraI2cGetTarget(Target);
    SPB_CONNECTION_PARAMETERS Parameters;
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;
    PUCHAR Descriptor;

    UNREFERENCED_PARAMETER(Device);
    SPB_CONNECTION_PARAMETERS_INIT(&Parameters);
    SpbTargetGetConnectionParameters(Target, &Parameters);
    Properties = Parameters.ConnectionParameters;
    if (!Properties || Properties->PropertiesLength < TEGRAI2C_ACPI_I2C_LENGTH)
        return STATUS_INVALID_PARAMETER;
    Descriptor = Properties->ConnectionProperties;
    if (Descriptor[0] != TEGRAI2C_ACPI_SERIAL_BUS_TAG || Descriptor[5] != TEGRAI2C_ACPI_SERIAL_BUS_I2C)
        return STATUS_NOT_SUPPORTED;
    Context->Speed = (ULONG)Descriptor[TEGRAI2C_ACPI_I2C_SPEED] |
                     ((ULONG)Descriptor[TEGRAI2C_ACPI_I2C_SPEED + 1] << 8) |
                     ((ULONG)Descriptor[TEGRAI2C_ACPI_I2C_SPEED + 2] << 16) |
                     ((ULONG)Descriptor[TEGRAI2C_ACPI_I2C_SPEED + 3] << 24);
    Context->Address = (USHORT)(Descriptor[TEGRAI2C_ACPI_I2C_ADDRESS] |
                                (Descriptor[TEGRAI2C_ACPI_I2C_ADDRESS + 1] << 8));
    Context->TenBit = (Descriptor[TEGRAI2C_ACPI_I2C_FLAGS] & TEGRAI2C_ACPI_I2C_10BIT) != 0;
    if (Context->Speed < TEGRAI2C_MIN_SPEED)
        return STATUS_NOT_SUPPORTED;
    if (Context->Address > (Context->TenBit ? 0x3FF : 0x7F))
        return STATUS_NOT_SUPPORTED;
    return STATUS_SUCCESS;
}

static
VOID
TegraI2cRunSequence(
    _In_ WDFDEVICE Device,
    _In_ SPBTARGET Target,
    _In_ SPBREQUEST Request,
    _In_ ULONG TransferCount)
{
    PTEGRAI2C I2c = TegraI2cGetContext(Device);
    PTEGRAI2C_TARGET Context = TegraI2cGetTarget(Target);

    ASSERT(I2c->Base);
    ASSERT(I2c->State == TegraI2cIdle);
    ASSERT(!I2c->Request);
    TegraI2cSetSpeed(I2c, Context->Speed);
    /* FIXME: a locked sequence still ends each request with a stop condition */
    I2c->Request = Request;
    I2c->Target = Context;
    I2c->TransferCount = TransferCount;
    I2c->TransferIndex = 0;
    I2c->Transferred = 0;
    I2c->Status = STATUS_SUCCESS;
    TegraI2cAdvance(I2c);
}

static
VOID
TegraI2cEvtIoRead(
    _In_ WDFDEVICE Device,
    _In_ SPBTARGET Target,
    _In_ SPBREQUEST Request,
    _In_ size_t Length)
{
    UNREFERENCED_PARAMETER(Length);
    TegraI2cRunSequence(Device, Target, Request, 1);
}

static
VOID
TegraI2cEvtIoWrite(
    _In_ WDFDEVICE Device,
    _In_ SPBTARGET Target,
    _In_ SPBREQUEST Request,
    _In_ size_t Length)
{
    UNREFERENCED_PARAMETER(Length);
    TegraI2cRunSequence(Device, Target, Request, 1);
}

static
VOID
TegraI2cEvtIoSequence(
    _In_ WDFDEVICE Device,
    _In_ SPBTARGET Target,
    _In_ SPBREQUEST Request,
    _In_ ULONG TransferCount)
{
    TegraI2cRunSequence(Device, Target, Request, TransferCount);
}

static
BOOLEAN
TegraI2cEvtInterrupt(
    _In_ WDFINTERRUPT Interrupt,
    _In_ ULONG MessageId)
{
    PTEGRAI2C I2c = TegraI2cGetContext(WdfInterruptGetDevice(Interrupt));
    BOOLEAN Queue;

    UNREFERENCED_PARAMETER(MessageId);
    if (!TegraI2cMaskInterrupt(I2c, &Queue))
        return FALSE;
    if (Queue)
        WdfInterruptQueueDpcForIsr(Interrupt);
    return TRUE;
}

static
VOID
TegraI2cEvtInterruptDpc(
    _In_ WDFINTERRUPT Interrupt,
    _In_ WDFOBJECT AssociatedObject)
{
    UNREFERENCED_PARAMETER(AssociatedObject);
    TegraI2cDeferred(TegraI2cGetContext(WdfInterruptGetDevice(Interrupt)));
}

static
VOID
TegraI2cEvtTimer(
    _In_ WDFTIMER Timer)
{
    PTEGRAI2C I2c = TegraI2cGetContext(WdfTimerGetParentObject(Timer));
    BOOLEAN Expired;

    KeAcquireSpinLockAtDpcLevel(&I2c->Lock);
    Expired = TegraI2cExpire(I2c, KeQueryInterruptTime());
    KeReleaseSpinLockFromDpcLevel(&I2c->Lock);
    if (Expired)
        WdfInterruptQueueDpcForIsr(I2c->Interrupt);
}

static
VOID
TegraI2cEnableSource(
    _In_ ULONG Vector)
{
    PHYSICAL_ADDRESS Address;
    PUCHAR Ictlr;
    ULONG Offset, Bit;

    if (!TegraI2cIctlrSource(Vector, &Offset, &Bit))
        return;
    Address.QuadPart = (LONGLONG)TEGRAI2C_ICTLR_BASE;
    Ictlr = MmMapIoSpace(Address, TEGRAI2C_ICTLR_SIZE, MmNonCached);
    if (!Ictlr)
        return;
    /* As Linux does: the legacy controller's CPU enable is set for each source the GIC takes */
    WRITE_REGISTER_ULONG((PULONG)(Ictlr + Offset), Bit);
    MmUnmapIoSpace(Ictlr, TEGRAI2C_ICTLR_SIZE);
}

static
NTSTATUS
TegraI2cEvtReleaseHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRAI2C I2c = TegraI2cGetContext(Device);

    UNREFERENCED_PARAMETER(ResourcesTranslated);
    if (I2c->Base)
        MmUnmapIoSpace(I2c->Base, I2c->Length);
    if (I2c->Car)
        MmUnmapIoSpace(I2c->Car, TEGRAI2C_CAR_SIZE);
    I2c->Base = NULL;
    I2c->Car = NULL;
    I2c->Peripheral = NULL;
    I2c->Speed = 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegraI2cEvtPrepareHardware(
    _In_ WDFDEVICE Device,
    _In_ WDFCMRESLIST ResourcesRaw,
    _In_ WDFCMRESLIST ResourcesTranslated)
{
    PTEGRAI2C I2c = TegraI2cGetContext(Device);
    PHYSICAL_ADDRESS Car;
    NTSTATUS Status;
    ULONG Index;

    ASSERT(!I2c->Base);
    ASSERT(!I2c->Car);
    for (Index = 0; Index < WdfCmResourceListGetCount(ResourcesTranslated); Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(ResourcesTranslated, Index);

        if (!Resource || Resource->Type != CmResourceTypeMemory || I2c->Base)
            continue;
        if (Resource->u.Memory.Length < TEGRAI2C_SIZE)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        I2c->Peripheral = TegraI2cPeripheralOf((ULONG64)Resource->u.Memory.Start.QuadPart);
        if (!I2c->Peripheral)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        I2c->Base = MmMapIoSpace(Resource->u.Memory.Start, Resource->u.Memory.Length, MmNonCached);
        if (!I2c->Base)
            return STATUS_INSUFFICIENT_RESOURCES;
        I2c->Length = Resource->u.Memory.Length;
        I2c->PhysicalBase = (ULONG64)Resource->u.Memory.Start.QuadPart;
    }
    if (!I2c->Base)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (Index = 0; Index < WdfCmResourceListGetCount(ResourcesRaw); Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = WdfCmResourceListGetDescriptor(ResourcesRaw, Index);

        if (Resource && Resource->Type == CmResourceTypeInterrupt)
        {
            I2c->Vector = Resource->u.Interrupt.Vector;
            break;
        }
    }

    Car.QuadPart = (LONGLONG)TEGRAI2C_CAR_BASE;
    I2c->Car = MmMapIoSpace(Car, TEGRAI2C_CAR_SIZE, MmNonCached);
    if (!I2c->Car)
    {
        TegraI2cEvtReleaseHardware(Device, ResourcesTranslated);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    TegraI2cCarWrite(I2c, I2c->Peripheral->ClockEnableSet, I2c->Peripheral->Bit);
    TegraI2cSetSpeed(I2c, TEGRAI2C_DEFAULT_SPEED);
    Status = TegraI2cResetController(I2c);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("TEGRAI2C: %I64x reset failed 0x%08lx\n", I2c->PhysicalBase, Status);
        TegraI2cEvtReleaseHardware(Device, ResourcesTranslated);
        return Status;
    }
    TegraI2cEnableSource(I2c->Vector);
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegraI2cEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS PnpPower;
    WDF_OBJECT_ATTRIBUTES Attributes;
    WDF_INTERRUPT_CONFIG InterruptConfig;
    WDF_TIMER_CONFIG TimerConfig;
    SPB_CONTROLLER_CONFIG Config;
    PTEGRAI2C I2c;
    WDFDEVICE Device;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Driver);
    Status = SpbDeviceInitConfig(DeviceInit);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&PnpPower);
    PnpPower.EvtDevicePrepareHardware = TegraI2cEvtPrepareHardware;
    PnpPower.EvtDeviceReleaseHardware = TegraI2cEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &PnpPower);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, TEGRAI2C);
    Status = WdfDeviceCreate(&DeviceInit, &Attributes, &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    SPB_CONTROLLER_CONFIG_INIT(&Config);
    Config.PowerManaged = WdfFalse;
    Config.EvtSpbTargetConnect = TegraI2cEvtTargetConnect;
    Config.EvtSpbIoRead = TegraI2cEvtIoRead;
    Config.EvtSpbIoWrite = TegraI2cEvtIoWrite;
    Config.EvtSpbIoSequence = TegraI2cEvtIoSequence;
    Status = SpbDeviceInitialize(Device, &Config);
    if (!NT_SUCCESS(Status))
        return Status;

    I2c = TegraI2cGetContext(Device);
    KeInitializeSpinLock(&I2c->Lock);
    WDF_INTERRUPT_CONFIG_INIT(&InterruptConfig, TegraI2cEvtInterrupt, NULL);
    InterruptConfig.EvtInterruptDpc = TegraI2cEvtInterruptDpc;
    InterruptConfig.AutomaticSerialization = FALSE;
    Status = WdfInterruptCreate(Device, &InterruptConfig, WDF_NO_OBJECT_ATTRIBUTES, &I2c->Interrupt);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_TIMER_CONFIG_INIT(&TimerConfig, TegraI2cEvtTimer);
    TimerConfig.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&Attributes);
    Attributes.ParentObject = Device;
    Status = WdfTimerCreate(&TimerConfig, &Attributes, &I2c->Timer);
    if (!NT_SUCCESS(Status))
        return Status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, TEGRAI2C_TARGET);
    SpbControllerSetTargetAttributes(Device, &Attributes);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG Config;

    WDF_DRIVER_CONFIG_INIT(&Config, TegraI2cEvtDeviceAdd);
    Config.DriverPoolTag = TEGRAI2C_TAG;
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Config, WDF_NO_HANDLE);
}
