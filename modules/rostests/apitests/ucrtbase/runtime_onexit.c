/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate on-exit tables and quick process exit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char TraceName[] = "ucrtbase-quick-exit.trace";
typedef void (__stdcall *TLS_CALLBACK_FN)(void *, unsigned long, void *);
typedef void (__cdecl *REGISTER_THREAD_LOCAL_EXIT_FN)(TLS_CALLBACK_FN);
typedef unsigned int (__cdecl *SET_ABORT_BEHAVIOR_FN)(unsigned int, unsigned int);

typedef int (__cdecl *INIT_FN)(_onexit_table_t *);
typedef int (__cdecl *REGISTER_FN)(_onexit_table_t *, _onexit_t);
typedef int (__cdecl *EXECUTE_FN)(_onexit_table_t *);

static INIT_FN InitializeOnexitTable;
static REGISTER_FN RegisterOnexitFunction;
static EXECUTE_FN ExecuteOnexitTable;
static int Calls;
static int Sequence[128];
static _onexit_table_t *LateTable;
static int LateRegistered;

static void Record(int Value)
{
    if (Calls < 128)
        Sequence[Calls] = Value;
    ++Calls;
}

static int __cdecl HandlerA(void) { Record(1); return 0; }
static int __cdecl HandlerB(void) { Record(2); return 0; }
static int __cdecl HandlerC(void) { Record(3); return 0; }
static int __cdecl HandlerSame(void) { Record(5); return 0; }
static int __cdecl HandlerZ(void) { Record(9); return 0; }

static int __cdecl HandlerLate(void)
{
    Record(7);
    if (!LateRegistered)
    {
        LateRegistered = 1;
        RegisterOnexitFunction(LateTable, HandlerZ);
    }
    return 0;
}

static void ResetCalls(void)
{
    Calls = 0;
    memset(Sequence, 0, sizeof(Sequence));
}

static int Order3(void)
{
    return Calls >= 3 ? Sequence[0] * 100 + Sequence[1] * 10 + Sequence[2] : 0;
}

static int CheckCall(int Result, int ExpectedResult, int ExpectedErrno, const char *Name)
{
    int Error = errno;
    ok(Result == ExpectedResult && Error == ExpectedErrno,
       "%s: expected result/error %d/%d, got %d/%d\n",
       Name, ExpectedResult, ExpectedErrno, Result, Error);
    return Result;
}

static void InitializeTable(_onexit_table_t *Table)
{
    memset(Table, 0, sizeof(*Table));
    errno = 7;
    CheckCall(InitializeOnexitTable(Table), 0, 7, "initialize");
}

static void TestBasic(void)
{
    _onexit_table_t Table;
    int Result;

    InitializeTable(&Table);
    errno = 7;
    CheckCall(InitializeOnexitTable(&Table), 0, 7, "initialize again");

    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerA), 0, 7, "register A");
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerB), 0, 7, "register B");
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerC), 0, 7, "register C");

    ResetCalls();
    errno = 7;
    Result = CheckCall(ExecuteOnexitTable(&Table), 0, 7, "execute");
    ok(Result == 0 && Calls == 3 && Order3() == 321,
       "execute: expected LIFO C/B/A count 3, got count %d order %03d\n", Calls, Order3());

    ResetCalls();
    errno = 7;
    Result = CheckCall(ExecuteOnexitTable(&Table), 0, 7, "execute empty");
    ok(Result == 0 && Calls == 0, "execute empty: expected no calls, got %d\n", Calls);
}

static void TestNullInputs(void)
{
    _onexit_table_t Table;
    int Result;

    errno = 7;
    CheckCall(InitializeOnexitTable(NULL), -1, 7, "initialize null table");
    errno = 7;
    CheckCall(RegisterOnexitFunction(NULL, HandlerA), -1, 7, "register null table");
    errno = 7;
    CheckCall(ExecuteOnexitTable(NULL), -1, 7, "execute null table");

    InitializeTable(&Table);
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, NULL), 0, 7, "register null function");
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerA), 0, 7, "register after null");

    ResetCalls();
    Result = ExecuteOnexitTable(&Table);
    ok(Result == 0 && Calls == 1 && Sequence[0] == 1,
       "null entry: expected only A to execute, got result %d count %d first %d\n",
       Result, Calls, Calls ? Sequence[0] : 0);
}

