/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     EHCI extended capability traversal with malformed PCI configuration data
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <stdint.h>
#include <stdio.h>

typedef uint8_t UCHAR, BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;

#define IN
#define NTAPI
#define TRUE 1
#define MAXULONG UINT32_MAX
#define PCI_COMMON_HDR_LENGTH 64
#define MP_STATUS_SUCCESS 0
#define MP_STATUS_UNSUCCESSFUL 8
#define READ_REGISTER_ULONG(p) (*(p))
#define DPRINT(...) ((void)0)
#define C_ASSERT(e) _Static_assert(e, #e)
#include <hardware.h>

static struct _TEST_EXTENSION
{
    PEHCI_HC_CAPABILITY_REGISTERS CapabilityRegisters;
} Controller;
typedef struct _TEST_EXTENSION *PEHCI_EXTENSION;

static ULONG Config[64], Reads, ReadStatus, InvalidReads;

static ULONG
ReadConfig(PEHCI_EXTENSION Extension, BOOLEAN Read, ULONG *Value, ULONG Offset, ULONG Length)
{
    if (++Reads > 48 || Extension != &Controller || !Read || Length != sizeof(*Value) ||
        Offset < PCI_COMMON_HDR_LENGTH || Offset > 0xFC || (Offset & 3))
    {
        ++InvalidReads;
        fprintf(stderr, "Unexpected config access at %#x after %u reads\n", Offset, Reads);
        *Value = 0;
        return MP_STATUS_UNSUCCESSFUL;
    }
    *Value = Config[Offset / sizeof(ULONG)];
    return ReadStatus;
}

static const struct
{
    ULONG (*UsbPortReadWriteConfigSpace)(PEHCI_EXTENSION, BOOLEAN, ULONG *, ULONG, ULONG);
} RegPacket = { ReadConfig };

#include "eecp.h"

static int
Check(ULONG HccParams, UCHAR Expected, ULONG ExpectedReads)
{
    UCHAR Offset;

    Reads = 0;
    Controller.CapabilityRegisters->CapParameters.AsULONG = HccParams;
    Offset = EHCI_GetOffsetEECP(&Controller, 1);
    if (Offset == Expected && Reads == ExpectedReads)
        return 0;
    fprintf(stderr, "HCCPARAMS=%#x: offset %#x, reads %u; expected %#x, %u\n",
            HccParams, Offset, Reads, Expected, ExpectedReads);
    return 1;
}

int
main(void)
{
    EHCI_HC_CAPABILITY_REGISTERS Registers = {0};
    int Failures = 0;
    ULONG Index;

    Controller.CapabilityRegisters = &Registers;
    Config[0xA0 / 4] = MAXULONG;
    Failures += Check(0xA021, 0, 1);
    Failures += Check(0, 0, 0);
    Failures += Check(0x3C00, 0, 0);
    Failures += Check(0x4100, 0, 0);
    Config[0x40 / 4] = 0x4002;
    Failures += Check(0x4000, 0, 1);
    Config[0x40 / 4] = 0xFC02;
    Config[0xFC / 4] = 0x4003;
    Failures += Check(0x4000, 0, 2);
    Config[0xFC / 4] = 0x10001;
    Failures += Check(0x4000, 0xFC, 2);
    ReadStatus = MP_STATUS_UNSUCCESSFUL;
    Failures += Check(0xFC00, 0, 1);
    ReadStatus = MP_STATUS_SUCCESS;
    Config[0x40 / 4] = 0xFC00;
    Failures += Check(0x4000, 0, 1);
    for (Index = 16; Index < 63; ++Index)
        Config[Index] = ((Index + 1) * 4 << 8) | 2;
    Failures += Check(0x4000, 0xFC, 48);
    return Failures != 0 || InvalidReads != 0;
}
