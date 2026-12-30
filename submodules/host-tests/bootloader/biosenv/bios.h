/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PC/AT BIOS platform definitions with the real mode transfer area in host memory
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include "../../../../bootloader/include/bios.h"

extern UCHAR BiosHostTransfer[BIOS_TRANSFER_SIZE];

enum { BIOS_REAL_TRANSFER_BASE = BIOS_TRANSFER_BASE };
#undef BIOS_TRANSFER_BASE
#undef BIOS_TRANSFER_DATA
#define BIOS_TRANSFER_BASE          ((ULONG_PTR)BiosHostTransfer)
#define BIOS_TRANSFER_DATA          (BIOS_TRANSFER_BASE + 0x1000)