static void TestGrowth(void)
{
    _onexit_table_t Table;
    int Index;
    int Failures = 0;
    int Result;

    InitializeTable(&Table);
    for (Index = 0; Index < 40; ++Index)
        Failures += RegisterOnexitFunction(&Table, HandlerSame) != 0;
    ok(Failures == 0, "growth: expected 40 successful registrations, got %d failures\n", Failures);

    ResetCalls();
    Result = ExecuteOnexitTable(&Table);
    ok(Result == 0 && Calls == 40, "growth: expected 40 calls, got result %d count %d\n", Result, Calls);
    ok(Calls == 40 && Sequence[0] == 5 && Sequence[39] == 5,
       "growth: expected all entries to execute\n");
}

static void TestLateRegistration(void)
{
    _onexit_table_t Table;
    int Result;

    InitializeTable(&Table);
    LateTable = &Table;
    LateRegistered = 0;
    RegisterOnexitFunction(&Table, HandlerLate);
    RegisterOnexitFunction(&Table, HandlerA);

    ResetCalls();
    Result = ExecuteOnexitTable(&Table);
    ok(Result == 0, "late registration: expected successful execution, got %d\n", Result);
    ok(LateRegistered == 1, "late registration: handler did not register another handler\n");
    ok(Calls == 3 && Order3() == 179,
       "late registration: expected A/Late/Z order, got count %d order %03d\n", Calls, Order3());
}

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

static void __cdecl NormalExitFirst(void)
{
    WriteTrace("n1;");
}

static void __cdecl NormalExitSecond(void)
{
    WriteTrace("n2;");
}

static void __stdcall ThreadLocalExitCallback(void *Handle, unsigned long Reason, void *Reserved)
{
    char Text[80];

    sprintf(Text, "tls:%d:%lu:%d;", Handle == NULL, Reason, Reserved == NULL);
    WriteTrace(Text);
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

static REGISTER_THREAD_LOCAL_EXIT_FN ResolveThreadLocalExitRegistration(void)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");

    if (Ucrtbase == NULL)
        return NULL;
    return (REGISTER_THREAD_LOCAL_EXIT_FN)GetProcAddress(Ucrtbase, "_register_thread_local_exe_atexit_callback");
}

START_TEST(runtime_exit_child)
{
    char Registration[64];
    const char *Mode = getenv("UCRTBASE_EXIT_MODE");
    int First = _crt_atexit(NormalExitFirst);
    int Second = _crt_atexit(NormalExitSecond);
    int Quick = _crt_at_quick_exit(QuickFirst);

    sprintf(Registration, "r%d%d%d;", First, Second, Quick);
    WriteTrace(Registration);
    if (Mode == NULL)
    {
        WriteTrace("nomode;");
        _exit(2);
    }
    if (!strcmp(Mode, "exit"))
        _exit(74);
    if (!strcmp(Mode, "Exit"))
        _Exit(75);
    if (!strcmp(Mode, "cexit"))
    {
        _cexit();
        WriteTrace("ret;");
        _cexit();
        WriteTrace("ret2;");
        _exit(76);
    }
    if (!strcmp(Mode, "c_exit"))
    {
        _c_exit();
        WriteTrace("ret;");
        _c_exit();
        WriteTrace("ret2;");
        _exit(77);
    }
    if (!strcmp(Mode, "cexit_tls"))
    {
        REGISTER_THREAD_LOCAL_EXIT_FN RegisterThreadLocalExit = ResolveThreadLocalExitRegistration();
        char Result[80];

        if (RegisterThreadLocalExit == NULL)
        {
            WriteTrace("noexport;");
            _exit(78);
        }

        RegisterThreadLocalExit(NULL);
        RegisterThreadLocalExit(ThreadLocalExitCallback);
        WriteTrace("reg;");
        errno = 17;
        _cexit();
        sprintf(Result, "ret%d;", errno);
        WriteTrace(Result);
        errno = 18;
        _cexit();
        sprintf(Result, "ret%d;", errno);
        WriteTrace(Result);
        _exit(78);
    }
    if (!strcmp(Mode, "cexit_tls_exit"))
    {
        REGISTER_THREAD_LOCAL_EXIT_FN RegisterThreadLocalExit = ResolveThreadLocalExitRegistration();
        char Result[80];

        if (RegisterThreadLocalExit == NULL)
        {
            WriteTrace("noexport;");
            _exit(79);
        }

        RegisterThreadLocalExit(NULL);
        RegisterThreadLocalExit(ThreadLocalExitCallback);
        WriteTrace("reg;");
        errno = 17;
        _cexit();
        sprintf(Result, "ret%d;", errno);
        WriteTrace(Result);
        exit(79);
        WriteTrace("returned;");
        _exit(79);
    }
    if (!strcmp(Mode, "register_twice"))
    {
        HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
        REGISTER_THREAD_LOCAL_EXIT_FN RegisterThreadLocalExit = ResolveThreadLocalExitRegistration();
        SET_ABORT_BEHAVIOR_FN SetAbortBehavior = NULL;

        if (Ucrtbase != NULL)
            SetAbortBehavior = (SET_ABORT_BEHAVIOR_FN)GetProcAddress(Ucrtbase, "_set_abort_behavior");
        if (RegisterThreadLocalExit == NULL || SetAbortBehavior == NULL)
        {
            WriteTrace("noexport;");
            _exit(80);
        }

        SetAbortBehavior(0, _CALL_REPORTFAULT);
        RegisterThreadLocalExit(NULL);
        RegisterThreadLocalExit(ThreadLocalExitCallback);
        WriteTrace("reg;");
        RegisterThreadLocalExit(ThreadLocalExitCallback);
        WriteTrace("returned;");
        _exit(80);
    }
    WriteTrace("badmode;");
    _exit(2);
}

