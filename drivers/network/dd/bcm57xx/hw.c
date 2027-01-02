/*
 * PROJECT:     LiberNT Broadcom BCM5784M Ethernet Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     BCM5784M reset, bring-up and PHY handling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "hw.h"

static VOID
BcmWriteFlush(PBCM_HW Hw, ULONG Offset, ULONG Value, ULONG Microseconds)
{
    BcmWrite(Hw, Offset, Value);
    (VOID)BcmRead(Hw, Offset);
    if (Microseconds)
        BcmStall(Microseconds);
}

static ULONG
BcmReadSram(PBCM_HW Hw, ULONG Offset)
{
    ULONG Value;

    BcmWriteConfig(Hw, BCM_CFG_MEM_WIN_BASE, Offset, 4);
    Value = BcmReadConfig(Hw, BCM_CFG_MEM_WIN_DATA, 4);
    BcmWriteConfig(Hw, BCM_CFG_MEM_WIN_BASE, 0, 4);
    return Value;
}

static VOID
BcmWriteSram(PBCM_HW Hw, ULONG Offset, ULONG Value)
{
    BcmWriteConfig(Hw, BCM_CFG_MEM_WIN_BASE, Offset, 4);
    BcmWriteConfig(Hw, BCM_CFG_MEM_WIN_DATA, Value, 4);
    BcmWriteConfig(Hw, BCM_CFG_MEM_WIN_BASE, 0, 4);
}

static BOOLEAN
BcmWaitBits(PBCM_HW Hw, ULONG Offset, ULONG Mask, ULONG Expected, ULONG Tries, ULONG Microseconds)
{
    while (Tries--)
    {
        if ((BcmRead(Hw, Offset) & Mask) == Expected)
            return TRUE;
        BcmStall(Microseconds);
    }
    return FALSE;
}

static BOOLEAN
BcmPhyTransfer(PBCM_HW Hw, ULONG Frame, PUSHORT Value)
{
    BcmWriteFlush(Hw, BCM_MAC_MI_COM, Frame | (BCM_PHY_ADDRESS << 21) | BCM_MI_BUSY, 10);
    if (!BcmWaitBits(Hw, BCM_MAC_MI_COM, BCM_MI_BUSY, 0, 500, 10))
        return FALSE;

    BcmStall(5);
    if (Value)
        *Value = (USHORT)BcmRead(Hw, BCM_MAC_MI_COM);
    return TRUE;
}

static BOOLEAN
BcmPhyRead(PBCM_HW Hw, ULONG Register, PUSHORT Value)
{
    *Value = 0;
    return BcmPhyTransfer(Hw, BCM_MI_READ | (Register << 16), Value);
}

static BOOLEAN
BcmPhyWrite(PBCM_HW Hw, ULONG Register, USHORT Value)
{
    return BcmPhyTransfer(Hw, BCM_MI_WRITE | (Register << 16) | Value, NULL);
}

static VOID
BcmDspWrite(PBCM_HW Hw, USHORT Register, USHORT Value)
{
    if (BcmPhyWrite(Hw, BCM_PHY_DSP_ADDRESS, Register))
        BcmPhyWrite(Hw, BCM_PHY_DSP_RW, Value);
}

static BOOLEAN
BcmDspAccess(PBCM_HW Hw, BOOLEAN Enable)
{
    return BcmPhyWrite(Hw, BCM_PHY_AUX_CTRL,
                       BCM_AUX_SEL_AUXCTL | BCM_AUX_TX_6DB | (Enable ? BCM_AUX_SMDSP_ENABLE : 0));
}

static VOID
BcmPhySetMisc(PBCM_HW Hw, USHORT Bits)
{
    USHORT Value;

    if (BcmPhyWrite(Hw, BCM_PHY_AUX_CTRL, (BCM_AUX_SEL_MISC << BCM_AUX_READ_SHIFT) | BCM_AUX_SEL_MISC) &&
        BcmPhyRead(Hw, BCM_PHY_AUX_CTRL, &Value))
    {
        BcmPhyWrite(Hw, BCM_PHY_AUX_CTRL, Value | Bits | BCM_AUX_MISC_WRITE | BCM_AUX_SEL_MISC);
    }
}

static BOOLEAN
BcmOtpCommand(PBCM_HW Hw, ULONG Command)
{
    BcmWrite(Hw, BCM_OTP_CTRL, Command | BCM_OTP_CMD_START);
    BcmWrite(Hw, BCM_OTP_CTRL, Command);
    return BcmWaitBits(Hw, BCM_OTP_STATUS, 1, 1, 100, 10);
}

/* The PHY calibration word straddles two OTP words */
static ULONG
BcmReadPhyOtp(PBCM_HW Hw)
{
    ULONG High, Low;

    BcmWrite(Hw, BCM_OTP_MODE, 1);
    if (!BcmOtpCommand(Hw, BCM_OTP_CMD_INIT))
        return BCM_OTP_DEFAULT;

    BcmWrite(Hw, BCM_OTP_ADDRESS, BCM_OTP_ADDRESS_HIGH);
    if (!BcmOtpCommand(Hw, BCM_OTP_CMD_READ))
        return BCM_OTP_DEFAULT;
    High = BcmRead(Hw, BCM_OTP_READ_DATA);

    BcmWrite(Hw, BCM_OTP_ADDRESS, BCM_OTP_ADDRESS_LOW);
    if (!BcmOtpCommand(Hw, BCM_OTP_CMD_READ))
        return BCM_OTP_DEFAULT;
    Low = BcmRead(Hw, BCM_OTP_READ_DATA);

    High = (High << 16) | (Low >> 16);
    return High ? High : BCM_OTP_DEFAULT;
}

