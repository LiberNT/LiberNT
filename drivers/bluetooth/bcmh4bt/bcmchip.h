/*
 * PROJECT:     LiberNT Broadcom Bluetooth UART transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Broadcom controller table keyed by LMP subversion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#pragma once

#define BCMH4_BD_ADDR_LENGTH        6

#define BCMH4_FIRMWARE_DIRECTORY    L"\\SystemRoot\\System32\\drivers\\broadcom\\"

typedef struct _BCMH4_CHIP
{
    USHORT LmpSubversion;
    PCWSTR PatchPath;
    PCWSTR HardwareId;
    PCWSTR Description;
    UCHAR DefaultAddress[BCMH4_BD_ADDR_LENGTH];
} BCMH4_CHIP;

const BCMH4_CHIP *
BcmH4FindChip(
    _In_ USHORT LmpSubversion);
