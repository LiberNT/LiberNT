/*
 * PROJECT:     LiberNT Broadcom Bluetooth UART transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Broadcom controller table keyed by LMP subversion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#ifndef UNIT_TEST
#include <ntddk.h>
#endif
#include "bcmchip.h"

#define BCMH4_CHIP_ENTRY(Subversion, Name, A0, A1, A2, A3, A4, A5) \
    { Subversion, BCMH4_FIRMWARE_DIRECTORY Name L".hcd", L"BCMH4BT\\" Name, L"Broadcom " Name L" Bluetooth Radio", { A0, A1, A2, A3, A4, A5 } }

/* The ROM firmware's LMP subversion names the chip, and the ROM reports its default address until one is programmed */
static const BCMH4_CHIP BcmH4Chips[] =
{
    BCMH4_CHIP_ENTRY(0x2209, L"BCM43430A1", 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA),
    BCMH4_CHIP_ENTRY(0x6119, L"BCM4345C0", 0xAC, 0x1F, 0x00, 0xC0, 0x45, 0x43),
    BCMH4_CHIP_ENTRY(0x6606, L"BCM4345C5", 0xAC, 0x1F, 0x00, 0xC5, 0x45, 0x43),
};

const BCMH4_CHIP *
BcmH4FindChip(
    _In_ USHORT LmpSubversion)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(BcmH4Chips); Index++)
    {
        if (BcmH4Chips[Index].LmpSubversion == LmpSubversion)
            return &BcmH4Chips[Index];
    }

    return NULL;
}
