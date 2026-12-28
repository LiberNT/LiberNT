/*
 * PROJECT:     LiberNT HAL extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra 3 timer and legacy interrupt controller registers (Tegra 3 TRM DP-05644-001_v03p, chapters 2, 3 and 7)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* CSRT resource group of the Tegra timers: vendor "NVDA", device 0x000A. */
#define TEGRA30_CSRT_VENDOR_NVDA        0x4144564E
#define TEGRA30_CSRT_DEVICE_TIMER       0x000A

#define TEGRA30_TMR_BASE                0x60005000
#define TEGRA30_ICTLR_BASE              0x60004000

#define TEGRA30_TMR_PTV                 0x0
#define TEGRA30_TMR_PCR                 0x4
#define TEGRA30_TMR_PTV_EN              0x80000000
#define TEGRA30_TMR_PTV_PER             0x40000000
#define TEGRA30_TMR_PTV_VALUE_MASK      0x1FFFFFFF
#define TEGRA30_TMR_PCR_INTR_CLR        0x40000000

#define TEGRA30_TIMERUS_CNTR_1US        0x10
#define TEGRA30_TIMERUS_USEC_CFG        0x14
#define TEGRA30_TIMERUS_FREQUENCY       1000000

#define TEGRA30_ICTLR_CONTROLLER_SIZE   0x100
#define TEGRA30_ICTLR_CPU_IER_SET       0x24

#define TEGRA30_GIC_SPI_BASE            32
#define TEGRA30_CLOCK_COUNT             4
