/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS net command
 * FILE:            base/applications/network/net/cmdView.c
 * PURPOSE:         net view: the servers the client knows, and a server's shares
 *
 * PROGRAMMERS:     Eitan Hadar (eitanhadar4@gmail.com)
 */

#include "net.h"

/* `net view` lists the known-servers cache and `net view \\server` the server's shares, both
 * through the SMB client engine's console modes (`smbc --servers`, `smbc --shares \\server`):
 * the same snapshot WNetEnumResource lists, the same share enumeration the shell uses. The
 * engine writes "name<TAB>comment" and "share<TAB>type<TAB>remark" lines in UTF-8; its exit
 * code is the command's, its diagnostics (stderr) are shown as they are. */

#define NET_VIEW_OUTPUT_MAX  65536

/* the engine's console mode run with its output read whole; *Output is its stdout as UTF-16
 * (the caller frees it), *Diagnostics its stderr likewise (shown after the table, never parsed);
 * the return value is the engine's exit code or a Win32 error */
static DWORD
NetViewRunEngine(const WCHAR *Arguments, PWSTR *Output, PWSTR *Diagnostics)
{
    WCHAR CommandLine[1024], SystemDirectory[MAX_PATH];
    SECURITY_ATTRIBUTES Security;
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Process;
    HANDLE ReadEnd = NULL, WriteEnd = NULL, ReadErr = NULL, WriteErr = NULL;
    PCHAR Raw, RawErr;
    PWSTR Text;
    DWORD Got, ExitCode = ERROR_NOT_ENOUGH_MEMORY;
    SIZE_T Used = 0, UsedErr = 0;

    *Output = *Diagnostics = NULL;
    Raw = HeapAlloc(GetProcessHeap(), 0, NET_VIEW_OUTPUT_MAX);
    RawErr = HeapAlloc(GetProcessHeap(), 0, NET_VIEW_OUTPUT_MAX);
    if (Raw == NULL || RawErr == NULL)
        goto done;
    if (!GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory)))
    {
        ExitCode = GetLastError();
        goto done;
    }
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\\smbc.exe\" %s", SystemDirectory, Arguments);
    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = NULL;
    Security.bInheritHandle = TRUE;
    if (!CreatePipe(&ReadEnd, &WriteEnd, &Security, 0))
    {
        ExitCode = GetLastError();
        goto done;
    }
    SetHandleInformation(ReadEnd, HANDLE_FLAG_INHERIT, 0);
    if (!CreatePipe(&ReadErr, &WriteErr, &Security, 0))
    {
        ExitCode = GetLastError();
        goto done;
    }
    SetHandleInformation(ReadErr, HANDLE_FLAG_INHERIT, 0);
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = WriteEnd;
    Startup.hStdError = WriteErr;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        ExitCode = GetLastError();
        goto done;
    }
    CloseHandle(WriteEnd);
    WriteEnd = NULL;
    CloseHandle(WriteErr);
    WriteErr = NULL;
    CloseHandle(Process.hThread);
    for (;;)
    {
        if (!ReadFile(ReadEnd, Raw + Used, (DWORD)(NET_VIEW_OUTPUT_MAX - 1 - Used), &Got, NULL) || Got == 0)
            break;
        Used += Got;
        if (Used >= NET_VIEW_OUTPUT_MAX - 1)
            break;
    }
    Raw[Used] = 0;
    for (;;)
    {
        if (!ReadFile(ReadErr, RawErr + UsedErr, (DWORD)(NET_VIEW_OUTPUT_MAX - 1 - UsedErr), &Got, NULL) || Got == 0)
            break;
        UsedErr += Got;
        if (UsedErr >= NET_VIEW_OUTPUT_MAX - 1)
            break;
    }
    RawErr[UsedErr] = 0;
    if (WaitForSingleObject(Process.hProcess, 30000) != WAIT_OBJECT_0 || !GetExitCodeProcess(Process.hProcess, &ExitCode))
        ExitCode = WAIT_TIMEOUT;
    CloseHandle(Process.hProcess);
    Text = HeapAlloc(GetProcessHeap(), 0, (Used + UsedErr + 2) * sizeof(WCHAR));
    if (Text == NULL)
    {
        ExitCode = ERROR_NOT_ENOUGH_MEMORY;
        goto done;
    }
    MultiByteToWideChar(CP_UTF8, 0, Raw, -1, Text, (int)(Used + 1));
    *Output = Text;
    if (UsedErr != 0)
    {
        *Diagnostics = Text + Used + 1;
        MultiByteToWideChar(CP_UTF8, 0, RawErr, -1, *Diagnostics, (int)(UsedErr + 1));
    }
done:
    if (WriteEnd != NULL)
        CloseHandle(WriteEnd);
    if (ReadEnd != NULL)
        CloseHandle(ReadEnd);
    if (WriteErr != NULL)
        CloseHandle(WriteErr);
    if (ReadErr != NULL)
        CloseHandle(ReadErr);
    HeapFree(GetProcessHeap(), 0, Raw);
    HeapFree(GetProcessHeap(), 0, RawErr);
    return ExitCode;
}

