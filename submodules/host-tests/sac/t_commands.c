/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the commands typed on the console do, from the typed line to the answer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/sac/driver/conmgr.c"
#include "drivers/sac/driver/concmd.c"
#include "sacstubs.h"

#include <sys/wait.h>
#include <unistd.h>

#define SECOND 10000000LL
#define REFUSED STATUS_PRIVILEGE_NOT_HELD
#define REFUSED_TEXT "<status C0000061>"

BOOLEAN CommandConsoleLaunchingEnabled;
static SAC_CHANNEL Console;
static SAC_DEVICE_EXTENSION Extension;
static CHAR Typing[SAC_VTUTF8_COL_WIDTH];
static const CHAR *Typed;
static WCHAR Line[SAC_VTUTF8_COL_WIDTH];
static ULONG LineLength;
static CHAR Output[1024];
static BOOLEAN Woken, NoFailureText;

/* Every case has a process of its own */
static int CountPipe[2];

static VOID FinishCase(VOID)
{
    unsigned int Counts[2] = {HostChecks, HostCheckFailures};

    fflush(NULL);
    _exit(write(CountPipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
}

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
        FinishCase();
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

/* The channel of the console: a line that is typed, and the messages that are shown */
NTSTATUS NTAPI SerialBufferGetChar(PCHAR Char)
{
    if (!*Typed)
        return STATUS_NO_DATA_DETECTED;
    *Char = *Typed++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ChannelIWrite(PSAC_CHANNEL Channel, PCHAR Buffer, ULONG BufferSize)
{
    HOST_CHECK(BufferSize == 1 && LineLength < RTL_NUMBER_OF(Line));
    Line[LineLength++] = (UCHAR)*Buffer;
    return STATUS_SUCCESS;
}

WCHAR NTAPI ChannelIReadLast(PSAC_CHANNEL Channel) { return LineLength ? Line[--LineLength] : UNICODE_NULL; }
ULONG NTAPI ChannelIBufferLength(PSAC_CHANNEL Channel) { return LineLength; }

NTSTATUS NTAPI ChannelIRead(PSAC_CHANNEL Channel, PCHAR Buffer, ULONG BufferSize, PULONG ResultBufferSize)
{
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
    PWCHAR Text = (PWCHAR)Buffer;
    SIZE_T Length = strlen(Output);
    ULONG i;

    if (Text[0] != L'<')
        return STATUS_SUCCESS;
    HOST_CHECK(Length + BufferSize / sizeof(WCHAR) < sizeof(Output));
    for (i = 0; i < BufferSize / sizeof(WCHAR); i++)
        Output[Length + i] = (CHAR)Text[i];
    Output[Length + i] = ANSI_NULL;
    return STATUS_SUCCESS;
}

PWCHAR NTAPI GetMessage(ULONG MessageIndex)
{
    static WCHAR Messages[SAC_MAX_MESSAGES][8];

    HOST_CHECK(MessageIndex < SAC_MAX_MESSAGES);
    if (MessageIndex == SAC_FAIL_PROMPT)
        return NoFailureText ? NULL : L"<status %X>";
    _swprintf(Messages[MessageIndex], L"<%u>", MessageIndex);
    return Messages[MessageIndex];
}

ULONG NTAPI GetMessageLineCount(ULONG MessageIndex) { return 1; }

/* The clock starts with the system and moves only while a thread waits */
static LONGLONG Now;

static VOID SetUptime(LONGLONG Time)
{
    Now = Time;
    SharedUserData->TickCountQuad = Now / KeQueryTimeIncrement();
}

static VOID Wait(PLARGE_INTEGER Time)
{
    HOST_CHECK_MSG(Time->QuadPart <= 0, "the wait ends %lld s after the year 1601 has begun", (long long)(Time->QuadPart / SECOND));
    if (Time->QuadPart < 0)
        SetUptime(Now - Time->QuadPart);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (Object == &CurrentChannelLock)
        return STATUS_SUCCESS;
    if (Object == &Extension.Event)
    {
        Extension.RundownInProgress = Woken;
        Woken = TRUE;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Timeout != NULL);
    Wait(Timeout);
    return STATUS_TIMEOUT;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN WaitNext) { return 0; }

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    Wait(Interval);
    return STATUS_SUCCESS;
}

/* What the commands reach */
static ULONG Shutdowns, Queries, ListSize;
static SHUTDOWN_ACTION Action;
static LONGLONG ShutdownTime;
static BOOLEAN Paging;
static LONG FailingClass = -1;

NTSTATUS NTAPI NtShutdownSystem(SHUTDOWN_ACTION ShutdownAction)
{
    Shutdowns++;
    Action = ShutdownAction;
    ShutdownTime = Now;
    return REFUSED;
}

VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HOST_CHECK(Code == MANUALLY_INITIATED_CRASH && !P1 && !P2 && !P3 && !P4);
    FinishCase();
    __builtin_unreachable();
}

NTSTATUS NTAPI HeadlessDispatch(HEADLESS_CMD Command, PVOID InputBuffer, SIZE_T InputBufferSize, PVOID OutputBuffer, PSIZE_T OutputBufferSize)
{
    HOST_CHECK(Command == HeadlessCmdDisplayLog && InputBufferSize == sizeof(BOOLEAN));
    Paging = *(PBOOLEAN)InputBuffer;
    return STATUS_SUCCESS;
}

static VOID SetName(PUNICODE_STRING String, PVOID Buffer, PCWSTR Name)
{
    String->Length = String->MaximumLength = (USHORT)(wcslen(Name) * sizeof(WCHAR));
    String->Buffer = Buffer;
    memcpy(Buffer, Name, String->Length);
}

NTSTATUS NTAPI ZwQuerySystemInformation(SYSTEM_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG ReturnLength)
{
    PSYSTEM_PAGEFILE_INFORMATION File = Buffer;
    PSYSTEM_PROCESS_INFORMATION Process = Buffer;
    ULONG Size;

    Queries++;
    switch (Class)
    {
        case SystemBasicInformation: Size = sizeof(SYSTEM_BASIC_INFORMATION); break;
        case SystemPerformanceInformation: Size = sizeof(SYSTEM_PERFORMANCE_INFORMATION); break;
        case SystemTimeOfDayInformation: Size = sizeof(SYSTEM_TIMEOFDAY_INFORMATION); break;
        case SystemFileCacheInformation: Size = sizeof(SYSTEM_FILECACHE_INFORMATION); break;
        case SystemPageFileInformation: Size = sizeof(*File) + 32; break;
        case SystemProcessInformation: Size = ListSize; break;
        default: HostFail("class %u", Class);
    }
    if (ReturnLength)
        *ReturnLength = Size;
    if ((LONG)Class == FailingClass)
        return STATUS_ACCESS_DENIED;
    if (Length < Size)
        return STATUS_INFO_LENGTH_MISMATCH;
    memset(Buffer, 0, Size);
    if (Class == SystemPageFileInformation)
        SetName(&File->PageFileName, File + 1, L"\\??\\C:\\page.sys");
    if (Class == SystemProcessInformation)
    {
        /* The idle process has no name */
        Process->NextEntryOffset = sizeof(*Process);
        SetName(&Process[1].ImageName, Process + 2, L"System");
    }
    return STATUS_SUCCESS;
}

static VOID Run(const CHAR *Text)
{
    snprintf(Typing, sizeof(Typing), "%s\r", Text);
    Typed = Typing;
    Output[0] = ANSI_NULL;
    Shutdowns = Queries = 0;
    Woken = FALSE;
    ConMgrWorkerProcessEvents(&Extension);
    HOST_CHECK(!CurrentChannelRefCount && ExecutePostConsumerCommand == Nothing);
}

static VOID CheckAnswer(const CHAR *Text, const CHAR *Expected)
{
    Run(Text);
    HOST_CHECK_MSG(!strcmp(Output, Expected), "\"%s\" shows %s, not %s", Text, Output, Expected);
}

static VOID TestThreads(VOID)
{
    HOST_CHECK(!GlobalDoThreads);
    CheckAnswer("f", "<7><3>");
    HOST_CHECK(GlobalDoThreads);
    CheckAnswer("f", "<8><3>");
    HOST_CHECK(!GlobalDoThreads);
}

static VOID TestPaging(VOID)
{
    CheckAnswer("d", "<3>");
    HOST_CHECK_MSG(Paging, "the log is not shown in pages from the start");
    CheckAnswer("p", "<10><3>");
    CheckAnswer("d", "<3>");
    HOST_CHECK_MSG(!Paging, "paging is reported as off, and the log is shown in pages");
    CheckAnswer("p", "<9><3>");
    CheckAnswer("d", "<3>");
    HOST_CHECK_MSG(Paging, "paging is reported as on, and the log is not shown in pages");
}

static VOID TestHelp(VOID)
{
    static const CHAR Expected[] = "<112><119><12><13><14><15><16><31><18><19><32><20><21><22><23><24><25><27><28><29><3>";

    CheckAnswer("?", Expected);
    CheckAnswer("help", Expected);
}

static VOID TestWithoutAnswer(VOID)
{
    static const CHAR *const Lines[] = { "id", "lock", "ch", "ch -l", "k 4", "l 4", "r 4", "m 4 5", "s", "s 1/1/2026 10:00", "i", "i 1 2 3 4" };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Lines); i++)
        CheckAnswer(Lines[i], "<3>");
    CheckAnswer("cmd", "<148><3>");
    CommandConsoleLaunchingEnabled = TRUE;
    CheckAnswer("cmd", "<3>");
    HOST_CHECK(!Shutdowns && !Allocations);
}

