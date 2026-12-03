/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a request completing to a completion port whose last handle is closed does not keep its process
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"
#include <winsock2.h>
#include <mswsock.h>
#include <ndk/obfuncs.h>
#include <ndk/iofuncs.h>

#define AFD_POLL_IOCTL 0x12024
#define AFD_POLL_RECEIVE 0x1

typedef struct _POLL_HANDLE
{
    HANDLE Handle;
    ULONG Events;
    NTSTATUS Status;
} POLL_HANDLE;

typedef struct _POLL_INFO
{
    LARGE_INTEGER Timeout;
    ULONG HandleCount;
    ULONG Exclusive;
    POLL_HANDLE Handles[1];
} POLL_INFO;

static ULONG
PointerCount(HANDLE Handle)
{
    OBJECT_BASIC_INFORMATION Info;
    NTSTATUS Status = NtQueryObject(Handle, ObjectBasicInformation, &Info, sizeof(Info), NULL);

    ok(NT_SUCCESS(Status), "NtQueryObject failed: 0x%lx\n", Status);
    return NT_SUCCESS(Status) ? Info.PointerCount : 0;
}

static VOID
PortName(DWORD ProcessId, PWSTR Buffer, SIZE_T Count, PUNICODE_STRING Name)
{
    StringCchPrintfW(Buffer, Count, L"\\BaseNamedObjects\\lnt-iocp-%lu", ProcessId);
    RtlInitUnicodeString(Name, Buffer);
}

static HANDLE
CreateNamedPort(HANDLE File)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    WCHAR Buffer[64];
    HANDLE Port;

    PortName(GetCurrentProcessId(), Buffer, ARRAYSIZE(Buffer), &Name);
    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    if (!NT_SUCCESS(NtCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, &Attributes, 0)))
        return NULL;
    return CreateIoCompletionPort(File, Port, 0x1234, 0);
}

static NTSTATUS
OpenChildPort(DWORD ProcessId)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    WCHAR Buffer[64];
    HANDLE Port;
    NTSTATUS Status;

    PortName(ProcessId, Buffer, ARRAYSIZE(Buffer), &Name);
    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    Status = NtOpenIoCompletion(&Port, IO_COMPLETION_QUERY_STATE, &Attributes);
    if (NT_SUCCESS(Status))
        NtClose(Port);
    return Status;
}

static int
RunAfdChild(PCSTR Mode)
{
    static POLL_INFO Poll;
    IO_STATUS_BLOCK Iosb;
    SOCKADDR_IN Address = { AF_INET };
    WSADATA Data;
    SOCKET Socket, Sender;
    HANDLE Base, Port;
    OVERLAPPED_ENTRY Entry;
    int Length = sizeof(Address);
    DWORD Bytes, Removed;
    NTSTATUS Status;

    if (WSAStartup(MAKEWORD(2, 2), &Data))
        return 20;
    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Socket == INVALID_SOCKET || Sender == INVALID_SOCKET)
        return 21;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (SOCKADDR *)&Address, sizeof(Address)) || getsockname(Socket, (SOCKADDR *)&Address, &Length))
        return 22;
    if (WSAIoctl(Socket, SIO_BASE_HANDLE, NULL, 0, &Base, sizeof(Base), &Bytes, NULL, NULL))
        return 23;
    Port = CreateNamedPort(Base);
    if (!Port)
        return 24;
    Poll.Timeout.QuadPart = MAXLONGLONG;
    Poll.HandleCount = 1;
    Poll.Exclusive = FALSE;
    Poll.Handles[0].Handle = Base;
    Poll.Handles[0].Events = AFD_POLL_RECEIVE;
    Status = NtDeviceIoControlFile(Base, NULL, NULL, &Poll, &Iosb, AFD_POLL_IOCTL, &Poll, sizeof(Poll), &Poll, sizeof(Poll));
    if (Status != STATUS_PENDING)
        return 25;
    if (!strcmp(Mode, "afd-exit"))
    {
        CloseHandle(Port);
    }
    else if (!strcmp(Mode, "afd-early"))
    {
        if (sendto(Sender, "x", 1, 0, (SOCKADDR *)&Address, sizeof(Address)) != 1)
            return 26;
        if (!GetQueuedCompletionStatusEx(Port, &Entry, 1, &Removed, 5000, FALSE) || Entry.lpOverlapped != (LPOVERLAPPED)&Poll)
            return 27;
        CloseHandle(Port);
    }
    else
    {
        CloseHandle(Port);
        if (sendto(Sender, "x", 1, 0, (SOCKADDR *)&Address, sizeof(Address)) != 1)
            return 26;
        Sleep(500);
    }
    ExitProcess(0);
}

