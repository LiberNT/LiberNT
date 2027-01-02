/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A Realtek debugger card that loses a transmit request goes on sending
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/basicnic/realtek.c"

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

#define FRAME 60

BOOLEAN BasicNicMulticast;

static RTL_ADAPTER Adapter;
static DECLSPEC_ALIGN(256) RTL_DESCRIPTOR Ring[RTL_TX_COUNT];
static UCHAR Registers[0x100], Buffers[RTL_TX_COUNT * RTL_BUFFER_SIZE];
static ULONG RequestRegister, Requests, Lost, CardNext, Sent, Order;
static ULONG Stalls, CompleteAt, LastRequestAt;
static BOOLEAN Stopped;
static UCHAR LinkState;
static KDNET_SHARED_DATA KdNet = { .LinkState = &LinkState };

static VOID Transmit(VOID)
{
    while (Ring[CardNext].Flags & RTL_DESC_OWN)
    {
        CHECK((Ring[CardNext].Flags & (RTL_DESC_FS | RTL_DESC_LS)) == (RTL_DESC_FS | RTL_DESC_LS));
        CHECK(Buffers[CardNext * RTL_BUFFER_SIZE] == (UCHAR)Order);
        Order++;
        Sent++;
        Ring[CardNext].Flags &= ~RTL_DESC_OWN;
        CardNext = (CardNext + 1) % RTL_TX_COUNT;
    }
}

/* A request makes the card send every descriptor it owns, unless it loses the request as a busy card does */
static VOID Request(PVOID Register)
{
    CHECK((PUCHAR)Register == Registers + RequestRegister);
    LastRequestAt = Stalls;
    Requests++;
    if (Lost != 0)
    {
        Lost--;
        return;
    }
    if (!CompleteAt)
        Transmit();
}

static VOID NTAPI WriteUChar(PUCHAR Register, UCHAR Value)
{
    if (Register == Registers + RTL_REG_CR)
    {
        CHECK(Value == 0);
        Stopped = TRUE;
        return;
    }
    CHECK(!Stopped);
    CHECK(Value == RTL_TPPOLL_NPQ);
    Request(Register);
}

static VOID NTAPI WriteUShort(PUSHORT Register, USHORT Value)
{
    if (Stopped)
        return;
    CHECK(Value == RTL_TPPOLL_8125_NPQ);
    Request(Register);
}

static VOID NTAPI WriteULong(PULONG Register, ULONG Value) { CHECK(Stopped); }
static UCHAR NTAPI ReadUChar(PUCHAR Register) { return 0; }
static USHORT NTAPI ReadUShort(PUSHORT Register) { return 0; }
static ULONG NTAPI ReadULong(PULONG Register) { return 0; }

static VOID NTAPI Stall(ULONG Microseconds)
{
    Stalls++;
    if (Stalls == CompleteAt)
        Transmit();
}

static KDNET_EXTENSIBILITY_IMPORTS Imports =
{
    .WriteRegisterUChar = WriteUChar,
    .WriteRegisterUShort = WriteUShort,
    .WriteRegisterULong = WriteULong,
    .ReadRegisterUChar = ReadUChar,
    .ReadRegisterUShort = ReadUShort,
    .ReadRegisterULong = ReadULong,
    .StallExecutionProcessor = Stall
};
PKDNET_EXTENSIBILITY_IMPORTS KdNetExtensibilityImports = &Imports;

static VOID Start(RTL_FAMILY Family, UCHAR ChipFlags, ULONG Register, ULONG Losses)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Ring, sizeof(Ring));
    Adapter.Base = Registers;
    Adapter.Mapped = TRUE;
    Adapter.Family = Family;
    Adapter.ChipFlags = ChipFlags;
    Adapter.TxRing = Ring;
    Adapter.TxBuffers = Buffers;
    Adapter.KdNet = &KdNet;
    LinkState = 1;
    Stopped = FALSE;
    RequestRegister = Register;
    Requests = CardNext = Sent = Order = 0;
    Lost = Losses;
    Stalls = CompleteAt = LastRequestAt = 0;
}

