/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs commands and scripts in the PowerShell 7 executable named by APPSMOKE_PWSH
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appsmoke.h"
#include <shellapi.h>

#define HANG_GUARD_MS 120000
#define OPTIONS L"-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass "

static WCHAR Environment[65536];
static char Output[32768];

static const char BasicScript[] =
    "$ErrorActionPreference = 'Stop'\r\n"
    "'sum=' + (1..1000 | Measure-Object -Sum).Sum\r\n"
    "'json=' + ('{\"a\":[1,2,3]}' | ConvertFrom-Json).a.Count\r\n"
    "'child=' + (& $env:ComSpec /c 'echo text& exit 3') + '/' + $LASTEXITCODE\r\n"
    "$text = -join [char[]](0xE9, 0x4E2D, 0x416)\r\n"
    "Set-Content -LiteralPath text.txt -Value $text\r\n"
    "'file=' + ((Get-Content -LiteralPath text.txt) -ceq $text) + '/' + (Get-Item text.txt).Length\r\n"
    "'culture=' + [int][char]([cultureinfo]'tr-TR').TextInfo.ToUpper('i')\r\n"
    "'hash=' + (Get-FileHash -Algorithm SHA256 -InputStream ([IO.MemoryStream]::new([byte[]](97, 98, 99)))).Hash\r\n"
    "'parallel=' + (1..4 | ForEach-Object -Parallel { $_ * $_ } | Measure-Object -Sum).Sum\r\n"
    "'caught=' + $(try { Get-Item missing.txt } catch { $_.Exception.GetType().Name })\r\n"
    "exit 5\r\n";

static const char CollectScript[] =
    "$ErrorActionPreference = 'Stop'\r\n"
    "Add-Type -CompilerOptions '-optimize+' -TypeDefinition @'\r\n"
    "using System;\r\n"
    "using System.Runtime.CompilerServices;\r\n"
    "using System.Runtime.Intrinsics;\r\n"
    "using System.Threading;\r\n"
    "public static class Vectors\r\n"
    "{\r\n"
    "    static volatile bool done;\r\n"
    "    static long wrong;\r\n"
    "    [MethodImpl(MethodImplOptions.NoInlining | MethodImplOptions.AggressiveOptimization)]\r\n"
    "    static bool Hold(ulong seed)\r\n"
    "    {\r\n"
    "        Vector256<ulong> a = Vector256.Create(seed), b = Vector256.Create(~seed), one = Vector256.Create(1UL);\r\n"
    "        for (int i = 0; i < 200000; i++) { a += one; b += one; }\r\n"
    "        return a == Vector256.Create(seed + 200000) && b == Vector256.Create(~seed + 200000);\r\n"
    "    }\r\n"
    "    public static long Run(int collections)\r\n"
    "    {\r\n"
    "        var threads = new Thread[Environment.ProcessorCount];\r\n"
    "        using var started = new CountdownEvent(threads.Length);\r\n"
    "        for (int t = 0; t < threads.Length; t++)\r\n"
    "        {\r\n"
    "            ulong seed = (ulong)t * 0x9E3779B97F4A7C15UL;\r\n"
    "            threads[t] = new Thread(() =>\r\n"
    "            {\r\n"
    "                started.Signal();\r\n"
    "                while (!done) if (!Hold(seed++)) Interlocked.Increment(ref wrong);\r\n"
    "            });\r\n"
    "            threads[t].Start();\r\n"
    "        }\r\n"
    "        started.Wait();\r\n"
    "        for (int i = 0; i < collections; i++) { GC.Collect(0); Thread.Yield(); }\r\n"
    "        done = true;\r\n"
    "        foreach (var thread in threads) thread.Join();\r\n"
    "        return wrong;\r\n"
    "    }\r\n"
    "}\r\n"
    "'@\r\n"
    "'wrong=' + [Vectors]::Run(100) + ';'\r\n";

