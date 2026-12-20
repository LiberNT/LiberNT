/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a console client served by a process that speaks the ConDrv server protocol
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <tlhelp32.h>

#define IOCTL_CONDRV_READ_IO                CTL_CODE(FILE_DEVICE_CONSOLE, 1, METHOD_OUT_DIRECT, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_COMPLETE_IO            CTL_CODE(FILE_DEVICE_CONSOLE, 2, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_READ_INPUT             CTL_CODE(FILE_DEVICE_CONSOLE, 3, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_WRITE_OUTPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 4, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SET_SERVER_INFORMATION CTL_CODE(FILE_DEVICE_CONSOLE, 7, METHOD_NEITHER, FILE_ANY_ACCESS)

#define CONSOLE_CONTROL_END_TASK 7
#define CONSOLE_CTRL_BREAK_FLAG  0x00000002

typedef struct _CONSOLE_END_TASK
{
    HANDLE ProcessId;
    HWND Window;
    ULONG ConsoleEventCode;
    ULONG ConsoleFlags;
} CONSOLE_END_TASK;

typedef NTSTATUS (WINAPI *PFN_CONSOLE_CONTROL)(ULONG, PVOID, DWORD);
static PFN_CONSOLE_CONTROL pConsoleControl;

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
#define API_FILLCONSOLEOUTPUT    0x02000000
#define API_SETSCREENBUFFERINFO  0x02000008
#define API_SCROLLSCREENBUFFER   0x0200000C
#define API_READOUTPUTSTRING     0x0200000F
#define API_WRITECONSOLEOUTPUT   0x02000011
#define API_WRITEOUTPUTSTRING    0x02000012
#define API_READCONSOLEOUTPUT    0x02000013
#define API_GETCONSOLEWINDOW     0x0300001F
#define API_SETACTIVESCREENBUFFER 0x02000002

#define CONSOLE_REAL_UNICODE 2
#define CONSOLE_ATTRIBUTE    3

#define FAKE_WINDOW ((ULONG_PTR)0x12340)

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
#define SEEN_FILLCHAR    0x00010000
#define SEEN_FILLATTR    0x00020000
#define SEEN_SCROLL      0x00040000
#define SEEN_SCROLLCLIP  0x00080000
#define SEEN_WRITECHARS  0x00100000
#define SEEN_WRITEATTRS  0x00200000
#define SEEN_READCHARS   0x00400000
#define SEEN_READATTRS   0x00800000
#define SEEN_WRITERECT   0x01000000
#define SEEN_READRECT    0x02000000
#define SEEN_WINDOW      0x04000000
#define SEEN_INFOEX      0x08000000
#define SEEN_NEWBUFFER   0x10000000
#define SEEN_ACTIVATENEW 0x20000000
#define SEEN_ACTIVATEOLD 0x40000000
#define SEEN_CLOSENEW    0x80000000
#define SEEN_ALL         0xffffffff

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

typedef struct _CONSOLE_SERVER_MSG
{
    ULONG IconId;
    ULONG HotKey;
    ULONG StartupFlags;
    USHORT FillAttribute;
    USHORT ShowWindow;
    COORD ScreenBufferSize;
    COORD WindowSize;
    COORD WindowOrigin;
    ULONG ProcessGroupId;
    BOOLEAN ConsoleApp;
    BOOLEAN WindowVisible;
    USHORT TitleLength;
    WCHAR Title[MAX_PATH + 1];
    USHORT ApplicationNameLength;
    WCHAR ApplicationName[128];
    USHORT CurrentDirectoryLength;
    WCHAR CurrentDirectory[MAX_PATH + 1];
} CONSOLE_SERVER_MSG;

C_ASSERT(sizeof(CONSOLE_SERVER_MSG) == 1340);

typedef struct _CONSOLE_FILLCONSOLEOUTPUT_MSG
{
    COORD WriteCoord;
    ULONG ElementType;
    USHORT Element;
    ULONG Length;
} CONSOLE_FILLCONSOLEOUTPUT_MSG;

typedef struct _CONSOLE_SCROLLSCREENBUFFER_MSG
{
    SMALL_RECT ScrollRectangle;
    SMALL_RECT ClipRectangle;
    BOOLEAN Clip;
    BOOLEAN Unicode;
    COORD DestinationOrigin;
    CHAR_INFO Fill;
} CONSOLE_SCROLLSCREENBUFFER_MSG;

typedef struct _CONSOLE_OUTPUTSTRING_MSG
{
    COORD Coord;
    ULONG StringType;
    ULONG NumRecords;
} CONSOLE_OUTPUTSTRING_MSG;

typedef struct _CONSOLE_CONSOLEOUTPUT_MSG
{
    SMALL_RECT CharRegion;
    BOOLEAN Unicode;
} CONSOLE_CONSOLEOUTPUT_MSG;

typedef struct _CONSOLE_GETCONSOLEWINDOW_MSG
{
    HWND Window;
} CONSOLE_GETCONSOLEWINDOW_MSG;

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
#define FIRST_SHARE_OBJECT 2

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

static BOOL
SameRect(const SMALL_RECT *Rect, SHORT Left, SHORT Top, SHORT Right, SHORT Bottom)
{
    return Rect->Left == Left && Rect->Top == Top && Rect->Right == Right && Rect->Bottom == Bottom;
}

static UINT
RunChildBufferSteps(HANDLE Output)
{
    HANDLE Buffer;

    Buffer = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE, NULL,
                                       CONSOLE_TEXTMODE_BUFFER, NULL);
    if (Buffer == INVALID_HANDLE_VALUE)
        return 60;
    if (!SetConsoleActiveScreenBuffer(Buffer))
        return 61;
    if (!SetConsoleActiveScreenBuffer(Output))
        return 62;
    if (!CloseHandle(Buffer))
        return 63;
    return 0;
}

