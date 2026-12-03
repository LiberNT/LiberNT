/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test netstat -e interface statistics against controlled traffic
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>

#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <stdio.h>
#include <string.h>

#define ECHO_COUNT 32
#define ECHO_PAYLOAD_SIZE 1024
#define NETSTAT_OUTPUT_SIZE 8192

typedef struct _ETHERNET_STATS
{
    ULONGLONG BytesReceived;
    ULONGLONG BytesSent;
    ULONGLONG UnicastReceived;
    ULONGLONG UnicastSent;
    ULONGLONG NonUnicastReceived;
    ULONGLONG NonUnicastSent;
} ETHERNET_STATS, *PETHERNET_STATS;

static DWORD
RunCapture(PCWSTR Executable, PCWSTR Arguments, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[MAX_PATH * 2];
    HANDLE Read, Write;
    DWORD Total = 0, Got, ExitCode = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&Read, &Write, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" %ls", Executable, Arguments);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Total + 1 < OutputSize && ReadFile(Read, Output + Total, OutputSize - Total - 1, &Got, NULL) && Got)
        Total += Got;
    Output[Total] = 0;
    CloseHandle(Read);
    if (WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0)
        GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static ULONG
ExtractNumbers(PCSTR Begin, PCSTR End, ULONGLONG *Values, ULONG Capacity)
{
    ULONG Count = 0;

    while (Begin < End)
    {
        if (*Begin >= '0' && *Begin <= '9')
        {
            ULONGLONG Value = 0;

            while (Begin < End && *Begin >= '0' && *Begin <= '9')
            {
                Value = Value * 10 + (*Begin - '0');
                Begin++;
            }
            if (Count < Capacity)
                Values[Count] = Value;
            Count++;
        }
        else
        {
            Begin++;
        }
    }
    return Count;
}

static BOOL
ParseEthernetStats(PCSTR Output, PETHERNET_STATS Stats)
{
    PCSTR Line = Output;
    ULONG Row = 0;

    ZeroMemory(Stats, sizeof(*Stats));
    while (*Line && Row < 3)
    {
        ULONGLONG Values[2];
        PCSTR End = strchr(Line, '\n');
        ULONG Count;

        if (End == NULL)
            End = Line + strlen(Line);
        Count = ExtractNumbers(Line, End, Values, ARRAYSIZE(Values));
        if (Count == 2)
        {
            if (Row == 0)
            {
                Stats->BytesReceived = Values[0];
                Stats->BytesSent = Values[1];
            }
            else if (Row == 1)
            {
                Stats->UnicastReceived = Values[0];
                Stats->UnicastSent = Values[1];
            }
            else
            {
                Stats->NonUnicastReceived = Values[0];
                Stats->NonUnicastSent = Values[1];
            }
            Row++;
        }
        if (!*End)
            break;
        Line = End + 1;
    }
    return Row == 3;
}

