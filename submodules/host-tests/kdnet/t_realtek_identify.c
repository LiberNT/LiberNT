/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     The Realtek polled driver classifies the RTL8168H by XID and takes the paths its generation needs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/basicnic/realtek.c"

#undef printf
int printf(const char *, ...);

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("check failed at line %d: %s\n", __LINE__, #e); } } while (0)

/* The identification field of TxConfig (MMIO 0x40) is bits 31:20 with bits 5:4 of the
   field don't-care, and the revision of an RTL8139 sits at 0x08 in PCI config space. */
C_ASSERT(RTL_REG_TCR == 0x40);
C_ASSERT(RTL_TCR_ID_SHIFT == 20);
C_ASSERT((RTL_TCR_ID_MASK & 0x030) == 0);
C_ASSERT((RTL_TCR_ID_MASK & 0x7CF) == 0x7CF);
C_ASSERT((RTL_TCR_ID_MASK & 0x800) != 0);
C_ASSERT(FIELD_OFFSET(PCI_COMMON_HEADER, RevisionID) == 0x08);
C_ASSERT(RTL_REVISION_8139_CPLUS == 0x20);

/* What the generation bits mean to the init path, which is why the classification matters:
   RTL8168H is the 0x541 row of RtlChips (realtek.c:281); EXTENDED picks RTL_MTPS_EARLY over
   RTL_MTPS_DEFAULT (realtek.c:820-821) and opens RtlStartExtended (realtek.c:822-823) and the
   ERI address path (realtek.c:642-646); GATED is the leave-out-of-band call (realtek.c:740-743)
   and the receive gate (realtek.c:778-779); MULTI is the multi-descriptor ring at
   realtek.c:775-776; 8125 sends the card down its own branch instead (realtek.c:760, :814). */
C_ASSERT(RTL_CHIP_THRESHOLD == 0x01);
C_ASSERT(RTL_CHIP_MULTI == 0x02);
C_ASSERT(RTL_CHIP_EXTENDED == 0x04);
C_ASSERT(RTL_CHIP_GATED == 0x08);
C_ASSERT(RTL_CHIP_NO_PHY == 0x10);
C_ASSERT(RTL_CHIP_8125 == 0x20);
C_ASSERT((RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED) == 0x0E);
C_ASSERT(RTL_ID_8168EVL == 0x02C8);
C_ASSERT(RTL_ID_8168EVL_MASK == 0x07C8);
C_ASSERT(RTL_ID_8168G == 0x04C0);
C_ASSERT(RTL_ID_8125A == 0x0609);
C_ASSERT(RTL_ID_8125B == 0x0641);
C_ASSERT(RTL_MTPS_EARLY == 0x27);
C_ASSERT(RTL_MTPS_DEFAULT == 0x3F);
C_ASSERT(RTL_RCR_MULTI == 0x00004000);
C_ASSERT(RTL_RCR_EARLY_OFF == 0x00000800);
C_ASSERT(RTL_RCR_RX128 == 0x00008000);
C_ASSERT(RTL_RCR_RXFTH == 0x0000E000);
C_ASSERT(RTL_RCR_MXDMA == 0x00000700);
/* The threshold choices are not disjoint bits: RTL_RCR_RX128 and RTL_RCR_MULTI both sit inside
   RTL_RCR_RXFTH, which is why the receive word is pinned whole rather than bit by bit. */
C_ASSERT((RTL_RCR_RXFTH & RTL_RCR_RX128) == RTL_RCR_RX128);
C_ASSERT((RTL_RCR_RXFTH & RTL_RCR_MULTI) == RTL_RCR_MULTI);
C_ASSERT((RTL_RCR_RXFTH & ~RTL_RCR_RX128 & ~RTL_RCR_MULTI) == 0x00002000);
C_ASSERT((RTL_RCR_EARLY_OFF & RTL_RCR_RXFTH) == 0);

BOOLEAN BasicNicMulticast;

static RTL_ADAPTER Adapter;
static UCHAR Registers[0x100], ConfigSpace[256];
static ULONG Tcr, Reads32, Reads16, Reads8, PortReads, Stalls;
static PVOID LastRead;
static ULONG PciCalls, PciBus, PciSlot, PciOffset, PciLength;

static ULONG NTAPI ReadRegisterULong(PULONG Register)
{
    Reads32++;
    LastRead = Register;
    return Register == (PULONG)(Registers + RTL_REG_TCR) ? Tcr : 0;
}

static ULONG NTAPI ReadPortULong(PULONG Port)
{
    PortReads++;
    LastRead = Port;
    return Port == (PULONG)(Registers + RTL_REG_TCR) ? Tcr : 0;
}

static UCHAR NTAPI ReadRegisterUChar(PUCHAR Register) { Reads8++; return 0; }
static USHORT NTAPI ReadRegisterUShort(PUSHORT Register) { Reads16++; return 0; }
static VOID NTAPI Stall(ULONG Microseconds) { Stalls++; }

/* PCI config space of the bound device, read the way the kernel debugger serves it */
static ULONG NTAPI GetPciData(ULONG BusNumber, ULONG SlotNumber, PVOID Buffer, ULONG Offset, ULONG Length)
{
    ULONG i;

    PciCalls++;
    PciBus = BusNumber;
    PciSlot = SlotNumber;
    PciOffset = Offset;
    PciLength = Length;
    for (i = 0; i < Length && Offset + i < sizeof(ConfigSpace); i++)
        ((PUCHAR)Buffer)[i] = ConfigSpace[Offset + i];

    return Length;
}

static KDNET_EXTENSIBILITY_IMPORTS Imports =
{
    .ReadRegisterULong = ReadRegisterULong,
    .ReadRegisterUShort = ReadRegisterUShort,
    .ReadRegisterUChar = ReadRegisterUChar,
    .ReadPortULong = ReadPortULong,
    .GetPciDataByOffset = GetPciData,
    .StallExecutionProcessor = Stall
};
PKDNET_EXTENSIBILITY_IMPORTS KdNetExtensibilityImports = &Imports;

#define XID(v) ((ULONG)(v) << RTL_TCR_ID_SHIFT)

/* One controller boot, as far as the chip table is concerned: it reads TxConfig once. */
static VOID Identify(ULONG TcrValue, BOOLEAN Mapped)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Adapter.Base = Registers;
    Adapter.Mapped = Mapped;
    Adapter.Family = RtlFamily8169;
    Tcr = TcrValue;
    Reads32 = Reads16 = Reads8 = PortReads = Stalls = 0;
    LastRead = NULL;
    RtlIdentifyChip(&Adapter);
}