static UINT
RunChildOutputSteps(HANDLE Output)
{
    static const COORD FillAt = { 1, 2 }, AttrAt = { 3, 4 }, Origin = { 0, 0 };
    static const COORD WriteAt = { 2, 3 }, WriteAttrAt = { 4, 5 }, ReadAt = { 1, 1 }, Grid = { 3, 2 };
    static const SMALL_RECT Scroll = { 1, 1, 10, 5 }, Clip = { 0, 0, 20, 20 };
    static const WORD Attributes[2] = { 0x21, 0x43 };
    CONSOLE_SCREEN_BUFFER_INFOEX InfoEx;
    CHAR_INFO Cells[6], Fill;
    SMALL_RECT Region;
    WCHAR Chars[8];
    WORD Attrs[4];
    DWORD Count = 0;
    UINT i;

    if (!FillConsoleOutputCharacterW(Output, L'z', 5, FillAt, &Count) || Count != 4)
        return 40;
    if (!FillConsoleOutputAttribute(Output, 0x17, 6, AttrAt, &Count) || Count != 6)
        return 41;
    Fill.Char.UnicodeChar = L'f';
    Fill.Attributes = 0x1f;
    if (!ScrollConsoleScreenBufferW(Output, &Scroll, NULL, Origin, &Fill))
        return 42;
    if (!ScrollConsoleScreenBufferW(Output, &Scroll, &Clip, Origin, &Fill))
        return 43;
    if (!WriteConsoleOutputCharacterW(Output, L"abc", 3, WriteAt, &Count) || Count != 3)
        return 44;
    if (!WriteConsoleOutputAttribute(Output, Attributes, 2, WriteAttrAt, &Count) || Count != 2)
        return 45;
    ZeroMemory(Chars, sizeof(Chars));
    if (!ReadConsoleOutputCharacterW(Output, Chars, 4, ReadAt, &Count) || Count != 4 || memcmp(Chars, L"wxyz", 4 * sizeof(WCHAR)))
        return 46;
    ZeroMemory(Attrs, sizeof(Attrs));
    if (!ReadConsoleOutputAttribute(Output, Attrs, 3, ReadAt, &Count) || Count != 3 ||
        Attrs[0] != 0x71 || Attrs[1] != 0x72 || Attrs[2] != 0x73)
        return 47;
    for (i = 0; i < ARRAYSIZE(Cells); i++)
    {
        Cells[i].Char.UnicodeChar = (WCHAR)(L'A' + i);
        Cells[i].Attributes = (WORD)(0x10 + i);
    }
    Region.Left = 5;
    Region.Top = 6;
    Region.Right = 7;
    Region.Bottom = 7;
    if (!WriteConsoleOutputW(Output, Cells, Grid, Origin, &Region) || !SameRect(&Region, 5, 6, 6, 7))
        return 48;
    ZeroMemory(Cells, sizeof(Cells));
    Region.Left = 1;
    Region.Top = 1;
    Region.Right = 3;
    Region.Bottom = 2;
    if (!ReadConsoleOutputW(Output, Cells, Grid, Origin, &Region) || !SameRect(&Region, 1, 1, 2, 2))
        return 49;
    if (Cells[0].Char.UnicodeChar != L'p' || Cells[1].Char.UnicodeChar != L'q' ||
        Cells[3].Char.UnicodeChar != L's' || Cells[4].Char.UnicodeChar != L't' ||
        Cells[0].Attributes != 0x51 || Cells[4].Attributes != 0x55)
        return 50;
    if (GetConsoleWindow() != (HWND)FAKE_WINDOW)
        return 51;
    ZeroMemory(&InfoEx, sizeof(InfoEx));
    InfoEx.cbSize = sizeof(InfoEx);
    if (!GetConsoleScreenBufferInfoEx(Output, &InfoEx))
        return 52;
    if (InfoEx.wPopupAttributes != 0xf5 || InfoEx.ColorTable[3] != 0x030303)
        return 53;
    InfoEx.wPopupAttributes = 0x3c;
    InfoEx.dwMaximumWindowSize.X = 60;
    InfoEx.dwMaximumWindowSize.Y = 40;
    InfoEx.srWindow.Left = 2;
    InfoEx.srWindow.Top = 3;
    InfoEx.srWindow.Right = 41;
    InfoEx.srWindow.Bottom = 22;
    InfoEx.wAttributes = 0x4e;
    if (!SetConsoleScreenBufferInfoEx(Output, &InfoEx))
        return 54;
    return RunChildBufferSteps(Output);
}

static HANDLE CtrlSeen;
static HANDLE CtrlGo;
static DWORD CtrlType = 0xffffffff;

static BOOL WINAPI
CtrlHandler(DWORD Type)
{
    WaitForSingleObject(CtrlGo, INFINITE);
    CtrlType = Type;
    SetEvent(CtrlSeen);
    return TRUE;
}

static const struct
{
    PCWSTR Name;
    DWORD ShareMode;
}
ShareOpens[] =
{
    { L"CONOUT$", 0 },
    { L"CONOUT$", FILE_SHARE_READ },
    { L"CONOUT$", FILE_SHARE_WRITE },
    { L"CONIN$", 0 },
    { L"CONIN$", FILE_SHARE_READ },
    { L"CONIN$", FILE_SHARE_WRITE },
};

static UINT
RunChildShareSteps(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    HANDLE Handle;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(ShareOpens); i++)
    {
        Handle = CreateFileW(ShareOpens[i].Name, GENERIC_READ | GENERIC_WRITE, ShareOpens[i].ShareMode, NULL, OPEN_EXISTING, 0, NULL);
        if (Handle == INVALID_HANDLE_VALUE)
            return 200 + i;
        CloseHandle(Handle);
    }
    RtlInitUnicodeString(&Name, L"\\Device\\ConDrv\\CurrentOut");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenFile(&Handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &ObjectAttributes, &IoStatus, 0, FILE_SYNCHRONOUS_IO_NONALERT)))
        return 206;
    CloseHandle(Handle);
    SetLastError(0xdeadbeef);
    Handle = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle != INVALID_HANDLE_VALUE)
        return 210;
    return GetLastError() == ERROR_SHARING_VIOLATION ? 0 : 1000 + GetLastError();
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
    HANDLE Input, Output, Go;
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
    Count = RunChildShareSteps();
    if (Count)
        return Count;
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
    StringCchPrintfW(Buffer, ARRAYSIZE(Buffer), L"Local\\ConsoleServerProtocolGo%lu", GetCurrentProcessId());
    Go = OpenEventW(SYNCHRONIZE, FALSE, Buffer);
    if (!Go || WaitForSingleObject(Go, INFINITE) != WAIT_OBJECT_0)
        return 41;
    CloseHandle(Go);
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
    CtrlSeen = CreateEventW(NULL, TRUE, FALSE, NULL);
    StringCchPrintfW(Buffer, ARRAYSIZE(Buffer), L"Local\\ConsoleServerProtocolCtrl%lu", GetCurrentProcessId());
    CtrlGo = OpenEventW(SYNCHRONIZE, FALSE, Buffer);
    if (!CtrlGo)
        return 42;
    if (!SetConsoleCtrlHandler(CtrlHandler, TRUE))
        return 37;
    if (!SetConsoleTitleW(L"ctrl-break"))
        return 38;
    if (WaitForSingleObject(CtrlSeen, INFINITE) != WAIT_OBJECT_0)
        return 39;
    if (CtrlType != CTRL_BREAK_EVENT)
        return 40;
    if (!SetConsoleTitleW(L"title-x"))
        return 32;
    if (GetConsoleTitleW(Buffer, ARRAYSIZE(Buffer)) != 9 || wcscmp(Buffer, L"srv-title"))
        return 33;
    if (!FlushConsoleInputBuffer(Input))
        return 34;
    return RunChildOutputSteps(Output);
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
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64], Directory[MAX_PATH];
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
    GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
    Startup.StartupInfo.lpTitle = (LPWSTR)L"srv-start-title";
    Startup.StartupInfo.dwFlags = STARTF_USEFILLATTRIBUTE | STARTF_USESHOWWINDOW | STARTF_USECOUNTCHARS |
                                  STARTF_USESIZE | STARTF_USEPOSITION;
    Startup.StartupInfo.dwFillAttribute = 0x1e;
    Startup.StartupInfo.wShowWindow = 7;
    Startup.StartupInfo.dwXCountChars = 90;
    Startup.StartupInfo.dwYCountChars = 250;
    Startup.StartupInfo.dwXSize = 640;
    Startup.StartupInfo.dwYSize = 480;
    Startup.StartupInfo.dwX = 11;
    Startup.StartupInfo.dwY = 22;
    Success = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, Directory,
                             &Startup.StartupInfo, &Process);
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
    ULONG ObjectTypes[32];
    ULONG Seen;
    BOOL Wrote;
    HANDLE Child;
    BOOL EndTaskSent;
    HANDLE Go;
    HANDLE CtrlGo;
    OVERLAPPED NextRead;
    BOOL NextReadPending;
    UCHAR NextMessage[1024];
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