static VOID TestCrash(VOID)
{
    Run("crashdump");
    HOST_CHECK_MSG(FALSE, "the system goes on after a crash");
}

static VOID CheckPowerCommand(const CHAR *Text, SHUTDOWN_ACTION Expected, const CHAR *Announcement, const CHAR *Failure)
{
    static const LONGLONG Uptimes[] = { 0, 10 * SECOND, 59 * SECOND, 60 * SECOND, 3600 * SECOND, 1000LL * 86400 * SECOND };
    CHAR Answer[128];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Uptimes); i++)
    {
        BOOLEAN Early = Uptimes[i] < 60 * SECOND;

        SetUptime(Uptimes[i]);
        snprintf(Answer, sizeof(Answer), "<3>%s%s" REFUSED_TEXT, Early ? Announcement : "", Failure);
        CheckAnswer(Text, Answer);
        HOST_CHECK(Shutdowns == 1);
        HOST_CHECK_MSG(Action == Expected, "\"%s\" asks for action %u", Text, Action);
        HOST_CHECK_MSG(Early ? ShutdownTime >= 60 * SECOND && ShutdownTime <= 61 * SECOND : ShutdownTime == Uptimes[i],
                       "\"%s\" %lld s after the start runs after %lld s", Text, (long long)(Uptimes[i] / SECOND), (long long)(ShutdownTime / SECOND));
    }
}