static NTSTATUS Send(UCHAR Mark, ULONG Asynchronous)
{
    NTSTATUS Status;
    ULONG Handle;

    Status = RtlGetTxPacket(&Adapter, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    *(PUCHAR)RtlGetPacketAddress(&Adapter, Handle) = Mark;
    return RtlSendTxPacket(&Adapter, Handle | Asynchronous, FRAME);
}

static VOID Test(RTL_FAMILY Family, UCHAR ChipFlags, ULONG Register)
{
    ULONG Index, Tries;

    /* A card that hears every request gets one for each frame */
    Start(Family, ChipFlags, Register, 0);
    for (Index = 0; Index < 3 * RTL_TX_COUNT; Index++)
        CHECK(Send((UCHAR)Index, (Index & 1) ? TRANSMIT_ASYNC : 0) == STATUS_SUCCESS);
    CHECK(Sent == 3 * RTL_TX_COUNT);
    CHECK(Requests == 3 * RTL_TX_COUNT);

    /* The requests of a whole ring are lost: the ring must not stay full */
    Start(Family, ChipFlags, Register, RTL_TX_COUNT);
    for (Index = 0; Index < RTL_TX_COUNT; Index++)
        CHECK(Send((UCHAR)Index, TRANSMIT_ASYNC) == STATUS_SUCCESS);
    CHECK(Sent == 0);
    for (Tries = 0; Tries < 100 && Send((UCHAR)RTL_TX_COUNT, 0) != STATUS_SUCCESS; Tries++)
        NOTHING;
    CHECK(Tries < 100);
    CHECK(Sent == RTL_TX_COUNT + 1);

    /* The sender of a synchronous frame waits for it, so it asks again */
    Start(Family, ChipFlags, Register, 1);
    CHECK(Send(0, 0) == STATUS_SUCCESS);
    CHECK(Sent == 1);

    /* Frames that are still waiting leave before the card is switched off */
    Start(Family, ChipFlags, Register, 2);
    CHECK(Send(0, TRANSMIT_ASYNC) == STATUS_SUCCESS);
    CHECK(Send(1, TRANSMIT_ASYNC) == STATUS_SUCCESS);
    CHECK(Sent == 0);
    RtlShutdownController(&Adapter);
    CHECK(Sent == 2);
    CHECK(Stopped);
    CHECK(LinkState == 0);

    Start(Family, ChipFlags, Register, 0);
    CompleteAt = 100;
    CHECK(Send(0, 0) == STATUS_SUCCESS);
    CHECK(Sent == 1);
    CHECK(Requests == 1);

    Start(Family, ChipFlags, Register, 0);
    CompleteAt = 10000;
    CHECK(Send(0, 0) == STATUS_SUCCESS);
    CHECK(Sent == 1);
    CHECK(Stalls == CompleteAt);
    CHECK(LastRequestAt < Stalls);

    Start(Family, ChipFlags, Register, 100);
    CHECK(Send(0, 0) == STATUS_IO_TIMEOUT);
    CHECK(Sent == 0);
    CHECK(Stalls == 10000);
    CHECK(LastRequestAt < Stalls);

    Start(Family, ChipFlags, Register, 100);
    CHECK(Send(0, TRANSMIT_ASYNC) == STATUS_SUCCESS);
    RtlShutdownController(&Adapter);
    CHECK(Stopped);
    CHECK(Sent == 0);
    CHECK(Stalls == 10000);
    CHECK(LastRequestAt < Stalls);

    /* A dead card ends the wait */
    Start(Family, ChipFlags, Register, MAXULONG);
    CHECK(Send(0, 0) == STATUS_IO_TIMEOUT);
    CHECK(Sent == 0);
}

int main(void)
{
    Test(RtlFamily8169, 0, RTL_REG_TPPOLL_8169);
    Test(RtlFamily8139, 0, RTL_REG_TPPOLL_8139);
    Test(RtlFamily8169, RTL_CHIP_8125, RTL_REG_TPPOLL_8125);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