static NTSTATUS
CompleteWithReadPending(PSERVER_STATE State, const CD_IO_DESCRIPTOR *Descriptor, ULONG Offset, PVOID Data, ULONG Size,
                        PVOID Api, ULONG ApiSize, ULONG_PTR Information)
{
    CD_IO_OPERATION Operation;
    CD_IO_COMPLETE Reply;
    DWORD Returned;
    BOOL Ok;

    ZeroMemory(&State->NextRead, sizeof(State->NextRead));
    State->NextRead.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetLastError(0xdeadbeef);
    Ok = DeviceIoControl(State->Server, IOCTL_CONDRV_READ_IO, NULL, 0, State->NextMessage, sizeof(State->NextMessage),
                         NULL, &State->NextRead);
    ok(!Ok && GetLastError() == ERROR_IO_PENDING, "READ_IO %d error %lu\n", Ok, GetLastError());
    if (Ok || GetLastError() != ERROR_IO_PENDING)
        return STATUS_UNSUCCESSFUL;
    State->NextReadPending = TRUE;
    ok_long(WaitForSingleObject(State->Server, 0), WAIT_TIMEOUT);

    ZeroMemory(&Operation, sizeof(Operation));
    Operation.Identifier = Descriptor->Identifier;
    Operation.Buffer.Data = Data;
    Operation.Buffer.Size = Size;
    Operation.Buffer.Offset = Offset;
    Ok = DeviceIoControl(State->Server, IOCTL_CONDRV_WRITE_OUTPUT, &Operation, sizeof(Operation), NULL, 0, &Returned, NULL);
    ok(Ok, "WRITE_OUTPUT failed %lu\n", GetLastError());
    ok_long(WaitForSingleObject(State->Server, 0), WAIT_TIMEOUT);

    ZeroMemory(&Reply, sizeof(Reply));
    Reply.Identifier = Descriptor->Identifier;
    Reply.IoStatus.Status = STATUS_SUCCESS;
    Reply.IoStatus.Information = Information;
    Reply.Write.Data = Api;
    Reply.Write.Size = ApiSize;
    Ok = DeviceIoControl(State->Server, IOCTL_CONDRV_COMPLETE_IO, &Reply, sizeof(Reply), NULL, 0, &Returned, NULL);
    ok(Ok, "COMPLETE_IO failed %lu\n", GetLastError());
    ok_long(WaitForSingleObject(State->Server, 0), WAIT_TIMEOUT);
    ok_long(WaitForSingleObject(State->NextRead.hEvent, 0), WAIT_TIMEOUT);
    SetEvent(State->Go);
    return STATUS_SUCCESS;
}

