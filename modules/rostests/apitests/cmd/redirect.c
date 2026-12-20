/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how cmd.exe shares the files it redirects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <stdio.h>
#include <strsafe.h>

#define ALL_SHARING (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define SHARING_VIOLATION "The process cannot access the file because it is being used by another process.\r\n"
#define PIPE_DEADLINE 10000

typedef struct _PIPE_READ
{
    HANDLE Pipe;
    PSTR Buffer;
    DWORD Size;
    DWORD Used;
    PCSTR Until;
} PIPE_READ, *PPIPE_READ;

static CHAR LogFile[MAX_PATH];
static CHAR OutFile[MAX_PATH];
static CHAR BigFile[MAX_PATH];
static CHAR Output[1024];

static DWORD WINAPI ReadPipeThread(PVOID Context)
{
    PPIPE_READ Request = Context;
    CHAR Discard[4096];
    DWORD Read;

    for (;;)
    {
        PSTR Target = Discard;
        DWORD Space = sizeof(Discard);

        if (Request->Used < Request->Size - 1)
        {
            Target = Request->Buffer + Request->Used;
            Space = Request->Size - 1 - Request->Used;
        }
        if (!ReadFile(Request->Pipe, Target, Space, &Read, NULL) || Read == 0)
            return 0;
        if (Target == Discard)
            continue;
        Request->Used += Read;
        Request->Buffer[Request->Used] = 0;
        if (Request->Until != NULL && strstr(Request->Buffer, Request->Until) != NULL)
            return 1;
    }
}

static BOOL ReadPipe(HANDLE Pipe, HANDLE Process, PSTR Buffer, DWORD Size, PCSTR Until)
{
    PIPE_READ Request = { Pipe, Buffer, Size, 0, Until };
    DWORD Result = 0;
    HANDLE Thread;

    Buffer[0] = 0;
    Thread = CreateThread(NULL, 0, ReadPipeThread, &Request, 0, NULL);
    if (Thread == NULL)
    {
        ok(0, "CreateThread failed with %lu\n", GetLastError());
        TerminateProcess(Process, MAXDWORD);
        return FALSE;
    }
    if (WaitForSingleObject(Thread, PIPE_DEADLINE) != WAIT_OBJECT_0)
    {
        ok(0, "The child kept its end of the pipe open past the deadline\n");
        /* The child holds the only other end of the pipe: ending it ends the read */
        TerminateProcess(Process, MAXDWORD);
        WaitForSingleObject(Thread, INFINITE);
    }
    GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    return Result != 0;
}

