/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     BSD-3-Clause (see COPYING.iwlwifi in this directory)
 * PURPOSE:     Device registers, firmware file format and host command layouts
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#pragma once

#define CSR_HW_IF_CONFIG_REG                    0x000
#define CSR_INT_COALESCING                      0x004
#define CSR_INT                                 0x008
#define CSR_INT_MASK                            0x00C
#define CSR_FH_INT_STATUS                       0x010
#define CSR_RESET                               0x020
#define CSR_GP_CNTRL                            0x024
#define CSR_HW_REV                              0x028
#define CSR_GIO_REG                             0x03C
#define CSR_CTXT_INFO_BA                        0x040
#define CSR_UCODE_DRV_GP1_CLR                   0x05C
#define CSR_MBOX_SET_REG                        0x088
#define CSR_HW_RF_ID                            0x09C
#define CSR_MAC_SHADOW_REG_CTRL                 0x0A8
#define CSR_GIO_CHICKEN_BITS                    0x100
#define CSR_DBG_HPET_MEM_REG                    0x240
#define CSR_DBG_LINK_PWR_MGMT_REG               0x250
#define CSR_MAC_ADDR0_OTP                       0x380
#define CSR_MAC_ADDR1_OTP                       0x384
#define CSR_MAC_ADDR0_STRAP                     0x388
#define CSR_MAC_ADDR1_STRAP                     0x38C

#define HBUS_TARG_PRPH_WADDR                    0x444
#define HBUS_TARG_PRPH_RADDR                    0x448
#define HBUS_TARG_PRPH_WDAT                     0x44C
#define HBUS_TARG_PRPH_RDAT                     0x450
#define HBUS_TARG_WRPTR                         0x460

#define RFH_Q0_FRBDCB_WIDX_TRG                  0x1C80

#define CSR_HW_IF_CONFIG_REG_HAP_WAKE           0x00080000
#define CSR_HW_IF_CONFIG_REG_PCI_OWN_SET        0x00400000
#define CSR_HW_IF_CONFIG_REG_WAKE_ME            0x08000000

#define CSR_MBOX_SET_REG_OS_ALIVE               0x00000020

#define CSR_INT_BIT_FH_RX                       0x80000000
#define CSR_INT_BIT_HW_ERR                      0x20000000
#define CSR_INT_BIT_RX_PERIODIC                 0x10000000
#define CSR_INT_BIT_FH_TX                       0x08000000
#define CSR_INT_BIT_SW_ERR                      0x02000000
#define CSR_INT_BIT_RF_KILL                     0x00000080
#define CSR_INT_BIT_SW_RX                       0x00000008
#define CSR_INT_BIT_RESET_DONE                  0x00000004
#define CSR_INT_BIT_WAKEUP                      0x00000002
#define CSR_INT_BIT_ALIVE                       0x00000001
#define CSR_INI_SET_MASK                        (CSR_INT_BIT_FH_RX | CSR_INT_BIT_HW_ERR | \
                                                 CSR_INT_BIT_FH_TX | CSR_INT_BIT_SW_ERR | \
                                                 CSR_INT_BIT_RF_KILL | CSR_INT_BIT_SW_RX | \
                                                 CSR_INT_BIT_WAKEUP | CSR_INT_BIT_RESET_DONE | \
                                                 CSR_INT_BIT_ALIVE | CSR_INT_BIT_RX_PERIODIC)

#define CSR_MSIX_FH_INT_CAUSES_AD               0x2800
#define CSR_MSIX_FH_INT_MASK_AD                 0x2804
#define CSR_MSIX_HW_INT_CAUSES_AD               0x2808
#define CSR_MSIX_HW_INT_MASK_AD                 0x280C
#define CSR_MSIX_AUTOMASK_ST_AD                 0x2810
#define CSR_MSIX_RX_IVAR(Cause)                 (0x2880 + (Cause))
#define CSR_MSIX_IVAR(Cause)                    (0x2890 + (Cause))
#define CSR_MSIX_IVAR_END                       0x28C0

#define MSIX_FH_INT_CAUSES_Q0                   0x00000001
#define MSIX_FH_INT_CAUSES_D2S_CH0_NUM          0x00010000
#define MSIX_FH_INT_CAUSES_D2S_CH1_NUM          0x00020000
#define MSIX_FH_INT_CAUSES_S2D                  0x00080000
#define MSIX_FH_INT_CAUSES_FH_ERR               0x00200000

#define MSIX_HW_INT_CAUSES_REG_ALIVE            0x00000001
#define MSIX_HW_INT_CAUSES_REG_WAKEUP           0x00000002
#define MSIX_HW_INT_CAUSES_REG_RESET_DONE       0x00000004
#define MSIX_HW_INT_CAUSES_REG_TOP_FATAL_ERR    0x00000008
#define MSIX_HW_INT_CAUSES_REG_CT_KILL          0x00000040
#define MSIX_HW_INT_CAUSES_REG_RF_KILL          0x00000080
#define MSIX_HW_INT_CAUSES_REG_PERIODIC         0x00000100
#define MSIX_HW_INT_CAUSES_REG_SW_ERR           0x02000000
#define MSIX_HW_INT_CAUSES_REG_SCD              0x04000000
#define MSIX_HW_INT_CAUSES_REG_FH_TX            0x08000000
#define MSIX_HW_INT_CAUSES_REG_HW_ERR           0x20000000
#define MSIX_HW_INT_CAUSES_REG_HAP              0x40000000

#define MSIX_FH_INT_CAUSES_NON_RX               (MSIX_FH_INT_CAUSES_D2S_CH0_NUM | MSIX_FH_INT_CAUSES_D2S_CH1_NUM | \
                                                 MSIX_FH_INT_CAUSES_S2D | MSIX_FH_INT_CAUSES_FH_ERR)
#define MSIX_HW_INT_CAUSES_ALL                  (MSIX_HW_INT_CAUSES_REG_ALIVE | MSIX_HW_INT_CAUSES_REG_WAKEUP | \
                                                 MSIX_HW_INT_CAUSES_REG_RESET_DONE | MSIX_HW_INT_CAUSES_REG_TOP_FATAL_ERR | \
                                                 MSIX_HW_INT_CAUSES_REG_CT_KILL | MSIX_HW_INT_CAUSES_REG_RF_KILL | \
                                                 MSIX_HW_INT_CAUSES_REG_PERIODIC | MSIX_HW_INT_CAUSES_REG_SW_ERR | \
                                                 MSIX_HW_INT_CAUSES_REG_SCD | MSIX_HW_INT_CAUSES_REG_FH_TX | \
                                                 MSIX_HW_INT_CAUSES_REG_HW_ERR | MSIX_HW_INT_CAUSES_REG_HAP)
#define MSIX_FH_IVAR_BASE                       16
#define MSIX_HW_IVAR_BASE                       16
#define MSIX_NON_AUTO_CLEAR_CAUSE               0x80
#define IWL_PCI_MSIX_ENABLE                     0x8000

#define CSR_RESET_REG_FLAG_SW_RESET             0x00000080
#define CSR_RESET_REG_FLAG_MASTER_DISABLED      0x00000100
#define CSR_RESET_REG_FLAG_STOP_MASTER          0x00000200
#define CSR_RESET_LINK_PWR_MGMT_DISABLED        0x80000000

#define CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY   0x00000001
#define CSR_GP_CNTRL_REG_FLAG_INIT_DONE         0x00000004
#define CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ    0x00000008
#define CSR_GP_CNTRL_REG_FLAG_GOING_TO_SLEEP    0x00000010
#define CSR_GP_CNTRL_REG_FLAG_HW_RF_KILL_SW     0x08000000

