/*
 * PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
 * LICENSE:     ISC (https://spdx.org/licenses/ISC)
 * PURPOSE:     AR5416 ROM layout shared with the AR9280, derived from OpenBSD ar5416reg.h
 * COPYRIGHT:   Copyright (c) 2009 Damien Bergamini <damien.bergamini@free.fr>
 *              Copyright (c) 2008-2009 Atheros Communications Inc.
 *              Copyright 2026 LiberNT
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#pragma once

#define AR5416_MAX_CHAINS       3

#define AR5416_PHY_CCA_MIN_GOOD_VAL_2GHZ        (-100)
#define AR5416_PHY_CCA_MIN_GOOD_VAL_5GHZ        (-110)
#define AR5416_PHY_CCA_MAX_GOOD_VAL_2GHZ        (-80)
#define AR5416_PHY_CCA_MAX_GOOD_VAL_5GHZ        (-90)

/*
 * ROM layout used by AR5416, AR9160 and AR9280.
 */
#define AR5416_EEP_START_LOC            256
#define AR5416_NUM_5G_CAL_PIERS         8
#define AR5416_NUM_2G_CAL_PIERS         4
#define AR5416_NUM_5G_20_TARGET_POWERS  8
#define AR5416_NUM_5G_40_TARGET_POWERS  8
#define AR5416_NUM_2G_CCK_TARGET_POWERS 3
#define AR5416_NUM_2G_20_TARGET_POWERS  4
#define AR5416_NUM_2G_40_TARGET_POWERS  4
#define AR5416_NUM_CTLS                 24
#define AR5416_NUM_BAND_EDGES           8
#define AR5416_NUM_PD_GAINS             4
#define AR5416_PD_GAINS_IN_MASK         4
#define AR5416_PD_GAIN_ICEPTS           5

struct ar5416_base_eep_header {
        uint16_t        length;
        uint16_t        checksum;
        uint16_t        version;
        uint8_t         opCapFlags;
        uint8_t         eepMisc;
        uint16_t        regDmn[2];
        uint8_t         macAddr[6];
        uint8_t         rxMask;
        uint8_t         txMask;
        uint16_t        rfSilent;
        uint16_t        blueToothOptions;
        uint16_t        deviceCap;
        uint32_t        binBuildNumber;
        uint8_t         deviceType;
        /* End of common header. */
        uint8_t         pwdclkind;
        uint8_t         fastClk5g;
        uint8_t         divChain;
        uint8_t         rxGainType;
#define AR5416_EEP_RXGAIN_23DB_BACKOFF  0
#define AR5416_EEP_RXGAIN_13DB_BACKOFF  1
#define AR5416_EEP_RXGAIN_ORIG          2

        uint8_t         dacHiPwrMode_5G;
        uint8_t         openLoopPwrCntl;
        uint8_t         dacLpMode;
        uint8_t         txGainType;
        uint8_t         rcChainMask;
        uint8_t         desiredScaleCCK;
        uint8_t         pwrTableOffset;
        uint8_t         frac_n_5g;
        uint8_t         futureBase[21];
} __packed;