/* the engine's diagnostics (its stderr) as they are, on our stderr */
static VOID
NetViewShowDiagnostics(PWSTR Diagnostics)
{
    if (Diagnostics != NULL && Diagnostics[0] != 0)
        ConPuts(StdErr, Diagnostics);
}

/* the engine's diagnostics (the lines before its output, if it failed) as they are */
static VOID
NetViewShowFailure(PWSTR Output, DWORD Code)
{
    if (Output != NULL && Output[0] != 0)
    {
        ConPuts(StdOut, Output);
        if (Output[wcslen(Output) - 1] != L'\n')
            ConPuts(StdOut, L"\n");
    }
    if (Code != 0 && Code != WAIT_TIMEOUT)
        PrintErrorMessage(Code);
}

/* "name<TAB>comment" lines: the servers table */
static INT
NetViewServers(VOID)
{
    PWSTR Output = NULL, Diagnostics = NULL, Line, Next, Tab;
    DWORD Code = NetViewRunEngine(L"--servers", &Output, &Diagnostics);
    ULONG Count = 0;

    NetViewShowDiagnostics(Diagnostics);
    if ((Code != 0 && Code != WAIT_TIMEOUT) || Output == NULL)
    {
        NetViewShowFailure(Output, Code);
        HeapFree(GetProcessHeap(), 0, Output);
        return 1;
    }
    ConPuts(StdOut, L"Server Name           Remark\n");
    ConPuts(StdOut, L"---------------------------------------------\n");
    for (Line = Output; Line != NULL && *Line != 0; Line = Next)
    {
        Next = wcschr(Line, L'\n');
        if (Next != NULL)
            *Next++ = 0;
        while (*Line == L'\r')
            Line++;
        if (*Line == 0)
            continue;
        Tab = wcschr(Line, L'\t');
        if (Tab != NULL)
            *Tab = 0;
        ConPrintf(StdOut, L"\\\\%-20s %s\n", Line, Tab != NULL ? Tab + 1 : L"");
        Count++;
    }
    ConPuts(StdOut, Count != 0 ? L"The command completed successfully.\n\n" : L"There are no entries in the list.\n\n");
    HeapFree(GetProcessHeap(), 0, Output);
    return 0;
}

/* "share<TAB>type<TAB>remark" lines: the shares of one server */
static INT
NetViewShares(const WCHAR *Server)
{
    WCHAR Arguments[1024];
    PWSTR Output = NULL, Diagnostics = NULL, Line, Next, Fields[3];
    DWORD Code;
    ULONG Count = 0;

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"--shares %s", Server);
    Code = NetViewRunEngine(Arguments, &Output, &Diagnostics);
    NetViewShowDiagnostics(Diagnostics);
    if (Code != 0 || Output == NULL)
    {
        NetViewShowFailure(Output, Code);
        HeapFree(GetProcessHeap(), 0, Output);
        return 1;
    }
    ConPrintf(StdOut, L"Shared resources at %s\n\n", Server);
    ConPuts(StdOut, L"Share name            Type  Comment\n");
    ConPuts(StdOut, L"-------------------------------------------\n");
    for (Line = Output; Line != NULL && *Line != 0; Line = Next)
    {
        INT i;
        PWSTR Field;

        Next = wcschr(Line, L'\n');
        if (Next != NULL)
            *Next++ = 0;
        while (*Line == L'\r')
            Line++;
        if (*Line == 0)
            continue;
        Field = Line;
        for (i = 0; i < 3; i++)
        {
            PWSTR Tab = wcschr(Field, L'\t');

            if (Tab != NULL)
                *Tab = 0;
            Fields[i] = Field;
            if (Tab == NULL)
            {
                i++;
                break;
            }
            Field = Tab + 1;
        }
        for (; i < 3; i++)
            Fields[i] = L"";
        ConPrintf(StdOut, L"%-20s %-4s  %s\n", Fields[0], Fields[1], Fields[2]);
        Count++;
    }
    ConPuts(StdOut, Count != 0 ? L"The command completed successfully.\n\n" : L"There are no entries in the list.\n\n");
    HeapFree(GetProcessHeap(), 0, Output);
    return 0;
}

INT
cmdView(INT argc, WCHAR **argv)
{
    INT i;

    for (i = 2; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"/help") == 0 || _wcsicmp(argv[i], L"/?") == 0)
        {
            PrintMessageString(4381);
            ConPuts(StdOut, L"\n");
            ConPuts(StdOut, L"NET VIEW\n");
            ConPuts(StdOut, L"[\\\\computername]\n");
            return 1;
        }
    }
    if (argc == 2)
        return NetViewServers();
    if (argc == 3 && ((argv[2][0] == L'\\' && argv[2][1] == L'\\') || (argv[2][0] == L'/' && argv[2][1] == L'/')) &&
        argv[2][2] != 0)
        return NetViewShares(argv[2]);
    PrintMessageString(4381);
    ConPuts(StdOut, L"\n");
    ConPuts(StdOut, L"NET VIEW\n");
    ConPuts(StdOut, L"[\\\\computername]\n");
    return 1;
}
