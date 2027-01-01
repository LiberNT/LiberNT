/*
 * PROJECT:     ReactOS Drivers
 * LICENSE:     BSD - See COPYING.ARM in the top level directory
 * FILE:        drivers/sac/driver/conmgr.c
 * PURPOSE:     Driver for the Server Administration Console (SAC) for EMS
 * PROGRAMMERS: ReactOS Portable Systems Group
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include "terminal.h"
#include <ntstrsafe.h>

#define ESCAPE '\x1B'
#define CONTROL_C '\x03'
#define DELETE_KEY '\x7F'

/* The last column stays free, and the console shows the character that is typed there over the one before */
#define MAX_LINE_LENGTH (SAC_VTUTF8_COL_WIDTH - 3)

#define WRITE_RETRIES 32
#define WRITE_RETRY_MILLISECONDS 10

typedef struct _CONSOLE_COMMAND
{
    PCSTR Name;
    VOID (NTAPI *Run)(VOID);
    VOID (NTAPI *RunWithArguments)(_In_ PCHAR Line);
    SAC_POST_COMMANDS RunLater;
} CONSOLE_COMMAND;

/* <esc><tab> shows the next channel, and a 0 after it goes back to the console */
typedef enum _KEY_SEQUENCE
{
    NoSequence,
    EscapeTyped,
    ChannelSwitched
} KEY_SEQUENCE;

static const GUID ConsoleChannelType =
    { 0x63D02270, 0x8AA4, 0x11D5, { 0xBC, 0xCF, 0x80, 0x6D, 0x61, 0x72, 0x69, 0x6F } };

KMUTEX CurrentChannelLock;
LONG CurrentChannelRefCount;
BOOLEAN GlobalPagingNeeded = TRUE;
BOOLEAN GlobalDoThreads;

/* The driver has a reference on the channel that is shown, and the console channel is its own */
static PSAC_CHANNEL ConsoleChannel;
static PSAC_CHANNEL ShownChannel;

static KEY_SEQUENCE KeySequence;
static BOOLEAN AfterReturn;
static CHAR CommandLine[MAX_LINE_LENGTH + 1];
static SAC_POST_COMMANDS PendingCommand;

VOID
NTAPI
SacPutString(
    _In_ PWCHAR String)
{
    ChannelOWrite(ConsoleChannel, (PCHAR)String, (ULONG)(wcslen(String) * sizeof(*String)));
}

BOOLEAN
NTAPI
SacPutSimpleMessage(
    _In_ ULONG MessageIndex)
{
    PWCHAR Text = GetMessage(MessageIndex);

    if (Text)
        SacPutString(Text);

    return Text != NULL;
}

BOOLEAN
NTAPI
ConMgrSimpleEventMessage(
    _In_ ULONG MessageIndex,
    _In_ BOOLEAN LockHeld)
{
    BOOLEAN IsKnown = GetMessage(MessageIndex) != NULL;

    if (!IsKnown)
        return FALSE;

    if (!LockHeld)
        LockTerminal();

    SacPutSimpleMessage(SAC_NEWLINE);
    SacPutSimpleMessage(MessageIndex);
    SacPutSimpleMessage(SAC_PROMPT);

    if (!LockHeld)
        UnlockTerminal();

    return TRUE;
}

NTSTATUS
NTAPI
ConMgrWriteData(
    _In_ PSAC_CHANNEL Channel,
    _In_reads_bytes_(BufferLength) PVOID Buffer,
    _In_ ULONG BufferLength)
{
    LARGE_INTEGER Delay = { .QuadPart = -10000LL * WRITE_RETRY_MILLISECONDS };
    ULONG Retries = 0;
    NTSTATUS Status;

    /* The terminal answers like this while it is busy */
    while ((Status = HeadlessDispatch(HeadlessCmdPutData, Buffer, BufferLength, NULL, NULL)) == STATUS_UNSUCCESSFUL &&
           Retries++ < WRITE_RETRIES)
    {
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }

    return Status;
}