struct ar5416_modal_eep_header {
        uint32_t        antCtrlChain[AR5416_MAX_CHAINS];
        uint32_t        antCtrlCommon;
        uint8_t         antennaGainCh[AR5416_MAX_CHAINS];
        uint8_t         switchSettling;
        uint8_t         txRxAttenCh[AR5416_MAX_CHAINS];
        uint8_t         rxTxMarginCh[AR5416_MAX_CHAINS];
        uint8_t         adcDesiredSize;
        uint8_t         pgaDesiredSize;
        uint8_t         xlnaGainCh[AR5416_MAX_CHAINS];
        uint8_t         txEndToXpaOff;
        uint8_t         txEndToRxOn;
        uint8_t         txFrameToXpaOn;
        uint8_t         thresh62;
        uint8_t         noiseFloorThreshCh[AR5416_MAX_CHAINS];
        uint8_t         xpdGain;
        uint8_t         xpd;
        uint8_t         iqCalICh[AR5416_MAX_CHAINS];
        uint8_t         iqCalQCh[AR5416_MAX_CHAINS];
        uint8_t         pdGainOverlap;
        uint8_t         ob;
        uint8_t         db;
        uint8_t         xpaBiasLvl;
        uint8_t         pwrDecreaseFor2Chain;
        uint8_t         pwrDecreaseFor3Chain;
        uint8_t         txFrameToDataStart;
        uint8_t         txFrameToPaOn;
        uint8_t         ht40PowerIncForPdadc;
        uint8_t         bswAtten[AR5416_MAX_CHAINS];
        uint8_t         bswMargin[AR5416_MAX_CHAINS];
        uint8_t         swSettleHt40;
        uint8_t         xatten2Db[AR5416_MAX_CHAINS];
        uint8_t         xatten2Margin[AR5416_MAX_CHAINS];
        uint8_t         ob_ch1;
        uint8_t         db_ch1;
        uint8_t         flagBits;
#define AR5416_EEP_FLAG_USEANT1         0x01
#define AR5416_EEP_FLAG_FORCEXPAON      0x02
#define AR5416_EEP_FLAG_LOCALBIAS       0x04
#define AR5416_EEP_FLAG_FEMBANDSELECT   0x08
#define AR5416_EEP_FLAG_XLNABUFIN       0x10
#define AR5416_EEP_FLAG_XLNAISEL_M      0x60
#define AR5416_EEP_FLAG_XLNAISEL_S      5
#define AR5416_EEP_FLAG_XLNABUFMODE     0x80

        uint8_t         miscBits;
#define AR5416_EEP_MISC_TX_DAC_SCALE_CCK_M      0x03
#define AR5416_EEP_MISC_TX_DAC_SCALE_CCK_S      0
#define AR5416_EEP_MISC_TX_CLIP_M               0xfc
#define AR5416_EEP_MISC_TX_CLIP_S               2

        uint16_t        xpaBiasLvlFreq[3];
        uint8_t         futureModal[6];
        struct          ar_spur_chan spurChans[AR_EEPROM_MODAL_SPURS];
} __packed;

struct ar5416_cal_data_per_freq {
        uint8_t pwrPdg[AR5416_NUM_PD_GAINS][AR5416_PD_GAIN_ICEPTS];
        uint8_t vpdPdg[AR5416_NUM_PD_GAINS][AR5416_PD_GAIN_ICEPTS];
} __packed;

struct ar5416_cal_ctl_data {
        struct ar_cal_ctl_edges
            ctlEdges[AR5416_MAX_CHAINS][AR5416_NUM_BAND_EDGES];
} __packed;

struct ar5416_eeprom {
        struct  ar5416_base_eep_header baseEepHeader;
        uint8_t custData[64];
        struct  ar5416_modal_eep_header modalHeader[2];
        uint8_t calFreqPier5G[AR5416_NUM_5G_CAL_PIERS];
        uint8_t calFreqPier2G[AR5416_NUM_2G_CAL_PIERS];
        struct  ar5416_cal_data_per_freq
            calPierData5G[AR5416_MAX_CHAINS][AR5416_NUM_5G_CAL_PIERS];
        struct  ar5416_cal_data_per_freq
            calPierData2G[AR5416_MAX_CHAINS][AR5416_NUM_2G_CAL_PIERS];
        struct  ar_cal_target_power_leg
            calTargetPower5G[AR5416_NUM_5G_20_TARGET_POWERS];
        struct  ar_cal_target_power_ht
            calTargetPower5GHT20[AR5416_NUM_5G_20_TARGET_POWERS];
        struct  ar_cal_target_power_ht
            calTargetPower5GHT40[AR5416_NUM_5G_40_TARGET_POWERS];
        struct  ar_cal_target_power_leg
            calTargetPowerCck[AR5416_NUM_2G_CCK_TARGET_POWERS];
        struct  ar_cal_target_power_leg
            calTargetPower2G[AR5416_NUM_2G_20_TARGET_POWERS];
        struct  ar_cal_target_power_ht
            calTargetPower2GHT20[AR5416_NUM_2G_20_TARGET_POWERS];
        struct  ar_cal_target_power_ht
            calTargetPower2GHT40[AR5416_NUM_2G_40_TARGET_POWERS];
        uint8_t ctlIndex[AR5416_NUM_CTLS];
        struct  ar5416_cal_ctl_data ctlData[AR5416_NUM_CTLS];
        uint8_t padding;
} __packed;