#define CSR_GIO_REG_VAL_L0S_DISABLED            0x00000002
#define CSR_GIO_CHICKEN_BITS_REG_BIT_L1A_NO_L0S_RX 0x00800000
#define CSR_DBG_HPET_MEM_REG_VAL                0xFFFF0000

#define CSR_UCODE_SW_BIT_RFKILL                 0x00000002
#define CSR_UCODE_DRV_GP1_BIT_CMD_BLOCKED       0x00000004

#define CSR_HW_REV_TYPE(Value)                  (((Value) & 0x000FFF0) >> 4)
#define CSR_HW_REV_STEP(Value)                  ((Value) & 0xF)
#define CSR_HW_RFID_TYPE(Value)                 (((Value) & 0x0FFF000) >> 12)
#define IWL_CFG_MAC_TYPE_QU                     0x33
#define CSR_HW_RF_ID_TYPE_HR                    0x10A

#define IWL_PRPH_MASK                           0x000FFFFF
#define UREG_CHICK                              0xA05C00
#define UREG_CHICK_MSI_ENABLE                   0x01000000
#define UREG_CHICK_MSIX_ENABLE                  0x02000000
#define UREG_CPU_INIT_RUN                       0xA05C44
#define HPM_MAC_LTR_CSR                         0xA0348C
#define HPM_MAC_LTR_ENABLE_ALL                  0x0000000F
#define HPM_UMAC_LTR                            0xA03480
#define IWL_LTR_250_USEC                        0x88FA88FA
#define HPM_DEBUG                               0xA03440
#define HPM_DEBUG_PERSISTENCE_BIT               0x00001000
#define HPM_HIPM_GEN_CFG                        0xA03458
#define HPM_HIPM_GEN_CFG_CR_PG_EN               0x00000001
#define HPM_HIPM_GEN_CFG_CR_SLP_EN              0x00000002
#define HPM_HIPM_GEN_CFG_CR_FORCE_ACTIVE        0x00000400
#define PREG_PRPH_WPROT_22000                   0xA04D00
#define PREG_WFPM_ACCESS                        0x00001000

#define IWL_UCODE_MAGIC                         0x0A4C5749
#define IWL_UCODE_TLV_SEC_RT                    19
#define IWL_UCODE_TLV_API_CHANGES_SET           29
#define IWL_UCODE_TLV_ENABLED_CAPABILITIES      30
#define IWL_UCODE_TLV_PHY_SKU                   23
#define IWL_UCODE_TLV_PAGING                    32
#define IWL_UCODE_TLV_FW_VERSION                36
#define IWL_UCODE_TLV_CMD_VERSIONS              48
#define IWL_CPU1_CPU2_SEPARATOR_SECTION         0xFFFFCCCC
#define IWL_PAGING_SEPARATOR_SECTION            0xAAAABBBB
#define IWL_PAGING_BLOCK_SIZE                   0x1000

#pragma pack(push, 1)

typedef struct _IWL_UCODE_HEADER
{
    ULONG Zero;
    ULONG Magic;
    UCHAR HumanReadable[64];
    ULONG Version;
    ULONG Build;
    ULONGLONG Ignore;
} IWL_UCODE_HEADER, *PIWL_UCODE_HEADER;

typedef struct _IWL_UCODE_TLV
{
    ULONG Type;
    ULONG Length;
} IWL_UCODE_TLV, *PIWL_UCODE_TLV;

typedef struct _IWL_UCODE_API
{
    ULONG Index;
    ULONG Flags;
} IWL_UCODE_API, *PIWL_UCODE_API;

typedef struct _IWL_FW_CMD_VERSION
{
    UCHAR Command;
    UCHAR Group;
    UCHAR CommandVersion;
    UCHAR NotificationVersion;
} IWL_FW_CMD_VERSION, *PIWL_FW_CMD_VERSION;

#define IWL_CTXT_INFO_TFD_FORMAT_LONG           0x00000100
#define IWL_CTXT_INFO_RB_CB_SIZE_SHIFT          4
#define IWL_CTXT_INFO_RB_SIZE_SHIFT             9
#define IWL_CTXT_INFO_RB_SIZE_4K                0x4
#define IWL_MAX_DRAM_ENTRY                      64

typedef struct _IWL_CONTEXT_INFO
{
    USHORT MacId;
    USHORT Version;
    USHORT Size;
    USHORT Reserved;
    ULONG ControlFlags;
    ULONG ControlReserved;
    ULONGLONG Reserved0;
    ULONGLONG FreeRbdAddress;
    ULONGLONG UsedRbdAddress;
    ULONGLONG StatusWritePointer;
    ULONGLONG CommandQueueAddress;
    UCHAR CommandQueueSize;
    UCHAR CommandReserved[7];
    ULONG Reserved1[4];
    ULONGLONG CoreDumpAddress;
    ULONG CoreDumpSize;
    ULONG CoreDumpReserved;
    ULONGLONG EarlyDebugAddress;
    ULONG EarlyDebugSize;
    ULONG EarlyDebugReserved;
    ULONGLONG PlatformNvmAddress;
    ULONG PlatformNvmSize;
    ULONG PlatformNvmReserved;
    ULONG Reserved2[16];
    ULONGLONG UmacImage[IWL_MAX_DRAM_ENTRY];
    ULONGLONG LmacImage[IWL_MAX_DRAM_ENTRY];
    ULONGLONG VirtualImage[IWL_MAX_DRAM_ENTRY];
    ULONG Reserved3[16];
} IWL_CONTEXT_INFO, *PIWL_CONTEXT_INFO;

typedef struct _IWL_RB_STATUS
{
    USHORT ClosedRbNumber;
    USHORT ClosedFrameNumber;
    USHORT FinishedRbNumber;
    USHORT FinishedFrameNumber;
    ULONG Spare;
} IWL_RB_STATUS, *PIWL_RB_STATUS;

#define IWL_TFH_NUM_TBS                         25

typedef struct _IWL_TFH_TB
{
    USHORT Length;
    ULONGLONG Address;
} IWL_TFH_TB, *PIWL_TFH_TB;

typedef struct _IWL_TFH_TFD
{
    USHORT NumberOfTbs;
    IWL_TFH_TB Tbs[IWL_TFH_NUM_TBS];
    ULONG Pad;
} IWL_TFH_TFD, *PIWL_TFH_TFD;

typedef struct _IWL_CMD_HEADER
{
    UCHAR Command;
    UCHAR Group;
    USHORT Sequence;
} IWL_CMD_HEADER, *PIWL_CMD_HEADER;

typedef struct _IWL_CMD_HEADER_WIDE
{
    UCHAR Command;
    UCHAR Group;
    USHORT Sequence;
    USHORT Length;
    UCHAR Reserved;
    UCHAR Version;
} IWL_CMD_HEADER_WIDE, *PIWL_CMD_HEADER_WIDE;

typedef struct _IWL_RX_PACKET
{
    ULONG LengthAndFlags;
    IWL_CMD_HEADER Header;
    UCHAR Data[ANYSIZE_ARRAY];
} IWL_RX_PACKET, *PIWL_RX_PACKET;

typedef struct _IWL_LMAC_ALIVE
{
    ULONG UcodeMajor;
    ULONG UcodeMinor;
    UCHAR VersionSubtype;
    UCHAR VersionType;
    UCHAR Mac;
    UCHAR Option;
    ULONG Timestamp;
    ULONG ErrorEventTable;
    ULONG LogEventTable;
    ULONG CpuRegisterPointer;
    ULONG DbgmConfigPointer;
    ULONG AliveCounterPointer;
    ULONG ScdBaseAddress;
    ULONG StPointer;
    ULONG StSize;
} IWL_LMAC_ALIVE, *PIWL_LMAC_ALIVE;