static VOID
BcmApplyPhyOtp(PBCM_HW Hw)
{
    ULONG Otp = Hw->PhyOtp;

    if (!Otp || !BcmDspAccess(Hw, TRUE))
        return;

    BcmDspWrite(Hw, BCM_DSP_TAP1, (USHORT)(((Otp & 0x000000E0) >> 1) | 0x0007));
    BcmDspWrite(Hw, BCM_DSP_AADJ1CH0, (USHORT)((Otp & 0x00000700) >> 1));
    BcmDspWrite(Hw, BCM_DSP_AADJ1CH3, (USHORT)(((Otp & 0x00000800) >> 11) | 0x0002));
    BcmDspWrite(Hw, BCM_DSP_EXP75, (USHORT)(Otp >> 24));
    BcmDspWrite(Hw, BCM_DSP_EXP96, (USHORT)((Otp & 0x0000F000) >> 8));
    BcmDspWrite(Hw, BCM_DSP_EXP97, (USHORT)(((Otp & 0x00E00000) >> 11) | ((Otp & 0x001C0000) >> 16)));
    BcmDspAccess(Hw, FALSE);
}

static BOOLEAN
BcmIsAx(PBCM_HW Hw)
{
    return (Hw->ChipRevision >> 8) == BCM_CHIP_5784_AX;
}

static BOOLEAN
BcmPhyReset(PBCM_HW Hw)
{
    ULONG Cpmu = 0;
    ULONG Tries;
    USHORT Value;

    if (!BcmPhyRead(Hw, BCM_PHY_BMSR, &Value))
        return FALSE;

    if (!BcmIsAx(Hw))
    {
        Cpmu = BcmRead(Hw, BCM_CPMU_CTRL);
        if (Cpmu & BCM_CPMU_10MB_RXONLY)
            BcmWrite(Hw, BCM_CPMU_CTRL, Cpmu & ~BCM_CPMU_10MB_RXONLY);
    }

    if (!BcmPhyWrite(Hw, BCM_PHY_BMCR, BCM_BMCR_RESET))
        return FALSE;
    for (Tries = 0; Tries < 5000; Tries++)
    {
        if (!BcmPhyRead(Hw, BCM_PHY_BMCR, &Value))
            return FALSE;
        if (!(Value & BCM_BMCR_RESET))
            break;
        BcmStall(10);
    }
    if (Value & BCM_BMCR_RESET)
        return FALSE;
    BcmStall(40);

    if (Cpmu & BCM_CPMU_10MB_RXONLY)
    {
        BcmDspWrite(Hw, BCM_DSP_EXP8, 0x0201);
        BcmWrite(Hw, BCM_CPMU_CTRL, Cpmu);
    }

    if (BcmIsAx(Hw))
    {
        ULONG Clock = BcmRead(Hw, BCM_CPMU_LSPD_1000MB);

        if ((Clock & BCM_CPMU_MACCLK_MASK) == BCM_CPMU_MACCLK_12_5)
        {
            BcmStall(40);
            BcmWriteFlush(Hw, BCM_CPMU_LSPD_1000MB, Clock & ~BCM_CPMU_MACCLK_MASK, 0);
        }
    }

    BcmApplyPhyOtp(Hw);

    if (BcmDspAccess(Hw, TRUE))
    {
        BcmDspWrite(Hw, BCM_DSP_JITTER, 0x010B);
        BcmDspAccess(Hw, FALSE);
    }

    BcmPhySetMisc(Hw, BCM_AUX_MISC_FORCE_MDIX);
    BcmPhySetMisc(Hw, BCM_AUX_MISC_WIRESPEED);
    return TRUE;
}

static VOID
BcmPhyStartAutoneg(PBCM_HW Hw)
{
    USHORT Value;

    BcmPhyWrite(Hw, BCM_PHY_AUX_CTRL, BCM_AUX_SEL_PWRCTL);
    BcmPhyRead(Hw, BCM_PHY_INT_STATUS, &Value);
    BcmPhyRead(Hw, BCM_PHY_INT_STATUS, &Value);
    BcmPhyWrite(Hw, BCM_PHY_INT_MASK, 0xFFFF);
    BcmPhyWrite(Hw, BCM_PHY_ADVERTISE, BCM_ADV_10_100_ALL);
    BcmPhyWrite(Hw, BCM_PHY_CTRL1000, BCM_ADV_1000_ALL);
    BcmPhyWrite(Hw, BCM_PHY_BMCR, BCM_BMCR_ANENABLE | BCM_BMCR_ANRESTART);
}