static ULONG
SnapshotThreads(DWORD ProcessId, DWORD *Ids, ULONG Max, const DWORD *Known, ULONG KnownCount)
{
    THREADENTRY32 Entry = { sizeof(Entry) };
    ULONG Count = 0, Index;
    HANDLE Snapshot;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    ok(Snapshot != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed %lu\n", GetLastError());
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    if (Thread32First(Snapshot, &Entry))
    {
        do
        {
            if (Entry.th32OwnerProcessID != ProcessId)
                continue;
            for (Index = 0; Index < KnownCount && Known[Index] != Entry.th32ThreadID; Index++);
            if (Index < KnownCount)
                continue;
            if (Count < Max)
                Ids[Count] = Entry.th32ThreadID;
            Count++;
        } while (Thread32Next(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Count;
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
    ULONG Payload = 0, Index;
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
            Message->NumBytes = sizeof(Line) - sizeof(WCHAR);
            State->Seen |= SEEN_READCONSOLE;
            return CompleteWithReadPending(State, Descriptor, ApiSize, (PVOID)Line, sizeof(Line) - sizeof(WCHAR), Api, ApiSize,
                                           Message->NumBytes);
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
            for (Index = 0; Index < ARRAYSIZE(Message->ColorTable); Index++)
                Message->ColorTable[Index] = Index * 0x010101;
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
            if (!wcscmp(Title, L"ctrl-break"))
            {
                CONSOLE_END_TASK EndTask = { UlongToHandle(GetProcessId(State->Child)), NULL, CTRL_BREAK_EVENT,
                                             CONSOLE_CTRL_BREAK_FLAG };
                NTSTATUS EndStatus;

                DWORD Before[64];
                ULONG BeforeCount, Threads;

                BeforeCount = SnapshotThreads(GetProcessId(State->Child), Before, ARRAYSIZE(Before), NULL, 0);
                ok(BeforeCount <= ARRAYSIZE(Before), "The client has %lu threads\n", BeforeCount);
                EndStatus = pConsoleControl(CONSOLE_CONTROL_END_TASK, &EndTask, sizeof(EndTask));
                ok_ntstatus(EndStatus, STATUS_SUCCESS);
                Threads = SnapshotThreads(GetProcessId(State->Child), NULL, 0, Before, min(BeforeCount, ARRAYSIZE(Before)));
                ok_long(Threads, 1);
                SetEvent(State->CtrlGo);
                if (EndStatus != STATUS_SUCCESS || Threads != 1)
                    TerminateProcess(State->Child, 0xdead);
                State->EndTaskSent = TRUE;
                break;
            }
            ok(!wcscmp(Title, L"title-x"), "SetConsoleTitleW sent \"%ls\"\n", Title);
            State->Seen |= SEEN_SETTITLE;
            break;
        }

        case API_FILLCONSOLEOUTPUT:
        {
            CONSOLE_FILLCONSOLEOUTPUT_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            if (Message->ElementType == CONSOLE_ATTRIBUTE)
            {
                ok(Message->WriteCoord.X == 3 && Message->WriteCoord.Y == 4, "FillConsoleOutputAttribute at %d, %d\n",
                   Message->WriteCoord.X, Message->WriteCoord.Y);
                ok_long(Message->Element, 0x17);
                ok_long(Message->Length, 6);
                State->Seen |= SEEN_FILLATTR;
            }
            else
            {
                ok_long(Message->ElementType, CONSOLE_REAL_UNICODE);
                ok(Message->WriteCoord.X == 1 && Message->WriteCoord.Y == 2, "FillConsoleOutputCharacterW at %d, %d\n",
                   Message->WriteCoord.X, Message->WriteCoord.Y);
                ok_long(Message->Element, L'z');
                ok_long(Message->Length, 5);
                Message->Length = 4;
                State->Seen |= SEEN_FILLCHAR;
            }
            break;
        }

        case API_SCROLLSCREENBUFFER:
        {
            CONSOLE_SCROLLSCREENBUFFER_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            ok(Message->Unicode, "ScrollConsoleScreenBufferW was sent as ANSI\n");
            ok(Message->ScrollRectangle.Left == 1 && Message->ScrollRectangle.Top == 1 &&
               Message->ScrollRectangle.Right == 10 && Message->ScrollRectangle.Bottom == 5,
               "ScrollConsoleScreenBufferW scrolled %d,%d-%d,%d\n", Message->ScrollRectangle.Left,
               Message->ScrollRectangle.Top, Message->ScrollRectangle.Right, Message->ScrollRectangle.Bottom);
            ok(Message->DestinationOrigin.X == 0 && Message->DestinationOrigin.Y == 0, "ScrollConsoleScreenBufferW to %d, %d\n",
               Message->DestinationOrigin.X, Message->DestinationOrigin.Y);
            ok(Message->Fill.Char.UnicodeChar == L'f' && Message->Fill.Attributes == 0x1f,
               "ScrollConsoleScreenBufferW filled with %#x %#x\n", Message->Fill.Char.UnicodeChar, Message->Fill.Attributes);
            if (Message->Clip)
            {
                ok(Message->ClipRectangle.Left == 0 && Message->ClipRectangle.Top == 0 &&
                   Message->ClipRectangle.Right == 20 && Message->ClipRectangle.Bottom == 20,
                   "ScrollConsoleScreenBufferW clipped to %d,%d-%d,%d\n", Message->ClipRectangle.Left,
                   Message->ClipRectangle.Top, Message->ClipRectangle.Right, Message->ClipRectangle.Bottom);
                State->Seen |= SEEN_SCROLLCLIP;
            }
            else
            {
                State->Seen |= SEEN_SCROLL;
            }
            break;
        }

        case API_WRITEOUTPUTSTRING:
        {
            CONSOLE_OUTPUTSTRING_MSG *Message = (PVOID)Api;
            WCHAR Data[8] = { 0 };

            ok_long(Type, 2);
            Status = Transfer(State, IOCTL_CONDRV_READ_INPUT, Descriptor, sizeof(*Header) + ApiSize, Data,
                              min(Payload, sizeof(Data) - sizeof(WCHAR)));
            ok_ntstatus(Status, STATUS_SUCCESS);
            if (Message->StringType == CONSOLE_ATTRIBUTE)
            {
                ok(Message->Coord.X == 4 && Message->Coord.Y == 5, "WriteConsoleOutputAttribute at %d, %d\n",
                   Message->Coord.X, Message->Coord.Y);
                ok_long(Payload, 2 * sizeof(WORD));
                ok(Data[0] == 0x21 && Data[1] == 0x43, "WriteConsoleOutputAttribute sent %#x %#x\n", Data[0], Data[1]);
                Message->NumRecords = 2;
                State->Seen |= SEEN_WRITEATTRS;
            }
            else
            {
                ok_long(Message->StringType, CONSOLE_REAL_UNICODE);
                ok(Message->Coord.X == 2 && Message->Coord.Y == 3, "WriteConsoleOutputCharacterW at %d, %d\n",
                   Message->Coord.X, Message->Coord.Y);
                ok_long(Payload, 3 * sizeof(WCHAR));
                ok(!wcscmp(Data, L"abc"), "WriteConsoleOutputCharacterW sent \"%ls\"\n", Data);
                Message->NumRecords = 3;
                State->Seen |= SEEN_WRITECHARS;
            }
            break;
        }

        case API_READOUTPUTSTRING:
        {
            CONSOLE_OUTPUTSTRING_MSG *Message = (PVOID)Api;
            static const WCHAR Chars[] = L"wxyz";
            static const WORD Attrs[] = { 0x71, 0x72, 0x73 };

            ok_long(Type, 2);
            ok(Message->Coord.X == 1 && Message->Coord.Y == 1, "ReadConsoleOutputString at %d, %d\n",
               Message->Coord.X, Message->Coord.Y);
            if (Message->StringType == CONSOLE_ATTRIBUTE)
            {
                ok(Descriptor->OutputSize >= ApiSize + sizeof(Attrs), "ReadConsoleOutputAttribute has %lu output bytes\n",
                   Descriptor->OutputSize);
                Status = Transfer(State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, ApiSize, (PVOID)Attrs, sizeof(Attrs));
                ok_ntstatus(Status, STATUS_SUCCESS);
                Message->NumRecords = ARRAYSIZE(Attrs);
                Information = sizeof(Attrs);
                State->Seen |= SEEN_READATTRS;
            }
            else
            {
                ok_long(Message->StringType, CONSOLE_REAL_UNICODE);
                ok(Descriptor->OutputSize >= ApiSize + 4 * sizeof(WCHAR), "ReadConsoleOutputCharacterW has %lu output bytes\n",
                   Descriptor->OutputSize);
                Status = Transfer(State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, ApiSize, (PVOID)Chars, 4 * sizeof(WCHAR));
                ok_ntstatus(Status, STATUS_SUCCESS);
                Message->NumRecords = 4;
                Information = 4 * sizeof(WCHAR);
                State->Seen |= SEEN_READCHARS;
            }
            break;
        }

        case API_WRITECONSOLEOUTPUT:
        {
            CONSOLE_CONSOLEOUTPUT_MSG *Message = (PVOID)Api;
            CHAR_INFO Cells[6];

            ok_long(Type, 2);
            ok(Message->Unicode, "WriteConsoleOutputW was sent as ANSI\n");
            ok(Message->CharRegion.Left == 5 && Message->CharRegion.Top == 6 && Message->CharRegion.Right == 7 &&
               Message->CharRegion.Bottom == 7, "WriteConsoleOutputW sent %d,%d-%d,%d\n", Message->CharRegion.Left,
               Message->CharRegion.Top, Message->CharRegion.Right, Message->CharRegion.Bottom);
            ok_long(Payload, sizeof(Cells));
            ZeroMemory(Cells, sizeof(Cells));
            Status = Transfer(State, IOCTL_CONDRV_READ_INPUT, Descriptor, sizeof(*Header) + ApiSize, Cells,
                              min(Payload, sizeof(Cells)));
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(Cells[0].Char.UnicodeChar == L'A' && Cells[5].Char.UnicodeChar == L'F' && Cells[5].Attributes == 0x15,
               "WriteConsoleOutputW sent %#x %#x %#x\n", Cells[0].Char.UnicodeChar, Cells[5].Char.UnicodeChar,
               Cells[5].Attributes);
            Message->CharRegion.Right = 6;
            State->Seen |= SEEN_WRITERECT;
            break;
        }

        case API_READCONSOLEOUTPUT:
        {
            CONSOLE_CONSOLEOUTPUT_MSG *Message = (PVOID)Api;
            CHAR_INFO Cells[6];

            ok_long(Type, 2);
            ok(Message->Unicode, "ReadConsoleOutputW was sent as ANSI\n");
            ok(Message->CharRegion.Left == 1 && Message->CharRegion.Top == 1 && Message->CharRegion.Right == 3 &&
               Message->CharRegion.Bottom == 2, "ReadConsoleOutputW asked for %d,%d-%d,%d\n", Message->CharRegion.Left,
               Message->CharRegion.Top, Message->CharRegion.Right, Message->CharRegion.Bottom);
            ok(Descriptor->OutputSize >= ApiSize + sizeof(Cells), "ReadConsoleOutputW has %lu output bytes\n",
               Descriptor->OutputSize);
            for (Index = 0; Index < ARRAYSIZE(Cells); Index++)
            {
                Cells[Index].Char.UnicodeChar = (WCHAR)(L'p' + Index);
                Cells[Index].Attributes = (WORD)(0x51 + Index);
            }
            Status = Transfer(State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, ApiSize, Cells, sizeof(Cells));
            ok_ntstatus(Status, STATUS_SUCCESS);
            Message->CharRegion.Right = 2;
            Information = sizeof(Cells);
            State->Seen |= SEEN_READRECT;
            break;
        }

        case API_SETACTIVESCREENBUFFER:
            ok_long(ApiSize, 0);
            if (Type == 3)
            {
                ok(!(State->Seen & SEEN_ACTIVATEOLD), "The new buffer was activated after the old one\n");
                State->Seen |= SEEN_ACTIVATENEW;
            }
            else
            {
                ok_long(Type, 2);
                ok(State->Seen & SEEN_ACTIVATENEW, "The old buffer was activated before the new one\n");
                State->Seen |= SEEN_ACTIVATEOLD;
            }
            break;

        case API_GETCONSOLEWINDOW:
            ok_long(ApiSize, sizeof(CONSOLE_GETCONSOLEWINDOW_MSG));
            ((CONSOLE_GETCONSOLEWINDOW_MSG *)Api)->Window = (HWND)FAKE_WINDOW;
            State->Seen |= SEEN_WINDOW;
            break;

        case API_SETSCREENBUFFERINFO:
        {
            CONSOLE_SCREENBUFFERINFO_MSG *Message = (PVOID)Api;

            ok_long(Type, 2);
            ok_long(ApiSize, sizeof(*Message));
            ok(Message->Size.X == 80 && Message->Size.Y == 300, "SetConsoleScreenBufferInfoEx sized %d x %d\n",
               Message->Size.X, Message->Size.Y);
            ok(Message->CursorPosition.X == 5 && Message->CursorPosition.Y == 6, "SetConsoleScreenBufferInfoEx cursor %d, %d\n",
               Message->CursorPosition.X, Message->CursorPosition.Y);
            ok(Message->ScrollPosition.X == 0 && Message->ScrollPosition.Y == 0, "SetConsoleScreenBufferInfoEx window at %d, %d\n",
               Message->ScrollPosition.X, Message->ScrollPosition.Y);
            ok(Message->CurrentWindowSize.X == 39 && Message->CurrentWindowSize.Y == 19,
               "SetConsoleScreenBufferInfoEx window size %d x %d\n", Message->CurrentWindowSize.X, Message->CurrentWindowSize.Y);
            ok(Message->MaximumWindowSize.X == 60 && Message->MaximumWindowSize.Y == 40,
               "SetConsoleScreenBufferInfoEx maximum %d x %d\n", Message->MaximumWindowSize.X, Message->MaximumWindowSize.Y);
            ok_long(Message->Attributes, 0x4e);
            ok_long(Message->PopupAttributes, 0x3c);
            ok_long(Message->ColorTable[3], 0x030303);
            ok_long(Message->ColorTable[15], 0x0f0f0f);
            State->Seen |= SEEN_INFOEX;
            break;
        }

        default:
            break;
    }
    return Complete(State->Server, State->Event, &Descriptor->Identifier, STATUS_SUCCESS, Information, Api, ApiSize);
}

static VOID
TestServerHandleSignal(VOID)
{
    CD_IO_SERVER_INFORMATION Information;
    OVERLAPPED Read = { 0 };
    UCHAR Message[sizeof(CD_IO_DESCRIPTOR) + 64];
    HANDLE Server, InputEvent;
    DWORD Returned;
    BOOL Ok;

    Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (!Server)
        return;
    InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Information.InputAvailableEvent = InputEvent;
    Ok = DeviceIoControl(Server, IOCTL_CONDRV_SET_SERVER_INFORMATION, &Information, sizeof(Information), NULL, 0,
                         &Returned, NULL);
    ok(Ok, "SET_SERVER_INFORMATION failed %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Server, 0), WAIT_OBJECT_0);

    SetLastError(0xdeadbeef);
    Ok = DeviceIoControl(Server, IOCTL_CONDRV_READ_IO, NULL, 0, Message, sizeof(Message), NULL, &Read);
    ok(!Ok && GetLastError() == ERROR_IO_PENDING, "READ_IO %d error %lu\n", Ok, GetLastError());
    ok_long(WaitForSingleObject(Server, 0), WAIT_TIMEOUT);

    ok(CancelIoEx(Server, &Read), "CancelIoEx failed %lu\n", GetLastError());
    ok(!GetOverlappedResult(Server, &Read, &Returned, FALSE) && GetLastError() == ERROR_OPERATION_ABORTED,
       "the cancelled READ_IO ended with %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Server, 0), WAIT_OBJECT_0);

    CloseHandle(Server);
    CloseHandle(InputEvent);
}

static VOID
RunServer(HANDLE Server)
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

    pConsoleControl = (PFN_CONSOLE_CONTROL)GetProcAddress(LoadLibraryW(L"user32.dll"), "ConsoleControl");
    ZeroMemory(&State, sizeof(State));
    State.Server = Server;
    InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    State.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Information.InputAvailableEvent = InputEvent;
    Status = Ioctl(State.Server, State.Event, IOCTL_CONDRV_SET_SERVER_INFORMATION, &Information, sizeof(Information), NULL, 0, &Iosb);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Reference = OpenConDrv(L"\\Reference", State.Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);
    Child = Reference ? StartChild(Reference) : NULL;
    State.Child = Child;
    if (Reference)
        NtClose(Reference);
    if (Child)
    {
        WCHAR Name[64];

        StringCchPrintfW(Name, ARRAYSIZE(Name), L"Local\\ConsoleServerProtocolGo%lu", GetProcessId(Child));
        State.Go = CreateEventW(NULL, TRUE, FALSE, Name);
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"Local\\ConsoleServerProtocolCtrl%lu", GetProcessId(Child));
        State.CtrlGo = CreateEventW(NULL, TRUE, FALSE, Name);
    }

    while (Child && NT_SUCCESS(Status) && !Disconnected)
    {
        PCD_IO_DESCRIPTOR Descriptor = &Message.Descriptor;

        ZeroMemory(&Message, sizeof(Message));
        if (State.NextReadPending)
        {
            DWORD Returned = 0;

            State.NextReadPending = FALSE;
            Status = GetOverlappedResult(State.Server, &State.NextRead, &Returned, TRUE) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
            CloseHandle(State.NextRead.hEvent);
            RtlCopyMemory(&Message, State.NextMessage, min(Returned, sizeof(Message)));
            Iosb.Information = Returned;
        }
        else
        {
            Status = Ioctl(State.Server, State.Event, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message), &Iosb);
        }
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
                {
                    CONSOLE_SERVER_MSG Connect;
                    WCHAR Directory[MAX_PATH + 1];

                    ok_long(Descriptor->InputSize, sizeof(Connect));
                    ok_long(Descriptor->OutputSize, sizeof(Connection));
                    ZeroMemory(&Connect, sizeof(Connect));
                    Status = Transfer(&State, IOCTL_CONDRV_READ_INPUT, Descriptor, 0, &Connect,
                                      min(Descriptor->InputSize, sizeof(Connect)));
                    ok_ntstatus(Status, STATUS_SUCCESS);
                    ok_long(Connect.IconId, 0);
                    ok_long(Connect.HotKey, 0);
                    ok_long(Connect.StartupFlags, STARTF_USEFILLATTRIBUTE | STARTF_USESHOWWINDOW | STARTF_USECOUNTCHARS |
                                                  STARTF_USESIZE | STARTF_USEPOSITION);
                    ok_long(Connect.FillAttribute, 0x1e);
                    ok_long(Connect.ShowWindow, 7);
                    ok(Connect.ScreenBufferSize.X == 90 && Connect.ScreenBufferSize.Y == 250, "CONNECT buffer size %d x %d\n",
                       Connect.ScreenBufferSize.X, Connect.ScreenBufferSize.Y);
                    ok(Connect.WindowSize.X == 640 && Connect.WindowSize.Y == 480, "CONNECT window size %d x %d\n",
                       Connect.WindowSize.X, Connect.WindowSize.Y);
                    ok(Connect.WindowOrigin.X == 11 && Connect.WindowOrigin.Y == 22, "CONNECT window origin %d, %d\n",
                       Connect.WindowOrigin.X, Connect.WindowOrigin.Y);
                    ok_long(Connect.ProcessGroupId, NtCurrentPeb()->ProcessParameters->ProcessGroupId);
                    ok_long(Connect.ConsoleApp, TRUE);
                    ok_long(Connect.WindowVisible, TRUE);
                    ok(!wcscmp(Connect.Title, L"srv-start-title"), "CONNECT title \"%ls\"\n", Connect.Title);
                    ok_long(Connect.TitleLength, wcslen(Connect.Title) * sizeof(WCHAR));
                    ok(!_wcsicmp(Connect.ApplicationName, L"k32.exe") || !_wcsicmp(Connect.ApplicationName, L"kernel32_apitest.exe"),
                       "CONNECT application \"%ls\"\n", Connect.ApplicationName);
                    ok_long(Connect.ApplicationNameLength, wcslen(Connect.ApplicationName) * sizeof(WCHAR));
                    GetSystemDirectoryW(Directory, MAX_PATH);
                    StringCchCatW(Directory, ARRAYSIZE(Directory), L"\\");
                    ok(!_wcsicmp(Connect.CurrentDirectory, Directory), "CONNECT directory \"%ls\"\n", Connect.CurrentDirectory);
                    ok_long(Connect.CurrentDirectoryLength, wcslen(Connect.CurrentDirectory) * sizeof(WCHAR));
                }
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
                NTSTATUS Result = STATUS_SUCCESS;

                ok(Descriptor->Process == COOKIE_PROCESS, "CREATE_OBJECT carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                ok(Create->DesiredAccess == (GENERIC_READ | GENERIC_WRITE), "CREATE_OBJECT type %lu carries access 0x%08lx\n",
                   Create->ObjectType, Create->DesiredAccess);
                if (Create->ObjectType == 3)
                    State.Seen |= SEEN_NEWBUFFER;
                if (State.Objects < ARRAYSIZE(State.ObjectTypes))
                    State.ObjectTypes[State.Objects] = Create->ObjectType;
                ok(Create->ShareMode == (Create->ObjectType == 3 ? FILE_SHARE_WRITE : FILE_SHARE_READ | FILE_SHARE_WRITE),
                   "CREATE_OBJECT %lu type %lu carries share mode 0x%lx\n", State.Objects, Create->ObjectType, Create->ShareMode);
                if (State.Objects == FIRST_SHARE_OBJECT + ARRAYSIZE(ShareOpens) + 1)
                    Result = (NTSTATUS)0xC0070020;
                State.Objects++;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, Result, COOKIE_OBJECT + State.Objects, NULL, 0);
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

            case CONSOLE_IO_CLOSE_OBJECT:
                if (ObjectType(&State, Descriptor->Object) == 3)
                {
                    ok(State.Seen & SEEN_ACTIVATEOLD, "The new buffer was closed before the old one was activated\n");
                    State.Seen |= SEEN_CLOSENEW;
                }
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, 0, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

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
    ok(State.EndTaskSent, "The client never asked for its control event\n");
    ok(Disconnected, "The client never disconnected\n");
    ok((State.Seen & SEEN_ALL) == SEEN_ALL, "Messages never seen: 0x%08lx\n", ~State.Seen & SEEN_ALL);
    if (Child)
    {
        if (!Disconnected)
            TerminateProcess(Child, 0xdead);
        WaitForSingleObject(Child, INFINITE);
        GetExitCodeProcess(Child, &ExitCode);
        ok_long(ExitCode, 0);
        CloseHandle(Child);
    }
    if (State.Go)
        CloseHandle(State.Go);
    if (State.CtrlGo)
        CloseHandle(State.CtrlGo);
    CloseHandle(State.Event);
    CloseHandle(InputEvent);
    NtClose(State.Server);
}

static VOID
TestServedByAnotherProcess(VOID)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    DWORD ExitCode = 0xffffffff;
    HANDLE Server;
    BOOL Success;

    Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (!Server)
        return;
    ok(SetHandleInformation(Server, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT), "SetHandleInformation failed %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleServerProtocol server %Iu", Path, (ULONG_PTR)Server);
    Success = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Success, "CreateProcess failed %lu\n", GetLastError());
    NtClose(Server);
    if (!Success)
        return;
    CloseHandle(Process.hThread);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok_long(ExitCode, 0);
    CloseHandle(Process.hProcess);
}