typedef struct _IWL_UMAC_ALIVE
{
    ULONG UmacMajor;
    ULONG UmacMinor;
    ULONG ErrorInfoAddress;
    ULONG DbgPrintBufferAddress;
} IWL_UMAC_ALIVE, *PIWL_UMAC_ALIVE;

typedef struct _IWL_ALIVE_NTF_V7
{
    USHORT Status;
    USHORT Flags;
    IWL_LMAC_ALIVE Lmac[2];
    IWL_UMAC_ALIVE Umac;
    ULONG SkuId[3];
    ULONGLONG ImrBaseAddress;
    ULONG ImrSize;
    ULONG ImrEnabled;
} IWL_ALIVE_NTF_V7, *PIWL_ALIVE_NTF_V7;

typedef struct _IWL_NVM_GET_INFO_RSP_HEAD
{
    ULONG GeneralFlags;
    USHORT NvmVersion;
    UCHAR BoardType;
    UCHAR HwAddressCount;
    ULONG MacSkuFlags;
    ULONG TxChains;
    ULONG RxChains;
    ULONG LarEnabled;
    ULONG ChannelCount;
} IWL_NVM_GET_INFO_RSP_HEAD, *PIWL_NVM_GET_INFO_RSP_HEAD;

#pragma pack(pop)

C_ASSERT(sizeof(IWL_UCODE_HEADER) == 88);
C_ASSERT(sizeof(IWL_UCODE_API) == 8);
C_ASSERT(sizeof(IWL_CONTEXT_INFO) == 1792);
C_ASSERT(FIELD_OFFSET(IWL_CONTEXT_INFO, FreeRbdAddress) == 24);
C_ASSERT(FIELD_OFFSET(IWL_CONTEXT_INFO, CommandQueueAddress) == 48);
C_ASSERT(FIELD_OFFSET(IWL_CONTEXT_INFO, UmacImage) == 192);
C_ASSERT(sizeof(IWL_RB_STATUS) == 12);
C_ASSERT(sizeof(IWL_TFH_TB) == 10);
C_ASSERT(sizeof(IWL_TFH_TFD) == 256);
C_ASSERT(sizeof(IWL_CMD_HEADER_WIDE) == 8);
C_ASSERT(sizeof(IWL_LMAC_ALIVE) == 48);
C_ASSERT(sizeof(IWL_UMAC_ALIVE) == 16);
C_ASSERT(sizeof(IWL_ALIVE_NTF_V7) == 144);
C_ASSERT(sizeof(IWL_NVM_GET_INFO_RSP_HEAD) == 28);

#define FH_RSCSR_FRAME_SIZE_MSK                 0x00003FFF
#define FH_RSCSR_FRAME_INVALID                  0x55550000
#define FH_RSCSR_FRAME_ALIGN                    0x40

#define SEQ_RX_FRAME                            0x8000
#define QUEUE_TO_SEQ(Queue)                     (((Queue) & 0x1F) << 8)
#define INDEX_TO_SEQ(Index)                     ((Index) & 0xFF)
#define SEQ_TO_QUEUE(Sequence)                  (((Sequence) >> 8) & 0x1F)
#define SEQ_TO_INDEX(Sequence)                  ((Sequence) & 0xFF)

#define IWL_LEGACY_GROUP                        0x0
#define IWL_LONG_GROUP                          0x1
#define IWL_SYSTEM_GROUP                        0x2
#define IWL_REGULATORY_AND_NVM_GROUP            0xC

#define IWL_UCODE_ALIVE_NTFY                    0x01
#define IWL_INIT_COMPLETE_NOTIF                 0x04
#define IWL_INIT_EXTENDED_CFG_CMD               0x03
#define IWL_NVM_ACCESS_COMPLETE                 0x00
#define IWL_NVM_GET_INFO                        0x02
#define IWL_REPLY_ERROR                         0x02

#define IWL_INIT_NVM                            0x00000002
#define IWL_ALIVE_STATUS_OK                     0xCAFE

#define IWL_DATA_PATH_GROUP                     0x5
#define IWL_PHY_OPS_GROUP                       0x4

#define IWL_SOC_CONFIGURATION_CMD               0x01
#define IWL_TEMP_REPORTING_THRESHOLDS_CMD       0x04
#define IWL_SCAN_CFG_CMD                        0x0C
#define IWL_SCAN_REQ_UMAC                       0x0D
#define IWL_SCAN_ABORT_UMAC                     0x0E
#define IWL_SCAN_COMPLETE_UMAC                  0x0F
#define IWL_POWER_TABLE_CMD                     0x77
#define IWL_TX_ANT_CONFIGURATION_CMD            0x98
#define IWL_BT_CONFIG                           0x9B
#define IWL_REPLY_RX_MPDU_CMD                   0xC1
#define IWL_BAR_FRAME_RELEASE                   0xC2
#define IWL_MCC_UPDATE_CMD                      0xC8

#define IWL_UCODE_TLV_CAPA_LAR_SUPPORT          1
#define IWL_UCODE_TLV_CAPA_UMAC_SCAN            2
#define IWL_UCODE_TLV_CAPA_DS_PARAM_SET_IE_SUPPORT 9
#define IWL_UCODE_TLV_CAPA_SOC_LATENCY_SUPPORT  37
#define IWL_UCODE_TLV_CAPA_CT_KILL_BY_FW        74
#define IWL_UCODE_TLV_CAPA_MCC_UPDATE_11AX_SUPPORT 89
#define IWL_UCODE_TLV_API_WIFI_MCC_UPDATE       9
#define IWL_UCODE_TLV_API_REDUCED_SCAN_CONFIG   56
#define IWL_UCODE_TLV_API_SCAN_EXT_CHAN_VER     58
#define IWL_UCODE_CAPA_WORDS                    8

#define IWL_FW_PHY_CFG_TX_CHAIN(Sku)            (((Sku) >> 16) & 0xF)
#define IWL_FW_PHY_CFG_RX_CHAIN(Sku)            (((Sku) >> 20) & 0xF)

#define IWL_BT_COEX_WIFI                        0x3
#define IWL_SOC_FLAGS_LTR_APPLY_DELAY_SHIFT     2
#define IWL_SOC_FLAGS_LTR_APPLY_DELAY_1820      3
#define IWL_QU_XTAL_LATENCY_MEDIUM              1820
#define IWL_MAX_DTS_TRIPS                       8
#define IWL_DEVICE_POWER_FLAGS_POWER_SAVE_ENA   0x0001

#define IWL_MCC_SOURCE_OLD_FW                   0x00
#define IWL_MCC_SOURCE_GET_CURRENT              0x10
#define IWL_NVM_NUM_CHANNELS_EXT                51
#define IWL_NVM_NUM_CHANNELS_UHB                110
#define IWL_NVM_CHANNEL_VALID                   0x0001
#define IWL_NVM_CHANNEL_ACTIVE                  0x0008
#define IWL_NVM_CHANNEL_40MHZ                   0x0200
#define IWL_NVM_CHANNEL_80MHZ                   0x0400

#define IWL_PHY_BAND_5                          0
#define IWL_PHY_BAND_24                         1