static VOID
BcmMaskInterrupts(PBCM_HW Hw)
{
    BcmWrite(Hw, BCM_CFG_MISC_HOST_CTRL, Hw->MiscHostControl | BCM_MHC_MASK_INT);
    BcmWriteFlush(Hw, BCM_MBOX_INTERRUPT, 1, 0);
}

VOID
BcmHwEnableInterrupts(PBCM_HW Hw, ULONG LastTag)
{
    BcmWrite(Hw, BCM_CFG_MISC_HOST_CTRL, Hw->MiscHostControl & ~BCM_MHC_MASK_INT);
    BcmWriteFlush(Hw, BCM_MBOX_INTERRUPT, LastTag << 24, 0);
    BcmWrite(Hw, BCM_HOSTCC_MODE,
             BCM_HCC_ENABLE | BCM_HCC_32BYTE | BCM_HCC_CLRTICK_RX | BCM_HCC_CLRTICK_TX | BCM_HCC_NOW);
}

static VOID
BcmWaitFirmwareEvent(PBCM_HW Hw)
{
    BcmWaitBits(Hw, BCM_GRC_RX_CPU_EVENT, BCM_CPU_DRIVER_EVENT, 0, 250, 10);
}

static VOID
BcmPauseFirmware(PBCM_HW Hw)
{
    if (!(Hw->SramConfig & BCM_SRAM_CFG_ASF))
        return;

    BcmWaitFirmwareEvent(Hw);
    BcmWriteSram(Hw, BCM_SRAM_FW_CMD, BCM_FWCMD_PAUSE);
    BcmWriteFlush(Hw, BCM_GRC_RX_CPU_EVENT, BcmRead(Hw, BCM_GRC_RX_CPU_EVENT) | BCM_CPU_DRIVER_EVENT, 0);
    BcmWaitFirmwareEvent(Hw);
}

BOOLEAN
BcmHwIdentify(PBCM_HW Hw)
{
    ULONG Control;
    ULONG Pointer;
    ULONG Guard;
    USHORT Command;

    Command = (USHORT)BcmReadConfig(Hw, BCM_CFG_COMMAND, 2);
    Command |= BCM_CMD_MEMORY | BCM_CMD_MASTER;
    Command &= ~(BCM_CMD_MWI | BCM_CMD_INTX_DISABLE);
    BcmWriteConfig(Hw, BCM_CFG_COMMAND, Command, 2);
    Hw->PciCommand = Command;
    Hw->CacheLine = BcmReadConfig(Hw, BCM_CFG_CACHE_LINE, 2);

    Control = BcmReadConfig(Hw, BCM_CFG_MISC_HOST_CTRL, 4);
    Hw->ChipRevision = Control >> 16;
    if ((Hw->ChipRevision >> 12) == 0xF)
        Hw->ChipRevision = BcmReadConfig(Hw, BCM_CFG_PRODUCT_ID, 4);
    DbgPrint("BCM57XX: chip revision 0x%08lx\n", Hw->ChipRevision);
    if ((Hw->ChipRevision >> 12) != BCM_ASIC_5784)
        return FALSE;

    Hw->MiscHostControl = (Control & BCM_MHC_CHIPREV) | BCM_MHC_MASK_INT | BCM_MHC_WORD_SWAP |
                          BCM_MHC_PCISTATE_RW | BCM_MHC_INDIRECT | BCM_MHC_TAGGED_STATUS;
    BcmWriteConfig(Hw, BCM_CFG_MISC_HOST_CTRL, Hw->MiscHostControl, 4);

    Pointer = BcmReadConfig(Hw, BCM_CFG_CAP_POINTER, 1) & 0xFC;
    for (Guard = 0; Pointer >= 0x40 && Guard < 48; Guard++)
    {
        ULONG Header = BcmReadConfig(Hw, Pointer, 2);

        if ((Header & 0xFF) == BCM_CAP_ID_PCIE)
        {
            Hw->PcieCapability = (UCHAR)Pointer;
            break;
        }
        Pointer = (Header >> 8) & 0xFC;
    }
    if (!Hw->PcieCapability)
    {
        DbgPrint("BCM57XX: no PCI Express capability\n");
        return FALSE;
    }

    BcmWrite(Hw, BCM_MEMARB_MODE, BcmRead(Hw, BCM_MEMARB_MODE) | BCM_BLOCK_ENABLE);
    if (BcmReadSram(Hw, BCM_SRAM_CFG_SIGNATURE) == BCM_SRAM_MAGIC)
        Hw->SramConfig = BcmReadSram(Hw, BCM_SRAM_CFG);
    else
        Hw->SramConfig = BCM_SRAM_CFG_EEPROM_WP;

    Hw->LocalControl = BCM_LCL_AUTO_SEEPROM;
    if (Hw->SramConfig & BCM_SRAM_CFG_EEPROM_WP)
        Hw->LocalControl |= BCM_LCL_GPIO_OE1 | BCM_LCL_GPIO_OUTPUT1;

    if (!BcmIsAx(Hw))
        Hw->PhyOtp = BcmReadPhyOtp(Hw);

    DbgPrint("BCM57XX: SRAM config 0x%08lx, PHY calibration 0x%08lx, PCIe capability 0x%02x\n",
             Hw->SramConfig, Hw->PhyOtp, Hw->PcieCapability);
    return TRUE;
}

