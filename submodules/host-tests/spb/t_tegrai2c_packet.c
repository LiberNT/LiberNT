/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Tegra I2C driver drives the packet-mode FIFOs, clock divisor and reset as the Tegra 3 TRM describes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

static ULONG ReadRegister(volatile ULONG *Register);
static VOID WriteRegister(volatile ULONG *Register, ULONG Value);
static ULONG64 BarrierCount;

#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#undef KeMemoryBarrier
#define READ_REGISTER_ULONG ReadRegister
#define WRITE_REGISTER_ULONG WriteRegister
#define KeMemoryBarrier() ((void)BarrierCount++)
#include "drivers/base/tegrai2c/tegrai2c.c"
#include <hostrt.h>
#include <hostwdf.h>

static const char *Scenario;
#define Check(Condition, What) HOST_CHECK_MSG(Condition, "%s: %s", Scenario, What)
#define BUFFER_MDL(Chain, Address, Count) { .Next = (Chain), .MdlFlags = MDL_MAPPED_TO_SYSTEM_VA, .MappedSystemVa = (Address), .ByteCount = (Count) }

/* Simulated controller, modelled on the TRM packet-mode chapter */
#define MAX_PACKETS 8
typedef struct { ULONG Header[3]; ULONG Bytes; UCHAR Data[8192]; } PACKET;
static PACKET Packets[MAX_PACKETS];
static ULONG PacketCount, WordIndex, PayloadWords;
static ULONG Interrupts, TransferStatus, Cnfg, FifoControl, InterruptMask;
static ULONG RxFifo[4096], RxHead, RxTail, RxArrived, SlowBus;
static ULONG CarWrites[16][2], CarWriteCount;
static ULONG Stalls, NackAt, ResetAt, TxSlots = 8;
static ULONG DeviceAddress, NackAddress, NackData, Stuck, ErrorLatched, IdleBusy;
static UCHAR DeviceByte;
static ULONG CompletePending, ConcurrentIsr, DpcPending;
static void (*IsrHook)(void);

/* A slow bus shifts the read data in one word at a time; a fast one has it all in the FIFO at once */
static ULONG RxLevel(void)
{
    return (SlowBus ? RxArrived : RxTail) - RxHead;
}

/* The controller raises the packet's completion once the bytes left to shift out fit the 8-word RX FIFO */
static void UpdateComplete(void)
{
    if (CompletePending && (!SlowBus || RxArrived == RxTail) && RxLevel() <= 8)
    {
        Interrupts |= 1u << 7;
        CompletePending = 0;
    }
}

static void CompletePacket(PACKET *Packet)
{
    ULONG Address = Packet->Header[2] & ((Packet->Header[2] & (1u << 18)) ? 0x3FF : 0xFE);
    ULONG Length = Packet->Header[1] + 1;
    ULONG Index;

    if (Stuck)
        return;
    if (ErrorLatched || NackAddress || Address != DeviceAddress)
    {
        NackAt = Stalls;
        Interrupts |= 1u << 3;
        TransferStatus |= 1u << 3;
        return;
    }
    if (NackData)
    {
        Interrupts |= 1u << 3;
        TransferStatus |= 1u << 2;
        return;
    }
    if (Packet->Header[2] & (1u << 19))
    {
        for (Index = 0; Index < Length; Index += 4)
        {
            ULONG Byte, Word = 0;
            for (Byte = 0; Byte < 4 && Index + Byte < Length; Byte++)
                Word |= (ULONG)(UCHAR)(DeviceByte++) << (Byte * 8);
            RxFifo[RxTail++] = Word;
        }
    }
    CompletePending = (Packet->Header[2] & (1u << 17)) != 0;
    UpdateComplete();
}