NTSTATUS
NTAPI
ConMgrFlushData(
    _In_ PSAC_CHANNEL Channel)
{
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
ConMgrIsWriteEnabled(
    _In_ PSAC_CHANNEL Channel)
{
    return ChannelIsEqual(ShownChannel, &Channel->ChannelId);
}

NTSTATUS
NTAPI
ConMgrHandleEvent(
    _In_ ULONG EventCode,
    _In_ PSAC_CHANNEL Channel,
    _Out_ PVOID Data)
{
    /* TODO: report created and closed channels, channel output, command service changes and system shutdown */
    return STATUS_NOT_IMPLEMENTED;
}

static
NTSTATUS
ShowChannel(VOID)
{
    InterlockedExchange(&ShownChannel->WriteEnabled, TRUE);

    if (ShownChannel->Flags & SAC_CHANNEL_FLAG_REDRAW_EVENT)
        ChannelSetRedrawEvent(ShownChannel);

    return ChannelOFlush(ShownChannel);
}

/* Takes over the reference of the caller. The channel stays hidden until the next key is typed */
static
NTSTATUS
SwitchToChannel(
    _In_ PSAC_CHANNEL Channel)
{
    PSAC_CHANNEL Previous = ShownChannel;

    if (Previous->Flags & SAC_CHANNEL_FLAG_REDRAW_EVENT)
        ChannelClearRedrawEvent(Previous);

    InterlockedExchange(&Previous->WriteEnabled, FALSE);
    InterlockedExchange(&Channel->WriteEnabled, FALSE);
    ShownChannel = Channel;

    /* TODO: show the name, description and type of the channel and how to switch to it */
    return ChanMgrReleaseChannel(Previous);
}

static
NTSTATUS
SwitchToConsole(VOID)
{
    PSAC_CHANNEL Channel;
    NTSTATUS Status;

    Status = ChanMgrGetByHandle(ConsoleChannel->ChannelId, &Channel);
    return NT_SUCCESS(Status) ? SwitchToChannel(Channel) : Status;
}

static
NTSTATUS
SwitchToNextChannel(VOID)
{
    PSAC_CHANNEL Next = NULL;
    NTSTATUS Status;
    ULONG Index;

    Status = ChanMgrGetNextActiveChannel(ShownChannel, &Index, &Next);
    if (!NT_SUCCESS(Status))
        return Status;

    /* FIXME: the channel manager succeeds without a channel, it never looks for the next one */
    return Next ? SwitchToChannel(Next) : SwitchToConsole();
}

static
VOID
NTAPI
ShowLog(VOID)
{
    BOOLEAN InPages = GlobalPagingNeeded;

    HeadlessDispatch(HeadlessCmdDisplayLog, &InPages, sizeof(InPages), NULL, NULL);
}

static
VOID
NTAPI
StartCommandConsole(VOID)
{
    if (CommandConsoleLaunchingEnabled)
        DoCmdCommand(CommandLine);
    else
        SacPutSimpleMessage(SACDRV_148);
}

/* TODO: livedump and procdump, and the ProhibitedCommands policy in the parameters of the service */
static const CONSOLE_COMMAND ConsoleCommands[] =
{
    { "?", .Run = DoHelpCommand },
    { "ch", .RunWithArguments = DoChannelCommand },
    { "cmd", .Run = StartCommandConsole },
    { "crashdump", .Run = DoCrashCommand },
    { "d", .Run = ShowLog },
    { "f", .Run = DoFullInfoCommand },
    { "help", .Run = DoHelpCommand },
    { "i", .RunWithArguments = DoSetIpAddressCommand },
    { "id", .Run = DoMachineInformationCommand },
    { "k", .RunWithArguments = DoKillCommand },
    { "l", .RunWithArguments = DoLowerPriorityCommand },
    { "lock", .Run = DoLockCommand },
    { "m", .RunWithArguments = DoLimitMemoryCommand },
    { "p", .Run = DoPagingCommand },
    { "r", .RunWithArguments = DoRaisePriorityCommand },
    { "restart", .RunLater = Restart },
    { "s", .RunWithArguments = DoSetTimeCommand },
    { "shutdown", .RunLater = Shutdown },
    { "t", .Run = DoTlistCommand },
};

static
const CONSOLE_COMMAND *
FindCommand(VOID)
{
    const CONSOLE_COMMAND *Command;
    SIZE_T Length;

    for (Command = ConsoleCommands; Command < ConsoleCommands + RTL_NUMBER_OF(ConsoleCommands); Command++)
    {
        Length = strlen(Command->Name);
        if (strncmp(CommandLine, Command->Name, Length) != 0)
            continue;

        if (CommandLine[Length] == ANSI_NULL || (CommandLine[Length] == ' ' && Command->RunWithArguments))
            return Command;
    }

    return NULL;
}

static
VOID
RunCommandLine(VOID)
{
    const CONSOLE_COMMAND *Command = FindCommand();
    const ULONG Refusal = SAC_UNKNOWN_COMMAND;

    if (!Command)
        SacPutSimpleMessage(Refusal);
    else if (Command->Run)
        Command->Run();
    else if (Command->RunWithArguments)
        Command->RunWithArguments(CommandLine);
    else
        PendingCommand = Command->RunLater;
}

/* Moves what was typed from the channel to the command line, in small letters and without the blanks around it */
static
VOID
TakeCommandLine(VOID)
{
    ULONG Length = 0, End = 0, Size;
    WCHAR Character;

    while (NT_SUCCESS(ChannelIRead(ConsoleChannel, (PCHAR)&Character, sizeof(Character), &Size)) && Size != 0)
    {
        if ((Character == L' ' && Length == 0) || Length == MAX_LINE_LENGTH)
            continue;

        if (Character >= L'A' && Character <= L'Z')
            Character |= L' ';

        CommandLine[Length++] = (CHAR)Character;
        if (Character != L' ')
            End = Length;
    }

    CommandLine[End] = ANSI_NULL;
}

static
VOID
TypeOnConsole(
    _In_ CHAR Character)
{
    WCHAR Echo[] = { (UCHAR)Character, UNICODE_NULL };
    BOOLEAN EndsReturn = AfterReturn && Character == '\n';

    AfterReturn = (Character == '\r');
    if (EndsReturn)
        return;

    switch (Character)
    {
        case '\r':
        case '\n':
        case CONTROL_C:
            if (Character != CONTROL_C)
                SacPutString(L"\r\n");

            TakeCommandLine();
            if (CommandLine[0] != ANSI_NULL)
                RunCommandLine();

            SacPutSimpleMessage(SAC_PROMPT);
            break;

        case '\b':
        case DELETE_KEY:
            if (ChannelIBufferLength(ConsoleChannel) != 0)
            {
                ChannelIReadLast(ConsoleChannel);
                SacPutString(L"\b \b");
            }
            break;

        case '\t':
            SacPutString(L"\a");
            break;

        default:
            /* The commands need nothing outside ASCII */
            if ((UCHAR)Character > DELETE_KEY)
                break;

            if (ChannelIBufferLength(ConsoleChannel) >= MAX_LINE_LENGTH)
            {
                ChannelIReadLast(ConsoleChannel);
                SacPutString(L"\b");
            }

            ChannelIWrite(ConsoleChannel, &Character, sizeof(Character));
            SacPutString(Echo);
            break;
    }
}

static
NTSTATUS
TypeCharacter(
    _In_ CHAR Character)
{
    static CHAR Escape = ESCAPE;
    KEY_SEQUENCE Sequence = KeySequence;
    NTSTATUS Status = STATUS_SUCCESS;

    KeySequence = NoSequence;

    if (Character == ESCAPE && Sequence != EscapeTyped)
    {
        KeySequence = EscapeTyped;
    }
    else if (Character == '\t' && Sequence == EscapeTyped)
    {
        Status = SwitchToNextChannel();
        if (NT_SUCCESS(Status))
            KeySequence = ChannelSwitched;
    }
    else if (Character == '0' && Sequence == ChannelSwitched)
    {
        if (!ShownChannel->WriteEnabled)
            Status = SwitchToConsole();
    }
    else if (!ShownChannel->WriteEnabled)
    {
        Status = ShowChannel();
    }
    else
    {
        if (Character == ESCAPE)
            KeySequence = EscapeTyped;

        if (ShownChannel == ConsoleChannel)
        {
            TypeOnConsole(Character);
        }
        else
        {
            if (Sequence == EscapeTyped)
                ChannelIWrite(ShownChannel, &Escape, sizeof(Escape));

            ChannelIWrite(ShownChannel, &Character, sizeof(Character));
        }
    }

    return Status;
}

static
VOID
ReadTerminal(VOID)
{
    CHAR Character;

    LockTerminal();

    while (PendingCommand == Nothing && NT_SUCCESS(SerialBufferGetChar(&Character)))
    {
        if (!NT_SUCCESS(TypeCharacter(Character)))
            break;
    }

    UnlockTerminal();
}

VOID
NTAPI
ConMgrWorkerProcessEvents(
    _In_ PSAC_DEVICE_EXTENSION DeviceExtension)
{
    for (;;)
    {
        KeWaitForSingleObject(&DeviceExtension->Event, Executive, KernelMode, FALSE, NULL);
        if (DeviceExtension->RundownInProgress)
            return;

        ReadTerminal();

        if (PendingCommand != Nothing)
        {
            DoRebootCommand(PendingCommand == Restart);
            PendingCommand = Nothing;
        }
    }
}

static
NTSTATUS
StartConsoleChannel(VOID)
{
    static const UCHAR Greeting[] = { SAC_NEWLINE, SAC_INIT_STATUS, SAC_NEWLINE, SAC_PROMPT };
    PCWSTR Name = GetMessage(SAC_CHANNEL_NAME);
    PCWSTR Description = GetMessage(SAC_CHANNEL_DESCRIPTION);
    SAC_CHANNEL_ATTRIBUTES Attributes = { VtUtf8 };
    NTSTATUS Status;
    ULONG i;

    if (!Name || !Description)
        return STATUS_NO_MEMORY;

    Attributes.ChannelId = ConsoleChannelType;
    Attributes.Flag = SAC_CHANNEL_FLAG_INTERNAL | SAC_CHANNEL_FLAG_APPLICATION;
    RtlStringCbCopyW(Attributes.NameBuffer, sizeof(Attributes.NameBuffer), Name);
    RtlStringCbCopyW(Attributes.DescriptionBuffer, sizeof(Attributes.DescriptionBuffer), Description);

    Status = ChanMgrCreateChannel(&ConsoleChannel, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ChanMgrGetByHandle(ConsoleChannel->ChannelId, &ShownChannel);
    if (!NT_SUCCESS(Status))
    {
        ShownChannel = NULL;
        return Status;
    }

    HeadlessDispatch(HeadlessCmdClearDisplay, NULL, 0, NULL, NULL);

    for (i = 0; i < RTL_NUMBER_OF(Greeting); i++)
        SacPutSimpleMessage(Greeting[i]);

    return ShowChannel();
}

NTSTATUS
NTAPI
ConMgrInitialize(VOID)
{
    NTSTATUS Status;

    SacInitializeMutexLock();
    LockTerminal();
    Status = StartConsoleChannel();
    UnlockTerminal();
    return Status;
}

NTSTATUS
NTAPI
ConMgrShutdown(VOID)
{
    PSAC_CHANNEL Console = ConsoleChannel;
    PSAC_CHANNEL Shown = ShownChannel;

    ConsoleChannel = ShownChannel = NULL;

    if (Console)
        ChannelClose(Console);

    if (Shown)
        ChanMgrReleaseChannel(Shown);

    return STATUS_SUCCESS;
}