BOOLEAN
BcmHwReadMacAddress(PBCM_HW Hw)
{
    ULONG High = BcmReadSram(Hw, BCM_SRAM_MAC_HIGH);
    ULONG Low;
    PUCHAR Mac = Hw->MacAddress;

    if ((High >> 16) == BCM_SRAM_MAC_SIGNATURE)
    {
        Low = BcmReadSram(Hw, BCM_SRAM_MAC_LOW);
    }
    else
    {
        High = BcmRead(Hw, BCM_MAC_ADDR_HIGH);
        Low = BcmRead(Hw, BCM_MAC_ADDR_LOW);
    }

    Mac[0] = (UCHAR)(High >> 8);
    Mac[1] = (UCHAR)High;
    Mac[2] = (UCHAR)(Low >> 24);
    Mac[3] = (UCHAR)(Low >> 16);
    Mac[4] = (UCHAR)(Low >> 8);
    Mac[5] = (UCHAR)Low;
    return !(Mac[0] & 1) && (Mac[0] | Mac[1] | Mac[2] | Mac[3] | Mac[4] | Mac[5]);
}

BOOLEAN
BcmHwReset(PBCM_HW Hw)
{
    ULONG Tries;
    ULONG Value = 0;

    BcmPauseFirmware(Hw);
    BcmWriteSram(Hw, BCM_SRAM_FW_MBOX, BCM_SRAM_MAGIC);

    BcmWrite(Hw, BCM_NVRAM_SWARB, BCM_SWARB_REQ_SET1);
    if (!BcmWaitBits(Hw, BCM_NVRAM_SWARB, BCM_SWARB_GNT1, BCM_SWARB_GNT1, 8000, 20))
        BcmWrite(Hw, BCM_NVRAM_SWARB, BCM_SWARB_REQ_CLR1);

    BcmWrite(Hw, BCM_GRC_FASTBOOT_PC, 0);
    if (BcmRead(Hw, BCM_PCIE_PHY_TSTCTL) == (BCM_PCIE_TSTCTL_PCIE10 | BCM_PCIE_TSTCTL_SCRAMBLE))
        BcmWrite(Hw, BCM_PCIE_PHY_TSTCTL, BCM_PCIE_TSTCTL_SCRAMBLE);

    Hw->Resetting = TRUE;
    BcmWrite(Hw, BCM_GRC_MISC_CFG, BCM_GRC_PCIE_RESET_FLAG);
    BcmWrite(Hw, BCM_GRC_MISC_CFG, BCM_GRC_PCIE_RESET_FLAG | BCM_GRC_CORECLK_RESET);

    /* No MMIO until configuration space is restored: the reset clears memory decoding */
    BcmStall(120);
    (VOID)BcmReadConfig(Hw, BCM_CFG_COMMAND, 4);
    BcmStall(120);

    Value = BcmReadConfig(Hw, Hw->PcieCapability + BCM_PCIE_DEVCTL, 2);
    Value &= ~(BCM_PCIE_DEVCTL_RELAXED | BCM_PCIE_DEVCTL_NOSNOOP);
    BcmWriteConfig(Hw, Hw->PcieCapability + BCM_PCIE_DEVCTL, Value, 2);
    BcmWriteConfig(Hw, Hw->PcieCapability + BCM_PCIE_DEVSTA, BCM_PCIE_DEVSTA_ERRORS, 2);

    BcmWriteConfig(Hw, BCM_CFG_MISC_HOST_CTRL, Hw->MiscHostControl, 4);
    BcmWriteConfig(Hw, BCM_CFG_PCISTATE, BCM_PCISTATE_ROM_ENABLE | BCM_PCISTATE_ROM_RETRY, 4);
    BcmWriteConfig(Hw, BCM_CFG_COMMAND, Hw->PciCommand, 2);
    BcmWriteConfig(Hw, BCM_CFG_CACHE_LINE, Hw->CacheLine, 2);

    /* CLKREQ corrupts send descriptors at 10/100 on this chip */
    Value = BcmReadConfig(Hw, Hw->PcieCapability + BCM_PCIE_LNKCTL, 2);
    if (Value & BCM_PCIE_LNKCTL_CLKREQ)
        BcmWriteConfig(Hw, Hw->PcieCapability + BCM_PCIE_LNKCTL, Value & ~BCM_PCIE_LNKCTL_CLKREQ, 2);

    Hw->Resetting = FALSE;
    if (BcmRead(Hw, BCM_CFG_MISC_HOST_CTRL) == 0xFFFFFFFF)
    {
        DbgPrint("BCM57XX: registers do not answer after reset\n");
        return FALSE;
    }

    BcmWrite(Hw, BCM_MEMARB_MODE, BCM_BLOCK_ENABLE);
    BcmWrite(Hw, BCM_GRC_MODE, BCM_GRC_WSWAP_DATA | BCM_GRC_BSWAP_DATA | BCM_GRC_WSWAP_NONFRM);
    BcmWriteFlush(Hw, BCM_MAC_MODE, 0, 40);

    Hw->FirmwareAnswered = FALSE;
    for (Tries = 0; Tries < 1000 && !Hw->FirmwareAnswered; Tries++)
    {
        Hw->FirmwareAnswered = BcmReadSram(Hw, BCM_SRAM_FW_MBOX) == (ULONG)~BCM_SRAM_MAGIC;
        if (!Hw->FirmwareAnswered)
            BcmSleep(1);
    }
    if (!Hw->FirmwareAnswered)
        DbgPrint("BCM57XX: boot code did not answer after reset, continuing\n");

    BcmWrite(Hw, BCM_PCIE_TRANSACTION, BcmRead(Hw, BCM_PCIE_TRANSACTION) | 0x02000000);
    BcmWrite(Hw, BCM_CPMU_D0_POLICY, 0);
    BcmWrite(Hw, BCM_CPMU_ORIDE_EN, BcmRead(Hw, BCM_CPMU_ORIDE_EN) | BCM_CPMU_MAC_ORIDE_EN);
    BcmWriteFlush(Hw, BCM_MAC_MI_MODE, BCM_MI_MODE_500KHZ, 80);
    return TRUE;
}