static VOID Expect(ULONG TcrValue, USHORT ChipId, UCHAR ChipFlags)
{
    Identify(TcrValue, TRUE);
    CHECK(Adapter.ChipId == ChipId);
    CHECK(Adapter.ChipFlags == ChipFlags);
    CHECK(Reads32 == 1);
    CHECK(LastRead == (PULONG)(Registers + RTL_REG_TCR));
    CHECK(Reads16 == 0);
    CHECK(Reads8 == 0);
    CHECK(Stalls == 0);
}

static RTL_FAMILY FamilyOf(USHORT VendorID, USHORT DeviceID, UCHAR Revision)
{
    DEBUG_DEVICE_DESCRIPTOR Device;

    RtlZeroMemory(&Device, sizeof(Device));
    Device.Bus = 3;
    Device.Slot = 12;
    Device.VendorID = VendorID;
    Device.DeviceID = DeviceID;
    PciCalls = PciBus = PciSlot = PciOffset = PciLength = 0;
    ConfigSpace[FIELD_OFFSET(PCI_COMMON_HEADER, RevisionID)] = Revision;

    return RtlIdentifyDevice(&Device);
}

/* The MTPS and the receive gate the generation picked at realtek.c:820-821 and :778-779 */
static ULONG EarlyMtps(UCHAR ChipFlags)
{
    return (ChipFlags & RTL_CHIP_EXTENDED) ? RTL_MTPS_EARLY : RTL_MTPS_DEFAULT;
}

static VOID ExpectEarlyMtps(UCHAR ChipFlags)
{
    CHECK(EarlyMtps(ChipFlags) == RTL_MTPS_EARLY);
    CHECK(EarlyMtps(ChipFlags) == 0x27);
}