static UINT
RunStdChild(HANDLE Input, HANDLE Output)
{
    CHAR Raw[8] = { 0 };
    DWORD Count = 0;

    if (GetStdHandle(STD_INPUT_HANDLE) != Input)
        return 2;
    if (GetStdHandle(STD_OUTPUT_HANDLE) != Output)
        return 3;
    if (!WriteFile(Output, "std", 3, &Count, NULL) || Count != 3)
        return 4;
    if (!ReadFile(Input, Raw, sizeof(Raw), &Count, NULL) || Count != 3 || memcmp(Raw, "inp", 3))
        return 5;
    return 0;
}

static NTSTATUS
WaitIo(HANDLE Server, HANDLE Event, HANDLE Child, PVOID Out, ULONG OutSize, PIO_STATUS_BLOCK Iosb)
{
    HANDLE Objects[2] = { Event, Child };
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(Server, Event, NULL, NULL, Iosb, IOCTL_CONDRV_READ_IO, NULL, 0, Out, OutSize);
    if (Status != STATUS_PENDING)
        return Status;
    if (WaitForMultipleObjects(2, Objects, FALSE, INFINITE) == WAIT_OBJECT_0)
        return Iosb->Status;
    CancelIoEx(Server, NULL);
    WaitForSingleObject(Event, INFINITE);
    return STATUS_PROCESS_IS_TERMINATING;
}