static int
RunChild(PCSTR Mode)
{
    if (!strncmp(Mode, "afd-", 4))
        return RunAfdChild(Mode);
    CHAR Name[64], Buffer[16];
    OVERLAPPED Overlapped = { 0 };
    HANDLE Server, Client, Port, Dup = NULL;
    OVERLAPPED *Completed;
    ULONG_PTR Key;
    DWORD Bytes, Observed = 0;

    StringCchPrintfA(Name, ARRAYSIZE(Name), "\\\\.\\pipe\\lnt-iocp-%lu", GetCurrentProcessId());
    Server = CreateNamedPipeA(Name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 0,
                              sizeof(Buffer), 0, NULL);
    if (Server == INVALID_HANDLE_VALUE)
        return 2;
    Client = CreateFileA(Name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (Client == INVALID_HANDLE_VALUE)
        return 3;
    Port = CreateNamedPort(Server);
    if (!Port)
        return 4;
    FillMemory(Buffer, sizeof(Buffer), 0xcc);
    if (ReadFile(Server, Buffer, sizeof(Buffer), NULL, &Overlapped) || GetLastError() != ERROR_IO_PENDING)
        return 5;
    if (!strcmp(Mode, "pipe-dup") &&
        !DuplicateHandle(GetCurrentProcess(), Port, GetCurrentProcess(), &Dup, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return 8;
    if (strcmp(Mode, "pipe-early"))
    {
        CloseHandle(Port);
        Port = Dup;
    }
    if (!WriteFile(Client, "x", 1, &Bytes, NULL))
        return 6;
    if (Port)
    {
        if (GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 5000) && Completed == &Overlapped && Key == 0x1234 &&
            Bytes == 1)
            Observed |= 8;
        CloseHandle(Port);
    }
    else
        Sleep(500);
    if (Overlapped.Internal != STATUS_PENDING)
        Observed |= 1;
    if (Overlapped.Internal == STATUS_SUCCESS && Overlapped.InternalHigh == 1)
        Observed |= 2;
    if (WaitForSingleObject(Server, 0) == WAIT_OBJECT_0)
        Observed |= 4;
    if (Buffer[0] == 'x' && (UCHAR)Buffer[1] == 0xcc)
        Observed |= 0x10;
    if ((UCHAR)Buffer[0] == 0xcc && (UCHAR)Buffer[1] == 0xcc)
        Observed |= 0x20;
    ExitProcess(0x1000 | Observed);
}

START_TEST(IoCompletionClosedPort)
{
    static PCSTR Modes[] = { "pipe-early", "pipe-late", "pipe-dup", "afd-early", "afd-late", "afd-exit" };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR CommandLine[MAX_PATH + 64];
    ULONG ProcessCounts[6] = { 0 }, ThreadCounts[6] = { 0 }, Observed[6] = { 0 };
    NTSTATUS PortStatus;
    DWORD ExitCode;
    char **Argv;
    int Argc, Index;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && !strcmp(Argv[2], "child"))
    {
        ExitProcess(RunChild(Argv[3]));
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Modes); Index++)
    {
        StringCchPrintfA(CommandLine, ARRAYSIZE(CommandLine), "\"%s\" IoCompletionClosedPort child %s", Argv[0], Modes[Index]);
        if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        {
            ok(0, "the %s child could not be started: %lu\n", Modes[Index], GetLastError());
            continue;
        }
        ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "the %s child did not exit\n", Modes[Index]);
        ok(GetExitCodeProcess(Process.hProcess, &ExitCode) && (ExitCode == 0 || (ExitCode & ~0xfffUL) == 0x1000),
           "the %s child returned 0x%lx\n", Modes[Index], ExitCode);
        Observed[Index] = ExitCode & 0xfff;
        Sleep(2000);
        ProcessCounts[Index] = PointerCount(Process.hProcess);
        ThreadCounts[Index] = PointerCount(Process.hThread);
        PortStatus = OpenChildPort(Process.dwProcessId);
        ok(PortStatus == STATUS_OBJECT_NAME_NOT_FOUND, "the %s child's completion port still opens by name: 0x%lx\n",
           Modes[Index], PortStatus);
        trace("%s: process pointers %lu, thread pointers %lu, observed 0x%lx\n", Modes[Index], ProcessCounts[Index],
              ThreadCounts[Index], Observed[Index]);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    ok(ProcessCounts[1] <= ProcessCounts[0] && ThreadCounts[1] <= ThreadCounts[0],
       "a pipe read completed after its port closed leaves process %lu thread %lu pointers, completed before %lu %lu\n",
       ProcessCounts[1], ThreadCounts[1], ProcessCounts[0], ThreadCounts[0]);
    ok(ProcessCounts[4] <= ProcessCounts[3] && ThreadCounts[4] <= ThreadCounts[3],
       "an AFD poll completed after its port closed leaves process %lu thread %lu pointers, completed before %lu %lu\n",
       ProcessCounts[4], ThreadCounts[4], ProcessCounts[3], ThreadCounts[3]);
    ok(ProcessCounts[5] <= ProcessCounts[3] && ThreadCounts[5] <= ThreadCounts[3],
       "an AFD poll completed by process exit after its port closed leaves process %lu thread %lu pointers, completed before %lu %lu\n",
       ProcessCounts[5], ThreadCounts[5], ProcessCounts[3], ThreadCounts[3]);
    ok(ProcessCounts[2] <= ProcessCounts[0] && ThreadCounts[2] <= ThreadCounts[0],
       "a pipe read dequeued through a duplicate port handle leaves process %lu thread %lu pointers, completed before %lu %lu\n",
       ProcessCounts[2], ThreadCounts[2], ProcessCounts[0], ThreadCounts[0]);
    ok(Observed[1] == 0x20, "a pipe read completed after its port closed observed 0x%lx\n", Observed[1]);
    ok(Observed[0] == 0x1f, "a pipe read dequeued from its open port observed 0x%lx\n", Observed[0]);
    ok(Observed[2] == 0x1f, "a pipe read dequeued through a duplicate port handle observed 0x%lx\n", Observed[2]);
}
