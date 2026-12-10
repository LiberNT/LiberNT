/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate invalid-parameter Watson termination behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef void (__cdecl *INVOKE_WATSON_FN)(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t);
typedef void (__cdecl *INVALID_PARAMETER_NORETURN_FN)(void);

static const char TraceName[] = "ucrtbase-watson.trace";
static int TraceFd = -1;

static void WriteTrace(const char *Text)
{
    if (TraceFd >= 0)
        _write(TraceFd, Text, (unsigned int)strlen(Text));
}

static void __cdecl InvalidParameterHandler(const wchar_t *Expression,
                                            const wchar_t *Function,
                                            const wchar_t *File,
                                            unsigned int Line,
                                            uintptr_t Reserved)
{
    if (Expression == NULL && Function == NULL && File == NULL && Line == 0 && Reserved == 0)
        WriteTrace("handler:null;");
    else
        WriteTrace("handler:other;");
}

static void *ResolveExport(const char *Name)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");

    if (Ucrtbase == NULL)
        return NULL;
    return GetProcAddress(Ucrtbase, Name);
}

START_TEST(runtime_watson_child)
{
    const char *Mode = getenv("UCRTBASE_WATSON_MODE");

    if (Mode == NULL)
        _exit(2);
    TraceFd = _open(TraceName, _O_WRONLY | _O_CREAT | _O_TRUNC, _S_IREAD | _S_IWRITE);
    if (TraceFd < 0)
        _exit(2);

    if (!strcmp(Mode, "watson"))
    {
        INVOKE_WATSON_FN InvokeWatson = (INVOKE_WATSON_FN)ResolveExport("_invoke_watson");

        if (InvokeWatson == NULL)
        {
            WriteTrace("noexport;");
            _exit(2);
        }
        WriteTrace("before;");
        InvokeWatson(NULL, NULL, NULL, 0, 0);
    }
    else if (!strcmp(Mode, "noreturn"))
    {
        INVALID_PARAMETER_NORETURN_FN InvalidParameter =
            (INVALID_PARAMETER_NORETURN_FN)ResolveExport("_invalid_parameter_noinfo_noreturn");

        if (InvalidParameter == NULL)
        {
            WriteTrace("noexport;");
            _exit(2);
        }
        _set_invalid_parameter_handler(InvalidParameterHandler);
        WriteTrace("before;");
        InvalidParameter();
    }
    else
    {
        WriteTrace("badmode;");
    }

    WriteTrace("returned;");
    _exit(3);
}

static void RunWatsonCase(const char *ExePath, const char *Mode, DWORD ExpectedExit, const char *ExpectedTrace)
{
    char CommandLine[MAX_PATH + 80];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD WaitResult;
    DWORD ExitCode = 0;
    int fd;
    char Trace[128];
    int TraceLength;
    BOOL Created;

    remove(TraceName);
    ok_bool_true(SetEnvironmentVariableA("UCRTBASE_WATSON_MODE", Mode), "SetEnvironmentVariableA");
    sprintf(CommandLine, "\"%s\" runtime_watson_child", ExePath);
    memset(&StartupInfo, 0, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    memset(&ProcessInfo, 0, sizeof(ProcessInfo));
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo);
    SetEnvironmentVariableA("UCRTBASE_WATSON_MODE", NULL);
    ok_bool_true(Created, "CreateProcessA");
    if (!Created)
        return;

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 10000);
    ok_int(WaitResult, WAIT_OBJECT_0);
    ok_bool_true(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess");
    ok(ExitCode == ExpectedExit, "%s child exit is 0x%lx, expected 0x%lx\n", Mode, ExitCode, ExpectedExit);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    fd = _open(TraceName, _O_RDONLY | _O_BINARY);
    ok(fd >= 0, "%s trace open returned %d, errno %d\n", Mode, fd, errno);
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

START_TEST(runtime_watson)
{
    char ExePath[MAX_PATH];
    DWORD Length = GetModuleFileNameA(NULL, ExePath, ARRAYSIZE(ExePath));

    ok(Length != 0 && Length < ARRAYSIZE(ExePath), "GetModuleFileNameA returned %lu\n", Length);
    ok(ResolveExport("_invoke_watson") != NULL, "_invoke_watson export is missing\n");
    ok(ResolveExport("_invalid_parameter_noinfo_noreturn") != NULL,
       "_invalid_parameter_noinfo_noreturn export is missing\n");
    if (Length == 0 || Length >= ARRAYSIZE(ExePath))
        return;
    if (ResolveExport("_invoke_watson") == NULL || ResolveExport("_invalid_parameter_noinfo_noreturn") == NULL)
        return;

    RunWatsonCase(ExePath, "watson", 0xc0000409, "before;");
    RunWatsonCase(ExePath, "noreturn", 0xc0000409, "before;handler:null;");
}
