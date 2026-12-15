# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A Realtek controller polled without interrupts receives again after its receive ring was full
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
source = (args.root / 'sdk/lib/drivers/basicnic/realtek.c').read_text()
header = (args.root / 'sdk/lib/drivers/basicnic/kd10ec.h').read_text()


def function(name):
    match = re.search(r'\n((?:static\n)?(?:NTSTATUS\n|VOID\n)(?:NTAPI\n)?' + name + r'\(.*?\n\})', source, re.S)
    if not match:
        return ''
    return 'static ' + re.sub(r'^static\n', '', match.group(1)).replace('NTAPI\n', '')


defines = '\n'.join(l for l in header.splitlines() if re.match(r'#define RTL_(ISR|REG|DESC|RX_COUNT|TX_COUNT|BUFFER_SIZE|CRC|CHIP|PHYSTATUS|MSR|BMCR)', l))
fixture = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef unsigned char UCHAR, BOOLEAN, *PUCHAR; typedef unsigned short USHORT; typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS; typedef void VOID, *PVOID;
#define _In_
#define _Out_
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define KeMemoryBarrier() __sync_synchronize()
''' + defines + r'''
#ifndef RTL_ISR_RX_UNAVAILABLE
#define RTL_ISR_RX_UNAVAILABLE 0x0010
#endif
typedef enum { RtlFamily8139, RtlFamily8169 } RTL_FAMILY;
typedef struct { volatile ULONG Flags; volatile ULONG Vlan; volatile uint64_t Address; } RTL_DESCRIPTOR;
typedef struct { ULONG *LinkState; ULONG LinkSpeed, LinkDuplex; } KDNET_SHARED_DATA, *PKDNET_SHARED_DATA;
typedef struct {
    RTL_FAMILY Family; UCHAR ChipFlags; PKDNET_SHARED_DATA KdNet; RTL_DESCRIPTOR *RxRing; PUCHAR RxBuffers;
    ULONG RxNext, LinkPoll; USHORT RxLength[RTL_RX_COUNT];
} RTL_ADAPTER, *PRTL_ADAPTER;
/* The controller: the status bits are cleared by writing them back */
static USHORT Isr;
static ULONG ChipNext, Delivered;
static USHORT RtlRead16(PRTL_ADAPTER a, ULONG r) { (void)a; return r == RTL_REG_ISR ? Isr : 0; }
static void RtlWrite16(PRTL_ADAPTER a, ULONG r, USHORT v) { (void)a; if (r == RTL_REG_ISR) Isr &= (USHORT)~v; }
static ULONG RtlRead32(PRTL_ADAPTER a, ULONG r) { (void)a; (void)r; return 0; }
static void RtlWrite32(PRTL_ADAPTER a, ULONG r, ULONG v) { (void)a; (void)r; (void)v; }
static UCHAR RtlRead8(PRTL_ADAPTER a, ULONG r) { (void)a; (void)r; return 0; }
static void RtlUpdateLink(PRTL_ADAPTER a) { (void)a; }
/* One frame arrives: it lands in the next descriptor unless the ring is full or the full ring is not acknowledged */
static void Arrive(PRTL_ADAPTER a)
{
    RTL_DESCRIPTOR *d = &a->RxRing[ChipNext];
    if (Isr & RTL_ISR_RX_UNAVAILABLE) return;
    if (!(d->Flags & RTL_DESC_OWN)) { Isr |= RTL_ISR_RX_UNAVAILABLE; return; }
    d->Flags = RTL_DESC_FS | RTL_DESC_LS | 64;
    ChipNext = (ChipNext + 1) % RTL_RX_COUNT;
    Delivered++;
}
'''
test = r'''
int main(void)
{
    static RTL_DESCRIPTOR ring[RTL_RX_COUNT]; static UCHAR buffers[RTL_RX_COUNT * RTL_BUFFER_SIZE];
    ULONG state = 1, i, handle, length, got = 0; PVOID packet;
    KDNET_SHARED_DATA shared = { &state, 1000, 1 };
    RTL_ADAPTER a = { RtlFamily8169, 0, &shared, ring, buffers };

    for (i = 0; i < RTL_RX_COUNT; i++) RtlArmReceive(&a, i);
    /* A burst fills the whole ring before the driver polls, and one more frame finds no descriptor */
    for (i = 0; i <= RTL_RX_COUNT; i++) Arrive(&a);
    if (!(Isr & RTL_ISR_RX_UNAVAILABLE)) { puts("FAIL: the model did not report the full ring"); return 1; }
    while (RtlGetRxPacket(&a, &handle, &packet, &length) == STATUS_SUCCESS) { RtlReleaseRxPacket(&a, handle); got++; }
    if (got != RTL_RX_COUNT) { printf("FAIL: got %u of %u frames\n", got, RTL_RX_COUNT); return 1; }
    /* The next frames are received only if the driver acknowledged the full ring */
    for (i = 0; i < 3; i++) Arrive(&a);
    while (RtlGetRxPacket(&a, &handle, &packet, &length) == STATUS_SUCCESS) { RtlReleaseRxPacket(&a, handle); got++; }
    if (got != RTL_RX_COUNT + 3) { printf("FAIL: after a full ring the controller stays silent: %u frames, status %04x\n", got - RTL_RX_COUNT, Isr); return 1; }
    puts("realtek receive stall: PASS");
    return 0;
}
'''
handle_flags = re.search(r'#define HANDLE_FLAGS[^\n]*', (args.root / 'sdk/lib/drivers/basicnic/basicnic.h').read_text())
body = fixture + (handle_flags.group(0) if handle_flags else '#define HANDLE_FLAGS 0') + '\n' + '\n'.join(
    function(n) for n in ('RtlArmReceive', 'RtlAcknowledgeReceive', 'RtlGetRxPacket', 'RtlReleaseRxPacket')) + test
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'test.c').write_text(body)
    built = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if built.returncode:
        print(built.stderr[-3000:])
        raise SystemExit('the fixture did not build')
    raise SystemExit(subprocess.run([str(path / 'test')]).returncode)
