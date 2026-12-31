/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the characters typed on the SAC console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/sacdrv.h"
#include "hostcheck.h"

#include "drivers/sac/driver/conmgr.c"

#define LINE_LIMIT (SAC_VTUTF8_COL_WIDTH - 2)

static SAC_CHANNEL Console;
static WCHAR Line[256];
static ULONG LineLength;
static WCHAR Output[1024];
static ULONG OutputLength;
static const CHAR *Typed;
static const CHAR *Command;
static ULONG Commands, Prompts;

ULONG SACDebug;
BOOLEAN CommandConsoleLaunchingEnabled;

NTSTATUS NTAPI SerialBufferGetChar(PCHAR Char)
{
    if (!*Typed)
        return STATUS_NO_DATA_DETECTED;
    *Char = *Typed++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelIWrite(PSAC_CHANNEL Channel, PCHAR Buffer, ULONG BufferSize)
{
    HOST_CHECK(Channel == &Console && BufferSize == 1 && LineLength < RTL_NUMBER_OF(Line));
    Line[LineLength++] = (UCHAR)*Buffer;
    return STATUS_SUCCESS;
}

WCHAR NTAPI ChannelIReadLast(PSAC_CHANNEL Channel)
{
    return LineLength ? Line[--LineLength] : UNICODE_NULL;
}

ULONG NTAPI ChannelIBufferLength(PSAC_CHANNEL Channel)
{
    return LineLength;
}

NTSTATUS NTAPI ChannelIRead(PSAC_CHANNEL Channel, PCHAR Buffer, ULONG BufferSize, PULONG ResultBufferSize)
{
    HOST_CHECK(BufferSize == sizeof(WCHAR));
    *ResultBufferSize = 0;
    if (LineLength)
    {
        memcpy(Buffer, Line, sizeof(WCHAR));
        memmove(Line, Line + 1, --LineLength * sizeof(WCHAR));
        *ResultBufferSize = sizeof(WCHAR);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelOWrite(PSAC_CHANNEL Channel, PCHAR Buffer, ULONG BufferSize)
{
    HOST_CHECK(Channel == &Console && OutputLength + BufferSize / sizeof(WCHAR) < RTL_NUMBER_OF(Output));
    memcpy(Output + OutputLength, Buffer, BufferSize);
    OutputLength += BufferSize / sizeof(WCHAR);
    Output[OutputLength] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

PWCHAR NTAPI GetMessage(ULONG MessageIndex)
{
    static WCHAR Empty[1];

    if (MessageIndex == SAC_PROMPT)
        Prompts++;
    else if (MessageIndex == SAC_UNKNOWN_COMMAND)
        Command = "unknown", Commands++;
    else if (MessageIndex == SACDRV_148)
        Command = "disabled", Commands++;
    return Empty;
}

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Request, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer, PSIZE_T OutputBufferSize)
{
    HOST_CHECK(Request == HeadlessCmdDisplayLog && InputBufferSize == sizeof(BOOLEAN));
    Command = "log";
    Commands++;
    return STATUS_SUCCESS;
}

#define COMMAND(Name, Parameters, Text) \
    VOID NTAPI Name Parameters { Command = Text; Commands++; }

COMMAND(DoTlistCommand, (VOID), "tlist")
COMMAND(DoHelpCommand, (VOID), "help")
COMMAND(DoFullInfoCommand, (VOID), "full")
COMMAND(DoPagingCommand, (VOID), "paging")
COMMAND(DoMachineInformationCommand, (VOID), "id")
COMMAND(DoCrashCommand, (VOID), "crash")
COMMAND(DoLockCommand, (VOID), "lock")
COMMAND(DoCmdCommand, (PCHAR Text), "cmd")
COMMAND(DoChannelCommand, (PCHAR Text), "channel")
COMMAND(DoKillCommand, (PCHAR Text), "kill")
COMMAND(DoLowerPriorityCommand, (PCHAR Text), "lower")
COMMAND(DoRaisePriorityCommand, (PCHAR Text), "raise")
COMMAND(DoLimitMemoryCommand, (PCHAR Text), "limit")
COMMAND(DoSetTimeCommand, (PCHAR Text), "time")
COMMAND(DoSetIpAddressCommand, (PCHAR Text), "ip")

static VOID Type(const CHAR *Text)
{
    OutputLength = 0;
    Output[0] = UNICODE_NULL;
    Typed = Text;
    Command = NULL;
    Commands = Prompts = 0;
    ReadTerminal();
    HOST_CHECK(CurrentChannelRefCount == 0 && KeReadStateMutex(&CurrentChannelLock) == 1);
}

static BOOLEAN IsOutput(const CHAR *Text)
{
    ULONG i;

    for (i = 0; Text[i] && Output[i] == (UCHAR)Text[i]; i++);
    return !Text[i] && i == OutputLength;
}

static VOID CheckCommand(const CHAR *Text, const CHAR *Expected)
{
    CHAR Typing[96];

    snprintf(Typing, sizeof(Typing), "%s\r", Text);
    Type(Typing);
    HOST_CHECK_MSG(Expected ? (Commands == 1 && !strcmp(Command, Expected)) : !Commands,
                   "\"%s\" ran %s, not %s", Text, Command ? Command : "nothing", Expected ? Expected : "nothing");
    HOST_CHECK_MSG(Prompts == 1 && !LineLength, "\"%s\" left %u prompts and %u characters", Text, Prompts, LineLength);
}

static VOID TestFullLine(VOID)
{
    CHAR Text[LINE_LIMIT + 2];

    memset(Text, 'a', sizeof(Text));
    Text[LINE_LIMIT - 1] = ANSI_NULL;
    Type(Text);
    HOST_CHECK(IsOutput(Text) && LineLength == LINE_LIMIT - 1);
    Type("b");
    HOST_CHECK_MSG(IsOutput("\bb"), "the character that replaces the last one is not shown over it");
    HOST_CHECK(LineLength == LINE_LIMIT - 1 && Line[LINE_LIMIT - 2] == L'b' && Line[LINE_LIMIT - 3] == L'a');
    Type("cd");
    HOST_CHECK(IsOutput("\bc\bd") && LineLength == LINE_LIMIT - 1 && Line[LINE_LIMIT - 2] == L'd');
    Type("\r");
    Text[LINE_LIMIT - 2] = 'd';
    HOST_CHECK(!strcmp(CommandLine, Text) && Commands == 1 && Prompts == 1);
}

static VOID TestLineEnds(VOID)
{
    Type("t\r");
    HOST_CHECK(Commands == 1 && Prompts == 1 && IsOutput("t\r\n"));
    Type("\n");
    HOST_CHECK_MSG(!Commands && !Prompts && !OutputLength, "the line feed of a CR LF pair ran an empty line");
    Type("t\r\nt\r\n");
    HOST_CHECK_MSG(Commands == 2 && Prompts == 2 && IsOutput("t\r\nt\r\n"), "two lines gave %u prompts", Prompts);
    Type("t\n");
    HOST_CHECK(Commands == 1 && Prompts == 1);
    Type("\n");
    HOST_CHECK_MSG(!Commands && Prompts == 1, "a second line feed did not run an empty line");
    Type("t\x03");
    HOST_CHECK(Commands == 1 && Prompts == 1 && IsOutput("t"));
}

static VOID TestEditing(VOID)
{
    Type("tx\b");
    HOST_CHECK(IsOutput("tx\b \b") && LineLength == 1 && Line[0] == L't');
    Type("\x7F\x7F");
    HOST_CHECK(IsOutput("\b \b") && !LineLength);
    Type("t\tx");
    HOST_CHECK(IsOutput("t\ax") && LineLength == 2);
    Type("\r");
    HOST_CHECK(!strcmp(CommandLine, "tx"));
    Type(" \t  KILL Me \r");
    HOST_CHECK(!strcmp(CommandLine, "kill me"));
}

static VOID TestCommands(VOID)
{
    CommandConsoleLaunchingEnabled = TRUE;
    CheckCommand("", NULL);
    CheckCommand("   ", NULL);
    CheckCommand("t", "tlist");
    CheckCommand("?", "help");
    CheckCommand("help", "help");
    CheckCommand("hel", "unknown");
    CheckCommand("f", "full");
    CheckCommand("p", "paging");
    CheckCommand("id", "id");
    CheckCommand("crashdump", "crash");
    CheckCommand("crash", "unknown");
    CheckCommand("lock", "lock");
    CheckCommand("d", "log");
    CheckCommand("cmd", "cmd");
    CheckCommand("ch", "channel");
    CheckCommand("ch -l", "channel");
    CheckCommand("chx", "unknown");
    CheckCommand("k", "kill");
    CheckCommand("k 4", "kill");
    CheckCommand("kx", "unknown");
    CheckCommand("l 4", "lower");
    CheckCommand("r 4", "raise");
    CheckCommand("m 4 5", "limit");
    CheckCommand("s", "time");
    CheckCommand("s 1", "time");
    CheckCommand("sx", "unknown");
    CheckCommand("i", "ip");
    CheckCommand("i 1", "ip");
    CheckCommand("ix", "unknown");
    CheckCommand("x", "unknown");
    CommandConsoleLaunchingEnabled = FALSE;
    CheckCommand("cmd", "disabled");
}

/* Only a command that takes arguments may be followed by something */
static VOID TestWholeCommands(VOID)
{
    static const CHAR *const Lines[] = { "tx", "t 1", "helpme", "help me", "format", "paging", "p off", "idle", "crashdumps", "locks", "dir",
                                         "cmdx", "cmd /c", "shutdownx", "shutdown now", "restarts", "restart later" };
    ULONG i;

    CommandConsoleLaunchingEnabled = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Lines); i++)
    {
        CheckCommand(Lines[i], "unknown");
        HOST_CHECK_MSG(PendingCommand == Nothing, "\"%s\" stops the system", Lines[i]);
        PendingCommand = Nothing;
    }
}

/* What is not shown must not be in the line that is run either */
static VOID TestOtherCharacters(VOID)
{
    Type("k\xC3\xA9 4\xE2\x82\xAC");
    HOST_CHECK_MSG(IsOutput("k 4"), "%u characters are shown, not 3", OutputLength);
    HOST_CHECK_MSG(LineLength == 3, "%u characters are in the line, not 3", LineLength);
    Type("\r");
    HOST_CHECK(!strcmp(CommandLine, "k 4") && Commands == 1 && Command && !strcmp(Command, "kill"));
}

static VOID TestPostCommands(VOID)
{
    Type("shutdown\rt\r");
    HOST_CHECK(PendingCommand == Shutdown && !Commands && Prompts == 1 && *Typed == 't');
    PendingCommand = Nothing;
    Type("restart\r");
    HOST_CHECK(PendingCommand == Restart && !Commands && Prompts == 1);
    PendingCommand = Nothing;
}

int main(void)
{
    SacInitializeMutexLock();
    ConsoleChannel = ShownChannel = &Console;
    Console.WriteEnabled = 1;
    TestCommands();
    TestWholeCommands();
    TestEditing();
    TestOtherCharacters();
    TestPostCommands();
    TestLineEnds();
    TestFullLine();
    return HOST_CHECK_DONE();
}
