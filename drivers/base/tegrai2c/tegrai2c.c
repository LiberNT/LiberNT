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
#define TEGRAI2C_PTS_CONTROLLER_BUSY    (1UL << 0)
#define TEGRAI2C_PTS_NOACK_FOR_ADDR     (1UL << 3)
#define TEGRAI2C_FIFO_RX_FULL(s)        ((s) & 0xF)
#define TEGRAI2C_FIFO_TX_EMPTY(s)       (((s) >> 4) & 0xF)
#define TEGRAI2C_FIFO_DEPTH             8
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
#define TEGRAI2C_POLL_US                2
#define TEGRAI2C_TIMEOUT_BASE_US        25000UL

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

typedef struct _TEGRAI2C
{
    PUCHAR Base;
    ULONG Length;
    ULONG64 PhysicalBase;
    PUCHAR Car;
    const TEGRAI2C_PERIPHERAL *Peripheral;
    ULONG Speed;
    UCHAR PacketId;
} TEGRAI2C, *PTEGRAI2C;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(TEGRAI2C, TegraI2cGetContext)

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
TegraI2cStall(
    _Inout_ PULONG Budget)
{
    if (*Budget < TEGRAI2C_POLL_US)
        return STATUS_IO_TIMEOUT;
    KeStallExecutionProcessor(TEGRAI2C_POLL_US);
    *Budget -= TEGRAI2C_POLL_US;
    return STATUS_SUCCESS;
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
TegraI2cTransferPacket(
    _In_ PTEGRAI2C I2c,
    _In_ PTEGRAI2C_TARGET Target,
    _In_ SPB_TRANSFER_DIRECTION Direction,
    _Inout_ PTEGRAI2C_CURSOR Cursor,
    _In_ ULONG Length,
    _In_ ULONG End)
{
    BOOLEAN Read = Direction == SpbTransferDirectionFromDevice;
    ULONG Header[3], Words, Index, Byte, Value, Interrupts, Budget;
    PUCHAR Data;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(I2c->Peripheral);
    ASSERT(Length >= 1);
    ASSERT(Length <= TEGRAI2C_MAX_PACKET);
    ASSERT(Direction == SpbTransferDirectionFromDevice || Direction == SpbTransferDirectionToDevice);
    ASSERT(End == 0 || End == TEGRAI2C_HEADER_CONTINUE_XFER || End == TEGRAI2C_HEADER_REPEAT_START);
    ASSERT(Target->Address <= (Target->TenBit ? 0x3FF : 0x7F));
    ASSERT(I2c->Speed != 0);

    Budget = TEGRAI2C_TIMEOUT_BASE_US + (Length + 1) * 9 * 2 * (1000000 / I2c->Speed + 1);
    Header[0] = TEGRAI2C_HEADER_PACKET_ID(I2c->PacketId++) |
                TEGRAI2C_HEADER_CONTROLLER(I2c->Peripheral->Id) |
                TEGRAI2C_HEADER_PROTOCOL_I2C;
    Header[1] = Length - 1;
    Header[2] = TEGRAI2C_HEADER_IE | End | (Read ? TEGRAI2C_HEADER_READ : 0) |
                (Target->TenBit ? (TEGRAI2C_HEADER_10BIT_ADDR | Target->Address) : ((ULONG)Target->Address << 1));
    Words = 3 + (Read ? 0 : (Length + 3) / 4);

    /* Writing 1 to a clear NOACK bit sets it on Tegra 3, so only bits that are set are written back, never NOACK */
    Interrupts = TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS) & TEGRAI2C_INT_MASTER & ~TEGRAI2C_INT_NOACK;
    if (Interrupts)
        TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_STATUS, Interrupts);
    for (Index = 0; Index < Words; Index++)
    {
        for (;;)
        {
            Status = TegraI2cError(I2c, TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS));
            if (!NT_SUCCESS(Status))
                return Status;
            if (TEGRAI2C_FIFO_TX_EMPTY(TegraI2cRead(I2c, TEGRAI2C_FIFO_STATUS)))
                break;
            Status = TegraI2cStall(&Budget);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (Index < 3)
        {
            Value = Header[Index];
        }
        else
        {
            Value = 0;
            for (Byte = 0; Byte < 4 && (Index - 3) * 4 + Byte < Length; Byte++)
            {
                Status = TegraI2cCursorNext(Cursor, &Data);
                if (!NT_SUCCESS(Status))
                    return Status;
                Value |= (ULONG)*Data << (Byte * 8);
            }
        }
        TegraI2cWrite(I2c, TEGRAI2C_TX_PACKET_FIFO, Value);
    }

    for (Index = 0; Read && Index < Length;)
    {
        ULONG Full = TEGRAI2C_FIFO_RX_FULL(TegraI2cRead(I2c, TEGRAI2C_FIFO_STATUS));

        ASSERT(Full <= TEGRAI2C_FIFO_DEPTH);
        if (!Full)
        {
            Status = TegraI2cError(I2c, TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS));
            if (!NT_SUCCESS(Status))
                return Status;
            Status = TegraI2cStall(&Budget);
            if (!NT_SUCCESS(Status))
                return Status;
            continue;
        }
        while (Full-- && Index < Length)
        {
            Value = TegraI2cRead(I2c, TEGRAI2C_RX_FIFO);
            for (Byte = 0; Byte < 4 && Index < Length; Byte++, Index++)
            {
                Status = TegraI2cCursorNext(Cursor, &Data);
                if (!NT_SUCCESS(Status))
                    return Status;
                *Data = (UCHAR)(Value >> (Byte * 8));
            }
        }
    }
    ASSERT(!Read || Index == Length);

    for (;;)
    {
        Interrupts = TegraI2cRead(I2c, TEGRAI2C_INTERRUPT_STATUS);
        Status = TegraI2cError(I2c, Interrupts);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Interrupts & TEGRAI2C_INT_PACKET_XFER_COMPLETE)
            break;
        Status = TegraI2cStall(&Budget);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    TegraI2cWrite(I2c, TEGRAI2C_INTERRUPT_STATUS, TEGRAI2C_INT_PACKET_XFER_COMPLETE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegraI2cTransfer(
    _In_ PTEGRAI2C I2c,
    _In_ PTEGRAI2C_TARGET Target,
    _In_ SPB_TRANSFER_DIRECTION Direction,
    _In_opt_ PMDL Mdl,
    _In_ ULONG Length,
    _In_ BOOLEAN Stop)
{
    TEGRAI2C_CURSOR Cursor = { Mdl, NULL, 0 };
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Chunk;

    /* Packet mode has no zero-byte transfer: the payload size field holds the byte count minus one */
    if (!Length)
        return STATUS_NOT_SUPPORTED;
    while (NT_SUCCESS(Status) && Length)
    {
        Chunk = min(Length, TEGRAI2C_MAX_PACKET);
        Length -= Chunk;
        Status = TegraI2cTransferPacket(I2c, Target, Direction, &Cursor, Chunk,
                                        Length ? TEGRAI2C_HEADER_CONTINUE_XFER :
                                        Stop ? 0 : TEGRAI2C_HEADER_REPEAT_START);
    }
    return Status;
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
    NTSTATUS Status = STATUS_SUCCESS;
    size_t Transferred = 0;
    ULONG Index;

    ASSERT(I2c->Base);
    if (TegraI2cRead(I2c, TEGRAI2C_PACKET_TRANSFER_STATUS) & TEGRAI2C_PTS_CONTROLLER_BUSY)
        Status = TegraI2cResetController(I2c);
    if (NT_SUCCESS(Status))
        TegraI2cSetSpeed(I2c, Context->Speed);
    /* FIXME: a locked sequence still ends each request with a stop condition */
    for (Index = 0; NT_SUCCESS(Status) && Index < TransferCount; Index++)
    {
        SPB_TRANSFER_DESCRIPTOR Descriptor;
        PMDL Mdl = NULL;

        SPB_TRANSFER_DESCRIPTOR_INIT(&Descriptor);
        SpbRequestGetTransferParameters(Request, Index, &Descriptor, &Mdl);
        if (Descriptor.TransferLength && !Mdl)
        {
            Status = STATUS_INVALID_PARAMETER;
            break;
        }
        if (Descriptor.DelayInUs)
            KeStallExecutionProcessor(Descriptor.DelayInUs);
        Status = TegraI2cTransfer(I2c, Context, Descriptor.Direction, Mdl, (ULONG)Descriptor.TransferLength,
                                  Index + 1 == TransferCount);
        if (NT_SUCCESS(Status))
            Transferred += Descriptor.TransferLength;
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("TEGRAI2C: %I64x address 0x%x transfer failed 0x%08lx\n", I2c->PhysicalBase, Context->Address, Status);
        ASSERT(I2c->Speed != 0);
        /* The NACK interrupt comes before the controller has sent the STOP condition */
        KeStallExecutionProcessor((2 * 1000000 + I2c->Speed - 1) / I2c->Speed);
        TegraI2cResetController(I2c);
    }
    WdfRequestSetInformation((WDFREQUEST)Request, NT_SUCCESS(Status) ? Transferred : 0);
    SpbRequestComplete(Request, Status);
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

    UNREFERENCED_PARAMETER(ResourcesRaw);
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
    }
    return Status;
}

static
NTSTATUS
TegraI2cEvtDeviceAdd(
    _In_ WDFDRIVER Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    WDF_PNPPOWER_EVENT_CALLBACKS PnpPower;
    WDF_OBJECT_ATTRIBUTES Attributes;
    SPB_CONTROLLER_CONFIG Config;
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
