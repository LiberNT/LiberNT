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
#define IOCTL_CONDRV_WRITE_OUTPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 4, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SET_SERVER_INFORMATION CTL_CODE(FILE_DEVICE_CONSOLE, 7, METHOD_NEITHER, FILE_ANY_ACCESS)

#define CONSOLE_IO_CONNECT        1
#define CONSOLE_IO_DISCONNECT     2
#define CONSOLE_IO_CREATE_OBJECT  3
#define CONSOLE_IO_CLOSE_OBJECT   4
#define CONSOLE_IO_RAW_WRITE      5
#define CONSOLE_IO_RAW_READ       6
#define CONSOLE_IO_USER_DEFINED   7

#define API_GETCP                0x01000000
#define API_GETMODE              0x01000001
#define API_SETMODE              0x01000002
#define API_GETNUMBEROFINPUTEVENTS 0x01000003
#define API_GETCONSOLEINPUT      0x01000004
#define API_READCONSOLE          0x01000005
#define API_WRITECONSOLE         0x01000006
#define API_FLUSHINPUTBUFFER     0x02000003
#define API_SETCP                0x02000004
#define API_GETCURSORINFO        0x02000005
#define API_SETCURSORINFO        0x02000006
#define API_GETSCREENBUFFERINFO  0x02000007
#define API_SETSCREENBUFFERSIZE  0x02000009
#define API_SETCURSORPOSITION    0x0200000A
#define API_SETTEXTATTRIBUTE     0x0200000D
#define API_SETWINDOWINFO        0x0200000E
#define API_WRITECONSOLEINPUT    0x02000010
#define API_GETTITLE             0x02000014
#define API_SETTITLE             0x02000015

#define CONSOLE_READ_NOREMOVE 0x0001
#define CONSOLE_READ_NOWAIT   0x0002

#define SEEN_SETMODE     0x00000001
#define SEEN_SETCP_IN    0x00000002
#define SEEN_SETCP_OUT   0x00000004
#define SEEN_PEEK        0x00000008
#define SEEN_READINPUT   0x00000010
#define SEEN_WRITEINPUT  0x00000020
#define SEEN_READCONSOLE 0x00000040
#define SEEN_RAWREAD     0x00000080
#define SEEN_RAWWRITE    0x00000100
#define SEEN_CURSORPOS   0x00000200
#define SEEN_ATTRIBUTE   0x00000400
#define SEEN_CURSORINFO  0x00000800
#define SEEN_BUFFERSIZE  0x00001000
#define SEEN_WINDOWINFO  0x00002000
#define SEEN_SETTITLE    0x00004000
#define SEEN_FLUSH       0x00008000
#define SEEN_ALL         0x0000ffff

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

typedef struct _CD_CREATE_OBJECT_INFORMATION
{
    ULONG ObjectType;
    ULONG ShareMode;
    ACCESS_MASK DesiredAccess;
} CD_CREATE_OBJECT_INFORMATION;

typedef struct _CONSOLE_WRITECONSOLE_MSG
{
    ULONG NumBytes;
    BOOLEAN Unicode;
} CONSOLE_WRITECONSOLE_MSG;

typedef struct _CONSOLE_GETCP_MSG
{
    ULONG CodePage;
    BOOLEAN Output;
} CONSOLE_GETCP_MSG, CONSOLE_SETCP_MSG;

typedef struct _CONSOLE_MODE_MSG
{
    ULONG Mode;
} CONSOLE_MODE_MSG;

typedef struct _CONSOLE_GETCONSOLEINPUT_MSG
{
    ULONG NumRecords;
    USHORT Flags;
    BOOLEAN Unicode;
} CONSOLE_GETCONSOLEINPUT_MSG;

typedef struct _CONSOLE_READCONSOLE_MSG
{
    BOOLEAN Unicode;
    BOOLEAN ProcessControlZ;
    USHORT ExeNameLength;
    ULONG InitialNumBytes;
    ULONG CtrlWakeupMask;
    ULONG ControlKeyState;
    ULONG NumBytes;
} CONSOLE_READCONSOLE_MSG;

typedef struct _CONSOLE_CURSORINFO_MSG
{
    ULONG CursorSize;
    BOOLEAN Visible;
} CONSOLE_CURSORINFO_MSG;

