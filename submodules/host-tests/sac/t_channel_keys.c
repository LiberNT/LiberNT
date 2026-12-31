/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console with its real channel, from the keys that are typed to the bytes on the terminal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/conmgr.c"
#include "drivers/sac/driver/chanmgr.c"
#include "drivers/sac/driver/channel.c"
#include "drivers/sac/driver/cmdchan.c"
#include "drivers/sac/driver/rawchan.c"
#include "drivers/sac/driver/vtutf8chan.c"
#include "drivers/sac/driver/utf8.c"
#include "sacstubs.h"

#include <sys/wait.h>
#include <unistd.h>

BOOLEAN CommandConsoleLaunchingEnabled;
static SAC_DEVICE_EXTENSION Extension;
static const CHAR *Typed;
static CHAR Terminal[0x8000];
static ULONG Shown, Lists, Busy, Writes, Delays;
static BOOLEAN Woken;

/* Every case has a process of its own */
static int CountPipe[2];

static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(CountPipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(CountPipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(CountPipe[1]);
    waitpid(Child, &Status, 0);
    if (read(CountPipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(CountPipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

/* Only one thread runs, so a lock that is not free never will be */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Object == &Extension.Event)
    {
        Extension.RundownInProgress = Woken;
        Woken = TRUE;
        return STATUS_SUCCESS;
    }
    if (Header->SignalState <= 0)
        HostFail("waits forever for a lock");
    Header->SignalState--;
    return STATUS_SUCCESS;
}

static LONG Release(PDISPATCHER_HEADER Header)
{
    HOST_CHECK(Header->SignalState == 0);
    return Header->SignalState++;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN WaitNext) { return Release(&Mutex->Header); }
LONG NTAPI KeReleaseSemaphore(PRKSEMAPHORE Semaphore, KPRIORITY Increment, LONG Adjustment, BOOLEAN WaitNext) { return Release(&Semaphore->Header); }

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Interval->QuadPart == -100000);
    Delays++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ExUuidCreate(UUID *Uuid)
{
    static ULONG Number;

    *Uuid = (GUID){ ++Number };
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Command, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer, PSIZE_T OutputBufferSize)
{
    if (Command != HeadlessCmdPutData)
        return STATUS_SUCCESS;
    Writes++;
    if (Busy)
    {
        Busy--;
        return STATUS_UNSUCCESSFUL;
    }
    HOST_CHECK(Shown + InputBufferSize < sizeof(Terminal));
    memcpy(Terminal + Shown, InputBuffer, InputBufferSize);
    Shown += (ULONG)InputBufferSize;
    Terminal[Shown] = ANSI_NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SerialBufferGetChar(PCHAR Char)
{
    if (!*Typed)
        return STATUS_NO_DATA_DETECTED;
    *Char = *Typed++;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI VerifyEventWaitable(HANDLE Handle, PVOID *WaitObject, PVOID *ActualWaitObject) { return FALSE; }

PWCHAR NTAPI GetMessage(ULONG MessageIndex)
{
    switch (MessageIndex)
    {
        case SAC_NEWLINE: return L"\r\n";
        case SAC_PROMPT: return L"SAC>";
        case SAC_INIT_STATUS: return L"ready";
        case SAC_UNKNOWN_COMMAND: return L"unknown";
        case SAC_CHANNEL_NAME: return L"SAC";
        case SAC_CHANNEL_DESCRIPTION: return L"console";
        case SAC_RESTART_PROMPT: return L"restarting";
        default: return NULL;
    }
}

VOID NTAPI DoTlistCommand(VOID) { Lists++; }
#define COMMAND(Name, Parameters) VOID NTAPI Name Parameters { HOST_CHECK_MSG(FALSE, "%s was not typed", #Name); }
COMMAND(DoHelpCommand, (VOID))
COMMAND(DoFullInfoCommand, (VOID))
COMMAND(DoPagingCommand, (VOID))
COMMAND(DoMachineInformationCommand, (VOID))
COMMAND(DoCrashCommand, (VOID))
COMMAND(DoLockCommand, (VOID))
COMMAND(DoCmdCommand, (PCHAR Text))
COMMAND(DoChannelCommand, (PCHAR Text))
COMMAND(DoKillCommand, (PCHAR Text))
COMMAND(DoLowerPriorityCommand, (PCHAR Text))
COMMAND(DoRaisePriorityCommand, (PCHAR Text))
COMMAND(DoLimitMemoryCommand, (PCHAR Text))
COMMAND(DoSetTimeCommand, (PCHAR Text))
COMMAND(DoSetIpAddressCommand, (PCHAR Text))
COMMAND(DoRebootCommand, (BOOLEAN Reboot))

static VOID Clear(VOID)
{
    Shown = Lists = Writes = Delays = 0;
    Terminal[0] = ANSI_NULL;
}

static VOID Start(VOID)
{
    static CHAR ConversionBuffer[PAGE_SIZE];

    Utf8ConversionBuffer = ConversionBuffer;
    HOST_CHECK(ChanMgrInitialize() == STATUS_SUCCESS);
    HOST_CHECK(ConMgrInitialize() == STATUS_SUCCESS);
    HOST_CHECK(CurrentChannelRefCount == 0);
}

static VOID Type(const CHAR *Text)
{
    Clear();
    Typed = Text;
    Woken = FALSE;
    ConMgrWorkerProcessEvents(&Extension);
    HOST_CHECK(CurrentChannelRefCount == 0);
}

static VOID TestGreeting(VOID)
{
    PCHAR Ready, Prompt;

    Start();
    Ready = strstr(Terminal, "ready");
    Prompt = strstr(Terminal, "SAC>");
    HOST_CHECK_MSG(Ready && Prompt && Ready < Prompt, "the terminal shows \"%s\"", Terminal);
}

static VOID TestCommandLine(VOID)
{
    Start();
    Type("T \r");
    HOST_CHECK(Lists == 1);
    HOST_CHECK_MSG(strstr(Terminal, "T") && strstr(Terminal, "SAC>") && !strstr(Terminal, "unknown"), "the terminal shows \"%s\"", Terminal);
    Type("nothing\r");
    HOST_CHECK(!Lists && strstr(Terminal, "unknown") && strstr(Terminal, "SAC>"));
}

/* The bytes of a character outside ASCII come one by one, and the channel puts them together */
static VOID TestOtherCharacters(VOID)
{
    ULONG i;

    Start();
    Type("t\xC3\xA9\xE2\x82\xAC");
    for (i = 0; i < Shown && !(Terminal[i] & 0x80); i++);
    HOST_CHECK_MSG(i == Shown, "byte %#x is shown", (UCHAR)Terminal[i]);
    Type("\r");
    HOST_CHECK_MSG(Lists == 1, "what is run is not what is shown");
}

/* There is no channel but the console, so the next one is the console again */
static VOID TestNextChannel(VOID)
{
    Start();
    Type("\x1B\t");
    HOST_CHECK(!Lists && !strstr(Terminal, "SAC>"));
    Type("t");
    HOST_CHECK_MSG(strstr(Terminal, "SAC>") != NULL, "the key does not show the channel, but \"%s\"", Terminal);
    Type("t\r");
    HOST_CHECK_MSG(Lists == 1, "the key that shows the channel is a part of the line");
}

static VOID TestBackToConsole(VOID)
{
    Start();
    Type("\x1B\t0");
    HOST_CHECK(!Lists && !strstr(Terminal, "SAC>"));
    Type("0t\r");
    HOST_CHECK_MSG(Lists == 1 && !strstr(Terminal, "unknown"), "the terminal shows \"%s\"", Terminal);
}

static VOID TestManySwitches(VOID)
{
    ULONG i;

    Start();
    for (i = 0; i < 100; i++)
        Type("\x1B\t\x1B\t0x");
    Type("t\r");
    HOST_CHECK(Lists == 1);
}

static VOID TestEventMessage(VOID)
{
    PCHAR Text;

    Start();
    Clear();
    HOST_CHECK(ConMgrSimpleEventMessage(SAC_RESTART_PROMPT, FALSE));
    Text = strstr(Terminal, "restarting");
    HOST_CHECK(Text && strstr(Text, "SAC>") && CurrentChannelRefCount == 0);
    Clear();
    SacAcquireMutexLock();
    HOST_CHECK(ConMgrSimpleEventMessage(SAC_RESTART_PROMPT, TRUE) && CurrentChannelRefCount == 1);
    SacReleaseMutexLock();
    HOST_CHECK(strstr(Terminal, "restarting") != NULL);
    Clear();
    HOST_CHECK(!ConMgrSimpleEventMessage(SACDRV_7, FALSE) && !SacPutSimpleMessage(SACDRV_7) && !Shown && CurrentChannelRefCount == 0);
}

static VOID CheckBusy(ULONG Times)
{
    CHAR Text[] = "text";

    Clear();
    Busy = Times;
    HOST_CHECK(ConMgrWriteData(NULL, Text, 4) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Terminal, "text") && Writes == Times + 1 && Delays == Times, "%u writes, %u delays", Writes, Delays);
}

static VOID TestBusyTerminal(VOID)
{
    CheckBusy(0);
    CheckBusy(1);
    CheckBusy(31);
}

static VOID TestDeadTerminal(VOID)
{
    CHAR Text[] = "text";
    NTSTATUS Status;

    CheckBusy(32);
    Clear();
    Busy = 1000;
    Status = ConMgrWriteData(NULL, Text, 4);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL && Writes == 33 && !Shown, "%u writes, status %#x", Writes, (unsigned)Status);
}

static VOID TestClosedChannel(VOID)
{
    static SAC_CHANNEL Channel = { .ChannelId = { { 0x1234 } }, .ChannelType = Raw, .ChannelStatus = Active };

    Start();
    SacInitializeLock(&Channel.ChannelAttributeLock);
    HOST_CHECK(!ConMgrIsWriteEnabled(&Channel) && ConMgrFlushData(&Channel) == STATUS_SUCCESS);
    HOST_CHECK(ChanMgrCloseChannel(&Channel) == STATUS_SUCCESS && !ChannelIsActive(&Channel));
    HOST_CHECK(ChanMgrCloseChannel(&Channel) == STATUS_ALREADY_DISCONNECTED);
}

static VOID TestShutdown(VOID)
{
    HOST_CHECK(ConMgrShutdown() == STATUS_SUCCESS);
    Start();
    HOST_CHECK(ConMgrShutdown() == STATUS_SUCCESS);
    HOST_CHECK(ConMgrShutdown() == STATUS_SUCCESS);
}

int main(void)
{
    RUN_CASE(TestGreeting);
    RUN_CASE(TestCommandLine);
    RUN_CASE(TestOtherCharacters);
    RUN_CASE(TestNextChannel);
    RUN_CASE(TestBackToConsole);
    RUN_CASE(TestManySwitches);
    RUN_CASE(TestEventMessage);
    RUN_CASE(TestBusyTerminal);
    RUN_CASE(TestDeadTerminal);
    RUN_CASE(TestClosedChannel);
    RUN_CASE(TestShutdown);
    return HOST_CHECK_DONE();
}
