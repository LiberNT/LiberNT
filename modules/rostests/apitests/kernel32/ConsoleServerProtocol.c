/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a console client served by a process that speaks the ConDrv server protocol
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>

#define IOCTL_CONDRV_READ_IO                CTL_CODE(FILE_DEVICE_CONSOLE, 1, METHOD_OUT_DIRECT, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_COMPLETE_IO            CTL_CODE(FILE_DEVICE_CONSOLE, 2, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_READ_INPUT             CTL_CODE(FILE_DEVICE_CONSOLE, 3, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SET_SERVER_INFORMATION CTL_CODE(FILE_DEVICE_CONSOLE, 7, METHOD_NEITHER, FILE_ANY_ACCESS)

#define CONSOLE_IO_CONNECT        1
#define CONSOLE_IO_DISCONNECT     2
#define CONSOLE_IO_CREATE_OBJECT  3
#define CONSOLE_IO_CLOSE_OBJECT   4
#define CONSOLE_IO_USER_DEFINED   7

#define API_WRITECONSOLE 0x01000006

typedef struct _CD_IO_DESCRIPTOR
{
    LUID Identifier;
    ULONG_PTR Process;
    ULONG_PTR Object;
    ULONG Function;
    ULONG InputSize;
    ULONG OutputSize;
    ULONG Reserved;
} CD_IO_DESCRIPTOR, *PCD_IO_DESCRIPTOR;

typedef struct _CD_IO_BUFFER_DESCRIPTOR
{
    PVOID Data;
    ULONG Size;
    ULONG Offset;
} CD_IO_BUFFER_DESCRIPTOR;

typedef struct _CD_IO_COMPLETE
{
    LUID Identifier;
    IO_STATUS_BLOCK IoStatus;
    CD_IO_BUFFER_DESCRIPTOR Write;
} CD_IO_COMPLETE;

typedef struct _CD_IO_OPERATION
{
    LUID Identifier;
    CD_IO_BUFFER_DESCRIPTOR Buffer;
} CD_IO_OPERATION;

typedef struct _CD_IO_SERVER_INFORMATION
{
    HANDLE InputAvailableEvent;
} CD_IO_SERVER_INFORMATION;

typedef struct _CD_CONNECTION_INFORMATION
{
    ULONG_PTR Process;
    ULONG_PTR Input;
    ULONG_PTR Output;
} CD_CONNECTION_INFORMATION;

typedef struct _CONSOLE_MSG_HEADER
{
    ULONG ApiNumber;
    ULONG ApiDescriptorSize;
} CONSOLE_MSG_HEADER;

typedef struct _CONSOLE_WRITECONSOLE_MSG
{
    ULONG NumBytes;
    BOOLEAN Unicode;
} CONSOLE_WRITECONSOLE_MSG;

typedef struct _BASE_PSEUDO_CONSOLE
{
    HANDLE Signal;
    HANDLE Reference;
    HANDLE Process;
} BASE_PSEUDO_CONSOLE;

#define COOKIE_PROCESS ((ULONG_PTR)0x1000)
#define COOKIE_INPUT   ((ULONG_PTR)0x2000)
#define COOKIE_OUTPUT  ((ULONG_PTR)0x3000)
#define COOKIE_OBJECT  ((ULONG_PTR)0x4000)

static const WCHAR Text[] = L"condrv-server-protocol";

static NTSTATUS
Ioctl(HANDLE Server, HANDLE Event, ULONG Code, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize, PIO_STATUS_BLOCK Iosb)
{
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(Server, Event, NULL, NULL, Iosb, Code, In, InSize, Out, OutSize);
    if (Status == STATUS_PENDING)
    {
        WaitForSingleObject(Event, INFINITE);
        Status = Iosb->Status;
    }
    return Status;
}