#define IWL_PROBE_OPTION_MAX                    20
#define IWL_SCAN_OFFLOAD_PROBE_REQ_SIZE         512
#define IWL_SCAN_NUM_BAND_PROBE_DATA_V_2        3
#define IWL_SCAN_SHORT_SSID_MAX_SIZE            8
#define IWL_SCAN_BSSID_MAX_SIZE                 16
#define IWL_SCAN_MAX_NUM_CHANS_V3               67
#define IWL_MAX_SCHED_SCAN_PLANS                2
#define IWL_SCAN_TWO_LMACS                      2
#define IWL_SCAN_LB_LMAC_IDX                    0
#define IWL_SCAN_HB_LMAC_IDX                    1
#define IWL_SCAN_PRIORITY_EXT_6                 6
#define IWL_SCAN_DWELL_ACTIVE                   10
#define IWL_SCAN_DWELL_PASSIVE                  110
#define IWL_SCAN_ADWELL_MAX_BUDGET_FULL_SCAN    300
#define IWL_SCAN_ADWELL_MAX_BUDGET_DIRECTED_SCAN 100
#define IWL_SCAN_ADWELL_DEFAULT_HB_N_APS        8
#define IWL_SCAN_ADWELL_DEFAULT_LB_N_APS        2
#define IWL_SCAN_ADWELL_DEFAULT_N_APS_SOCIAL    10
#define IWL_SCAN_ADWELL_N_APS_GO_FRIENDLY       10
#define IWL_SCAN_ADWELL_N_APS_SOCIAL_CHS        2
#define IWL_SCAN_CHANNEL_FLAG_ENABLE_CHAN_ORDER 0x20
#define IWL_UMAC_SCAN_GEN_FLAGS_V2_PASS_ALL     0x0002
#define IWL_UMAC_SCAN_GEN_FLAGS_V2_ADAPTIVE_DWELL 0x0080
#define IWL_UMAC_SCAN_GEN_FLAGS_V2_FORCE_PASSIVE 0x0800

#define IWL_RX_MPDU_RES_STATUS_CRC_OK           0x00000001
#define IWL_RX_MPDU_RES_STATUS_OVERRUN_OK       0x00000002
#define IWL_RX_MPDU_MFLG1_MIC_CRC_LEN(Flags)    ((((Flags) & 0xF0) >> 4) << 1)
#define IWL_RX_MPDU_MFLG2_PAD                   0x20

#pragma pack(push, 1)

typedef struct _IWL_SOC_CONFIGURATION
{
    ULONG Flags;
    ULONG Latency;
} IWL_SOC_CONFIGURATION, *PIWL_SOC_CONFIGURATION;

typedef struct _IWL_BT_COEX_CMD
{
    ULONG Mode;
    ULONG EnabledModules;
} IWL_BT_COEX_CMD, *PIWL_BT_COEX_CMD;

typedef struct _IWL_TEMP_REPORT_THS_CMD
{
    ULONG NumTemps;
    USHORT Thresholds[IWL_MAX_DTS_TRIPS];
} IWL_TEMP_REPORT_THS_CMD, *PIWL_TEMP_REPORT_THS_CMD;

typedef struct _IWL_DEVICE_POWER_CMD
{
    USHORT Flags;
    USHORT Reserved;
} IWL_DEVICE_POWER_CMD, *PIWL_DEVICE_POWER_CMD;

typedef struct _IWL_MCC_UPDATE_REQUEST
{
    USHORT Mcc;
    UCHAR SourceId;
    UCHAR Reserved;
    ULONG Key;
    UCHAR Reserved2[20];
} IWL_MCC_UPDATE_REQUEST, *PIWL_MCC_UPDATE_REQUEST;

typedef struct _IWL_MCC_UPDATE_RESP_V4
{
    ULONG Status;
    USHORT Mcc;
    USHORT Cap;
    USHORT Time;
    USHORT GeoInfo;
    UCHAR SourceId;
    UCHAR Reserved[3];
    ULONG ChannelCount;
    ULONG Channels[ANYSIZE_ARRAY];
} IWL_MCC_UPDATE_RESP_V4, *PIWL_MCC_UPDATE_RESP_V4;

typedef struct _IWL_SCAN_CONFIG
{
    UCHAR EnableCamMode;
    UCHAR EnablePromiscuousMode;
    UCHAR BroadcastStaId;
    UCHAR Reserved;
    ULONG TxChains;
    ULONG RxChains;
} IWL_SCAN_CONFIG, *PIWL_SCAN_CONFIG;

typedef struct _IWL_SSID_IE
{
    UCHAR Id;
    UCHAR Length;
    UCHAR Ssid[32];
} IWL_SSID_IE, *PIWL_SSID_IE;

typedef struct _IWL_SCAN_PROBE_SEGMENT
{
    USHORT Offset;
    USHORT Length;
} IWL_SCAN_PROBE_SEGMENT, *PIWL_SCAN_PROBE_SEGMENT;

typedef struct _IWL_SCAN_PROBE_REQ
{
    IWL_SCAN_PROBE_SEGMENT MacHeader;
    IWL_SCAN_PROBE_SEGMENT BandData[IWL_SCAN_NUM_BAND_PROBE_DATA_V_2];
    IWL_SCAN_PROBE_SEGMENT CommonData;
    UCHAR Buffer[IWL_SCAN_OFFLOAD_PROBE_REQ_SIZE];
} IWL_SCAN_PROBE_REQ, *PIWL_SCAN_PROBE_REQ;

typedef struct _IWL_SCAN_CHANNEL_CFG_UMAC
{
    ULONG Flags;
    UCHAR ChannelNumber;
    UCHAR Band;
    UCHAR IterCount;
    UCHAR IterInterval;
} IWL_SCAN_CHANNEL_CFG_UMAC, *PIWL_SCAN_CHANNEL_CFG_UMAC;

typedef struct _IWL_SCAN_GENERAL_PARAMS_V11
{
    USHORT Flags;
    UCHAR Reserved;
    UCHAR ScanStartMacId;
    UCHAR ActiveDwell[IWL_SCAN_TWO_LMACS];
    UCHAR AdwellDefault2g;
    UCHAR AdwellDefault5g;
    UCHAR AdwellDefaultSocialChannel;
    UCHAR Flags2;
    USHORT AdwellMaxBudget;
    ULONG MaxOutOfTime[IWL_SCAN_TWO_LMACS];
    ULONG SuspendTime[IWL_SCAN_TWO_LMACS];
    ULONG ScanPriority;
    UCHAR PassiveDwell[IWL_SCAN_TWO_LMACS];
    UCHAR NumberOfFragments[IWL_SCAN_TWO_LMACS];
} IWL_SCAN_GENERAL_PARAMS_V11, *PIWL_SCAN_GENERAL_PARAMS_V11;

typedef struct _IWL_SCAN_CHANNEL_PARAMS_V7
{
    UCHAR Flags;
    UCHAR Count;
    UCHAR ApsOverride[2];
    IWL_SCAN_CHANNEL_CFG_UMAC Channels[IWL_SCAN_MAX_NUM_CHANS_V3];
} IWL_SCAN_CHANNEL_PARAMS_V7, *PIWL_SCAN_CHANNEL_PARAMS_V7;

typedef struct _IWL_SCAN_UMAC_SCHEDULE
{
    USHORT Interval;
    UCHAR IterCount;
    UCHAR Reserved;
} IWL_SCAN_UMAC_SCHEDULE, *PIWL_SCAN_UMAC_SCHEDULE;

typedef struct _IWL_SCAN_PERIODIC_PARAMS_V1
{
    IWL_SCAN_UMAC_SCHEDULE Schedule[IWL_MAX_SCHED_SCAN_PLANS];
    USHORT Delay;
    USHORT Reserved;
} IWL_SCAN_PERIODIC_PARAMS_V1, *PIWL_SCAN_PERIODIC_PARAMS_V1;

