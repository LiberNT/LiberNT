/*
 * PROJECT:     LiberNT Tegra display miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display controller and backlight context of the Tegra 3 platform provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TEGRA_DC_READ(Dc, Register)         READ_REGISTER_ULONG((PULONG)&(Dc)[(Register)])
#define TEGRA_DC_WRITE(Dc, Register, Value) WRITE_REGISTER_ULONG((PULONG)&(Dc)[(Register)], (Value))

#include <drivers/tegradc.h>

#define TEGRADC_TAG                     'cDgT'
#define TEGRADC_MAGIC                   'cdET'

#define TEGRADC_PWM_BASE                0x7000A000
#define TEGRADC_PWM_SIZE                0x100
#define TEGRADC_PWM_CSR_0               0

#define TEGRADC_PWM_ENB                 0x80000000
#define TEGRADC_PWM_DUTY_SHIFT          16
#define TEGRADC_PWM_DUTY_MASK           0x7FFF0000
#define TEGRADC_PWM_DIVIDER_MASK        0x00001FFF
#define TEGRADC_PWM_DUTY_FULL           256

#define TEGRADC_BRIGHTNESS_MAX          100
#define TEGRADC_BRIGHTNESS_LEVELS       (TEGRADC_BRIGHTNESS_MAX + 1)
#define TEGRADC_BCL_OUTPUT_SIZE         2048
#define TEGRADC_BCL_DEFAULTS            2

typedef struct _TEGRADC_CONTEXT
{
    ULONG Magic;
    volatile LONG References;
    DXGK_INTERFACE Dxgk;
    FAST_MUTEX Lock;
    PKTHREAD LockOwner;
    BOOLEAN Stopped;
    volatile ULONG* Dc;
    volatile ULONG* Pwm;
    BOOLEAN WindowChecked;
    BOOLEAN WindowOurs;
    BOOLEAN BrightnessReady;
    BOOLEAN DisplayOff;
    UCHAR LevelCount;
    UCHAR Level;
    ULONG DutyWritten;
    UCHAR Levels[TEGRADC_BRIGHTNESS_LEVELS];
} TEGRADC_CONTEXT, *PTEGRADC_CONTEXT;