static VOID
BcmWriteMacAddress(PBCM_HW Hw)
{
    PUCHAR Mac = Hw->MacAddress;
    ULONG High = ((ULONG)Mac[0] << 8) | Mac[1];
    ULONG Low = ((ULONG)Mac[2] << 24) | ((ULONG)Mac[3] << 16) | ((ULONG)Mac[4] << 8) | Mac[5];
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        BcmWrite(Hw, BCM_MAC_ADDR_HIGH + i * 8, High);
        BcmWrite(Hw, BCM_MAC_ADDR_LOW + i * 8, Low);
    }
    BcmWrite(Hw, BCM_MAC_BACKOFF_SEED, (Mac[0] + Mac[1] + Mac[2] + Mac[3] + Mac[4] + Mac[5]) & 0x3FF);
}

static VOID
BcmWriteRcb(PBCM_HW Hw, ULONG Offset, ULONG64 Physical, ULONG Entries)
{
    BcmWriteSram(Hw, Offset + BCM_RCB_ADDR_HIGH, (ULONG)(Physical >> 32));
    BcmWriteSram(Hw, Offset + BCM_RCB_ADDR_LOW, (ULONG)Physical);
    BcmWriteSram(Hw, Offset + BCM_RCB_MAXLEN_FLAGS, Entries << 16);
}

VOID
BcmHwSetReceiveFilter(PBCM_HW Hw, BOOLEAN Promiscuous, BOOLEAN Multicast)
{
    ULONG i;

    /* TODO: hash the multicast list; every group is accepted for now */
    for (i = 0; i < 4; i++)
        BcmWrite(Hw, BCM_MAC_HASH + i * 4, Multicast ? 0xFFFFFFFF : 0);

    Hw->RxMode = BCM_RXM_ENABLE | BCM_RXM_KEEP_VLAN | (Promiscuous ? BCM_RXM_PROMISC : 0);
    BcmWriteFlush(Hw, BCM_MAC_RX_MODE, Hw->RxMode, 10);
}