static DWORD RunCmd(PCSTR Format, ...)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    CHAR Command[1024], CommandLine[1200];
    HANDLE OutputRead, OutputWrite;
    DWORD ExitCode = MAXDWORD;
    va_list Arguments;

    va_start(Arguments, Format);
    StringCbVPrintfA(Command, sizeof(Command), Format, Arguments);
    va_end(Arguments);
    StringCbPrintfA(CommandLine, sizeof(CommandLine), "cmd.exe /d /c \"%s\"", Command);
    Output[0] = 0;
    if (!CreatePipe(&OutputRead, &OutputWrite, &Inherit, 0))
    {
        ok(0, "CreatePipe failed with %lu\n", GetLastError());
        return ExitCode;
    }
    SetHandleInformation(OutputRead, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = NULL;
    Startup.hStdOutput = OutputWrite;
    Startup.hStdError = OutputWrite;
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcessA(%s) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(OutputRead);
        CloseHandle(OutputWrite);
        return ExitCode;
    }
    CloseHandle(OutputWrite);
    ReadPipe(OutputRead, Process.hProcess, Output, sizeof(Output), NULL);
    CloseHandle(OutputRead);
    ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "%s did not exit\n", CommandLine);
    TerminateProcess(Process.hProcess, MAXDWORD);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static void WriteText(PCSTR Name, PCSTR Text)
{
    HANDLE File;
    DWORD Written = 0;

    File = CreateFileA(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed with %lu\n", Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
    ok_long(Written, (LONG)strlen(Text));
    CloseHandle(File);
}

static void CheckText(int Line, PCSTR Name, PCSTR Text)
{
    CHAR Buffer[256];
    HANDLE File;
    DWORD Read = 0;

    File = CreateFileA(Name, GENERIC_READ, ALL_SHARING, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Line %d: CreateFileA(%s) failed with %lu\n", Line, Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(File, Buffer, sizeof(Buffer) - 1, &Read, NULL), "Line %d: ReadFile failed with %lu\n", Line, GetLastError());
    CloseHandle(File);
    Buffer[Read] = 0;
    ok(!strcmp(Buffer, Text), "Line %d: %s holds '%s', expected '%s'\n", Line, Name, Buffer, Text);
}

static void TestAppendBesideWriter(void)
{
    HANDLE Writer;

    WriteText(LogFile, "one\r\n");
    Writer = CreateFileA(LogFile, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Writer != INVALID_HANDLE_VALUE, "CreateFileA failed with %lu\n", GetLastError());
    ok_long(RunCmd("echo two>>\"%s\"", LogFile), 1);
    ok(!strcmp(Output, SHARING_VIOLATION), "The refused append printed '%s'\n", Output);
    ok_long(RunCmd("echo three>\"%s\"", OutFile), 0);
    ok(!strcmp(Output, ""), "The unrelated redirection printed '%s'\n", Output);
    if (Writer != INVALID_HANDLE_VALUE)
        CloseHandle(Writer);
    CheckText(__LINE__, LogFile, "one\r\n");
    CheckText(__LINE__, OutFile, "three\r\n");
}

static void TestOverwriteBesideWriter(void)
{
    HANDLE Writer;

    WriteText(LogFile, "one\r\n");
    Writer = CreateFileA(LogFile, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Writer != INVALID_HANDLE_VALUE, "CreateFileA failed with %lu\n", GetLastError());
    ok_long(RunCmd("echo two>\"%s\"", LogFile), 1);
    ok(!strcmp(Output, SHARING_VIOLATION), "The refused overwrite printed '%s'\n", Output);
    if (Writer != INVALID_HANDLE_VALUE)
        CloseHandle(Writer);
    CheckText(__LINE__, LogFile, "one\r\n");
}

static void TestReadBesideWriter(void)
{
    HANDLE Writer;

    WriteText(LogFile, "one\r\n");
    DeleteFileA(OutFile);
    Writer = CreateFileA(LogFile, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Writer != INVALID_HANDLE_VALUE, "CreateFileA failed with %lu\n", GetLastError());
    ok_long(RunCmd("set /p LINE=<\"%s\" & call echo %%LINE%%>\"%s\"", LogFile, OutFile), 0);
    ok(!strcmp(Output, ""), "The read beside a writer printed '%s'\n", Output);
    if (Writer != INVALID_HANDLE_VALUE)
        CloseHandle(Writer);
    CheckText(__LINE__, OutFile, "one\r\n");
}

static void TestNestedAppend(void)
{
    WriteText(LogFile, "one\r\n");
    ok_long(RunCmd("(echo two>>\"%s\")>>\"%s\"", LogFile, LogFile), 1);
    ok(!strcmp(Output, SHARING_VIOLATION), "The nested append printed '%s'\n", Output);
    CheckText(__LINE__, LogFile, "one\r\n");
}

static void TestFailedRedirectionRestores(void)
{
    HANDLE Writer;

    WriteText(LogFile, "one\r\n");
    DeleteFileA(OutFile);
    Writer = CreateFileA(LogFile, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Writer != INVALID_HANDLE_VALUE, "CreateFileA failed with %lu\n", GetLastError());
    ok_long(RunCmd("(echo a 2>\"%s\" >\"%s\") & echo b 1>&2", OutFile, LogFile), 0);
    ok(!strcmp(Output, SHARING_VIOLATION "b \r\n"), "The refused second redirection printed '%s'\n", Output);
    if (Writer != INVALID_HANDLE_VALUE)
        CloseHandle(Writer);
    CheckText(__LINE__, OutFile, "");
    CheckText(__LINE__, LogFile, "one\r\n");
}

static void ProbeOpen(int Line, PCSTR Name, DWORD Access, BOOL Expected)
{
    HANDLE File = CreateFileA(Name, Access, ALL_SHARING, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Error = GetLastError();

    if (Expected)
        ok(File != INVALID_HANDLE_VALUE, "Line %d: access 0x%lx beside the redirection failed with %lu\n", Line, Access, Error);
    else
        ok(File == INVALID_HANDLE_VALUE && Error == ERROR_SHARING_VIOLATION,
           "Line %d: access 0x%lx beside the redirection returned %p, error %lu\n", Line, Access, File, Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static void ProbeRedirection(PCSTR Holder, PCSTR Redirection, BOOL ShareWrite, BOOL ShareDelete)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE InputRead, InputWrite, ErrorRead, ErrorWrite;
    CHAR CommandLine[1200], Text[64];
    DWORD Written;
    BOOL Created, Ready;

    WriteText(LogFile, "one\r\n");
    Created = CreatePipe(&InputRead, &InputWrite, &Inherit, 0);
    ok(Created, "CreatePipe failed with %lu\n", GetLastError());
    if (!Created)
        return;
    Created = CreatePipe(&ErrorRead, &ErrorWrite, &Inherit, 0);
    ok(Created, "CreatePipe failed with %lu\n", GetLastError());
    if (!Created)
    {
        CloseHandle(InputRead);
        CloseHandle(InputWrite);
        return;
    }
    SetHandleInformation(InputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(ErrorRead, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = InputRead;
    Startup.hStdOutput = ErrorWrite;
    Startup.hStdError = ErrorWrite;
    StringCbPrintfA(CommandLine, sizeof(CommandLine), "cmd.exe /d /c \"(echo ready 1>&2 & %s)%s\"%s\"\"", Holder, Redirection,
                    LogFile);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcessA(%s) failed with %lu\n", CommandLine, GetLastError());
        CloseHandle(InputRead);
        CloseHandle(InputWrite);
        CloseHandle(ErrorRead);
        CloseHandle(ErrorWrite);
        return;
    }
    CloseHandle(InputRead);
    CloseHandle(ErrorWrite);

    Ready = ReadPipe(ErrorRead, Process.hProcess, Text, sizeof(Text), "ready");
    ok(Ready, "%s did not report that it holds the file\n", CommandLine);
    if (Ready)
    {
        ProbeOpen(__LINE__, LogFile, GENERIC_READ, TRUE);
        ProbeOpen(__LINE__, LogFile, GENERIC_WRITE, ShareWrite);
        ProbeOpen(__LINE__, LogFile, DELETE, ShareDelete);
    }

    WriteFile(InputWrite, "x\r\n", 3, &Written, NULL);
    CloseHandle(InputWrite);
    ReadPipe(ErrorRead, Process.hProcess, Text, sizeof(Text), NULL);
    ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "%s did not exit\n", CommandLine);
    TerminateProcess(Process.hProcess, MAXDWORD);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    CloseHandle(ErrorRead);
}

static void WriteBigFile(void)
{
    static CHAR Line[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcd\r\n";
    HANDLE File;
    DWORD Written;
    int Index;

    File = CreateFileA(BigFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed with %lu\n", BigFile, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; Index < 4096; Index++)
        WriteFile(File, Line, sizeof(Line) - 1, &Written, NULL);
    CloseHandle(File);
}

START_TEST(redirect)
{
    CHAR Directory[MAX_PATH], Command[MAX_PATH + 32];

    ok(GetTempPathA(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathA failed with %lu\n", GetLastError());
    StringCbPrintfA(LogFile, sizeof(LogFile), "%scmd-redirect-log.txt", Directory);
    StringCbPrintfA(OutFile, sizeof(OutFile), "%scmd-redirect-out.txt", Directory);
    StringCbPrintfA(BigFile, sizeof(BigFile), "%scmd-redirect-big.txt", Directory);

    TestAppendBesideWriter();
    TestOverwriteBesideWriter();
    TestReadBesideWriter();
    TestNestedAppend();
    TestFailedRedirectionRestores();
    WriteBigFile();
    ProbeRedirection("set /p LINE=", ">>", FALSE, FALSE);
    ProbeRedirection("set /p LINE=", ">", FALSE, FALSE);
    StringCbPrintfA(Command, sizeof(Command), "type \"%s\" 1>&2", BigFile);
    ProbeRedirection(Command, "<", TRUE, FALSE);

    DeleteFileA(LogFile);
    DeleteFileA(OutFile);
    DeleteFileA(BigFile);
}
