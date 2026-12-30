/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A request of the debugger host to switch processors is carried out and does not resume the machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kdengine.c"
#include <hostrt.h>

USHORT KeProcessorLevel;
ULONG KeProcessorCount = 4;
KD_CONTEXT KdpContext;
BOOLEAN KdpContextSent;
BOOLEAN KdDebuggerNotPresent;
CHAR KdpMessageBuffer[KDP_MSG_BUFFER_SIZE];
CHAR KdpResponseBuffer[KDP_RESPONSE_SIZE];
PCONTEXT KdpReportedContext;

static KIPCR Pcr;
static CONTEXT Context;
static ULONG Sends, Requests, Switches, SwitchedTo;
static KCONTINUE_STATUS SwitchResult;

static VOID NTAPI Send(ULONG Type, PSTRING Header, PSTRING Data, PKD_CONTEXT KdContext)
{
    HOST_CHECK(Type == PACKET_TYPE_KD_STATE_CHANGE64);
    Sends++;
}

/* The host asks for processor 3 first and lets the machine go when it is told about a stop again */
static KDSTATUS NTAPI Receive(ULONG Type, PSTRING Header, PSTRING Data, PULONG Length, PKD_CONTEXT KdContext)
{
    PDBGKD_MANIPULATE_STATE64 State = (PDBGKD_MANIPULATE_STATE64)Header->Buffer;

    RtlZeroMemory(State, sizeof(*State));
    Header->Length = sizeof(*State);
    *Length = 0;
    if (++Requests == 1)
    {
        State->ApiNumber = DbgKdSwitchProcessor;
        State->Processor = 3;
    }
    else
    {
        State->ApiNumber = DbgKdContinueApi;
        State->u.Continue.ContinueStatus = DBG_CONTINUE;
    }
    return KdPacketReceived;
}

static const KD_LINK Link = { .Send = Send, .Receive = Receive };
const KD_LINK *KdpDebugLink = &Link;

BOOLEAN KdpExternalDebugger(VOID) { return FALSE; }
VOID NTAPI KdpMoveMemory(PVOID Destination, PVOID Source, SIZE_T Length) { memmove(Destination, Source, Length); }
VOID NTAPI KdpZeroMemory(PVOID Destination, SIZE_T Length) { memset(Destination, 0, Length); }
VOID NTAPI KdpSetContextState(PDBGKD_ANY_WAIT_STATE_CHANGE WaitStateChange, PCONTEXT Registers) { }
NTSTATUS NTAPI KdpCopyMemoryChunks(ULONG64 Address, PVOID Buffer, ULONG TotalSize, ULONG ChunkSize, ULONG Flags, PULONG ActualSize)
{
    *ActualSize = 0;
    return STATUS_SUCCESS;
}

KCONTINUE_STATUS NTAPI KxSwitchKdProcessor(ULONG ProcessorIndex)
{
    Switches++;
    SwitchedTo = ProcessorIndex;
    return SwitchResult;
}

static VOID Stop(PCSTR Name, KCONTINUE_STATUS Result, BOOLEAN Handled, ULONG ExpectedSends)
{
    EXCEPTION_RECORD Record = { .ExceptionCode = STATUS_BREAKPOINT };
    BOOLEAN Answer;

    Sends = Requests = Switches = 0;
    SwitchResult = Result;
    Answer = KdpReportExceptionStateChange(&Record, &Context, FALSE);
    HOST_CHECK_MSG(Switches == 1 && SwitchedTo == 3, "%s: %u switches", Name, Switches);
    HOST_CHECK_MSG(Answer == Handled, "%s: handled %u", Name, Answer);
    HOST_CHECK_MSG(Sends == ExpectedSends, "%s: %u reports", Name, Sends);
}

int main(void)
{
    Pcr.Self = (PKPCR)&Pcr;
    Pcr.CurrentPrcb = &Pcr.Prcb;
    HostUseProcessorBlock(&Pcr);

    Stop("the debugger came back", ContinueProcessorReselected, TRUE, 2);
    Stop("the other processor let the machine go", ContinueSuccess, TRUE, 1);

    Sends = Requests = Switches = 0;
    SwitchResult = ContinueNextProcessor;
    HOST_CHECK(KdReportProcessorChange() == ContinueNextProcessor);
    HOST_CHECK_MSG(Switches == 1 && Sends == 1, "%u switches, %u reports", Switches, Sends);

    return HOST_CHECK_DONE();
}