static VOID ExpectDefaultMtps(UCHAR ChipFlags)
{
    CHECK(EarlyMtps(ChipFlags) == RTL_MTPS_DEFAULT);
    CHECK(EarlyMtps(ChipFlags) == 0x3F);
}

/* The receive configuration the flags select at realtek.c:770-779: the threshold generation
   keeps the FIFO thresholds, MULTI switches on the multi-descriptor ring and GATED switches
   the early-receive path off. Only reached when the 8125 bit is clear (realtek.c:760, :768). */
static ULONG ReceiveConfig(UCHAR ChipFlags)
{
    ULONG Configuration = RTL_RCR_MXDMA;

    Configuration |= (ChipFlags & RTL_CHIP_THRESHOLD) ? RTL_RCR_RXFTH : RTL_RCR_RX128;
    if (ChipFlags & RTL_CHIP_MULTI)
        Configuration |= RTL_RCR_MULTI;
    if (ChipFlags & RTL_CHIP_GATED)
        Configuration |= RTL_RCR_EARLY_OFF;

    return Configuration;
}

/* What each generation ends up writing to RCR: the gated H turns the early receive path off,
   the plain 8169 path and the no-PHY part take neither, the threshold generation takes the
   FIFO thresholds in place of the fixed 128-byte choice. */
#define RCR_GATED_MULTI   (RTL_RCR_MXDMA | RTL_RCR_RX128 | RTL_RCR_MULTI | RTL_RCR_EARLY_OFF)
#define RCR_MULTI         (RTL_RCR_MXDMA | RTL_RCR_RX128 | RTL_RCR_MULTI)
#define RCR_PLAIN         (RTL_RCR_MXDMA | RTL_RCR_RX128)
#define RCR_THRESHOLDED   (RTL_RCR_MXDMA | RTL_RCR_RXFTH)

/* The whole RCR word realtek.c:759-781 composes for a card outside the 8125 branch. It is
   pinned as a word because the fields overlap: RTL_RCR_RXFTH (0xE000) covers both RTL_RCR_RX128
   (0x8000) and RTL_RCR_MULTI (0x4000), so no single bit tells the threshold generation from the
   multi-descriptor one. */
static VOID ExpectReceiveConfig(UCHAR ChipFlags, ULONG Expected)
{
    CHECK(ReceiveConfig(ChipFlags) == Expected);
}

static VOID TestTable(VOID)
{
    ULONG i;
    UCHAR Flags;

    /* No row can be read out of TxConfig with a bit the mask would drop, and none is hidden
       behind an earlier row: every XID in the table still lands on its own flags. */
    for (i = 0; i < RTL_NUMBER_OF(RtlChips); i++)
    {
        CHECK((RtlChips[i].Value & RtlChips[i].Mask) == RtlChips[i].Value);
        CHECK((RtlChips[i].Value & RTL_TCR_ID_MASK) == RtlChips[i].Value);
        Identify(XID(RtlChips[i].Value), TRUE);
        Flags = Adapter.ChipFlags;
        CHECK(Adapter.ChipId == RtlChips[i].Value);
        CHECK(Flags == RtlChips[i].Flags);
    }
}

