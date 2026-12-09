/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate on-exit tables and quick process exit
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char TraceName[] = "ucrtbase-quick-exit.trace";
static unsigned CallbackCount;
static char CallbackOrder[16];

static int __cdecl OnexitFirst(void)
{
    if (CallbackCount < sizeof(CallbackOrder) - 1)
        CallbackOrder[CallbackCount] = '1';
    ++CallbackCount;
    return 11;
}

static int __cdecl OnexitSecond(void)
{
    if (CallbackCount < sizeof(CallbackOrder) - 1)
        CallbackOrder[CallbackCount] = '2';
    ++CallbackCount;
    return 22;
}

static int __cdecl OnexitThird(void)
{
    if (CallbackCount < sizeof(CallbackOrder) - 1)
        CallbackOrder[CallbackCount] = '3';
    ++CallbackCount;
    return 33;
}

static void ResetErrno(void)
{
    errno = 17;
}

static void ResetCallbacks(void)
{
    CallbackCount = 0;
    memset(CallbackOrder, 0, sizeof(CallbackOrder));
}

static void WriteTrace(const char *Text)
{
    int fd = _open(TraceName, _O_WRONLY | _O_CREAT | _O_APPEND, _S_IREAD | _S_IWRITE);
    if (fd >= 0)
    {
        _write(fd, Text, (unsigned int)strlen(Text));
        _close(fd);
    }
}

static void __cdecl QuickFirst(void)
{
    WriteTrace("q1;");
}

static void __cdecl QuickSecond(void)
{
    WriteTrace("q2;");
}

static void __cdecl QuickThird(void)
{
    WriteTrace("q3;");
}

static void __cdecl NormalExitTrace(void)
{
    WriteTrace("atexit;");
}

START_TEST(runtime_onexit_table)
{
    _onexit_table_t Table;

    ResetErrno();
    ok_int(_initialize_onexit_table(NULL), -1);
    ok_int(errno, 17);
    ResetErrno();
    ok_int(_register_onexit_function(NULL, OnexitFirst), -1);
    ok_int(errno, 17);
    ResetErrno();
    ok_int(_execute_onexit_table(NULL), -1);
    ok_int(errno, 17);

    memset(&Table, 0, sizeof(Table));
    ResetErrno();
    ok_int(_initialize_onexit_table(&Table), 0);
    ok_int(errno, 17);
    ResetErrno();
    ok_int(_initialize_onexit_table(&Table), 0);
    ok_int(errno, 17);

    ResetCallbacks();
    ResetErrno();
    ok_int(_register_onexit_function(&Table, OnexitFirst), 0);
    ok_int(_register_onexit_function(&Table, OnexitSecond), 0);
    ok_int(_register_onexit_function(&Table, OnexitSecond), 0);
    ok_int(_register_onexit_function(&Table, OnexitThird), 0);
    ok_int(errno, 17);
    ResetErrno();
    ok_int(_execute_onexit_table(&Table), 0);
    ok_int(errno, 17);
    ok_int(CallbackCount, 4);
    ok_str(CallbackOrder, "3221");

    ResetCallbacks();
    ResetErrno();
    ok_int(_execute_onexit_table(&Table), 0);
    ok_int(errno, 17);
    ok_int(CallbackCount, 0);

    ResetErrno();
    ok_int(_initialize_onexit_table(&Table), 0);
    ok_int(errno, 17);
    ResetCallbacks();
    ok_int(_register_onexit_function(&Table, OnexitFirst), 0);
    ok_int(_execute_onexit_table(&Table), 0);
    ok_int(CallbackCount, 1);
    ok_str(CallbackOrder, "1");
}

START_TEST(runtime_quick_exit_child)
{
    char Registration[64];
    int First = _crt_at_quick_exit(QuickFirst);
    int SecondA = _crt_at_quick_exit(QuickSecond);
    int SecondB = _crt_at_quick_exit(QuickSecond);
    int Third = _crt_at_quick_exit(QuickThird);
    int Normal = _crt_atexit(NormalExitTrace);

    sprintf(Registration, "r%d%d%d%d%d;", First, SecondA, SecondB, Third, Normal);
    WriteTrace(Registration);
    quick_exit(73);
    WriteTrace("returned;");
}

START_TEST(runtime_quick_exit)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH + 64];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD Length;
    DWORD WaitResult;
    DWORD ExitCode = 0;
    int fd;
    char Trace[128];
    int TraceLength;
    BOOL Created;

    remove(TraceName);
    Length = GetModuleFileNameA(NULL, ExePath, ARRAYSIZE(ExePath));
    ok(Length != 0 && Length < ARRAYSIZE(ExePath), "GetModuleFileNameA returned %lu\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(ExePath))
        return;

    sprintf(CommandLine, "\"%s\" runtime_quick_exit_child", ExePath);
    memset(&StartupInfo, 0, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    memset(&ProcessInfo, 0, sizeof(ProcessInfo));
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    ok_bool_true(Created, "CreateProcessA");
    if (!Created)
        return;

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 10000);
    ok_int(WaitResult, WAIT_OBJECT_0);
    ok_bool_true(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess");
    ok_int(ExitCode, 73);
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
    ok_int(TraceLength, (int)strlen("r00000;q3;q2;q2;q1;"));
    ok_str(Trace, "r00000;q3;q2;q2;q1;");
    _close(fd);
    ok_int(remove(TraceName), 0);
}
