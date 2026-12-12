#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise xHCI staging decisions for device-mapped segments
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/usb/usbxhci/usbxhci.c').read_text()
functions = ''.join(re.search(r'(?ms)^static\nBOOLEAN\n' + name + r'\(.*?^\}\n', source)[0]
                    for name in ('XHCI_Requires32BitDma', 'XHCI_SgListHasHighAddress',
                                 'XHCI_UsesNonCoherentBounce'))
mapping = re.search(r'(?ms)^static\nBOOLEAN\nXHCI_SgList(?:BouncedByHal|IsRemapped)\(.*?^\}\n', source)[0]
fixture = r'''
#include <stdint.h>
#include <stdio.h>
#define _In_
#define _In_opt_
#define _Out_opt_
#define FALSE 0
#define TRUE 1
#define XHCI_QUIRK_NON_COHERENT_DMA 1
#define XHCI_QUIRK_FORCE_32BIT_DMA 2
typedef unsigned char BOOLEAN, *PUCHAR;
typedef unsigned int ULONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef struct { uint64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct { int Supports64Bit, Quirks; } XHCI_EXTENSION, *PXHCI_EXTENSION;
typedef struct {
    PUCHAR MappedSystemVa;
    ULONG SgElementCount;
    struct { PHYSICAL_ADDRESS SgPhysicalAddress; ULONG SgOffset, SgTransferLength; } SgElement[2];
} LIST, *PUSBPORT_SCATTER_GATHER_LIST;
static unsigned char Buffer[2];
static PHYSICAL_ADDRESS Cpu[2];
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PUCHAR p) { return Cpu[p - Buffer]; }
''' + mapping + functions + r'''
int main(void)
{
    XHCI_EXTENSION ext = {1, XHCI_QUIRK_NON_COHERENT_DMA};
    LIST sg = { .MappedSystemVa = Buffer, .SgElementCount = 2,
                .SgElement = {{{0x127d000}, 0, 1}, {{0x1294000}, 1, 1}} };
    Cpu[0] = sg.SgElement[0].SgPhysicalAddress;
    Cpu[1] = sg.SgElement[1].SgPhysicalAddress;
    if (!XHCI_UsesNonCoherentBounce(&ext, &sg)) return 1;
    Cpu[1].QuadPart = 0x1a07f44c0ULL;
    if (XHCI_UsesNonCoherentBounce(&ext, &sg)) {
        puts("xHCI bypassed a HAL-mapped segment on a 64-bit-capable controller");
        return 2;
    }
    ext.Supports64Bit = 0;
    Cpu[1].QuadPart = 0xc07f44c0ULL;
    if (XHCI_UsesNonCoherentBounce(&ext, &sg)) return 3;
    sg.SgElement[1].SgTransferLength = 0;
    if (!XHCI_UsesNonCoherentBounce(&ext, &sg)) return 4;
    return 0;
}
'''
with tempfile.TemporaryDirectory() as work:
    exe = pathlib.Path(work) / 'test'
    subprocess.run([args.cc, '-std=c99', '-x', 'c', '-', '-o', str(exe)],
                   input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