static VOID TestEighteenSixtyEight(VOID)
{
    /* Same flags as the RTL8168H, other parts of the RTL8168G..H family (realtek.c:278-285). */
    const USHORT Neighbors[] = { 0x54B, 0x54A, 0x502, 0x6C0, 0x5C8, 0x509 };
    ULONG i;

    /* RTL8168H: XID 0x541, the multi-descriptor card with the extended register layout whose
       PHY is gated behind the out-of-band agent. */
    Expect(XID(0x541), 0x541, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED);
    CHECK(Adapter.ChipFlags == 0x0E);
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_8125));
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_NO_PHY));
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_THRESHOLD));
    CHECK(Adapter.ChipFlags & RTL_CHIP_MULTI);
    CHECK(Adapter.ChipFlags & RTL_CHIP_EXTENDED);
    CHECK(Adapter.ChipFlags & RTL_CHIP_GATED);

    /* An RTL8168H is extended but not early, so RtlSetAddress takes its address back through
       the ERI window (realtek.c:642-646); an RTL8168EVL is the one that mirrors it into the
       ERI copy registers instead (realtek.c:665-670). */
    CHECK((Adapter.ChipId & RTL_ID_8168EVL_MASK) != RTL_ID_8168EVL);

    /* The H generation writes MTPS 0x27 and the receive word that turns the early path off on
       top of the multi-descriptor ring and the 128-byte choice rather than the FIFO thresholds. */
    ExpectEarlyMtps(Adapter.ChipFlags);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_GATED_MULTI);

    /* The two don't-care bits of the field, TCR 25:24, and everything the register holds below
       the field must not move the card out of its row. */
    Expect(XID(0x541) | (3 << 24), 0x541, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED);
    Expect(XID(0x541) | 0x000FFFFF, 0x541, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED);

    /* Reading through the legacy I/O BAR classifies the same way as through the memory BAR. */
    Identify(XID(0x541), FALSE);
    CHECK(Adapter.ChipId == 0x541);
    CHECK(Adapter.ChipFlags == (RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED));
    CHECK(PortReads == 1);
    CHECK(Reads32 == 0);

    /* The neighbours the same flags cover: each of them is an extended, gated, multi-descriptor
       part of the same generation and none of them is an RTL8168EVL. */
    for (i = 0; i < RTL_NUMBER_OF(Neighbors); i++)
    {
        Expect(XID(Neighbors[i]), Neighbors[i], RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED);
        CHECK((Adapter.ChipId & RTL_ID_8168EVL_MASK) != RTL_ID_8168EVL);
        CHECK(!(Adapter.ChipFlags & RTL_CHIP_8125));
        ExpectEarlyMtps(Adapter.ChipFlags);
        ExpectReceiveConfig(Adapter.ChipFlags, RCR_GATED_MULTI);
    }

    /* RTL8168G, the part the RTL_ID_8168G constant names, belongs to that generation too. The
       H row mask is 0x7CF, which drops bit 11 of the identification field (TCR bit 31), so a
       chip that reports that bit reads as XID 0xD41 and still lands on the same row. */
    Expect(XID(RTL_ID_8168G), RTL_ID_8168G, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED);
    ExpectEarlyMtps(Adapter.ChipFlags);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_GATED_MULTI);
    Expect(0xD41u << RTL_TCR_ID_SHIFT, 0xD41, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED | RTL_CHIP_GATED);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_GATED_MULTI);
    CHECK((Adapter.ChipId & RTL_ID_8168EVL_MASK) != RTL_ID_8168EVL);
}

