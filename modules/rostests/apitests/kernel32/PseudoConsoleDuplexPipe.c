/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a pseudo console on unconnected duplex named pipe server ends
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "precomp.h"

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

static HANDLE
CreateServerPipe(PCWSTR Name)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };

    return CreateNamedPipeW(Name,
                            PIPE_ACCESS_INBOUND | PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                            1,
                            128 * 1024,
                            128 * 1024,
                            30000,
                            &Attributes);
}

static DWORD WINAPI
ReadOutput(PVOID Parameter)
{
    HANDLE Pipe = Parameter;
    static CHAR Buffer[0x4000];
    DWORD Total = 0, Read;

    while (Total < sizeof(Buffer) - 1 &&
           ReadFile(Pipe, Buffer + Total, sizeof(Buffer) - 1 - Total, &Read, NULL) && Read)
    {
        Total += Read;
        Buffer[Total] = 0;
        if (strstr(Buffer, "conpty-named-pipe-ok"))
            return 1;
    }
    return 0;
}

static VOID
TestNamedPipes(PCREATE_PSEUDO_CONSOLE Create, PCLOSE_PSEUDO_CONSOLE Close)
{
    WCHAR InName[64], OutName[64], CommandLine[MAX_PATH];
    STARTUPINFOEXW StartupInfo;
    PROCESS_INFORMATION Process;
    HANDLE InServer, OutServer, InClient, OutClient, Reader;
    HPCON Console = NULL;
    SIZE_T AttributeSize = 0;
    COORD Size = { 80, 25 };
    HRESULT Result;
    DWORD ExitCode, Error;
    BOOL Success;

    static LONG PipeSeq = 0;
    LONG Seq = InterlockedIncrement(&PipeSeq);

    StringCchPrintfW(InName, ARRAYSIZE(InName), L"\\\\.\\pipe\\conpty-np-%lu-%ld-in", GetCurrentProcessId(), Seq);
    StringCchPrintfW(OutName, ARRAYSIZE(OutName), L"\\\\.\\pipe\\conpty-np-%lu-%ld-out", GetCurrentProcessId(), Seq);
    InServer = CreateServerPipe(InName);
    ok(InServer != INVALID_HANDLE_VALUE, "CreateNamedPipeW(in) failed with %lu\n", GetLastError());
    OutServer = CreateServerPipe(OutName);
    ok(OutServer != INVALID_HANDLE_VALUE, "CreateNamedPipeW(out) failed with %lu\n", GetLastError());
    if (InServer == INVALID_HANDLE_VALUE || OutServer == INVALID_HANDLE_VALUE)
        return;

    SetLastError(0xdeadbeef);
    Result = Create(Size, InServer, OutServer, 0, &Console);
    Error = GetLastError();
    ok_hex(Result, S_OK);
    if (FAILED(Result))
    {
        trace("CreatePseudoConsole failed, last error %lu\n", Error);
        CloseHandle(InServer);
        CloseHandle(OutServer);
        return;
    }

    InClient = CreateFileW(InName, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(InClient != INVALID_HANDLE_VALUE, "CreateFileW(in) failed with %lu\n", GetLastError());
    OutClient = CreateFileW(OutName, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(OutClient != INVALID_HANDLE_VALUE, "CreateFileW(out) failed with %lu\n", GetLastError());

    Success = ConnectNamedPipe(InServer, NULL);
    Error = GetLastError();
    ok(Success || Error == ERROR_PIPE_CONNECTED, "ConnectNamedPipe(in) failed with %lu\n", Error);
    Success = ConnectNamedPipe(OutServer, NULL);
    Error = GetLastError();
    ok(Success || Error == ERROR_PIPE_CONNECTED, "ConnectNamedPipe(out) failed with %lu\n", Error);

    Reader = CreateThread(NULL, 0, ReadOutput, OutClient, 0, NULL);
    ok(Reader != NULL, "CreateThread failed with %lu\n", GetLastError());

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    InitializeProcThreadAttributeList(NULL, 1, 0, &AttributeSize);
    StartupInfo.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, AttributeSize);
    ok(StartupInfo.lpAttributeList != NULL, "HeapAlloc failed\n");
    if (StartupInfo.lpAttributeList &&
        InitializeProcThreadAttributeList(StartupInfo.lpAttributeList, 1, 0, &AttributeSize) &&
        UpdateProcThreadAttribute(StartupInfo.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
                                  Console, sizeof(Console), NULL, NULL))
    {
        StringCchCopyW(CommandLine, ARRAYSIZE(CommandLine), L"cmd.exe /c echo conpty-named-pipe-ok");
        Success = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT,
                                 NULL, NULL, &StartupInfo.StartupInfo, &Process);
        ok(Success, "CreateProcessW failed with %lu\n", GetLastError());
        if (Success)
        {
            ok_long(WaitForSingleObject(Process.hProcess, 10000), WAIT_OBJECT_0);
            GetExitCodeProcess(Process.hProcess, &ExitCode);
            ok_long(ExitCode, 0);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
        DeleteProcThreadAttributeList(StartupInfo.lpAttributeList);
    }
    else
    {
        ok(FALSE, "Building the pseudo console attribute list failed with %lu\n", GetLastError());
    }
    HeapFree(GetProcessHeap(), 0, StartupInfo.lpAttributeList);

    if (Reader)
    {
        ok_long(WaitForSingleObject(Reader, 10000), WAIT_OBJECT_0);
        GetExitCodeThread(Reader, &ExitCode);
        ok(ExitCode == 1, "The child's output did not reach the output pipe\n");
    }

    Close(Console);
    if (Reader)
    {
        if (WaitForSingleObject(Reader, 5000) != WAIT_OBJECT_0)
            CancelSynchronousIo(Reader);
        CloseHandle(Reader);
    }
    CloseHandle(InClient);
    CloseHandle(OutClient);
    CloseHandle(InServer);
    CloseHandle(OutServer);
}

static VOID
TestInJob(PCREATE_PSEUDO_CONSOLE Create, PCLOSE_PSEUDO_CONSOLE Close)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
    JOBOBJECT_BASIC_UI_RESTRICTIONS Restrictions;
    HANDLE Job;

    Job = CreateJobObjectW(NULL, NULL);
    ok(Job != NULL, "CreateJobObjectW failed with %lu\n", GetLastError());
    if (!Job)
        return;

    ZeroMemory(&Limits, sizeof(Limits));
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                              JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)),
       "SetInformationJobObject(limits) failed with %lu\n", GetLastError());
    Restrictions.UIRestrictionsClass = JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                                       JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_GLOBALATOMS |
                                       JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                       JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_WRITECLIPBOARD;
    ok(SetInformationJobObject(Job, JobObjectBasicUIRestrictions, &Restrictions, sizeof(Restrictions)),
       "SetInformationJobObject(UI) failed with %lu\n", GetLastError());
    ok(AssignProcessToJobObject(Job, GetCurrentProcess()),
       "AssignProcessToJobObject failed with %lu\n", GetLastError());

    TestNamedPipes(Create, Close);
}

START_TEST(PseudoConsoleDuplexPipe)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PCREATE_PSEUDO_CONSOLE Create;
    PCLOSE_PSEUDO_CONSOLE Close;

    Create = (PCREATE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "CreatePseudoConsole");
    ok(Create != NULL, "CreatePseudoConsole is not exported by kernel32\n");
    Close = (PCLOSE_PSEUDO_CONSOLE)(PVOID)GetProcAddress(Kernel32, "ClosePseudoConsole");
    ok(Close != NULL, "ClosePseudoConsole is not exported by kernel32\n");
    if (Create && Close)
    {
        TestNamedPipes(Create, Close);
        TestInJob(Create, Close);
        ok(FreeConsole(), "FreeConsole failed with %lu\n", GetLastError());
        TestNamedPipes(Create, Close);
    }
}