static BOOL
FindNetstat(PWSTR Path, DWORD Count)
{
    PWSTR Slash;
    DWORD Length;

    Length = GetModuleFileNameW(NULL, Path, Count);
    if (Length && Length < Count)
    {
        Slash = wcsrchr(Path, L'\\');
        if (Slash)
        {
            wcscpy(Slash + 1, L"netstat.exe");
            if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
                return TRUE;
        }
    }
    Length = GetSystemDirectoryW(Path, Count);
    if (!Length || Length + sizeof("\\netstat.exe") / sizeof(WCHAR) > Count)
        return FALSE;
    wcscat(Path, L"\\netstat.exe");
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
QueryEthernetStats(PCWSTR Netstat, PETHERNET_STATS Stats)
{
    CHAR Output[NETSTAT_OUTPUT_SIZE];
    DWORD ExitCode;

    ExitCode = RunCapture(Netstat, L"-e", Output, sizeof(Output));
    if (ExitCode != 0)
    {
        trace("netstat -e exit code %lu, output:\n%s\n", ExitCode, Output);
        return FALSE;
    }
    if (!ParseEthernetStats(Output, Stats))
    {
        trace("unparsed netstat -e output:\n%s\n", Output);
        return FALSE;
    }
    return TRUE;
}

static IPAddr
FindGateway(VOID)
{
    PMIB_IPFORWARDTABLE Table;
    ULONG Size = 0, Index;
    IPAddr Gateway = INADDR_ANY;

    if (GetIpForwardTable(NULL, &Size, FALSE) != ERROR_INSUFFICIENT_BUFFER)
        return INADDR_ANY;
    Table = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Table)
        return INADDR_ANY;
    if (GetIpForwardTable(Table, &Size, FALSE) == NO_ERROR)
    {
        for (Index = 0; Index < Table->dwNumEntries; Index++)
        {
            if (Table->table[Index].dwForwardDest == INADDR_ANY && Table->table[Index].dwForwardNextHop != INADDR_ANY)
            {
                Gateway = Table->table[Index].dwForwardNextHop;
                break;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, Table);
    return Gateway;
}

static ULONG
EchoBurst(HANDLE Icmp, IPAddr Address, ULONG Count)
{
    BYTE Payload[ECHO_PAYLOAD_SIZE];
    union
    {
        ULONGLONG Alignment;
        BYTE Bytes[sizeof(ICMP_ECHO_REPLY) + ECHO_PAYLOAD_SIZE + 8];
    } Reply;
    ULONG Index, Answered = 0;

    memset(Payload, 0x4f, sizeof(Payload));
    for (Index = 0; Index < Count; Index++)
    {
        if (IcmpSendEcho(Icmp, Address, Payload, sizeof(Payload), NULL,
                         Reply.Bytes, sizeof(Reply.Bytes), 1000) != 0)
        {
            Answered++;
        }
    }
    return Answered;
}

static ULONGLONG
CounterDelta(ULONGLONG After, ULONGLONG Before)
{
    return After >= Before ? After - Before : 0;
}

START_TEST(EthernetStatistics)
{
    WCHAR Netstat[MAX_PATH];
    ETHERNET_STATS Before, AfterLoopback, AfterNic;
    ULONGLONG LoopBytesReceived, LoopBytesSent, LoopUnicastReceived, LoopUnicastSent;
    ULONGLONG NicBytesReceived, NicBytesSent, NicUnicastReceived, NicUnicastSent;
    IPAddr Gateway;
    HANDLE Icmp;
    ULONG LoopAnswered, NicAnswered;

    if (!FindNetstat(Netstat, ARRAYSIZE(Netstat)))
    {
        skip("netstat.exe is missing\n");
        return;
    }

    Gateway = FindGateway();
    if (Gateway == INADDR_ANY)
    {
        skip("No default gateway\n");
        return;
    }
    Icmp = IcmpCreateFile();
    if (Icmp == INVALID_HANDLE_VALUE)
    {
        skip("IcmpCreateFile failed: %lu\n", GetLastError());
        return;
    }
    if (!EchoBurst(Icmp, Gateway, 1))
    {
        skip("The default gateway does not answer ICMP echo\n");
        IcmpCloseHandle(Icmp);
        return;
    }

    if (!QueryEthernetStats(Netstat, &Before))
    {
        ok(FALSE, "netstat -e baseline failed\n");
        IcmpCloseHandle(Icmp);
        return;
    }
    LoopAnswered = EchoBurst(Icmp, htonl(INADDR_LOOPBACK), ECHO_COUNT);
    if (!QueryEthernetStats(Netstat, &AfterLoopback))
    {
        ok(FALSE, "netstat -e after loopback traffic failed\n");
        IcmpCloseHandle(Icmp);
        return;
    }
    NicAnswered = EchoBurst(Icmp, Gateway, ECHO_COUNT);
    if (!QueryEthernetStats(Netstat, &AfterNic))
    {
        ok(FALSE, "netstat -e after NIC traffic failed\n");
        IcmpCloseHandle(Icmp);
        return;
    }
    IcmpCloseHandle(Icmp);

    ok(LoopAnswered == ECHO_COUNT, "%lu of %u loopback echoes answered\n", LoopAnswered, ECHO_COUNT);
    ok(NicAnswered >= ECHO_COUNT / 2, "Only %lu of %u gateway echoes answered\n", NicAnswered, ECHO_COUNT);
    if (NicAnswered < ECHO_COUNT / 2)
        return;
    trace("gateway echoes answered %lu of %u\n", NicAnswered, ECHO_COUNT);

    LoopBytesReceived = CounterDelta(AfterLoopback.BytesReceived, Before.BytesReceived);
    LoopBytesSent = CounterDelta(AfterLoopback.BytesSent, Before.BytesSent);
    LoopUnicastReceived = CounterDelta(AfterLoopback.UnicastReceived, Before.UnicastReceived);
    LoopUnicastSent = CounterDelta(AfterLoopback.UnicastSent, Before.UnicastSent);
    NicBytesReceived = CounterDelta(AfterNic.BytesReceived, AfterLoopback.BytesReceived);
    NicBytesSent = CounterDelta(AfterNic.BytesSent, AfterLoopback.BytesSent);
    NicUnicastReceived = CounterDelta(AfterNic.UnicastReceived, AfterLoopback.UnicastReceived);
    NicUnicastSent = CounterDelta(AfterNic.UnicastSent, AfterLoopback.UnicastSent);

    ok(AfterNic.BytesReceived > AfterLoopback.BytesReceived,
       "received bytes did not grow after NIC traffic\n");
    ok(AfterNic.BytesSent > AfterLoopback.BytesSent,
       "sent bytes did not grow after NIC traffic\n");
    ok(AfterNic.UnicastReceived > AfterLoopback.UnicastReceived,
       "received unicast packets did not grow after NIC traffic\n");
    ok(AfterNic.UnicastSent > AfterLoopback.UnicastSent,
       "sent unicast packets did not grow after NIC traffic\n");

    ok(NicBytesReceived >= (ULONGLONG)NicAnswered * 512,
       "received byte delta %I64u too small for %lu replies\n", NicBytesReceived, NicAnswered);
    ok(NicBytesSent >= (ULONGLONG)NicAnswered * 512,
       "sent byte delta %I64u too small for %lu replies\n", NicBytesSent, NicAnswered);
    ok(NicUnicastReceived >= NicAnswered,
       "received unicast delta %I64u below %lu replies\n", NicUnicastReceived, NicAnswered);
    ok(NicUnicastSent >= NicAnswered,
       "sent unicast delta %I64u below %lu replies\n", NicUnicastSent, NicAnswered);

    ok(LoopBytesReceived * 2 <= NicBytesReceived,
       "loopback received byte delta %I64u is not below NIC delta %I64u\n",
       LoopBytesReceived, NicBytesReceived);
    ok(LoopBytesSent * 2 <= NicBytesSent,
       "loopback sent byte delta %I64u is not below NIC delta %I64u\n",
       LoopBytesSent, NicBytesSent);
    ok(LoopUnicastReceived * 2 <= NicUnicastReceived,
       "loopback received unicast delta %I64u is not below NIC delta %I64u\n",
       LoopUnicastReceived, NicUnicastReceived);
    ok(LoopUnicastSent * 2 <= NicUnicastSent,
       "loopback sent unicast delta %I64u is not below NIC delta %I64u\n",
       LoopUnicastSent, NicUnicastSent);
}