static VOID
TestStandaloneHost(VOID)
{
    union
    {
        CD_IO_DESCRIPTOR Descriptor;
        UCHAR Bytes[1024];
    } Message;
    CD_IO_SERVER_INFORMATION Information;
    CD_CONNECTION_INFORMATION Connection;
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    SERVER_STATE State;
    IO_STATUS_BLOCK Iosb;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 96];
    HANDLE Reference, Hold = NULL, InputEvent, Std[2] = { NULL, NULL }, Bogus = NULL;
    BOOL Connected = FALSE, Disconnected = FALSE, Wrote = FALSE, Read = FALSE, Success;
    DWORD ExitCode = 0xffffffff;
    SIZE_T Size = 0;
    NTSTATUS Status;

    ZeroMemory(&State, sizeof(State));
    State.Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (!State.Server)
        return;
    State.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Reference = OpenConDrv(L"\\Reference", State.Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);
    InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Information.InputAvailableEvent = InputEvent;
    Status = Ioctl(State.Server, State.Event, IOCTL_CONDRV_SET_SERVER_INFORMATION, &Information, sizeof(Information), NULL, 0, &Iosb);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Std[0] = OpenConDrv(L"\\Input", State.Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);
    Std[1] = OpenConDrv(L"\\Output", State.Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);
    RtlInitUnicodeString(&Name, L"\\Bogus");
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, State.Server, NULL);
    Status = NtOpenFile(&Bogus, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Iosb,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_ntstatus(Status, STATUS_NOT_FOUND);
    if (NT_SUCCESS(Status))
        NtClose(Bogus);
    InitializeProcThreadAttributeList(NULL, 2, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 2, 0, &Size), "InitializeProcThreadAttributeList failed: %lu\n", GetLastError());
    Success = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, ProcThreadAttributeValue(10, FALSE, TRUE, FALSE),
                                        &Reference, sizeof(Reference), NULL, NULL);
    ok(Success, "UpdateProcThreadAttribute(console reference) failed: %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, Std, sizeof(Std), NULL, NULL),
       "UpdateProcThreadAttribute(handle list) failed: %lu\n", GetLastError());
    if (!Reference || !Std[0] || !Std[1])
        Success = FALSE;
    else
    {
        SetHandleInformation(Std[0], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        SetHandleInformation(Std[1], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    }
    Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    Startup.StartupInfo.hStdInput = Std[0];
    Startup.StartupInfo.hStdOutput = Std[1];
    Startup.StartupInfo.hStdError = Std[1];
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleServerProtocol stdchild %Iu %Iu", Path,
                     (ULONG_PTR)Std[0], (ULONG_PTR)Std[1]);
    if (Success)
    {
        Success = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                                 &Startup.StartupInfo, &Process);
        ok(Success, "CreateProcessW failed: %lu\n", GetLastError());
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    if (Reference)
    {
        ok(DuplicateHandle(GetCurrentProcess(), Reference, GetCurrentProcess(), &Hold, 0, FALSE, DUPLICATE_SAME_ACCESS),
           "DuplicateHandle failed: %lu\n", GetLastError());
        NtClose(Reference);
    }
    Reference = NULL;
    if (!Success)
        goto Cleanup;
    CloseHandle(Process.hThread);

    while (!Disconnected)
    {
        PCD_IO_DESCRIPTOR Descriptor = &Message.Descriptor;
        CHAR Raw[8] = { 0 };

        ZeroMemory(&Message, sizeof(Message));
        Status = WaitIo(State.Server, State.Event, Process.hProcess, &Message, sizeof(Message), &Iosb);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;

        switch (Descriptor->Function)
        {
            case CONSOLE_IO_CONNECT:
                ok(!Connected, "The client connected twice\n");
                Connected = TRUE;
                Connection.Process = COOKIE_PROCESS;
                Connection.Input = COOKIE_INPUT;
                Connection.Output = COOKIE_OUTPUT;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, sizeof(Connection),
                                  &Connection, sizeof(Connection));
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_RAW_WRITE:
                ok(Descriptor->Process == COOKIE_PROCESS, "RAW_WRITE carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                ok(Descriptor->Object == COOKIE_OUTPUT, "RAW_WRITE carries object %I64u\n", (ULONGLONG)Descriptor->Object);
                ok_long(Descriptor->InputSize, 3);
                Status = Transfer(&State, IOCTL_CONDRV_READ_INPUT, Descriptor, 0, Raw, min(Descriptor->InputSize, sizeof(Raw) - 1));
                ok_ntstatus(Status, STATUS_SUCCESS);
                ok(!strcmp(Raw, "std"), "RAW_WRITE sent \"%s\"\n", Raw);
                Wrote = TRUE;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, Descriptor->InputSize, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_RAW_READ:
                ok(Descriptor->Process == COOKIE_PROCESS, "RAW_READ carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                ok(Descriptor->Object == COOKIE_INPUT, "RAW_READ carries object %I64u\n", (ULONGLONG)Descriptor->Object);
                Status = Transfer(&State, IOCTL_CONDRV_WRITE_OUTPUT, Descriptor, 0, "inp", 3);
                ok_ntstatus(Status, STATUS_SUCCESS);
                Read = TRUE;
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_SUCCESS, 3, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;

            case CONSOLE_IO_DISCONNECT:
                ok(Descriptor->Process == COOKIE_PROCESS, "DISCONNECT carries process %I64u\n", (ULONGLONG)Descriptor->Process);
                Disconnected = TRUE;
                break;

            default:
                ok(Descriptor->Function == CONSOLE_IO_USER_DEFINED, "Unexpected function %lu\n", Descriptor->Function);
                Status = Complete(State.Server, State.Event, &Descriptor->Identifier, STATUS_NOT_IMPLEMENTED, 0, NULL, 0);
                ok_ntstatus(Status, STATUS_SUCCESS);
                break;
        }
    }

    ok(Connected, "The client never connected\n");
    ok(Wrote, "The client never wrote to its standard output\n");
    ok(Read, "The client never read its standard input\n");
    ok(Disconnected, "The client never disconnected\n");
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok_long(ExitCode, 0);
    CloseHandle(Process.hProcess);

    Status = NtDeviceIoControlFile(State.Server, State.Event, NULL, NULL, &Iosb, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message));
    ok_ntstatus(Status, STATUS_PENDING);
    if (Hold)
        NtClose(Hold);
    Hold = NULL;
    if (Status == STATUS_PENDING)
    {
        DWORD Wait = WaitForSingleObject(State.Event, 0);

        ok_long(Wait, WAIT_OBJECT_0);
        if (Wait == WAIT_OBJECT_0)
        {
            ok_ntstatus(Iosb.Status, STATUS_PIPE_DISCONNECTED);
        }
        else
        {
            CancelIoEx(State.Server, NULL);
            WaitForSingleObject(State.Event, INFINITE);
        }
    }
    Status = NtDeviceIoControlFile(State.Server, State.Event, NULL, NULL, &Iosb, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message));
    ok_ntstatus(Status, STATUS_PIPE_DISCONNECTED);
    if (Status == STATUS_PENDING)
    {
        CancelIoEx(State.Server, NULL);
        WaitForSingleObject(State.Event, INFINITE);
    }

