/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the connection, configuration and name resolution commands of the network modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

static const char Script[] =
    "$ErrorActionPreference = 'Stop'\r\n"
    "$ProgressPreference = 'SilentlyContinue'\r\n"
    "function Check($Name, $Body) {\r\n"
    "    try { $r = (& $Body) -join ',' } catch { $r = 'EX ' + $_.FullyQualifiedErrorId }\r\n"
    "    [Console]::Out.WriteLine(\"$Name=$r\")\r\n"
    "}\r\n"
    "$Listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)\r\n"
    "$Listener.Start()\r\n"
    "$Open = $Listener.LocalEndpoint.Port\r\n"
    "$Bound = [Net.Sockets.Socket]::new('InterNetwork', 'Stream', 'Tcp')\r\n"
    "$Bound.Bind([Net.IPEndPoint]::new([Net.IPAddress]::Loopback, 0))\r\n"
    "$Closed = $Bound.LocalEndPoint.Port\r\n"
    "Check OpenQuiet { Test-NetConnection 127.0.0.1 -Port $Open -InformationLevel Quiet }\r\n"
    "Check OpenResult { $x = Test-NetConnection 127.0.0.1 -Port $Open; $x.PSTypeNames[0]; $x.TcpTestSucceeded;"
    " $x.PingSucceeded; $x.RemotePort -eq $Open; $x.RemoteAddress; $x.SourceAddress.IPAddress }\r\n"
    "Check ClosedQuiet { Test-NetConnection 127.0.0.1 -Port $Closed -InformationLevel Quiet -WarningAction SilentlyContinue }\r\n"
    "Check ClosedResult { $x = Test-NetConnection 127.0.0.1 -Port $Closed -WarningAction SilentlyContinue -WarningVariable w;"
    " $x.TcpTestSucceeded; $x.PingSucceeded; \"$w\" -eq \"TCP connect to (127.0.0.1 : $Closed) failed\" }\r\n"
    "Check Ping { $x = Test-NetConnection 127.0.0.1; $x.PingSucceeded; $x.PingReplyDetails.Status; $x.RemotePort }\r\n"
    "Check Trace { (Test-NetConnection 127.0.0.1 -TraceRoute -Hops 2).TraceRoute }\r\n"
    "Check Sets { (Get-Command Test-NetConnection).ParameterSets.Name }\r\n"
    "Check Configuration { $a = @(Get-NetIPConfiguration -All); $a.Count -eq @(Get-NetAdapter).Count;"
    " @($a | ? { $_.PSTypeNames[0] -ne 'NetIPConfiguration' }).Count;"
    " @($a | ? { $c = $_; $i = @(Get-NetIPAddress -InterfaceIndex $c.InterfaceIndex -AddressFamily IPv4 -ErrorAction Ignore).IPAddress;"
    " \"$i\" -ne \"$(@($c.IPv4Address).IPAddress)\" }).Count }\r\n"
    "Check NoIndex { Get-NetIPConfiguration -InterfaceIndex 99999 }\r\n"
    "Check NoAlias { Get-NetIPConfiguration -InterfaceAlias no-such-interface }\r\n"
    "Check Command { (Get-Command Resolve-DnsName).CommandType }\r\n"
    "Check Both { Resolve-DnsName localhost | % { \"$($_.QueryType) $($_.IPAddress)\" } }\r\n"
    "Check Address { $x = Resolve-DnsName localhost -Type A; $x.PSTypeNames[0]; $x.Name; $x.Address; $x.DataLength; $x.CharacterSet }\r\n"
    "Check Reverse { $x = Resolve-DnsName 127.0.0.1; $x.PSTypeNames[0]; $x.Name; $x.Server -eq $x.NameHost }\r\n"
    "Check Reverse6 { (Resolve-DnsName ::1).Name }\r\n"
    "Check BadName { Resolve-DnsName a..b -ErrorAction SilentlyContinue -ErrorVariable e; $e.Count;"
    " $e[0].FullyQualifiedErrorId; $e[0].CategoryInfo.Category; $e[0].Exception.NativeErrorCode; $e[0].TargetObject }\r\n"
    "$Listener.Stop()\r\n"
    "$Bound.Dispose()\r\n"
    "[Console]::Out.WriteLine('Done=1')\r\n";