static void PushWord(ULONG Value)
{
    PACKET *Packet = &Packets[PacketCount];

    if (PacketCount == MAX_PACKETS)
    {
        printf("%s: too many packets\n", Scenario);
        exit(1);
    }
    if (WordIndex < 3)
    {
        Packet->Header[WordIndex++] = Value;
        if (WordIndex == 3)
            PayloadWords = (Packet->Header[2] & (1u << 19)) ? 0 : (Packet->Header[1] + 1 + 3) / 4;
    }
    else
    {
        ULONG Byte;
        for (Byte = 0; Byte < 4 && Packet->Bytes < Packet->Header[1] + 1; Byte++)
            Packet->Data[Packet->Bytes++] = (UCHAR)(Value >> (Byte * 8));
        PayloadWords--;
        WordIndex++;
    }
    if (WordIndex >= 3 && !PayloadWords)
    {
        PacketCount++;
        WordIndex = 0;
        CompletePacket(Packet);
        if (ConcurrentIsr && IsrHook)
            IsrHook();
    }
}

static ULONG ReadController(ULONG Offset)
{
    switch (Offset)
    {
        case 0x000: return Cnfg;
        case 0x054:
        {
            ULONG Word = RxLevel() ? RxFifo[RxHead++] : 0;

            UpdateComplete();
            return Word;
        }
        case 0x058: return TransferStatus | IdleBusy;
        case 0x05C: return FifoControl;
        case 0x060: return (TxSlots << 4) | (ULONG)min(RxLevel(), 8u);
        case 0x064: return InterruptMask;
        case 0x068: return Interrupts | (TxSlots ? 2u : 0) | (RxLevel() > ((FifoControl >> 2) & 7) ? 1u : 0);
    }
    printf("%s: read of 0x%x\n", Scenario, Offset);
    exit(1);
}

static void WriteController(ULONG Offset, ULONG Value)
{
    switch (Offset)
    {
        case 0x000: Cnfg = Value; return;
        case 0x050: PushWord(Value); return;
        case 0x05C:
            FifoControl = Value & ~3u;
            if (Value & 3)
            {
                RxHead = RxTail = RxArrived = 0;
                WordIndex = 0;

            }
            return;
        case 0x064: InterruptMask = Value & ~0x80u; return;
        case 0x068:
            /* Surface RT: writing 1 to a clear NOACK bit sets it and latches PTS NOACK_FOR_DATA until the next reset */
            if ((Value & (1u << 3)) && !(Interrupts & (1u << 3)))
            {
                ErrorLatched = 1;
                Interrupts |= 1u << 3;
                TransferStatus |= 0x04;
                return;
            }
            Interrupts &= ~(Value & 0x7FC);
            return;
    }
    printf("%s: write of 0x%x\n", Scenario, Offset);
    exit(1);
}

typedef struct _REQUEST
{
    ULONG Count;
    SPB_TRANSFER_DESCRIPTOR Descriptor[4];
    PMDL Mdl[4];
    NTSTATUS Status;
    size_t Information;
} REQUEST;

static ULONG64 TimerUs, TimerStarts, TimerStops, Expiries;
static ULONG ServiceRuns, CompletedIdle;
static PTEGRAI2C Current;
static UCHAR Registers[TEGRAI2C_SIZE], CarSpace[TEGRAI2C_CAR_SIZE];

VOID NTAPI
KeStallExecutionProcessor(ULONG Microseconds)
{
    Stalls += Microseconds;
    HostSetInterruptTime(KeQueryInterruptTime() + (ULONG64)Microseconds * 10);
}

static VOID
WriteClock(ULONG Offset, ULONG Value)
{
    const TEGRAI2C_PERIPHERAL *Peripheral = Current->Peripheral;

    if (Offset == Peripheral->ResetSet && ResetAt == ~0u)
        ResetAt = Stalls;
    if (Offset == Peripheral->ResetClear)
    {
        Cnfg = 0x800;
        Interrupts = TransferStatus = ErrorLatched = 0;
        RxHead = RxTail = WordIndex = 0;
    }
    CarWrites[CarWriteCount][0] = Offset;
    CarWrites[CarWriteCount][1] = Value;
    CarWriteCount++;
}

static ULONG
ReadRegister(volatile ULONG *Register)
{
    return ReadController((ULONG)((PUCHAR)Register - Registers));
}

static VOID
WriteRegister(volatile ULONG *Register, ULONG Value)
{
    PUCHAR Address = (PUCHAR)Register;

    if (Address >= CarSpace && Address < CarSpace + sizeof(CarSpace))
        WriteClock((ULONG)(Address - CarSpace), Value);
    else
        WriteController((ULONG)(Address - Registers), Value);
}