static NTSTATUS
Complete(HANDLE Server, HANDLE Event, const LUID *Identifier, NTSTATUS Result, ULONG_PTR Information, PVOID Write, ULONG WriteSize)
{
    CD_IO_COMPLETE Reply;
    IO_STATUS_BLOCK Iosb;

    ZeroMemory(&Reply, sizeof(Reply));
    Reply.Identifier = *Identifier;
    Reply.IoStatus.Status = Result;
    Reply.IoStatus.Information = Information;
    Reply.Write.Data = Write;
    Reply.Write.Size = WriteSize;
    return Ioctl(Server, Event, IOCTL_CONDRV_COMPLETE_IO, &Reply, sizeof(Reply), NULL, 0, &Iosb);
}

static VOID
RunChild(VOID)
{
    HANDLE Output;
    DWORD Written = 0;

    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Output == INVALID_HANDLE_VALUE)
        ExitProcess(2);
    if (!WriteConsoleW(Output, Text, ARRAYSIZE(Text) - 1, &Written, NULL))
        ExitProcess(3);
    ExitProcess(Written == ARRAYSIZE(Text) - 1 ? 0 : 4);
}

static HANDLE
OpenConDrv(PCWSTR Name, HANDLE Root, ACCESS_MASK Access, ULONG Options)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    UNICODE_STRING String;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    Status = NtOpenFile(&Handle, Access, &Attributes, &Iosb, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Options);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Handle : NULL;
}

static HANDLE
StartChild(HANDLE Reference)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    BASE_PSEUDO_CONSOLE *PseudoConsole;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    SIZE_T Size = 0;
    BOOL Success;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleServerProtocol child", Path);
    PseudoConsole = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*PseudoConsole));
    PseudoConsole->Reference = Reference;
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size), "InitializeProcThreadAttributeList failed: %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, PseudoConsole, sizeof(HPCON), NULL, NULL),
       "UpdateProcThreadAttribute failed: %lu\n", GetLastError());
    Success = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &Startup.StartupInfo, &Process);
    ok(Success, "CreateProcessW failed: %lu\n", GetLastError());
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, PseudoConsole);
    if (!Success)
        return NULL;
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

