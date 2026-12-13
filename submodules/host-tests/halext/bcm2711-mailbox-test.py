# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Pin the BCM2711 property mailbox's outbox wait, reply matching and lost-reply handling
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
root = args.root / "hal/halext/bcm2711"
source = (root / "bcm2711_vc.c").read_text()
header = (root / "bcm2711_vc.h").read_text()
defines = "\n".join(line for line in header.splitlines() if line.startswith(("#define BCM2711_VC_", "#define RPI_MBOX_")))
state = source[source.index("typedef struct _BCM2711_VC_MBOX"):source.index("static\nNTSTATUS\nBcm2711VcEnsureInit(")]
prop = source[source.index("BOOLEAN\nHalpBcm2711VcMailboxProperty("):source.index("BOOLEAN\nHalpBcm2711VcSetPowerState(")]

fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG;
typedef int32_t NTSTATUS;
typedef unsigned char BOOLEAN, KIRQL, *PUCHAR;
typedef void VOID, *PVOID;
typedef int KSPIN_LOCK;
#define TRUE 1
#define FALSE 0
#define FORCEINLINE static inline
#define _In_
#define _Inout_updates_bytes_(n)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define RtlCopyMemory memcpy
#define DPRINT1(...) ((void)0)
#define KeAcquireSpinLock(l, i) (assert(!*(l)), *(l) = 1, *(i) = 0)
#define KeReleaseSpinLock(l, i) (assert(*(l) == 1), *(l) = 0)
static ULONG MboxRead(ULONG Offset);
static void MboxWrite(ULONG Offset, ULONG Value);
static uint8_t *Regs;
#define READ_REGISTER_ULONG(p) MboxRead((ULONG)((uint8_t *)(p) - Regs))
#define WRITE_REGISTER_ULONG(p, v) MboxWrite((ULONG)((uint8_t *)(p) - Regs), (v))
static unsigned long Stalls;
#define KeStallExecutionProcessor(us) ((void)(us), ++Stalls)
static BOOLEAN Bcm2711Detected = TRUE;
""" + defines + "\n" + state + r"""
static NTSTATUS Bcm2711VcEnsureInit(VOID) { return STATUS_SUCCESS; }
""" + prop

cases = r"""
static uint8_t RegisterWindow[0x40];
static ULONG Shared[64] __attribute__((aligned(16)));
static ULONG Queue[8], QueueHead, QueueTail;
static ULONG TxFullReads, Writes, Written, WroteWhileFull, Stale;
static int Reply;

static void Push(ULONG Value) { Queue[QueueTail++ % 8] = Value; }

static ULONG MboxRead(ULONG Offset)
{
    if (Offset == BCM2711_VC_MBOX_TX_STATUS)
        return TxFullReads ? (--TxFullReads, BCM2711_VC_MBOX_STATUS_FULL) : 0;
    if (Offset == BCM2711_VC_MBOX_STATUS)
        return QueueHead == QueueTail ? BCM2711_VC_MBOX_STATUS_EMPTY : 0;
    assert(Offset == BCM2711_VC_MBOX_READ && QueueHead != QueueTail);
    ULONG Value = Queue[QueueHead++ % 8];
    if (Value == Written)
    {
        Shared[1] = BCM2711_VC_RESPONSE_SUCCESS;
        Shared[6] |= BCM2711_VC_POWER_STATE_ON;
    }
    return Value;
}

static void MboxWrite(ULONG Offset, ULONG Value)
{
    assert(Offset == BCM2711_VC_MBOX_WRITE);
    WroteWhileFull |= TxFullReads != 0;
    ++Writes;
    Written = Value;
    if (Stale) Push(Stale);
    if (Reply) Push(Value);
}

static BOOLEAN Request(ULONG *Message)
{
    Message[0] = 32; Message[1] = BCM2711_VC_REQUEST_CODE; Message[2] = BCM2711_VC_TAG_SET_POWER_STATE;
    Message[3] = 8; Message[4] = 8; Message[5] = RPI_MBOX_POWER_STATE_USB_HCD;
    Message[6] = BCM2711_VC_POWER_STATE_ON | BCM2711_VC_POWER_STATE_WAIT; Message[7] = BCM2711_VC_TAG_END;
    return HalpBcm2711VcMailboxProperty(Message, 32);
}

int main(void)
{
    ULONG Message[8];
    const ULONG Expected = (ULONG)((((ULONGLONG)0x3ec000 | BCM2711_VC_BUS_ALIAS) & ~0xFULL) | BCM2711_VC_MBOX_CHANNEL_PROP);

    Regs = RegisterWindow;
    Bcm2711Vc.VirtBase = RegisterWindow;
    Bcm2711Vc.BufferVa = Shared;
    Bcm2711Vc.BufferPhys = 0x3ec000;
    Bcm2711Vc.Mapped = Bcm2711Vc.Initialized = TRUE;

    Push(0xC0001008);
    TxFullReads = 3;
    Reply = 1;
    assert(Request(Message) && Writes == 1 && Written == Expected && !WroteWhileFull);
    assert(Message[1] == BCM2711_VC_RESPONSE_SUCCESS && (Message[6] & BCM2711_VC_POWER_STATE_ON));
    assert(QueueHead == QueueTail);

    Stale = 0xC0002008;
    assert(Request(Message) && Writes == 2 && Message[1] == BCM2711_VC_RESPONSE_SUCCESS);
    Stale = 0;

    Reply = 0;
    Stalls = 0;
    assert(!Request(Message) && Writes == 3 && Stalls >= BCM2711_VC_POLL_MAX);
    Reply = 1;
    assert(!Request(Message) && Writes == 3);
    Push(Expected);
    assert(Request(Message) && Writes == 4 && Message[1] == BCM2711_VC_RESPONSE_SUCCESS && QueueHead == QueueTail);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "bcm2711-mailbox-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g", "-x", "c", "-", "-o", str(exe)],
                   input=fixture + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("bcm2711 mailbox: pass")
