/*
 * PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
 * LICENSE:     ISC (https://spdx.org/licenses/ISC)
 * PURPOSE:     Hardware tables and calibration state, derived from OpenBSD athnvar.h
 * COPYRIGHT:   Copyright (c) 2009 Damien Bergamini <damien.bergamini@free.fr>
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

#include <stdint.h>

#ifndef __packed
#define __packed __attribute__((packed))
#endif

#define nitems(x)                       (sizeof(x) / sizeof((x)[0]))

#include "athnreg.h"
#include "ar5008reg.h"
#include "ar5416reg.h"

#define ATHN_RXBUFSZ                    3872
#define ATHN_TXBUFSZ                    4096
#define ATHN_NRXBUFS                    64
#define ATHN_NTXBUFS                    64

#define ATHN_RIDX_CCK1                  0
#define ATHN_RIDX_CCK2                  1
#define ATHN_RIDX_CCK11                 3
#define ATHN_RIDX_OFDM6                 4
#define ATHN_RIDX_OFDM12                6
#define ATHN_RIDX_OFDM24                8
#define ATHN_RIDX_OFDM36                9
#define ATHN_RIDX_OFDM54                11
#define ATHN_RIDX_LEGACY_COUNT          12

typedef struct _ATHN_RATE
{
    USHORT Rate;
    UCHAR HwRate;
    UCHAR ResponseIndex;
    BOOLEAN Ofdm;
} ATHN_RATE;

static const ATHN_RATE AthnRates[ATHN_RIDX_LEGACY_COUNT] =
{
    {   2, 0x1b, 0, FALSE },
    {   4, 0x1a, 1, FALSE },
    {  11, 0x19, 1, FALSE },
    {  22, 0x18, 1, FALSE },
    {  12, 0x0b, 4, TRUE },
    {  18, 0x0f, 4, TRUE },
    {  24, 0x0a, 6, TRUE },
    {  36, 0x0e, 6, TRUE },
    {  48, 0x09, 8, TRUE },
    {  72, 0x0d, 8, TRUE },
    {  96, 0x08, 8, TRUE },
    { 108, 0x0c, 8, TRUE },
};

struct athn_pier
{
    uint8_t fbin;
    const uint8_t* pwr[AR_PD_GAINS_IN_MASK];
    const uint8_t* vpd[AR_PD_GAINS_IN_MASK];
};

struct athn_ini
{
    int nregs;
    const uint16_t* regs;
    const uint32_t* vals_5g20;
    const uint32_t* vals_5g40;
    const uint32_t* vals_2g40;
    const uint32_t* vals_2g20;
    int ncmregs;
    const uint16_t* cmregs;
    const uint32_t* cmvals;
    int nfastregs;
    const uint16_t* fastregs;
    const uint32_t* fastvals_5g20;
    const uint32_t* fastvals_5g40;
};

struct athn_gain
{
    int nregs;
    const uint16_t* regs;
    const uint32_t* vals_5g;
    const uint32_t* vals_2g;
};

struct athn_serdes
{
    int nvals;
    const uint32_t* regs;
    const uint32_t* vals;
};

#define ATHN_QID_AC_BE                  0
#define ATHN_QID_PSPOLL                 1
#define ATHN_QID_AC_BK                  2
#define ATHN_QID_AC_VI                  3
#define ATHN_QID_AC_VO                  4
#define ATHN_QID_UAPSD                  5
#define ATHN_QID_CAB                    6
#define ATHN_QID_BEACON                 7
#define ATHN_QID_COUNT                  8

#define ATHN_POWER_OFDM6                0
#define ATHN_POWER_OFDM9                1
#define ATHN_POWER_OFDM12               2
#define ATHN_POWER_OFDM18               3
#define ATHN_POWER_OFDM24               4
#define ATHN_POWER_OFDM36               5
#define ATHN_POWER_OFDM48               6
#define ATHN_POWER_OFDM54               7
#define ATHN_POWER_CCK1_LP              8
#define ATHN_POWER_CCK2_LP              9
#define ATHN_POWER_CCK2_SP              10
#define ATHN_POWER_CCK55_LP             11
#define ATHN_POWER_CCK55_SP             12
#define ATHN_POWER_CCK11_LP             13
#define ATHN_POWER_CCK11_SP             14
#define ATHN_POWER_XR                   15
#define ATHN_POWER_HT20(mcs)            (16 + (mcs))
#define ATHN_POWER_HT40(mcs)            (40 + (mcs))
#define ATHN_POWER_CCK_DUP              64
#define ATHN_POWER_OFDM_DUP             65
#define ATHN_POWER_CCK_EXT              66
#define ATHN_POWER_OFDM_EXT             67
#define ATHN_POWER_COUNT                68

#define ATHN_FLAG_PCIE                  (1 << 0)
#define ATHN_FLAG_OLPC                  (1 << 2)
#define ATHN_FLAG_FAST_PLL_CLOCK        (1 << 4)
#define ATHN_FLAG_RFSILENT              (1 << 5)
#define ATHN_FLAG_RFSILENT_REVERSED     (1 << 6)
#define ATHN_FLAG_11A                   (1 << 9)
#define ATHN_FLAG_11G                   (1 << 10)
#define ATHN_FLAG_11N                   (1 << 11)
#define ATHN_FLAG_AN_TOP2_FIXUP         (1 << 12)

#define ATHN_CAL_IQ                     (1 << 0)
#define ATHN_CAL_ADC_GAIN               (1 << 1)
#define ATHN_CAL_ADC_DC                 (1 << 2)

#define ATHN_NF_CAL_HIST_MAX            5

struct athn_iq_cal
{
    uint32_t pwr_meas_i;
    uint32_t pwr_meas_q;
    int32_t iq_corr_meas;
};

struct athn_adc_cal
{
    uint32_t pwr_meas_odd_i;
    uint32_t pwr_meas_even_i;
    uint32_t pwr_meas_odd_q;
    uint32_t pwr_meas_even_q;
};

struct athn_calib
{
    int nsamples;
    struct athn_iq_cal iq[AR_MAX_CHAINS];
    struct athn_adc_cal adc_gain[AR_MAX_CHAINS];
    struct athn_adc_cal adc_dc_offset[AR_MAX_CHAINS];
};

#define LE_READ_4(p)    ((ULONG)(p)[0] | (ULONG)(p)[1] << 8 | (ULONG)(p)[2] << 16 | (ULONG)(p)[3] << 24)
#define LE_READ_2(p)    ((ULONG)(p)[0] | (ULONG)(p)[1] << 8)