BOOLEAN
BcmHwStart(PBCM_HW Hw)
{
    ULONG Value;
    ULONG i;
    USHORT Id1, Id2;

    BcmWriteFlush(Hw, BCM_MAC_MI_MODE, BCM_MI_MODE_500KHZ, 80);
    if (!BcmPhyRead(Hw, BCM_PHY_ID1, &Id1) || !BcmPhyRead(Hw, BCM_PHY_ID2, &Id2))
    {
        DbgPrint("BCM57XX: PHY does not answer\n");
        return FALSE;
    }
    Hw->PhyId = ((ULONG)Id1 << 16) | Id2;
    DbgPrint("BCM57XX: PHY id 0x%08lx\n", Hw->PhyId);
    if (Hw->PhyId == 0 || Hw->PhyId == 0xFFFFFFFF)
        return FALSE;
    if (!BcmPhyReset(Hw))
    {
        DbgPrint("BCM57XX: PHY reset timed out\n");
        return FALSE;
    }
    if (!BcmHwReset(Hw))
        return FALSE;

    BcmWrite(Hw, BCM_GRC_MODE,
             BCM_GRC_WSWAP_DATA | BCM_GRC_BSWAP_DATA | BCM_GRC_WSWAP_NONFRM | BCM_GRC_HOST_SENDBDS |
             BCM_GRC_HOST_STACKUP | BCM_GRC_NO_TX_PHDR_CSUM | BCM_GRC_NO_RX_PHDR_CSUM);
    BcmWrite(Hw, BCM_GRC_MISC_CFG, (BcmRead(Hw, BCM_GRC_MISC_CFG) & ~0xFF) | (65 << 1));

    BcmWrite(Hw, BCM_BUFMGR_RDMA_LOW, 0);
    BcmWrite(Hw, BCM_BUFMGR_MACRX_LOW, 0x10);
    BcmWrite(Hw, BCM_BUFMGR_HIGH, 0x60);
    BcmWrite(Hw, BCM_BUFMGR_DMA_LOW, 5);
    BcmWrite(Hw, BCM_BUFMGR_DMA_HIGH, 10);
    BcmWrite(Hw, BCM_BUFMGR_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    if (!BcmWaitBits(Hw, BCM_BUFMGR_MODE, BCM_BLOCK_ENABLE, BCM_BLOCK_ENABLE, 2000, 10))
    {
        DbgPrint("BCM57XX: buffer manager did not start\n");
        return FALSE;
    }

    BcmWrite(Hw, BCM_RCVBDI_STD_THRESH, BCM_RX_REPLENISH);
    BcmWrite(Hw, BCM_RCVDBDI_STD_BD + BCM_RCB_ADDR_HIGH, (ULONG)(Hw->RxStdPhysical >> 32));
    BcmWrite(Hw, BCM_RCVDBDI_STD_BD + BCM_RCB_ADDR_LOW, (ULONG)Hw->RxStdPhysical);
    BcmWrite(Hw, BCM_RCVDBDI_STD_BD + BCM_RCB_NIC_ADDR, BCM_SRAM_RX_BUFFER_DESC);
    BcmWrite(Hw, BCM_RCVDBDI_STD_BD + BCM_RCB_MAXLEN_FLAGS, BCM_RX_STD_RING_SIZE << 16);
    BcmWrite(Hw, BCM_MBOX_RX_STD_PROD, 0);
    BcmWrite(Hw, BCM_MBOX_RX_JUMBO_PROD, 0);

    BcmWriteFlush(Hw, BCM_MBOX_INTERRUPT, 1, 0);
    BcmWrite(Hw, BCM_MBOX_TX_PROD, 0);
    BcmWrite(Hw, BCM_MBOX_RX_RET_CONS, 0);
    BcmWrite(Hw, BCM_HOSTCC_STATUS_ADDR, (ULONG)(Hw->StatusPhysical >> 32));
    BcmWrite(Hw, BCM_HOSTCC_STATUS_ADDR + 4, (ULONG)Hw->StatusPhysical);
    BcmWriteRcb(Hw, BCM_SRAM_SEND_RCB, Hw->TxRingPhysical, BCM_TX_RING_SIZE);
    BcmWriteRcb(Hw, BCM_SRAM_RCV_RET_RCB, Hw->RxReturnPhysical, BCM_RX_RET_RING_SIZE);

    BcmWriteMacAddress(Hw);
    BcmWrite(Hw, BCM_MAC_RX_MTU, BCM_MAX_WIRE_FRAME);
    BcmWrite(Hw, BCM_MAC_TX_LENGTHS, 0x2620);
    BcmWrite(Hw, BCM_MAC_RCV_RULE_CFG, 8);
    BcmWrite(Hw, BCM_RCVLPC_CONFIG, 0x181);

    BcmWrite(Hw, BCM_RDMA_RSRVCTRL, BcmRead(Hw, BCM_RDMA_RSRVCTRL) | BCM_RSRVCTRL_FIFO_FIX);
    BcmWrite(Hw, BCM_RCVLPC_STATSENAB, BcmRead(Hw, BCM_RCVLPC_STATSENAB) & ~BCM_RCVLPC_DACK_FIX);
    BcmWrite(Hw, BCM_RCVLPC_STATSCTRL, 1);
    BcmWrite(Hw, BCM_SNDDATAI_STATSENAB, 0x00FFFFFF);
    BcmWrite(Hw, BCM_SNDDATAI_STATSCTRL, 3);

    BcmWrite(Hw, BCM_HOSTCC_MODE, 0);
    BcmWaitBits(Hw, BCM_HOSTCC_MODE, BCM_HCC_ENABLE, 0, 2000, 10);
    BcmWrite(Hw, BCM_HOSTCC_RX_TICKS, 20);
    BcmWrite(Hw, BCM_HOSTCC_TX_TICKS, 72);
    BcmWrite(Hw, BCM_HOSTCC_RX_FRAMES, 5);
    BcmWrite(Hw, BCM_HOSTCC_TX_FRAMES, 53);
    BcmWrite(Hw, BCM_HOSTCC_RX_FRAMES_INT, 1);
    BcmWrite(Hw, BCM_HOSTCC_TX_FRAMES_INT, 0);
    BcmWrite(Hw, BCM_HOSTCC_MODE, BCM_HCC_ENABLE | BCM_HCC_32BYTE | BCM_HCC_CLRTICK_RX | BCM_HCC_CLRTICK_TX);

    BcmWrite(Hw, BCM_RCVCC_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    BcmWrite(Hw, BCM_RCVLPC_MODE, BCM_BLOCK_ENABLE);

    Hw->MacMode = BCM_MM_TXSTAT_ENABLE | BCM_MM_RXSTAT_ENABLE | BCM_MM_TDE_ENABLE | BCM_MM_RDE_ENABLE |
                  BCM_MM_FHDE_ENABLE | BCM_MM_PORT_GMII;
    BcmWriteFlush(Hw, BCM_MAC_MODE, Hw->MacMode | BCM_MM_RXSTAT_CLEAR | BCM_MM_TXSTAT_CLEAR, 40);

    /* The boot code owns the GPIO state on motherboard parts */
    Value = Hw->LocalControl;
    if (Value & BCM_LCL_GPIO_OE1)
        Value |= BcmRead(Hw, BCM_GRC_LOCAL_CTRL) & BCM_LCL_GPIO_MASK;
    BcmWriteFlush(Hw, BCM_GRC_LOCAL_CTRL, Value, 100);

    BcmWriteFlush(Hw, BCM_WDMAC_MODE, BCM_BLOCK_ENABLE | BCM_DMA_ATTENTIONS | BCM_WDMAC_STATUS_TAG_FIX, 40);
    BcmWriteFlush(Hw, BCM_RDMAC_MODE,
                  BCM_BLOCK_ENABLE | BCM_DMA_ATTENTIONS | BCM_RDMAC_CORRUPTION | BCM_RDMAC_LONG_BURST, 40);

    BcmWrite(Hw, BCM_RCVDCC_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    BcmWrite(Hw, BCM_SNDDATAC_MODE, BCM_BLOCK_ENABLE);
    BcmWrite(Hw, BCM_SNDBDC_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    BcmWrite(Hw, BCM_RCVBDI_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    BcmWrite(Hw, BCM_RCVDBDI_MODE, BCM_BLOCK_ENABLE | BCM_RCVDBDI_INV_RING_SZ);
    BcmWrite(Hw, BCM_SNDDATAI_MODE, BCM_BLOCK_ENABLE);
    BcmWrite(Hw, BCM_SNDBDI_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    BcmWrite(Hw, BCM_SNDBDS_MODE, BCM_BLOCK_ENABLE | BCM_BLOCK_ATTN);
    Hw->Started = TRUE;

    BcmWriteFlush(Hw, BCM_MAC_TX_MODE, BCM_TXM_ENABLE | BCM_TXM_MBUF_LOCKUP_FIX, 100);
    BcmWriteFlush(Hw, BCM_MAC_RX_MODE, BCM_RXM_ENABLE, 10);
    BcmWrite(Hw, BCM_MAC_LED_CTRL, BCM_LED_PHY_1);
    BcmWrite(Hw, BCM_MAC_MI_STAT, 1);
    BcmWriteFlush(Hw, BCM_MAC_LOW_WMARK, 2, 0);

    /* Link changes are polled, so the MAC raises no link events */
    BcmWrite(Hw, BCM_MAC_EVENT, 0);
    BcmWriteFlush(Hw, BCM_MAC_STATUS, BCM_MS_CLEAR_CHANGES, 40);

    for (i = 0; i < ((Hw->SramConfig & BCM_SRAM_CFG_ASF) ? 4UL : 8UL); i++)
    {
        if (i == 2 || i == 3)
            continue;
        BcmWrite(Hw, BCM_MAC_RCV_RULE + i * 8, i == 0 ? 0x42000000 : (i == 1 ? 0x06000004 : 0));
        BcmWrite(Hw, BCM_MAC_RCV_VALUE + i * 8, i < 2 ? 0x7FFFFFFF : 0);
    }

    BcmPhyStartAutoneg(Hw);
    return TRUE;
}

/* Three PHY reads and no waiting, so it can run from the periodic hang check */
VOID
BcmHwPollLink(PBCM_HW Hw)
{
    USHORT Status, Aux = 0;
    ULONG Mbps = 0;
    ULONG Mode;
    BOOLEAN Full = TRUE;

    /* The link bit latches low: the second read is the present state */
    if (!BcmPhyRead(Hw, BCM_PHY_BMSR, &Status) || !BcmPhyRead(Hw, BCM_PHY_BMSR, &Status))
        return;

    if ((Status & BCM_BMSR_LINK) && BcmPhyRead(Hw, BCM_PHY_AUX_STAT, &Aux))
    {
        switch ((Aux >> 8) & 7)
        {
            case 1: Mbps = 10; Full = FALSE; break;
            case 2: Mbps = 10; break;
            case 3: Mbps = 100; Full = FALSE; break;
            case 5: Mbps = 100; break;
            case 6: Mbps = 1000; Full = FALSE; break;
            case 7: Mbps = 1000; break;
        }
    }

    if (Mbps == Hw->LinkMbps && Full == Hw->FullDuplex)
        return;

    Mode = Hw->MacMode & ~(BCM_MM_PORT_MASK | BCM_MM_HALF_DUPLEX);
    Mode |= (Mbps == 10 || Mbps == 100) ? BCM_MM_PORT_MII : BCM_MM_PORT_GMII;
    if (!Full)
        Mode |= BCM_MM_HALF_DUPLEX;
    Hw->MacMode = Mode;
    BcmWriteFlush(Hw, BCM_MAC_MODE, Mode, 40);
    BcmWrite(Hw, BCM_MAC_TX_LENGTHS, (Mbps == 1000 && !Full) ? 0x26FF : 0x2620);

    Mode = BcmRead(Hw, BCM_PCIE_L1_THRESH) & ~BCM_PCIE_L1_THRESH_MASK;
    BcmWrite(Hw, BCM_PCIE_L1_THRESH, Mbps ? Mode | BCM_PCIE_L1_THRESH_MASK : Mode);

    Hw->LinkMbps = Mbps;
    Hw->FullDuplex = Full;
    Hw->LinkUp = Mbps != 0;
}

static VOID
BcmStopBlock(PBCM_HW Hw, ULONG Offset)
{
    BcmWriteFlush(Hw, Offset, BcmRead(Hw, Offset) & ~BCM_BLOCK_ENABLE, 0);
    if (!BcmWaitBits(Hw, Offset, BCM_BLOCK_ENABLE, 0, 1000, 100))
        DbgPrint("BCM57XX: block 0x%04lx did not stop\n", Offset);
}

VOID
BcmHwStop(PBCM_HW Hw)
{
    static const USHORT ReceiveAndSend[] =
    {
        BCM_RCVBDI_MODE, BCM_RCVLPC_MODE, BCM_RCVDBDI_MODE, BCM_RCVDCC_MODE, BCM_RCVCC_MODE,
        BCM_SNDBDS_MODE, BCM_SNDBDI_MODE, BCM_SNDDATAI_MODE, BCM_RDMAC_MODE, BCM_SNDDATAC_MODE, BCM_SNDBDC_MODE
    };
    ULONG i;

    BcmMaskInterrupts(Hw);
    if (!Hw->Started)
        return;

    BcmPauseFirmware(Hw);
    BcmStopBlock(Hw, BCM_MAC_RX_MODE);
    for (i = 0; i < ARRAYSIZE(ReceiveAndSend); i++)
        BcmStopBlock(Hw, ReceiveAndSend[i]);
    BcmWriteFlush(Hw, BCM_MAC_MODE, Hw->MacMode & ~BCM_MM_TDE_ENABLE, 40);
    BcmStopBlock(Hw, BCM_MAC_TX_MODE);
    BcmStopBlock(Hw, BCM_HOSTCC_MODE);
    BcmStopBlock(Hw, BCM_WDMAC_MODE);
    BcmWrite(Hw, BCM_FTQ_RESET, 0xFFFFFFFF);
    BcmWrite(Hw, BCM_FTQ_RESET, 0);
    Hw->Started = FALSE;
    BcmHwReset(Hw);
    BcmMaskInterrupts(Hw);
}

/* Any IRQL: stop DMA with register writes alone */
VOID
BcmHwQuiet(PBCM_HW Hw)
{
    BcmWrite(Hw, BCM_CFG_MISC_HOST_CTRL, Hw->MiscHostControl | BCM_MHC_MASK_INT);
    BcmWrite(Hw, BCM_MBOX_INTERRUPT, 1);
    BcmWrite(Hw, BCM_MAC_RX_MODE, 0);
    BcmWrite(Hw, BCM_MAC_TX_MODE, 0);
    BcmStall(100);
    BcmWrite(Hw, BCM_RDMAC_MODE, 0);
    BcmWrite(Hw, BCM_HOSTCC_MODE, 0);
    BcmWrite(Hw, BCM_WDMAC_MODE, 0);
    (VOID)BcmRead(Hw, BCM_WDMAC_MODE);
}