static BOOL BuildEnvironment(const WCHAR *Directory)
{
    static const WCHAR InDirectory[] = L"";
    static const struct
    {
        const WCHAR *Name;
        const WCHAR *Value;
    } Variables[] =
    {
        { L"APPDATA", InDirectory },
        { L"ComSpec", NULL },
        { L"HOME", InDirectory },
        { L"LOCALAPPDATA", InDirectory },
        { L"NUMBER_OF_PROCESSORS", NULL },
        { L"OS", NULL },
        { L"Path", NULL },
        { L"PATHEXT", NULL },
        { L"POWERSHELL_TELEMETRY_OPTOUT", L"1" },
        { L"POWERSHELL_UPDATECHECK", L"Off" },
        { L"PROCESSOR_ARCHITECTURE", NULL },
        { L"ProgramData", NULL },
        { L"ProgramFiles", NULL },
        { L"ProgramFiles(x86)", NULL },
        { L"PSModuleAnalysisCachePath", L"nul" },
        { L"SystemDrive", NULL },
        { L"SystemRoot", NULL },
        { L"TEMP", InDirectory },
        { L"TMP", InDirectory },
        { L"USERPROFILE", InDirectory },
        { L"windir", NULL },
    };
    DWORD Used = 0, Left, Name, Length;
    const WCHAR *Value;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Variables); Index++)
    {
        Left = ARRAYSIZE(Environment) - 1 - Used;
        Name = lstrlenW(Variables[Index].Name) + 1;
        if (Name >= Left)
            return FALSE;
        Value = Variables[Index].Value == InDirectory ? Directory : Variables[Index].Value;
        if (Value)
        {
            Length = lstrlenW(Value);
            if (Length >= Left - Name)
                return FALSE;
            memcpy(Environment + Used + Name, Value, (Length + 1) * sizeof(WCHAR));
        }
        else
        {
            SetLastError(ERROR_SUCCESS);
            Length = GetEnvironmentVariableW(Variables[Index].Name, Environment + Used + Name, Left - Name);
            if (!Length && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
                continue;
            if ((!Length && GetLastError() != ERROR_SUCCESS) || Length >= Left - Name)
                return FALSE;
        }
        memcpy(Environment + Used, Variables[Index].Name, (Name - 1) * sizeof(WCHAR));
        Environment[Used + Name - 1] = L'=';
        Used += Name + Length + 1;
    }
    Environment[Used] = 0;
    return TRUE;
}

static BOOL WriteScript(const WCHAR *Directory, const WCHAR *Name, const char *Text)
{
    WCHAR Path[MAX_PATH];
    DWORD Length = (DWORD)strlen(Text), Written = 0;
    HANDLE File;
    BOOL Result;

    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%ls\\%ls", Directory, Name);
    Path[ARRAYSIZE(Path) - 1] = 0;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    Result = File != INVALID_HANDLE_VALUE && WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
    ok(Result, "Writing %ls failed with %lu\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    return Result;
}

static BOOL RunInJob(HANDLE Job, WCHAR *Command, const WCHAR *Directory, STARTUPINFOW *Startup, DWORD *ExitCode)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
    PROCESS_INFORMATION Process;
    BOOL Finished = FALSE;

    memset(&Limits, 0, sizeof(Limits));
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)))
    {
        ok(FALSE, "SetInformationJobObject failed with %lu\n", GetLastError());
        return FALSE;
    }
    if (!CreateProcessW(NULL, Command, NULL, NULL, TRUE,
                        CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW, Environment, Directory,
                        Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return FALSE;
    }
    if (AssignProcessToJobObject(Job, Process.hProcess) && ResumeThread(Process.hThread) != ~0u)
    {
        if (WaitForSingleObject(Process.hProcess, HANG_GUARD_MS) == WAIT_OBJECT_0)
            Finished = GetExitCodeProcess(Process.hProcess, ExitCode);
        ok(TerminateJobObject(Job, 1), "TerminateJobObject failed with %lu\n", GetLastError());
    }
    else
    {
        ok(FALSE, "Starting in the job failed with %lu\n", GetLastError());
        TerminateProcess(Process.hProcess, 1);
    }
    ok(WaitForSingleObject(Process.hProcess, HANG_GUARD_MS) == WAIT_OBJECT_0, "The process did not end\n");
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Finished;
}

