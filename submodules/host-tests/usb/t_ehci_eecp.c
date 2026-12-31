/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check EHCI extended capability walks and PCI reads (EHCI 1.0, sections 2.2.4 and 5)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbehci/usbehci.c"
#include <hostrt.h>

static EHCI_HC_CAPABILITY_REGISTERS Registers;
static EHCI_EXTENSION Extension;
static ULONG Config[256], Reads, FailAt;

static MPSTATUS NTAPI ReadConfig(PVOID Device, BOOLEAN Read, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Device == &Extension && Read && Length == sizeof(ULONG) && Offset < 256);
    ++Reads;
    /* A broken walk must also finish when the capability list has a cycle. */
    *(ULONG *)Buffer = Reads <= 48 && Offset < 256 ? Config[Offset] : 0;
    return Offset == FailAt || Reads > 48 ? MP_STATUS_FAILURE : MP_STATUS_SUCCESS;
}

static void Check(const char *Name, UCHAR First, UCHAR Id, UCHAR Expected, ULONG Count)
{
    UCHAR Found;
    Registers.CapParameters.AsULONG = (ULONG)First << 8;
    Reads = 0;
    Found = EHCI_GetOffsetEECP(&Extension, Id);
    HOST_CHECK_MSG(Found == Expected && Reads == Count,
                   "%s: offset %#x after %u reads, expected %#x after %u", Name, Found, Reads, Expected, Count);
}

int main(void)
{
    ULONG Offset;

    Extension.CapabilityRegisters = &Registers;
    RegPacket.UsbPortReadWriteConfigSpace = ReadConfig;
    Config[0x40] = 1;
    Config[0x80] = 0x40FF;
    Config[0xFC] = 0x8080;
    Check("empty list", 0, 1, 0, 0);
    Check("first match", 0x40, 1, 0x40, 1);
    Check("unknown IDs and backward links", 0xFC, 1, 0x40, 3);
    Check("end of list", 0xFC, 2, 0, 3);
    Check("header pointer", 0x3C, 1, 0, 0);
    Check("unaligned first pointer", 0x41, 1, 0, 0);
    Check("truncated first header", 0xFF, 1, 0, 0);
    FailAt = 0x40;
    Check("read failed with matching data", 0x80, 1, 0, 2);
    FailAt = 0;
    Config[0x80] = 0x3C02;
    Check("link into PCI header", 0x80, 1, 0, 1);
    Config[0x80] = 0x4202;
    Check("unaligned link", 0x80, 1, 0, 1);
    Config[0x80] = 0x4000;
    Check("reserved ID", 0x80, 1, 0, 1);
    Config[0x80] = MAXULONG;
    Check("absent device", 0x80, 1, 0, 1);
    Check("all ones is not an ID match", 0x80, 0xFF, 0, 1);
    Config[0x80] = 0x8002;
    Check("self link", 0x80, 1, 0, 1);
    Config[0x80] = 0xFC02;
    Check("two node cycle", 0xFC, 1, 0, 2);
    for (Offset = 0x40; Offset < 0xFC; Offset += 4)
        Config[Offset] = ((Offset + 4) << 8) | 2;
    Config[0xFC] = 0xFF;
    Check("last possible header", 0x40, 0xFF, 0xFC, 48);
    Config[0xFC] = 0x4002;
    Check("full cycle", 0x40, 1, 0, 48);
    return HOST_CHECK_DONE();
}
