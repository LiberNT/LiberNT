#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check EHCI extended capability walks and PCI reads (EHCI 1.0, sections 2.2.4 and 5)
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
driver = pathlib.Path(args.root) / 'drivers/usb/usbehci'
source = (driver / 'usbehci.c').read_text()
hardware = (driver / 'hardware.h').read_text()
registers = re.search(r'(?ms)^typedef union _EHCI_LEGACY_EXTENDED_CAPABILITY .*?'
                      r'\*PEHCI_HC_CAPABILITY_REGISTERS;\n', hardware)[0]
walk = re.search(r'(?ms)^UCHAR\nNTAPI\nEHCI_GetOffsetEECP\(.*?^\}\n', source)[0]
fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define IN
#define NTAPI
#define TRUE 1
#define MP_STATUS_SUCCESS 0
#define MP_STATUS_FAILURE 1
#define PCI_COMMON_HDR_LENGTH 0x40
#define MAXULONG UINT32_MAX
#define DPRINT(...) ((void)0)
#define ASSERT assert
#define C_ASSERT(x) _Static_assert(x, #x)
typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG, MPSTATUS;
typedef uint64_t ULONGLONG;
''' + registers + r'''
typedef struct { PEHCI_HC_CAPABILITY_REGISTERS CapabilityRegisters; } EHCI_EXTENSION, *PEHCI_EXTENSION;
static EHCI_HC_CAPABILITY_REGISTERS Registers;
static EHCI_EXTENSION Extension = { &Registers };
static ULONG Config[256], Reads, FailAt;
static int Failures;

static MPSTATUS ReadConfig(void *Device, UCHAR Read, void *Buffer, ULONG Offset, ULONG Length)
{
    assert(Device == &Extension && Read == TRUE && Length == sizeof(ULONG) && Offset < 256);
    ++Reads;
    *(ULONG *)Buffer = Reads <= 48 ? Config[Offset] : 0;
    return Offset == FailAt || Reads > 48 ? MP_STATUS_FAILURE : MP_STATUS_SUCCESS;
}

static const struct {
    MPSTATUS (*UsbPortReadWriteConfigSpace)(void *, UCHAR, void *, ULONG, ULONG);
} RegPacket = { ReadConfig };
''' + walk + r'''
static void Check(const char *Name, UCHAR First, UCHAR Id, UCHAR Expected, ULONG Count)
{
    UCHAR Found;
    Registers.CapParameters.AsULONG = (ULONG)First << 8;
    Reads = 0;
    Found = EHCI_GetOffsetEECP(&Extension, Id);
    if (Found != Expected || Reads != Count)
    {
        printf("%s: offset %#x after %u reads, expected %#x after %u\n", Name, Found, Reads, Expected, Count);
        ++Failures;
    }
}

int main(void)
{
    ULONG Offset;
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
    return Failures != 0;
}
'''
with tempfile.TemporaryDirectory() as work:
    exe = pathlib.Path(work) / 'test'
    subprocess.run([args.cc, '-std=gnu11', '-x', 'c', '-', '-o', str(exe)], input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