typedef struct _CONSOLE_SCREENBUFFERINFO_MSG
{
    COORD Size;
    COORD CursorPosition;
    COORD ScrollPosition;
    USHORT Attributes;
    COORD CurrentWindowSize;
    COORD MaximumWindowSize;
    USHORT PopupAttributes;
    BOOLEAN FullscreenSupported;
    COLORREF ColorTable[16];
} CONSOLE_SCREENBUFFERINFO_MSG;

typedef struct _CONSOLE_SETWINDOWINFO_MSG
{
    BOOLEAN Absolute;
    SMALL_RECT Window;
} CONSOLE_SETWINDOWINFO_MSG;

typedef struct _CONSOLE_WRITECONSOLEINPUT_MSG
{
    ULONG NumRecords;
    BOOLEAN Unicode;
    BOOLEAN Append;
} CONSOLE_WRITECONSOLEINPUT_MSG;

typedef struct _CONSOLE_GETTITLE_MSG
{
    ULONG TitleLength;
    BOOLEAN Unicode;
    BOOLEAN Original;
} CONSOLE_GETTITLE_MSG;

typedef struct _CONSOLE_SETTITLE_MSG
{
    BOOLEAN Unicode;
} CONSOLE_SETTITLE_MSG;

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

static INPUT_RECORD
KeyRecord(WCHAR Char)
{
    INPUT_RECORD Record;

    ZeroMemory(&Record, sizeof(Record));
    Record.EventType = KEY_EVENT;
    Record.Event.KeyEvent.bKeyDown = TRUE;
    Record.Event.KeyEvent.wRepeatCount = 1;
    Record.Event.KeyEvent.uChar.UnicodeChar = Char;
    return Record;
}

static UINT
RunChildSteps(VOID)
{
    static const SMALL_RECT Window = { 0, 0, 39, 19 };
    static const COORD CursorPosition = { 7, 8 };
    static const COORD BufferSize = { 100, 200 };
    CONSOLE_SCREEN_BUFFER_INFO Info;
    CONSOLE_CURSOR_INFO Cursor;
    INPUT_RECORD Records[4];
    HANDLE Input, Output;
    DWORD Count = 0, Mode = 0;
    WCHAR Buffer[64];
    CHAR Raw[16];

    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Output == INVALID_HANDLE_VALUE)
        return 2;
    if (!WriteConsoleW(Output, Text, ARRAYSIZE(Text) - 1, &Count, NULL))
        return 3;
    if (Count != ARRAYSIZE(Text) - 1)
        return 4;
    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Input == INVALID_HANDLE_VALUE)
        return 5;
    if (!GetConsoleMode(Output, &Mode) || Mode != 0x1234)
        return 10;
    if (!GetConsoleMode(Input, &Mode) || Mode != 0x5678)
        return 11;
    if (!SetConsoleMode(Input, 7))
        return 12;
    if (GetConsoleCP() != 932)
        return 13;
    if (GetConsoleOutputCP() != 65001)
        return 14;
    if (!SetConsoleCP(437))
        return 15;
    if (!SetConsoleOutputCP(850))
        return 16;
    if (!GetNumberOfConsoleInputEvents(Input, &Count) || Count != 3)
        return 17;
    if (!PeekConsoleInputW(Input, Records, ARRAYSIZE(Records), &Count) || Count != 2 ||
        Records[0].Event.KeyEvent.uChar.UnicodeChar != L'a' || Records[1].Event.KeyEvent.uChar.UnicodeChar != L'b')
        return 18;
    if (!ReadConsoleInputW(Input, Records, ARRAYSIZE(Records), &Count) || Count != 1 ||
        Records[0].Event.KeyEvent.uChar.UnicodeChar != L'c')
        return 19;
    Records[0] = KeyRecord(L'x');
    Records[1] = KeyRecord(L'y');
    if (!WriteConsoleInputW(Input, Records, 2, &Count) || Count != 2)
        return 20;
    if (!ReadConsoleW(Input, Buffer, ARRAYSIZE(Buffer), &Count, NULL) || Count != 6 || wcsncmp(Buffer, L"line\r\n", 6))
        return 21;
    if (!ReadFile(Input, Raw, sizeof(Raw), &Count, NULL) || Count != 3 || memcmp(Raw, "raw", 3))
        return 22;
    if (!WriteFile(Output, "abc", 3, &Count, NULL) || Count != 3)
        return 23;
    if (!GetConsoleScreenBufferInfo(Output, &Info))
        return 24;
    if (Info.dwSize.X != 80 || Info.dwSize.Y != 300 || Info.dwCursorPosition.X != 5 || Info.dwCursorPosition.Y != 6 ||
        Info.wAttributes != 0x1e)
        return 25;
    if (Info.srWindow.Left != 0 || Info.srWindow.Top != 10 || Info.srWindow.Right != 78 || Info.srWindow.Bottom != 33)
        return 35;
    if (Info.dwMaximumWindowSize.X != 80 || Info.dwMaximumWindowSize.Y != 50)
        return 36;
    if (!GetConsoleCursorInfo(Output, &Cursor) || Cursor.dwSize != 25 || !Cursor.bVisible)
        return 26;
    if (!SetConsoleCursorPosition(Output, CursorPosition))
        return 27;
    if (!SetConsoleTextAttribute(Output, 0x2f))
        return 28;
    Cursor.dwSize = 50;
    Cursor.bVisible = FALSE;
    if (!SetConsoleCursorInfo(Output, &Cursor))
        return 29;
    if (!SetConsoleScreenBufferSize(Output, BufferSize))
        return 30;
    if (!SetConsoleWindowInfo(Output, TRUE, &Window))
        return 31;
    if (!SetConsoleTitleW(L"title-x"))
        return 32;
    if (GetConsoleTitleW(Buffer, ARRAYSIZE(Buffer)) != 9 || wcscmp(Buffer, L"srv-title"))
        return 33;
    if (!FlushConsoleInputBuffer(Input))
        return 34;
    return 0;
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