START_TEST(ConsoleServerProtocol)
{
    union
    {
        CD_IO_DESCRIPTOR Descriptor;
        UCHAR Bytes[1024];
    } Message;
    CD_IO_SERVER_INFORMATION Information;
    CD_CONNECTION_INFORMATION Connection;
    IO_STATUS_BLOCK Iosb;
    HANDLE Server, Reference, InputEvent, IoEvent, Child;
    BOOL Connected = FALSE, Disconnected = FALSE, Wrote = FALSE;
    ULONG Objects = 0;
    DWORD ExitCode = 0xffffffff;
    NTSTATUS Status;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
    {
        RunChild();
        return;
    }

    Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (!Server)
        return;
    InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    IoEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    Information.InputAvailableEvent = InputEvent;
    Status = Ioctl(Server, IoEvent, IOCTL_CONDRV_SET_SERVER_INFORMATION, &Information, sizeof(Information), NULL, 0, &Iosb);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Reference = OpenConDrv(L"\\Reference", Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);
    Child = Reference ? StartChild(Reference) : NULL;
    if (Reference)
        NtClose(Reference);

    while (Child && NT_SUCCESS(Status) && !Disconnected)
    {
        PCD_IO_DESCRIPTOR Descriptor = &Message.Descriptor;

        ZeroMemory(&Message, sizeof(Message));
        Status = Ioctl(Server, IoEvent, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message), &Iosb);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;

        switch (Descriptor->Function)
        {
            case CONSOLE_IO_CONNECT:
                ok(!Connected, "The client connected twice\n");
                ok(Descriptor->Process == GetProcessId(Child), "CONNECT is from process %I64u, the child is %lu\n",
                   (ULONGLONG)Descriptor->Process, GetProcessId(Child));
                Connected = TRUE;
                Connection.Process = COOKIE_PROCESS;
                Connection.Input = COOKIE_INPUT;
                Connection.Output = COOKIE_OUTPUT;
                Status = Complete(Server, IoEvent, &Descriptor->Identifier, STATUS_SUCCESS, sizeof(Connection), &Connection, sizeof(Connection));
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_CREATE_OBJECT:
                ok(Descriptor->Process == COOKIE_PROCESS, "CREATE_OBJECT carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                Objects++;
                Status = Complete(Server, IoEvent, &Descriptor->Identifier, STATUS_SUCCESS, COOKIE_OBJECT + Objects, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_USER_DEFINED:
            {
                CONSOLE_MSG_HEADER *Header = (CONSOLE_MSG_HEADER *)(Descriptor + 1);
                PVOID Api = Header + 1;
                ULONG ApiSize = Header->ApiDescriptorSize;

                ok(Descriptor->Process == COOKIE_PROCESS, "API 0x%08lx carries process %I64u\n", Header->ApiNumber, (ULONGLONG)Descriptor->Process);
                ok(ApiSize <= sizeof(Message) - sizeof(*Descriptor) - sizeof(*Header), "API 0x%08lx has a %lu-byte descriptor\n",
                   Header->ApiNumber, ApiSize);
                if (ApiSize > sizeof(Message) - sizeof(*Descriptor) - sizeof(*Header))
                    ApiSize = 0;
                if (Header->ApiNumber == API_WRITECONSOLE)
                {
                    CONSOLE_WRITECONSOLE_MSG *Write = Api;
                    WCHAR Received[64] = { 0 };
                    ULONG Size = Descriptor->InputSize - sizeof(*Header) - ApiSize;
                    CD_IO_OPERATION Operation;

                    ok(Write->Unicode, "WriteConsoleW was sent as ANSI\n");
                    ok(Descriptor->Object != COOKIE_INPUT, "WriteConsole was sent to the input object\n");
                    ok_long(Size, sizeof(Text) - sizeof(WCHAR));
                    ZeroMemory(&Operation, sizeof(Operation));
                    Operation.Identifier = Descriptor->Identifier;
                    Operation.Buffer.Data = Received;
                    Operation.Buffer.Size = min(Size, sizeof(Received) - sizeof(WCHAR));
                    Operation.Buffer.Offset = sizeof(*Header) + ApiSize;
                    Status = Ioctl(Server, IoEvent, IOCTL_CONDRV_READ_INPUT, &Operation, sizeof(Operation), NULL, 0, &Iosb);
                    ok_ntstatus(Status, STATUS_SUCCESS);
                    ok(!wcscmp(Received, Text), "WriteConsole sent \"%ls\"\n", Received);
                    Wrote = TRUE;
                    Write->NumBytes = Size;
                    Status = Complete(Server, IoEvent, &Descriptor->Identifier, STATUS_SUCCESS, Size, Api, ApiSize);
                }
                else
                {
                    Status = Complete(Server, IoEvent, &Descriptor->Identifier, STATUS_SUCCESS, 0, Api, ApiSize);
                }
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;
            }

            case CONSOLE_IO_DISCONNECT:
                ok(Descriptor->Process == COOKIE_PROCESS, "DISCONNECT carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                Disconnected = TRUE;
                break;

            default:
                Status = Complete(Server, IoEvent, &Descriptor->Identifier, STATUS_SUCCESS, 0, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;
        }
    }

    ok(Connected, "The client never connected\n");
    ok(Objects != 0, "The client created no console objects\n");
    ok(Wrote, "WriteConsoleW never reached the server\n");
    ok(Disconnected, "The client never disconnected\n");
    if (Child)
    {
        if (!Disconnected)
            TerminateProcess(Child, 0xdead);
        WaitForSingleObject(Child, INFINITE);
        GetExitCodeProcess(Child, &ExitCode);
        ok_long(ExitCode, 0);
        CloseHandle(Child);
    }
    CloseHandle(IoEvent);
    CloseHandle(InputEvent);
    NtClose(Server);
}
