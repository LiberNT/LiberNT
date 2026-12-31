/*
 * PROJECT:     LiberNT UCRT
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Map LoongArch FCSR0 to the UCRT floating-point environment
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#define FENV_UNITS 1
#define FCSR_FLAGS_SHIFT 16
#define FCSR_MANAGED (FE_ALL_EXCEPT | FE_ROUND_MASK | (FE_ALL_EXCEPT << FCSR_FLAGS_SHIFT))

static const struct { unsigned char flag_shift, rc_shift; unsigned short extra; unsigned long cw_mask; }
fenv_unit[FENV_UNITS] =
{
    { 0, 0, 0, FE_ALL_EXCEPT | _MCW_RC },
};

static unsigned int fenv_hw_round(unsigned int value)
{
    switch (value & FE_ROUND_MASK)
    {
        case FE_DOWNWARD: return FE_TOWARDZERO;
        case FE_TOWARDZERO: return FE_DOWNWARD;
        default: return value & FE_ROUND_MASK;
    }
}

static unsigned int fenv_hw_read(void)
{
    unsigned int fcsr;
    __asm__ __volatile__("movfcsr2gr %0, $fcsr0" : "=r"(fcsr));
    return fcsr;
}

static void fenv_hw_get(unsigned int* ctl, unsigned int* stat)
{
    unsigned int fcsr = fenv_hw_read();
    ctl[0] = (~fcsr & FE_ALL_EXCEPT) | FE_DENORMAL | fenv_hw_round(fcsr);
    stat[0] = (fcsr >> FCSR_FLAGS_SHIFT) & FE_ALL_EXCEPT;
}

static void fenv_hw_set(const unsigned int* ctl, const unsigned int* stat)
{
    unsigned int fcsr = (fenv_hw_read() & ~FCSR_MANAGED) | (~ctl[0] & FE_ALL_EXCEPT) |
                        fenv_hw_round(ctl[0]) | ((stat[0] & FE_ALL_EXCEPT) << FCSR_FLAGS_SHIFT);
    __asm__ __volatile__("movgr2fcsr $fcsr0, %0" :: "r"(fcsr));
}

static void fenv_hw_reset(void)
{
    unsigned int ctl = FENV_FLAG_MASK, stat = 0;
    fenv_hw_set(&ctl, &stat);
}