static VOID TestRestart(VOID) { CheckPowerCommand("restart", ShutdownReboot, "<2><114><3>", "<66>"); }
static VOID TestShutdown(VOID) { CheckPowerCommand("shutdown", ShutdownPowerOff, "<2><115><3>", "<65>"); }

static VOID TestRefusedRestart(VOID)
{
    SetUptime(3600 * SECOND);
    ResetStubs(1);
    Run("restart");
    HOST_CHECK(Shutdowns == 1);
    HOST_CHECK_MSG(strstr(Output, REFUSED_TEXT) != NULL, "a restart that is refused shows %s", Output);
    ResetStubs(0);
    NoFailureText = TRUE;
    CheckAnswer("restart", "<3><66>");
}

static VOID TestTaskList(VOID)
{
    static const ULONG Classes[] = { SystemBasicInformation, SystemPerformanceInformation, SystemTimeOfDayInformation, SystemFileCacheInformation, SystemProcessInformation };
    ULONG i;

    ListSize = 1024;
    for (i = 1; i <= 3; i++, ListSize += 100000)
    {
        FailAllocation = Allocations + i;
        CheckAnswer("t", "<11><3>");
        HOST_CHECK(Blocks <= 1);
    }
    for (ListSize = 1024; ListSize < 40000; ListSize += 1000)
    {
        CheckAnswer("t", "<3>");
        HOST_CHECK(Queries >= 6 && Blocks <= 1);
    }
    for (i = 0; i < RTL_NUMBER_OF(Classes); i++)
    {
        FailingClass = Classes[i];
        CheckAnswer("t", "<68><status C0000022><3>");
        HOST_CHECK(Blocks <= 1);
    }
    FailingClass = SystemPageFileInformation;
    CheckAnswer("t", "<3>");
}

int main(void)
{
    SacInitializeMutexLock();
    SacChannel = CurrentChannel = &Console;
    Console.WriteEnabled = 1;
    RUN_CASE(TestThreads);
    RUN_CASE(TestPaging);
    RUN_CASE(TestHelp);
    RUN_CASE(TestWithoutAnswer);
    RUN_CASE(TestCrash);
    RUN_CASE(TestRestart);
    RUN_CASE(TestShutdown);
    RUN_CASE(TestRefusedRestart);
    RUN_CASE(TestTaskList);
    return HOST_CHECK_DONE();
}