typedef struct _IWL_SCAN_PROBE_PARAMS_V4
{
    IWL_SCAN_PROBE_REQ ProbeRequest;
    UCHAR ShortSsidCount;
    UCHAR BssidCount;
    USHORT Reserved;
    IWL_SSID_IE DirectScan[IWL_PROBE_OPTION_MAX];
    ULONG ShortSsid[IWL_SCAN_SHORT_SSID_MAX_SIZE];
    UCHAR Bssids[IWL_SCAN_BSSID_MAX_SIZE][6];
} IWL_SCAN_PROBE_PARAMS_V4, *PIWL_SCAN_PROBE_PARAMS_V4;

typedef struct _IWL_SCAN_REQ_UMAC_V17
{
    ULONG Uid;
    ULONG OocPriority;
    IWL_SCAN_GENERAL_PARAMS_V11 GeneralParams;
    IWL_SCAN_CHANNEL_PARAMS_V7 ChannelParams;
    IWL_SCAN_PERIODIC_PARAMS_V1 PeriodicParams;
    IWL_SCAN_PROBE_PARAMS_V4 ProbeParams;
} IWL_SCAN_REQ_UMAC_V17, *PIWL_SCAN_REQ_UMAC_V17;

typedef struct _IWL_UMAC_SCAN_ABORT
{
    ULONG Uid;
    ULONG Flags;
} IWL_UMAC_SCAN_ABORT, *PIWL_UMAC_SCAN_ABORT;

typedef struct _IWL_UMAC_SCAN_COMPLETE
{
    ULONG Uid;
    UCHAR LastSchedule;
    UCHAR LastIteration;
    UCHAR Status;
    UCHAR EbsStatus;
    ULONG TimeFromLastIteration;
    ULONG Reserved;
} IWL_UMAC_SCAN_COMPLETE, *PIWL_UMAC_SCAN_COMPLETE;

typedef struct _IWL_RX_MPDU_DESC_V1
{
    USHORT MpduLength;
    UCHAR MacFlags1;
    UCHAR MacFlags2;
    UCHAR AmsduInfo;
    USHORT PhyInfo;
    UCHAR MacPhyBand;
    ULONG Dw4;
    ULONG Status;
    ULONG ReorderData;
    ULONG PhyData2;
    ULONG PhyData3;
    ULONG RateAndFlags;
    UCHAR EnergyA;
    UCHAR EnergyB;
    UCHAR Channel;
    UCHAR MacContext;
    ULONG Gp2OnAirRise;
    ULONGLONG TsfOnAirRise;
} IWL_RX_MPDU_DESC_V1, *PIWL_RX_MPDU_DESC_V1;

#pragma pack(pop)

C_ASSERT(sizeof(IWL_SOC_CONFIGURATION) == 8);
C_ASSERT(sizeof(IWL_BT_COEX_CMD) == 8);
C_ASSERT(sizeof(IWL_TEMP_REPORT_THS_CMD) == 20);
C_ASSERT(sizeof(IWL_DEVICE_POWER_CMD) == 4);
C_ASSERT(sizeof(IWL_MCC_UPDATE_REQUEST) == 28);
C_ASSERT(FIELD_OFFSET(IWL_MCC_UPDATE_RESP_V4, Channels) == 20);
C_ASSERT(sizeof(IWL_SCAN_CONFIG) == 12);
C_ASSERT(sizeof(IWL_SSID_IE) == 34);
C_ASSERT(sizeof(IWL_SCAN_PROBE_REQ) == 532);
C_ASSERT(sizeof(IWL_SCAN_CHANNEL_CFG_UMAC) == 8);
C_ASSERT(sizeof(IWL_SCAN_GENERAL_PARAMS_V11) == 36);
C_ASSERT(sizeof(IWL_SCAN_CHANNEL_PARAMS_V7) == 540);
C_ASSERT(sizeof(IWL_SCAN_PERIODIC_PARAMS_V1) == 12);
C_ASSERT(sizeof(IWL_SCAN_PROBE_PARAMS_V4) == 1344);
C_ASSERT(sizeof(IWL_SCAN_REQ_UMAC_V17) == 1940);
C_ASSERT(sizeof(IWL_UMAC_SCAN_ABORT) == 8);
C_ASSERT(sizeof(IWL_UMAC_SCAN_COMPLETE) == 16);
C_ASSERT(sizeof(IWL_RX_MPDU_DESC_V1) == 48);
C_ASSERT(FIELD_OFFSET(IWL_RX_MPDU_DESC_V1, Status) == 12);
C_ASSERT(FIELD_OFFSET(IWL_RX_MPDU_DESC_V1, EnergyA) == 32);

#define IWL_MAC_CONF_GROUP                      0x3

#define IWL_PHY_CONTEXT_CMD                     0x08
#define IWL_ADD_STA                             0x18
#define IWL_REMOVE_STA                          0x19
#define IWL_TX_CMD                              0x1C
#define IWL_TXPATH_FLUSH                        0x1E
#define IWL_MAC_CONTEXT_CMD                     0x28
#define IWL_BINDING_CONTEXT_CMD                 0x2B
#define IWL_MAC_PM_POWER_TABLE                  0xA9
#define IWL_MCAST_FILTER_CMD                    0xD0
#define IWL_REPLY_SF_CFG_CMD                    0xD1
#define IWL_REPLY_BEACON_FILTERING_CMD          0xD2
#define IWL_SESSION_PROTECTION_CMD              0x05
#define IWL_SESSION_PROTECTION_NOTIF            0xFB
#define IWL_RLC_CONFIG_CMD                      0x08
#define IWL_TLC_MNG_CONFIG_CMD                  0x0F
#define IWL_SCD_QUEUE_CONFIG_CMD                0x17
#define IWL_SEC_KEY_CMD                         0x18
#define IWL_RX_BAID_ALLOCATION_CONFIG_CMD       0x16

#define IWL_UCODE_TLV_CAPA_BAID_ML_SUPPORT      63

#define IWL_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS    48
#define IWL_UCODE_TLV_CAPA_CDB_SUPPORT          40
#define IWL_UCODE_TLV_CAPA_SESSION_PROT_CMD     54
#define IWL_UCODE_TLV_API_SMART_FIFO_OFFLOAD    68

#define IWL_FW_CTXT_ACTION_ADD                  1
#define IWL_FW_CTXT_ACTION_MODIFY               2
#define IWL_FW_CTXT_ACTION_REMOVE               3
#define IWL_FW_CTXT_INVALID                     0xFFFFFFFF
#define IWL_FW_CMD_ID_AND_COLOR(Id, Color)      ((ULONG)(Id) | ((ULONG)(Color) << 8))
#define IWL_MAX_MACS_IN_BINDING                 3
#define IWL_LMAC_24G_INDEX                      0
#define IWL_LMAC_5G_INDEX                       1

#define IWL_PHY_VHT_CHANNEL_MODE20              0x0
#define IWL_PHY_VHT_CHANNEL_MODE40              0x1
#define IWL_PHY_VHT_CHANNEL_MODE80              0x2
#define IWL_PHY_VHT_CTRL_POS_1_BELOW            0x0
#define IWL_PHY_VHT_CTRL_POS_2_BELOW            0x1
#define IWL_PHY_VHT_CTRL_POS_1_ABOVE            0x4
#define IWL_PHY_VHT_CTRL_POS_2_ABOVE            0x5
#define IWL_PHY_RX_CHAIN_VALID_POS              1
#define IWL_PHY_RX_CHAIN_CNT_POS                10
#define IWL_PHY_RX_CHAIN_MIMO_CNT_POS           12

