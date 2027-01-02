/*
 * PROJECT:     LiberNT Realtek RTL8188EU USB Native 802.11 Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     RTL8188EU register definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define R8E_REG_SYS_ISO_CTRL            0x0000
#define R8E_SYS_ISO_PWC_EV12V           (1UL << 15)
#define R8E_REG_SYS_FUNC                0x0002
#define R8E_SYS_FUNC_BBRSTB             (1UL << 0)
#define R8E_SYS_FUNC_BB_GLB_RSTN        (1UL << 1)
#define R8E_SYS_FUNC_USBA               (1UL << 2)
#define R8E_SYS_FUNC_USBD               (1UL << 4)
#define R8E_SYS_FUNC_CPU_ENABLE         (1UL << 10)
#define R8E_SYS_FUNC_ELDR               (1UL << 12)
#define R8E_SYS_FUNC_DIO_RF             (1UL << 13)
#define R8E_REG_APS_FSMCO               0x0004
#define R8E_APS_FSMCO_MAC_ENABLE        (1UL << 8)
#define R8E_APS_FSMCO_HW_SUSPEND        (1UL << 11)
#define R8E_APS_FSMCO_PCIE              (1UL << 12)
#define R8E_APS_FSMCO_HW_POWERDOWN      (1UL << 15)
#define R8E_REG_SYS_CLKR                0x0008
#define R8E_SYS_CLK_ANA8M               (1UL << 1)
#define R8E_SYS_CLK_LOADER_ENABLE       (1UL << 5)
#define R8E_SYS_CLK_MAC_CLK_ENABLE      (1UL << 11)
#define R8E_REG_9346CR                  0x000a
#define R8E_REG_RSV_CTRL                0x001c
#define R8E_REG_RF_CTRL                 0x001f
#define R8E_RF_ENABLE                   (1UL << 0)
#define R8E_RF_RSTB                     (1UL << 1)
#define R8E_RF_SDMRSTB                  (1UL << 2)
#define R8E_REG_LPLDO_CTRL              0x0023
#define R8E_REG_AFE_XTAL_CTRL           0x0024
#define R8E_REG_AFE_PLL_CTRL            0x0028
#define R8E_REG_EFUSE_CTRL              0x0030
#define R8E_REG_GPIO_MUXCFG             0x0040
#define R8E_REG_GPIO_IO_SEL             0x0042
#define R8E_REG_GPIO_PIN_CTRL           0x0044
#define R8E_REG_GPIO_INTM               0x0048
#define R8E_REG_LEDCFG2                 0x004e
#define R8E_LEDCFG2_HW_LED_CONTROL      (1UL << 1)
#define R8E_LEDCFG2_HW_LED_ENABLE       (1UL << 5)
#define R8E_LEDCFG2_SW_LED_DISABLE      (1UL << 3)
#define R8E_LEDCFG2_SW_LED_CONTROL      (1UL << 5)
#define R8E_LEDCFG2_DPDT_SELECT         (1UL << 7)
#define R8E_REG_PAD_CTRL1               0x0064
#define R8E_REG_MCU_FW_DL               0x0080
#define R8E_MCU_FW_DL_ENABLE            (1UL << 0)
#define R8E_MCU_FW_DL_READY             (1UL << 1)
#define R8E_MCU_FW_DL_CSUM_REPORT       (1UL << 2)
#define R8E_MCU_WINT_INIT_READY         (1UL << 6)
#define R8E_MCU_FW_RAM_SEL              (1UL << 7)
#define R8E_REG_HISR0                   0x00b4
#define R8E_REG_HIMR0                   0x00b0
#define R8E_REG_HIMR1                   0x00b8
#define R8E_REG_HISR1                   0x00bc
#define R8E_IMR0_PSTIMEOUT              (1UL << 29)
#define R8E_IMR0_TBDER                  (1UL << 26)
#define R8E_IMR0_CPWM                   (1UL << 8)
#define R8E_IMR0_CPWM2                  (1UL << 9)
#define R8E_IMR1_TXERR                  (1UL << 11)
#define R8E_IMR1_RXERR                  (1UL << 10)
#define R8E_IMR1_TXFOVW                 (1UL << 9)
#define R8E_IMR1_RXFOVW                 (1UL << 8)
#define R8E_REG_EFUSE_ACCESS            0x00cf
#define R8E_REG_SYS_CFG                 0x00f0
#define R8E_REG_CR                      0x0100
#define R8E_CR_HCI_TXDMA_ENABLE         (1UL << 0)
#define R8E_CR_HCI_RXDMA_ENABLE         (1UL << 1)
#define R8E_CR_TXDMA_ENABLE             (1UL << 2)
#define R8E_CR_RXDMA_ENABLE             (1UL << 3)
#define R8E_CR_PROTOCOL_ENABLE          (1UL << 4)
#define R8E_CR_SCHEDULE_ENABLE          (1UL << 5)
#define R8E_CR_MAC_TX_ENABLE            (1UL << 6)
#define R8E_CR_MAC_RX_ENABLE            (1UL << 7)
#define R8E_CR_SECURITY_ENABLE          (1UL << 9)
#define R8E_CR_CALTIMER_ENABLE          (1UL << 10)
#define R8E_REG_MSR                     0x0102
#define R8E_REG_PBP                     0x0104
#define R8E_REG_TRXDMA_CTRL             0x010c
#define R8E_TRXDMA_CTRL_RXDMA_AGG_EN    (1UL << 2)
#define R8E_TRXDMA_CTRL_VOQ_SHIFT       4
#define R8E_TRXDMA_CTRL_VIQ_SHIFT       6
#define R8E_TRXDMA_CTRL_BEQ_SHIFT       8
#define R8E_TRXDMA_CTRL_BKQ_SHIFT       10
#define R8E_TRXDMA_CTRL_MGQ_SHIFT       12
#define R8E_TRXDMA_CTRL_HIQ_SHIFT       14
#define R8E_TRXDMA_QUEUE_LOW            1
#define R8E_TRXDMA_QUEUE_NORMAL         2
#define R8E_TRXDMA_QUEUE_HIGH           3
#define R8E_REG_TRXFF_BNDY              0x0114
#define R8E_REG_HMTFR                   0x01cc
#define R8E_REG_HMBOX_0                 0x01d0
#define R8E_REG_LLT_INIT                0x01e0
#define R8E_LLT_OP_INACTIVE             0x00000000UL
#define R8E_LLT_OP_WRITE                (0x1UL << 30)
#define R8E_LLT_OP_MASK                 (0x3UL << 30)
#define R8E_REG_RQPN                    0x0200
#define R8E_RQPN_HI_PQ_SHIFT            0
#define R8E_RQPN_LO_PQ_SHIFT            8
#define R8E_RQPN_PUB_PQ_SHIFT           16
#define R8E_RQPN_LOAD                   (1UL << 31)
#define R8E_REG_TDECTRL                 0x0208
#define R8E_REG_TXDMA_OFFSET_CHK        0x020c
#define R8E_TXDMA_OFFSET_DROP_DATA_EN   (1UL << 9)
#define R8E_REG_RQPN_NPQ                0x0214
#define R8E_RQPN_NPQ_SHIFT              0
#define R8E_RQPN_EPQ_SHIFT              16
#define R8E_REG_RXPKT_NUM               0x0284
#define R8E_RXPKT_NUM_RXDMA_IDLE        (1UL << 17)
#define R8E_RXPKT_NUM_RW_RELEASE_EN     (1UL << 18)
#define R8E_REG_FWHW_TXQ_CTRL           0x0420
#define R8E_FWHW_TXQ_CTRL_AMPDU_RETRY   (1UL << 7)
#define R8E_FWHW_TXQ_CTRL_XMIT_MGMT_ACK (1UL << 12)
#define R8E_REG_HWSEQ_CTRL              0x0423
#define R8E_REG_TXPKTBUF_BCNQ_BDNY      0x0424
#define R8E_REG_TXPKTBUF_MGQ_BDNY       0x0425
#define R8E_REG_SPEC_SIFS               0x0428
#define R8E_REG_RETRY_LIMIT             0x042a
#define R8E_REG_DARFRC                  0x0430
#define R8E_REG_RARFRC                  0x0438
#define R8E_REG_RESPONSE_RATE_SET       0x0440
#define R8E_RESPONSE_RATE_BITMAP_ALL    0x000fffffUL
#define R8E_RESPONSE_RATE_RRSR_CCK_1M   0x000ffff1UL
#define R8E_REG_ARFR0                   0x0444
#define R8E_REG_AMPDU_MIN_SPACE         0x045c
#define R8E_REG_TXPKTBUF_WMAC_LBK_BF_HD 0x045d
#define R8E_REG_INIRTS_RATE_SEL         0x0480
#define R8E_REG_PKT_VO_VI_LIFE_TIME     0x04c0
#define R8E_REG_PKT_BE_BK_LIFE_TIME     0x04c2
#define R8E_REG_MAX_AGGR_NUM            0x04ca
#define R8E_REG_BAR_MODE_CTRL           0x04cc
#define R8E_REG_EARLY_MODE_CONTROL_8188E 0x04d0
#define R8E_REG_TX_REPORT_CTRL          0x04ec
#define R8E_TX_REPORT_CTRL_TIMER_ENABLE (1UL << 1)
#define R8E_REG_TX_REPORT_TIME          0x04f0
#define R8E_REG_EDCA_VO_PARAM           0x0500
#define R8E_REG_EDCA_VI_PARAM           0x0504
#define R8E_REG_EDCA_BE_PARAM           0x0508
#define R8E_REG_EDCA_BK_PARAM           0x050c
#define R8E_REG_BEACON_TCFG             0x0510
#define R8E_REG_SIFS_CCK                0x0514
#define R8E_REG_SIFS_OFDM               0x0516
#define R8E_REG_SLOT                    0x051b
#define R8E_REG_TXPAUSE                 0x0522
#define R8E_REG_TBTT_PROHIBIT           0x0540
#define R8E_REG_BEACON_CTRL             0x0550
#define R8E_REG_BEACON_CTRL_1           0x0551
#define R8E_BEACON_DISABLE_TSF_UPDATE   (1UL << 4)
#define R8E_REG_DUAL_TSF_RST            0x0553
#define R8E_DUAL_TSF_TX_OK              (1UL << 5)
#define R8E_REG_BCN_INTERVAL            0x0554
#define R8E_REG_DRIVER_EARLY_INT        0x0558
#define R8E_REG_BEACON_DMA_TIME         0x0559
#define R8E_REG_BCN_PSR_RPT             0x06a8
#define R8E_REG_BW_OPMODE               0x0603
#define R8E_BW_OPMODE_20MHZ             (1UL << 2)
#define R8E_REG_RCR                     0x0608
#define R8E_RCR_ACCEPT_AP               (1UL << 0)
#define R8E_RCR_ACCEPT_PHYS_MATCH       (1UL << 1)
#define R8E_RCR_ACCEPT_MCAST            (1UL << 2)
#define R8E_RCR_ACCEPT_BCAST            (1UL << 3)
#define R8E_RCR_CHECK_BSSID_MATCH       (1UL << 6)
#define R8E_RCR_CHECK_BSSID_BEACON      (1UL << 7)
#define R8E_RCR_ACCEPT_CRC32            (1UL << 8)
#define R8E_RCR_ACCEPT_ICV              (1UL << 9)
#define R8E_RCR_ACCEPT_DATA_FRAME       (1UL << 11)
#define R8E_RCR_ACCEPT_CTRL_FRAME       (1UL << 12)
#define R8E_RCR_ACCEPT_MGMT_FRAME       (1UL << 13)
#define R8E_RCR_HTC_LOC_CTRL            (1UL << 14)
#define R8E_RCR_APPEND_PHYSTAT          (1UL << 28)
#define R8E_RCR_APPEND_ICV              (1UL << 29)
#define R8E_RCR_APPEND_MIC              (1UL << 30)
#define R8E_REG_RX_DRVINFO_SZ           0x060f
#define R8E_REG_MACID                   0x0610
#define R8E_REG_BSSID                   0x0618
#define R8E_REG_MAR                     0x0620
#define R8E_REG_MAC_SPEC_SIFS           0x063a
#define R8E_REG_ACKTO                   0x0640
#define R8E_REG_NAV_UPPER               0x0652
#define R8E_REG_CAM_CMD                 0x0670
#define R8E_CAM_CMD_POLLING             (1UL << 31)
#define R8E_CAM_CMD_WRITE               (1UL << 16)
#define R8E_CAM_CMD_KEY_SHIFT           3
#define R8E_REG_CAM_WRITE               0x0674
#define R8E_CAM_WRITE_VALID             (1UL << 15)
#define R8E_REG_SECURITY_CFG            0x0680
#define R8E_SEC_CFG_TX_USE_DEFKEY       (1UL << 0)
#define R8E_SEC_CFG_RX_USE_DEFKEY       (1UL << 1)
#define R8E_SEC_CFG_TX_SEC_ENABLE       (1UL << 2)
#define R8E_SEC_CFG_RX_SEC_ENABLE       (1UL << 3)
#define R8E_SEC_CFG_TXBC_USE_DEFKEY     (1UL << 6)
#define R8E_SEC_CFG_RXBC_USE_DEFKEY     (1UL << 7)
#define R8E_REG_RXFLTMAP0               0x06a0
#define R8E_REG_RXFLTMAP1               0x06a2
#define R8E_REG_RXFLTMAP2               0x06a4
#define R8E_REG_BCN_PSR_RPT             0x06a8
#define R8E_REG_FPGA0_RF_MODE           0x0800
#define R8E_FPGA_RF_MODE                (1UL << 0)
#define R8E_FPGA_RF_MODE_CCK            (1UL << 24)
#define R8E_FPGA_RF_MODE_OFDM           (1UL << 25)
#define R8E_REG_FPGA0_TX_INFO           0x0804
#define R8E_REG_FPGA0_POWER_SAVE        0x0818
#define R8E_FPGA0_PS_LOWER_CHANNEL      (1UL << 26)
#define R8E_FPGA0_PS_UPPER_CHANNEL      (1UL << 27)
#define R8E_REG_FPGA0_XA_HSSI_PARM1     0x0820
#define R8E_FPGA0_HSSI_PARM1_PI         (1UL << 8)
#define R8E_REG_FPGA0_XA_HSSI_PARM2     0x0824
#define R8E_FPGA0_HSSI_3WIRE_DATA_LEN   0x800
#define R8E_FPGA0_HSSI_3WIRE_ADDR_LEN   0x400
#define R8E_FPGA0_HSSI_PARM2_ADDR_SHIFT 23
#define R8E_FPGA0_HSSI_PARM2_ADDR_MASK  0x7f800000UL
#define R8E_FPGA0_HSSI_PARM2_EDGE_READ  (1UL << 31)
#define R8E_REG_FPGA0_XA_LSSI_PARM      0x0840
#define R8E_FPGA0_LSSI_PARM_ADDR_SHIFT  20
#define R8E_FPGA0_LSSI_PARM_DATA_MASK   0x000fffffUL
#define R8E_REG_FPGA0_XLSSI_READBACK    0x08a0
#define R8E_REG_FPGA0_XHSPI_READBACK    0x08b8
#define R8E_REG_FPGA0_XCD_SWITCH_CTRL   0x085c
#define R8E_REG_FPGA0_XA_RF_INT_OE      0x0860
#define R8E_REG_FPGA0_XB_RF_INT_OE      0x0864
#define R8E_REG_FPGA0_XAB_RF_SW_CTRL    0x0870
#define R8E_REG_FPGA0_XA_RF_SW_CTRL     0x0870
#define R8E_FPGA0_RF_RFENV              (1UL << 4)
#define R8E_FPGA0_RF_TRSW               (1UL << 5)
#define R8E_FPGA0_RF_TRSWB              (1UL << 6)
#define R8E_FPGA0_RF_ANTSW              (1UL << 8)
#define R8E_FPGA0_RF_ANTSWB             (1UL << 9)
#define R8E_FPGA0_RF_PAPE               (1UL << 10)
#define R8E_FPGA0_RF_BD_CTRL_SHIFT      16
#define R8E_REG_FPGA0_XA_HSSI_PARM1_A   0x0820
#define R8E_REG_FPGA0_XB_HSSI_PARM1     0x0828
#define R8E_REG_FPGA0_XB_HSSI_PARM2     0x082c
#define R8E_REG_FPGA0_XB_LSSI_PARM      0x0844
#define R8E_REG_FPGA0_XB_LSSI_READBACK  0x08a4
#define R8E_REG_FPGA0_XB_HSPI_READBACK  0x08bc
#define R8E_REG_FPGA0_XB_RF_SW_CTRL     0x0872
#define R8E_REG_CCK0_SYSTEM             0x0a00
#define R8E_CCK0_SIDEBAND               (1UL << 4)
#define R8E_REG_CCK0_AFE_SETTING        0x0a04
#define R8E_REG_CONFIG_ANT_A            0x0b68
#define R8E_REG_CONFIG_ANT_B            0x0b6c
#define R8E_REG_OFDM0_TRX_PATH_ENABLE   0x0c04
#define R8E_OFDM_RF_PATH_RX_MASK        0x0f
#define R8E_OFDM_RF_PATH_TX_MASK        0xf0
#define R8E_OFDM_RF_PATH_RX_A           (1UL << 0)
#define R8E_OFDM_RF_PATH_RX_B           (1UL << 1)
#define R8E_OFDM_RF_PATH_TX_A           (1UL << 4)
#define R8E_REG_OFDM0_TR_MUX_PAR        0x0c08
#define R8E_REG_OFDM0_XA_RX_IQ_IMBALANCE 0x0c14
#define R8E_REG_OFDM0_XB_RX_IQ_IMBALANCE 0x0c1c
#define R8E_REG_OFDM0_ENERGY_CCA_THRES  0x0c4c
#define R8E_REG_OFDM0_XA_AGC_CORE1      0x0c50
#define R8E_OFDM0_X_AGC_CORE1_IGI_MASK  0x0000007fUL
#define R8E_REG_OFDM0_AGC_PARM1         0x0c70
#define R8E_REG_OFDM0_AGC_RSSI_TABLE    0x0c78
#define R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE 0x0c80
#define R8E_REG_OFDM0_XB_TX_IQ_IMBALANCE 0x0c88
#define R8E_REG_OFDM0_XC_TX_IQ_IMBALANCE 0x0c90
#define R8E_REG_OFDM0_XD_TX_IQ_IMBALANCE 0x0c98
#define R8E_REG_OFDM0_XC_TX_AFE         0x0c94
#define R8E_REG_OFDM0_XD_TX_AFE         0x0c9c
#define R8E_REG_OFDM0_RX_IQ_EXT_ANTA    0x0ca0
#define R8E_REG_OFDM1_LSTF              0x0d00
#define R8E_OFDM_LSTF_PRIME_CH_LOW      (1UL << 10)
#define R8E_OFDM_LSTF_PRIME_CH_HIGH     (1UL << 11)
#define R8E_OFDM_LSTF_PRIME_CH_MASK     (R8E_OFDM_LSTF_PRIME_CH_LOW | R8E_OFDM_LSTF_PRIME_CH_HIGH)
#define R8E_OFDM_LSTF_MASK              0x70000000UL
#define R8E_REG_OFDM1_CFO_TRACKING      0x0d2c
#define R8E_REG_TX_AGC_A_RATE18_06      0x0e00
#define R8E_REG_TX_AGC_A_RATE54_24      0x0e04
#define R8E_REG_TX_AGC_A_CCK1_MCS32     0x0e08
#define R8E_REG_TX_AGC_A_MCS03_MCS00    0x0e10
#define R8E_REG_TX_AGC_A_MCS07_MCS04    0x0e14
#define R8E_REG_TX_AGC_A_MCS11_MCS08    0x0e18
#define R8E_REG_TX_AGC_A_MCS15_MCS12    0x0e1c
#define R8E_REG_FPGA0_IQK               0x0e28
#define R8E_REG_TX_IQK_TONE_A           0x0e30
#define R8E_REG_RX_IQK_TONE_A           0x0e34
#define R8E_REG_TX_IQK_PI_A             0x0e38
#define R8E_REG_RX_IQK_PI_A             0x0e3c
#define R8E_REG_TX_IQK                  0x0e40
#define R8E_REG_RX_IQK                  0x0e44
#define R8E_REG_IQK_AGC_PTS             0x0e48
#define R8E_REG_IQK_AGC_RSP             0x0e4c
#define R8E_REG_BLUETOOTH               0x0e6c
#define R8E_REG_RX_WAIT_CCA             0x0e70
#define R8E_REG_TX_CCK_RFON             0x0e74
#define R8E_REG_TX_CCK_BBON             0x0e78
#define R8E_REG_TX_OFDM_RFON            0x0e7c
#define R8E_REG_TX_OFDM_BBON            0x0e80
#define R8E_REG_TX_TO_RX                0x0e84
#define R8E_REG_TX_TO_TX                0x0e88
#define R8E_REG_RX_CCK                  0x0e8c
#define R8E_REG_RX_OFDM                 0x0ed0
#define R8E_REG_RX_WAIT_RIFS            0x0ed4
#define R8E_REG_RX_TO_RX                0x0ed8
#define R8E_REG_STANDBY                 0x0edc
#define R8E_REG_SLEEP                   0x0ee0
#define R8E_REG_PMPD_ANAEN              0x0eec
#define R8E_REG_TX_POWER_BEFORE_IQK_A   0x0e94
#define R8E_REG_TX_POWER_AFTER_IQK_A    0x0e9c
#define R8E_REG_RX_POWER_BEFORE_IQK_A_2 0x0ea4
#define R8E_REG_RX_POWER_AFTER_IQK_A_2  0x0eac
#define R8E_REG_FW_START_ADDRESS        0x1000
#define R8E_REG_USB_SPECIAL_OPTION      0xfe55
#define R8E_USB_SPEC_INT_BULK_SELECT    (1UL << 4)
#define R8E_USB_SPEC_USB_AGG_ENABLE     (1UL << 3)
#define R8E_RF6052_REG_MODE_AG          0x18
#define R8E_RF6052_REG_AC               0x00
#define R8E_RF6052_REG_WE_LUT           0xef
#define R8E_RF6052_REG_RCK_OS           0x30
#define R8E_RF6052_REG_TXPA_G1          0x31
#define R8E_RF6052_REG_TXPA_G2          0x32
#define R8E_RF6052_REG_T_METER_8723B    0x42

#define R8E_REG_FPGA1_RF_MODE           0x0900
#define R8E_MODE_AG_CHANNEL_MASK        0x3ff
#define R8E_MODE_AG_BW_MASK             0x00000c00UL
#define R8E_MODE_AG_BW_20MHZ            (0x00000c00UL)
#define R8E_REG_TX_AGC_B_RATE18_06      0x0830
#define R8E_REG_TX_AGC_B_RATE54_24      0x0834
#define R8E_REG_TX_AGC_B_CCK1_55_MCS32  0x0838
#define R8E_REG_TX_AGC_B_MCS03_MCS00    0x083c
#define R8E_REG_TX_AGC_B_MCS07_MCS04    0x0848
#define R8E_REG_TX_AGC_B_MCS11_MCS08    0x084c
#define R8E_REG_TX_AGC_B_MCS15_MCS12    0x0868
#define R8E_REG_TX_AGC_B_CCK11_A_CCK2_11 0x086c
#define R8E_REG_FPGA0_XA_LSSI_READBACK  0x08a0
#define R8E_REG_HSPI_XA_READBACK        0x08b8
#define R8E_REG_HSPI_XB_READBACK        0x08bc
#define R8E_REG_FPGA0_XA_RF_INT_OE      0x0860
#define R8E_REG_FPGA0_XB_RF_INT_OE      0x0864
#define R8E_REG_FPGA0_XAB_RF_SW_CTRL    0x0870
#define R8E_REG_FPGA0_XA_RF_SW_CTRL     0x0870
#define R8E_REG_FPGA0_XB_RF_SW_CTRL     0x0872
#define R8E_REG_FPGA0_XCD_RF_SW_CTRL    0x0874
#define R8E_REG_FPGA0_XA_RF_INT_OE      0x0860
#define R8E_REG_CONFIG_ANT_A            0x0b68
#define R8E_REG_CONFIG_ANT_B            0x0b6c
#define R8E_REG_OFDM0_XA_RX_IQ_IMBALANCE 0x0c14
#define R8E_REG_OFDM0_XB_RX_IQ_IMBALANCE 0x0c1c
#define R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE 0x0c80
#define R8E_REG_OFDM0_XB_TX_IQ_IMBALANCE 0x0c88
#define R8E_REG_OFDM0_XC_TX_AFE         0x0c94
#define R8E_REG_OFDM0_XD_TX_AFE         0x0c9c
#define R8E_REG_OFDM0_RX_IQ_EXT_ANTA    0x0ca0
#define R8E_REG_OFDM0_ENERGY_CCA_THRES  0x0c4c
#define R8E_REG_OFDM0_AGC_RSSI_TABLE    0x0c78
#define R8E_REG_FPGA0_XA_HSSI_PARM1     0x0820
#define R8E_REG_FPGA0_XA_HSSI_PARM2     0x0824
#define R8E_REG_FPGA0_XB_HSSI_PARM1     0x0828
#define R8E_REG_FPGA0_XB_HSSI_PARM2     0x082c
#define R8E_REG_FPGA0_XA_LSSI_PARM      0x0840
#define R8E_REG_FPGA0_XB_LSSI_PARM      0x0844
#define R8E_REG_CCK0_AFE_SETTING        0x0a04
#define R8E_REG_CONFIG_ANT_A            0x0b68
#define R8E_REG_CONFIG_ANT_B            0x0b6c
#define R8E_REG_OFDM0_TRX_PATH_ENABLE   0x0c04
#define R8E_REG_OFDM0_TR_MUX_PAR        0x0c08
#define R8E_REG_OFDM0_XA_AGC_CORE1      0x0c50
#define R8E_REG_OFDM1_CFO_TRACKING      0x0d2c
#define R8E_REG_FPGA0_IQK               0x0e28
#define R8E_REG_TX_IQK_TONE_A           0x0e30
#define R8E_REG_RX_IQK_TONE_A           0x0e34
#define R8E_REG_TX_IQK_PI_A             0x0e38
#define R8E_REG_RX_IQK_PI_A             0x0e3c
#define R8E_REG_TX_IQK                  0x0e40
#define R8E_REG_RX_IQK                  0x0e44
#define R8E_REG_IQK_AGC_PTS             0x0e48
#define R8E_REG_IQK_AGC_RSP             0x0e4c
#define R8E_REG_BLUETOOTH               0x0e6c
#define R8E_REG_RX_WAIT_CCA             0x0e70
#define R8E_REG_TX_CCK_RFON             0x0e74
#define R8E_REG_TX_CCK_BBON             0x0e78
#define R8E_REG_TX_OFDM_RFON            0x0e7c
#define R8E_REG_TX_OFDM_BBON            0x0e80
#define R8E_REG_TX_TO_RX                0x0e84
#define R8E_REG_TX_TO_TX                0x0e88
#define R8E_REG_RX_CCK                  0x0e8c
#define R8E_REG_RX_OFDM                 0x0ed0
#define R8E_REG_RX_WAIT_RIFS            0x0ed4
#define R8E_REG_RX_TO_RX                0x0ed8
#define R8E_REG_STANDBY                 0x0edc
#define R8E_REG_SLEEP                   0x0ee0
#define R8E_REG_PMPD_ANAEN              0x0eec
#define R8E_REG_TX_POWER_BEFORE_IQK_A   0x0e94
#define R8E_REG_TX_POWER_AFTER_IQK_A    0x0e9c
#define R8E_REG_RX_POWER_BEFORE_IQK_A_2 0x0ea4
#define R8E_REG_RX_POWER_AFTER_IQK_A_2  0x0eac
#define R8E_REG_BCN_PSR_RPT             0x06a8
#define R8E_REG_BCN_MAX_ERR             0x055d
#define R8E_REG_GPIO_PIN_CTRL           0x0044