Cleanup:
    if (Reference)
        NtClose(Reference);
    if (Hold)
        NtClose(Hold);
    if (Std[0])
        NtClose(Std[0]);
    if (Std[1])
        NtClose(Std[1]);
    CloseHandle(InputEvent);
    CloseHandle(State.Event);
    NtClose(State.Server);
}

static VOID
TestConnectBeforeServerInformation(VOID)
{
    union
    {
        CD_IO_DESCRIPTOR Descriptor;
        UCHAR Bytes[1024];
    } Message;
    CD_IO_SERVER_INFORMATION Information;
    CD_CONNECTION_INFORMATION Connection;
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    HANDLE Server, Reference, Event, InputEvent, Early;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Iosb;
    BOOL Disconnected = FALSE;
    DWORD ExitCode = 0xffffffff;
    SIZE_T Size = 0;
    NTSTATUS Status;

    Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (!Server)
        return;
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    InputEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Reference = OpenConDrv(L"\\Reference", Server, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT);

    RtlInitUnicodeString(&Name, L"\\Input");
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, Server, NULL);
    Status = NtOpenFile(&Early, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Iosb,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_ntstatus(Status, STATUS_INVALID_DEVICE_STATE);
    if (NT_SUCCESS(Status))
        NtClose(Early);

    Status = NtDeviceIoControlFile(Server, Event, NULL, NULL, &Iosb, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message));
    ok_ntstatus(Status, STATUS_PENDING);
    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size), "InitializeProcThreadAttributeList failed: %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, ProcThreadAttributeValue(10, FALSE, TRUE, FALSE),
                                 &Reference, sizeof(Reference), NULL, NULL),
       "UpdateProcThreadAttribute(console reference) failed: %lu\n", GetLastError());
    if (Status != STATUS_PENDING || !Reference)
    {
        if (Status == STATUS_PENDING)
        {
            CancelIoEx(Server, NULL);
            WaitForSingleObject(Event, INFINITE);
        }
        goto Cleanup;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" ConsoleServerProtocol connectchild", Path);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                        &Startup.StartupInfo, &Process))
    {
        ok(FALSE, "CreateProcess failed: %lu\n", GetLastError());
        CancelIoEx(Server, NULL);
        WaitForSingleObject(Event, INFINITE);
        goto Cleanup;
    }
    CloseHandle(Process.hThread);

    {
        HANDLE Objects[2] = { Event, Process.hProcess };

        if (WaitForMultipleObjects(2, Objects, FALSE, INFINITE) != WAIT_OBJECT_0)
        {
            ok(FALSE, "The child exited without connecting\n");
            CancelIoEx(Server, NULL);
            WaitForSingleObject(Event, INFINITE);
            CloseHandle(Process.hProcess);
            goto Cleanup;
        }
    }
    ok_ntstatus(Iosb.Status, STATUS_SUCCESS);
    ok_long(Message.Descriptor.Function, CONSOLE_IO_CONNECT);
    ok(Message.Descriptor.Process == GetProcessId(Process.hProcess), "CONNECT is from process %I64u, the child is %lu\n",
       (ULONGLONG)Message.Descriptor.Process, GetProcessId(Process.hProcess));

    Information.InputAvailableEvent = InputEvent;
    Status = Ioctl(Server, Event, IOCTL_CONDRV_SET_SERVER_INFORMATION, &Information, sizeof(Information), NULL, 0, &Iosb);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Connection.Process = COOKIE_PROCESS;
    Connection.Input = COOKIE_INPUT;
    Connection.Output = COOKIE_OUTPUT;
    Status = Complete(Server, Event, &Message.Descriptor.Identifier, STATUS_SUCCESS, sizeof(Connection),
                      &Connection, sizeof(Connection));
    ok_ntstatus(Status, STATUS_SUCCESS);

    while (!Disconnected)
    {
        Status = NtDeviceIoControlFile(Server, Event, NULL, NULL, &Iosb, IOCTL_CONDRV_READ_IO, NULL, 0, &Message, sizeof(Message));
        if (Status == STATUS_PENDING)
        {
            WaitForSingleObject(Event, INFINITE);
            Status = Iosb.Status;
        }
        if (!NT_SUCCESS(Status))
        {
            ok(FALSE, "READ_IO failed: 0x%lx\n", Status);
            break;
        }
        if (Message.Descriptor.Function == CONSOLE_IO_DISCONNECT)
        {
            ok(Message.Descriptor.Process == COOKIE_PROCESS, "DISCONNECT carries process %I64u\n",
               (ULONGLONG)Message.Descriptor.Process);
            Disconnected = TRUE;
            break;
        }
        ok_long(Message.Descriptor.Function, CONSOLE_IO_USER_DEFINED);
        Status = Complete(Server, Event, &Message.Descriptor.Identifier, STATUS_NOT_IMPLEMENTED, 0, NULL, 0);
        ok_ntstatus(Status, STATUS_SUCCESS);
    }
    ok(Disconnected, "The client never disconnected\n");
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok_long(ExitCode, 0);
    CloseHandle(Process.hProcess);

Cleanup:
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    if (Reference)
        NtClose(Reference);
    CloseHandle(InputEvent);
    CloseHandle(Event);
    NtClose(Server);
}

START_TEST(ConsoleServerProtocol)
{
    HANDLE Server;
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);

    if (Count >= 3 && !strcmp(Arguments[2], "child"))
    {
        ExitProcess(RunChildSteps());
        return;
    }
    if (Count >= 3 && !strcmp(Arguments[2], "connectchild"))
        ExitProcess(0);
    if (Count >= 5 && !strcmp(Arguments[2], "stdchild"))
    {
        ExitProcess(RunStdChild((HANDLE)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 10),
                                (HANDLE)(ULONG_PTR)_strtoui64(Arguments[4], NULL, 10)));
        return;
    }
    if (Count >= 4 && !strcmp(Arguments[2], "server"))
    {
        RunServer((HANDLE)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 10));
        return;
    }

    TestServerHandleSignal();

    Server = OpenConDrv(L"\\Device\\ConDrv\\Server", NULL, GENERIC_ALL, 0);
    if (Server)
        RunServer(Server);
    TestServedByAnotherProcess();
    TestStandaloneHost();
    TestConnectBeforeServerInformation();
}