#define IWL_FW_MAC_TYPE_BSS_STA                 5
#define IWL_TSF_ID_A                            0
#define IWL_MAC_FILTER_ACCEPT_GRP               0x00000004
#define IWL_MAC_FILTER_IN_BEACON                0x00000040
#define IWL_MAC_FLG_SHORT_SLOT                  0x00000010
#define IWL_MAC_FLG_SHORT_PREAMBLE              0x00000020
#define IWL_MAC_PROT_FLG_TGG_PROTECT            0x00000008
#define IWL_MAC_PROT_FLG_HT_PROT                0x00800000
#define IWL_MAC_PROT_FLG_FAT_PROT               0x01000000
#define IWL_MAC_QOS_FLG_UPDATE_EDCA             0x00000001
#define IWL_MAC_QOS_FLG_TGN                     0x00000002
#define IWL_AC_NUM                              4
#define IWL_GEN2_EDCA_TX_FIFO_BK                1
#define IWL_GEN2_EDCA_TX_FIFO_BE                2
#define IWL_GEN2_EDCA_TX_FIFO_VI                3
#define IWL_GEN2_EDCA_TX_FIFO_VO                4

#define IWL_STA_LINK                            0
#define IWL_STA_MODE_MODIFY                     1
#define IWL_STA_FLG_DRAIN_FLOW                  0x00001000
#define IWL_STA_FLG_MAX_AGG_SIZE_SHIFT          19
#define IWL_STA_FLG_MAX_AGG_SIZE_MSK            0x00780000
#define IWL_STA_FLG_AGG_MPDU_DENS_SHIFT         23
#define IWL_STA_FLG_AGG_MPDU_DENS_MSK           0x03800000
#define IWL_STA_FLG_FAT_EN_40MHZ                0x04000000
#define IWL_STA_FLG_FAT_EN_80MHZ                0x08000000
#define IWL_STA_FLG_FAT_EN_MSK                  0x0C000000
#define IWL_STA_FLG_MIMO_EN_MIMO2               0x10000000
#define IWL_STA_FLG_MIMO_EN_MSK                 0x30000000
#define IWL_ADD_STA_SUCCESS                     0x1
#define IWL_ADD_STA_STATUS_MASK                 0xFF
#define IWL_ADD_STA_BAID_VALID_MASK             0x8000
#define IWL_ADD_STA_BAID_MASK                   0x7F00
#define IWL_ADD_STA_BAID_SHIFT                  8
#define IWL_STA_MODIFY_ADD_BA_TID               0x08
#define IWL_STA_MODIFY_REMOVE_BA_TID            0x10

#define IWL_RX_BAID_ACTION_ADD                  0
#define IWL_RX_BAID_ACTION_REMOVE               2
#define IWL_RX_REORDER_DATA_INVALID_BAID        0x7F
#define IWL_RX_MPDU_REORDER_NSSN_MASK           0x00000FFF
#define IWL_RX_MPDU_REORDER_SN_MASK             0x00FFF000
#define IWL_RX_MPDU_REORDER_SN_SHIFT            12
#define IWL_RX_MPDU_REORDER_BAID_MASK           0x7F000000
#define IWL_RX_MPDU_REORDER_BAID_SHIFT          24
#define IWL_RX_MPDU_REORDER_BA_OLD_SN           0x80000000
#define IWL_BAR_FRAME_RELEASE_TID_MASK          0x0000000F
#define IWL_BAR_FRAME_RELEASE_STA_MASK          0x000001F0
#define IWL_BAR_FRAME_RELEASE_STA_SHIFT         4
#define IWL_BAR_FRAME_RELEASE_NSSN_MASK         0x00000FFF
#define IWL_BAR_FRAME_RELEASE_BAID_MASK         0x3F000000
#define IWL_BAR_FRAME_RELEASE_BAID_SHIFT        24

#define IWL_SCD_QUEUE_ADD                       0
#define IWL_SCD_QUEUE_REMOVE                    1
#define IWL_MGMT_TID                            15

#define IWL_SESSION_PROTECT_CONF_ASSOC          0

#define IWL_SEC_KEY_FLAG_CIPHER_CCMP            0x02
#define IWL_SEC_KEY_FLAG_MCAST_KEY              0x40

#define IWL_TLC_MNG_MODE_NON_HT                 0
#define IWL_TLC_MNG_MODE_HT                     1
#define IWL_TLC_MNG_MODE_VHT                    2
#define IWL_TLC_MNG_CH_WIDTH_20MHZ              0
#define IWL_TLC_MNG_CH_WIDTH_40MHZ              1
#define IWL_TLC_MNG_CH_WIDTH_80MHZ              2
#define IWL_TLC_MNG_CHAIN_A_MSK                 0x1
#define IWL_TLC_MNG_CHAIN_B_MSK                 0x2
#define IWL_TLC_MNG_CFG_FLAGS_STBC_MSK          0x0001
#define IWL_TLC_MNG_CFG_FLAGS_LDPC_MSK          0x0002
#define IWL_TLC_NSS_1                           0
#define IWL_TLC_NSS_2                           1
#define IWL_TLC_NSS_MAX                         2
#define IWL_TLC_MCS_PER_BW_80                   0
#define IWL_TLC_MCS_PER_BW_NUM_V4               3

#define IWL_SF_FULL_ON                          1
#define IWL_SF_INIT_OFF                         3
#define IWL_SF_LONG_DELAY_ON                    0
#define IWL_SF_NUM_SCENARIO                     5
#define IWL_SF_NUM_TIMEOUT_TYPES                2
#define IWL_SF_TRANSIENT_STATES_NUMBER          2
#define IWL_SF_W_MARK_LEGACY                    4096
#define IWL_SF_W_MARK_MIMO2                     8192
#define IWL_SF_W_MARK_SCAN                      4096
#define IWL_SF_LONG_DELAY_AGING_TIMER           1000000

#define IWL_POWER_KEEP_ALIVE_PERIOD_SEC         25

#define IWL_TX_FLAGS_CMD_RATE                   0x00000001
#define IWL_TX_FLAGS_ENCRYPT_DIS                0x00000002
#define IWL_TX_FLAGS_HIGH_PRI                   0x00000004
#define IWL_TX_CMD_OFFLD_MH_SIZE(Words)         ((USHORT)((Words) << 8))
#define IWL_TX_CMD_OFFLD_PAD                    0x2000
#define IWL_TX_CMD_OFFLD_MH_MASK                0x1F
#define IWL_TX_STATUS_MSK                       0x00FF
#define IWL_TX_STATUS_SUCCESS                   0x01
#define IWL_TX_STATUS_DIRECT_DONE               0x02
#define IWL_TFD_QUEUE_BC_SIZE                   (IWL_TFD_QUEUE_SIZE_MAX + 64)

#define IWL_RATE_MCS_ANT_POS                    14
#define IWL_RATE_MCS_CCK_MSK                    0x000
#define IWL_RATE_MCS_LEGACY_OFDM_MSK            0x100

#define IWL_RX_MPDU_RES_STATUS_SEC_ENC_MSK      0x00000700
#define IWL_RX_MPDU_RES_STATUS_SEC_CCM_ENC      0x00000200
#define IWL_RX_MPDU_RES_STATUS_MIC_OK           0x00000040
#define IWL_RX_MPDU_RES_STATUS_DEC_DONE         0x00000800
#define IWL_RX_MPDU_MFLG2_AMSDU                 0x40
#define IWL_RX_MPDU_AMSDU_SUBFRAME_IDX_MASK     0x7F
#define IWL_RX_MPDU_AMSDU_LAST_SUBFRAME         0x80
#define IWL_RX_MPDU_RES_STATUS_DUPLICATE        0x00400000

#pragma pack(push, 1)

typedef struct _IWL_FW_CHANNEL_INFO
{
    ULONG Channel;
    UCHAR Band;
    UCHAR Width;
    UCHAR ControlPosition;
    UCHAR Reserved;
} IWL_FW_CHANNEL_INFO, *PIWL_FW_CHANNEL_INFO;

