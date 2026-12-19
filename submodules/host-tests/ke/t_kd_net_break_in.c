/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network terminal is polled on every tick of a running system, and read only by a stopped one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd/kdconsole.c"
#undef DPRINT
#undef DPRINT1
#include "ntos/kd/kdcomterm.c"
#undef DPRINT
#undef DPRINT1
#include "ntos/kd/kdnetio.c"
#include <hostrt.h>

KDP_DEBUG_MODE KdpDebugMode;
static ULONG Reads, Polls;
static BOOLEAN Break;
static UCHAR SerialByte;

static BOOLEAN NTAPI NetRead(PUCHAR Byte) { Reads++; return FALSE; }
static BOOLEAN NTAPI NetPoll(VOID) { Polls++; return Break; }
static VOID NTAPI NetWrite(const CHAR *Buffer, ULONG Length) { }

BOOLEAN NTAPI KdbpAcquireLock(PKSPIN_LOCK SpinLock, PKIRQL OldIrql) { return TRUE; }
VOID NTAPI KdbpReleaseLock(PKSPIN_LOCK SpinLock, KIRQL OldIrql, BOOLEAN Acquired) { }

BOOLEAN NTAPI KdPortGetByteEx(PCPPORT Port, PUCHAR Byte)
{
    *Byte = SerialByte;
    return SerialByte != 0;
}

int main(void)
{
    ULONG i;

    KdpNetInterface.Read = NetRead;
    KdpNetInterface.Poll = NetPoll;
    KdpNetInterface.Write = NetWrite;
    KdpNetReady = TRUE;

    /* A read tells the transport that the system is stopped, so a running one must never do it */
    for (i = 0; i < 4; i++)
    {
        KdpDebugMode.Value = 0;
        KdpDebugMode.Net = TRUE;
        KdpDebugMode.Serial = i & 1;
        KdTermSerial = i == 3;
        Reads = Polls = 0;
        HOST_CHECK(!KdpTerminalPollBreakIn());
        HOST_CHECK_MSG(!Reads && Polls == 1, "terminal %u: a running system read the network terminal %u times, polled %u", i, Reads, Polls);
    }

    /* A system that prints between any two ticks still hears the request to stop */
    Break = TRUE;
    KdpNetPrint("log", 3);
    HOST_CHECK_MSG(KdpTerminalPollBreakIn(), "a request to stop was missed after output");
    Break = FALSE;

    SerialByte = 'a';
    HOST_CHECK(!KdpTerminalPollBreakIn());
    SerialByte = 0x03;
    HOST_CHECK(KdpTerminalPollBreakIn());
    KdpDebugMode.Serial = FALSE;
    HOST_CHECK(!KdpTerminalPollBreakIn());

    /* The prompt of a stopped system does read it */
    SerialByte = 0;
    Reads = 0;
    HOST_CHECK(KdbpTryGetCharSerial(0) == (CHAR)-1 && Reads == 1);
    return HOST_CHECK_DONE();
}