static void RunExitCase(const char *ExePath, const char *Mode, DWORD ExpectedExit, const char *ExpectedTrace)
{
    char CommandLine[MAX_PATH + 64];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD WaitResult;
    DWORD ExitCode = 0;
    int fd;
    char Trace[128];
    int TraceLength;
    BOOL Created;

    remove(TraceName);
    ok_bool_true(SetEnvironmentVariableA("UCRTBASE_EXIT_MODE", Mode), "SetEnvironmentVariableA");
    sprintf(CommandLine, "\"%s\" runtime_exit_child", ExePath);
    memset(&StartupInfo, 0, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    memset(&ProcessInfo, 0, sizeof(ProcessInfo));
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    SetEnvironmentVariableA("UCRTBASE_EXIT_MODE", NULL);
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

START_TEST(runtime_exit_modes)
{
    char ExePath[MAX_PATH];
    DWORD Length = GetModuleFileNameA(NULL, ExePath, ARRAYSIZE(ExePath));

    ok(Length != 0 && Length < ARRAYSIZE(ExePath), "GetModuleFileNameA returned %lu\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(ExePath))
        return;

    RunExitCase(ExePath, "exit", 74, "r000;");
    RunExitCase(ExePath, "Exit", 75, "r000;");
    RunExitCase(ExePath, "cexit", 76, "r000;n2;n1;ret;ret2;");
    RunExitCase(ExePath, "c_exit", 77, "r000;ret;ret2;");
    RunExitCase(ExePath, "cexit_tls", 78, "r000;reg;tls:1:0:1;n2;n1;ret17;tls:1:0:1;ret18;");
    RunExitCase(ExePath, "cexit_tls_exit", 79, "r000;reg;tls:1:0:1;n2;n1;ret17;tls:1:0:1;");
    RunExitCase(ExePath, "register_twice", 3, "r000;reg;");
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

START_TEST(runtime_onexit)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    InitializeOnexitTable = (INIT_FN)GetProcAddress(Ucrtbase, "_initialize_onexit_table");
    RegisterOnexitFunction = (REGISTER_FN)GetProcAddress(Ucrtbase, "_register_onexit_function");
    ExecuteOnexitTable = (EXECUTE_FN)GetProcAddress(Ucrtbase, "_execute_onexit_table");
    ok(InitializeOnexitTable != NULL, "_initialize_onexit_table is not exported\n");
    ok(RegisterOnexitFunction != NULL, "_register_onexit_function is not exported\n");
    ok(ExecuteOnexitTable != NULL, "_execute_onexit_table is not exported\n");
    if (!InitializeOnexitTable || !RegisterOnexitFunction || !ExecuteOnexitTable)
        return;

    TestBasic();
    TestNullInputs();
    TestGrowth();
    TestLateRegistration();
}