typedef struct _SERVER_STATE
{
    HANDLE Server;
    HANDLE Event;
    ULONG Objects;
    ULONG ObjectTypes[16];
    ULONG Seen;
    BOOL Wrote;
} SERVER_STATE, *PSERVER_STATE;

static NTSTATUS
Transfer(PSERVER_STATE State, ULONG Code, const CD_IO_DESCRIPTOR *Descriptor, ULONG Offset, PVOID Data, ULONG Size)
{
    CD_IO_OPERATION Operation;
    IO_STATUS_BLOCK Iosb;

    ZeroMemory(&Operation, sizeof(Operation));
    Operation.Identifier = Descriptor->Identifier;
    Operation.Buffer.Data = Data;
    Operation.Buffer.Size = Size;
    Operation.Buffer.Offset = Offset;
    return Ioctl(State->Server, State->Event, Code, &Operation, sizeof(Operation), NULL, 0, &Iosb);
}

static ULONG
ObjectType(PSERVER_STATE State, ULONG_PTR Object)
{
    if (Object == COOKIE_INPUT)
        return 1;
    if (Object == COOKIE_OUTPUT)
        return 2;
    if (Object > COOKIE_OBJECT && Object <= COOKIE_OBJECT + State->Objects && Object - COOKIE_OBJECT <= ARRAYSIZE(State->ObjectTypes))
        return State->ObjectTypes[Object - COOKIE_OBJECT - 1];
    return 0;
}