static void Run(const WCHAR *PowerShell, const WCHAR *Arguments, const WCHAR *Directory, DWORD ExpectedCode)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR Command[MAX_PATH + 128], Path[MAX_PATH];
    DWORD Count = 0, ExitCode = ~0u;
    HANDLE File, Null, Job;
    STARTUPINFOW Startup;
    BOOL Finished = FALSE;

    Output[0] = 0;
    _snwprintf(Command, ARRAYSIZE(Command) - 1, L"\"%ls\" %ls", PowerShell, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"%ls\\output.txt", Directory);
    Path[ARRAYSIZE(Path) - 1] = 0;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    Null = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);
    Job = CreateJobObjectW(NULL, NULL);
    ok(File != INVALID_HANDLE_VALUE && Null != INVALID_HANDLE_VALUE && Job, "Preparing the run failed with %lu\n",
       GetLastError());
    if (File != INVALID_HANDLE_VALUE && Null != INVALID_HANDLE_VALUE && Job)
    {
        memset(&Startup, 0, sizeof(Startup));
        Startup.cb = sizeof(Startup);
        Startup.dwFlags = STARTF_USESTDHANDLES;
        Startup.hStdInput = Null;
        Startup.hStdOutput = File;
        Startup.hStdError = File;
        Finished = RunInJob(Job, Command, Directory, &Startup, &ExitCode);
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
        if (!ReadFile(File, Output, sizeof(Output) - 1, &Count, NULL))
            Count = 0;
        Output[Count] = 0;
    }
    if (Job)
        CloseHandle(Job);
    if (Null != INVALID_HANDLE_VALUE)
        CloseHandle(Null);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    ok(Finished, "%ls did not finish\n", Arguments);
    ok(ExitCode == ExpectedCode, "%ls: exit code %#lx, expected %#lx, output '%.600s'\n", Arguments, ExitCode,
       ExpectedCode, Output);
}

static void CheckOutput(const char *Expected)
{
    ok(strstr(Output, Expected) != NULL, "No '%s' in '%.600s'\n", Expected, Output);
}

START_TEST(powershell)
{
    WCHAR PowerShell[MAX_PATH], Temp[MAX_PATH], Directory[MAX_PATH + 1];
    SHFILEOPSTRUCTW Delete;
    DWORD Length;
    int Result;

    Length = GetEnvironmentVariableW(L"APPSMOKE_PWSH", PowerShell, ARRAYSIZE(PowerShell));
    if (!Length || Length >= ARRAYSIZE(PowerShell))
    {
        skip("APPSMOKE_PWSH does not name pwsh.exe\n");
        return;
    }

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
    {
        ok(FALSE, "GetTempPathW returned %lu\n", Length);
        return;
    }
    memset(Directory, 0, sizeof(Directory));
    if (_snwprintf(Directory, MAX_PATH - 1, L"%lsapsmkps%lu", Temp, GetCurrentProcessId()) < 0)
    {
        ok(FALSE, "The temporary path is too long\n");
        return;
    }
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "CreateDirectoryW failed with %lu\n", GetLastError());
        return;
    }

    if (!BuildEnvironment(Directory))
    {
        ok(FALSE, "Building the environment failed with %lu\n", GetLastError());
    }
    else if (WriteScript(Directory, L"basic.ps1", BasicScript) && WriteScript(Directory, L"collect.ps1", CollectScript))
    {
        Run(PowerShell, L"-Version", Directory, 0);
        CheckOutput("PowerShell 7.");

        Run(PowerShell, OPTIONS L"-File basic.ps1", Directory, 5);
        CheckOutput("sum=500500\r\n");
        CheckOutput("json=3\r\n");
        CheckOutput("child=text/3\r\n");
        CheckOutput("file=True/9\r\n");
        CheckOutput("culture=304\r\n");
        CheckOutput("hash=BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD\r\n");
        CheckOutput("parallel=30\r\n");
        CheckOutput("caught=ItemNotFoundException\r\n");

        Run(PowerShell, OPTIONS L"-File collect.ps1", Directory, 0);
        CheckOutput("wrong=0;");
    }

    memset(&Delete, 0, sizeof(Delete));
    Delete.wFunc = FO_DELETE;
    Delete.pFrom = Directory;
    Delete.fFlags = FOF_NO_UI;
    Result = SHFileOperationW(&Delete);
    ok(!Result && GetFileAttributesW(Directory) == INVALID_FILE_ATTRIBUTES, "Deleting %ls returned %#x\n", Directory,
       Result);
}
