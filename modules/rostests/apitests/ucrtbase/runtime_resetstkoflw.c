/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate stack-overflow recovery
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <winternl.h>
#include <ntstatus.h>
#include <excpt.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef int (__cdecl *RESETSTKOFLW_FN)(void);

#ifdef __clang__
#pragma clang diagnostic ignored "-Winfinite-recursion"
#elif defined(__GNUC__) && (__GNUC__ >= 12)
#pragma GCC diagnostic ignored "-Winfinite-recursion"
#endif

static const char TraceName[] = "ucrtbase-resetstkoflw.trace";
static volatile unsigned RecursionSink;

static void WriteTrace(const char *Text)
{
    int fd = _open(TraceName, _O_WRONLY | _O_CREAT | _O_APPEND, _S_IREAD | _S_IWRITE);
    if (fd >= 0)
    {
        _write(fd, Text, (unsigned int)strlen(Text));
        _close(fd);
    }
}

static RESETSTKOFLW_FN ResolveResetStackOverflow(void)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");

    if (Ucrtbase == NULL)
        return NULL;
    return (RESETSTKOFLW_FN)GetProcAddress(Ucrtbase, "_resetstkoflw");
}

DECLSPEC_NOINLINE
static void OverflowRecursion(unsigned int Depth)
{
    volatile char Frame[1536];

    Frame[0] = (char)Depth;
    Frame[sizeof(Frame) - 1] = (char)(Depth + 1);
    RecursionSink += (unsigned char)Frame[0] + (unsigned char)Frame[sizeof(Frame) - 1];
    OverflowRecursion(Depth + 1);
    RecursionSink += (unsigned char)Frame[0] + (unsigned char)Frame[sizeof(Frame) - 1];
}

DECLSPEC_NOINLINE
static unsigned int BoundedRecursion(unsigned int Depth)
{
    volatile char Frame[256];
    unsigned int Result;

    Frame[0] = (char)Depth;
    if (Depth == 0)
        return 0;
    Result = BoundedRecursion(Depth - 1);
    return Result + 1 + ((unsigned char)Frame[0] & 0);
}

START_TEST(runtime_resetstkoflw_child)
{
    const char *Mode = getenv("UCRTBASE_RESET_MODE");
    RESETSTKOFLW_FN ResetStackOverflow = ResolveResetStackOverflow();
    char Result[160];

    if (Mode == NULL)
        _exit(2);
    if (ResetStackOverflow == NULL)
    {
        WriteTrace("noexport;");
        _exit(2);
    }

    if (!strcmp(Mode, "plain"))
    {
        int First;
        int FirstError;
        int Second;
        int SecondError;

        errno = 7;
        First = ResetStackOverflow();
        FirstError = errno;
        errno = 8;
        Second = ResetStackOverflow();
        SecondError = errno;
        sprintf(Result, "plain:%d:%d:%d:%d;", First, FirstError, Second, SecondError);
        WriteTrace(Result);
        _exit(82);
    }

    if (!strcmp(Mode, "overflow"))
    {
        int Caught = 0;
        int First = -1;
        int FirstError = -1;
        int Second = -1;
        int SecondError = -1;
        unsigned int Bounded;

        __try
        {
            OverflowRecursion(0);
        }
        __except(GetExceptionCode() == STATUS_STACK_OVERFLOW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            Caught = 1;
            errno = 7;
            First = ResetStackOverflow();
            FirstError = errno;
            errno = 9;
            Second = ResetStackOverflow();
            SecondError = errno;
        }
        __endtry

        Bounded = BoundedRecursion(20);
        sprintf(Result, "overflow:%d:%d:%d:%d:%d:%u;", Caught, First, FirstError, Second, SecondError, Bounded);
        WriteTrace(Result);
        _exit(83);
    }

    WriteTrace("badmode;");
    _exit(2);
}

static void RunResetCase(const char *ExePath, const char *Mode, DWORD ExpectedExit, const char *ExpectedTrace)
{
    char CommandLine[MAX_PATH + 80];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD WaitResult;
    DWORD ExitCode = 0;
    int fd;
    char Trace[160];
    int TraceLength;
    BOOL Created;

    remove(TraceName);
    ok_bool_true(SetEnvironmentVariableA("UCRTBASE_RESET_MODE", Mode), "SetEnvironmentVariableA");
    sprintf(CommandLine, "\"%s\" runtime_resetstkoflw_child", ExePath);
    memset(&StartupInfo, 0, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    memset(&ProcessInfo, 0, sizeof(ProcessInfo));
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    SetEnvironmentVariableA("UCRTBASE_RESET_MODE", NULL);
    ok_bool_true(Created, "CreateProcessA");
    if (!Created)
        return;

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 10000);
    ok_int(WaitResult, WAIT_OBJECT_0);
    ok_bool_true(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess");
    ok_int(ExitCode, ExpectedExit);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    fd = _open(TraceName, _O_RDONLY | _O_BINARY);
    ok(fd >= 0, "trace open returned %d, errno %d\n", fd, errno);
    if (fd < 0)
    {
        remove(TraceName);
        return;
    }
    memset(Trace, 0, sizeof(Trace));
    TraceLength = _read(fd, Trace, sizeof(Trace) - 1);
    ok_int(TraceLength, (int)strlen(ExpectedTrace));
    ok_str(Trace, ExpectedTrace);
    _close(fd);
    ok_int(remove(TraceName), 0);
}

START_TEST(runtime_resetstkoflw)
{
    char ExePath[MAX_PATH];
    DWORD Length = GetModuleFileNameA(NULL, ExePath, ARRAYSIZE(ExePath));

    ok(Length != 0 && Length < ARRAYSIZE(ExePath), "GetModuleFileNameA returned %lu\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(ExePath))
        return;

    RunResetCase(ExePath, "plain", 82, "plain:1:7:1:8;");
    RunResetCase(ExePath, "overflow", 83, "overflow:1:1:7:1:9:20;");
}
