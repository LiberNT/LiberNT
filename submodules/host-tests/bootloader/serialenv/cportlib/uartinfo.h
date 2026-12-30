/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x86 UART constants for serial writer tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#define DEFAULT_DEBUG_BAUD_RATE 115200

static const ULONG BaseArray[] = {0, 0x3F8, 0x2F8, 0x3E8, 0x2E8};