/* The context of the device and of the target is the object itself */
static PVOID NTAPI
GetTypedContext(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO Type)
{
    return Handle;
}

static BOOLEAN NTAPI
TimerStart(PWDF_DRIVER_GLOBALS Globals, WDFTIMER Timer, LONGLONG DueTime)
{
    TimerUs = -DueTime / 10;
    TimerStarts++;
    return FALSE;
}

static BOOLEAN NTAPI
TimerStop(PWDF_DRIVER_GLOBALS Globals, WDFTIMER Timer, BOOLEAN Wait)
{
    TimerStops++;
    return FALSE;
}

static VOID NTAPI
SetInformation(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, ULONG_PTR Information)
{
    ((REQUEST *)Request)->Information = Information;
}

static VOID NTAPI
GetTransferParameters(PSPB_DRIVER_GLOBALS Globals, SPBREQUEST Handle, ULONG Index, PSPB_TRANSFER_DESCRIPTOR Descriptor, PMDL *Mdl)
{
    REQUEST *Request = (REQUEST *)Handle;

    HOST_CHECK(Descriptor->Size == sizeof(*Descriptor) && Index < Request->Count);
    *Descriptor = Request->Descriptor[Index];
    *Mdl = Request->Mdl[Index];
}

static VOID NTAPI
CompleteRequest(PSPB_DRIVER_GLOBALS Globals, SPBREQUEST Request, NTSTATUS Status)
{
    CompletedIdle = Current->State == TegraI2cIdle && !Current->Request && TimerStops;
    ((REQUEST *)Request)->Status = Status;
}

SPBFUNC SpbFunctions[SpbFunctionTableNumEntries];
PSPB_DRIVER_GLOBALS SpbDriverGlobals;

static void ConcurrentInterrupt(void);

static void Reset(PTEGRAI2C I2c, ULONG64 Base)
{
    memset(Packets, 0, sizeof(Packets));
    PacketCount = WordIndex = PayloadWords = 0;
    Interrupts = TransferStatus = Cnfg = FifoControl = InterruptMask = 0;
    RxHead = RxTail = RxArrived = SlowBus = CompletePending = ConcurrentIsr = DpcPending = 0;
    IsrHook = ConcurrentInterrupt;
    CarWriteCount = 0;
    Stalls = 0;
    HostSetInterruptTime(0);
    Expiries = TimerUs = TimerStarts = TimerStops = BarrierCount = 0;
    ServiceRuns = CompletedIdle = 0;
    TxSlots = 8;
    NackAt = 0;
    ResetAt = ~0u;
    DeviceAddress = 0x2C << 1;
    NackAddress = NackData = Stuck = ErrorLatched = IdleBusy = 0;
    DeviceByte = 0x40;
    memset(I2c, 0, sizeof(*I2c));
    Current = I2c;
    I2c->Base = Registers;
    I2c->Car = CarSpace;
    I2c->PhysicalBase = Base;
    I2c->Peripheral = TegraI2cPeripheralOf(Base);
    I2c->Speed = 400000;
}

static int Pending(void)
{
    while (SlowBus && RxArrived < RxTail && RxLevel() < 8 && !(ReadController(0x068) & (InterruptMask | 0x80)))
    {
        RxArrived++;
        UpdateComplete();
    }
    return (ReadController(0x068) & (InterruptMask | 0x80)) != 0;
}

static void ConcurrentInterrupt(void)
{
    BOOLEAN Queue;

    if (TegraI2cMaskInterrupt(Current, &Queue) && Queue)
        DpcPending = 1;
}

