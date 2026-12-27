/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bring-up, link and stop of the BCM5784M hardware layer against a register model
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>
#include <ntddk.h>
#include "hw.h"

#define PCIE_CAP 0xCC
#define REVISION_AX 0x05784001
#define REVISION_B0 0x05784100

typedef struct _MODEL
{
    ULONG Registers[0x8000 / 4];
    ULONG Sram[0x8000 / 4];
    ULONG Config[64];
    USHORT Phy[32];
    USHORT PhyShadow[8];
    USHORT AuxStatus;
    BOOLEAN BootCodeSilent;
    ULONG Resets;
    ULONG BadAccesses;
    ULONG ResetsWithoutSignature;
    ULONG ResetsWithoutNvramLock;
} MODEL;

static MODEL Model;
static int Checks, Failures;

#define CHECK(Condition) \
    do { \
        Checks++; \
        if (!(Condition)) \
        { \
            Failures++; \
            printf("line %d: %s\n", __LINE__, #Condition); \
        } \
    } while (0)

static void
PhyDefaults(void)
{
    memset(Model.Phy, 0, sizeof(Model.Phy));
    Model.Phy[BCM_PHY_BMCR] = BCM_BMCR_ANENABLE;
    Model.Phy[BCM_PHY_BMSR] = Model.AuxStatus ? 0x796D : 0x7949;
    Model.Phy[BCM_PHY_ID1] = 0x0362;
    Model.Phy[BCM_PHY_ID2] = 0x5FA0;
    Model.Phy[BCM_PHY_AUX_STAT] = Model.AuxStatus;
}

static void
ModelInitialize(ULONG Revision, ULONG AuxMode)
{
    memset(&Model, 0, sizeof(Model));
    Model.AuxStatus = AuxMode ? (USHORT)((AuxMode << 8) | 0x8000) : 0;
    Model.Config[0x00 / 4] = 0x169814E4;
    Model.Config[BCM_CFG_COMMAND / 4] = 0x00100402;
    Model.Config[BCM_CFG_CAP_POINTER / 4] = 0x48;
    Model.Config[0x48 / 4] = 0x00000001 | (PCIE_CAP << 8);
    Model.Config[PCIE_CAP / 4] = 0x00020010;
    Model.Config[(PCIE_CAP + BCM_PCIE_DEVCTL) / 4] = BCM_PCIE_DEVCTL_RELAXED | BCM_PCIE_DEVCTL_NOSNOOP;
    Model.Config[(PCIE_CAP + BCM_PCIE_LNKCTL) / 4] = 0x42 | BCM_PCIE_LNKCTL_CLKREQ;
    Model.Config[BCM_CFG_MISC_HOST_CTRL / 4] = 0xF0000000;
    Model.Config[BCM_CFG_PRODUCT_ID / 4] = Revision;
    Model.Sram[BCM_SRAM_CFG_SIGNATURE / 4] = BCM_SRAM_MAGIC;
    Model.Sram[BCM_SRAM_CFG / 4] = 0x00000114;
    Model.Sram[BCM_SRAM_MAC_HIGH / 4] = 0x484B0024;
    Model.Sram[BCM_SRAM_MAC_LOW / 4] = 0xE8AABBCC;
    PhyDefaults();
}

static void
ModelReset(void)
{
    Model.Resets++;
    if (Model.Sram[BCM_SRAM_FW_MBOX / 4] != BCM_SRAM_MAGIC)
        Model.ResetsWithoutSignature++;
    else if (!Model.BootCodeSilent)
        Model.Sram[BCM_SRAM_FW_MBOX / 4] = ~BCM_SRAM_MAGIC;
    if (!(Model.Registers[BCM_NVRAM_SWARB / 4] & BCM_SWARB_GNT1))
        Model.ResetsWithoutNvramLock++;
    memset(Model.Registers, 0, sizeof(Model.Registers));
    Model.Config[BCM_CFG_COMMAND / 4] &= ~(BCM_CMD_MEMORY | BCM_CMD_MASTER);
}

static void
ModelPhyAccess(ULONG Frame)
{
    ULONG Register = (Frame >> 16) & 31;
    USHORT Value = (USHORT)Frame;

    if (((Frame >> 21) & 31) != BCM_PHY_ADDRESS)
        Model.BadAccesses++;
    if (Frame & BCM_MI_READ)
    {
        Value = Model.Phy[Register];
    }
    else if (Register == BCM_PHY_BMCR && (Value & BCM_BMCR_RESET))
    {
        PhyDefaults();
    }
    else if (Register == BCM_PHY_AUX_CTRL && (Value & 7) == BCM_AUX_SEL_MISC && !(Value & BCM_AUX_MISC_WRITE))
    {
        Model.Phy[Register] = Model.PhyShadow[(Value >> BCM_AUX_READ_SHIFT) & 7];
    }
    else
    {
        if (Register == BCM_PHY_AUX_CTRL)
            Model.PhyShadow[Value & 7] = Value & ~7;
        Model.Phy[Register] = Value;
    }
    Model.Registers[BCM_MAC_MI_COM / 4] = (Frame & ~(BCM_MI_BUSY | 0xFFFF)) | Value;
}

static ULONG
ModelOffset(volatile ULONG *Register)
{
    ULONG Offset = (ULONG)((uintptr_t)Register - (uintptr_t)Model.Registers);

    if (Offset >= sizeof(Model.Registers) || (Offset & 3) || !(Model.Config[BCM_CFG_COMMAND / 4] & BCM_CMD_MEMORY))
    {
        Model.BadAccesses++;
        return 0;
    }
    return Offset;
}

ULONG
READ_REGISTER_ULONG(volatile ULONG *Register)
{
    ULONG Offset = ModelOffset(Register);

    return Offset < 0x100 ? Model.Config[Offset / 4] : Model.Registers[Offset / 4];
}

VOID
WRITE_REGISTER_ULONG(volatile ULONG *Register, ULONG Value)
{
    ULONG Offset = ModelOffset(Register);

    if (Offset < 0x100)
    {
        Model.Config[Offset / 4] = Value;
        return;
    }
    if (Offset == BCM_MAC_MI_COM)
    {
        ModelPhyAccess(Value);
        return;
    }
    if (Offset == BCM_GRC_MISC_CFG && (Value & BCM_GRC_CORECLK_RESET))
    {
        ModelReset();
        return;
    }
    if (Offset == BCM_NVRAM_SWARB)
        Value = (Value & BCM_SWARB_REQ_SET1) ? BCM_SWARB_GNT1 : 0;
    if (Offset == BCM_OTP_CTRL)
        Model.Registers[BCM_OTP_STATUS / 4] = 1;
    Model.Registers[Offset / 4] = Value;
}

ULONG
BcmReadConfig(PBCM_HW Hw, ULONG Offset, ULONG Length)
{
    ULONG Value = Offset == BCM_CFG_MEM_WIN_DATA ? Model.Sram[Model.Config[BCM_CFG_MEM_WIN_BASE / 4] / 4] :
                                                   Model.Config[Offset / 4] >> ((Offset & 3) * 8);

    return Length == 4 ? Value : Value & ((1U << (Length * 8)) - 1);
}

VOID
BcmWriteConfig(PBCM_HW Hw, ULONG Offset, ULONG Value, ULONG Length)
{
    ULONG Shift = (Offset & 3) * 8;
    ULONG Mask = Length == 4 ? 0xFFFFFFFF : ((1U << (Length * 8)) - 1) << Shift;

    if (Offset == BCM_CFG_MEM_WIN_DATA)
        Model.Sram[Model.Config[BCM_CFG_MEM_WIN_BASE / 4] / 4] = Value;
    else
        Model.Config[Offset / 4] = (Model.Config[Offset / 4] & ~Mask) | ((Value << Shift) & Mask);
}

VOID
BcmStall(ULONG Microseconds)
{
}

VOID
BcmSleep(ULONG Milliseconds)
{
}

static ULONG
Reg(ULONG Offset)
{
    return Model.Registers[Offset / 4];
}

static void
Prepare(PBCM_HW Hw)
{
    memset(Hw, 0, sizeof(*Hw));
    Hw->Registers = (PUCHAR)Model.Registers;
    Hw->TxRingPhysical = 0x10000000;
    Hw->RxStdPhysical = 0x20000000;
    Hw->RxReturnPhysical = 0x30000000;
    Hw->StatusPhysical = 0x40000000;
}

static void
TestBringUp(ULONG Revision, BOOLEAN BootCodeSilent)
{
    static const UCHAR Mac[6] = { 0x00, 0x24, 0xE8, 0xAA, 0xBB, 0xCC };
    BCM_HW Hw;

    ModelInitialize(Revision, 7);
    Model.BootCodeSilent = BootCodeSilent;
    Prepare(&Hw);
    CHECK(BcmHwIdentify(&Hw));
    CHECK(Hw.ChipRevision == Revision);
    CHECK(Hw.PcieCapability == PCIE_CAP);
    CHECK((Hw.PhyOtp != 0) == (Revision != REVISION_AX));
    CHECK(BcmHwReset(&Hw));
    CHECK(Hw.FirmwareAnswered == !BootCodeSilent);
    CHECK(BcmHwReadMacAddress(&Hw));
    CHECK(!memcmp(Hw.MacAddress, Mac, sizeof(Mac)));
    CHECK(BcmHwStart(&Hw));

    CHECK(!Hw.Resetting);
    CHECK(Model.ResetsWithoutSignature == 0);
    CHECK(Model.ResetsWithoutNvramLock == 0);
    CHECK((Model.Config[1] & (BCM_CMD_MEMORY | BCM_CMD_MASTER | BCM_CMD_INTX_DISABLE)) == (BCM_CMD_MEMORY | BCM_CMD_MASTER));
    CHECK(!(Model.Config[(PCIE_CAP + BCM_PCIE_LNKCTL) / 4] & BCM_PCIE_LNKCTL_CLKREQ));
    CHECK(!(Model.Config[(PCIE_CAP + BCM_PCIE_DEVCTL) / 4] & (BCM_PCIE_DEVCTL_RELAXED | BCM_PCIE_DEVCTL_NOSNOOP)));
    CHECK(Model.Config[BCM_CFG_MEM_WIN_BASE / 4] == 0);
    CHECK(Model.Sram[(BCM_SRAM_SEND_RCB + BCM_RCB_ADDR_LOW) / 4] == 0x10000000);
    CHECK(Model.Sram[(BCM_SRAM_SEND_RCB + BCM_RCB_MAXLEN_FLAGS) / 4] == BCM_TX_RING_SIZE << 16);
    CHECK(Model.Sram[(BCM_SRAM_RCV_RET_RCB + BCM_RCB_ADDR_LOW) / 4] == 0x30000000);
    CHECK(Reg(BCM_RCVDBDI_STD_BD + BCM_RCB_ADDR_LOW) == 0x20000000);
    CHECK(Reg(BCM_HOSTCC_STATUS_ADDR + 4) == 0x40000000);
    CHECK(Reg(BCM_MAC_ADDR_HIGH) == 0x0024 && Reg(BCM_MAC_ADDR_LOW) == 0xE8AABBCC);
    CHECK(Reg(BCM_RDMAC_MODE) & BCM_BLOCK_ENABLE);
    CHECK(Reg(BCM_WDMAC_MODE) & BCM_BLOCK_ENABLE);
    CHECK(Reg(BCM_MBOX_INTERRUPT) == 1);
    CHECK(Model.Config[BCM_CFG_MISC_HOST_CTRL / 4] & BCM_MHC_MASK_INT);

    BcmHwEnableInterrupts(&Hw, 0x5A);
    CHECK(Reg(BCM_MBOX_INTERRUPT) == 0x5A000000);
    CHECK(!(Model.Config[BCM_CFG_MISC_HOST_CTRL / 4] & BCM_MHC_MASK_INT));

    BcmHwStop(&Hw);
    CHECK(!Hw.Started && !Hw.Resetting);
    CHECK(!(Reg(BCM_RDMAC_MODE) & BCM_BLOCK_ENABLE) && !(Reg(BCM_WDMAC_MODE) & BCM_BLOCK_ENABLE));
    CHECK(Reg(BCM_MBOX_INTERRUPT) == 1);
    CHECK(Model.Config[BCM_CFG_MISC_HOST_CTRL / 4] & BCM_MHC_MASK_INT);
    CHECK(Model.Resets == 3);
    CHECK(Model.BadAccesses == 0);
}

static void
TestLink(ULONG AuxMode, ULONG Mbps, BOOLEAN FullDuplex, ULONG PortMode)
{
    BCM_HW Hw;

    ModelInitialize(REVISION_B0, AuxMode);
    Prepare(&Hw);
    CHECK(BcmHwIdentify(&Hw) && BcmHwReset(&Hw) && BcmHwReadMacAddress(&Hw) && BcmHwStart(&Hw));
    BcmHwPollLink(&Hw);
    CHECK(Hw.LinkUp && Hw.LinkMbps == Mbps && Hw.FullDuplex == FullDuplex);
    CHECK((Reg(BCM_MAC_MODE) & BCM_MM_PORT_MASK) == PortMode);
    CHECK(((Reg(BCM_MAC_MODE) & BCM_MM_HALF_DUPLEX) == 0) == FullDuplex);

    Model.AuxStatus = 0;
    PhyDefaults();
    BcmHwPollLink(&Hw);
    CHECK(!Hw.LinkUp && Hw.LinkMbps == 0);

    Model.AuxStatus = (USHORT)((AuxMode << 8) | 0x8000);
    PhyDefaults();
    BcmHwPollLink(&Hw);
    CHECK(Hw.LinkUp && Hw.LinkMbps == Mbps);
    CHECK(Model.BadAccesses == 0);
}

static void
TestRefusals(void)
{
    BCM_HW Hw;

    ModelInitialize(0x05761100, 7);
    Prepare(&Hw);
    CHECK(!BcmHwIdentify(&Hw));

    ModelInitialize(REVISION_B0, 7);
    Prepare(&Hw);
    Model.Config[BCM_CFG_CAP_POINTER / 4] = 0;
    CHECK(!BcmHwIdentify(&Hw));

    ModelInitialize(REVISION_B0, 7);
    Prepare(&Hw);
    CHECK(BcmHwIdentify(&Hw) && BcmHwReset(&Hw));
    Model.Sram[BCM_SRAM_MAC_HIGH / 4] = 0;
    CHECK(!BcmHwReadMacAddress(&Hw));
}

int
main(void)
{
    TestBringUp(REVISION_B0, FALSE);
    TestBringUp(REVISION_AX, FALSE);
    TestBringUp(REVISION_B0, TRUE);
    TestLink(7, 1000, TRUE, BCM_MM_PORT_GMII);
    TestLink(6, 1000, FALSE, BCM_MM_PORT_GMII);
    TestLink(5, 100, TRUE, BCM_MM_PORT_MII);
    TestLink(3, 100, FALSE, BCM_MM_PORT_MII);
    TestLink(2, 10, TRUE, BCM_MM_PORT_MII);
    TestLink(1, 10, FALSE, BCM_MM_PORT_MII);
    TestRefusals();
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