typedef struct _IWL_PHY_CONTEXT_CMD_UHB
{
    ULONG IdAndColor;
    ULONG Action;
    IWL_FW_CHANNEL_INFO Channel;
    ULONG LmacId;
    ULONG RxChainInfo;
    ULONG DspCfgFlags;
    ULONG Reserved;
} IWL_PHY_CONTEXT_CMD_UHB, *PIWL_PHY_CONTEXT_CMD_UHB;

typedef struct _IWL_RLC_CONFIG
{
    ULONG PhyId;
    ULONG RxChainInfo;
    ULONG RlcReserved;
    ULONG SadChainAMode;
    ULONG SadChainBMode;
    ULONG SadMacId;
    ULONG SadReserved;
    UCHAR Flags;
    UCHAR Reserved[3];
} IWL_RLC_CONFIG, *PIWL_RLC_CONFIG;

typedef struct _IWL_AC_QOS
{
    USHORT CwMin;
    USHORT CwMax;
    UCHAR Aifsn;
    UCHAR FifosMask;
    USHORT EdcaTxop;
} IWL_AC_QOS, *PIWL_AC_QOS;

typedef struct _IWL_MAC_DATA_STA
{
    ULONG IsAssoc;
    ULONG DtimTime;
    ULONGLONG DtimTsf;
    ULONG BeaconInterval;
    ULONG Reserved1;
    ULONG DtimInterval;
    ULONG DataPolicy;
    ULONG ListenInterval;
    ULONG AssocId;
    ULONG AssocBeaconArriveTime;
} IWL_MAC_DATA_STA, *PIWL_MAC_DATA_STA;

typedef struct _IWL_MAC_CONTEXT
{
    ULONG IdAndColor;
    ULONG Action;
    ULONG MacType;
    ULONG TsfId;
    UCHAR NodeAddress[6];
    USHORT ReservedForNodeAddress;
    UCHAR Bssid[6];
    USHORT ReservedForBssid;
    ULONG CckRates;
    ULONG OfdmRates;
    ULONG ProtectionFlags;
    ULONG CckShortPreamble;
    ULONG ShortSlot;
    ULONG FilterFlags;
    ULONG QosFlags;
    IWL_AC_QOS Ac[IWL_AC_NUM + 1];
    IWL_MAC_DATA_STA Sta;
    ULONG MacSpecificReserved;
} IWL_MAC_CONTEXT, *PIWL_MAC_CONTEXT;

typedef struct _IWL_BINDING_CMD
{
    ULONG IdAndColor;
    ULONG Action;
    ULONG Macs[IWL_MAX_MACS_IN_BINDING];
    ULONG Phy;
    ULONG LmacId;
} IWL_BINDING_CMD, *PIWL_BINDING_CMD;

typedef struct _IWL_ADD_STA_CMD
{
    UCHAR AddModify;
    UCHAR AwakeAcs;
    USHORT TidDisableTx;
    ULONG MacIdAndColor;
    UCHAR Address[6];
    USHORT Reserved2;
    UCHAR StaId;
    UCHAR ModifyMask;
    USHORT Reserved3;
    ULONG StationFlags;
    ULONG StationFlagsMask;
    UCHAR AddImmediateBaTid;
    UCHAR RemoveImmediateBaTid;
    USHORT AddImmediateBaSsn;
    USHORT SleepTxCount;
    UCHAR SleepStateFlags;
    UCHAR StationType;
    USHORT AssocId;
    USHORT BeamformFlags;
    ULONG TfdQueueMask;
    USHORT RxBaWindow;
    UCHAR SpLength;
    UCHAR UapsdAcs;
} IWL_ADD_STA_CMD, *PIWL_ADD_STA_CMD;

typedef struct _IWL_REMOVE_STA_CMD
{
    UCHAR StaId;
    UCHAR Reserved[3];
} IWL_REMOVE_STA_CMD, *PIWL_REMOVE_STA_CMD;

typedef struct _IWL_RX_BAID_CFG_CMD
{
    ULONG Action;
    union
    {
        struct
        {
            ULONG StaIdMask;
            UCHAR Tid;
            UCHAR Reserved[3];
            USHORT Ssn;
            USHORT WinSize;
        } Alloc;
        struct
        {
            ULONG Baid;
        } RemoveV1;
        struct
        {
            ULONG StaIdMask;
            ULONG Tid;
        } Remove;
    } u;
} IWL_RX_BAID_CFG_CMD, *PIWL_RX_BAID_CFG_CMD;

typedef struct _IWL_BAR_FRAME_RELEASE_NOTIF
{
    ULONG StaTid;
    ULONG BaInfo;
} IWL_BAR_FRAME_RELEASE_NOTIF, *PIWL_BAR_FRAME_RELEASE_NOTIF;

typedef struct _IWL_SCD_QUEUE_CFG_ADD
{
    ULONG StaMask;
    UCHAR Tid;
    UCHAR Reserved[3];
    ULONG Flags;
    ULONG CbSize;
    ULONGLONG ByteCountDramAddress;
    ULONGLONG TfdQueueDramAddress;
} IWL_SCD_QUEUE_CFG_ADD, *PIWL_SCD_QUEUE_CFG_ADD;

typedef struct _IWL_SCD_QUEUE_CFG_REMOVE
{
    ULONG StaMask;
    ULONG Tid;
} IWL_SCD_QUEUE_CFG_REMOVE, *PIWL_SCD_QUEUE_CFG_REMOVE;

typedef struct _IWL_SCD_QUEUE_CFG_CMD
{
    ULONG Operation;
    union
    {
        IWL_SCD_QUEUE_CFG_ADD Add;
        IWL_SCD_QUEUE_CFG_REMOVE Remove;
    } u;
} IWL_SCD_QUEUE_CFG_CMD, *PIWL_SCD_QUEUE_CFG_CMD;

typedef struct _IWL_TX_QUEUE_CFG_RSP
{
    USHORT QueueNumber;
    USHORT Flags;
    USHORT WritePointer;
    USHORT Reserved;
} IWL_TX_QUEUE_CFG_RSP, *PIWL_TX_QUEUE_CFG_RSP;

typedef struct _IWL_SESSION_PROT_CMD
{
    ULONG IdAndColor;
    ULONG Action;
    ULONG ConfId;
    ULONG DurationTu;
    ULONG RepetitionCount;
    ULONG Interval;
} IWL_SESSION_PROT_CMD, *PIWL_SESSION_PROT_CMD;

typedef struct _IWL_SESSION_PROT_NOTIF
{
    ULONG MacId;
    ULONG Status;
    ULONG Start;
    ULONG ConfId;
} IWL_SESSION_PROT_NOTIF, *PIWL_SESSION_PROT_NOTIF;

typedef struct _IWL_SEC_KEY_ADD
{
    ULONG StaMask;
    ULONG KeyId;
    ULONG KeyFlags;
    UCHAR Key[32];
    UCHAR TkipMicRxKey[8];
    UCHAR TkipMicTxKey[8];
    ULONGLONG RxSeq;
    ULONGLONG TxSeq;
} IWL_SEC_KEY_ADD, *PIWL_SEC_KEY_ADD;

typedef struct _IWL_SEC_KEY_REMOVE
{
    ULONG StaMask;
    ULONG KeyId;
    ULONG KeyFlags;
} IWL_SEC_KEY_REMOVE, *PIWL_SEC_KEY_REMOVE;

typedef struct _IWL_SEC_KEY
{
    ULONG Action;
    union
    {
        IWL_SEC_KEY_ADD Add;
        IWL_SEC_KEY_REMOVE Remove;
    } u;
} IWL_SEC_KEY, *PIWL_SEC_KEY;