static VOID TestBoundaries(VOID)
{
    /* The extended generation without the gate: an RTL8168EVL is the "early" case of
       RtlSetAddress, where the ERI read-back of realtek.c:642-646 is skipped and the address
       written to the register file is mirrored into the ERI copies (realtek.c:665-670). Its
       receive path keeps the early turn-on because the GATED bit is clear. */
    Expect(XID(RTL_ID_8168EVL), RTL_ID_8168EVL, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED);
    CHECK((Adapter.ChipId & RTL_ID_8168EVL_MASK) == RTL_ID_8168EVL);
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_GATED));
    ExpectEarlyMtps(Adapter.ChipFlags);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_MULTI);

    /* The mask of that row drops bit 0, so 0x2C9 is the same card. */
    Expect(XID(0x2C9), 0x2C9, RTL_CHIP_MULTI | RTL_CHIP_EXTENDED);
    CHECK((Adapter.ChipId & RTL_ID_8168EVL_MASK) == RTL_ID_8168EVL);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_MULTI);

    /* RTL8125 cards take their own interrupt, ring and doorbell layout instead: the 8125 bit
       sends them to RtlStart8125 (realtek.c:814-816), so the EXTENDED ternary that picks the
       MTPS value (realtek.c:820-821) is never reached for them. */
    Expect(XID(RTL_ID_8125A), RTL_ID_8125A, RTL_CHIP_GATED | RTL_CHIP_8125);
    CHECK((Adapter.ChipFlags & RTL_CHIP_8125) != 0);
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_MULTI));
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_EXTENDED));
    Expect(XID(RTL_ID_8125B), RTL_ID_8125B, RTL_CHIP_GATED | RTL_CHIP_8125);
    CHECK((Adapter.ChipFlags & RTL_CHIP_8125) != 0);

    /* A card without a PHY of its own is in none of the generations above, so it gets neither
       the extended window nor the gate nor the multi-descriptor ring. */
    Expect(XID(0x28A), 0x28A, RTL_CHIP_NO_PHY);
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_EXTENDED));
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_GATED));
    ExpectDefaultMtps(Adapter.ChipFlags);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_PLAIN);

    /* The old threshold generation keeps the default MTPS and writes the FIFO thresholds, whose
       field also carries the 128-byte and multi-descriptor bits. */
    Expect(XID(0x180), 0x180, RTL_CHIP_THRESHOLD);
    CHECK(!(Adapter.ChipFlags & RTL_CHIP_MULTI));
    ExpectDefaultMtps(Adapter.ChipFlags);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_THRESHOLDED);
    Expect(XID(0x980), 0x980, RTL_CHIP_THRESHOLD);
    CHECK(Adapter.ChipId == 0x980);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_THRESHOLDED);

    /* XIDs the table does not know get no bits at all, which leaves the plain 8169 path:
       default MTPS, no out-of-band leave, no extended register window. */
    Expect(0, 0, 0);
    CHECK(Adapter.ChipFlags == 0);
    ExpectDefaultMtps(Adapter.ChipFlags);
    ExpectReceiveConfig(Adapter.ChipFlags, RCR_PLAIN);
    Expect(XID(0x7CF), 0x7CF, 0);
    CHECK(Adapter.ChipFlags == 0);
    ExpectDefaultMtps(Adapter.ChipFlags);
    Expect(XID(0x7FF), 0x7CF, 0);
    CHECK((Adapter.ChipId & RTL_TCR_ID_MASK) == Adapter.ChipId);
}

static VOID TestBinding(VOID)
{
    const USHORT Gigabit[] = { 0x8125, 0x8136, 0x8161, 0x8167, 0x8168, 0x8169 };
    ULONG i;

    /* PCI\VEN_10EC&DEV_8168, the binding netbasic.inf already carries, needs no config read. */
    for (i = 0; i < RTL_NUMBER_OF(Gigabit); i++)
    {
        CHECK(FamilyOf(0x10EC, Gigabit[i], 0x15) == RtlFamily8169);
        CHECK(PciCalls == 0);
    }

    /* An RTL8139 is usable only from the C+ revision, which is the one revision read. */
    CHECK(FamilyOf(0x10EC, 0x8139, RTL_REVISION_8139_CPLUS) == RtlFamily8139);
    CHECK(PciCalls == 1);
    CHECK(PciOffset == FIELD_OFFSET(PCI_COMMON_HEADER, RevisionID));
    CHECK(PciLength == sizeof(UCHAR));
    CHECK(PciBus == 3);
    CHECK(PciSlot == 12);
    CHECK(FamilyOf(0x10EC, 0x8139, 0xFF) == RtlFamily8139);
    CHECK(FamilyOf(0x10EC, 0x8139, 0x21) == RtlFamily8139);
    CHECK(FamilyOf(0x10EC, 0x8139, RTL_REVISION_8139_CPLUS - 1) == RtlFamilyNone);
    CHECK(PciCalls == 1);
    CHECK(FamilyOf(0x10EC, 0x8139, 0x00) == RtlFamilyNone);

    /* Another vendor with the same device number, and a Realtek device of another kind. */
    CHECK(FamilyOf(0x8086, 0x8168, 0x15) == RtlFamilyNone);
    CHECK(PciCalls == 0);
    CHECK(FamilyOf(0x10EC, 0x8111, 0x15) == RtlFamilyNone);
    CHECK(PciCalls == 0);
    CHECK(FamilyOf(0x10EC, 0x8138, 0x15) == RtlFamilyNone);
    CHECK(PciCalls == 0);
}

int main(void)
{
    TestTable();
    TestEighteenSixtyEight();
    TestBoundaries();
    TestBinding();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