static NTSTATUS
HandleApi(PSERVER_STATE State, PCD_IO_DESCRIPTOR Descriptor, ULONG MessageSize)
{
    CONSOLE_MSG_HEADER *Header = (CONSOLE_MSG_HEADER *)(Descriptor + 1);
    PUCHAR Api = (PUCHAR)(Header + 1);
    ULONG ApiSize = Header->ApiDescriptorSize;
    ULONG Type = ObjectType(State, Descriptor->Object);
    ULONG_PTR Information = 0;
    ULONG Payload = 0;
    NTSTATUS Status;

    ok(Descriptor->Process == COOKIE_PROCESS, "API 0x%08lx carries process %I64u\n", Header->ApiNumber, (ULONGLONG)Descriptor->Process);
    ok(ApiSize <= MessageSize - sizeof(*Descriptor) - sizeof(*Header), "API 0x%08lx has a %lu-byte descriptor\n",
       Header->ApiNumber, ApiSize);
    if (ApiSize > MessageSize - sizeof(*Descriptor) - sizeof(*Header))
        ApiSize = 0;
    if (Descriptor->InputSize > sizeof(*Header) + ApiSize)
        Payload = Descriptor->InputSize - sizeof(*Header) - ApiSize;

    switch (Header->ApiNumber)
    {
        case API_GETCP:
        {
            CONSOLE_GETCP_MSG *Message = (PVOID)Api;

            Message->CodePage = Message->Output ? 65001 : 932;
            break;
        }

        case API_GETMODE:
            ((CONSOLE_MODE_MSG *)Api)->Mode = (Type == 1) ? 0x5678 : 0x1234;
            break;

        case API_SETMODE:
            ok_long(Type, 1);
            ok_long(((CONSOLE_MODE_MSG *)Api)->Mode, 7);
            State->Seen |= SEEN_SETMODE;
            break;

        case API_GETNUMBEROFINPUTEVENTS:
            ok_long(Type, 1);
            *(PULONG)Api = 3;
            break;

        case API_GETCONSOLEINPUT:
        {
            CONSOLE_GETCONSOLEINPUT_MSG *Message = (PVOID)Api;
            INPUT_RECORD Records[2];
            ULONG Count;

            ok_long(Type, 1);
            ok(Message->Unicode, "GetConsoleInput was sent as ANSI\n");
            if (Message->Flags & CONSOLE_READ_NOREMOVE)
            {
                ok_long(Message->Flags, CONSOLE_READ_NOREMOVE | CONSOLE_READ_NOWAIT);
                Records[0] = KeyRecord(L'a');
                Records[1] = KeyRecord(L'b');
                Count = 2;
                State->Seen |= SEEN_PEEK;
            }
            else
            {
                ok_long(Message->Flags, 0);
                Records[0] = KeyRecord(L'c');
                Count = 1;
                State->Seen |= SEEN_READINPUT;
            }
            Status = Transfer(State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, ApiSize, Records, Count * sizeof(INPUT_RECORD));
            ok_ntstatus(Status, STATUS_SUCCESS);
            Message->NumRecords = Count;
            Information = Count * sizeof(INPUT_RECORD);
            break;
        }

        case API_READCONSOLE:
        {
            CONSOLE_READCONSOLE_MSG *Message = (PVOID)Api;
            static const WCHAR Line[] = L"line\r\n";

            ok_long(Type, 1);
            ok(Message->Unicode, "ReadConsoleW was sent as ANSI\n");
            ok_long(Message->InitialNumBytes, 0);
            ok_long(Message->CtrlWakeupMask, 0);
            Status = Transfer(State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, ApiSize, (PVOID)Line, sizeof(Line) - sizeof(WCHAR));
            ok_ntstatus(Status, STATUS_SUCCESS);
            Message->NumBytes = sizeof(Line) - sizeof(WCHAR);
            Information = Message->NumBytes;
            State->Seen |= SEEN_READCONSOLE;
            break;
        }

        case API_WRITECONSOLE:
        {
            CONSOLE_WRITECONSOLE_MSG *Write = (PVOID)Api;
            WCHAR Received[64] = { 0 };

            ok(Write->Unicode, "WriteConsoleW was sent as ANSI\n");
            ok_long(Type, 2);
            ok_long(Payload, sizeof(Text) - sizeof(WCHAR));
            Status = Transfer(State, IOCTL_CONDRV_READ_INPUT, Descriptor, sizeof(*Header) + ApiSize, Received,
                              min(Payload, sizeof(Received) - sizeof(WCHAR)));
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(!wcscmp(Received, Text), "WriteConsole sent \"%ls\"\n", Received);
            State->Wrote = TRUE;
            Write->NumBytes = Payload;
            Information = Payload;
            break;
        }

        case API_FLUSHINPUTBUFFER:
            ok_long(Type, 1);
            State->Seen |= SEEN_FLUSH;
            break;

        case API_SETCP:
        {
            CONSOLE_SETCP_MSG *Message = (PVOID)Api;

            ok_long(Message->CodePage, Message->Output ? 850 : 437);
            State->Seen |= Message->Output ? SEEN_SETCP_OUT : SEEN_SETCP_IN;
            break;
        }

        case API_GETCURSORINFO:
        {
            CONSOLE_CURSORINFO_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            Message->CursorSize = 25;
            Message->Visible = TRUE;
            break;
        }

        case API_SETCURSORINFO:
        {
            CONSOLE_CURSORINFO_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            ok_long(Message->CursorSize, 50);
            ok(!Message->Visible, "SetConsoleCursorInfo sent a visible cursor\n");
            State->Seen |= SEEN_CURSORINFO;
            break;
        }

        case API_GETSCREENBUFFERINFO:
        {
            CONSOLE_SCREENBUFFERINFO_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            ok_long(ApiSize, sizeof(*Message));
            ZeroMemory(Message, sizeof(*Message));
            Message->Size.X = 80;
            Message->Size.Y = 300;
            Message->CursorPosition.X = 5;
            Message->CursorPosition.Y = 6;
            Message->ScrollPosition.X = 0;
            Message->ScrollPosition.Y = 10;
            Message->Attributes = 0x1e;
            Message->CurrentWindowSize.X = 79;
            Message->CurrentWindowSize.Y = 24;
            Message->MaximumWindowSize.X = 80;
            Message->MaximumWindowSize.Y = 50;
            Message->PopupAttributes = 0xf5;
            break;
        }

        case API_SETSCREENBUFFERSIZE:
        {
            COORD *Size = (PVOID)Api;

            ok_long(Type, 2);
            ok(Size->X == 100 && Size->Y == 200, "SetConsoleScreenBufferSize sent %d x %d\n", Size->X, Size->Y);
            State->Seen |= SEEN_BUFFERSIZE;
            break;
        }

        case API_SETCURSORPOSITION:
        {
            COORD *Position = (PVOID)Api;

            ok_long(Type, 2);
            ok(Position->X == 7 && Position->Y == 8, "SetConsoleCursorPosition sent %d, %d\n", Position->X, Position->Y);
            State->Seen |= SEEN_CURSORPOS;
            break;
        }

        case API_SETTEXTATTRIBUTE:
            ok_long(Type, 2);
            ok_long(*(PUSHORT)Api, 0x2f);
            State->Seen |= SEEN_ATTRIBUTE;
            break;

        case API_SETWINDOWINFO:
        {
            CONSOLE_SETWINDOWINFO_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            ok(Message->Absolute, "SetConsoleWindowInfo was sent as relative\n");
            ok(Message->Window.Left == 0 && Message->Window.Top == 0 && Message->Window.Right == 39 && Message->Window.Bottom == 19,
               "SetConsoleWindowInfo sent %d,%d-%d,%d\n", Message->Window.Left, Message->Window.Top,
               Message->Window.Right, Message->Window.Bottom);
            State->Seen |= SEEN_WINDOWINFO;
            break;
        }

        case API_WRITECONSOLEINPUT:
        {
            CONSOLE_WRITECONSOLEINPUT_MSG *Message = (PVOID)Api;
            INPUT_RECORD Records[2];

            ok_long(Type, 1);
            ok(Message->Unicode, "WriteConsoleInputW was sent as ANSI\n");
            ok_long(Payload, sizeof(Records));
            ZeroMemory(Records, sizeof(Records));
            Status = Transfer(State, IOCTL_CONDRV_READ_INPUT, Descriptor, sizeof(*Header) + ApiSize, Records,
                              min(Payload, sizeof(Records)));
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(Records[0].Event.KeyEvent.uChar.UnicodeChar == L'x' && Records[1].Event.KeyEvent.uChar.UnicodeChar == L'y',
               "WriteConsoleInputW sent %#x %#x\n", Records[0].Event.KeyEvent.uChar.UnicodeChar,
               Records[1].Event.KeyEvent.uChar.UnicodeChar);
            Message->NumRecords = Payload / sizeof(INPUT_RECORD);
            State->Seen |= SEEN_WRITEINPUT;
            break;
        }

        case API_GETTITLE:
        {
            CONSOLE_GETTITLE_MSG *Message = (PVOID)Api;
            static const WCHAR Title[] = L"srv-title";

            ok(Message->Unicode, "GetConsoleTitleW was sent as ANSI\n");
            ok(!Message->Original, "GetConsoleTitleW asked for the original title\n");
            Status = Transfer(State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, ApiSize, (PVOID)Title, sizeof(Title) - sizeof(WCHAR));
            ok_ntstatus(Status, STATUS_SUCCESS);
            Message->TitleLength = ARRAYSIZE(Title) - 1;
            Information = sizeof(Title) - sizeof(WCHAR);
            break;
        }

        case API_SETTITLE:
        {
            WCHAR Title[32] = { 0 };

            ok(((CONSOLE_SETTITLE_MSG *)Api)->Unicode, "SetConsoleTitleW was sent as ANSI\n");
            Status = Transfer(State, IOCTL_CONDRV_READ_INPUT, Descriptor, sizeof(*Header) + ApiSize, Title,
                              min(Payload, sizeof(Title) - sizeof(WCHAR)));
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(!wcscmp(Title, L"title-x"), "SetConsoleTitleW sent \"%ls\"\n", Title);
            State->Seen |= SEEN_SETTITLE;
            break;
        }

        default:
            break;
    }
    return Complete(State->Server, State->Event, &Descriptor->Identifier, STATUS_SUCCESS, Information, Api, ApiSize);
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
    SERVER_STATE State;
    IO_STATUS_BLOCK Iosb;
    HANDLE Reference, InputEvent, Child;
    BOOL Connected = FALSE, Disconnected = FALSE;
    DWORD ExitCode = 0xffffffff;
    NTSTATUS Status;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
    {
        ExitProcess(RunChildSteps());
        return;
    }

    ZeroMemory(&State, sizeof(State));
    State.Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (!State.Server)
        return;
    InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    State.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Information.InputAvailableEvent = InputEvent;
    Status = Ioctl(State.Server, State.Event, IOCTL_CONDRV_SET_SERVER_INFORMATION, &Information, sizeof(Information), NULL, 0, &Iosb);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Reference = OpenConDrv(L"\\Reference", State.Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);
    Child = Reference ? StartChild(Reference) : NULL;
    if (Reference)
        NtClose(Reference);

    while (Child && NT_SUCCESS(Status) && !Disconnected)
    {
        PCD_IO_DESCRIPTOR Descriptor = &Message.Descriptor;

        ZeroMemory(&Message, sizeof(Message));
        Status = Ioctl(State.Server, State.Event, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message), &Iosb);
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
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, sizeof(Connection),
                                  &Connection, sizeof(Connection));
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_CREATE_OBJECT:
            {
                CD_CREATE_OBJECT_INFORMATION *Create = (PVOID)(Descriptor + 1);

                ok(Descriptor->Process == COOKIE_PROCESS, "CREATE_OBJECT carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                if (State.Objects < ARRAYSIZE(State.ObjectTypes))
                    State.ObjectTypes[State.Objects] = Create->ObjectType;
                State.Objects++;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, COOKIE_OBJECT + State.Objects, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;
            }

            case CONSOLE_IO_USER_DEFINED:
                Status = HandleApi(&State, Descriptor, (ULONG)Iosb.Information);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_RAW_READ:
                ok_long(ObjectType(&State, Descriptor->Object), 1);
                Status = Transfer(&State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, 0, "raw", 3);
                ok_ntstatus(Status, STATUS_SUCCESS);
                State.Seen |= SEEN_RAWREAD;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, 3, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_RAW_WRITE:
            {
                CHAR Raw[8] = { 0 };

                ok_long(ObjectType(&State, Descriptor->Object), 2);
                ok_long(Descriptor->InputSize, 3);
                Status = Transfer(&State, IOCTL_CONDRV_READ_INPUT, Descriptor, 0, Raw, min(Descriptor->InputSize, sizeof(Raw) - 1));
                ok_ntstatus(Status, STATUS_SUCCESS);
                ok(!strcmp(Raw, "abc"), "WriteFile sent \"%s\"\n", Raw);
                State.Seen |= SEEN_RAWWRITE;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, Descriptor->InputSize, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;
            }

            case CONSOLE_IO_DISCONNECT:
                ok(Descriptor->Process == COOKIE_PROCESS, "DISCONNECT carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                Disconnected = TRUE;
                break;

            default:
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, 0, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;
        }
    }

    ok(Connected, "The client never connected\n");
    ok(State.Objects != 0, "The client created no console objects\n");
    ok(State.Wrote, "WriteConsoleW never reached the server\n");
    ok(Disconnected, "The client never disconnected\n");
    ok((State.Seen & SEEN_ALL) == SEEN_ALL, "Messages never seen: 0x%04lx\n", ~State.Seen & SEEN_ALL);
    if (Child)
    {
        if (!Disconnected)
            TerminateProcess(Child, 0xdead);
        WaitForSingleObject(Child, INFINITE);
        GetExitCodeProcess(Child, &ExitCode);
        ok_long(ExitCode, 0);
        CloseHandle(Child);
    }
    CloseHandle(State.Event);
    CloseHandle(InputEvent);
    NtClose(State.Server);
}
