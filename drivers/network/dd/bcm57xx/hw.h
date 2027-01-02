/*
 * PROJECT:     LiberNT Broadcom BCM5784M Ethernet Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     BCM5784M registers, DMA structures and hardware layer interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define BCM_CFG_COMMAND                 0x04
#define BCM_CFG_CACHE_LINE              0x0C
#define BCM_CFG_CAP_POINTER             0x34
#define BCM_CFG_MISC_HOST_CTRL          0x68
#define BCM_CFG_PCISTATE                0x70
#define BCM_CFG_MEM_WIN_BASE            0x7C
#define BCM_CFG_MEM_WIN_DATA            0x84
#define BCM_CFG_PRODUCT_ID              0xBC
#define BCM_CMD_MEMORY                  0x0002
#define BCM_CMD_MASTER                  0x0004
#define BCM_CMD_MWI                     0x0010
#define BCM_CMD_INTX_DISABLE            0x0400
#define BCM_CAP_ID_PCIE                 0x10
#define BCM_PCIE_DEVCTL                 0x08
#define BCM_PCIE_DEVSTA                 0x0A
#define BCM_PCIE_LNKCTL                 0x10
#define BCM_PCIE_DEVCTL_RELAXED         0x0010
#define BCM_PCIE_DEVCTL_NOSNOOP         0x0800
#define BCM_PCIE_DEVSTA_ERRORS          0x000F
#define BCM_PCIE_LNKCTL_CLKREQ          0x0100

#define BCM_MHC_MASK_INT                0x00000002
#define BCM_MHC_WORD_SWAP               0x00000008
#define BCM_MHC_PCISTATE_RW             0x00000010
#define BCM_MHC_INDIRECT                0x00000080
#define BCM_MHC_TAGGED_STATUS           0x00000200
#define BCM_MHC_CHIPREV                 0xFFFF0000
#define BCM_PCISTATE_INT_NOT_ACTIVE     0x00000002
#define BCM_PCISTATE_ROM_ENABLE         0x00000020
#define BCM_PCISTATE_ROM_RETRY          0x00000040

#define BCM_MBOX_INTERRUPT              0x0204
#define BCM_MBOX_RX_STD_PROD            0x026C
#define BCM_MBOX_RX_JUMBO_PROD          0x0274
#define BCM_MBOX_RX_RET_CONS            0x0284
#define BCM_MBOX_TX_PROD                0x0304

#define BCM_MAC_MODE                    0x0400
#define BCM_MAC_STATUS                  0x0404
#define BCM_MAC_EVENT                   0x0408
#define BCM_MAC_LED_CTRL                0x040C
#define BCM_MAC_ADDR_HIGH               0x0410
#define BCM_MAC_ADDR_LOW                0x0414
#define BCM_MAC_BACKOFF_SEED            0x0438
#define BCM_MAC_RX_MTU                  0x043C
#define BCM_MAC_MI_COM                  0x044C
#define BCM_MAC_MI_STAT                 0x0450
#define BCM_MAC_MI_MODE                 0x0454
#define BCM_MAC_TX_MODE                 0x045C
#define BCM_MAC_TX_LENGTHS              0x0464
#define BCM_MAC_RX_MODE                 0x0468
#define BCM_MAC_HASH                    0x0470
#define BCM_MAC_RCV_RULE                0x0480
#define BCM_MAC_RCV_VALUE               0x0484
#define BCM_MAC_RCV_RULE_CFG            0x0500
#define BCM_MAC_LOW_WMARK               0x0504

#define BCM_MM_HALF_DUPLEX              0x00000002
#define BCM_MM_PORT_MII                 0x00000004
#define BCM_MM_PORT_GMII                0x00000008
#define BCM_MM_PORT_MASK                0x0000000C
#define BCM_MM_RXSTAT_ENABLE            0x00000800
#define BCM_MM_RXSTAT_CLEAR             0x00001000
#define BCM_MM_TXSTAT_ENABLE            0x00004000
#define BCM_MM_TXSTAT_CLEAR             0x00008000
#define BCM_MM_TDE_ENABLE               0x00200000
#define BCM_MM_RDE_ENABLE               0x00400000
#define BCM_MM_FHDE_ENABLE              0x00800000
#define BCM_MS_CLEAR_CHANGES            0x00401018
#define BCM_MI_BUSY                     0x20000000
#define BCM_MI_READ                     0x08000000
#define BCM_MI_WRITE                    0x04000000
#define BCM_MI_MODE_500KHZ              0x00008000
#define BCM_TXM_ENABLE                  0x00000002
#define BCM_TXM_MBUF_LOCKUP_FIX         0x00000100
#define BCM_RXM_ENABLE                  0x00000002
#define BCM_RXM_PROMISC                 0x00000100
#define BCM_RXM_KEEP_VLAN               0x00000400
#define BCM_LED_PHY_1                   0x00000800

#define BCM_BLOCK_ENABLE                0x00000002
#define BCM_BLOCK_ATTN                  0x00000004
#define BCM_SNDDATAI_MODE               0x0C00
#define BCM_SNDDATAI_STATSCTRL          0x0C08
#define BCM_SNDDATAI_STATSENAB          0x0C0C
#define BCM_SNDDATAC_MODE               0x1000
#define BCM_SNDBDS_MODE                 0x1400
#define BCM_SNDBDI_MODE                 0x1800
#define BCM_SNDBDC_MODE                 0x1C00
#define BCM_RCVLPC_MODE                 0x2000
#define BCM_RCVLPC_CONFIG               0x2010
#define BCM_RCVLPC_STATSCTRL            0x2014
#define BCM_RCVLPC_STATSENAB            0x2018
#define BCM_RCVLPC_DACK_FIX             0x00040000
#define BCM_RCVDBDI_MODE                0x2400
#define BCM_RCVDBDI_STD_BD              0x2450
#define BCM_RCVDBDI_INV_RING_SZ         0x00000010
#define BCM_RCVDCC_MODE                 0x2800
#define BCM_RCVBDI_MODE                 0x2C00
#define BCM_RCVBDI_STD_THRESH           0x2C18
#define BCM_RCVCC_MODE                  0x3000

#define BCM_CPMU_CTRL                   0x3600
#define BCM_CPMU_LSPD_1000MB            0x360C
#define BCM_CPMU_D0_POLICY              0x3614
#define BCM_CPMU_ORIDE_EN               0x3628
#define BCM_CPMU_10MB_RXONLY            0x00010000
#define BCM_CPMU_MACCLK_MASK            0x001F0000
#define BCM_CPMU_MACCLK_12_5            0x00110000
#define BCM_CPMU_MAC_ORIDE_EN           0x00002000

#define BCM_HOSTCC_MODE                 0x3C00
#define BCM_HOSTCC_RX_TICKS             0x3C08
#define BCM_HOSTCC_TX_TICKS             0x3C0C
#define BCM_HOSTCC_RX_FRAMES            0x3C10
#define BCM_HOSTCC_TX_FRAMES            0x3C14
#define BCM_HOSTCC_RX_FRAMES_INT        0x3C20
#define BCM_HOSTCC_TX_FRAMES_INT        0x3C24
#define BCM_HOSTCC_STATUS_ADDR          0x3C38
#define BCM_HCC_ENABLE                  0x00000002
#define BCM_HCC_NOW                     0x00000008
#define BCM_HCC_32BYTE                  0x00000100
#define BCM_HCC_CLRTICK_RX              0x00000200
#define BCM_HCC_CLRTICK_TX              0x00000400

#define BCM_MEMARB_MODE                 0x4000
#define BCM_BUFMGR_MODE                 0x4400
#define BCM_BUFMGR_RDMA_LOW             0x4410
#define BCM_BUFMGR_MACRX_LOW            0x4414
#define BCM_BUFMGR_HIGH                 0x4418
#define BCM_BUFMGR_DMA_LOW              0x4434
#define BCM_BUFMGR_DMA_HIGH             0x4438
#define BCM_RDMAC_MODE                  0x4800
#define BCM_RDMAC_STATUS                0x4804
#define BCM_RDMA_RSRVCTRL               0x4900
#define BCM_WDMAC_MODE                  0x4C00
#define BCM_WDMAC_STATUS                0x4C04
#define BCM_FTQ_RESET                   0x5C00
#define BCM_DMA_ATTENTIONS              0x000003FC
#define BCM_RDMAC_CORRUPTION            0x00003800
#define BCM_RDMAC_LONG_BURST            0x00030000
#define BCM_WDMAC_STATUS_TAG_FIX        0x20000000
#define BCM_RSRVCTRL_FIFO_FIX           0x00000004

#define BCM_GRC_MODE                    0x6800
#define BCM_GRC_MISC_CFG                0x6804
#define BCM_GRC_LOCAL_CTRL              0x6808
#define BCM_GRC_RX_CPU_EVENT            0x6810
#define BCM_GRC_FASTBOOT_PC             0x6894
#define BCM_GRC_WSWAP_NONFRM            0x00000004
#define BCM_GRC_BSWAP_DATA              0x00000010
#define BCM_GRC_WSWAP_DATA              0x00000020
#define BCM_GRC_HOST_STACKUP            0x00010000
#define BCM_GRC_HOST_SENDBDS            0x00020000
#define BCM_GRC_NO_TX_PHDR_CSUM         0x00100000
#define BCM_GRC_NO_RX_PHDR_CSUM         0x00800000
#define BCM_GRC_CORECLK_RESET           0x00000001
#define BCM_GRC_PCIE_RESET_FLAG         0x20000000
#define BCM_LCL_GPIO_OE1                0x00001000
#define BCM_LCL_GPIO_OUTPUT1            0x00008000
#define BCM_LCL_GPIO_MASK               0x0001F800
#define BCM_LCL_AUTO_SEEPROM            0x01000000
#define BCM_CPU_DRIVER_EVENT            0x00004000

#define BCM_NVRAM_SWARB                 0x7020
#define BCM_SWARB_REQ_SET1              0x00000002
#define BCM_SWARB_REQ_CLR1              0x00000020
#define BCM_SWARB_GNT1                  0x00000200
#define BCM_OTP_MODE                    0x7500
#define BCM_OTP_CTRL                    0x7504
#define BCM_OTP_STATUS                  0x7508
#define BCM_OTP_ADDRESS                 0x750C
#define BCM_OTP_READ_DATA               0x7514
#define BCM_OTP_CMD_READ                0x00000000
#define BCM_OTP_CMD_START               0x00000001
#define BCM_OTP_CMD_INIT                0x00000008
#define BCM_OTP_ADDRESS_HIGH            0x000000A0
#define BCM_OTP_ADDRESS_LOW             0x00000080
#define BCM_OTP_DEFAULT                 0x286C1640

#define BCM_PCIE_TRANSACTION            0x7C00
#define BCM_PCIE_L1_THRESH              0x7D28
#define BCM_PCIE_L1_THRESH_MASK         0x0000FF00
#define BCM_PCIE_PHY_TSTCTL             0x7E2C
#define BCM_PCIE_TSTCTL_PCIE10          0x00000040
#define BCM_PCIE_TSTCTL_SCRAMBLE        0x00000020

#define BCM_SRAM_SEND_RCB               0x0100
#define BCM_SRAM_RCV_RET_RCB            0x0200
#define BCM_SRAM_FW_MBOX                0x0B50
#define BCM_SRAM_CFG_SIGNATURE          0x0B54
#define BCM_SRAM_CFG                    0x0B58
#define BCM_SRAM_FW_CMD                 0x0B78
#define BCM_SRAM_MAC_HIGH               0x0C14
#define BCM_SRAM_MAC_LOW                0x0C18
#define BCM_SRAM_RX_BUFFER_DESC         0x6000
#define BCM_SRAM_MAGIC                  0x4B657654
#define BCM_SRAM_MAC_SIGNATURE          0x484B
#define BCM_SRAM_CFG_ASF                0x00000080
#define BCM_SRAM_CFG_EEPROM_WP          0x00000100
#define BCM_FWCMD_PAUSE                 0x00000002
#define BCM_RCB_ADDR_HIGH               0x00
#define BCM_RCB_ADDR_LOW                0x04
#define BCM_RCB_MAXLEN_FLAGS            0x08
#define BCM_RCB_NIC_ADDR                0x0C

#define BCM_PHY_ADDRESS                 1
#define BCM_PHY_BMCR                    0x00
#define BCM_PHY_BMSR                    0x01
#define BCM_PHY_ID1                     0x02
#define BCM_PHY_ID2                     0x03
#define BCM_PHY_ADVERTISE               0x04
#define BCM_PHY_CTRL1000                0x09
#define BCM_PHY_DSP_RW                  0x15
#define BCM_PHY_DSP_ADDRESS             0x17
#define BCM_PHY_AUX_CTRL                0x18
#define BCM_PHY_AUX_STAT                0x19
#define BCM_PHY_INT_STATUS              0x1A
#define BCM_PHY_INT_MASK                0x1B
#define BCM_BMCR_RESET                  0x8000
#define BCM_BMCR_ANENABLE               0x1000
#define BCM_BMCR_ANRESTART              0x0200
#define BCM_BMSR_LINK                   0x0004
#define BCM_ADV_10_100_ALL              0x01E1
#define BCM_ADV_1000_ALL                0x0300
#define BCM_AUX_SEL_AUXCTL              0x0000
#define BCM_AUX_SEL_PWRCTL              0x0002
#define BCM_AUX_SEL_MISC                0x0007
#define BCM_AUX_READ_SHIFT              12
#define BCM_AUX_SMDSP_ENABLE            0x0800
#define BCM_AUX_TX_6DB                  0x0400
#define BCM_AUX_MISC_WRITE              0x8000
#define BCM_AUX_MISC_FORCE_MDIX         0x0200
#define BCM_AUX_MISC_WIRESPEED          0x0010
#define BCM_DSP_TAP1                    0x0001
#define BCM_DSP_JITTER                  0x000A
#define BCM_DSP_AADJ1CH0                0x001F
#define BCM_DSP_AADJ1CH3                0x601F
#define BCM_DSP_EXP8                    0x0F08
#define BCM_DSP_EXP75                   0x0F75
#define BCM_DSP_EXP96                   0x0F96
#define BCM_DSP_EXP97                   0x0F97

#define BCM_ASIC_5784                   0x5784
#define BCM_CHIP_5784_AX                0x57840

#define BCM_TX_RING_SIZE                512
#define BCM_RX_STD_RING_SIZE            512
#define BCM_RX_RET_RING_SIZE            512
#define BCM_RX_BUFFERS                  256
#define BCM_RX_BUFFER_LENGTH            1536
#define BCM_MAX_WIRE_FRAME              1522
#define BCM_FCS_LENGTH                  4
#define BCM_RX_REPLENISH                16

typedef struct _BCM_TX_BD
{
    ULONG AddressHigh;
    ULONG AddressLow;
    ULONG LengthFlags;
    ULONG Vlan;
} BCM_TX_BD, *PBCM_TX_BD;

typedef struct _BCM_RX_BD
{
    ULONG AddressHigh;
    ULONG AddressLow;
    ULONG IndexLength;
    ULONG TypeFlags;
    ULONG Checksum;
    ULONG ErrorVlan;
    ULONG Reserved;
    ULONG Opaque;
} BCM_RX_BD, *PBCM_RX_BD;

typedef struct _BCM_STATUS_BLOCK
{
    ULONG Status;
    ULONG Tag;
    USHORT RxJumboConsumer;
    USHORT RxStdConsumer;
    USHORT RxMiniConsumer;
    USHORT Reserved;
    USHORT RxProducer;
    USHORT TxConsumer;
    ULONG Unused[15];
} BCM_STATUS_BLOCK, *PBCM_STATUS_BLOCK;

#define BCM_TXBD_END                    0x0004
#define BCM_RXBD_END                    0x0004
#define BCM_RXBD_OPAQUE_STD             0x00010000
#define BCM_RXBD_ERROR_MASK             0xFFFF0000
#define BCM_RXBD_ODD_NIBBLE             0x00100000

C_ASSERT(sizeof(BCM_TX_BD) == 16);
C_ASSERT(sizeof(BCM_RX_BD) == 32);
C_ASSERT(sizeof(BCM_STATUS_BLOCK) == 80);
C_ASSERT(FIELD_OFFSET(BCM_STATUS_BLOCK, RxProducer) == 16);
C_ASSERT(FIELD_OFFSET(BCM_STATUS_BLOCK, TxConsumer) == 18);

typedef struct _BCM_HW
{
    PVOID Context;
    PUCHAR Registers;
    ULONG64 StatusPhysical;
    ULONG64 TxRingPhysical;
    ULONG64 RxStdPhysical;
    ULONG64 RxReturnPhysical;
    ULONG ChipRevision;
    ULONG MiscHostControl;
    ULONG MacMode;
    ULONG RxMode;
    ULONG LocalControl;
    ULONG PhyOtp;
    ULONG PhyId;
    ULONG SramConfig;
    ULONG CacheLine;
    USHORT PciCommand;
    UCHAR PcieCapability;
    volatile BOOLEAN Resetting;
    BOOLEAN Started;
    BOOLEAN FirmwareAnswered;
    BOOLEAN LinkUp;
    BOOLEAN FullDuplex;
    ULONG LinkMbps;
    UCHAR MacAddress[6];
} BCM_HW, *PBCM_HW;

ULONG BcmReadConfig(PBCM_HW Hw, ULONG Offset, ULONG Length);
VOID BcmWriteConfig(PBCM_HW Hw, ULONG Offset, ULONG Value, ULONG Length);
VOID BcmStall(ULONG Microseconds);
VOID BcmSleep(ULONG Milliseconds);

FORCEINLINE ULONG BcmRead(PBCM_HW Hw, ULONG Offset)
{
    return READ_REGISTER_ULONG((volatile ULONG *)(Hw->Registers + Offset));
}

FORCEINLINE VOID BcmWrite(PBCM_HW Hw, ULONG Offset, ULONG Value)
{
    WRITE_REGISTER_ULONG((volatile ULONG *)(Hw->Registers + Offset), Value);
}

BOOLEAN BcmHwIdentify(PBCM_HW Hw);
BOOLEAN BcmHwReset(PBCM_HW Hw);
BOOLEAN BcmHwReadMacAddress(PBCM_HW Hw);
BOOLEAN BcmHwStart(PBCM_HW Hw);
VOID BcmHwStop(PBCM_HW Hw);
VOID BcmHwQuiet(PBCM_HW Hw);
VOID BcmHwEnableInterrupts(PBCM_HW Hw, ULONG LastTag);
VOID BcmHwSetReceiveFilter(PBCM_HW Hw, BOOLEAN Promiscuous, BOOLEAN Multicast);
VOID BcmHwPollLink(PBCM_HW Hw);