typedef struct _IWL_TLC_CONFIG_CMD_V4
{
    UCHAR StaId;
    UCHAR Reserved1[3];
    UCHAR MaxChannelWidth;
    UCHAR Mode;
    UCHAR Chains;
    UCHAR SgiChannelWidthSupport;
    USHORT Flags;
    USHORT NonHtRates;
    USHORT HtRates[IWL_TLC_NSS_MAX][IWL_TLC_MCS_PER_BW_NUM_V4];
    USHORT MaxMpduLength;
    USHORT MaxTxOp;
} IWL_TLC_CONFIG_CMD_V4, *PIWL_TLC_CONFIG_CMD_V4;

typedef struct _IWL_MCAST_FILTER
{
    UCHAR FilterOwn;
    UCHAR PortId;
    UCHAR Count;
    UCHAR PassAll;
    UCHAR Bssid[6];
    UCHAR Reserved[2];
} IWL_MCAST_FILTER, *PIWL_MCAST_FILTER;

typedef struct _IWL_SF_CFG_CMD
{
    ULONG State;
    ULONG Watermark[IWL_SF_TRANSIENT_STATES_NUMBER];
    ULONG LongDelayTimeouts[IWL_SF_NUM_SCENARIO][IWL_SF_NUM_TIMEOUT_TYPES];
    ULONG FullOnTimeouts[IWL_SF_NUM_SCENARIO][IWL_SF_NUM_TIMEOUT_TYPES];
} IWL_SF_CFG_CMD, *PIWL_SF_CFG_CMD;

typedef struct _IWL_BEACON_FILTER_CMD
{
    ULONG EnergyDelta;
    ULONG RoamingEnergyDelta;
    ULONG RoamingState;
    ULONG TempThreshold;
    ULONG TempFastFilter;
    ULONG TempSlowFilter;
    ULONG EnableBeaconFilter;
    ULONG DebugFlag;
    ULONG EscapeTimer;
    ULONG BaEscapeTimer;
    ULONG EnableBeaconAbort;
    ULONG ThresholdAbsoluteLow[2];
    ULONG ThresholdAbsoluteHigh[2];
} IWL_BEACON_FILTER_CMD, *PIWL_BEACON_FILTER_CMD;

typedef struct _IWL_MAC_POWER_CMD
{
    ULONG IdAndColor;
    USHORT Flags;
    USHORT KeepAliveSeconds;
    ULONG RxDataTimeout;
    ULONG TxDataTimeout;
    ULONG RxDataTimeoutUapsd;
    ULONG TxDataTimeoutUapsd;
    UCHAR LprxRssiThreshold;
    UCHAR SkipDtimPeriods;
    USHORT SnoozeInterval;
    USHORT SnoozeWindow;
    UCHAR SnoozeStep;
    UCHAR QndpTid;
    UCHAR UapsdAcFlags;
    UCHAR UapsdMaxSp;
    UCHAR HeavyTxThldPackets;
    UCHAR HeavyRxThldPackets;
    UCHAR HeavyTxThldPercentage;
    UCHAR HeavyRxThldPercentage;
    UCHAR LimitedPsThreshold;
    UCHAR Reserved;
} IWL_MAC_POWER_CMD, *PIWL_MAC_POWER_CMD;

typedef struct _IWL_TX_PATH_FLUSH_CMD
{
    ULONG StaId;
    USHORT TidMask;
    USHORT Reserved;
} IWL_TX_PATH_FLUSH_CMD, *PIWL_TX_PATH_FLUSH_CMD;

typedef struct _IWL_TX_CMD_GEN2
{
    USHORT Length;
    USHORT OffloadAssist;
    ULONG Flags;
    ULONG DramPnLow;
    USHORT DramPnHigh;
    USHORT DramAuxInfo;
    ULONG RateAndFlags;
} IWL_TX_CMD_GEN2, *PIWL_TX_CMD_GEN2;

typedef struct _IWL_TX_RESP
{
    UCHAR FrameCount;
    UCHAR BtKillCount;
    UCHAR FailureRts;
    UCHAR FailureFrame;
    ULONG InitialRate;
    USHORT WirelessMediaTime;
    UCHAR PaStatus;
    UCHAR PaIntegResA[3];
    UCHAR PaIntegResB[3];
    UCHAR PaIntegResC[3];
    USHORT MeasurementReqId;
    UCHAR ReducedTpc;
    UCHAR Reserved;
    ULONG TfdInfo;
    USHORT SequenceControl;
    USHORT ByteCount;
    UCHAR TlcInfo;
    UCHAR RaTid;
    USHORT FrameControl;
    USHORT TxQueue;
    USHORT Reserved2;
    USHORT Status;
    USHORT Sequence;
} IWL_TX_RESP, *PIWL_TX_RESP;

#pragma pack(pop)

C_ASSERT(sizeof(IWL_FW_CHANNEL_INFO) == 8);
C_ASSERT(sizeof(IWL_PHY_CONTEXT_CMD_UHB) == 32);
C_ASSERT(sizeof(IWL_RLC_CONFIG) == 32);
C_ASSERT(sizeof(IWL_AC_QOS) == 8);
C_ASSERT(sizeof(IWL_MAC_DATA_STA) == 44);
C_ASSERT(FIELD_OFFSET(IWL_MAC_CONTEXT, Ac) == 60);
C_ASSERT(FIELD_OFFSET(IWL_MAC_CONTEXT, Sta) == 100);
C_ASSERT(sizeof(IWL_MAC_CONTEXT) == 148);
C_ASSERT(sizeof(IWL_BINDING_CMD) == 28);
C_ASSERT(sizeof(IWL_ADD_STA_CMD) == 48);
C_ASSERT(FIELD_OFFSET(IWL_ADD_STA_CMD, StationFlags) == 20);
C_ASSERT(FIELD_OFFSET(IWL_ADD_STA_CMD, StationType) == 35);
C_ASSERT(sizeof(IWL_REMOVE_STA_CMD) == 4);
C_ASSERT(sizeof(IWL_RX_BAID_CFG_CMD) == 16);
C_ASSERT(FIELD_OFFSET(IWL_RX_BAID_CFG_CMD, u.Alloc.Ssn) == 12);
C_ASSERT(sizeof(IWL_BAR_FRAME_RELEASE_NOTIF) == 8);
C_ASSERT(sizeof(IWL_SCD_QUEUE_CFG_CMD) == 36);
C_ASSERT(sizeof(IWL_TX_QUEUE_CFG_RSP) == 8);
C_ASSERT(sizeof(IWL_SESSION_PROT_CMD) == 24);
C_ASSERT(sizeof(IWL_SESSION_PROT_NOTIF) == 16);
C_ASSERT(sizeof(IWL_SEC_KEY) == 80);
C_ASSERT(sizeof(IWL_TLC_CONFIG_CMD_V4) == 28);
C_ASSERT(sizeof(IWL_MCAST_FILTER) == 12);
C_ASSERT(sizeof(IWL_SF_CFG_CMD) == 92);
C_ASSERT(sizeof(IWL_BEACON_FILTER_CMD) == 60);
C_ASSERT(sizeof(IWL_MAC_POWER_CMD) == 40);
C_ASSERT(sizeof(IWL_TX_PATH_FLUSH_CMD) == 8);
C_ASSERT(sizeof(IWL_TX_CMD_GEN2) == 20);
C_ASSERT(FIELD_OFFSET(IWL_TX_RESP, TxQueue) == 36);
C_ASSERT(sizeof(IWL_TX_RESP) == 44);