static void Pump(PTEGRAI2C I2c)
{
    BOOLEAN Expired, Queue;
    ULONG Guard;

    for (Guard = 0; Guard < 10000 && I2c->Request; Guard++)
    {
        if (DpcPending)
        {
            DpcPending = 0;
            ServiceRuns++;
            TegraI2cDeferred(I2c);
            continue;
        }
        if (!Pending())
        {
            Check(I2c->State == TegraI2cActive, "a quiet controller means an active transfer");
            HostSetInterruptTime(I2c->Deadline);
            Expiries++;
            KeAcquireSpinLockAtDpcLevel(&I2c->Lock);
            Expired = TegraI2cExpire(I2c, KeQueryInterruptTime());
            KeReleaseSpinLockFromDpcLevel(&I2c->Lock);
            Check(Expired, "the timeout ends a transfer the controller never finishes");
        }
        else
        {
            Check(TegraI2cMaskInterrupt(I2c, &Queue) && Queue, "the interrupt belongs to the active transfer");
            Check(InterruptMask == 0, "the interrupt source is masked until the DPC has run");
        }
        ServiceRuns++;
        TegraI2cDeferred(I2c);
    }
    Check(!I2c->Request, "the request completes");
}

static NTSTATUS Run(PTEGRAI2C I2c, PTEGRAI2C_TARGET Target, REQUEST *Request);

static NTSTATUS One(PTEGRAI2C I2c, PTEGRAI2C_TARGET Target, SPB_TRANSFER_DIRECTION Direction, PMDL Mdl, ULONG Length)
{
    REQUEST Request = { 1, { { 0, Direction, Length, 0 } }, { Mdl }, -1, 0 };

    return Run(I2c, Target, &Request);
}

static NTSTATUS Run(PTEGRAI2C I2c, PTEGRAI2C_TARGET Target, REQUEST *Request)
{
    TegraI2cRunSequence((WDFDEVICE)I2c, (SPBTARGET)Target, (SPBREQUEST)Request, Request->Count);
    Pump(I2c);
    return Request->Status;
}

