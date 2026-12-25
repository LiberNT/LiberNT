/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A debugger question that nobody is there to answer leaves the screen to its owner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd/kdconsole.c"
#include "ntos/kd/kdtransport.c"
#include "ntos/kdbg/kdbshim.c"
#include <hostrt.h>

KDP_DEBUG_MODE KdpDebugMode;
CPPORT SerialPortInfo;
USHORT KeProcessorLevel = 6;
PCONTEXT KdpReportedContext;
KPROCESSOR_MODE KdpReportedMode;
PKTHREAD KdbBreakRequestThread;
BOOLEAN KdBreakAfterSymbolLoad;

static CHAR Question[] = "Break repeatedly, break Once, Ignore, terminate Process or terminate Thread (boipt)? ";
static CHAR Key;
static LONGLONG Clock;
static BOOLEAN Entered;
static ULONG Takes, Gives, MouseOff, MouseOn, Shown, Polls;

CHAR KdbpTryGetCharSerial(ULONG Retry) { return (CHAR)-1; }
CHAR KdpUsbKeyboardTryGetChar(PULONG ScanCode) { *ScanCode = 0; return (CHAR)-1; }

CHAR KdbpTryGetCharKeyboard(PULONG ScanCode, ULONG Retry)
{
    CHAR Char = Key ? Key : (CHAR)-1;

    Polls++;
    *ScanCode = 0;
    Key = 0;
    return Char;
}

LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER Frequency)
{
    LARGE_INTEGER Now;

    if (Frequency != NULL)
        Frequency->QuadPart = 1000;
    Clock += 1000;
    Now.QuadPart = Clock;
    return Now;
}

SIZE_T NTAPI KdIoReadLine(PCHAR Buffer, SIZE_T Size)
{
    ULONG ScanCode;

    HOST_CHECK(Size >= 2);
    Buffer[0] = KdpReadTermKey(&ScanCode);
    Buffer[1] = ANSI_NULL;
    return 1;
}

BOOLEAN KdpScreenEnterStop(BOOLEAN Requested)
{
    HOST_CHECK(Requested && Takes == Gives && !Entered);
    Entered = TRUE;
    return TRUE;
}

/* The screen is taken when someone is waited for, and has to show the question by then */
VOID KdpScreenHoldOutput(BOOLEAN Hold)
{
    HOST_CHECK(!Hold && Entered && Shown == 1);
    Takes++;
}

VOID KdpScreenRelease(BOOLEAN DisplayAcquired)
{
    HOST_CHECK(DisplayAcquired && Takes == Gives + 1 && Entered);
    Entered = FALSE;
    Gives++;
}

VOID KdbPutsN(PCCH String, USHORT Length)
{
    if (Length == sizeof(Question) - 1 && !memcmp(String, Question, Length))
        Shown++;
}

VOID KbdDisableMouse(VOID) { MouseOff++; }
VOID KbdEnableMouse(VOID) { MouseOn++; }
VOID KdbPrintf(PCSTR Format, ...) { }
VOID KdbpCaptureOutput(PCCH String, USHORT Length) { }
VOID KdbSymzPrepareImage(PVOID ImageBase) { }
VOID KdbpArchPrepareContinue(PDBGKD_MANIPULATE_STATE64 State, PCONTEXT Context) { }
KD_CONTINUE_TYPE KdbEnterDebuggerException(PEXCEPTION_RECORD64 Record, KPROCESSOR_MODE Mode, PCONTEXT Context, BOOLEAN FirstChance) { return kdContinue; }
VOID KdbpSendCommandSerial(PCSTR Command) { }
BOOLEAN KdpNetPollBreakIn(VOID) { return FALSE; }
BOOLEAN KdpNetQueryAttached(PULONG Columns, PULONG Rows) { return FALSE; }
BOOLEAN KdpNetIsReady(VOID) { return FALSE; }
VOID KdpNetSendBytes(PCCH Buffer, ULONG Length) { }
BOOLEAN KdpFileRequestInProgress(VOID) { return FALSE; }
VOID NTAPI KdPortPutBufferEx(PCPPORT Port, PCCH Buffer, ULONG Length) { }
BOOLEAN NTAPI KdPortGetByteEx(PCPPORT Port, PUCHAR Byte) { return FALSE; }

static USHORT Ask(CHAR *Answer)
{
    DBGKD_DEBUG_IO DebugIo;
    CHAR Response[2] = { 'z', 'z' };
    STRING Header = { sizeof(DebugIo), sizeof(DebugIo), (PCHAR)&DebugIo };
    STRING Prompt = { sizeof(Question) - 1, sizeof(Question) - 1, Question };
    STRING Data = { 0, sizeof(Response), Response };
    ULONG Length = 0;

    Takes = Gives = MouseOff = MouseOn = Shown = Polls = 0;
    RtlZeroMemory(&DebugIo, sizeof(DebugIo));
    DebugIo.ApiNumber = DbgKdGetStringApi;
    DebugIo.u.GetString.LengthOfPromptString = Prompt.Length;
    DebugIo.u.GetString.LengthOfStringRead = sizeof(Response);
    KdbgSendPacket(PACKET_TYPE_KD_DEBUG_IO, &Header, &Prompt, NULL);
    HOST_CHECK(KdbgReceivePacket(PACKET_TYPE_KD_DEBUG_IO, &Header, &Data, &Length, NULL) == KdPacketReceived);
    HOST_CHECK(Length == Data.Length && DebugIo.ApiNumber == DbgKdGetStringApi);
    *Answer = Response[0];
    return Data.Length;
}

int main(void)
{
    ULONG Round;
    CHAR Answer;

    KdpDebugMode.File = TRUE;

    /* A failed check in a driver, on a machine nobody has typed at: asked twice, as at every boot of one */
    for (Round = 1; Round <= 2; Round++)
    {
        HOST_CHECK_MSG(Ask(&Answer) == 0 && Answer == ANSI_NULL, "question %u got an answer from nobody", Round);
        HOST_CHECK_MSG(Shown == 1, "question %u is in the log %u times", Round, Shown);
        HOST_CHECK_MSG(Polls == 0, "question %u waited for a key", Round);
        HOST_CHECK_MSG(Takes == 0, "question %u took the screen from its owner with nobody to read it", Round);
        HOST_CHECK_MSG(Gives == 0 && MouseOff == MouseOn, "question %u: %u gives, mouse %u/%u", Round, Gives, MouseOff, MouseOn);
    }

    /* Someone who is typing sees the question on the screen, and the answer arrives */
    KdpTerminalAnswered = TRUE;
    Key = 'i';
    HOST_CHECK_MSG(Ask(&Answer) == 1 && Answer == 'i', "the typed answer was lost");
    HOST_CHECK_MSG(Takes == 1 && Gives == 1 && MouseOff == 1 && MouseOn == 1, "%u takes, %u gives", Takes, Gives);
    HOST_CHECK(KdbBreakRequestThread == NULL);

    /* Someone who typed before and has left: the question ends by itself and the screen goes back */
    HOST_CHECK_MSG(Ask(&Answer) == 0 && Answer == ANSI_NULL, "an answer from nobody");
    HOST_CHECK_MSG(Takes == 1 && Gives == 1 && MouseOff == 1 && MouseOn == 1, "%u takes, %u gives", Takes, Gives);
    return HOST_CHECK_DONE();
}