static const struct
{
    const char *Name;
    const char *Value;
} Expected[] =
{
    { "OpenQuiet", "True" },
    { "OpenResult", "TestNetConnectionResult,True,False,True,127.0.0.1,127.0.0.1" },
    { "ClosedQuiet", "False" },
    { "ClosedResult", "False,True,True" },
    { "Ping", "True,Success,0" },
    { "Trace", "127.0.0.1" },
    { "Sets", "ICMP,CommonTCPPort,RemotePort,NetRouteDiagnostics" },
    { "Configuration", "True,0,0" },
    { "NoIndex", "EX CmdletizationQuery_NotFound_InterfaceIndex,Get-NetIPInterface" },
    { "NoAlias", "EX CmdletizationQuery_NotFound_InterfaceAlias,Get-NetIPInterface" },
    { "Command", "Cmdlet" },
    { "Both", "AAAA ::1,A 127.0.0.1" },
    { "Address", "Microsoft.DnsClient.Commands.DnsRecord_A,localhost,127.0.0.1,4,Unicode" },
    { "Reverse", "Microsoft.DnsClient.Commands.DnsRecord_PTR,1.0.0.127.in-addr.arpa.,True" },
    { "Reverse6", "1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.ip6.arpa." },
    { "BadName", "1,ERROR_INVALID_NAME,Microsoft.DnsClient.Commands.ResolveDnsName,ResourceUnavailable,123,a..b" },
    { "Done", "1" }
};

static
BOOL
FindValue(const char *Output, const char *Name, char *Value, size_t Size)
{
    size_t Length = strlen(Name), Count;
    const char *Line;

    for (Line = Output; Line; Line = strchr(Line, '\n'))
    {
        if (*Line == '\n')
            Line++;
        if (!strncmp(Line, Name, Length) && Line[Length] == '=')
        {
            Line += Length + 1;
            Count = strcspn(Line, "\r\n");
            return SUCCEEDED(StringCchCopyNA(Value, Size, Line, Count));
        }
    }
    return FALSE;
}

START_TEST(NetModules)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    WCHAR Shell[MAX_PATH], Folder[MAX_PATH], File[MAX_PATH], Log[MAX_PATH], Command[3 * MAX_PATH];
    static char Output[16384];
    char Value[1024];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Handle;
    DWORD Size, Index;
    BOOL Found;

    ExpandEnvironmentStringsW(L"%ProgramW6432%\\PowerShell\\7\\pwsh.exe", Shell, ARRAYSIZE(Shell));
    if (GetFileAttributesW(Shell) == INVALID_FILE_ATTRIBUTES)
    {
        skip("PowerShell 7 is not installed\n");
        return;
    }
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    StringCchPrintfW(File, ARRAYSIZE(File), L"%sNetModules%lu.ps1", Folder, GetCurrentProcessId());
    StringCchPrintfW(Log, ARRAYSIZE(Log), L"%sNetModules%lu.txt", Folder, GetCurrentProcessId());

    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "script: error %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(Handle, Script, sizeof(Script) - 1, &Size, NULL), "script: error %lu\n", GetLastError());
    CloseHandle(Handle);

    Handle = CreateFileW(Log, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "output: error %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(File);
        return;
    }
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Handle;
    Startup.hStdError = Handle;
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"%s\"", Shell, File);
    Found = CreateProcessW(Shell, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Found, "pwsh: error %lu\n", GetLastError());
    if (Found)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        SetFilePointer(Handle, 0, NULL, FILE_BEGIN);
        Size = 0;
        ok(ReadFile(Handle, Output, sizeof(Output) - 1, &Size, NULL), "output: error %lu\n", GetLastError());
        Output[Size] = 0;
        for (Index = 0; Index < ARRAYSIZE(Expected); Index++)
        {
            Found = FindValue(Output, Expected[Index].Name, Value, sizeof(Value));
            ok(Found, "%s: no result\n", Expected[Index].Name);
            if (Found)
                ok(!strcmp(Value, Expected[Index].Value), "%s: got '%s', expected '%s'\n", Expected[Index].Name, Value, Expected[Index].Value);
        }
    }
    CloseHandle(Handle);
    DeleteFileW(Log);
    DeleteFileW(File);
}
