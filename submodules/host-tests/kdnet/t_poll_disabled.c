/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network that shares the debugger's adapter goes on while the debugger is turned off and after a sleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kdport.c"
#include "kd_enable_extracted.h"
#include "ntos/kd/kd.h"
#include "ntos/kd/kdterminal.h"
#include <kdterm.h>
#include <hostrt.h>

/* The link's own names, as its source has them */
#undef KdSave
#undef KdRestore

static KD_TERMINAL_INTERFACE KdpNetInterface;
static KSPIN_LOCK KdpNetSpinLock;
static volatile BOOLEAN KdpNetReady;

#include "kd_netio_extracted.h"
#include "kd_lifecycle_extracted.h"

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

static ULONG SerialStarts, Saved, Restored;
static BOOLEAN Refused;

KDP_DEBUG_MODE KdpDebugMode;
CPPORT KdpSerialPort;
ULONG KdpSerialPortNumber;
BOOLEAN KdTermSerial, KdTermReportsSize;

BOOLEAN NTAPI KdPortInitializeEx(PCPPORT PortInformation, ULONG ComPortNumber)
{
    SerialStarts++;
    return TRUE;
}

BOOLEAN NTAPI KdbpAcquireLock(PKSPIN_LOCK SpinLock, PKIRQL OldIrql)
{
    HOST_CHECK(SpinLock == &KdpNetSpinLock);
    KeRaiseIrql(HIGH_LEVEL, OldIrql);
    if (Refused)
        return FALSE;
    KxAcquireSpinLock(SpinLock);
    return TRUE;
}

VOID NTAPI KdbpReleaseLock(PKSPIN_LOCK SpinLock, KIRQL OldIrql, BOOLEAN LockAcquired)
{
    if (LockAcquired)
        KxReleaseSpinLock(SpinLock);
    KeLowerIrql(OldIrql);
}

static VOID CheckHeld(void)
{
    HOST_CHECK(KdpPortLocked && KdpPortOwnerPrcb == KeGetCurrentPrcb() && KeGetCurrentIrql() == HIGH_LEVEL);
    HOST_CHECK(KdpNetSpinLock != 0);
}

static VOID NTAPI TerminalSave(VOID) { CheckHeld(); Saved++; }
static VOID NTAPI TerminalRestore(VOID) { CheckHeld(); Restored++; }

/* The way the power manager goes to sleep and comes back */
static VOID Sleep(PCSTR Case, ULONG Expected, ULONG ExpectedSerial)
{
    Saved = Restored = SerialStarts = 0;
    KdpPortLock();
    HOST_CHECK(NT_SUCCESS(KdSave(TRUE)));
    KdpPortUnlock();
    HOST_CHECK_MSG(Saved == Expected && !Restored && !SerialStarts, "%s: saved %lu times", Case, (unsigned long)Saved);
    KdpPortLock();
    HOST_CHECK(NT_SUCCESS(KdRestore(TRUE)));
    KdpPortUnlock();
    HOST_CHECK_MSG(Saved == Expected && Restored == Expected, "%s: restored %lu times", Case, (unsigned long)Restored);
    HOST_CHECK_MSG(SerialStarts == ExpectedSerial, "%s: the port was set up %lu times", Case, (unsigned long)SerialStarts);
    HOST_CHECK_MSG(!KdpPortLocked && KeGetCurrentIrql() == PASSIVE_LEVEL && KdpNetSpinLock == 0,
                   "%s: a lock is still held", Case);
}

static VOID TestSleep(void)
{
    KeInitializeSpinLock(&KdpNetSpinLock);
#if KD_TERMINAL_INTERFACE_VERSION >= 4
    KdpNetInterface.Save = TerminalSave;
    KdpNetInterface.Restore = TerminalRestore;
#else
    (void)TerminalSave;
    (void)TerminalRestore;
#endif
    KdpNetReady = TRUE;
    Sleep("network", 1, 0);
    KdpDebugMode.Serial = TRUE;
    Sleep("network and serial", 1, 1);
    KdpNetReady = FALSE;
    Sleep("serial", 0, 1);
    KdpDebugMode.Serial = FALSE;
    Sleep("no terminal", 0, 0);

    /* A frozen processor may still write to the network while the machine is stopped in the debugger */
    KdpNetReady = Refused = TRUE;
    Sleep("the terminal is busy", 0, 0);
    Refused = FALSE;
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
    TestSleep();
    return HOST_CHECK_DONE();
}