int main(void)
{
    TEGRAI2C I2c;
    TEGRAI2C_TARGET Target = { 0x2C, 0, 400000 };
    static UCHAR Command[2] = { 0x01, 0x00 }, Report[30], Big[5000];
    MDL WriteMdl = BUFFER_MDL(NULL, Command, 2);
    MDL ReadTail = BUFFER_MDL(NULL, Report + 7, 23);
    MDL ReadHead = BUFFER_MDL(&ReadTail, Report, 7);
    MDL BigMdl = BUFFER_MDL(NULL, Big, sizeof(Big));
    const TEGRAI2C_PERIPHERAL *Peripheral;
    NTSTATUS Status;
    ULONG Index;
    KIRQL Irql;

    HostWdfSet(WdfObjectGetTypedContextWorker, GetTypedContext);
    HostWdfSet(WdfTimerStart, TimerStart);
    HostWdfSet(WdfTimerStop, TimerStop);
    HostWdfSet(WdfRequestSetInformation, SetInformation);
    SpbFunctions[SpbRequestGetTransferParametersTableIndex] = (SPBFUNC)GetTransferParameters;
    SpbFunctions[SpbRequestCompleteTableIndex] = (SPBFUNC)CompleteRequest;
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);

    Scenario = "controller table";
    Peripheral = TegraI2cPeripheralOf(0x7000C000);
    Check(Peripheral && Peripheral->ClockSource == 0x124 && Peripheral->ResetSet == 0x300 &&
          Peripheral->ResetClear == 0x304 && Peripheral->ClockEnableSet == 0x320 && Peripheral->Bit == 1u << 12,
          "I2C1 is CLK_SOURCE_I2C1, RST_DEV_L/CLK_ENB_L bit 12");
    Peripheral = TegraI2cPeripheralOf(0x7000C700);
    Check(Peripheral && Peripheral->ClockSource == 0x3C4 && Peripheral->ResetSet == 0x430 &&
          Peripheral->ClockEnableSet == 0x440 && Peripheral->Bit == 1u << 7, "I2C4 is CLK_SOURCE_I2C4, V bit 7");
    Peripheral = TegraI2cPeripheralOf(0x7000D000);
    Check(Peripheral && Peripheral->ClockSource == 0x128 && Peripheral->ResetSet == 0x308 &&
          Peripheral->Bit == 1u << 15, "I2C5 is CLK_SOURCE_DVC_I2C, H bit 15");
    Check(!TegraI2cPeripheralOf(0x7000C100), "unknown base");

    Scenario = "clock divisor";
    Check(TegraI2cClockSource(100000) == 509, "100 kHz: 408 MHz / (8 * 510)");
    Check(TegraI2cClockSource(400000) == 127, "400 kHz: 408 MHz / (8 * 128) = 398 kHz");
    Check(TegraI2cClockSource(1000000) == 127, "above fast mode clamps to 400 kHz");
    Check(TEGRAI2C_MIN_SPEED == 779 && TegraI2cClockSource(TEGRAI2C_MIN_SPEED) <= 0xFFFF, "slowest SCL fits 16 bits");

    Scenario = "speed change";
    Reset(&I2c, 0x7000C000);
    TegraI2cSetSpeed(&I2c, 400000);
    Check(CarWriteCount == 0, "same speed leaves CLK_SOURCE alone");
    TegraI2cSetSpeed(&I2c, 100000);
    Check(CarWriteCount == 1 && CarWrites[0][0] == 0x124 && CarWrites[0][1] == 509 && I2c.Speed == 100000,
          "PLLP source, divisor 509");

    Scenario = "controller reset";
    Reset(&I2c, 0x7000C400);
    RxTail = 3;
    Interrupts = 0x0F4;
    Status = TegraI2cResetController(&I2c);
    Check(Status == STATUS_SUCCESS, "status");
    Check(CarWriteCount == 2 && CarWrites[0][0] == 0x308 && CarWrites[0][1] == 1u << 22 &&
          CarWrites[1][0] == 0x30C && CarWrites[1][1] == 1u << 22, "RST_DEV_H_SET then RST_DEV_H_CLR bit 22");
    Check(Cnfg == 0xC00, "NEW_MASTER_FSM | PACKET_MODE_EN");
    Check(Interrupts == 0 && InterruptMask == 0, "status cleared, interrupts masked");
    Check(TransferStatus == 0, "no NACK error latched by the reset sequence");
    DeviceAddress = 0x2C << 1;
    Status = One(&I2c, &Target, SpbTransferDirectionToDevice, &WriteMdl, 2);
    Check(Status == STATUS_SUCCESS, "a transfer after the reset succeeds");

    Scenario = "register read: write, repeated start, read into an MDL chain";
    Reset(&I2c, 0x7000C000);
    {
        REQUEST Request = { 2, { { 0, SpbTransferDirectionToDevice, 2, 0 }, { 0, SpbTransferDirectionFromDevice, 30, 0 } },
                            { &WriteMdl, &ReadHead }, -1, 0 };

        Status = Run(&I2c, &Target, &Request);
        Check(Status == STATUS_SUCCESS && Request.Information == 32, "write and read status");
    }
    Check(PacketCount == 2, "two packets");
    Check((Packets[0].Header[0] & 0xF0FF) == 0x0010 && Packets[0].Header[1] == 1, "write header: I2C request, 2 bytes");
    Check(Packets[0].Header[2] == ((1u << 17) | (1u << 16) | (0x2C << 1)), "write ends with a repeated start");
    Check(Packets[0].Bytes == 2 && Packets[0].Data[0] == 0x01 && Packets[0].Data[1] == 0x00, "write payload");
    Check(Packets[1].Header[1] == 29, "read payload size is bytes - 1");
    Check(Packets[1].Header[2] == ((1u << 17) | (1u << 19) | (0x2C << 1)), "read ends with a stop");
    Check(((Packets[1].Header[0] >> 16) & 0xFF) == ((Packets[0].Header[0] >> 16) & 0xFF) + 1, "packet ids advance");
    for (Index = 0; Index < 30; Index++)
        Check(Report[Index] == (UCHAR)(0x40 + Index), "read bytes land in order across the MDL chain");
    Check(RxHead == RxTail && Interrupts == 0, "FIFO drained, completion acknowledged");

    Scenario = "10-bit address";
    Reset(&I2c, 0x7000C000);
    Target.Address = 0x2A5;
    Target.TenBit = 1;
    DeviceAddress = 0x2A5;
    WriteMdl.Next = NULL;
    Status = One(&I2c, &Target, SpbTransferDirectionToDevice, &WriteMdl, 2);
    Check(Status == STATUS_SUCCESS && Packets[0].Header[2] == ((1u << 17) | (1u << 18) | 0x2A5), "10-bit header");
    Target.Address = 0x2C;
    Target.TenBit = 0;

    Scenario = "write longer than one packet";
    Reset(&I2c, 0x7000C000);
    for (Index = 0; Index < sizeof(Big); Index++)
        Big[Index] = (UCHAR)(Index * 7);
    Status = One(&I2c, &Target, SpbTransferDirectionToDevice, &BigMdl, sizeof(Big));
    Check(Status == STATUS_SUCCESS && PacketCount == 2, "two packets");
    Check(Packets[0].Header[1] == 4095 && (Packets[0].Header[2] & (1u << 15)), "4096 bytes then continue");
    Check(Packets[1].Header[1] == sizeof(Big) - 4097 && !(Packets[1].Header[2] & ((1u << 15) | (1u << 16))),
          "remainder ends with a stop");
    for (Index = 0; Index < sizeof(Big); Index++)
        Check((Index < 4096 ? Packets[0].Data[Index] : Packets[1].Data[Index - 4096]) == (UCHAR)(Index * 7),
              "payload packed little-endian");

    Scenario = "address NACK";
    Reset(&I2c, 0x7000C000);
    NackAddress = 1;
    Status = One(&I2c, &Target, SpbTransferDirectionFromDevice, &ReadHead, 30);
    Check(Status == STATUS_NO_SUCH_DEVICE, "no device at the address");

    Scenario = "data NACK";
    Reset(&I2c, 0x7000C000);
    NackData = 1;
    Status = One(&I2c, &Target, SpbTransferDirectionToDevice, &WriteMdl, 2);
    Check(Status == STATUS_DEVICE_PROTOCOL_ERROR, "protocol error");

    Scenario = "bus stuck";
    Reset(&I2c, 0x7000C000);
    Stuck = 1;
    Status = One(&I2c, &Target, SpbTransferDirectionFromDevice, &ReadHead, 30);
    Check(Status == STATUS_IO_TIMEOUT, "timeout");
    Check(TimerUs >= TEGRAI2C_TIMEOUT_BASE_US && TimerUs < TEGRAI2C_TIMEOUT_BASE_US + 10000, "bounded wait");
    Check(Stalls <= 100, "the processor only waits out the STOP condition, never polls");

    Scenario = "zero-length transfer";
    Reset(&I2c, 0x7000C000);
    Status = One(&I2c, &Target, SpbTransferDirectionToDevice, NULL, 0);
    Check(Status == STATUS_NOT_SUPPORTED && PacketCount == 0 && WordIndex == 0, "nothing reaches the FIFO");

    Scenario = "MDL shorter than the transfer";
    Reset(&I2c, 0x7000C000);
    Status = One(&I2c, &Target, SpbTransferDirectionToDevice, &WriteMdl, 3);
    Check(Status == STATUS_INVALID_PARAMETER, "invalid parameter");

    Scenario = "idle controller that reports CONTROLLER_BUSY (Surface RT) is not reset before a request";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionToDevice, 2, 0 } }, { &WriteMdl }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        IdleBusy = 1;
        Run(&I2c, &Target, &Request);
        Check(Request.Status == STATUS_SUCCESS && Request.Information == 2, "the write completes");
        Check(CarWriteCount == 0, "no RST_DEV write before or after a good transfer");
        Check(PacketCount == 1, "one packet reaches the FIFO");
    }

    Scenario = "address NACK at 400 kHz: the STOP gets two SCL periods before the reset";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, 30, 0 } }, { &ReadHead }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        NackAddress = 1;
        Run(&I2c, &Target, &Request);
        Check(Request.Status == STATUS_NO_SUCH_DEVICE && Request.Information == 0, "no device at the address");
        Check(ResetAt != ~0u, "the controller is reset after the NACK");
        Check(ResetAt - NackAt >= 5, "2 / 400 kHz = 5 us between the NACK and RST_DEV_H_SET");
    }

    Scenario = "address NACK at 100 kHz: the STOP gets two SCL periods before the reset";
    {
        TEGRAI2C_TARGET Slow = { 0x2C, 0, 100000 };
        REQUEST Request = { 1, { { 0, SpbTransferDirectionToDevice, 2, 0 } }, { &WriteMdl }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        NackAddress = 1;
        Run(&I2c, &Slow, &Request);
        Check(Request.Status == STATUS_NO_SUCH_DEVICE, "no device at the address");
        Check(ResetAt != ~0u && ResetAt - NackAt >= 20, "2 / 100 kHz = 20 us between the NACK and RST_DEV_H_SET");
    }

    Scenario = "a request that times out still resets the controller";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, 30, 0 } }, { &ReadHead }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        IdleBusy = 1;
        Stuck = 1;
        Run(&I2c, &Target, &Request);
        Check(Request.Status == STATUS_IO_TIMEOUT && Request.Information == 0, "timeout reported, nothing transferred");
        Check(CarWriteCount == 2 && CarWrites[0][0] == 0x308 && CarWrites[1][0] == 0x30C,
              "RST_DEV_H_SET then RST_DEV_H_CLR after the failure");
    }

    Scenario = "a request on a controller that has not finished returns without waiting";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, 30, 0 } }, { &ReadHead }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        Stuck = 1;
        TegraI2cRunSequence((WDFDEVICE)&I2c, (SPBTARGET)&Target, (SPBREQUEST)&Request, 1);
        Check(Stalls == 0, "the processor is not held while the controller works");
        Check(Request.Status == -1 && I2c.State == TegraI2cActive, "the request stays pending");
        Check(TimerStarts == 1 && TimerUs >= TEGRAI2C_TIMEOUT_BASE_US, "a timeout is armed");
        Check(BarrierCount == 1 && InterruptMask != 0, "the interrupts are enabled last");
        Pump(&I2c);
        Check(Request.Status == STATUS_IO_TIMEOUT, "the timeout completes it");
    }

    Scenario = "a stale timer callback leaves a running request alone";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, 30, 0 } }, { &ReadHead }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        Stuck = 1;
        TegraI2cRunSequence((WDFDEVICE)&I2c, (SPBTARGET)&Target, (SPBREQUEST)&Request, 1);
        KeAcquireSpinLockAtDpcLevel(&I2c.Lock);
        Check(!TegraI2cExpire(&I2c, I2c.Deadline - 1) && I2c.State == TegraI2cActive && InterruptMask != 0,
              "before the deadline");
        Check(TegraI2cExpire(&I2c, I2c.Deadline) && I2c.State == TegraI2cDone && InterruptMask == 0, "at the deadline");
        Check(!TegraI2cExpire(&I2c, I2c.Deadline + 1), "a transfer that already ended is not failed again");
        KeReleaseSpinLockFromDpcLevel(&I2c.Lock);
        TegraI2cDeferred(&I2c);
        Check(Request.Status == STATUS_IO_TIMEOUT && I2c.State == TegraI2cIdle, "completed once");
    }

    Scenario = "a slave that answers late is waited for: the Surface RT cover took up to 62.5 ms, Linux waits 100 ms plus the byte time";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, 30, 0 } }, { &ReadHead }, -1, 0 };
        ULONG64 Start;

        Reset(&I2c, 0x7000C000);
        Stuck = 1;
        Start = KeQueryInterruptTime();
        TegraI2cRunSequence((WDFDEVICE)&I2c, (SPBTARGET)&Target, (SPBREQUEST)&Request, 1);
        KeAcquireSpinLockAtDpcLevel(&I2c.Lock);
        Check(!TegraI2cExpire(&I2c, Start + 625000) && I2c.State == TegraI2cActive, "still waiting after 62.5 ms");
        Check(!TegraI2cExpire(&I2c, Start + 1000000) && I2c.State == TegraI2cActive, "still waiting after 100 ms");
        Check(TegraI2cExpire(&I2c, I2c.Deadline) && I2c.State == TegraI2cDone, "a slave that never answers still times out");
        KeReleaseSpinLockFromDpcLevel(&I2c.Lock);
        TegraI2cDeferred(&I2c);
        Check(Request.Status == STATUS_IO_TIMEOUT && I2c.State == TegraI2cIdle, "completed once");
    }

    Scenario = "an interrupt the firmware left asserted with no transfer running is masked, not ignored";
    {
        BOOLEAN Queue = TRUE;

        Reset(&I2c, 0x7000C400);
        InterruptMask = 0x88;
        Interrupts = 0x80;
        Check(TegraI2cMaskInterrupt(&I2c, &Queue) && !Queue && InterruptMask == 0, "claimed and masked, no DPC");
        InterruptMask = 0;
        Interrupts = 0x80;
        Check(TegraI2cMaskInterrupt(&I2c, &Queue) && !Queue && Interrupts == 0,
              "a packet completion has no mask bit: claimed and cleared, or the level line storms");
        Interrupts = 0;
        InterruptMask = 0x08;
        Check(!TegraI2cMaskInterrupt(&I2c, &Queue) && InterruptMask == 0x08, "nothing asserted: not ours");
    }

    Scenario = "a write larger than the TX FIFO continues from the interrupt";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionToDevice, 100, 0 } }, { &BigMdl }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        TxSlots = 2;
        for (Index = 0; Index < sizeof(Big); Index++)
            Big[Index] = (UCHAR)(Index * 5);
        Status = Run(&I2c, &Target, &Request);
        Check(Status == STATUS_SUCCESS && Request.Information == 100 && PacketCount == 1, "one packet of 100 bytes");
        Check(ServiceRuns >= 13, "two FIFO words per interrupt");
        for (Index = 0; Index < 100; Index++)
            Check(Packets[0].Data[Index] == (UCHAR)(Index * 5), "payload in order");
        Check(CompletedIdle, "the request completes after the driver is idle and the timer stopped");
    }

    Scenario = "a long read does not interrupt once per word";
    {
        static UCHAR Descriptor[2339];
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, sizeof(Descriptor), 0 } }, { NULL }, -1, 0 };
        MDL DescriptorMdl = BUFFER_MDL(NULL, Descriptor, sizeof(Descriptor));

        Request.Mdl[0] = &DescriptorMdl;
        Reset(&I2c, 0x7000C000);
        SlowBus = 1;
        Status = Run(&I2c, &Target, &Request);
        Check(Status == STATUS_SUCCESS && Request.Information == sizeof(Descriptor), "2339 bytes read");
        for (Index = 0; Index < sizeof(Descriptor); Index++)
            Check(Descriptor[Index] == (UCHAR)(0x40 + Index), "bytes in order");
        Check(((FifoControl >> 2) & 7) != 0, "the RX trigger level is raised above one word");
        Check(ServiceRuns <= (sizeof(Descriptor) + 3) / 4 / 3, "one interrupt for several words, not one per word");
    }

    Scenario = "a read larger than the RX FIFO is drained from the interrupt";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionFromDevice, 100, 0 } }, { &BigMdl }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        memset(Big, 0, 100);
        Status = Run(&I2c, &Target, &Request);
        Check(Status == STATUS_SUCCESS && Request.Information == 100, "100 bytes read");
        Check(ServiceRuns == 3, "eight FIFO words at the start, then per interrupt, 25 words");
        for (Index = 0; Index < 100; Index++)
            Check(Big[Index] == (UCHAR)(0x40 + Index), "bytes in order");
    }

    Scenario = "a packet that completes while the driver is still starting it";
    {
        REQUEST Request = { 1, { { 0, SpbTransferDirectionToDevice, 2, 0 } }, { &WriteMdl }, -1, 0 };

        Reset(&I2c, 0x7000C400);
        ConcurrentIsr = 1;
        Status = Run(&I2c, &Target, &Request);
        Check(Status == STATUS_SUCCESS && Request.Information == 2, "the interrupt on the other processor is not lost");
        Check(Expiries == 0 && TimerStarts == 1, "completed by the interrupt, not by the timeout");
    }

    Scenario = "interrupt controller source";
    {
        ULONG Offset, Bit;

        Check(TegraI2cIctlrSource(70, &Offset, &Bit) && Offset == 0x124 && Bit == 1u << 6, "I2C1: INTID 70 is source 38");
        Check(TegraI2cIctlrSource(32, &Offset, &Bit) && Offset == 0x024 && Bit == 1, "source 0");
        Check(!TegraI2cIctlrSource(31, &Offset, &Bit), "a PPI is not a source");
        Check(!TegraI2cIctlrSource(32 + 5 * 32, &Offset, &Bit), "past the fifth controller");
    }

    return HOST_CHECK_DONE();
}
