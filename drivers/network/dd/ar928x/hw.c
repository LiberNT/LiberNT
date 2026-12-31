/*
 * PROJECT:     LiberNT Atheros AR928X PCIe Native 802.11 Miniport
 * LICENSE:     ISC (https://spdx.org/licenses/ISC)
 * PURPOSE:     AR9280 MAC, baseband and radio programming, derived from OpenBSD athn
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

#include "ar928x.h"
#include "ar9280reg.h"

#define NDEBUG
#include <debug.h>

#define DELAY(us)                       KeStallExecutionProcessor(us)
#define ATHN_GPIO_PINS                  10
#define ATHN_DUR_TU                     1024
#define ATHN_DUR_DS_SIFS                10
#define ATHN_DUR_DS_SLOT                20
#define ATHN_DUR_DS_SHSLOT              9
#define ATHN_FC1_RETRY                  0x08
#define ATHN_FC1_PWR_MGT                0x10
#define ATHN_FC1_MORE_DATA              0x20
#define ATHN_CALIB_NF_100NS             (240ULL * 10000000ULL)
#define ATHN_CALIB_PERIOD_100NS         (30ULL * 10000000ULL)

typedef struct _ATHN_CHANNEL
{
    ULONG Frequency;
    BOOLEAN Is2Ghz;
} ATHN_CHANNEL, *PATHN_CHANNEL;

typedef const ATHN_CHANNEL* PCATHN_CHANNEL;

static
int
AthnAbs(
    _In_ int Value)
{
    return Value < 0 ? -Value : Value;
}

static
VOID
AthnAssertHardwareOwned(
    _In_ PATHN_ADAPTER sc)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(sc->HardwareOwner == KeGetCurrentThread());
}

static
VOID
AthnAcquireHardware(
    _In_ PATHN_ADAPTER sc)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(sc->HardwareOwner != KeGetCurrentThread());
    KeWaitForSingleObject(&sc->HardwareLock, Executive, KernelMode, FALSE, NULL);
    ASSERT(sc->HardwareOwner == NULL);
    sc->HardwareOwner = KeGetCurrentThread();
}

static
VOID
AthnReleaseHardware(
    _In_ PATHN_ADAPTER sc)
{
    AthnAssertHardwareOwned(sc);
    sc->HardwareOwner = NULL;
    KeReleaseMutex(&sc->HardwareLock, FALSE);
}

static
VOID
AthnChannelFromNumber(
    _In_ ULONG Number,
    _Out_ PATHN_CHANNEL c)
{
    ASSERT(Number != 0);
    c->Is2Ghz = Number <= 14;
    if (Number == 14)
        c->Frequency = 2484;
    else if (Number < 14)
        c->Frequency = 2407 + 5 * Number;
    else
        c->Frequency = 5000 + 5 * Number;
}

static
int
AthnInterpolate(
    _In_ int x,
    _In_ int x1,
    _In_ int y1,
    _In_ int x2,
    _In_ int y2)
{
    if (x1 == x2)
        return y1;

    return y1 + ((x - x1) * (y2 - y1)) / (x2 - x1);
}

static
uint8_t
AthnChannelToFbin(
    _In_ PCATHN_CHANNEL c)
{
    if (c->Is2Ghz)
        return (uint8_t)(c->Frequency - 2300);

    return (uint8_t)((c->Frequency - 4800) / 5);
}

static
VOID
AthnGetPierInterval(
    _In_ uint8_t fbin,
    _In_reads_(npiers) const uint8_t* pierfreq,
    _In_ int npiers,
    _Out_ int* lo,
    _Out_ int* hi)
{
    int i;

    ASSERT(npiers > 0);

    for (i = 0; i < npiers; i++)
    {
        if (pierfreq[i] == AR_BCHAN_UNUSED || pierfreq[i] > fbin)
            break;
    }
    *hi = i;
    *lo = *hi - 1;
    if (*lo == -1)
        *lo = *hi;
    else if (*hi == npiers || pierfreq[*hi] == AR_BCHAN_UNUSED)
        *hi = *lo;

    ASSERT(*lo >= 0 && *lo < npiers);
    ASSERT(*hi >= 0 && *hi < npiers);
}

static
NTSTATUS
AthnReadEepromWord(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG Address,
    _Out_ uint16_t* Value)
{
    ULONG reg;
    int ntries;

    (VOID)AR_READ(sc, AR_EEPROM_OFFSET(Address));
    for (ntries = 0; ntries < 1000; ntries++)
    {
        reg = AR_READ(sc, AR_EEPROM_STATUS_DATA);
        if (!(reg & (AR_EEPROM_STATUS_DATA_BUSY | AR_EEPROM_STATUS_DATA_PROT_ACCESS)))
        {
            *Value = (uint16_t)MS(reg, AR_EEPROM_STATUS_DATA_VAL);
            return STATUS_SUCCESS;
        }
        DELAY(10);
    }

    *Value = 0xffff;
    return STATUS_IO_TIMEOUT;
}

static
NTSTATUS
AthnReadRom(
    _In_ PATHN_ADAPTER sc)
{
    uint16_t Magic, Sum, *Word;
    ULONG Address, End;
    NTSTATUS Status;

    C_ASSERT(sizeof(sc->Eeprom) % sizeof(uint16_t) == 0);

    Status = AthnReadEepromWord(sc, AR_EEPROM_MAGIC_OFFSET, &Magic);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Magic != AR_EEPROM_MAGIC)
    {
        DPRINT1("AR928X: unsupported ROM magic 0x%04x\n", Magic);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Sum = 0;
    Word = (uint16_t*)&sc->Eeprom;
    End = AR5416_EEP_START_LOC + sizeof(sc->Eeprom) / sizeof(uint16_t);
    for (Address = AR5416_EEP_START_LOC; Address < End; Address++, Word++)
    {
        Status = AthnReadEepromWord(sc, Address, Word);
        if (!NT_SUCCESS(Status))
            return Status;
        Sum ^= *Word;
    }

    if (Sum != 0xffff)
    {
        DPRINT1("AR928X: bad ROM checksum 0x%04x\n", Sum);
        return STATUS_DEVICE_DATA_ERROR;
    }

    return STATUS_SUCCESS;
}

static
VOID
AthnGetChipId(
    _In_ PATHN_ADAPTER sc)
{
    ULONG reg = AR_READ(sc, AR_SREV);

    if (MS(reg, AR_SREV_ID) == 0xff)
    {
        sc->MacVersion = MS(reg, AR_SREV_VERSION2);
        sc->MacRevision = MS(reg, AR_SREV_REVISION2);
        if (!(reg & AR_SREV_TYPE2_HOST_MODE))
            sc->Flags |= ATHN_FLAG_PCIE;
    }
    else
    {
        sc->MacVersion = MS(reg, AR_SREV_VERSION);
        sc->MacRevision = MS(reg, AR_SREV_REVISION);
        if (sc->MacVersion == AR_SREV_VERSION_5416_PCIE)
            sc->Flags |= ATHN_FLAG_PCIE;
    }
}

static
NTSTATUS
AthnReset(
    _In_ PATHN_ADAPTER sc,
    _In_ BOOLEAN Cold)
{
    int ntries;

    AR_WRITE(sc, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN | AR_RTC_FORCE_WAKE_ON_INT);

    if (AR_READ(sc, AR_INTR_SYNC_CAUSE) & (AR_INTR_SYNC_LOCAL_TIMEOUT | AR_INTR_SYNC_RADM_CPL_TIMEOUT))
    {
        AR_WRITE(sc, AR_INTR_SYNC_ENABLE, 0);
        AR_WRITE(sc, AR_RC, AR_RC_HOSTIF | AR_RC_AHB);
    }
    else
    {
        AR_WRITE(sc, AR_RC, AR_RC_AHB);
    }

    AR_WRITE(sc, AR_RTC_RC, AR_RTC_RC_MAC_WARM | (Cold ? AR_RTC_RC_MAC_COLD : 0));
    AR_WRITE_BARRIER(sc);
    DELAY(50);
    AR_WRITE(sc, AR_RTC_RC, 0);
    for (ntries = 0; ntries < 1000; ntries++)
    {
        if (!(AR_READ(sc, AR_RTC_RC) & (AR_RTC_RC_MAC_WARM | AR_RTC_RC_MAC_COLD)))
            break;
        DELAY(10);
    }
    if (ntries == 1000)
    {
        DPRINT1("AR928X: RTC stuck in MAC reset\n");
        return STATUS_IO_TIMEOUT;
    }

    AR_WRITE(sc, AR_RC, 0);
    AR_WRITE_BARRIER(sc);
    return STATUS_SUCCESS;
}

static
NTSTATUS
AthnResetPowerOn(
    _In_ PATHN_ADAPTER sc)
{
    int ntries;

    AR_WRITE(sc, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN | AR_RTC_FORCE_WAKE_ON_INT);
    AR_WRITE(sc, AR_RC, AR_RC_AHB);
    AR_WRITE(sc, AR_RTC_RESET, 0);
    AR_WRITE_BARRIER(sc);
    DELAY(2);
    AR_WRITE(sc, AR_RC, 0);
    AR_WRITE(sc, AR_RTC_RESET, 1);

    for (ntries = 0; ntries < 1000; ntries++)
    {
        if ((AR_READ(sc, AR_RTC_STATUS) & AR_RTC_STATUS_M) == AR_RTC_STATUS_ON)
            break;
        DELAY(10);
    }
    if (ntries == 1000)
    {
        DPRINT1("AR928X: RTC not waking up after power on\n");
        return STATUS_IO_TIMEOUT;
    }

    return AthnReset(sc, FALSE);
}

static
VOID
AthnInitPll(
    _In_ PATHN_ADAPTER sc,
    _In_opt_ PCATHN_CHANNEL c)
{
    ULONG pll;

    pll = SM(AR_RTC_9160_PLL_REFDIV, 0x05);
    if (c && !c->Is2Ghz)
    {
        if (sc->Flags & ATHN_FLAG_FAST_PLL_CLOCK)
            pll = 0x142c;
        else if (AR_SREV_9280_20(sc))
            pll = 0x2850;
        else
            pll |= SM(AR_RTC_9160_PLL_DIV, 0x28);
    }
    else
    {
        pll |= SM(AR_RTC_9160_PLL_DIV, 0x2c);
    }

    AR_WRITE(sc, AR_RTC_PLL_CONTROL, pll);
    AR_WRITE_BARRIER(sc);
    DELAY(100);
    AR_WRITE(sc, AR_RTC_SLEEP_CLK, AR_RTC_FORCE_DERIVED_CLK);
    AR_WRITE_BARRIER(sc);
}

static
NTSTATUS
AthnSetPowerAwake(
    _In_ PATHN_ADAPTER sc)
{
    NTSTATUS Status;
    int ntries;

    if ((AR_READ(sc, AR_RTC_STATUS) & AR_RTC_STATUS_M) == AR_RTC_STATUS_SHUTDOWN)
    {
        Status = AthnResetPowerOn(sc);
        if (!NT_SUCCESS(Status))
            return Status;
        AthnInitPll(sc, NULL);
    }

    AR_SETBITS(sc, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN);
    AR_WRITE_BARRIER(sc);
    DELAY(50);

    for (ntries = 0; ntries < 4000; ntries++)
    {
        if ((AR_READ(sc, AR_RTC_STATUS) & AR_RTC_STATUS_M) == AR_RTC_STATUS_ON)
            break;
        DELAY(50);
        AR_SETBITS(sc, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN);
    }
    if (ntries == 4000)
    {
        DPRINT1("AR928X: RTC not waking up\n");
        return STATUS_IO_TIMEOUT;
    }

    AR_CLRBITS(sc, AR_STA_ID1, AR_STA_ID1_PWR_SAV);
    AR_WRITE_BARRIER(sc);
    return STATUS_SUCCESS;
}

static
VOID
AthnSetPowerSleep(
    _In_ PATHN_ADAPTER sc)
{
    AR_SETBITS(sc, AR_STA_ID1, AR_STA_ID1_PWR_SAV);
    AR_CLRBITS(sc, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN);
    AR_WRITE(sc, AR_RC, AR_RC_AHB | AR_RC_HOSTIF);
    AR_CLRBITS(sc, AR_RTC_RESET, AR_RTC_RESET_EN);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnWriteSerdes(
    _In_ PATHN_ADAPTER sc,
    _In_ const struct athn_serdes* serdes)
{
    int i;

    for (i = 0; i < serdes->nvals; i++)
        AR_WRITE(sc, serdes->regs[i], serdes->vals[i]);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnConfigPcie(
    _In_ PATHN_ADAPTER sc)
{
    AthnWriteSerdes(sc, sc->Serdes);
    DELAY(1000);
    AR_SETBITS(sc, AR_PCIE_PM_CTRL, AR_PCIE_PM_CTRL_ENA);
    AR_WRITE(sc, AR_WA, sc->Workaround);
    AR_WRITE_BARRIER(sc);
}

static
BOOLEAN
AthnGpioRead(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG Pin)
{
    ASSERT(Pin < ATHN_GPIO_PINS);
    return ((AR_READ(sc, AR_GPIO_IN_OUT) >> (ATHN_GPIO_PINS + Pin)) & 1) != 0;
}

static
VOID
AthnSetRfMode(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    ULONG reg = c->Is2Ghz ? AR_PHY_MODE_DYNAMIC : AR_PHY_MODE_OFDM;

    if (!c->Is2Ghz && (sc->Flags & ATHN_FLAG_FAST_PLL_CLOCK))
        reg |= AR_PHY_MODE_DYNAMIC | AR_PHY_MODE_DYN_CCK_DISABLE;

    AR_WRITE(sc, AR_PHY_MODE, reg);
    AR_WRITE_BARRIER(sc);
}

static
ULONG
AthnSynthDelay(
    _In_ PATHN_ADAPTER sc)
{
    return MS(AR_READ(sc, AR_PHY_RX_DELAY), AR_PHY_RX_DELAY_DELAY) / 10;
}

static
VOID
AthnSetPhy(
    _In_ PATHN_ADAPTER sc)
{
    ULONG phy = AR_PHY_FC_HT_EN | AR_PHY_FC_SHORT_GI_40 | AR_PHY_FC_SINGLE_HT_LTF1 | AR_PHY_FC_WALSH;

    AR_WRITE(sc, AR_PHY_TURBO, phy);
    AR_WRITE(sc, AR_2040_MODE, 0);
    AR_WRITE(sc, AR_GTXTO, SM(AR_GTXTO_TIMEOUT_LIMIT, 25));
    AR_WRITE(sc, AR_CST, SM(AR_CST_TIMEOUT_LIMIT, 15));
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnGetDeltaSlope(
    _In_ ULONG coeff,
    _Out_ PULONG exponent,
    _Out_ PULONG mantissa)
{
    ULONG exp, man;

    ASSERT(coeff != 0);

    for (exp = 31; exp > 0; exp--)
    {
        if (coeff & (1u << exp))
            break;
    }
    exp = 14 - (exp - 24);
    ASSERT(exp >= 16 && exp < 24);

    man = coeff + (1u << (24 - exp - 1));
    *mantissa = man >> (24 - exp);
    *exponent = exp - 16;
}

static
VOID
AthnSetDeltaSlope(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    ULONG coeff, exp, man, reg;

    coeff = (100u << 24) / c->Frequency;
    AthnGetDeltaSlope(coeff, &exp, &man);
    reg = AR_READ(sc, AR_PHY_TIMING3);
    reg = RW(reg, AR_PHY_TIMING3_DSC_EXP, exp);
    reg = RW(reg, AR_PHY_TIMING3_DSC_MAN, man);
    AR_WRITE(sc, AR_PHY_TIMING3, reg);

    coeff = (9 * coeff) / 10;
    AthnGetDeltaSlope(coeff, &exp, &man);
    reg = AR_READ(sc, AR_PHY_HALFGI);
    reg = RW(reg, AR_PHY_HALFGI_DSC_EXP, exp);
    reg = RW(reg, AR_PHY_HALFGI_DSC_MAN, man);
    AR_WRITE(sc, AR_PHY_HALFGI, reg);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnEnableAntennaDiversity(
    _In_ PATHN_ADAPTER sc)
{
    AR_SETBITS(sc, AR_PHY_CCK_DETECT, AR_PHY_CCK_DETECT_BB_ENABLE_ANT_FAST_DIV);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnInitBaseband(
    _In_ PATHN_ADAPTER sc)
{
    ULONG SynthDelay = AthnSynthDelay(sc);

    AR_WRITE(sc, AR_PHY_ACTIVE, AR_PHY_ACTIVE_EN);
    AR_WRITE_BARRIER(sc);
    DELAY(AR_BASE_PHY_ACTIVE_DELAY + SynthDelay);
}

static
VOID
AthnDisablePhy(
    _In_ PATHN_ADAPTER sc)
{
    AR_WRITE(sc, AR_PHY_ACTIVE, AR_PHY_ACTIVE_DIS);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnInitChains(
    _In_ PATHN_ADAPTER sc)
{
    if (sc->RxChainMask == 0x5 || sc->TxChainMask == 0x5)
        AR_SETBITS(sc, AR_PHY_ANALOG_SWAP, AR_PHY_SWAP_ALT_CHAIN);

    AR_WRITE(sc, AR_PHY_RX_CHAINMASK, sc->RxChainMask);
    AR_WRITE(sc, AR_PHY_CAL_CHAINMASK, sc->RxChainMask);
    AR_WRITE(sc, AR_SELFGEN_MASK, sc->TxChainMask);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnSetRxChains(
    _In_ PATHN_ADAPTER sc)
{
    if (sc->RxChainMask == 0x3 || sc->RxChainMask == 0x5)
    {
        AR_WRITE(sc, AR_PHY_RX_CHAINMASK, sc->RxChainMask);
        AR_WRITE(sc, AR_PHY_CAL_CHAINMASK, sc->RxChainMask);
        AR_WRITE_BARRIER(sc);
    }
}

static
VOID
AthnReadNoiseFloor(
    _In_ PATHN_ADAPTER sc,
    _Out_writes_(AR_MAX_CHAINS) SHORT* nf,
    _Out_writes_(AR_MAX_CHAINS) SHORT* nf_ext)
{
    ULONG reg;
    ULONG i;

    ASSERT(sc->RxChains <= AR_MAX_CHAINS);

    for (i = 0; i < AR_MAX_CHAINS; i++)
    {
        nf[i] = AR_DEFAULT_NOISE_FLOOR;
        nf_ext[i] = AR_DEFAULT_NOISE_FLOOR;
    }

    for (i = 0; i < sc->RxChains; i++)
    {
        reg = AR_READ(sc, AR_PHY_CCA(i));
        nf[i] = (SHORT)(((LONG)MS(reg, AR9280_PHY_MINCCA_PWR) ^ 0x100) - 0x100);
        reg = AR_READ(sc, AR_PHY_EXT_CCA(i));
        nf_ext[i] = (SHORT)(((LONG)MS(reg, AR9280_PHY_EXT_MINCCA_PWR) ^ 0x100) - 0x100);
    }
}

static
VOID
AthnWriteNoiseFloor(
    _In_ PATHN_ADAPTER sc,
    _In_reads_(AR_MAX_CHAINS) const SHORT* nf,
    _In_reads_(AR_MAX_CHAINS) const SHORT* nf_ext)
{
    ULONG reg;
    ULONG i;

    ASSERT(sc->RxChains <= AR_MAX_CHAINS);
    for (i = 0; i < sc->RxChains; i++)
    {
        reg = AR_READ(sc, AR_PHY_CCA(i));
        reg = RW(reg, AR_PHY_MAXCCA_PWR, (ULONG)(LONG)nf[i]);
        AR_WRITE(sc, AR_PHY_CCA(i), reg);

        reg = AR_READ(sc, AR_PHY_EXT_CCA(i));
        reg = RW(reg, AR_PHY_EXT_MAXCCA_PWR, (ULONG)(LONG)nf_ext[i]);
        AR_WRITE(sc, AR_PHY_EXT_CCA(i), reg);
    }
    AR_WRITE_BARRIER(sc);
}

static
BOOLEAN
AthnGetNoiseFloor(
    _In_ PATHN_ADAPTER sc)
{
    SHORT nf[AR_MAX_CHAINS], nf_ext[AR_MAX_CHAINS];
    ULONG i;

    if (AR_READ(sc, AR_PHY_AGC_CONTROL) & AR_PHY_AGC_CONTROL_NF)
        return FALSE;

    AthnReadNoiseFloor(sc, nf, nf_ext);
    ASSERT(sc->NfHistoryCurrent < ATHN_NF_CAL_HIST_MAX);
    ASSERT(sc->RxChains <= AR_MAX_CHAINS);
    for (i = 0; i < sc->RxChains; i++)
    {
        sc->NfHistory[sc->NfHistoryCurrent].Nf[i] = nf[i];
        sc->NfHistory[sc->NfHistoryCurrent].NfExt[i] = nf_ext[i];
    }
    if (++sc->NfHistoryCurrent >= ATHN_NF_CAL_HIST_MAX)
        sc->NfHistoryCurrent = 0;

    return TRUE;
}

static
VOID
AthnBbLoadNoiseFloor(
    _In_ PATHN_ADAPTER sc)
{
    SHORT nf[AR_MAX_CHAINS], nf_ext[AR_MAX_CHAINS];
    ULONG i;
    int ntries;

    for (i = 0; i < AR_MAX_CHAINS; i++)
    {
        nf[i] = (SHORT)(sc->NfPrivate[i] * 2);
        nf_ext[i] = (SHORT)(sc->NfExtPrivate[i] * 2);
    }
    AthnWriteNoiseFloor(sc, nf, nf_ext);

    AR_CLRBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_ENABLE_NF);
    AR_CLRBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NO_UPDATE_NF);
    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);

    for (ntries = 0; ntries < 1000; ntries++)
    {
        if (!(AR_READ(sc, AR_PHY_AGC_CONTROL) & AR_PHY_AGC_CONTROL_NF))
            break;
        DELAY(50);
    }
    if (ntries == 1000)
    {
        DPRINT1("AR928X: failed to load noise floor values\n");
        return;
    }

    for (i = 0; i < AR_MAX_CHAINS; i++)
        nf[i] = nf_ext[i] = AR_DEFAULT_NOISE_FLOOR;
    AthnWriteNoiseFloor(sc, nf, nf_ext);
}

static
VOID
AthnApplyNoiseFloor(
    _In_ PATHN_ADAPTER sc)
{
    ULONG agc_nfcal;

    agc_nfcal = AR_READ(sc, AR_PHY_AGC_CONTROL) &
                (AR_PHY_AGC_CONTROL_NF | AR_PHY_AGC_CONTROL_ENABLE_NF | AR_PHY_AGC_CONTROL_NO_UPDATE_NF);
    if (agc_nfcal & AR_PHY_AGC_CONTROL_NF)
    {
        AR_CLRBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);
        AR_WRITE_BARRIER(sc);
    }

    AthnBbLoadNoiseFloor(sc);

    if (agc_nfcal & AR_PHY_AGC_CONTROL_NF)
    {
        AR_SETBITS(sc, AR_PHY_AGC_CONTROL, agc_nfcal);
        AR_WRITE_BARRIER(sc);
    }
}

static
SHORT
AthnCapNoiseFloor(
    _In_ PATHN_ADAPTER sc,
    _In_ int nf)
{
    SHORT Min, Max;

    if (nf == 0 || nf == -1)
        return AR_DEFAULT_NOISE_FLOOR;

    if (sc->CurrentChannel <= 14)
    {
        Min = sc->CcaMin2G;
        Max = sc->CcaMax2G;
    }
    else
    {
        Min = sc->CcaMin5G;
        Max = sc->CcaMax5G;
    }

    if (nf < Min)
        return Min;
    if (nf > Max)
        return Max;
    return (SHORT)nf;
}

static
int
AthnNfHistoryMiddle(
    _In_reads_(nvalid) const int* nf_vals,
    _In_ ULONG nvalid)
{
    int nf_sorted[ATHN_NF_CAL_HIST_MAX];
    ULONG i, j;
    int nf;

    ASSERT(nvalid >= 1 && nvalid <= ATHN_NF_CAL_HIST_MAX);

    if (nvalid <= 1)
        return nf_vals[0];

    for (i = 0; i < nvalid; i++)
        nf_sorted[i] = nf_vals[i];

    for (i = 0; i < nvalid; i++)
    {
        for (j = 1; j < nvalid - i; j++)
        {
            if (nf_sorted[j] > nf_sorted[j - 1])
            {
                nf = nf_sorted[j];
                nf_sorted[j] = nf_sorted[j - 1];
                nf_sorted[j - 1] = nf;
            }
        }
    }

    return nf_sorted[nvalid / 2];
}

static
VOID
AthnFilterNoiseFloor(
    _In_ PATHN_ADAPTER sc)
{
    int nf_vals[ATHN_NF_CAL_HIST_MAX];
    int nf_ext_vals[ATHN_NF_CAL_HIST_MAX];
    ULONG i, cur, n;

    ASSERT(sc->NfHistoryValid >= 1 && sc->NfHistoryValid <= ATHN_NF_CAL_HIST_MAX);

    for (i = 0; i < sc->RxChains; i++)
    {
        cur = sc->NfHistoryCurrent > 0 ? sc->NfHistoryCurrent - 1 : ATHN_NF_CAL_HIST_MAX - 1;
        for (n = 0; n < sc->NfHistoryValid; n++)
        {
            nf_vals[n] = sc->NfHistory[cur].Nf[i];
            nf_ext_vals[n] = sc->NfHistory[cur].NfExt[i];
            if (++cur >= ATHN_NF_CAL_HIST_MAX)
                cur = 0;
        }
        sc->NfPrivate[i] = AthnCapNoiseFloor(sc, AthnNfHistoryMiddle(nf_vals, sc->NfHistoryValid));
        sc->NfExtPrivate[i] = AthnCapNoiseFloor(sc, AthnNfHistoryMiddle(nf_ext_vals, sc->NfHistoryValid));
    }
}

static
VOID
AthnStartNoiseFloorCalib(
    _In_ PATHN_ADAPTER sc,
    _In_ BOOLEAN ResetHistory)
{
    if (ResetHistory)
        sc->NfHistoryValid = 0;

    sc->NfCalibrationPending = TRUE;
    sc->NfCalibrationTime = KeQueryInterruptTime();

    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_ENABLE_NF);
    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NO_UPDATE_NF);
    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnDoCalib(
    _In_ PATHN_ADAPTER sc)
{
    ULONG mode, reg;

    ASSERT(sc->PendingCalibrations != 0);

    reg = AR_READ(sc, AR_PHY_TIMING_CTRL4_0);
    reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCAL_LOG_COUNT_MAX, 10);
    AR_WRITE(sc, AR_PHY_TIMING_CTRL4_0, reg);

    if (sc->PendingCalibrations & ATHN_CAL_ADC_GAIN)
        mode = AR_PHY_CALMODE_ADC_GAIN;
    else if (sc->PendingCalibrations & ATHN_CAL_ADC_DC)
        mode = AR_PHY_CALMODE_ADC_DC_PER;
    else
        mode = AR_PHY_CALMODE_IQ;

    AR_WRITE(sc, AR_PHY_CALMODE, mode);
    AR_SETBITS(sc, AR_PHY_TIMING_CTRL4_0, AR_PHY_TIMING_CTRL4_DO_CAL);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnCalibIq(
    _In_ PATHN_ADAPTER sc)
{
    struct athn_iq_cal* cal;
    ULONG reg, i_coff_denom, q_coff_denom;
    LONG i_coff, q_coff;
    BOOLEAN iq_corr_neg;
    ULONG i;

    for (i = 0; i < AR_MAX_CHAINS; i++)
    {
        cal = &sc->Calibration.iq[i];
        cal->pwr_meas_i += AR_READ(sc, AR_PHY_CAL_MEAS_0(i));
        cal->pwr_meas_q += AR_READ(sc, AR_PHY_CAL_MEAS_1(i));
        cal->iq_corr_meas += (int32_t)AR_READ(sc, AR_PHY_CAL_MEAS_2(i));
    }

    for (i = 0; i < sc->RxChains; i++)
    {
        cal = &sc->Calibration.iq[i];
        if (cal->pwr_meas_q == 0)
            continue;

        iq_corr_neg = cal->iq_corr_meas < 0;
        if (iq_corr_neg)
            cal->iq_corr_meas = -cal->iq_corr_meas;

        i_coff_denom = (cal->pwr_meas_i / 2 + cal->pwr_meas_q / 2) / 128;
        q_coff_denom = cal->pwr_meas_q / 64;
        if (i_coff_denom == 0 || q_coff_denom == 0)
            continue;

        i_coff = cal->iq_corr_meas / (LONG)i_coff_denom;
        q_coff = (LONG)(cal->pwr_meas_i / q_coff_denom) - 64;
        if (!iq_corr_neg)
            i_coff = 0x40 - (i_coff & 0x3f);
        if (q_coff > 15)
            q_coff = 15;
        else if (q_coff <= -16)
            q_coff = -16;

        reg = AR_READ(sc, AR_PHY_TIMING_CTRL4(i));
        reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_I_COFF, (ULONG)i_coff);
        reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_Q_COFF, (ULONG)q_coff);
        AR_WRITE(sc, AR_PHY_TIMING_CTRL4(i), reg);
    }

    AR_SETBITS(sc, AR_PHY_TIMING_CTRL4_0, AR_PHY_TIMING_CTRL4_IQCORR_ENABLE);
    AR_WRITE_BARRIER(sc);

    sc->PendingCalibrations &= ~ATHN_CAL_IQ;
    RtlZeroMemory(&sc->Calibration, sizeof(sc->Calibration));
}

static
VOID
AthnCalibAdcGain(
    _In_ PATHN_ADAPTER sc)
{
    struct athn_adc_cal* cal;
    ULONG reg, gain_mismatch_i, gain_mismatch_q;
    ULONG i;

    for (i = 0; i < AR_MAX_CHAINS; i++)
    {
        cal = &sc->Calibration.adc_gain[i];
        cal->pwr_meas_odd_i += AR_READ(sc, AR_PHY_CAL_MEAS_0(i));
        cal->pwr_meas_even_i += AR_READ(sc, AR_PHY_CAL_MEAS_1(i));
        cal->pwr_meas_odd_q += AR_READ(sc, AR_PHY_CAL_MEAS_2(i));
        cal->pwr_meas_even_q += AR_READ(sc, AR_PHY_CAL_MEAS_3(i));
    }

    for (i = 0; i < sc->RxChains; i++)
    {
        cal = &sc->Calibration.adc_gain[i];
        if (cal->pwr_meas_odd_i == 0 || cal->pwr_meas_even_q == 0)
            continue;

        gain_mismatch_i = (cal->pwr_meas_even_i * 32) / cal->pwr_meas_odd_i;
        gain_mismatch_q = (cal->pwr_meas_odd_q * 32) / cal->pwr_meas_even_q;

        reg = AR_READ(sc, AR_PHY_NEW_ADC_DC_GAIN_CORR(i));
        reg = RW(reg, AR_PHY_NEW_ADC_DC_GAIN_IGAIN, gain_mismatch_i);
        reg = RW(reg, AR_PHY_NEW_ADC_DC_GAIN_QGAIN, gain_mismatch_q);
        AR_WRITE(sc, AR_PHY_NEW_ADC_DC_GAIN_CORR(i), reg);
    }

    AR_SETBITS(sc, AR_PHY_NEW_ADC_DC_GAIN_CORR(0), AR_PHY_NEW_ADC_GAIN_CORR_ENABLE);
    AR_WRITE_BARRIER(sc);

    sc->PendingCalibrations &= ~ATHN_CAL_ADC_GAIN;
    RtlZeroMemory(&sc->Calibration, sizeof(sc->Calibration));
}

static
VOID
AthnCalibAdcDcOffset(
    _In_ PATHN_ADAPTER sc)
{
    struct athn_adc_cal* cal;
    LONG dc_offset_mismatch_i, dc_offset_mismatch_q;
    const LONG count = 1 << (10 + 5);
    ULONG reg;
    ULONG i;

    for (i = 0; i < AR_MAX_CHAINS; i++)
    {
        cal = &sc->Calibration.adc_dc_offset[i];
        cal->pwr_meas_odd_i += AR_READ(sc, AR_PHY_CAL_MEAS_0(i));
        cal->pwr_meas_even_i += AR_READ(sc, AR_PHY_CAL_MEAS_1(i));
        cal->pwr_meas_odd_q += AR_READ(sc, AR_PHY_CAL_MEAS_2(i));
        cal->pwr_meas_even_q += AR_READ(sc, AR_PHY_CAL_MEAS_3(i));
    }

    for (i = 0; i < sc->RxChains; i++)
    {
        cal = &sc->Calibration.adc_dc_offset[i];
        dc_offset_mismatch_i = ((LONG)cal->pwr_meas_even_i - (LONG)cal->pwr_meas_odd_i * 2) / count;
        dc_offset_mismatch_q = ((LONG)cal->pwr_meas_odd_q - (LONG)cal->pwr_meas_even_q * 2) / count;

        reg = AR_READ(sc, AR_PHY_NEW_ADC_DC_GAIN_CORR(i));
        reg = RW(reg, AR_PHY_NEW_ADC_DC_GAIN_QDC, (ULONG)dc_offset_mismatch_q);
        reg = RW(reg, AR_PHY_NEW_ADC_DC_GAIN_IDC, (ULONG)dc_offset_mismatch_i);
        AR_WRITE(sc, AR_PHY_NEW_ADC_DC_GAIN_CORR(i), reg);
    }

    AR_SETBITS(sc, AR_PHY_NEW_ADC_DC_GAIN_CORR(0), AR_PHY_NEW_ADC_DC_OFFSET_CORR_ENABLE);
    AR_WRITE_BARRIER(sc);

    sc->PendingCalibrations &= ~ATHN_CAL_ADC_DC;
    RtlZeroMemory(&sc->Calibration, sizeof(sc->Calibration));
}

static
VOID
AthnNextCalib(
    _In_ PATHN_ADAPTER sc)
{
    if (sc->PendingCalibrations == 0)
        return;

    if (AR_READ(sc, AR_PHY_TIMING_CTRL4_0) & AR_PHY_TIMING_CTRL4_DO_CAL)
        return;

    if (sc->PendingCalibrations & ATHN_CAL_ADC_GAIN)
        AthnCalibAdcGain(sc);
    else if (sc->PendingCalibrations & ATHN_CAL_ADC_DC)
        AthnCalibAdcDcOffset(sc);
    else
        AthnCalibIq(sc);
}

static
VOID
AthnWriteTxPower(
    _In_ PATHN_ADAPTER sc,
    _In_reads_(ATHN_POWER_COUNT) const SHORT* power)
{
#define TXP(i) ((ULONG)power[i] & 0x3f)
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE1,
             TXP(ATHN_POWER_OFDM18) << 24 | TXP(ATHN_POWER_OFDM12) << 16 | TXP(ATHN_POWER_OFDM9) << 8 | TXP(ATHN_POWER_OFDM6));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE2,
             TXP(ATHN_POWER_OFDM54) << 24 | TXP(ATHN_POWER_OFDM48) << 16 | TXP(ATHN_POWER_OFDM36) << 8 | TXP(ATHN_POWER_OFDM24));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE3,
             TXP(ATHN_POWER_CCK2_SP) << 24 | TXP(ATHN_POWER_CCK2_LP) << 16 | TXP(ATHN_POWER_XR) << 8 | TXP(ATHN_POWER_CCK1_LP));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE4,
             TXP(ATHN_POWER_CCK11_SP) << 24 | TXP(ATHN_POWER_CCK11_LP) << 16 | TXP(ATHN_POWER_CCK55_SP) << 8 | TXP(ATHN_POWER_CCK55_LP));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE5,
             TXP(ATHN_POWER_HT20(3)) << 24 | TXP(ATHN_POWER_HT20(2)) << 16 | TXP(ATHN_POWER_HT20(1)) << 8 | TXP(ATHN_POWER_HT20(0)));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE6,
             TXP(ATHN_POWER_HT20(7)) << 24 | TXP(ATHN_POWER_HT20(6)) << 16 | TXP(ATHN_POWER_HT20(5)) << 8 | TXP(ATHN_POWER_HT20(4)));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE7,
             TXP(ATHN_POWER_HT40(3)) << 24 | TXP(ATHN_POWER_HT40(2)) << 16 | TXP(ATHN_POWER_HT40(1)) << 8 | TXP(ATHN_POWER_HT40(0)));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE8,
             TXP(ATHN_POWER_HT40(7)) << 24 | TXP(ATHN_POWER_HT40(6)) << 16 | TXP(ATHN_POWER_HT40(5)) << 8 | TXP(ATHN_POWER_HT40(4)));
    AR_WRITE(sc, AR_PHY_POWER_TX_RATE9,
             TXP(ATHN_POWER_OFDM_EXT) << 24 | TXP(ATHN_POWER_CCK_EXT) << 16 | TXP(ATHN_POWER_OFDM_DUP) << 8 | TXP(ATHN_POWER_CCK_DUP));
    AR_WRITE_BARRIER(sc);
#undef TXP
}

static
VOID
AthnSetViterbiMask(
    _In_ PATHN_ADAPTER sc,
    _In_ int bin)
{
    ULONG mask[4], reg;
    ULONG m[62], p[62];
    int i, bit, cur;

    RtlZeroMemory(m, sizeof(m));
    RtlZeroMemory(p, sizeof(p));
    cur = -6000;
    for (i = 0; i < 4; i++)
    {
        mask[i] = 0;
        for (bit = 0; bit < 30; bit++)
        {
            if (AthnAbs(cur - bin) < 100)
                mask[i] |= 1u << bit;
            cur += 100;
        }
        if (cur == 0)
            cur = 100;
    }

    AR_WRITE(sc, AR_PHY_TIMING7, mask[0]);
    AR_WRITE(sc, AR_PHY_TIMING9, mask[0]);
    AR_WRITE(sc, AR_PHY_TIMING8, mask[1]);
    AR_WRITE(sc, AR_PHY_TIMING10, mask[1]);
    AR_WRITE(sc, AR_PHY_PILOT_MASK_01_30, mask[2]);
    AR_WRITE(sc, AR_PHY_CHANNEL_MASK_01_30, mask[2]);
    AR_WRITE(sc, AR_PHY_PILOT_MASK_31_60, mask[3]);
    AR_WRITE(sc, AR_PHY_CHANNEL_MASK_31_60, mask[3]);

    for (cur = 6100; cur >= 0; cur -= 100)
        p[cur / 100] = AthnAbs(cur - bin) < 75;
    for (cur = -100; cur >= -6100; cur -= 100)
        m[-cur / 100] = AthnAbs(cur - bin) < 75;

    reg = m[46] << 30 | m[47] << 28 | m[48] << 26 | m[49] << 24 |
          m[50] << 22 | m[51] << 20 | m[52] << 18 | m[53] << 16 |
          m[54] << 14 | m[55] << 12 | m[56] << 10 | m[57] << 8 |
          m[58] << 6 | m[59] << 4 | m[60] << 2 | m[61] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK_1, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_M_46_61, reg);

    reg = m[31] << 28 | m[32] << 26 | m[33] << 24 |
          m[34] << 22 | m[35] << 20 | m[36] << 18 | m[37] << 16 |
          m[48] << 14 | m[39] << 12 | m[40] << 10 | m[41] << 8 |
          m[42] << 6 | m[43] << 4 | m[44] << 2 | m[45] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK_2, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_M_31_45, reg);

    reg = m[16] << 30 | m[16] << 28 | m[18] << 26 | m[18] << 24 |
          m[20] << 22 | m[20] << 20 | m[22] << 18 | m[22] << 16 |
          m[24] << 14 | m[24] << 12 | m[25] << 10 | m[26] << 8 |
          m[27] << 6 | m[28] << 4 | m[29] << 2 | m[30] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK_3, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_M_16_30, reg);

    reg = m[0] << 30 | m[1] << 28 | m[2] << 26 | m[3] << 24 |
          m[4] << 22 | m[5] << 20 | m[6] << 18 | m[7] << 16 |
          m[8] << 14 | m[9] << 12 | m[10] << 10 | m[11] << 8 |
          m[12] << 6 | m[13] << 4 | m[14] << 2 | m[15] << 0;
    AR_WRITE(sc, AR_PHY_MASK_CTL, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_M_00_15, reg);

    reg = p[15] << 28 | p[14] << 26 | p[13] << 24 |
          p[12] << 22 | p[11] << 20 | p[10] << 18 | p[9] << 16 |
          p[8] << 14 | p[7] << 12 | p[6] << 10 | p[5] << 8 |
          p[4] << 6 | p[3] << 4 | p[2] << 2 | p[1] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK2_1, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_P_15_01, reg);

    reg = p[30] << 28 | p[29] << 26 | p[28] << 24 |
          p[27] << 22 | p[26] << 20 | p[25] << 18 | p[24] << 16 |
          p[23] << 14 | p[22] << 12 | p[21] << 10 | p[20] << 8 |
          p[19] << 6 | p[18] << 4 | p[17] << 2 | p[16] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK2_2, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_P_30_16, reg);

    reg = p[45] << 28 | p[44] << 26 | p[43] << 24 |
          p[42] << 22 | p[41] << 20 | p[40] << 18 | p[39] << 16 |
          p[38] << 14 | p[37] << 12 | p[36] << 10 | p[35] << 8 |
          p[34] << 6 | p[33] << 4 | p[32] << 2 | p[31] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK2_3, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_P_45_31, reg);

    reg = p[61] << 30 | p[60] << 28 | p[59] << 26 | p[58] << 24 |
          p[57] << 22 | p[56] << 20 | p[55] << 18 | p[54] << 16 |
          p[53] << 14 | p[52] << 12 | p[51] << 10 | p[50] << 8 |
          p[49] << 6 | p[48] << 4 | p[47] << 2 | p[46] << 0;
    AR_WRITE(sc, AR_PHY_BIN_MASK2_4, reg);
    AR_WRITE(sc, AR_PHY_VIT_MASK2_P_61_46, reg);
    AR_WRITE_BARRIER(sc);
}

static
uint8_t
AthnGetVpd(
    _In_ uint8_t pwr,
    _In_reads_(nicepts) const uint8_t* pwrPdg,
    _In_reads_(nicepts) const uint8_t* vpdPdg,
    _In_ int nicepts)
{
    int i, lo, hi;

    for (i = 0; i < nicepts; i++)
    {
        if (pwrPdg[i] > pwr)
            break;
    }
    hi = i;
    lo = hi - 1;
    if (lo == -1)
        lo = hi;
    else if (hi == nicepts)
        hi = lo;

    return (uint8_t)AthnInterpolate(pwr, pwrPdg[lo], vpdPdg[lo], pwrPdg[hi], vpdPdg[hi]);
}

static
VOID
AthnGetPdadcs5008(
    _In_ uint8_t fbin,
    _In_ const struct athn_pier* lopier,
    _In_ const struct athn_pier* hipier,
    _In_ int nxpdgains,
    _In_ int nicepts,
    _In_ uint8_t overlap,
    _Out_writes_(AR_PD_GAINS_IN_MASK) uint8_t* boundaries,
    _Out_writes_(AR_NUM_PDADC_VALUES) uint8_t* pdadcs)
{
#define DB(x) ((x) / 2)
    uint8_t minpwr[AR_PD_GAINS_IN_MASK], maxpwr[AR_PD_GAINS_IN_MASK];
    uint8_t vpd[AR_MAX_PWR_RANGE_IN_HALF_DB], pwr;
    uint8_t lovpd, hivpd, boundary;
    SHORT ss, vpdstep, val;
    int i, j, npdadcs, nvpds, maxidx, tgtidx;

    ASSERT(nxpdgains >= 1 && nxpdgains <= AR_PD_GAINS_IN_MASK);

    for (i = 0; i < nxpdgains; i++)
    {
        minpwr[i] = max(lopier->pwr[i][0], hipier->pwr[i][0]);
        maxpwr[i] = min(lopier->pwr[i][nicepts - 1], hipier->pwr[i][nicepts - 1]);
    }

    npdadcs = 0;
    for (i = 0; i < nxpdgains; i++)
    {
        if (i != nxpdgains - 1)
            boundaries[i] = DB(maxpwr[i] + minpwr[i + 1]) / 2;
        else
            boundaries[i] = DB(maxpwr[i]);
        if (boundaries[i] > AR_MAX_RATE_POWER)
            boundaries[i] = AR_MAX_RATE_POWER;

        if (i != 0)
            ss = boundaries[i - 1] - DB(minpwr[i]) - overlap + 1;
        else
            ss = -DB(minpwr[i]);

        nvpds = DB(maxpwr[i] - minpwr[i]) + 1;
        if (nvpds < 2 || nvpds > AR_MAX_PWR_RANGE_IN_HALF_DB)
            nvpds = max(2, min(nvpds, AR_MAX_PWR_RANGE_IN_HALF_DB));
        RtlZeroMemory(vpd, sizeof(vpd));
        pwr = minpwr[i];
        for (j = 0; j < nvpds; j++)
        {
            lovpd = AthnGetVpd(pwr, lopier->pwr[i], lopier->vpd[i], nicepts);
            hivpd = AthnGetVpd(pwr, hipier->pwr[i], hipier->vpd[i], nicepts);
            vpd[j] = (uint8_t)AthnInterpolate(fbin, lopier->fbin, lovpd, hipier->fbin, hivpd);
            pwr += 2;
        }

        vpdstep = vpd[1] > vpd[0] ? vpd[1] - vpd[0] : 1;
        while (ss < 0 && npdadcs < AR_NUM_PDADC_VALUES - 1)
        {
            val = vpd[0] + ss * vpdstep;
            pdadcs[npdadcs++] = (uint8_t)max(val, 0);
            ss++;
        }

        tgtidx = boundaries[i] + overlap - DB(minpwr[i]);
        maxidx = min(tgtidx, nvpds);
        while (ss < maxidx && npdadcs < AR_NUM_PDADC_VALUES - 1)
            pdadcs[npdadcs++] = vpd[ss++];

        if (tgtidx < maxidx)
            continue;

        vpdstep = vpd[nvpds - 1] > vpd[nvpds - 2] ? vpd[nvpds - 1] - vpd[nvpds - 2] : 1;
        while (ss <= tgtidx && npdadcs < AR_NUM_PDADC_VALUES - 1)
        {
            val = vpd[nvpds - 1] + (ss - maxidx + 1) * vpdstep;
            pdadcs[npdadcs++] = (uint8_t)min(val, 255);
            ss++;
        }
    }

    boundary = boundaries[nxpdgains - 1];
    for (; nxpdgains < AR_PD_GAINS_IN_MASK; nxpdgains++)
        boundaries[nxpdgains] = boundary;

    ASSERT(npdadcs >= 1);
    for (; npdadcs < AR_NUM_PDADC_VALUES; npdadcs++)
        pdadcs[npdadcs] = pdadcs[npdadcs - 1];
#undef DB
}

static
VOID
AthnGetLegacyTargetPower(
    _In_ PCATHN_CHANNEL c,
    _In_reads_(nchans) const struct ar_cal_target_power_leg* tgt,
    _In_ int nchans,
    _Out_writes_(4) uint8_t* tpow)
{
    uint8_t fbin = AthnChannelToFbin(c);
    int i, lo, hi;

    for (i = 0; i < nchans; i++)
    {
        if (tgt[i].bChannel == AR_BCHAN_UNUSED || tgt[i].bChannel > fbin)
            break;
    }
    hi = i;
    lo = hi - 1;
    if (lo == -1)
        lo = hi;
    else if (hi == nchans || tgt[hi].bChannel == AR_BCHAN_UNUSED)
        hi = lo;

    for (i = 0; i < 4; i++)
        tpow[i] = (uint8_t)AthnInterpolate(fbin, tgt[lo].bChannel, tgt[lo].tPow2x[i], tgt[hi].bChannel, tgt[hi].tPow2x[i]);
}

static
VOID
AthnGetHtTargetPower(
    _In_ PCATHN_CHANNEL c,
    _In_reads_(nchans) const struct ar_cal_target_power_ht* tgt,
    _In_ int nchans,
    _Out_writes_(8) uint8_t* tpow)
{
    uint8_t fbin = AthnChannelToFbin(c);
    int i, lo, hi;

    for (i = 0; i < nchans; i++)
    {
        if (tgt[i].bChannel == AR_BCHAN_UNUSED || tgt[i].bChannel > fbin)
            break;
    }
    hi = i;
    lo = hi - 1;
    if (lo == -1)
        lo = hi;
    else if (hi == nchans || tgt[hi].bChannel == AR_BCHAN_UNUSED)
        hi = lo;

    for (i = 0; i < 8; i++)
        tpow[i] = (uint8_t)AthnInterpolate(fbin, tgt[lo].bChannel, tgt[lo].tPow2x[i], tgt[hi].bChannel, tgt[hi].tPow2x[i]);
}

static
VOID
AthnGetPdadcs5416(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c,
    _In_ ULONG chain,
    _In_ int nxpdgains,
    _In_ uint8_t overlap,
    _Out_writes_(AR_PD_GAINS_IN_MASK) uint8_t* boundaries,
    _Out_writes_(AR_NUM_PDADC_VALUES) uint8_t* pdadcs)
{
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    const struct ar5416_cal_data_per_freq* pierdata;
    const uint8_t* pierfreq;
    struct athn_pier lopier, hipier;
    SHORT delta;
    CHAR pwroff;
    uint8_t fbin;
    int i, lo, hi, npiers;

    ASSERT(chain < AR5416_MAX_CHAINS);

    if (c->Is2Ghz)
    {
        pierfreq = eep->calFreqPier2G;
        pierdata = eep->calPierData2G[chain];
        npiers = AR5416_NUM_2G_CAL_PIERS;
    }
    else
    {
        pierfreq = eep->calFreqPier5G;
        pierdata = eep->calPierData5G[chain];
        npiers = AR5416_NUM_5G_CAL_PIERS;
    }

    fbin = AthnChannelToFbin(c);
    AthnGetPierInterval(fbin, pierfreq, npiers, &lo, &hi);

    lopier.fbin = pierfreq[lo];
    hipier.fbin = pierfreq[hi];
    for (i = 0; i < nxpdgains; i++)
    {
        lopier.pwr[i] = pierdata[lo].pwrPdg[i];
        lopier.vpd[i] = pierdata[lo].vpdPdg[i];
        hipier.pwr[i] = pierdata[hi].pwrPdg[i];
        hipier.vpd[i] = pierdata[hi].vpdPdg[i];
    }
    AthnGetPdadcs5008(fbin, &lopier, &hipier, nxpdgains, AR5416_PD_GAIN_ICEPTS, overlap, boundaries, pdadcs);

    if (!AR_SREV_9280_20_OR_LATER(sc))
        return;

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_21)
        pwroff = (CHAR)eep->baseEepHeader.pwrTableOffset;
    else
        pwroff = AR_PWR_TABLE_OFFSET_DB;
    delta = (pwroff - AR_PWR_TABLE_OFFSET_DB) * 2;

    for (i = 0; i < nxpdgains; i++)
    {
        boundaries[i] = (uint8_t)(boundaries[i] - delta);
        if (boundaries[i] > AR_MAX_RATE_POWER - overlap)
            boundaries[i] = AR_MAX_RATE_POWER - overlap;
    }
    if (delta > 0)
    {
        for (i = 0; i < AR_NUM_PDADC_VALUES; i++)
            pdadcs[i] = pdadcs[min(i + delta, AR_NUM_PDADC_VALUES - 1)];
    }
}

static
VOID
AthnOlpcGetPdadcs(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c,
    _In_ ULONG chain,
    _Out_writes_(AR_PD_GAINS_IN_MASK) uint8_t* boundaries,
    _Out_writes_(AR_NUM_PDADC_VALUES) uint8_t* pdadcs,
    _Out_ uint8_t* txgain)
{
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    const struct ar_cal_data_per_freq_olpc* pierdata;
    const uint8_t* pierfreq;
    uint8_t fbin, pcdac, pwr, idx;
    int i, lo, hi, npiers;

    C_ASSERT(sizeof(struct ar_cal_data_per_freq_olpc) == sizeof(struct ar5416_cal_data_per_freq));
    ASSERT(chain < AR5416_MAX_CHAINS);

    if (c->Is2Ghz)
    {
        pierfreq = eep->calFreqPier2G;
        pierdata = (const struct ar_cal_data_per_freq_olpc*)eep->calPierData2G[chain];
        npiers = AR5416_NUM_2G_CAL_PIERS;
    }
    else
    {
        pierfreq = eep->calFreqPier5G;
        pierdata = (const struct ar_cal_data_per_freq_olpc*)eep->calPierData5G[chain];
        npiers = AR5416_NUM_5G_CAL_PIERS;
    }

    fbin = AthnChannelToFbin(c);
    AthnGetPierInterval(fbin, pierfreq, npiers, &lo, &hi);

    pwr = (uint8_t)((pierdata[lo].pwrPdg[0][0] + pierdata[hi].pwrPdg[0][0]) / 2);
    pwr /= 2;

    pcdac = pierdata[hi].pcdac[0][0];
    for (idx = 0; idx < AR9280_TX_GAIN_TABLE_SIZE - 1; idx++)
    {
        if (pcdac <= (uint8_t)sc->TxGainTable[idx])
            break;
    }
    *txgain = idx;

    for (i = 0; i < AR_NUM_PDADC_VALUES; i++)
        pdadcs[i] = i < pwr ? 0x00 : 0xff;

    for (i = 0; i < AR_PD_GAINS_IN_MASK; i++)
        boundaries[i] = AR9280_PD_GAIN_BOUNDARY_DEFAULT;
}

static
VOID
AthnSetPowerCalib(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    static const ULONG chainoffset[] = { 0x0000, 0x2000, 0x1000 };
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    const struct ar5416_modal_eep_header* modal;
    uint8_t boundaries[AR_PD_GAINS_IN_MASK];
    uint8_t pdadcs[AR_NUM_PDADC_VALUES];
    uint8_t xpdgains[AR5416_NUM_PD_GAINS];
    uint8_t overlap, txgain;
    ULONG reg, offset;
    int i, j, nxpdgains;

    modal = &eep->modalHeader[c->Is2Ghz];

    if (sc->EepromRevision < AR_EEP_MINOR_VER_2)
        overlap = (uint8_t)MS(AR_READ(sc, AR_PHY_TPCRG5), AR_PHY_TPCRG5_PD_GAIN_OVERLAP);
    else
        overlap = modal->pdGainOverlap;

    if ((sc->Flags & ATHN_FLAG_OLPC) && c->Is2Ghz)
        sc->Pdadc = (CHAR)((const struct ar_cal_data_per_freq_olpc*)eep->calPierData2G[0])->vpdPdg[0][0];

    nxpdgains = 0;
    RtlZeroMemory(xpdgains, sizeof(xpdgains));
    for (i = AR5416_PD_GAINS_IN_MASK - 1; i >= 0; i--)
    {
        if (nxpdgains >= AR5416_NUM_PD_GAINS)
            break;
        if (modal->xpdGain & (1 << i))
            xpdgains[nxpdgains++] = (uint8_t)i;
    }
    if (nxpdgains == 0)
    {
        DPRINT1("AR928X: ROM has no PD gain for this band\n");
        nxpdgains = 1;
    }

    reg = AR_READ(sc, AR_PHY_TPCRG1);
    reg = RW(reg, AR_PHY_TPCRG1_NUM_PD_GAIN, nxpdgains - 1);
    reg = RW(reg, AR_PHY_TPCRG1_PD_GAIN_1, xpdgains[0]);
    reg = RW(reg, AR_PHY_TPCRG1_PD_GAIN_2, xpdgains[1]);
    reg = RW(reg, AR_PHY_TPCRG1_PD_GAIN_3, xpdgains[2]);
    AR_WRITE(sc, AR_PHY_TPCRG1, reg);

    for (i = 0; i < AR5416_MAX_CHAINS; i++)
    {
        if (!(sc->TxChainMask & (1 << i)))
            continue;

        if (sc->RxChainMask == 0x5 || sc->TxChainMask == 0x5)
            offset = chainoffset[i];
        else
            offset = i * 0x1000;

        if (sc->Flags & ATHN_FLAG_OLPC)
        {
            AthnOlpcGetPdadcs(sc, c, i, boundaries, pdadcs, &txgain);

            reg = AR_READ(sc, AR_PHY_TX_PWRCTRL6_0);
            reg = RW(reg, AR_PHY_TX_PWRCTRL_ERR_EST_MODE, 3);
            AR_WRITE(sc, AR_PHY_TX_PWRCTRL6_0, reg);

            reg = AR_READ(sc, AR_PHY_TX_PWRCTRL6_1);
            reg = RW(reg, AR_PHY_TX_PWRCTRL_ERR_EST_MODE, 3);
            AR_WRITE(sc, AR_PHY_TX_PWRCTRL6_1, reg);

            reg = AR_READ(sc, AR_PHY_TX_PWRCTRL7);
            reg = RW(reg, AR_PHY_TX_PWRCTRL_INIT_TX_GAIN, txgain);
            AR_WRITE(sc, AR_PHY_TX_PWRCTRL7, reg);

            overlap = 6;
        }
        else
        {
            AthnGetPdadcs5416(sc, c, i, nxpdgains, overlap, boundaries, pdadcs);
        }

        reg = SM(AR_PHY_TPCRG5_PD_GAIN_OVERLAP, overlap);
        reg |= SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_1, boundaries[0]);
        reg |= SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_2, boundaries[1]);
        reg |= SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_3, boundaries[2]);
        reg |= SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_4, boundaries[3]);
        AR_WRITE(sc, AR_PHY_TPCRG5 + offset, reg);

        for (j = 0; j < AR_NUM_PDADC_VALUES; j += 4)
        {
            AR_WRITE(sc, AR_PHY_PDADC_TBL_BASE + offset + j,
                     (ULONG)pdadcs[j + 0] << 0 |
                     (ULONG)pdadcs[j + 1] << 8 |
                     (ULONG)pdadcs[j + 2] << 16 |
                     (ULONG)pdadcs[j + 3] << 24);
        }
    }
}

static
VOID
AthnSetTxPower(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    const struct ar5416_modal_eep_header* modal;
    uint8_t tpow_cck[4], tpow_ofdm[4], tpow_ht20[8];
    SHORT pwroff, power[ATHN_POWER_COUNT];
    SHORT cckinc;
    int i;

    AthnSetPowerCalib(sc, c);

    modal = &eep->modalHeader[c->Is2Ghz];

    RtlZeroMemory(tpow_cck, sizeof(tpow_cck));
    if (c->Is2Ghz)
    {
        AthnGetLegacyTargetPower(c, eep->calTargetPowerCck, AR5416_NUM_2G_CCK_TARGET_POWERS, tpow_cck);
        AthnGetLegacyTargetPower(c, eep->calTargetPower2G, AR5416_NUM_2G_20_TARGET_POWERS, tpow_ofdm);
        AthnGetHtTargetPower(c, eep->calTargetPower2GHT20, AR5416_NUM_2G_20_TARGET_POWERS, tpow_ht20);
    }
    else
    {
        AthnGetLegacyTargetPower(c, eep->calTargetPower5G, AR5416_NUM_5G_20_TARGET_POWERS, tpow_ofdm);
        AthnGetHtTargetPower(c, eep->calTargetPower5GHT20, AR5416_NUM_5G_20_TARGET_POWERS, tpow_ht20);
    }

    cckinc = (sc->Flags & ATHN_FLAG_OLPC) ? -2 : 0;

    RtlZeroMemory(power, sizeof(power));
    power[ATHN_POWER_OFDM6] =
    power[ATHN_POWER_OFDM9] =
    power[ATHN_POWER_OFDM12] =
    power[ATHN_POWER_OFDM18] =
    power[ATHN_POWER_OFDM24] = tpow_ofdm[0];
    power[ATHN_POWER_OFDM36] = tpow_ofdm[1];
    power[ATHN_POWER_OFDM48] = tpow_ofdm[2];
    power[ATHN_POWER_OFDM54] = tpow_ofdm[3];
    power[ATHN_POWER_XR] = tpow_ofdm[0];
    if (c->Is2Ghz)
    {
        power[ATHN_POWER_CCK1_LP] = tpow_cck[0] + cckinc;
        power[ATHN_POWER_CCK2_LP] =
        power[ATHN_POWER_CCK2_SP] = tpow_cck[1] + cckinc;
        power[ATHN_POWER_CCK55_LP] =
        power[ATHN_POWER_CCK55_SP] = tpow_cck[2] + cckinc;
        power[ATHN_POWER_CCK11_LP] =
        power[ATHN_POWER_CCK11_SP] = tpow_cck[3] + cckinc;
    }
    for (i = 0; i < (int)nitems(tpow_ht20); i++)
        power[ATHN_POWER_HT20(i)] = tpow_ht20[i];

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_21)
        pwroff = (CHAR)eep->baseEepHeader.pwrTableOffset;
    else
        pwroff = AR_PWR_TABLE_OFFSET_DB;
    for (i = 0; i < ATHN_POWER_COUNT; i++)
        power[i] -= pwroff * 2;

    for (i = 0; i < ATHN_POWER_COUNT; i++)
    {
        if (power[i] > AR_MAX_RATE_POWER)
            power[i] = AR_MAX_RATE_POWER;
    }

    AthnWriteTxPower(sc, power);

    AR_WRITE(sc, AR_PHY_POWER_TX_SUB,
             (ULONG)(modal->pwrDecreaseFor3Chain & 0x3f) << 6 |
             (ULONG)(modal->pwrDecreaseFor2Chain & 0x3f));
}

static
VOID
AthnSetupHardware(
    _In_ PATHN_ADAPTER sc)
{
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    uint8_t type;

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_19 && eep->baseEepHeader.openLoopPwrCntl)
        sc->Flags |= ATHN_FLAG_OLPC;

    if (AR_SREV_9280_20(sc) && (sc->EepromRevision <= AR_EEP_MINOR_VER_16 || eep->baseEepHeader.fastClk5g))
        sc->Flags |= ATHN_FLAG_FAST_PLL_CLOCK;

    if (AR_SREV_9280_20(sc) && sc->EepromRevision > AR_EEP_MINOR_VER_10 && !eep->baseEepHeader.pwdclkind)
        sc->Flags |= ATHN_FLAG_AN_TOP2_FIXUP;

    sc->RxGain = &ar9280_2_0_rx_gain;
    sc->TxGain = &ar9280_2_0_tx_gain;
    if (!AR_SREV_9280_20(sc))
        return;

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_17)
    {
        type = eep->baseEepHeader.rxGainType;
        if (type == AR5416_EEP_RXGAIN_23DB_BACKOFF)
            sc->RxGain = &ar9280_2_0_rx_gain_23db_backoff;
        else if (type == AR5416_EEP_RXGAIN_13DB_BACKOFF)
            sc->RxGain = &ar9280_2_0_rx_gain_13db_backoff;
    }

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_19 &&
        eep->baseEepHeader.txGainType == AR_EEP_TXGAIN_HIGH_POWER)
    {
        sc->TxGain = &ar9280_2_0_tx_gain_high_power;
    }
}

static
NTSTATUS
AthnSetSynth(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    ULONG phy, reg, ndiv = 0;
    ULONG freq = c->Frequency;

    phy = AR_READ(sc, AR9280_PHY_SYNTH_CONTROL) & ~0x3fffffffu;

    if (c->Is2Ghz)
    {
        phy |= (freq << 16) / 15;
        phy |= AR9280_BMODE | AR9280_FRACMODE;

        reg = AR_READ(sc, AR_PHY_CCK_TX_CTRL);
        if (freq == 2484)
            reg |= AR_PHY_CCK_TX_CTRL_JAPAN;
        else
            reg &= ~AR_PHY_CCK_TX_CTRL_JAPAN;
        AR_WRITE(sc, AR_PHY_CCK_TX_CTRL, reg);
    }
    else
    {
        if (sc->EepromRevision < AR_EEP_MINOR_VER_22 || !sc->Eeprom.baseEepHeader.frac_n_5g)
        {
            if ((freq % 20) == 0)
            {
                ndiv = (freq * 3) / 60;
                phy |= SM(AR9280_AMODE_REFSEL, 3);
            }
            else if ((freq % 10) == 0)
            {
                ndiv = (freq * 6) / 60;
                phy |= SM(AR9280_AMODE_REFSEL, 2);
            }
        }

        if (ndiv != 0)
        {
            phy |= (ndiv & 0x1ff) << 17;
            phy |= (ndiv & ~0x1ffu) * 2;
        }
        else
        {
            phy |= (freq << 15) / 15;
            phy |= AR9280_FRACMODE;

            reg = AR_READ(sc, AR_AN_SYNTH9);
            reg = RW(reg, AR_AN_SYNTH9_REFDIVA, 1);
            AR_WRITE(sc, AR_AN_SYNTH9, reg);
        }
    }

    AR_WRITE_BARRIER(sc);
    AR_WRITE(sc, AR9280_PHY_SYNTH_CONTROL, phy);
    AR_WRITE_BARRIER(sc);
    return STATUS_SUCCESS;
}

static
VOID
AthnInitFromRom(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    static const ULONG chainoffset[] = { 0x0000, 0x2000, 0x1000 };
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    const struct ar5416_modal_eep_header* modal;
    ULONG reg, offset;
    uint8_t txRxAtten;
    ULONG i;

    modal = &eep->modalHeader[c->Is2Ghz];

    AR_WRITE(sc, AR_PHY_SWITCH_COM, modal->antCtrlCommon);

    for (i = 0; i < AR9280_MAX_CHAINS; i++)
    {
        if (sc->RxChainMask == 0x5 || sc->TxChainMask == 0x5)
            offset = chainoffset[i];
        else
            offset = i * 0x1000;

        AR_WRITE(sc, AR_PHY_SWITCH_CHAIN_0 + offset, modal->antCtrlChain[i]);

        reg = AR_READ(sc, AR_PHY_TIMING_CTRL4_0 + offset);
        reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_I_COFF, modal->iqCalICh[i]);
        reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_Q_COFF, modal->iqCalQCh[i]);
        AR_WRITE(sc, AR_PHY_TIMING_CTRL4_0 + offset, reg);

        if (sc->EepromRevision >= AR_EEP_MINOR_VER_3)
        {
            reg = AR_READ(sc, AR_PHY_GAIN_2GHZ + offset);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN1_MARGIN, modal->bswMargin[i]);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN1_DB, modal->bswAtten[i]);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN2_MARGIN, modal->xatten2Margin[i]);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN2_DB, modal->xatten2Db[i]);
            AR_WRITE(sc, AR_PHY_GAIN_2GHZ + offset, reg);
            txRxAtten = modal->txRxAttenCh[i];
        }
        else
        {
            txRxAtten = c->Is2Ghz ? 23 : 44;
        }

        reg = AR_READ(sc, AR_PHY_RXGAIN + offset);
        reg = RW(reg, AR9280_PHY_RXGAIN_TXRX_ATTEN, txRxAtten);
        reg = RW(reg, AR9280_PHY_RXGAIN_TXRX_MARGIN, modal->rxTxMarginCh[i]);
        AR_WRITE(sc, AR_PHY_RXGAIN + offset, reg);
    }

    if (c->Is2Ghz)
    {
        reg = AR_READ(sc, AR_AN_RF2G1_CH0);
        reg = RW(reg, AR_AN_RF2G1_CH0_OB, modal->ob);
        reg = RW(reg, AR_AN_RF2G1_CH0_DB, modal->db);
        AR_WRITE(sc, AR_AN_RF2G1_CH0, reg);
        AR_WRITE_BARRIER(sc);
        DELAY(100);

        reg = AR_READ(sc, AR_AN_RF2G1_CH1);
        reg = RW(reg, AR_AN_RF2G1_CH1_OB, modal->ob_ch1);
        reg = RW(reg, AR_AN_RF2G1_CH1_DB, modal->db_ch1);
        AR_WRITE(sc, AR_AN_RF2G1_CH1, reg);
        AR_WRITE_BARRIER(sc);
        DELAY(100);
    }
    else
    {
        reg = AR_READ(sc, AR_AN_RF5G1_CH0);
        reg = RW(reg, AR_AN_RF5G1_CH0_OB5, modal->ob);
        reg = RW(reg, AR_AN_RF5G1_CH0_DB5, modal->db);
        AR_WRITE(sc, AR_AN_RF5G1_CH0, reg);
        AR_WRITE_BARRIER(sc);
        DELAY(100);

        reg = AR_READ(sc, AR_AN_RF5G1_CH1);
        reg = RW(reg, AR_AN_RF5G1_CH1_OB5, modal->ob_ch1);
        reg = RW(reg, AR_AN_RF5G1_CH1_DB5, modal->db_ch1);
        AR_WRITE(sc, AR_AN_RF5G1_CH1, reg);
        AR_WRITE_BARRIER(sc);
        DELAY(100);
    }

    reg = AR_READ(sc, AR_AN_TOP2);
    reg = RW(reg, AR_AN_TOP2_XPABIAS_LVL, modal->xpaBiasLvl);
    if (modal->flagBits & AR5416_EEP_FLAG_LOCALBIAS)
        reg |= AR_AN_TOP2_LOCALBIAS;
    else
        reg &= ~AR_AN_TOP2_LOCALBIAS;
    AR_WRITE(sc, AR_AN_TOP2, reg);
    AR_WRITE_BARRIER(sc);
    DELAY(100);

    reg = AR_READ(sc, AR_PHY_XPA_CFG);
    if (modal->flagBits & AR5416_EEP_FLAG_FORCEXPAON)
        reg |= AR_PHY_FORCE_XPA_CFG;
    else
        reg &= ~AR_PHY_FORCE_XPA_CFG;
    AR_WRITE(sc, AR_PHY_XPA_CFG, reg);

    reg = AR_READ(sc, AR_PHY_SETTLING);
    reg = RW(reg, AR_PHY_SETTLING_SWITCH, modal->switchSettling);
    AR_WRITE(sc, AR_PHY_SETTLING, reg);

    reg = AR_READ(sc, AR_PHY_DESIRED_SZ);
    reg = RW(reg, AR_PHY_DESIRED_SZ_ADC, modal->adcDesiredSize);
    AR_WRITE(sc, AR_PHY_DESIRED_SZ, reg);

    reg = SM(AR_PHY_RF_CTL4_TX_END_XPAA_OFF, modal->txEndToXpaOff);
    reg |= SM(AR_PHY_RF_CTL4_TX_END_XPAB_OFF, modal->txEndToXpaOff);
    reg |= SM(AR_PHY_RF_CTL4_FRAME_XPAA_ON, modal->txFrameToXpaOn);
    reg |= SM(AR_PHY_RF_CTL4_FRAME_XPAB_ON, modal->txFrameToXpaOn);
    AR_WRITE(sc, AR_PHY_RF_CTL4, reg);

    reg = AR_READ(sc, AR_PHY_RF_CTL3);
    reg = RW(reg, AR_PHY_TX_END_TO_A2_RX_ON, modal->txEndToRxOn);
    AR_WRITE(sc, AR_PHY_RF_CTL3, reg);

    reg = AR_READ(sc, AR_PHY_CCA(0));
    reg = RW(reg, AR9280_PHY_CCA_THRESH62, modal->thresh62);
    AR_WRITE(sc, AR_PHY_CCA(0), reg);

    reg = AR_READ(sc, AR_PHY_EXT_CCA0);
    reg = RW(reg, AR_PHY_EXT_CCA0_THRESH62, modal->thresh62);
    AR_WRITE(sc, AR_PHY_EXT_CCA0, reg);

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_2)
    {
        reg = AR_READ(sc, AR_PHY_RF_CTL2);
        reg = RW(reg, AR_PHY_TX_END_DATA_START, modal->txFrameToDataStart);
        reg = RW(reg, AR_PHY_TX_END_PA_ON, modal->txFrameToPaOn);
        AR_WRITE(sc, AR_PHY_RF_CTL2, reg);
    }

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_19)
    {
        reg = AR_READ(sc, AR_PHY_CCK_TX_CTRL);
        reg = RW(reg, AR_PHY_CCK_TX_CTRL_TX_DAC_SCALE_CCK, MS(modal->miscBits, AR5416_EEP_MISC_TX_DAC_SCALE_CCK));
        AR_WRITE(sc, AR_PHY_CCK_TX_CTRL, reg);
    }

    if (AR_SREV_9280_20(sc) && sc->EepromRevision >= AR_EEP_MINOR_VER_20)
    {
        reg = AR_READ(sc, AR_AN_TOP1);
        if (eep->baseEepHeader.dacLpMode && (c->Is2Ghz || !eep->baseEepHeader.dacHiPwrMode_5G))
            reg |= AR_AN_TOP1_DACLPMODE;
        else
            reg &= ~AR_AN_TOP1_DACLPMODE;
        AR_WRITE(sc, AR_AN_TOP1, reg);
        AR_WRITE_BARRIER(sc);
        DELAY(100);

        reg = AR_READ(sc, AR_PHY_FRAME_CTL);
        reg = RW(reg, AR_PHY_FRAME_CTL_TX_CLIP, MS(modal->miscBits, AR5416_EEP_MISC_TX_CLIP));
        AR_WRITE(sc, AR_PHY_FRAME_CTL, reg);

        reg = AR_READ(sc, AR_PHY_TX_PWRCTRL9);
        reg = RW(reg, AR_PHY_TX_DESIRED_SCALE_CCK, eep->baseEepHeader.desiredScaleCCK);
        AR_WRITE(sc, AR_PHY_TX_PWRCTRL9, reg);
    }
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnSpurMitigate(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    const struct ar_spur_chan* spurchans;
    int spur = 0, bin, spur_delta_phase, spur_freq_sd;
    int i;

    AR_CLRBITS(sc, AR_PHY_FORCE_CLKEN_CCK, AR_PHY_FORCE_CLKEN_CCK_MRC_MUX);

    spurchans = sc->Eeprom.modalHeader[c->Is2Ghz].spurChans;
    for (i = 0; i < AR_EEPROM_MODAL_SPURS; i++)
    {
        spur = spurchans[i].spurChan;
        if (spur == AR_NO_SPUR)
            return;
        spur /= 10;
        spur += c->Is2Ghz ? AR_BASE_FREQ_2GHZ : AR_BASE_FREQ_5GHZ;
        spur -= (int)c->Frequency;
        if (AthnAbs(spur) < 10)
            break;
    }
    if (i == AR_EEPROM_MODAL_SPURS)
        return;

    AR_SETBITS(sc, AR_PHY_TIMING_CTRL4_0,
               AR_PHY_TIMING_CTRL4_ENABLE_SPUR_RSSI |
               AR_PHY_TIMING_CTRL4_ENABLE_SPUR_FILTER |
               AR_PHY_TIMING_CTRL4_ENABLE_CHAN_MASK |
               AR_PHY_TIMING_CTRL4_ENABLE_PILOT_MASK);

    AR_WRITE(sc, AR_PHY_SPUR_REG,
             AR_PHY_SPUR_REG_MASK_RATE_CNTL |
             AR_PHY_SPUR_REG_ENABLE_MASK_PPM |
             AR_PHY_SPUR_REG_MASK_RATE_SELECT |
             AR_PHY_SPUR_REG_ENABLE_VIT_SPUR_RSSI |
             SM(AR_PHY_SPUR_REG_SPUR_RSSI_THRESH, AR_SPUR_RSSI_THRESH));

    spur_delta_phase = (spur * 524288) / 10;
    spur_freq_sd = c->Is2Ghz ? (spur * 2048) / 44 : (spur * 2048) / 40;

    AR_WRITE(sc, AR_PHY_TIMING11,
             AR_PHY_TIMING11_USE_SPUR_IN_AGC |
             SM(AR_PHY_TIMING11_SPUR_FREQ_SD, spur_freq_sd) |
             SM(AR_PHY_TIMING11_SPUR_DELTA_PHASE, spur_delta_phase));
    AR_WRITE(sc, AR_PHY_SFCORR_EXT, SM(AR_PHY_SFCORR_SPUR_SUBCHNL_SD, 0));
    AR_WRITE_BARRIER(sc);

    bin = spur * 320;
    AthnSetViterbiMask(sc, bin);
}

static
VOID
AthnResetGain(
    _In_ PATHN_ADAPTER sc,
    _In_ const struct athn_gain* prog,
    _In_ PCATHN_CHANNEL c)
{
    const uint32_t* pvals = c->Is2Ghz ? prog->vals_2g : prog->vals_5g;
    int i;

    for (i = 0; i < prog->nregs; i++)
        AR_WRITE(sc, prog->regs[i], pvals[i]);
}

static
VOID
AthnOlpcInit(
    _In_ PATHN_ADAPTER sc)
{
    ULONG reg;
    ULONG i;

    for (i = 0; i < AR9280_TX_GAIN_TABLE_SIZE; i++)
    {
        reg = AR_READ(sc, AR_PHY_TX_GAIN_TBL(i));
        sc->TxGainTable[i] = (CHAR)MS(reg, AR_PHY_TX_GAIN);
    }
    sc->TempCompensation = 0;
}

static
VOID
AthnOlpcTempCompensation(
    _In_ PATHN_ADAPTER sc)
{
    const struct ar5416_eeprom* eep = &sc->Eeprom;
    CHAR pdadc, txgain, tcomp;
    ULONG reg;
    ULONG i;

    reg = AR_READ(sc, AR_PHY_TX_PWRCTRL4);
    pdadc = (CHAR)MS(reg, AR_PHY_TX_PWRCTRL_PD_AVG_OUT);
    if (sc->Pdadc == 0 || pdadc == 0)
        return;

    if (sc->EepromRevision >= AR_EEP_MINOR_VER_20 && eep->baseEepHeader.dacHiPwrMode_5G)
        tcomp = (CHAR)((pdadc - sc->Pdadc + 4) / 8);
    else
        tcomp = (CHAR)((pdadc - sc->Pdadc + 5) / 10);

    if (tcomp == sc->TempCompensation)
        return;
    sc->TempCompensation = tcomp;

    for (i = 0; i < AR9280_TX_GAIN_TABLE_SIZE; i++)
    {
        txgain = (CHAR)(sc->TxGainTable[i] - tcomp);
        if (txgain < 0)
            txgain = 0;
        reg = AR_READ(sc, AR_PHY_TX_GAIN_TBL(i));
        reg = RW(reg, AR_PHY_TX_GAIN, (ULONG)txgain);
        AR_WRITE(sc, AR_PHY_TX_GAIN_TBL(i), reg);
    }
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnWriteIni(
    _In_ PATHN_ADAPTER sc,
    _In_ int Count,
    _In_reads_(Count) const uint16_t* Registers,
    _In_reads_(Count) const uint32_t* Values,
    _In_ BOOLEAN FixTop2)
{
    ULONG Value;
    int i;

    for (i = 0; i < Count; i++)
    {
        Value = Values[i];
        if (FixTop2 && Registers[i] == AR_AN_TOP2 && (sc->Flags & ATHN_FLAG_AN_TOP2_FIXUP))
            Value &= ~AR_AN_TOP2_PWDCLKIND;
        AR_WRITE(sc, Registers[i], Value);
        if (AR_IS_ANALOG_REG(Registers[i]))
        {
            AR_WRITE_BARRIER(sc);
            DELAY(100);
        }
        if ((i & 0x1f) == 0)
            DELAY(1);
    }
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnHwInit(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    const struct athn_ini* ini = sc->Ini;
    ULONG reg;

    AR_WRITE(sc, AR_PHY(0), 0x00000007);
    AR_WRITE(sc, AR_PHY_ADC_SERIAL_CTL, AR_PHY_SEL_EXTERNAL_RADIO);
    AR_WRITE(sc, AR_PHY_ADC_SERIAL_CTL, AR_PHY_SEL_INTERNAL_ADDAC);

    AthnWriteIni(sc, ini->nregs, ini->regs, c->Is2Ghz ? ini->vals_2g20 : ini->vals_5g20, TRUE);
    AthnResetGain(sc, sc->RxGain, c);
    AthnResetGain(sc, sc->TxGain, c);
    AR_WRITE_BARRIER(sc);

    AthnWriteIni(sc, ini->ncmregs, ini->cmregs, ini->cmvals, FALSE);

    if (!c->Is2Ghz && (sc->Flags & ATHN_FLAG_FAST_PLL_CLOCK))
        AthnWriteIni(sc, ini->nfastregs, ini->fastregs, ini->fastvals_5g20, FALSE);

    AR_SETBITS(sc, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);

    reg = AR_READ(sc, AR_PCU_MISC_MODE2);
    reg &= ~AR_PCU_MISC_MODE2_HWWAR1;
    AR_WRITE(sc, AR_PCU_MISC_MODE2, reg);
    AR_WRITE_BARRIER(sc);

    AthnSetPhy(sc);
    AthnInitChains(sc);

    if (sc->Flags & ATHN_FLAG_OLPC)
    {
        sc->OlpcTime = KeQueryInterruptTime();
        AthnOlpcInit(sc);
    }

    AthnSetTxPower(sc, c);
}

static
BOOLEAN
AthnTxQueuePending(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG qid)
{
    return MS(AR_READ(sc, AR_QSTS(qid)), AR_Q_STS_PEND_FR_CNT) != 0 ||
           (AR_READ(sc, AR_Q_TXE) & (1u << qid)) != 0;
}

static
VOID
AthnStopTxQueue(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG qid)
{
    ULONG tsflo;
    int ntries, i;

    AR_WRITE(sc, AR_Q_TXD, 1u << qid);
    for (ntries = 0; ntries < 40; ntries++)
    {
        if (!AthnTxQueuePending(sc, qid))
            break;
        DELAY(100);
    }

    if (ntries == 40)
    {
        for (i = 0; i < 2; i++)
        {
            tsflo = AR_READ(sc, AR_TSF_L32) / 1024;
            AR_WRITE(sc, AR_QUIET2, SM(AR_QUIET2_QUIET_DUR, 10));
            AR_WRITE(sc, AR_QUIET_PERIOD, 100);
            AR_WRITE(sc, AR_NEXT_QUIET_TIMER, tsflo);
            AR_SETBITS(sc, AR_TIMER_MODE, AR_QUIET_TIMER_EN);
            if (AR_READ(sc, AR_TSF_L32) / 1024 == tsflo)
                break;
        }
        AR_SETBITS(sc, AR_DIAG_SW, AR_DIAG_FORCE_CH_IDLE_HIGH);
        AR_WRITE_BARRIER(sc);
        DELAY(200);
        AR_CLRBITS(sc, AR_TIMER_MODE, AR_QUIET_TIMER_EN);
        AR_WRITE_BARRIER(sc);
        for (ntries = 0; ntries < 40; ntries++)
        {
            if (!AthnTxQueuePending(sc, qid))
                break;
            DELAY(100);
        }
        AR_CLRBITS(sc, AR_DIAG_SW, AR_DIAG_FORCE_CH_IDLE_HIGH);
    }

    AR_WRITE(sc, AR_Q_TXD, 0);
    AR_WRITE_BARRIER(sc);
}

VOID
AthnStopTxDma(
    _In_ PATHN_ADAPTER sc)
{
    ULONG qid;

    for (qid = 0; qid < ATHN_QID_COUNT; qid++)
        AthnStopTxQueue(sc, qid);
}

NTSTATUS
AthnStopRxDma(
    _In_ PATHN_ADAPTER sc)
{
    int ntries;

    AR_WRITE(sc, AR_CR, AR_CR_RXD);
    for (ntries = 0; ntries < 100; ntries++)
    {
        if (!(AR_READ(sc, AR_CR) & AR_CR_RXE(sc)))
            return STATUS_SUCCESS;
        DELAY(100);
    }

    DPRINT1("AR928X: Rx DMA failed to stop\n");
    return STATUS_IO_TIMEOUT;
}

VOID
AthnIncreaseTxTriggerLevel(
    _In_ PATHN_ADAPTER sc)
{
    ULONG reg, ftrig;

    reg = AR_READ(sc, AR_TXCFG);
    ftrig = MS(reg, AR_TXCFG_FTRIG);
    if (ftrig == 0x3f)
        return;

    reg = RW(reg, AR_TXCFG_FTRIG, ftrig + 1);
    AR_WRITE(sc, AR_TXCFG, reg);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnInitDma(
    _In_ PATHN_ADAPTER sc)
{
    ULONG reg;

    AR_SETBITS(sc, AR_AHB_MODE, AR_AHB_PREFETCH_RD_EN);

    reg = AR_READ(sc, AR_TXCFG);
    reg = RW(reg, AR_TXCFG_DMASZ, AR_DMASZ_128B);
    reg = RW(reg, AR_TXCFG_FTRIG, AR_TXCFG_FTRIG_512B);
    AR_WRITE(sc, AR_TXCFG, reg);

    reg = AR_READ(sc, AR_RXCFG);
    reg = RW(reg, AR_RXCFG_DMASZ, AR_DMASZ_128B);
    AR_WRITE(sc, AR_RXCFG, reg);

    AR_WRITE(sc, AR_RXFIFO_CFG, 512);
    AR_WRITE(sc, AR_PCU_TXBUF_CTRL, AR_PCU_TXBUF_CTRL_USABLE_SIZE);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnInitTxQueues(
    _In_ PATHN_ADAPTER sc)
{
    ULONG qid;

    for (qid = 0; qid < ATHN_QID_COUNT; qid++)
    {
        AR_WRITE(sc, AR_DRETRY_LIMIT(qid),
                 SM(AR_D_RETRY_LIMIT_STA_SH, 32) |
                 SM(AR_D_RETRY_LIMIT_STA_LG, 32) |
                 SM(AR_D_RETRY_LIMIT_FR_SH, 10));
        AR_WRITE(sc, AR_QMISC(qid), AR_Q_MISC_DCU_EARLY_TERM_REQ);
        AR_WRITE(sc, AR_DMISC(qid),
                 SM(AR_D_MISC_BKOFF_THRESH, 2) |
                 AR_D_MISC_CW_BKOFF_EN |
                 AR_D_MISC_FRAG_WAIT_EN);
    }

    AR_SETBITS(sc, AR_QMISC(ATHN_QID_BEACON),
               AR_Q_MISC_FSP_DBA_GATED | AR_Q_MISC_BEACON_USE | AR_Q_MISC_CBR_INCR_DIS1);
    AR_SETBITS(sc, AR_DMISC(ATHN_QID_BEACON),
               SM(AR_D_MISC_ARB_LOCKOUT_CNTRL, AR_D_MISC_ARB_LOCKOUT_CNTRL_GLOBAL) |
               AR_D_MISC_BEACON_USE |
               AR_D_MISC_POST_FR_BKOFF_DIS);
    AR_WRITE(sc, AR_DLCL_IFS(ATHN_QID_BEACON),
             SM(AR_D_LCL_IFS_CWMIN, 0) | SM(AR_D_LCL_IFS_CWMAX, 0) | SM(AR_D_LCL_IFS_AIFS, 1));

    AR_SETBITS(sc, AR_QMISC(ATHN_QID_CAB),
               AR_Q_MISC_FSP_DBA_GATED | AR_Q_MISC_CBR_INCR_DIS1 | AR_Q_MISC_CBR_INCR_DIS0);
    AR_SETBITS(sc, AR_DMISC(ATHN_QID_CAB),
               SM(AR_D_MISC_ARB_LOCKOUT_CNTRL, AR_D_MISC_ARB_LOCKOUT_CNTRL_GLOBAL));
    AR_SETBITS(sc, AR_QMISC(ATHN_QID_PSPOLL), AR_Q_MISC_CBR_INCR_DIS1);
    AR_SETBITS(sc, AR_DMISC(ATHN_QID_UAPSD), AR_D_MISC_POST_FR_BKOFF_DIS);

    AR_WRITE(sc, AR_IMR_S0, 0x00ff0000);
    AR_WRITE(sc, AR_IMR_S1, 0x00df0000);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnSetOpmode(
    _In_ PATHN_ADAPTER sc)
{
    ULONG reg = AR_READ(sc, AR_STA_ID1);

    reg &= ~(AR_STA_ID1_ADHOC | AR_STA_ID1_STA_AP);
    reg |= AR_STA_ID1_KSRCH_MODE;
    AR_WRITE(sc, AR_STA_ID1, reg);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnInitQos(
    _In_ PATHN_ADAPTER sc)
{
    AR_WRITE(sc, AR_MIC_QOS_CONTROL, 0x100aa);
    AR_WRITE(sc, AR_MIC_QOS_SELECT, 0x3210);
    AR_WRITE(sc, AR_QOS_NO_ACK,
             SM(AR_QOS_NO_ACK_TWO_BIT, 2) | SM(AR_QOS_NO_ACK_BIT_OFF, 5) | SM(AR_QOS_NO_ACK_BYTE_OFF, 0));
    AR_WRITE(sc, AR_TXOP_X, AR_TXOP_X_VAL);
    AR_WRITE(sc, AR_TXOP_0_3, 0xffffffff);
    AR_WRITE(sc, AR_TXOP_4_7, 0xffffffff);
    AR_WRITE(sc, AR_TXOP_8_11, 0xffffffff);
    AR_WRITE(sc, AR_TXOP_12_15, 0xffffffff);
    AR_WRITE_BARRIER(sc);
}

static
ULONG
AthnClockRate(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    if (!c->Is2Ghz)
        return (sc->Flags & ATHN_FLAG_FAST_PLL_CLOCK) ? AR_CLOCK_RATE_FAST_5GHZ_OFDM : AR_CLOCK_RATE_5GHZ_OFDM;

    return AR_CLOCK_RATE_2GHZ_OFDM;
}

static
VOID
AthnSetTiming(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    ULONG ClockRate = AthnClockRate(sc, c);
    ULONG Sifs = c->Is2Ghz ? ATHN_DUR_DS_SIFS : 16;
    ULONG Slot = c->Is2Ghz ? ATHN_DUR_DS_SLOT : ATHN_DUR_DS_SHSLOT;
    ULONG AckTimeout, CtsTimeout, reg;

    AR_WRITE(sc, AR_D_GBL_IFS_SIFS, (Sifs - 2) * ClockRate);
    AR_WRITE(sc, AR_D_GBL_IFS_SLOT, Slot * ClockRate);

    AckTimeout = Sifs + Slot;
    if (c->Is2Ghz)
        AckTimeout += 64 - Sifs - Slot;
    CtsTimeout = AckTimeout;
    if (c->Is2Ghz)
        CtsTimeout += 48 - Sifs - Slot;

    reg = AR_READ(sc, AR_TIME_OUT);
    reg = RW(reg, AR_TIME_OUT_ACK, AckTimeout * ClockRate);
    reg = RW(reg, AR_TIME_OUT_CTS, CtsTimeout * ClockRate);
    AR_WRITE(sc, AR_TIME_OUT, reg);

    reg = AR_READ(sc, AR_USEC);
    reg = RW(reg, AR_USEC_USEC, ClockRate - 1);
    AR_WRITE(sc, AR_USEC, reg);
    AR_WRITE_BARRIER(sc);
}

static
NTSTATUS
AthnInitCalib(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    int ntries;

    AR_CLRBITS(sc, AR_PHY_ADC_CTL, AR_PHY_ADC_CTL_OFF_PWDADC);
    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_FLTR_CAL);
    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_CAL);

    for (ntries = 0; ntries < 10000; ntries++)
    {
        if (!(AR_READ(sc, AR_PHY_AGC_CONTROL) & AR_PHY_AGC_CONTROL_CAL))
            break;
        DELAY(10);
    }
    if (ntries == 10000)
        return STATUS_IO_TIMEOUT;

    AR_SETBITS(sc, AR_PHY_ADC_CTL, AR_PHY_ADC_CTL_OFF_PWDADC);
    AR_CLRBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_FLTR_CAL);

    AR_SETBITS(sc, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);
    AR_WRITE_BARRIER(sc);

    sc->SupportedCalibrations = ATHN_CAL_IQ;
    if (!c->Is2Ghz)
        sc->SupportedCalibrations |= ATHN_CAL_ADC_GAIN | ATHN_CAL_ADC_DC;
    sc->PendingCalibrations = 0;
    sc->IqCalibrationTime = KeQueryInterruptTime();

    return STATUS_SUCCESS;
}

static
VOID
AthnSetRxFilter(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG Filter)
{
    AR_WRITE(sc, AR_RX_FILTER, Filter);
    AR_WRITE(sc, AR_PHY_ERR, 0);
    AR_CLRBITS(sc, AR_RXCFG, AR_RXCFG_ZLFDMA);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnResetKey(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG Entry)
{
    AR_WRITE(sc, AR_KEYTABLE_KEY0(Entry), 0);
    AR_WRITE(sc, AR_KEYTABLE_KEY1(Entry), 0);
    AR_WRITE(sc, AR_KEYTABLE_KEY2(Entry), 0);
    AR_WRITE(sc, AR_KEYTABLE_KEY3(Entry), 0);
    AR_WRITE(sc, AR_KEYTABLE_KEY4(Entry), 0);
    AR_WRITE(sc, AR_KEYTABLE_TYPE(Entry), AR_KEYTABLE_TYPE_CLR);
    AR_WRITE(sc, AR_KEYTABLE_MAC0(Entry), 0);
    AR_WRITE(sc, AR_KEYTABLE_MAC1(Entry), 0);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnRxStart(
    _In_ PATHN_ADAPTER sc)
{
    ULONG Filter;

    AthnRxEnable(sc);

    Filter = AR_RX_FILTER_UCAST | AR_RX_FILTER_BCAST | AR_RX_FILTER_MCAST | AR_RX_FILTER_BEACON;
    AthnSetRxFilter(sc, Filter);

    AR_WRITE(sc, AR_BSSMSKL, 0xffffffff);
    AR_WRITE(sc, AR_BSSMSKU, 0xffff);
    AthnSetOpmode(sc);

    AR_WRITE(sc, AR_MCAST_FIL0, 0xffffffff);
    AR_WRITE(sc, AR_MCAST_FIL1, 0xffffffff);
    AR_WRITE(sc, AR_FILT_OFDM, 0);
    AR_WRITE(sc, AR_FILT_CCK, 0);
    AR_WRITE(sc, AR_MIBC, 0);
    AR_WRITE(sc, AR_PHY_ERR_MASK_1, AR_PHY_ERR_OFDM_TIMING);
    AR_WRITE(sc, AR_PHY_ERR_MASK_2, AR_PHY_ERR_CCK_TIMING);
    AR_WRITE(sc, AR_PHY_ERR_1, 0);
    AR_WRITE(sc, AR_PHY_ERR_2, 0);

    AR_SETBITS(sc, AR_DIAG_SW, AR_DIAG_ENCRYPT_DIS | AR_DIAG_DECRYPT_DIS);
    AR_CLRBITS(sc, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);
    AR_WRITE_BARRIER(sc);
}

static
VOID
AthnStopReceive(
    _In_ PATHN_ADAPTER sc)
{
    AR_SETBITS(sc, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);
    AR_WRITE(sc, AR_MIBC, AR_MIBC_FMC);
    AR_WRITE(sc, AR_MIBC, AR_MIBC_CMC);
    AR_WRITE(sc, AR_FILT_OFDM, 0);
    AR_WRITE(sc, AR_FILT_CCK, 0);
    AR_WRITE_BARRIER(sc);
    AthnSetRxFilter(sc, 0);
    (VOID)AthnStopRxDma(sc);
}

static
NTSTATUS
AthnHwReset(
    _In_ PATHN_ADAPTER sc,
    _In_ PCATHN_CHANNEL c)
{
    ULONG reg, def_ant, sta_id1, cfg_led, tsflo = 0, tsfhi = 0;
    NTSTATUS Status;
    ULONG i;

    AthnAssertHardwareOwned(sc);

    Status = AthnSetPowerAwake(sc);
    if (!NT_SUCCESS(Status))
        return Status;

    def_ant = AR_READ(sc, AR_DEF_ANTENNA);
    if (def_ant == 0)
        def_ant = 1;
    sta_id1 = AR_READ(sc, AR_STA_ID1) & AR_STA_ID1_BASE_RATE_11B;
    cfg_led = AR_READ(sc, AR_CFG_LED) &
              (AR_CFG_LED_ASSOC_CTL_M | AR_CFG_LED_MODE_SEL_M | AR_CFG_LED_BLINK_THRESH_SEL_M | AR_CFG_LED_BLINK_SLOW);

    AthnDisablePhy(sc);

    if (sc->Flags & ATHN_FLAG_OLPC)
    {
        tsfhi = AR_READ(sc, AR_TSF_U32);
        tsflo = AR_READ(sc, AR_TSF_L32);
        Status = AthnResetPowerOn(sc);
    }
    else
    {
        Status = AthnReset(sc, FALSE);
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("AR928X: could not reset chip 0x%08lx\n", Status);
        return Status;
    }

    Status = AthnSetPowerAwake(sc);
    if (!NT_SUCCESS(Status))
        return Status;

    AthnInitPll(sc, c);
    AthnSetRfMode(sc, c);

    if (sc->Flags & ATHN_FLAG_RFSILENT)
    {
        BOOLEAN On = AthnGpioRead(sc, sc->RfSilentPin);

        if (sc->Flags & ATHN_FLAG_RFSILENT_REVERSED)
            On = !On;
        if (!On)
        {
            DPRINT1("AR928X: radio is disabled by the hardware switch\n");
            return STATUS_DEVICE_POWERED_OFF;
        }
    }

    if (sc->Flags & ATHN_FLAG_OLPC)
    {
        AR_WRITE(sc, AR_TSF_L32, tsflo);
        AR_WRITE(sc, AR_TSF_U32, tsfhi);
    }

    AR_SETBITS(sc, AR_GPIO_INPUT_EN_VAL, AR_GPIO_JTAG_DISABLE);

    AthnHwInit(sc, c);

    if (AR_SREV_9280_20_OR_LATER(sc))
    {
        reg = AR_READ(sc, AR_AES_MUTE_MASK1);
        reg = RW(reg, AR_AES_MUTE_MASK1_FC0_MGMT, 0xff);
        reg = RW(reg, AR_AES_MUTE_MASK1_FC1_MGMT, ~(ULONG)(ATHN_FC1_RETRY | ATHN_FC1_PWR_MGT | ATHN_FC1_MORE_DATA));
        AR_WRITE(sc, AR_AES_MUTE_MASK1, reg);
    }

    AthnSetDeltaSlope(sc, c);
    AthnSpurMitigate(sc, c);
    AthnInitFromRom(sc, c);

    AR_WRITE(sc, AR_STA_ID0, LE_READ_4(&sc->CurrentAddress[0]));
    AR_WRITE(sc, AR_STA_ID1, LE_READ_2(&sc->CurrentAddress[4]) | sta_id1 | AR_STA_ID1_RTS_USE_DEF | AR_STA_ID1_CRPT_MIC_ENABLE);
    AthnSetOpmode(sc);
    AR_WRITE(sc, AR_BSSMSKL, 0xffffffff);
    AR_WRITE(sc, AR_BSSMSKU, 0xffff);
    AR_WRITE(sc, AR_DEF_ANTENNA, def_ant);
    AR_WRITE(sc, AR_BSS_ID0, 0);
    AR_WRITE(sc, AR_BSS_ID1, 0);
    AR_WRITE(sc, AR_ISR, 0xffffffff);
    AR_WRITE(sc, AR_RSSI_THR, SM(AR_RSSI_THR_BM_THR, 7));

    Status = AthnSetSynth(sc, c);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < AR_NUM_DCU; i++)
        AR_WRITE(sc, AR_DQCUMASK(i), 1u << i);

    AthnInitTxQueues(sc);

    sc->InterruptMask = AR_IMR_TXDESC | AR_IMR_TXEOL |
                        AR_IMR_RXERR | AR_IMR_RXEOL | AR_IMR_RXORN |
                        AR_IMR_RXMINTR | AR_IMR_RXINTM |
                        AR_IMR_GENTMR | AR_IMR_BCNMISC;
    AR_WRITE(sc, AR_IMR, sc->InterruptMask);
    AR_SETBITS(sc, AR_IMR_S2, AR_IMR_S2_GTT);
    AR_WRITE(sc, AR_INTR_SYNC_CAUSE, 0xffffffff);
    sc->SyncInterruptMask = AR_INTR_SYNC_DEFAULT;
    AR_WRITE(sc, AR_INTR_SYNC_ENABLE, sc->SyncInterruptMask);
    AR_WRITE(sc, AR_INTR_SYNC_MASK, 0);

    AthnInitQos(sc);
    AR_SETBITS(sc, AR_PCU_MISC, AR_PCU_MIC_NEW_LOC_ENA);
    AthnSetTiming(sc, c);
    AR_SETBITS(sc, AR_STA_ID1, AR_STA_ID1_PRESERVE_SEQNUM);

    AthnInitDma(sc);
    AR_WRITE(sc, AR_OBS, 8);
    AR_WRITE(sc, AR_RIMT, SM(AR_RIMT_FIRST, 2000) | SM(AR_RIMT_LAST, 500));
    AR_WRITE(sc, AR_TIMT, SM(AR_TIMT_FIRST, 2000) | SM(AR_TIMT_LAST, 500));
    AR_WRITE(sc, AR_MIRT, SM(AR_MIRT_RATE_THRES, 2000));

    AthnInitBaseband(sc);

    Status = AthnInitCalib(sc, c);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("AR928X: could not initialize calibration 0x%08lx\n", Status);
        return Status;
    }
    sc->NfCalibrationPending = FALSE;
    sc->NfCalibrationTime = KeQueryInterruptTime();

    AthnSetRxChains(sc);
    AR_WRITE(sc, AR_CFG_LED, cfg_led | AR_CFG_SCLK_32KHZ);
    AR_WRITE_BARRIER(sc);
    return STATUS_SUCCESS;
}

VOID
AthnEnableInterrupts(
    _In_ PATHN_ADAPTER sc)
{
    ULONG mask2;

    AthnDisableInterrupts(sc);

    AR_WRITE(sc, AR_IMR, sc->InterruptMask);
    mask2 = AR_READ(sc, AR_IMR_S2);
    mask2 &= ~(AR_IMR_S2_TIM | AR_IMR_S2_DTIM | AR_IMR_S2_DTIMSYNC | AR_IMR_S2_CABEND | AR_IMR_S2_CABTO | AR_IMR_S2_TSFOOR);
    mask2 |= AR_IMR_S2_GTT | AR_IMR_S2_CST;
    AR_WRITE(sc, AR_IMR_S2, mask2);
    AR_CLRBITS(sc, AR_IMR_S5, AR_IMR_S5_TIM_TIMER);
    AR_WRITE(sc, AR_IER, AR_IER_ENABLE);
    AR_WRITE(sc, AR_INTR_ASYNC_ENABLE, AR_INTR_MAC_IRQ);
    AR_WRITE(sc, AR_INTR_ASYNC_MASK, AR_INTR_MAC_IRQ);
    AR_WRITE(sc, AR_INTR_SYNC_ENABLE, sc->SyncInterruptMask);
    AR_WRITE(sc, AR_INTR_SYNC_MASK, sc->SyncInterruptMask);
    AR_WRITE_BARRIER(sc);
}

VOID
AthnDisableInterrupts(
    _In_ PATHN_ADAPTER sc)
{
    AR_WRITE(sc, AR_IER, 0);
    (VOID)AR_READ(sc, AR_IER);
    AR_WRITE(sc, AR_INTR_ASYNC_ENABLE, 0);
    (VOID)AR_READ(sc, AR_INTR_ASYNC_ENABLE);
    AR_WRITE(sc, AR_INTR_SYNC_ENABLE, 0);
    (VOID)AR_READ(sc, AR_INTR_SYNC_ENABLE);
    AR_WRITE(sc, AR_IMR, 0);
    AR_CLRBITS(sc, AR_IMR_S2,
               AR_IMR_S2_TIM | AR_IMR_S2_DTIM | AR_IMR_S2_DTIMSYNC | AR_IMR_S2_CABEND |
               AR_IMR_S2_CABTO | AR_IMR_S2_TSFOOR | AR_IMR_S2_GTT | AR_IMR_S2_CST);
    AR_CLRBITS(sc, AR_IMR_S5, AR_IMR_S5_TIM_TIMER);
    AR_WRITE_BARRIER(sc);
}

BOOLEAN
AthnInterruptPending(
    _In_ PATHN_ADAPTER sc,
    _Out_ PULONG Cause,
    _Out_ PULONG SyncCause)
{
    ULONG intr, sync;

    *Cause = 0;
    *SyncCause = 0;

    intr = AR_READ(sc, AR_INTR_ASYNC_CAUSE);
    if (!(intr & AR_INTR_MAC_IRQ) || intr == AR_INTR_SPURIOUS)
    {
        intr = AR_READ(sc, AR_INTR_SYNC_CAUSE);
        if (intr == AR_INTR_SPURIOUS || (intr & sc->SyncInterruptMask) == 0)
            return FALSE;
    }

    if ((AR_READ(sc, AR_INTR_ASYNC_CAUSE) & AR_INTR_MAC_IRQ) &&
        (AR_READ(sc, AR_RTC_STATUS) & AR_RTC_STATUS_M) == AR_RTC_STATUS_ON)
    {
        intr = AR_READ(sc, AR_ISR);
    }
    else
    {
        intr = 0;
    }
    sync = AR_READ(sc, AR_INTR_SYNC_CAUSE) & sc->SyncInterruptMask;
    if (intr == 0 && sync == 0)
        return FALSE;

    if (intr != 0)
    {
        if (intr & AR_ISR_BCNMISC)
            (VOID)AR_READ(sc, AR_ISR_S2);
        intr = AR_READ(sc, AR_ISR_RAC);
        if (intr == AR_INTR_SPURIOUS)
            intr = 0;
        (VOID)AR_READ(sc, AR_ISR_S5_S);
    }

    if (sync != 0)
    {
        if (sync & AR_INTR_SYNC_RADM_CPL_TIMEOUT)
        {
            AR_WRITE(sc, AR_RC, AR_RC_HOSTIF);
            AR_WRITE(sc, AR_RC, 0);
        }
        AR_WRITE(sc, AR_INTR_SYNC_CAUSE, sync);
        (VOID)AR_READ(sc, AR_INTR_SYNC_CAUSE);
    }

    *Cause = intr;
    *SyncCause = sync;
    return TRUE;
}

static
ULONG
AthnTxTime(
    _In_ ULONG Length,
    _In_ ULONG RateIndex)
{
    ULONG txtime;

    ASSERT(RateIndex < ATHN_RIDX_LEGACY_COUNT);

    if (AthnRates[RateIndex].Ofdm)
    {
        txtime = (8 + 4 * Length + 3 + AthnRates[RateIndex].Rate - 1) / AthnRates[RateIndex].Rate;
        return 16 + 4 + 4 * txtime + 16;
    }

    txtime = (16 * Length + AthnRates[RateIndex].Rate - 1) / AthnRates[RateIndex].Rate;
    return txtime + 144 + 48 + 10;
}

VOID
AthnSetupTxDescriptor(
    _In_ PATHN_ADAPTER sc,
    _Out_ struct ar_tx_desc* ds,
    _In_ ULONG BufferAddress,
    _In_ const UCHAR* Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management)
{
    UCHAR ridx[4];
    ULONG FrameType = AR_FRAME_TYPE_NORMAL;
    ULONG TotalLength = Length + ATHN_CRC_LENGTH;
    ULONG Duration[4], HwRate[4];
    BOOLEAN Group = (Frame[4] & 0x01) != 0;
    BOOLEAN Is5Ghz = sc->CurrentChannel > 14;
    ULONG i;

    ASSERT(Length >= DOT11_HEADER_LENGTH && Length <= ATHN_TXBUFSZ - ATHN_CRC_LENGTH);
    ASSERT(sc->CurrentChannel != 0);

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_MGMT &&
        (Frame[0] & DOT11_FC0_SUBTYPE_MASK) == DOT11_SUBTYPE_PROBE_RESP)
    {
        FrameType = AR_FRAME_TYPE_PROBE_RESP;
    }

    if (Management || Group || (Frame[0] & DOT11_FC0_TYPE_MASK) != DOT11_FC0_TYPE_DATA)
    {
        ridx[0] = ridx[1] = ridx[2] = ridx[3] = Is5Ghz ? ATHN_RIDX_OFDM6 : ATHN_RIDX_CCK1;
    }
    else
    {
        ridx[0] = ATHN_RIDX_OFDM54;
        ridx[1] = ATHN_RIDX_OFDM36;
        ridx[2] = Is5Ghz ? ATHN_RIDX_OFDM12 : ATHN_RIDX_CCK11;
        ridx[3] = Is5Ghz ? ATHN_RIDX_OFDM6 : ATHN_RIDX_CCK1;
    }

    for (i = 0; i < 4; i++)
    {
        HwRate[i] = AthnRates[ridx[i]].HwRate;
        Duration[i] = AthnTxTime(TotalLength, ridx[i]);
        if (!Group)
            Duration[i] += AthnTxTime(DOT11_ACK_LENGTH, AthnRates[ridx[i]].ResponseIndex);
    }

    RtlZeroMemory(ds, sizeof(*ds));
    ds->ds_link = 0;
    ds->ds_data = BufferAddress;
    ds->ds_ctl0 = AR_TXC0_INTR_REQ | AR_TXC0_CLR_DEST_MASK |
                  SM(AR_TXC0_XMIT_POWER, AR_MAX_RATE_POWER) |
                  SM(AR_TXC0_FRAME_LEN, TotalLength);
    ds->ds_ctl1 = SM(AR_TXC1_FRAME_TYPE, FrameType) | SM(AR_TXC1_BUF_LEN, Length);
    if (Group)
        ds->ds_ctl1 |= AR_TXC1_NO_ACK;
    ds->ds_ctl6 = SM(AR_TXC6_ENCR_TYPE, AR_ENCR_TYPE_CLEAR);
    ds->ds_ctl2 = SM(AR_TXC2_XMIT_DATA_TRIES0, 2) |
                  SM(AR_TXC2_XMIT_DATA_TRIES1, 2) |
                  SM(AR_TXC2_XMIT_DATA_TRIES2, 2) |
                  SM(AR_TXC2_XMIT_DATA_TRIES3, 4) |
                  AR_TXC2_DUR_UPDATE_ENA;
    ds->ds_ctl3 = SM(AR_TXC3_XMIT_RATE0, HwRate[0]) |
                  SM(AR_TXC3_XMIT_RATE1, HwRate[1]) |
                  SM(AR_TXC3_XMIT_RATE2, HwRate[2]) |
                  SM(AR_TXC3_XMIT_RATE3, HwRate[3]);
    ds->ds_ctl4 = SM(AR_TXC4_PACKET_DUR0, Duration[0]) | SM(AR_TXC4_PACKET_DUR1, Duration[1]);
    ds->ds_ctl5 = SM(AR_TXC5_PACKET_DUR2, Duration[2]) | SM(AR_TXC5_PACKET_DUR3, Duration[3]);
    ds->ds_ctl7 = SM(AR_TXC7_CHAIN_SEL0, sc->TxChainMask) |
                  SM(AR_TXC7_CHAIN_SEL1, sc->TxChainMask) |
                  SM(AR_TXC7_CHAIN_SEL2, sc->TxChainMask) |
                  SM(AR_TXC7_CHAIN_SEL3, sc->TxChainMask);
    ds->ds_ctl9 = SM(AR_TXC9_XMIT_POWER1, AR_MAX_RATE_POWER);
    ds->ds_ctl10 = SM(AR_TXC10_XMIT_POWER2, AR_MAX_RATE_POWER);
    ds->ds_ctl11 = SM(AR_TXC11_XMIT_POWER3, AR_MAX_RATE_POWER);
}

VOID
AthnStartTxQueue(
    _In_ PATHN_ADAPTER sc,
    _In_opt_ struct ar_tx_desc* Previous,
    _In_ ULONG DescriptorAddress)
{
    if (Previous)
        Previous->ds_link = DescriptorAddress;
    else
        AR_WRITE(sc, AR_QTXDP(ATHN_QID_AC_BE), DescriptorAddress);

    KeMemoryBarrier();
    AR_WRITE(sc, AR_Q_TXE, 1u << ATHN_QID_AC_BE);
    AR_WRITE_BARRIER(sc);
}

VOID
AthnStartRxQueue(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG DescriptorAddress)
{
    AR_WRITE(sc, AR_RXDP, DescriptorAddress);
    AR_WRITE(sc, AR_CR, AR_CR_RXE(sc));
    AR_WRITE_BARRIER(sc);
}

VOID
AthnKickRx(
    _In_ PATHN_ADAPTER sc)
{
    AR_WRITE(sc, AR_CR, AR_CR_RXE(sc));
    AR_WRITE_BARRIER(sc);
}

NTSTATUS
AthnHardwareAttach(
    _In_ PATHN_ADAPTER sc)
{
    const struct ar5416_base_eep_header* base;
    ULONG EepromVersion;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    AthnGetChipId(sc);
    DPRINT1("AR928X: MAC version 0x%03lx revision %lu%s\n",
            sc->MacVersion, sc->MacRevision, (sc->Flags & ATHN_FLAG_PCIE) ? " PCIe" : "");
    if (!AR_SREV_9280(sc))
    {
        DPRINT1("AR928X: unsupported MAC version 0x%03lx\n", sc->MacVersion);
        return STATUS_NOT_SUPPORTED;
    }

    sc->Workaround = AR9280_WA_DEFAULT;
    sc->CcaMin2G = AR9280_PHY_CCA_MIN_GOOD_VAL_2GHZ;
    sc->CcaMax2G = AR9280_PHY_CCA_MAX_GOOD_VAL_2GHZ;
    sc->CcaMin5G = AR9280_PHY_CCA_MIN_GOOD_VAL_5GHZ;
    sc->CcaMax5G = AR9280_PHY_CCA_MAX_GOOD_VAL_5GHZ;
    sc->Ini = &ar9280_2_0_ini;
    sc->Serdes = &ar9280_2_0_serdes;

    Status = AthnResetPowerOn(sc);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = AthnSetPowerAwake(sc);
    if (!NT_SUCCESS(Status))
        return Status;

    if (sc->Flags & ATHN_FLAG_PCIE)
        AthnConfigPcie(sc);

    Status = AthnReadRom(sc);
    if (!NT_SUCCESS(Status))
        return Status;

    base = &sc->Eeprom.baseEepHeader;
    EepromVersion = (base->version >> 12) & 0xf;
    sc->EepromRevision = base->version & 0xfff;
    if (EepromVersion != AR_EEP_VER || sc->EepromRevision == 0)
    {
        DPRINT1("AR928X: unsupported ROM version %lu.%lu\n", EepromVersion, sc->EepromRevision);
        return STATUS_NOT_SUPPORTED;
    }

    if (base->opCapFlags & AR_OPFLAGS_11A)
        sc->Flags |= ATHN_FLAG_11A;
    if (base->opCapFlags & AR_OPFLAGS_11G)
        sc->Flags |= ATHN_FLAG_11G;
    sc->DualBand = (sc->Flags & ATHN_FLAG_11A) != 0;

    RtlCopyMemory(sc->PermanentAddress, base->macAddr, ATHN_ADDRESS_LENGTH);
    RtlCopyMemory(sc->CurrentAddress, base->macAddr, ATHN_ADDRESS_LENGTH);

    if (base->rfSilent & AR_EEP_RFSILENT_ENABLED)
    {
        sc->Flags |= ATHN_FLAG_RFSILENT;
        sc->RfSilentPin = MS(base->rfSilent, AR_EEP_RFSILENT_GPIO_SEL);
        if (base->rfSilent & AR_EEP_RFSILENT_POLARITY)
            sc->Flags |= ATHN_FLAG_RFSILENT_REVERSED;
    }

    sc->TxChainMask = base->txMask;
    sc->RxChainMask = base->rxMask;
    sc->TxChains = (UCHAR)(((sc->TxChainMask >> 2) & 1) + ((sc->TxChainMask >> 1) & 1) + (sc->TxChainMask & 1));
    sc->RxChains = (UCHAR)(((sc->RxChainMask >> 2) & 1) + ((sc->RxChainMask >> 1) & 1) + (sc->RxChainMask & 1));
    if (sc->TxChains == 0 || sc->RxChains == 0 || sc->RxChains > AR9280_MAX_CHAINS)
    {
        DPRINT1("AR928X: invalid chain masks tx 0x%x rx 0x%x\n", sc->TxChainMask, sc->RxChainMask);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    AthnSetupHardware(sc);

    DPRINT1("AR928X: ROM %lu.%lu %02x:%02x:%02x:%02x:%02x:%02x tx 0x%x rx 0x%x flags 0x%lx\n",
            EepromVersion, sc->EepromRevision,
            sc->PermanentAddress[0], sc->PermanentAddress[1], sc->PermanentAddress[2],
            sc->PermanentAddress[3], sc->PermanentAddress[4], sc->PermanentAddress[5],
            sc->TxChainMask, sc->RxChainMask, sc->Flags);
    return STATUS_SUCCESS;
}

static
NTSTATUS
AthnResetToChannel(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG Number)
{
    ATHN_CHANNEL c;
    NTSTATUS Status;

    AthnAssertHardwareOwned(sc);

    AthnChannelFromNumber(Number, &c);
    AthnDmaQuiesce(sc);
    AthnStopReceive(sc);

    Status = AthnHwReset(sc, &c);
    if (NT_SUCCESS(Status))
    {
        sc->CurrentChannel = Number;
        AthnRxStart(sc);
    }

    AthnDmaResume(sc, NT_SUCCESS(Status));
    return Status;
}

NTSTATUS
AthnHardwareInitialize(
    _In_ PATHN_ADAPTER sc)
{
    NTSTATUS Status;
    ULONG i;

    AthnAcquireHardware(sc);

    if (sc->Flags & ATHN_FLAG_PCIE)
        AthnConfigPcie(sc);
    AthnEnableAntennaDiversity(sc);

    Status = AthnResetToChannel(sc, 1);
    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < AR_KEYTABLE_SIZE; i++)
            AthnResetKey(sc, i);
        AthnStartNoiseFloorCalib(sc, TRUE);
        sc->HardwareReady = TRUE;
    }

    AthnReleaseHardware(sc);
    return Status;
}

VOID
AthnHardwareShutdown(
    _In_ PATHN_ADAPTER sc)
{
    ULONG i;

    AthnAcquireHardware(sc);

    if (sc->Registers)
    {
        sc->HardwareReady = FALSE;
        AthnDmaQuiesce(sc);
        AthnStopReceive(sc);
        for (i = 0; i < AR_KEYTABLE_SIZE; i++)
            AthnResetKey(sc, i);
        (VOID)AthnReset(sc, FALSE);
        AthnInitPll(sc, NULL);
        (VOID)AthnSetPowerAwake(sc);
        (VOID)AthnReset(sc, TRUE);
        AthnInitPll(sc, NULL);
        AthnSetPowerSleep(sc);
    }

    AthnReleaseHardware(sc);
}

VOID
AthnSetChannel(
    _In_ PATHN_ADAPTER sc,
    _In_ ULONG Channel)
{
    NTSTATUS Status;

    if (!sc->HardwareReady || Channel == sc->CurrentChannel)
        return;

    AthnAcquireHardware(sc);
    Status = AthnResetToChannel(sc, Channel);
    if (NT_SUCCESS(Status))
        AthnStartNoiseFloorCalib(sc, TRUE);
    else
        DPRINT1("AR928X: channel %lu switch failed 0x%08lx\n", Channel, Status);
    AthnReleaseHardware(sc);
}

VOID
AthnSetBssid(
    _In_ PATHN_ADAPTER sc,
    _In_reads_bytes_opt_(ATHN_ADDRESS_LENGTH) const UCHAR* Bssid)
{
    static const UCHAR Zero[ATHN_ADDRESS_LENGTH] = { 0 };

    if (!sc->HardwareReady)
        return;

    if (!Bssid)
        Bssid = Zero;

    AthnAcquireHardware(sc);
    AR_WRITE(sc, AR_BSS_ID0, LE_READ_4(&Bssid[0]));
    AR_WRITE(sc, AR_BSS_ID1, LE_READ_2(&Bssid[4]));
    AR_WRITE_BARRIER(sc);
    AthnReleaseHardware(sc);
}

VOID
AthnSetAssociated(
    _In_ PATHN_ADAPTER sc,
    _In_ BOOLEAN Associated,
    _In_ USHORT BeaconInterval)
{
    ULONG tsfhi, tsflo, tsftu, intval, next_tbtt, reg;

    if (!sc->HardwareReady)
        return;

    AthnAcquireHardware(sc);

    if (!Associated)
    {
        AR_CLRBITS(sc, AR_TIMER_MODE, AR_TBTT_TIMER_EN | AR_TIM_TIMER_EN | AR_DTIM_TIMER_EN);
        reg = AR_READ(sc, AR_BSS_ID1);
        reg &= ~AR_BSS_ID1_AID_M;
        AR_WRITE(sc, AR_BSS_ID1, reg);
        AR_WRITE_BARRIER(sc);
        AthnReleaseHardware(sc);
        return;
    }

    reg = AR_READ(sc, AR_BSS_ID1);
    reg = RW(reg, AR_BSS_ID1_AID, sc->AssociationId & 0x3fff);
    AR_WRITE(sc, AR_BSS_ID1, reg);

    intval = BeaconInterval ? BeaconInterval : 100;
    tsfhi = AR_READ(sc, AR_TSF_U32);
    tsflo = AR_READ(sc, AR_TSF_L32);
    tsftu = AR_TSF_TO_TU(tsfhi, tsflo) + AR_FUDGE;
    next_tbtt = ((tsftu + intval - 1) / intval) * intval;

    AR_WRITE(sc, AR_NEXT_TBTT_TIMER, next_tbtt * ATHN_DUR_TU);
    AR_WRITE(sc, AR_BEACON_PERIOD, intval * ATHN_DUR_TU);
    AR_WRITE(sc, AR_DMA_BEACON_PERIOD, intval * ATHN_DUR_TU);

    reg = AR_READ(sc, AR_RSSI_THR);
    reg = RW(reg, AR_RSSI_THR_BM_THR, 10);
    AR_WRITE(sc, AR_RSSI_THR, reg);

    AR_WRITE(sc, AR_NEXT_DTIM, (next_tbtt - AR_SLEEP_SLOP) * ATHN_DUR_TU);
    AR_WRITE(sc, AR_NEXT_TIM, (next_tbtt - AR_SLEEP_SLOP) * ATHN_DUR_TU);
    AR_WRITE(sc, AR_SLEEP1, SM(AR_SLEEP1_CAB_TIMEOUT, AR_CAB_TIMEOUT_VAL * 8) | AR_SLEEP1_ASSUME_DTIM);
    AR_WRITE(sc, AR_SLEEP2, SM(AR_SLEEP2_BEACON_TIMEOUT, AR_MIN_BEACON_TIMEOUT_VAL));
    AR_WRITE(sc, AR_TIM_PERIOD, intval * ATHN_DUR_TU);
    AR_WRITE(sc, AR_DTIM_PERIOD, intval * ATHN_DUR_TU);
    AR_SETBITS(sc, AR_TIMER_MODE, AR_TBTT_TIMER_EN | AR_TIM_TIMER_EN | AR_DTIM_TIMER_EN);
    AR_WRITE(sc, AR_TSFOOR_THRESHOLD, 0x4240);
    AR_WRITE_BARRIER(sc);

    AthnReleaseHardware(sc);
}

NTSTATUS
AthnInstallKey(
    _In_ PATHN_ADAPTER Adapter,
    _In_ BOOLEAN Pairwise,
    _In_ ULONG KeyIndex,
    _In_ ULONG Cipher,
    _In_reads_bytes_(KeyLength) const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_reads_bytes_opt_(ATHN_ADDRESS_LENGTH) const UCHAR* Peer)
{
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Pairwise);
    UNREFERENCED_PARAMETER(KeyIndex);
    UNREFERENCED_PARAMETER(Cipher);
    UNREFERENCED_PARAMETER(Key);
    UNREFERENCED_PARAMETER(KeyLength);
    UNREFERENCED_PARAMETER(Peer);

    return STATUS_NOT_SUPPORTED;
}

VOID
AthnRemoveKeys(
    _In_ PATHN_ADAPTER Adapter)
{
    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->PairwiseKeyInstalled = FALSE;
    Adapter->MgmtKeyValid = FALSE;
    Adapter->IgtkValid = FALSE;
    RtlSecureZeroMemory(Adapter->MgmtTk, sizeof(Adapter->MgmtTk));
    RtlSecureZeroMemory(Adapter->Igtk, sizeof(Adapter->Igtk));
    RtlZeroMemory(Adapter->GroupKeyValid, sizeof(Adapter->GroupKeyValid));
    RtlSecureZeroMemory(Adapter->GroupKey, sizeof(Adapter->GroupKey));
    NdisReleaseSpinLock(&Adapter->Lock);
}

VOID
AthnHardwareCalibrate(
    _In_ PATHN_ADAPTER sc)
{
    ULONGLONG Now;

    if (!sc->HardwareReady)
        return;

    AthnAcquireHardware(sc);
    Now = KeQueryInterruptTime();

    if (sc->NfCalibrationPending && AthnGetNoiseFloor(sc))
    {
        if (sc->NfHistoryValid < ATHN_NF_CAL_HIST_MAX)
            sc->NfHistoryValid++;
        AthnFilterNoiseFloor(sc);
        AthnApplyNoiseFloor(sc);
        sc->NfCalibrationPending = FALSE;
    }
    if (Now - sc->NfCalibrationTime >= ATHN_CALIB_NF_100NS)
        AthnStartNoiseFloorCalib(sc, FALSE);

    if ((sc->Flags & ATHN_FLAG_OLPC) && Now - sc->OlpcTime >= ATHN_CALIB_PERIOD_100NS)
    {
        sc->OlpcTime = Now;
        AthnOlpcTempCompensation(sc);
    }

    if (sc->PendingCalibrations != 0)
    {
        AthnNextCalib(sc);
        sc->IqCalibrationTime = Now;
    }
    else if (sc->SupportedCalibrations != 0 && Now - sc->IqCalibrationTime >= ATHN_CALIB_PERIOD_100NS)
    {
        RtlZeroMemory(&sc->Calibration, sizeof(sc->Calibration));
        sc->PendingCalibrations = sc->SupportedCalibrations;
        AthnDoCalib(sc);
        sc->IqCalibrationTime = Now;
    }

    AthnReleaseHardware(sc);
}
