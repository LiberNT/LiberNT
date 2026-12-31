/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network that shares the debugger's adapter goes on while the debugger is turned off
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kdport.c"
#include "kd_enable_extracted.h"
#include <hostrt.h>

BOOLEAN KdpDebuggerStructuresInitialized, KdEnteredDebugger, KdpPortLocked, KdpControlCPressed;
BOOLEAN KdDebuggerEnabled, KdPitchDebugger, KdBlockEnable, KdPreviouslyEnabled;
ULONG KdDisableCount;
KSPIN_LOCK KdpDebuggerLock;
volatile PKPRCB KdpPortOwnerPrcb;
KD_CONTEXT KdpContext;
PKDEBUG_ROUTINE KiDebugRoutine;
static KUSER_SHARED_DATA SharedData;
PKUSER_SHARED_DATA MmWriteableSharedUserData = &SharedData;

static ULONG Queued, Moved;
static BOOLEAN BreakRequested;

NTSTATUS NTAPI KdpAllowDisable(VOID) { return STATUS_SUCCESS; }
BOOLEAN NTAPI KdpTrap(PKTRAP_FRAME T, PKEXCEPTION_FRAME E, PEXCEPTION_RECORD R, PCONTEXT C, KPROCESSOR_MODE M, BOOLEAN S)
{
    (void)T; (void)E; (void)R; (void)C; (void)M; (void)S;
    return FALSE;
}
BOOLEAN NTAPI KdpStub(PKTRAP_FRAME T, PKEXCEPTION_FRAME E, PEXCEPTION_RECORD R, PCONTEXT C, KPROCESSOR_MODE M, BOOLEAN S)
{
    return KdpTrap(T, E, R, C, M, S);
}

static KDSTATUS NTAPI Receive(ULONG Type, PSTRING Header, PSTRING Data, PULONG Length, PKD_CONTEXT Context)
{
    BOOLEAN Break = BreakRequested;

    HOST_CHECK(Type == PACKET_TYPE_KD_POLL_BREAKIN && !Header && !Data && !Length && !Context);
    HOST_CHECK(KdpPortLocked && KdpPortOwnerPrcb == KeGetCurrentPrcb());
    HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL);
    Moved += Queued;
    Queued = 0;
    BreakRequested = FALSE;
    return Break ? KdPacketReceived : KdPacketTimedOut;
}

static const KD_LINK Link = { .Receive = Receive };
const KD_LINK *KdpDebugLink = &Link;

static VOID Poll(PCSTR Case, BOOLEAN Break, BOOLEAN ExpectedBreak, BOOLEAN ExpectedMove)
{
    ULONG Before = Moved;

    Queued = 3;
    BreakRequested = Break;
    KdpControlCPressed = FALSE;
    HOST_CHECK_MSG(KdPollBreakIn() == ExpectedBreak, "%s: wrong answer", Case);
    HOST_CHECK_MSG(KdpControlCPressed == ExpectedBreak, "%s: wrong break-in state", Case);
    HOST_CHECK_MSG(Moved - Before == (ExpectedMove ? 3 : 0), "%s: %lu frames moved", Case, (unsigned long)(Moved - Before));
    HOST_CHECK_MSG(!KdpPortLocked && !KdpPortOwnerPrcb && KeGetCurrentIrql() == PASSIVE_LEVEL, "%s: the link is still held", Case);
}

int main(void)
{
    KeInitializeSpinLock(&KdpDebuggerLock);
    KdDebuggerEnabled = FALSE;
    Poll("no debugger was set up", TRUE, FALSE, FALSE);

    KdpDebuggerStructuresInitialized = TRUE;
    KdPitchDebugger = TRUE;
    KdDisableCount = 1;
    Poll("the transport could not start", TRUE, FALSE, FALSE);
    KdPitchDebugger = FALSE;
    Poll("off from the start until a crash", TRUE, FALSE, TRUE);
    KdDisableCount = 0;

    KdDebuggerEnabled = TRUE;
    Poll("debugger on", FALSE, FALSE, TRUE);
    Poll("debugger on, break-in", TRUE, TRUE, TRUE);

    HOST_CHECK(KdDisableDebuggerWithLock(TRUE) == STATUS_SUCCESS && !KdDebuggerEnabled && KiDebugRoutine == KdpStub);
    Poll("debugger off", FALSE, FALSE, TRUE);
    Poll("debugger off, break-in", TRUE, FALSE, TRUE);
    HOST_CHECK(KdDisableDebuggerWithLock(TRUE) == STATUS_SUCCESS && KdDisableCount == 2);
    Poll("debugger off twice", FALSE, FALSE, TRUE);

    KdpContext.KdpControlCPending = TRUE;
    Poll("debugger off, a request already noticed", FALSE, FALSE, TRUE);
    HOST_CHECK(KdpContext.KdpControlCPending);
    KdpContext.KdpControlCPending = FALSE;

    KdEnteredDebugger = TRUE;
    Poll("inside the debugger", TRUE, FALSE, FALSE);
    KdEnteredDebugger = FALSE;

    HOST_CHECK(KdEnableDebuggerWithLock(TRUE) == STATUS_SUCCESS && !KdDebuggerEnabled);
    Poll("still off once", FALSE, FALSE, TRUE);
    HOST_CHECK(KdEnableDebuggerWithLock(TRUE) == STATUS_SUCCESS && KdDebuggerEnabled && KiDebugRoutine == KdpTrap);
    Poll("debugger on again", FALSE, FALSE, TRUE);
    Poll("debugger on again, break-in", TRUE, TRUE, TRUE);
    return HOST_CHECK_DONE();
}
