/*
 * PROJECT:     LiberNT Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Console device objects, process attachment and console host queue
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <pseh/pseh2.h>
#include <drivers/condrv/condrvhost.h>

#define NDEBUG
#include <debug.h>

#define CD_TAG 'vDdC'

#define IOCTL_CONDRV_GET_MODE              CTL_CODE(FILE_DEVICE_CONSOLE,  0, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_SET_MODE              CTL_CODE(FILE_DEVICE_CONSOLE,  1, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_READ_CONSOLE          CTL_CODE(FILE_DEVICE_CONSOLE, 10, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_READ_FILE             CTL_CODE(FILE_DEVICE_CONSOLE, 11, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_READ_INPUT            CTL_CODE(FILE_DEVICE_CONSOLE, 12, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_WRITE_INPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 13, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_PEEK                  CTL_CODE(FILE_DEVICE_CONSOLE, 14, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_GET_INPUT_INFO        CTL_CODE(FILE_DEVICE_CONSOLE, 15, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_SET_INPUT_INFO        CTL_CODE(FILE_DEVICE_CONSOLE, 16, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_GET_TITLE             CTL_CODE(FILE_DEVICE_CONSOLE, 17, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_SET_TITLE             CTL_CODE(FILE_DEVICE_CONSOLE, 18, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_CTRL_EVENT            CTL_CODE(FILE_DEVICE_CONSOLE, 19, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_FLUSH                 CTL_CODE(FILE_DEVICE_CONSOLE, 21, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_GET_WINDOW            CTL_CODE(FILE_DEVICE_CONSOLE, 22, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_GET_PROCESS_LIST      CTL_CODE(FILE_DEVICE_CONSOLE, 23, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_READ_CONSOLE_CONTROL  CTL_CODE(FILE_DEVICE_CONSOLE, 24, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_GET_INPUT_COUNT       CTL_CODE(FILE_DEVICE_CONSOLE, 25, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_WRITE_CONSOLE         CTL_CODE(FILE_DEVICE_CONSOLE, 30, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_WRITE_FILE            CTL_CODE(FILE_DEVICE_CONSOLE, 31, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_READ_OUTPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 32, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_WRITE_OUTPUT          CTL_CODE(FILE_DEVICE_CONSOLE, 33, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_GET_OUTPUT_INFO       CTL_CODE(FILE_DEVICE_CONSOLE, 34, METHOD_BUFFERED, FILE_READ_ACCESS)
#define IOCTL_CONDRV_SET_OUTPUT_INFO       CTL_CODE(FILE_DEVICE_CONSOLE, 35, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_ACTIVATE              CTL_CODE(FILE_DEVICE_CONSOLE, 36, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_FILL_OUTPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 37, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_SCROLL                CTL_CODE(FILE_DEVICE_CONSOLE, 38, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_CONDRV_BIND_PID              CTL_CODE(FILE_DEVICE_CONSOLE, 51, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SETUP_INPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 60, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_INIT_OUTPUT           CTL_CODE(FILE_DEVICE_CONSOLE, 90, METHOD_BUFFERED, 0)
#define IOCTL_CONDRV_CLOSE_OUTPUT          CTL_CODE(FILE_DEVICE_CONSOLE, 91, METHOD_BUFFERED, 0)
#define IOCTL_CONDRV_PROCESS_ATTACHED      CTL_CODE(FILE_DEVICE_CONSOLE, 92, METHOD_BUFFERED, 0)

#define CD_ATTACH_PARENT_PROCESS ((ULONG)-1)
#define CD_WRITE_BEHIND_LIMIT    (1024 * 1024)
#define CD_CTRL_C_EVENT        0
#define CD_CTRL_BREAK_EVENT    1
#define CD_CTRL_SHUTDOWN_EVENT 6

#define IOCTL_CONDRV_SERVER_READ_IO         CTL_CODE(FILE_DEVICE_CONSOLE, 1, METHOD_OUT_DIRECT, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SERVER_COMPLETE_IO     CTL_CODE(FILE_DEVICE_CONSOLE, 2, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SERVER_READ_INPUT      CTL_CODE(FILE_DEVICE_CONSOLE, 3, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SERVER_WRITE_OUTPUT    CTL_CODE(FILE_DEVICE_CONSOLE, 4, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_CONDRV_SERVER_SET_INFORMATION CTL_CODE(FILE_DEVICE_CONSOLE, 7, METHOD_NEITHER, FILE_ANY_ACCESS)

#define CD_IO_CONNECT       1
#define CD_IO_DISCONNECT    2
#define CD_IO_CREATE_OBJECT 3
#define CD_IO_CLOSE_OBJECT  4
#define CD_IO_RAW_WRITE     5
#define CD_IO_RAW_READ      6
#define CD_IO_USER_DEFINED  7

#define CD_IO_OBJECT_CURRENT_INPUT  1
#define CD_IO_OBJECT_CURRENT_OUTPUT 2
#define CD_IO_OBJECT_NEW_OUTPUT     3

#define CD_API_GET_CP                     0x01000000
#define CD_API_GET_MODE                   0x01000001
#define CD_API_SET_MODE                   0x01000002
#define CD_API_GET_NUMBER_OF_INPUT_EVENTS 0x01000003
#define CD_API_GET_CONSOLE_INPUT          0x01000004
#define CD_API_READ_CONSOLE               0x01000005
#define CD_API_WRITE_CONSOLE              0x01000006
#define CD_API_FILL_CONSOLE_OUTPUT        0x02000000
#define CD_API_SET_ACTIVE_SCREEN_BUFFER   0x02000002
#define CD_API_FLUSH_INPUT_BUFFER         0x02000003
#define CD_API_SET_CP                     0x02000004
#define CD_API_GET_CURSOR_INFO            0x02000005
#define CD_API_SET_CURSOR_INFO            0x02000006
#define CD_API_GET_SCREEN_BUFFER_INFO     0x02000007
#define CD_API_SET_SCREEN_BUFFER_INFO     0x02000008
#define CD_API_SET_SCREEN_BUFFER_SIZE     0x02000009
#define CD_API_SET_CURSOR_POSITION        0x0200000A
#define CD_API_SCROLL_SCREEN_BUFFER       0x0200000C
#define CD_API_SET_TEXT_ATTRIBUTE         0x0200000D
#define CD_API_SET_WINDOW_INFO            0x0200000E
#define CD_API_READ_OUTPUT_STRING         0x0200000F
#define CD_API_WRITE_CONSOLE_INPUT        0x02000010
#define CD_API_WRITE_CONSOLE_OUTPUT       0x02000011
#define CD_API_WRITE_OUTPUT_STRING        0x02000012
#define CD_API_READ_CONSOLE_OUTPUT        0x02000013
#define CD_API_GET_TITLE                  0x02000014
#define CD_API_SET_TITLE                  0x02000015
#define CD_API_GET_CONSOLE_WINDOW         0x0300001F

#define CD_STRING_REAL_UNICODE 2
#define CD_STRING_ATTRIBUTE    3

#define CD_WINE_MODE_TEXT     0
#define CD_WINE_MODE_ATTR     1
#define CD_WINE_MODE_TEXTATTR 2
#define CD_CHAR_INFO_SIZE     4

#define CD_READ_NOREMOVE 0x0001
#define CD_READ_NOWAIT   0x0002

#define CD_WINE_SET_INPUT_CP              0x0001
#define CD_WINE_SET_OUTPUT_CP             0x0002
#define CD_WINE_SET_OUTPUT_CURSOR_GEOM    0x0001
#define CD_WINE_SET_OUTPUT_CURSOR_POS     0x0002
#define CD_WINE_SET_OUTPUT_SIZE           0x0004
#define CD_WINE_SET_OUTPUT_ATTR           0x0008
#define CD_WINE_SET_OUTPUT_DISPLAY_WINDOW 0x0010
#define CD_WINE_SET_OUTPUT_MAX_SIZE       0x0020
#define CD_WINE_SET_OUTPUT_POPUP_ATTR     0x0040
#define CD_WINE_SET_OUTPUT_SUPPORTED      0x007f
#define CD_WINE_SET_OUTPUT_WHOLE          (CD_WINE_SET_OUTPUT_MAX_SIZE | CD_WINE_SET_OUTPUT_POPUP_ATTR)

#define CD_INPUT_RECORD_SIZE 20
#define CD_IO_TRANSFER_LIMIT (MAXUSHORT * 0x100)
#define CD_IO_MSG_MAX        128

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
} CD_IO_BUFFER_DESCRIPTOR, *PCD_IO_BUFFER_DESCRIPTOR;

typedef struct _CD_IO_COMPLETE
{
    LUID Identifier;
    IO_STATUS_BLOCK IoStatus;
    CD_IO_BUFFER_DESCRIPTOR Write;
} CD_IO_COMPLETE, *PCD_IO_COMPLETE;

typedef struct _CD_IO_OPERATION
{
    LUID Identifier;
    CD_IO_BUFFER_DESCRIPTOR Buffer;
} CD_IO_OPERATION, *PCD_IO_OPERATION;

typedef struct _CD_IO_SERVER_INFORMATION
{
    HANDLE InputAvailableEvent;
} CD_IO_SERVER_INFORMATION, *PCD_IO_SERVER_INFORMATION;

typedef struct _CD_CONNECTION_INFORMATION
{
    ULONG_PTR Process;
    ULONG_PTR Input;
    ULONG_PTR Output;
} CD_CONNECTION_INFORMATION, *PCD_CONNECTION_INFORMATION;

typedef struct _CD_CREATE_OBJECT_INFORMATION
{
    ULONG ObjectType;
    ULONG ShareMode;
    ACCESS_MASK DesiredAccess;
} CD_CREATE_OBJECT_INFORMATION, *PCD_CREATE_OBJECT_INFORMATION;

typedef struct _CD_MSG_HEADER
{
    ULONG ApiNumber;
    ULONG ApiDescriptorSize;
} CD_MSG_HEADER, *PCD_MSG_HEADER;

typedef struct _CD_COORD
{
    SHORT X;
    SHORT Y;
} CD_COORD, *PCD_COORD;

typedef struct _CD_SMALL_RECT
{
    SHORT Left;
    SHORT Top;
    SHORT Right;
    SHORT Bottom;
} CD_SMALL_RECT, *PCD_SMALL_RECT;

typedef struct _CD_WRITECONSOLE_MSG
{
    ULONG NumBytes;
    BOOLEAN Unicode;
} CD_WRITECONSOLE_MSG, *PCD_WRITECONSOLE_MSG;

typedef struct _CD_CP_MSG
{
    ULONG CodePage;
    BOOLEAN Output;
} CD_CP_MSG, *PCD_CP_MSG;

typedef struct _CD_MODE_MSG
{
    ULONG Mode;
} CD_MODE_MSG, *PCD_MODE_MSG;

typedef struct _CD_GETCONSOLEINPUT_MSG
{
    ULONG NumRecords;
    USHORT Flags;
    BOOLEAN Unicode;
} CD_GETCONSOLEINPUT_MSG, *PCD_GETCONSOLEINPUT_MSG;

typedef struct _CD_READCONSOLE_MSG
{
    BOOLEAN Unicode;
    BOOLEAN ProcessControlZ;
    USHORT ExeNameLength;
    ULONG InitialNumBytes;
    ULONG CtrlWakeupMask;
    ULONG ControlKeyState;
    ULONG NumBytes;
} CD_READCONSOLE_MSG, *PCD_READCONSOLE_MSG;

typedef struct _CD_CURSORINFO_MSG
{
    ULONG CursorSize;
    BOOLEAN Visible;
} CD_CURSORINFO_MSG, *PCD_CURSORINFO_MSG;

typedef struct _CD_SCREENBUFFERINFO_MSG
{
    CD_COORD Size;
    CD_COORD CursorPosition;
    CD_COORD ScrollPosition;
    USHORT Attributes;
    CD_COORD CurrentWindowSize;
    CD_COORD MaximumWindowSize;
    USHORT PopupAttributes;
    BOOLEAN FullscreenSupported;
    ULONG ColorTable[16];
} CD_SCREENBUFFERINFO_MSG, *PCD_SCREENBUFFERINFO_MSG;

typedef struct _CD_SETWINDOWINFO_MSG
{
    BOOLEAN Absolute;
    CD_SMALL_RECT Window;
} CD_SETWINDOWINFO_MSG, *PCD_SETWINDOWINFO_MSG;

typedef struct _CD_WRITECONSOLEINPUT_MSG
{
    ULONG NumRecords;
    BOOLEAN Unicode;
    BOOLEAN Append;
} CD_WRITECONSOLEINPUT_MSG, *PCD_WRITECONSOLEINPUT_MSG;

typedef struct _CD_GETTITLE_MSG
{
    ULONG TitleLength;
    BOOLEAN Unicode;
    BOOLEAN Original;
} CD_GETTITLE_MSG, *PCD_GETTITLE_MSG;

typedef struct _CD_SETTITLE_MSG
{
    BOOLEAN Unicode;
} CD_SETTITLE_MSG, *PCD_SETTITLE_MSG;

typedef struct _CD_CHAR_INFO
{
    WCHAR Char;
    USHORT Attributes;
} CD_CHAR_INFO, *PCD_CHAR_INFO;

typedef struct _CD_FILLCONSOLEOUTPUT_MSG
{
    CD_COORD WriteCoord;
    ULONG ElementType;
    USHORT Element;
    ULONG Length;
} CD_FILLCONSOLEOUTPUT_MSG, *PCD_FILLCONSOLEOUTPUT_MSG;

typedef struct _CD_SCROLLSCREENBUFFER_MSG
{
    CD_SMALL_RECT ScrollRectangle;
    CD_SMALL_RECT ClipRectangle;
    BOOLEAN Clip;
    BOOLEAN Unicode;
    CD_COORD DestinationOrigin;
    CD_CHAR_INFO Fill;
} CD_SCROLLSCREENBUFFER_MSG, *PCD_SCROLLSCREENBUFFER_MSG;

typedef struct _CD_OUTPUTSTRING_MSG
{
    CD_COORD Coord;
    ULONG StringType;
    ULONG NumRecords;
} CD_OUTPUTSTRING_MSG, *PCD_OUTPUTSTRING_MSG;

typedef struct _CD_CONSOLEOUTPUT_MSG
{
    CD_SMALL_RECT CharRegion;
    BOOLEAN Unicode;
} CD_CONSOLEOUTPUT_MSG, *PCD_CONSOLEOUTPUT_MSG;

typedef struct _CD_GETCONSOLEWINDOW_MSG
{
    PVOID Window;
} CD_GETCONSOLEWINDOW_MSG, *PCD_GETCONSOLEWINDOW_MSG;

C_ASSERT(sizeof(CD_CHAR_INFO) == CD_CHAR_INFO_SIZE);

C_ASSERT(sizeof(CD_MSG_HEADER) + sizeof(CD_SCREENBUFFERINFO_MSG) <= CD_IO_MSG_MAX);

typedef struct _CD_WINE_INPUT_INFO
{
    ULONG InputCp;
    ULONG OutputCp;
} CD_WINE_INPUT_INFO, *PCD_WINE_INPUT_INFO;

typedef struct _CD_WINE_INPUT_INFO_PARAMS
{
    ULONG Mask;
    CD_WINE_INPUT_INFO Info;
} CD_WINE_INPUT_INFO_PARAMS, *PCD_WINE_INPUT_INFO_PARAMS;

typedef struct _CD_WINE_OUTPUT_INFO
{
    SHORT CursorSize;
    SHORT CursorVisible;
    SHORT CursorX;
    SHORT CursorY;
    SHORT Width;
    SHORT Height;
    SHORT Attr;
    SHORT PopupAttr;
    SHORT WinLeft;
    SHORT WinTop;
    SHORT WinRight;
    SHORT WinBottom;
    SHORT MaxWidth;
    SHORT MaxHeight;
    SHORT FontWidth;
    SHORT FontHeight;
    SHORT FontWeight;
    SHORT FontPitchFamily;
    ULONG ColorMap[16];
} CD_WINE_OUTPUT_INFO, *PCD_WINE_OUTPUT_INFO;

typedef struct _CD_WINE_OUTPUT_INFO_PARAMS
{
    ULONG Mask;
    CD_WINE_OUTPUT_INFO Info;
} CD_WINE_OUTPUT_INFO_PARAMS, *PCD_WINE_OUTPUT_INFO_PARAMS;

typedef struct _CD_WINE_TITLE_PARAMS
{
    ULONG TitleLength;
    WCHAR Buffer[1];
} CD_WINE_TITLE_PARAMS, *PCD_WINE_TITLE_PARAMS;

typedef struct _CD_WINE_OUTPUT_PARAMS
{
    ULONG X;
    ULONG Y;
    ULONG Mode;
    ULONG Width;
} CD_WINE_OUTPUT_PARAMS, *PCD_WINE_OUTPUT_PARAMS;

typedef struct _CD_WINE_FILL_OUTPUT_PARAMS
{
    LONG X;
    LONG Y;
    LONG Mode;
    LONG Count;
    LONG Wrap;
    WCHAR Char;
    USHORT Attr;
} CD_WINE_FILL_OUTPUT_PARAMS, *PCD_WINE_FILL_OUTPUT_PARAMS;

typedef struct _CD_WINE_SCROLL_PARAMS
{
    CD_SMALL_RECT Scroll;
    CD_COORD Origin;
    CD_SMALL_RECT Clip;
    CD_CHAR_INFO Fill;
} CD_WINE_SCROLL_PARAMS, *PCD_WINE_SCROLL_PARAMS;

typedef struct _CD_WIN_STATE
{
    ULONG Step;
    ULONG Function;
    ULONG MsgSize;
    ULONG ApiSize;
    ULONG InOffset;
    ULONG InSize;
    ULONG OutPayload;
    ULONG Room;
    ULONG ReplySize;
    PUCHAR Out;
    PUCHAR Reply;
    CD_SMALL_RECT Region;
    CD_SCREENBUFFERINFO_MSG Saved;
    UCHAR Msg[CD_IO_MSG_MAX];
} CD_WIN_STATE, *PCD_WIN_STATE;

NTSYSAPI
NTSTATUS
NTAPI
RtlCreateUserThread(
    _In_ HANDLE ProcessHandle,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOLEAN CreateSuspended,
    _In_ ULONG StackZeroBits,
    _In_ SIZE_T StackReserve,
    _In_ SIZE_T StackCommit,
    _In_ PVOID StartAddress,
    _In_opt_ PVOID Parameter,
    _Out_opt_ PHANDLE ThreadHandle,
    _Out_opt_ PCLIENT_ID ClientId);

NTKERNELAPI
HANDLE
NTAPI
PsGetProcessInheritedFromUniqueProcessId(
    _In_ PEPROCESS Process);

typedef enum _CD_FILE_TYPE
{
    CdFileServer = 1,
    CdFileConsole,
    CdFileScreen,
    CdFileInput,
    CdFileOutput,
    CdFileConnection
} CD_FILE_TYPE;

typedef struct _CD_CONSOLE CD_CONSOLE, *PCD_CONSOLE;
typedef struct _CD_SERVER CD_SERVER, *PCD_SERVER;
typedef struct _CD_SCREEN CD_SCREEN, *PCD_SCREEN;

struct _CD_CONSOLE
{
    KSPIN_LOCK Lock;
    LONG RefCount;
    PCD_SERVER Server;
    PCD_SCREEN Active;
    ULONG LastId;
    BOOLEAN Signaled;
    BOOLEAN Connected;
    LIST_ENTRY Screens;
    LIST_ENTRY Files;
};

struct _CD_SCREEN
{
    LONG RefCount;
    ULONG Id;
    PCD_CONSOLE Console;
    LIST_ENTRY Entry;
};

struct _CD_SERVER
{
    PCD_CONSOLE Console;
    PFILE_OBJECT FileObject;
    PEPROCESS Process;
    LIST_ENTRY Queue;
    LIST_ENTRY ReadQueue;
    BOOLEAN Busy;
    ULONG PendingBytes;
    ULONG LastInputId;
    LONG ScratchBusy;
    ULONG ScratchSize;
    PUCHAR Scratch;
    HANDLE DeliveredProcessId;
    BOOLEAN Windows;
    BOOLEAN Legacy;
    BOOLEAN ConsoleRef;
    BOOLEAN Disconnected;
    LONG PumpQueued;
    ULONGLONG NextId;
    PKEVENT InputAvailable;
    PIO_WORKITEM WorkItem;
    LIST_ENTRY ReadIoIrps;
    LIST_ENTRY Pending;
    LIST_ENTRY Titles;
};

typedef struct _CD_INPUT CD_INPUT, *PCD_INPUT;

typedef struct _CD_FILE
{
    CD_FILE_TYPE Type;
    PFILE_OBJECT FileObject;
    PCD_SERVER Server;
    PCD_CONSOLE Console;
    PCD_SCREEN Screen;
    PCD_CONSOLE Mirror;
    LIST_ENTRY MirrorEntry;
    LONG NoEventIrps;
    BOOLEAN Opening;
    KEVENT WaitEvent;
    ULONG_PTR Cookie;
    ULONG_PTR ProcessCookie;
    PCONDRV_CONNECT_MESSAGE ConnectMessage;
    PCD_INPUT Input;
} CD_FILE, *PCD_FILE;

typedef struct _CD_REQUEST
{
    LIST_ENTRY Entry;
    ULONG Code;
    ULONG Output;
    PCD_INPUT Input;
    PIRP Irp;
    PVOID InData;
    ULONG InSize;
    ULONG OutSize;
    BOOLEAN Delivered;
    BOOLEAN Fast;
    BOOLEAN Abandoned;
    BOOLEAN Async;
    NTSTATUS Status;
    ULONG_PTR Information;
    PVOID OutBuffer;
    HANDLE ProcessId;
    KEVENT Done;
    ULONGLONG Identifier;
    ULONG_PTR WinProcess;
    ULONG_PTR WinObject;
    PCD_WIN_STATE Win;
    PFILE_OBJECT Connection;
} CD_REQUEST, *PCD_REQUEST;

struct _CD_INPUT
{
    CD_REQUEST Close;
    SIZE_T References;
    ULONG Id;
};

C_ASSERT(FIELD_OFFSET(CD_INPUT, Close) == 0);
C_ASSERT(sizeof(CONDRV_NEXT_REQUEST_REPLY) == 4 * sizeof(ULONG));

typedef struct _CD_PROCESS
{
    LIST_ENTRY Entry;
    LIST_ENTRY HashEntry;
    PEPROCESS Process;
    PCD_CONSOLE Console;
    PFILE_OBJECT Connection;
    ULONGLONG CtrlRoutine;
    ULONG GroupId;
    ULONG_PTR Cookie;
    ULONG_PTR InputCookie;
    ULONG_PTR OutputCookie;
} CD_PROCESS, *PCD_PROCESS;

typedef struct _CD_PROCESS_REF
{
    PEPROCESS Process;
    ULONGLONG Routine;
} CD_PROCESS_REF, *PCD_PROCESS_REF;

typedef struct _CD_CTRL_EVENT
{
    LONG Event;
    ULONG GroupId;
} CD_CTRL_EVENT, *PCD_CTRL_EVENT;

typedef struct _CD_DEFERRED
{
    LIST_ENTRY Irps;
    LIST_ENTRY Processes;
} CD_DEFERRED, *PCD_DEFERRED;

typedef struct _CD_DEFERRED_PROCESS
{
    LIST_ENTRY Entry;
    PEPROCESS Process;
} CD_DEFERRED_PROCESS, *PCD_DEFERRED_PROCESS;

#define CD_PROCESS_BUCKETS 64

static EX_SPIN_LOCK CdLock;
static LIST_ENTRY CdProcessList;
static LIST_ENTRY CdProcessHash[CD_PROCESS_BUCKETS];

static const UNICODE_STRING CdNameServer = RTL_CONSTANT_STRING(L"\\Server");
static const UNICODE_STRING CdNameConnection = RTL_CONSTANT_STRING(L"\\Connection");
static const UNICODE_STRING CdNameInput = RTL_CONSTANT_STRING(L"\\Input");
static const UNICODE_STRING CdNameOutput = RTL_CONSTANT_STRING(L"\\Output");
static const UNICODE_STRING CdNameCurrentIn = RTL_CONSTANT_STRING(L"\\CurrentIn");
static const UNICODE_STRING CdNameCurrentOut = RTL_CONSTANT_STRING(L"\\CurrentOut");
static const UNICODE_STRING CdNameScreenBuffer = RTL_CONSTANT_STRING(L"\\ScreenBuffer");
static const UNICODE_STRING CdNameConsole = RTL_CONSTANT_STRING(L"\\Console");
static const UNICODE_STRING CdNameRoot = RTL_CONSTANT_STRING(L"\\");
static const UNICODE_STRING CdNameReference = RTL_CONSTANT_STRING(L"\\Reference");
static const UNICODE_STRING CdNameRelReference = RTL_CONSTANT_STRING(L"Reference");
static const UNICODE_STRING CdNameRelConnection = RTL_CONSTANT_STRING(L"Connection");

static
VOID
CdInitDeferred(
    _Out_ PCD_DEFERRED Deferred)
{
    InitializeListHead(&Deferred->Irps);
    InitializeListHead(&Deferred->Processes);
}

static
PLIST_ENTRY
CdProcessBucket(
    _In_ PEPROCESS Process)
{
    ULONG_PTR Key = (ULONG_PTR)Process >> 6;

    return &CdProcessHash[(Key ^ (Key >> 6) ^ (Key >> 12)) & (CD_PROCESS_BUCKETS - 1)];
}

static
PCD_PROCESS
CdFindProcess(
    _In_ PEPROCESS Process)
{
    PLIST_ENTRY Bucket = CdProcessBucket(Process);
    PLIST_ENTRY Entry;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PCD_PROCESS Attached = CONTAINING_RECORD(Entry, CD_PROCESS, HashEntry);
        if (Attached->Process == Process)
            return Attached;
    }
    return NULL;
}

static
PCD_CONSOLE
CdCurrentConsole(VOID)
{
    PCD_PROCESS Attached = CdFindProcess(PsGetCurrentProcess());
    return Attached ? Attached->Console : NULL;
}

static
VOID
CdSyncFileEvent(
    _In_ PCD_FILE File)
{
    if (File->FileObject->Flags & FO_INDIRECT_WAIT_OBJECT)
    {
        if (File->Mirror && File->Mirror->Signaled)
            KeSetEvent(&File->WaitEvent, IO_NO_INCREMENT, FALSE);
        else
            KeClearEvent(&File->WaitEvent);
        return;
    }
    if (File->NoEventIrps)
        return;
    if (File->Opening)
    {
        if (!(File->FileObject->Flags & FO_HANDLE_CREATED))
        {
            if (File->Mirror && File->Mirror->Signaled)
            {
                File->FileObject->Event.Header.Type = NotificationEvent;
                KeSetEvent(&File->FileObject->Event, IO_NO_INCREMENT, FALSE);
            }
            else
            {
                File->FileObject->Event.Header.Type = SynchronizationEvent;
            }
            return;
        }
        File->Opening = FALSE;
    }
    if (File->FileObject->Event.Header.Type == SynchronizationEvent &&
        File->FileObject->Event.Header.SignalState)
    {
        /* A synchronous caller has not consumed its completion yet: leave it signaled while input remains. */
        if (File->Mirror && File->Mirror->Signaled)
            File->FileObject->Event.Header.Type = NotificationEvent;
        return;
    }
    File->FileObject->Event.Header.Type = NotificationEvent;
    if (File->Mirror && File->Mirror->Signaled)
        KeSetEvent(&File->FileObject->Event, IO_NO_INCREMENT, FALSE);
    else
        KeClearEvent(&File->FileObject->Event);
}

static
VOID
CdUpdateFileEvent(
    _In_ PCD_FILE File)
{
    if (File->FileObject->Busy && !(File->FileObject->Flags & FO_INDIRECT_WAIT_OBJECT))
        return;
    CdSyncFileEvent(File);
}

static
VOID
CdDereferenceScreen(
    _In_ PCD_SCREEN Screen);

static
VOID
CdUpdateFileEventShared(
    _In_ PCD_FILE File,
    _In_ BOOLEAN Sync);

static
VOID
CdReleaseInput(
    _In_opt_ PCD_SERVER Server,
    _In_ PCD_INPUT Input);

static
VOID
CdSetMirror(
    _In_ PCD_FILE File,
    _In_opt_ PCD_CONSOLE Console)
{
    if (File->Mirror == Console)
        return;
    if (File->Input)
    {
        ASSERT(File->Mirror);
        ASSERT(File->Type == CdFileConsole || File->Type == CdFileInput);
        CdReleaseInput(File->Mirror->Server, File->Input);
        File->Input = NULL;
    }
    if (File->Mirror)
        RemoveEntryList(&File->MirrorEntry);
    File->Mirror = Console;
    if (Console)
        InsertTailList(&Console->Files, &File->MirrorEntry);
    else
        InitializeListHead(&File->MirrorEntry);
    if (File->Type == CdFileOutput)
    {
        PCD_SCREEN Old = File->Screen;

        File->Screen = Console ? Console->Active : NULL;
        if (File->Screen)
            File->Screen->RefCount++;
        if (Old)
            CdDereferenceScreen(Old);
    }
}

static
VOID
CdSignalConsole(
    _In_ PCD_CONSOLE Console,
    _In_ BOOLEAN Signaled)
{
    PLIST_ENTRY Entry;

    Console->Signaled = Signaled;
    for (Entry = Console->Files.Flink; Entry != &Console->Files; Entry = Entry->Flink)
        CdUpdateFileEvent(CONTAINING_RECORD(Entry, CD_FILE, MirrorEntry));
}

static IO_WORKITEM_ROUTINE CdWinPump;

static
VOID
CdUpdateServerEvent(
    _In_ PCD_SERVER Server)
{
    if (!Server->FileObject)
        return;
    if (Server->Windows)
        ASSERT(!(Server->FileObject->Flags & FO_SKIP_SET_EVENT));
    else if (!Server->Console || !IsListEmpty(&Server->Queue))
        KeSetEvent(&Server->FileObject->Event, IO_NO_INCREMENT, FALSE);
    else
        KeClearEvent(&Server->FileObject->Event);
    if (Server->Windows && !IsListEmpty(&Server->Queue) && !IsListEmpty(&Server->ReadIoIrps) &&
        !InterlockedExchange(&Server->PumpQueued, 1))
    {
        ASSERT(Server->WorkItem);
        ObReferenceObject(Server->FileObject);
        IoQueueWorkItem(Server->WorkItem, CdWinPump, DelayedWorkQueue, Server);
    }
}

static
BOOLEAN
CdWinSupported(
    _In_ ULONG Code)
{
    switch (Code)
    {
        case CD_IO_CONNECT:
        case CD_IO_DISCONNECT:
        case CD_IO_CREATE_OBJECT:
        case CD_IO_CLOSE_OBJECT:
        case IOCTL_CONDRV_GET_MODE:
        case IOCTL_CONDRV_SET_MODE:
        case IOCTL_CONDRV_GET_INPUT_INFO:
        case IOCTL_CONDRV_SET_INPUT_INFO:
        case IOCTL_CONDRV_GET_INPUT_COUNT:
        case IOCTL_CONDRV_READ_INPUT:
        case IOCTL_CONDRV_PEEK:
        case IOCTL_CONDRV_WRITE_INPUT:
        case IOCTL_CONDRV_FLUSH:
        case IOCTL_CONDRV_READ_FILE:
        case IOCTL_CONDRV_WRITE_FILE:
        case IOCTL_CONDRV_READ_CONSOLE:
        case IOCTL_CONDRV_READ_CONSOLE_CONTROL:
        case IOCTL_CONDRV_WRITE_CONSOLE:
        case IOCTL_CONDRV_GET_TITLE:
        case IOCTL_CONDRV_SET_TITLE:
        case IOCTL_CONDRV_GET_OUTPUT_INFO:
        case IOCTL_CONDRV_SET_OUTPUT_INFO:
        case IOCTL_CONDRV_FILL_OUTPUT:
        case IOCTL_CONDRV_SCROLL:
        case IOCTL_CONDRV_READ_OUTPUT:
        case IOCTL_CONDRV_WRITE_OUTPUT:
        case IOCTL_CONDRV_GET_WINDOW:
        case IOCTL_CONDRV_ACTIVATE:
            return TRUE;
        default:
            /* TODO: translate the font, alias, history and mouse requests */
            return FALSE;
    }
}

static
BOOLEAN
CdWinTranslated(
    _In_ ULONG Code)
{
    return Code > CD_IO_CLOSE_OBJECT;
}

static
VOID
CdWinSetTarget(
    _Inout_ PCD_REQUEST Request,
    _In_ PCD_FILE File)
{
    PCD_PROCESS Attached = CdFindProcess(PsGetCurrentProcess());

    if (Attached)
        Request->WinProcess = Attached->Cookie;
    if (File->Cookie)
        Request->WinObject = File->Cookie;
    else if (Attached)
        Request->WinObject = (File->Type == CdFileScreen || File->Type == CdFileOutput) ?
                             Attached->OutputCookie : Attached->InputCookie;
}

static
NTSTATUS
CdWinApi(
    _Inout_ PCD_WIN_STATE Win,
    _In_ ULONG ApiNumber,
    _In_reads_bytes_opt_(Size) const VOID *Api,
    _In_ ULONG Size)
{
    PCD_MSG_HEADER Header = (PCD_MSG_HEADER)Win->Msg;

    ASSERT(sizeof(*Header) + Size <= sizeof(Win->Msg));
    Win->Function = CD_IO_USER_DEFINED;
    Header->ApiNumber = ApiNumber;
    Header->ApiDescriptorSize = Size;
    if (Size)
        RtlCopyMemory(Header + 1, Api, Size);
    Win->ApiSize = Size;
    Win->MsgSize = sizeof(*Header) + Size;
    return STATUS_SUCCESS;
}

static
ULONG
CdWinSteps(
    _In_ ULONG Code)
{
    switch (Code)
    {
        case IOCTL_CONDRV_GET_INPUT_INFO:
        case IOCTL_CONDRV_SET_INPUT_INFO:
        case IOCTL_CONDRV_GET_OUTPUT_INFO:
            return 2;
        case IOCTL_CONDRV_SET_OUTPUT_INFO:
            return 7;
        default:
            return 1;
    }
}

static
NTSTATUS
CdWinBuild(
    _In_ PCD_REQUEST Request,
    _Inout_ PCD_WIN_STATE Win)
{
    PUCHAR In = Request->InData;
    ULONG InSize = Request->InSize;
    ULONG OutSize = Win->Room;

    if (InSize && !In)
        return STATUS_CANCELLED;
    Win->Function = 0;
    Win->MsgSize = 0;
    Win->ApiSize = 0;
    Win->InOffset = 0;
    Win->InSize = 0;
    Win->OutPayload = 0;

    switch (Request->Code)
    {
        case IOCTL_CONDRV_GET_MODE:
        {
            CD_MODE_MSG Message = { 0 };

            if (OutSize < sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            return CdWinApi(Win, CD_API_GET_MODE, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_SET_MODE:
        {
            CD_MODE_MSG Message;

            if (InSize != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            Message.Mode = *(PULONG)In;
            return CdWinApi(Win, CD_API_SET_MODE, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_GET_INPUT_INFO:
        {
            CD_CP_MSG Message = { 0 };

            if (OutSize < sizeof(CD_WINE_INPUT_INFO))
                return STATUS_INVALID_PARAMETER;
            Message.Output = (Win->Step == 1);
            return CdWinApi(Win, CD_API_GET_CP, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_SET_INPUT_INFO:
        {
            PCD_WINE_INPUT_INFO_PARAMS Params = (PCD_WINE_INPUT_INFO_PARAMS)In;
            CD_CP_MSG Message = { 0 };

            if (InSize < sizeof(*Params))
                return STATUS_INVALID_PARAMETER;
            if (Win->Step == 0)
            {
                if (!(Params->Mask & CD_WINE_SET_INPUT_CP))
                    return STATUS_NO_MORE_ENTRIES;
                Message.CodePage = Params->Info.InputCp;
            }
            else
            {
                if (!(Params->Mask & CD_WINE_SET_OUTPUT_CP))
                    return STATUS_NO_MORE_ENTRIES;
                Message.CodePage = Params->Info.OutputCp;
                Message.Output = TRUE;
            }
            return CdWinApi(Win, CD_API_SET_CP, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_GET_INPUT_COUNT:
        {
            ULONG Count = 0;

            if (OutSize < sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            return CdWinApi(Win, CD_API_GET_NUMBER_OF_INPUT_EVENTS, &Count, sizeof(Count));
        }

        case IOCTL_CONDRV_READ_INPUT:
        case IOCTL_CONDRV_PEEK:
        {
            CD_GETCONSOLEINPUT_MSG Message = { 0 };

            Message.Flags = (Request->Code == IOCTL_CONDRV_PEEK) ? (CD_READ_NOREMOVE | CD_READ_NOWAIT) : 0;
            Message.Unicode = TRUE;
            Win->OutPayload = OutSize - OutSize % CD_INPUT_RECORD_SIZE;
            return CdWinApi(Win, CD_API_GET_CONSOLE_INPUT, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_WRITE_INPUT:
        {
            CD_WRITECONSOLEINPUT_MSG Message = { 0 };

            if (InSize % CD_INPUT_RECORD_SIZE)
                return STATUS_INVALID_PARAMETER;
            Message.Unicode = TRUE;
            Message.Append = TRUE;

            Win->InSize = InSize;
            return CdWinApi(Win, CD_API_WRITE_CONSOLE_INPUT, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_FLUSH:
            return CdWinApi(Win, CD_API_FLUSH_INPUT_BUFFER, NULL, 0);

        case IOCTL_CONDRV_READ_FILE:
            Win->Function = CD_IO_RAW_READ;
            Win->OutPayload = OutSize;
            return STATUS_SUCCESS;

        case IOCTL_CONDRV_WRITE_FILE:
            Win->Function = CD_IO_RAW_WRITE;

            Win->InSize = InSize;
            return STATUS_SUCCESS;

        case IOCTL_CONDRV_WRITE_CONSOLE:
        {
            CD_WRITECONSOLE_MSG Message = { 0 };

            Message.NumBytes = InSize;
            Message.Unicode = TRUE;

            Win->InSize = InSize;
            return CdWinApi(Win, CD_API_WRITE_CONSOLE, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_READ_CONSOLE:
        case IOCTL_CONDRV_READ_CONSOLE_CONTROL:
        {
            CD_READCONSOLE_MSG Message = { 0 };

            Message.Unicode = TRUE;
            Win->OutPayload = OutSize;
            if (Request->Code == IOCTL_CONDRV_READ_CONSOLE_CONTROL)
            {
                if (InSize < sizeof(ULONG) || OutSize < sizeof(ULONG))
                    return STATUS_INVALID_PARAMETER;
                Message.CtrlWakeupMask = *(PULONG)In;
                Message.InitialNumBytes = InSize - sizeof(ULONG);
                Win->InOffset = sizeof(ULONG);
                Win->InSize = InSize - sizeof(ULONG);
                Win->OutPayload = OutSize - sizeof(ULONG);
            }
            /* TODO: send the executable name the server keys command history and aliases on */
            return CdWinApi(Win, CD_API_READ_CONSOLE, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_GET_TITLE:
        {
            CD_GETTITLE_MSG Message = { 0 };

            if (InSize != sizeof(ULONG) || OutSize < sizeof(CD_WINE_TITLE_PARAMS))
                return STATUS_INVALID_PARAMETER;
            Message.Unicode = TRUE;
            Message.Original = !*(PULONG)In;
            Win->OutPayload = (OutSize - sizeof(CD_WINE_TITLE_PARAMS)) & ~(sizeof(WCHAR) - 1);
            return CdWinApi(Win, CD_API_GET_TITLE, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_SET_TITLE:
        {
            CD_SETTITLE_MSG Message = { 0 };

            if (InSize % sizeof(WCHAR))
                return STATUS_INVALID_PARAMETER;
            Message.Unicode = TRUE;

            Win->InSize = InSize;
            return CdWinApi(Win, CD_API_SET_TITLE, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_GET_OUTPUT_INFO:
            if (OutSize < sizeof(CD_WINE_OUTPUT_INFO))
                return STATUS_INVALID_PARAMETER;
            if (Win->Step == 0)
            {
                CD_SCREENBUFFERINFO_MSG Message = { 0 };

                return CdWinApi(Win, CD_API_GET_SCREEN_BUFFER_INFO, &Message, sizeof(Message));
            }
            else
            {
                CD_CURSORINFO_MSG Message = { 0 };

                return CdWinApi(Win, CD_API_GET_CURSOR_INFO, &Message, sizeof(Message));
            }

        case IOCTL_CONDRV_SET_OUTPUT_INFO:
        {
            PCD_WINE_OUTPUT_INFO_PARAMS Params = (PCD_WINE_OUTPUT_INFO_PARAMS)In;
            BOOLEAN Whole;

            if (InSize < sizeof(*Params))
                return STATUS_INVALID_PARAMETER;
            /* TODO: send SetCurrentFont for the font */
            if (Params->Mask & ~CD_WINE_SET_OUTPUT_SUPPORTED)
                return STATUS_NOT_SUPPORTED;
            Whole = ((Params->Mask & CD_WINE_SET_OUTPUT_WHOLE) != 0);
            switch (Win->Step)
            {
                case 0:
                {
                    CD_CURSORINFO_MSG Message = { 0 };

                    if (!(Params->Mask & CD_WINE_SET_OUTPUT_CURSOR_GEOM))
                        return STATUS_NO_MORE_ENTRIES;
                    Message.CursorSize = Params->Info.CursorSize;
                    Message.Visible = (Params->Info.CursorVisible != 0);
                    return CdWinApi(Win, CD_API_SET_CURSOR_INFO, &Message, sizeof(Message));
                }

                case 1:
                {
                    CD_SCREENBUFFERINFO_MSG Message = { 0 };

                    if (!Whole)
                        return STATUS_NO_MORE_ENTRIES;
                    return CdWinApi(Win, CD_API_GET_SCREEN_BUFFER_INFO, &Message, sizeof(Message));
                }

                case 2:
                {
                    CD_SCREENBUFFERINFO_MSG Message = Win->Saved;

                    if (!Whole)
                        return STATUS_NO_MORE_ENTRIES;
                    if (Params->Mask & CD_WINE_SET_OUTPUT_CURSOR_POS)
                    {
                        Message.CursorPosition.X = Params->Info.CursorX;
                        Message.CursorPosition.Y = Params->Info.CursorY;
                    }
                    if (Params->Mask & CD_WINE_SET_OUTPUT_SIZE)
                    {
                        Message.Size.X = Params->Info.Width;
                        Message.Size.Y = Params->Info.Height;
                    }
                    if (Params->Mask & CD_WINE_SET_OUTPUT_ATTR)
                        Message.Attributes = Params->Info.Attr;
                    if (Params->Mask & CD_WINE_SET_OUTPUT_POPUP_ATTR)
                        Message.PopupAttributes = Params->Info.PopupAttr;
                    if (Params->Mask & CD_WINE_SET_OUTPUT_DISPLAY_WINDOW)
                    {
                        Message.ScrollPosition.X = 0;
                        Message.ScrollPosition.Y = 0;
                        Message.CurrentWindowSize.X = (SHORT)(Params->Info.WinRight - Params->Info.WinLeft);
                        Message.CurrentWindowSize.Y = (SHORT)(Params->Info.WinBottom - Params->Info.WinTop);
                    }
                    if (Params->Mask & CD_WINE_SET_OUTPUT_MAX_SIZE)
                    {
                        Message.MaximumWindowSize.X = Params->Info.MaxWidth;
                        Message.MaximumWindowSize.Y = Params->Info.MaxHeight;
                    }
                    return CdWinApi(Win, CD_API_SET_SCREEN_BUFFER_INFO, &Message, sizeof(Message));
                }

                case 3:
                {
                    CD_COORD Position;

                    if (Whole || !(Params->Mask & CD_WINE_SET_OUTPUT_CURSOR_POS))
                        return STATUS_NO_MORE_ENTRIES;
                    Position.X = Params->Info.CursorX;
                    Position.Y = Params->Info.CursorY;
                    return CdWinApi(Win, CD_API_SET_CURSOR_POSITION, &Position, sizeof(Position));
                }

                case 4:
                {
                    CD_COORD Size;

                    if (Whole || !(Params->Mask & CD_WINE_SET_OUTPUT_SIZE))
                        return STATUS_NO_MORE_ENTRIES;
                    Size.X = Params->Info.Width;
                    Size.Y = Params->Info.Height;
                    return CdWinApi(Win, CD_API_SET_SCREEN_BUFFER_SIZE, &Size, sizeof(Size));
                }

                case 5:
                {
                    USHORT Attributes;

                    if (Whole || !(Params->Mask & CD_WINE_SET_OUTPUT_ATTR))
                        return STATUS_NO_MORE_ENTRIES;
                    Attributes = (USHORT)Params->Info.Attr;
                    return CdWinApi(Win, CD_API_SET_TEXT_ATTRIBUTE, &Attributes, sizeof(Attributes));
                }

                default:
                {
                    CD_SETWINDOWINFO_MSG Message = { 0 };

                    ASSERT(Win->Step == 6);
                    if (Whole || !(Params->Mask & CD_WINE_SET_OUTPUT_DISPLAY_WINDOW))
                        return STATUS_NO_MORE_ENTRIES;
                    Message.Absolute = TRUE;
                    Message.Window.Left = Params->Info.WinLeft;
                    Message.Window.Top = Params->Info.WinTop;
                    Message.Window.Right = Params->Info.WinRight;
                    Message.Window.Bottom = Params->Info.WinBottom;
                    return CdWinApi(Win, CD_API_SET_WINDOW_INFO, &Message, sizeof(Message));
                }
            }
        }

        case IOCTL_CONDRV_FILL_OUTPUT:
        {
            PCD_WINE_FILL_OUTPUT_PARAMS Params = (PCD_WINE_FILL_OUTPUT_PARAMS)In;
            CD_FILLCONSOLEOUTPUT_MSG Message = { 0 };

            if (InSize != sizeof(*Params) || OutSize < sizeof(ULONG) || Params->Count < 0)
                return STATUS_INVALID_PARAMETER;
            /* TODO: fill without wrapping and fill characters with attributes, which kernelbase never asks for */
            if (!Params->Wrap || (Params->Mode != CD_WINE_MODE_TEXT && Params->Mode != CD_WINE_MODE_ATTR))
                return STATUS_NOT_SUPPORTED;
            Message.WriteCoord.X = (SHORT)Params->X;
            Message.WriteCoord.Y = (SHORT)Params->Y;
            Message.ElementType = (Params->Mode == CD_WINE_MODE_TEXT) ? CD_STRING_REAL_UNICODE : CD_STRING_ATTRIBUTE;
            Message.Element = (Params->Mode == CD_WINE_MODE_TEXT) ? Params->Char : Params->Attr;
            Message.Length = (ULONG)Params->Count;
            return CdWinApi(Win, CD_API_FILL_CONSOLE_OUTPUT, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_SCROLL:
        {
            PCD_WINE_SCROLL_PARAMS Params = (PCD_WINE_SCROLL_PARAMS)In;
            CD_SCROLLSCREENBUFFER_MSG Message = { 0 };

            if (InSize != sizeof(*Params))
                return STATUS_INVALID_PARAMETER;
            Message.ScrollRectangle = Params->Scroll;
            Message.ClipRectangle = Params->Clip;
            Message.Clip = !(Params->Clip.Left == 0 && Params->Clip.Top == 0 &&
                             Params->Clip.Right == MAXSHORT && Params->Clip.Bottom == MAXSHORT);
            Message.Unicode = TRUE;
            Message.DestinationOrigin = Params->Origin;
            Message.Fill = Params->Fill;
            return CdWinApi(Win, CD_API_SCROLL_SCREEN_BUFFER, &Message, sizeof(Message));
        }

        case IOCTL_CONDRV_READ_OUTPUT:
        {
            PCD_WINE_OUTPUT_PARAMS Params = (PCD_WINE_OUTPUT_PARAMS)In;

            if (InSize != sizeof(*Params))
                return STATUS_INVALID_PARAMETER;
            if (!Params->Width)
            {
                CD_OUTPUTSTRING_MSG Message = { 0 };

                if (Params->Mode != CD_WINE_MODE_TEXT && Params->Mode != CD_WINE_MODE_ATTR)
                    return STATUS_INVALID_PARAMETER;
                Message.Coord.X = (SHORT)Params->X;
                Message.Coord.Y = (SHORT)Params->Y;
                Message.StringType = (Params->Mode == CD_WINE_MODE_TEXT) ? CD_STRING_REAL_UNICODE : CD_STRING_ATTRIBUTE;
                Win->OutPayload = OutSize & ~(sizeof(WCHAR) - 1);
                return CdWinApi(Win, CD_API_READ_OUTPUT_STRING, &Message, sizeof(Message));
            }
            else
            {
                CD_CONSOLEOUTPUT_MSG Message = { 0 };
                ULONG Height;

                if (Params->Mode != CD_WINE_MODE_TEXTATTR || Params->Width > MAXSHORT || OutSize < sizeof(CD_SMALL_RECT))
                    return STATUS_INVALID_PARAMETER;
                Height = (OutSize - sizeof(CD_SMALL_RECT)) / (Params->Width * CD_CHAR_INFO_SIZE);
                if (!Height || Height > MAXSHORT)
                    return STATUS_INVALID_PARAMETER;
                Message.CharRegion.Left = (SHORT)Params->X;
                Message.CharRegion.Top = (SHORT)Params->Y;
                Message.CharRegion.Right = (SHORT)(Params->X + Params->Width - 1);
                Message.CharRegion.Bottom = (SHORT)(Params->Y + Height - 1);
                Message.Unicode = TRUE;
                Win->Region = Message.CharRegion;
                Win->OutPayload = Params->Width * Height * CD_CHAR_INFO_SIZE;
                return CdWinApi(Win, CD_API_READ_CONSOLE_OUTPUT, &Message, sizeof(Message));
            }
        }

        case IOCTL_CONDRV_WRITE_OUTPUT:
        {
            PCD_WINE_OUTPUT_PARAMS Params = (PCD_WINE_OUTPUT_PARAMS)In;

            if (InSize < sizeof(*Params))
                return STATUS_INVALID_PARAMETER;
            Win->InOffset = sizeof(*Params);
            if (!Params->Width)
            {
                CD_OUTPUTSTRING_MSG Message = { 0 };

                if ((Params->Mode != CD_WINE_MODE_TEXT && Params->Mode != CD_WINE_MODE_ATTR) || OutSize < sizeof(ULONG))
                    return STATUS_INVALID_PARAMETER;
                Message.Coord.X = (SHORT)Params->X;
                Message.Coord.Y = (SHORT)Params->Y;
                Message.StringType = (Params->Mode == CD_WINE_MODE_TEXT) ? CD_STRING_REAL_UNICODE : CD_STRING_ATTRIBUTE;
                Win->InSize = (InSize - sizeof(*Params)) & ~(sizeof(WCHAR) - 1);
                return CdWinApi(Win, CD_API_WRITE_OUTPUT_STRING, &Message, sizeof(Message));
            }
            else
            {
                CD_CONSOLEOUTPUT_MSG Message = { 0 };
                ULONG Height;

                if (Params->Mode != CD_WINE_MODE_TEXTATTR || Params->Width > MAXSHORT || OutSize < sizeof(CD_SMALL_RECT))
                    return STATUS_INVALID_PARAMETER;
                Height = (InSize - sizeof(*Params)) / (Params->Width * CD_CHAR_INFO_SIZE);
                if (!Height || Height > MAXSHORT)
                    return STATUS_INVALID_PARAMETER;
                Message.CharRegion.Left = (SHORT)Params->X;
                Message.CharRegion.Top = (SHORT)Params->Y;
                Message.CharRegion.Right = (SHORT)(Params->X + Params->Width - 1);
                Message.CharRegion.Bottom = (SHORT)(Params->Y + Height - 1);
                Message.Unicode = TRUE;
                Win->InSize = Params->Width * Height * CD_CHAR_INFO_SIZE;
                return CdWinApi(Win, CD_API_WRITE_CONSOLE_OUTPUT, &Message, sizeof(Message));
            }
        }

        case IOCTL_CONDRV_ACTIVATE:
            return CdWinApi(Win, CD_API_SET_ACTIVE_SCREEN_BUFFER, NULL, 0);

        case IOCTL_CONDRV_GET_WINDOW:
        {
            CD_GETCONSOLEWINDOW_MSG Message = { 0 };

            if (OutSize < sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            /* TODO: send the 64-bit message layout for a WoW64 server */
            return CdWinApi(Win, CD_API_GET_CONSOLE_WINDOW, &Message, sizeof(Message));
        }

        default:
            ASSERT(FALSE);
            return STATUS_NOT_SUPPORTED;
    }
}

static
VOID
CdWinParse(
    _In_ PCD_REQUEST Request,
    _Inout_ PCD_WIN_STATE Win,
    _In_ ULONG_PTR Information)
{
    PUCHAR Api = Win->Out;
    PUCHAR Payload = Win->Out + Win->ApiSize;
    ULONG Size = (ULONG)min(Information, (ULONG_PTR)Win->OutPayload);

    switch (Request->Code)
    {
        case IOCTL_CONDRV_GET_MODE:
            RtlCopyMemory(Win->Reply, &((PCD_MODE_MSG)Api)->Mode, sizeof(ULONG));
            Win->ReplySize = sizeof(ULONG);
            break;

        case IOCTL_CONDRV_GET_INPUT_INFO:
        {
            PCD_WINE_INPUT_INFO Info = (PCD_WINE_INPUT_INFO)Win->Reply;

            if (Win->Step == 0)
                Info->InputCp = ((PCD_CP_MSG)Api)->CodePage;
            else
                Info->OutputCp = ((PCD_CP_MSG)Api)->CodePage;
            Win->ReplySize = sizeof(*Info);
            break;
        }

        case IOCTL_CONDRV_GET_INPUT_COUNT:
            RtlCopyMemory(Win->Reply, Api, sizeof(ULONG));
            Win->ReplySize = sizeof(ULONG);
            break;

        case IOCTL_CONDRV_READ_INPUT:
        case IOCTL_CONDRV_PEEK:
        {
            ULONG Records = ((PCD_GETCONSOLEINPUT_MSG)Api)->NumRecords;

            Size = min(Size, min(Records, Win->OutPayload / CD_INPUT_RECORD_SIZE) * CD_INPUT_RECORD_SIZE);
            RtlCopyMemory(Win->Reply, Payload, Size);
            Win->ReplySize = Size;
            break;
        }

        case IOCTL_CONDRV_READ_FILE:
            RtlCopyMemory(Win->Reply, Win->Out, Size);
            Win->ReplySize = Size;
            break;

        case IOCTL_CONDRV_READ_CONSOLE:
            Size = min(Size, ((PCD_READCONSOLE_MSG)Api)->NumBytes);
            RtlCopyMemory(Win->Reply, Payload, Size);
            Win->ReplySize = Size;
            break;

        case IOCTL_CONDRV_READ_CONSOLE_CONTROL:
            Size = min(Size, ((PCD_READCONSOLE_MSG)Api)->NumBytes);
            RtlCopyMemory(Win->Reply, &((PCD_READCONSOLE_MSG)Api)->ControlKeyState, sizeof(ULONG));
            RtlCopyMemory(Win->Reply + sizeof(ULONG), Payload, Size);
            Win->ReplySize = sizeof(ULONG) + Size;
            break;

        case IOCTL_CONDRV_GET_TITLE:
        {
            PCD_WINE_TITLE_PARAMS Title = (PCD_WINE_TITLE_PARAMS)Win->Reply;

            Size &= ~(sizeof(WCHAR) - 1);
            Title->TitleLength = ((PCD_GETTITLE_MSG)Api)->TitleLength;
            RtlCopyMemory(Title->Buffer, Payload, Size);
            Win->ReplySize = sizeof(*Title) + Size;
            break;
        }

        case IOCTL_CONDRV_SET_OUTPUT_INFO:
            if (Win->Step == 1)
                RtlCopyMemory(&Win->Saved, Api, sizeof(Win->Saved));
            break;

        case IOCTL_CONDRV_FILL_OUTPUT:
            RtlCopyMemory(Win->Reply, &((PCD_FILLCONSOLEOUTPUT_MSG)Api)->Length, sizeof(ULONG));
            Win->ReplySize = sizeof(ULONG);
            break;

        case IOCTL_CONDRV_READ_OUTPUT:
            if (!((PCD_WINE_OUTPUT_PARAMS)Request->InData)->Width)
            {
                PCD_WINE_OUTPUT_PARAMS Params = (PCD_WINE_OUTPUT_PARAMS)Request->InData;
                ULONG Element = (Params->Mode == CD_WINE_MODE_TEXT) ? sizeof(WCHAR) : sizeof(USHORT);
                ULONG Records = ((PCD_OUTPUTSTRING_MSG)Api)->NumRecords;

                Size = min(Win->OutPayload / Element, Records) * Element;
                RtlCopyMemory(Win->Reply, Payload, Size);
                Win->ReplySize = Size;
            }
            else
            {
                CD_SMALL_RECT Asked = Win->Region;
                CD_SMALL_RECT Got = ((PCD_CONSOLEOUTPUT_MSG)Api)->CharRegion;
                ULONG Stride = Asked.Right - Asked.Left + 1;
                ULONG Width, Height, Row;
                PCD_CHAR_INFO Target;

                Got.Left = max(Got.Left, Asked.Left);
                Got.Top = max(Got.Top, Asked.Top);
                Got.Right = min(Got.Right, Asked.Right);
                Got.Bottom = min(Got.Bottom, Asked.Bottom);
                if (Got.Right < Got.Left || Got.Bottom < Got.Top)
                {
                    Got.Right = Got.Left - 1;
                    Got.Bottom = Got.Top - 1;
                    Width = Height = 0;
                }
                else
                {
                    Width = Got.Right - Got.Left + 1;
                    Height = Got.Bottom - Got.Top + 1;
                }
                RtlCopyMemory(Win->Reply, &Got, sizeof(Got));
                Target = (PCD_CHAR_INFO)(Win->Reply + sizeof(Got));
                for (Row = 0; Row < Height; Row++)
                {
                    ULONG Source = (Got.Top - Asked.Top + Row) * Stride + (Got.Left - Asked.Left);

                    ASSERT((Source + Width) * CD_CHAR_INFO_SIZE <= Win->OutPayload);
                    RtlCopyMemory(Target + Row * Width, Payload + Source * CD_CHAR_INFO_SIZE, Width * CD_CHAR_INFO_SIZE);
                }
                Win->ReplySize = sizeof(Got) + Width * Height * CD_CHAR_INFO_SIZE;
            }
            break;

        case IOCTL_CONDRV_WRITE_OUTPUT:
            if (!((PCD_WINE_OUTPUT_PARAMS)Request->InData)->Width)
            {
                RtlCopyMemory(Win->Reply, &((PCD_OUTPUTSTRING_MSG)Api)->NumRecords, sizeof(ULONG));
                Win->ReplySize = sizeof(ULONG);
            }
            else
            {
                RtlCopyMemory(Win->Reply, &((PCD_CONSOLEOUTPUT_MSG)Api)->CharRegion, sizeof(CD_SMALL_RECT));
                Win->ReplySize = sizeof(CD_SMALL_RECT);
            }
            break;

        case IOCTL_CONDRV_GET_WINDOW:
        {
            ULONG Window = (ULONG)(ULONG_PTR)((PCD_GETCONSOLEWINDOW_MSG)Api)->Window;

            RtlCopyMemory(Win->Reply, &Window, sizeof(Window));
            Win->ReplySize = sizeof(Window);
            break;
        }

        case IOCTL_CONDRV_GET_OUTPUT_INFO:
        {
            PCD_WINE_OUTPUT_INFO Info = (PCD_WINE_OUTPUT_INFO)Win->Reply;

            if (Win->Step == 0)
            {
                PCD_SCREENBUFFERINFO_MSG Message = (PCD_SCREENBUFFERINFO_MSG)Api;

                /* TODO: report the font from GetCurrentConsoleFont */
                Info->CursorX = Message->CursorPosition.X;
                Info->CursorY = Message->CursorPosition.Y;
                Info->Width = Message->Size.X;
                Info->Height = Message->Size.Y;
                Info->Attr = Message->Attributes;
                Info->PopupAttr = Message->PopupAttributes;
                Info->WinLeft = Message->ScrollPosition.X;
                Info->WinTop = Message->ScrollPosition.Y;
                Info->WinRight = (SHORT)(Message->ScrollPosition.X + Message->CurrentWindowSize.X - 1);
                Info->WinBottom = (SHORT)(Message->ScrollPosition.Y + Message->CurrentWindowSize.Y - 1);
                Info->MaxWidth = Message->MaximumWindowSize.X;
                Info->MaxHeight = Message->MaximumWindowSize.Y;
                RtlCopyMemory(Info->ColorMap, Message->ColorTable, sizeof(Info->ColorMap));
            }
            else
            {
                PCD_CURSORINFO_MSG Message = (PCD_CURSORINFO_MSG)Api;

                Info->CursorSize = (SHORT)Message->CursorSize;
                Info->CursorVisible = Message->Visible;
            }
            Win->ReplySize = sizeof(*Info);
            break;
        }

        default:
            break;
    }
}

static
NTSTATUS
CdWinPrepare(
    _Inout_ PCD_REQUEST Request)
{
    PCD_WIN_STATE Win = Request->Win;
    ULONG Steps = CdWinSteps(Request->Code);
    NTSTATUS Status;

    ASSERT(CdWinTranslated(Request->Code));
    if (!Win)
    {
        ULONG Room = min(Request->OutSize, CD_IO_TRANSFER_LIMIT);

        Win = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Win) + CD_IO_MSG_MAX + 2 * Room, CD_TAG);
        if (!Win)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Win, sizeof(*Win) + CD_IO_MSG_MAX + 2 * Room);
        Win->Room = Room;
        Win->Out = (PUCHAR)(Win + 1);
        Win->Reply = Win->Out + CD_IO_MSG_MAX + Room;
        Request->Win = Win;
    }

    for (;;)
    {
        if (Win->Step >= Steps)
            return STATUS_SUCCESS;
        Status = CdWinBuild(Request, Win);
        if (Status != STATUS_NO_MORE_ENTRIES)
            break;
        Win->Step++;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Win->Function);
    ASSERT(Win->MsgSize <= CD_IO_MSG_MAX);
    ASSERT(Win->ApiSize + Win->OutPayload <= CD_IO_MSG_MAX + Win->Room);
    ASSERT(Win->InOffset + Win->InSize <= Request->InSize);
    RtlZeroMemory(Win->Out, Win->ApiSize + Win->OutPayload);
    if (Win->ApiSize)
        RtlCopyMemory(Win->Out, Win->Msg + sizeof(CD_MSG_HEADER), Win->ApiSize);
    return STATUS_PENDING;
}

static
VOID
CdWinQueueNotice(
    _In_ PCD_SERVER Server,
    _In_ ULONG Code,
    _In_ ULONG_PTR Process,
    _In_ ULONG_PTR Object)
{
    PCD_REQUEST Request;

    ASSERT(Server->Windows);
    ASSERT(Code == CD_IO_DISCONNECT || Code == CD_IO_CLOSE_OBJECT);
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), CD_TAG);
    if (!Request)
        return;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Code = Code;
    Request->WinProcess = Process;
    Request->WinObject = Object;
    Request->ProcessId = PsGetCurrentProcessId();
    InsertTailList(&Server->Queue, &Request->Entry);
    CdUpdateServerEvent(Server);
}

static
PIRP
CdWinTakeReadIo(
    _In_ PCD_SERVER Server)
{
    while (!IsListEmpty(&Server->ReadIoIrps))
    {
        PIRP Irp = CONTAINING_RECORD(RemoveHeadList(&Server->ReadIoIrps), IRP, Tail.Overlay.ListEntry);

        ASSERT(Irp->Tail.Overlay.DriverContext[0] == Server);
        Irp->Tail.Overlay.DriverContext[0] = NULL;
        if (IoSetCancelRoutine(Irp, NULL))
            return Irp;
    }
    return NULL;
}

static
VOID
CdWinFailReadIo(
    _In_ PCD_SERVER Server,
    _Inout_ PCD_DEFERRED Deferred)
{
    ASSERT(Server->Windows);
    ASSERT(Server->Disconnected);
    ASSERT(IsListEmpty(&Server->Queue));
    for (;;)
    {
        PIRP Irp = CdWinTakeReadIo(Server);

        if (!Irp)
            break;
        Irp->IoStatus.Status = STATUS_PIPE_DISCONNECTED;
        Irp->IoStatus.Information = 0;
        InsertTailList(&Deferred->Irps, &Irp->Tail.Overlay.ListEntry);
    }
}

static
BOOLEAN
CdIsBlockingRead(
    _In_ ULONG Code)
{
    switch (Code)
    {
        case IOCTL_CONDRV_READ_INPUT:
        case IOCTL_CONDRV_READ_CONSOLE:
        case IOCTL_CONDRV_READ_CONSOLE_CONTROL:
        case IOCTL_CONDRV_READ_FILE:
            return TRUE;
        default:
            return FALSE;
    }
}

static
VOID
CdReleaseInput(
    _In_opt_ PCD_SERVER Server,
    _In_ PCD_INPUT Input)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Input->References != 0);
    if (--Input->References)
        return;

    if (!Server || !Input->Close.Output)
    {
        ExFreePoolWithTag(Input, CD_TAG);
        return;
    }
    ASSERT(!Server->Windows);
    ASSERT(Input->Close.Output == Input->Id);
    ASSERT(Input->Close.Code == IOCTL_CONDRV_CLOSE_INPUT);
    InsertTailList(&Server->Queue, &Input->Close.Entry);
    CdUpdateServerEvent(Server);
}

static
VOID
CdFreeRequest(
    _In_ PCD_REQUEST Request);

static
VOID
CdQueueNotify(
    _In_ PCD_SERVER Server,
    _In_ ULONG Code,
    _In_ ULONG Output)
{
    PCD_REQUEST Request;

    /* TODO: send RAW_FLUSH and the screen buffer messages to a Windows protocol server */
    if (Server->Windows)
        return;
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), CD_TAG);
    if (!Request)
        return;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Code = Code;
    Request->Output = Output;
    InsertTailList(&Server->Queue, &Request->Entry);
    CdUpdateServerEvent(Server);
}

static
PCD_REQUEST
CdAllocateTitle(
    _In_opt_ PCONDRV_CONNECT_MESSAGE Message,
    _In_ PFILE_OBJECT Connection)
{
    ULONG Size = Message ? min(Message->TitleLength, sizeof(Message->Title)) & ~(ULONG)(sizeof(WCHAR) - 1) : 0;
    PCD_REQUEST Request;

    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request) + Size, CD_TAG);
    if (!Request)
        return NULL;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Code = IOCTL_CONDRV_INIT_TITLE;
    Request->Connection = Connection;
    if (Message)
    {
        Request->InData = Request + 1;
        Request->InSize = Size;
        RtlCopyMemory(Request->InData, Message->Title, Size);
    }
    return Request;
}

static
VOID
CdDropTitles(
    _In_ PCD_SERVER Server)
{
    PCD_REQUEST Request;

    while (!IsListEmpty(&Server->Titles))
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&Server->Titles), CD_REQUEST, Entry);
        ASSERT(Request->Code == IOCTL_CONDRV_INIT_TITLE);
        CdFreeRequest(Request);
    }
}

static
VOID
CdQueueTitle(
    _In_ PCD_SERVER Server)
{
    PCD_REQUEST Request;

    ASSERT(Server->Legacy);
    ASSERT(!Server->Windows);
    if (IsListEmpty(&Server->Titles))
        return;
    Request = CONTAINING_RECORD(Server->Titles.Flink, CD_REQUEST, Entry);
    ASSERT(Request->Code == IOCTL_CONDRV_INIT_TITLE);
    if (Request->InData)
    {
        RemoveEntryList(&Request->Entry);
        Request->Connection = NULL;
        InsertTailList(&Server->Queue, &Request->Entry);
        CdUpdateServerEvent(Server);
    }
    CdDropTitles(Server);
}

static
NTSTATUS
CdFinishFailedConnect(
    _In_ PCD_CONSOLE Console,
    _In_ PFILE_OBJECT Connection,
    _In_ NTSTATUS Status)
{
    PCD_SERVER Server;
    PLIST_ENTRY Entry;
    PCD_REQUEST Request;
    KIRQL OldIrql;

    ASSERT(!NT_SUCCESS(Status));
    ASSERT(Console->RefCount > 0);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    Server = Console->Server;
    if (Server && Server->Legacy)
    {
        ASSERT(!Server->Windows);
        ASSERT(IsListEmpty(&Server->Titles));
        Status = STATUS_SUCCESS;
    }
    else if (Server)
    {
        for (Entry = Server->Titles.Flink; Entry != &Server->Titles; Entry = Entry->Flink)
        {
            Request = CONTAINING_RECORD(Entry, CD_REQUEST, Entry);
            if (Request->Connection != Connection)
                continue;
            ASSERT(Console->Connected);
            RemoveEntryList(&Request->Entry);
            CdFreeRequest(Request);
            Console->Connected = !IsListEmpty(&Server->Titles);
            break;
        }
    }
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    return Status;
}

static
VOID
CdDetachIrp(
    _In_ PCD_REQUEST Request,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information,
    _Inout_ PCD_DEFERRED Deferred)
{
    PIRP Irp = Request->Irp;

    if (!Irp)
        return;
    Request->Irp = NULL;
    Irp->Tail.Overlay.DriverContext[0] = NULL;
    if (!IoSetCancelRoutine(Irp, NULL))
        return;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    InsertTailList(&Deferred->Irps, &Irp->Tail.Overlay.ListEntry);
}

static
VOID
CdFreeRequest(
    _In_ PCD_REQUEST Request)
{
    if (Request->Win)
        ExFreePoolWithTag(Request->Win, CD_TAG);
    ExFreePoolWithTag(Request, CD_TAG);
}

static
VOID
CdFinishFastRequest(
    _In_ PCD_REQUEST Request,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    if (Request->Abandoned)
    {
        CdFreeRequest(Request);
        return;
    }
    Request->Status = Status;
    Request->Information = Information;
    KeSetEvent(&Request->Done, IO_NO_INCREMENT, FALSE);
}

static
VOID
CdAbortRequest(
    _In_ PCD_REQUEST Request,
    _In_ NTSTATUS Status,
    _Inout_ PCD_DEFERRED Deferred)
{
    if (Request->Fast)
    {
        CdFinishFastRequest(Request, Status, 0);
        return;
    }
    CdDetachIrp(Request, Status, 0, Deferred);
    if (Request->Input)
        CdReleaseInput(NULL, Request->Input);
    CdFreeRequest(Request);
}

static
VOID
CdDeferProcess(
    _In_ PEPROCESS Process,
    _Inout_ PCD_DEFERRED Deferred)
{
    PCD_DEFERRED_PROCESS Item;

    Item = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Item), CD_TAG);
    if (!Item)
    {
        ObDereferenceObject(Process);
        return;
    }
    Item->Process = Process;
    InsertTailList(&Deferred->Processes, &Item->Entry);
}

static
VOID
CdDereferenceConsole(
    _In_ PCD_CONSOLE Console,
    _Inout_ PCD_DEFERRED Deferred);

static
NTSTATUS
CdDisconnectStatus(
    _In_ PCD_REQUEST Request)
{
    return (Request->Code == CD_IO_CONNECT && Request->Delivered) ? STATUS_CANCELLED : STATUS_PIPE_DISCONNECTED;
}

static
VOID
CdDisconnectServer(
    _In_ PCD_SERVER Server,
    _Inout_ PCD_DEFERRED Deferred)
{
    PCD_CONSOLE Console = Server->Console;
    ULONG Pending = 0;

    CdDropTitles(Server);
    while (!IsListEmpty(&Server->Queue))
    {
        PCD_REQUEST Request = CONTAINING_RECORD(RemoveHeadList(&Server->Queue), CD_REQUEST, Entry);

        if (Request->Async && !Request->Delivered)
            Pending++;
        CdAbortRequest(Request, CdDisconnectStatus(Request), Deferred);
    }
    while (!IsListEmpty(&Server->ReadQueue))
    {
        PCD_REQUEST Request = CONTAINING_RECORD(RemoveHeadList(&Server->ReadQueue), CD_REQUEST, Entry);

        CdAbortRequest(Request, CdDisconnectStatus(Request), Deferred);
    }
    while (!IsListEmpty(&Server->Pending))
    {
        PCD_REQUEST Request = CONTAINING_RECORD(RemoveHeadList(&Server->Pending), CD_REQUEST, Entry);

        CdAbortRequest(Request, CdDisconnectStatus(Request), Deferred);
    }
    for (;;)
    {
        PIRP Irp = CdWinTakeReadIo(Server);

        if (!Irp)
            break;
        Irp->IoStatus.Status = STATUS_CANCELLED;
        Irp->IoStatus.Information = 0;
        InsertTailList(&Deferred->Irps, &Irp->Tail.Overlay.ListEntry);
    }
    Server->Busy = FALSE;
    Server->PendingBytes = 0;
    if (Console)
    {
        Console->Server = NULL;
        Server->Console = NULL;
    }
    CdUpdateServerEvent(Server);
    while (Console && Pending--)
        CdDereferenceConsole(Console, Deferred);
    if (Console && Server->ConsoleRef)
    {
        Server->ConsoleRef = FALSE;
        CdDereferenceConsole(Console, Deferred);
    }
}

static
VOID
CdDereferenceScreen(
    _In_ PCD_SCREEN Screen)
{
    if (--Screen->RefCount)
        return;
    if (Screen->Console)
    {
        RemoveEntryList(&Screen->Entry);
        if (Screen->Console->Server)
            CdQueueNotify(Screen->Console->Server, IOCTL_CONDRV_CLOSE_OUTPUT, Screen->Id);
    }
    ExFreePoolWithTag(Screen, CD_TAG);
}

static
VOID
CdDestroyConsole(
    _In_ PCD_CONSOLE Console,
    _Inout_ PCD_DEFERRED Deferred)
{
    PCD_SCREEN Active;

    if (Console->Server)
        CdDisconnectServer(Console->Server, Deferred);

    while (!IsListEmpty(&Console->Files))
    {
        PCD_FILE File = CONTAINING_RECORD(Console->Files.Flink, CD_FILE, MirrorEntry);
        CdSetMirror(File, NULL);
        CdUpdateFileEvent(File);
    }

    while (!IsListEmpty(&Console->Screens))
    {
        PCD_SCREEN Screen = CONTAINING_RECORD(RemoveHeadList(&Console->Screens), CD_SCREEN, Entry);
        Screen->Console = NULL;
    }

    Active = Console->Active;
    Console->Active = NULL;
    if (Active)
        CdDereferenceScreen(Active);

    ExFreePoolWithTag(Console, CD_TAG);
}

static
VOID
CdDereferenceConsole(
    _In_ PCD_CONSOLE Console,
    _Inout_ PCD_DEFERRED Deferred)
{
    PCD_SERVER Server = Console->Server;

    ASSERT(Console->RefCount > 0);
    if (--Console->RefCount == 0)
    {
        CdDestroyConsole(Console, Deferred);
    }
    else if (Console->RefCount == 1 && Server && Server->ConsoleRef && !Server->Disconnected)
    {
        ASSERT(Server->Windows);
        ASSERT(Server->Console == Console);
        Server->Disconnected = TRUE;
        if (IsListEmpty(&Server->Queue))
            CdWinFailReadIo(Server, Deferred);
    }
}

static
VOID
CdSetActive(
    _In_ PCD_CONSOLE Console,
    _In_ PCD_SCREEN Screen)
{
    PCD_SCREEN Old = Console->Active;

    if (Old == Screen)
        return;
    Screen->RefCount++;
    Console->Active = Screen;
    if (Old)
        CdDereferenceScreen(Old);
    if (Console->Server)
        CdQueueNotify(Console->Server, IOCTL_CONDRV_ACTIVATE, Screen->Id);
}

static
VOID
CdCloseScreen(
    _In_ PCD_SCREEN Screen)
{
    PCD_CONSOLE Console = Screen->Console;
    PLIST_ENTRY Entry;

    if (Console && Console->Active == Screen && Screen->RefCount == 2)
    {
        for (Entry = Console->Screens.Flink; Entry != &Console->Screens; Entry = Entry->Flink)
        {
            PCD_SCREEN Other = CONTAINING_RECORD(Entry, CD_SCREEN, Entry);

            if (Other != Screen)
            {
                CdSetActive(Console, Other);
                break;
            }
        }
    }
    CdDereferenceScreen(Screen);
}

static
PCD_SCREEN
CdCreateScreen(
    _In_ PCD_CONSOLE Console)
{
    PCD_SCREEN Screen;

    if (Console->LastId == MAXULONG)
        return NULL;
    Screen = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Screen), CD_TAG);
    if (!Screen)
        return NULL;
    RtlZeroMemory(Screen, sizeof(*Screen));
    Screen->RefCount = 1;
    Screen->Id = ++Console->LastId;
    Screen->Console = Console;
    InsertHeadList(&Console->Screens, &Screen->Entry);
    if (Console->Server)
        CdQueueNotify(Console->Server, IOCTL_CONDRV_INIT_OUTPUT, Screen->Id);
    if (!Console->Active)
        CdSetActive(Console, Screen);
    return Screen;
}

static
PCD_CONSOLE
CdCreateConsole(
    _In_ PCD_SERVER Server)
{
    PCD_CONSOLE Console;
    PCD_SCREEN Screen;

    Console = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Console), CD_TAG);
    if (!Console)
        return NULL;
    RtlZeroMemory(Console, sizeof(*Console));
    KeInitializeSpinLock(&Console->Lock);
    Console->RefCount = 1;
    InitializeListHead(&Console->Screens);
    InitializeListHead(&Console->Files);

    Screen = CdCreateScreen(Console);
    if (!Screen)
    {
        ExFreePoolWithTag(Console, CD_TAG);
        return NULL;
    }
    CdDereferenceScreen(Screen);

    Console->Server = Server;
    Server->Console = Console;
    CdUpdateServerEvent(Server);
    return Console;
}

static
NTSTATUS
CdAttachProcess(
    _In_ PEPROCESS Process,
    _In_ PCD_CONSOLE Console,
    _In_ PFILE_OBJECT Connection)
{
    PCD_PROCESS Attached;

    if (CdFindProcess(Process))
        return STATUS_ACCESS_DENIED;
    Attached = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Attached), CD_TAG);
    if (!Attached)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Attached, sizeof(*Attached));
    ObReferenceObject(Process);
    Attached->Process = Process;
    Attached->Console = Console;
    Attached->Connection = Connection;
    Console->RefCount++;
    InsertHeadList(&CdProcessList, &Attached->Entry);
    InsertHeadList(CdProcessBucket(Process), &Attached->HashEntry);
    return STATUS_SUCCESS;
}

static
VOID
CdDetachConnection(
    _In_ PFILE_OBJECT Connection,
    _Inout_ PCD_DEFERRED Deferred)
{
    PLIST_ENTRY Entry;

    for (Entry = CdProcessList.Flink; Entry != &CdProcessList; Entry = Entry->Flink)
    {
        PCD_PROCESS Attached = CONTAINING_RECORD(Entry, CD_PROCESS, Entry);
        if (Attached->Connection != Connection)
            continue;
        if (Attached->Cookie && Attached->Console->Server && Attached->Console->Server->Windows)
            CdWinQueueNotice(Attached->Console->Server, CD_IO_DISCONNECT, Attached->Cookie, 0);
        RemoveEntryList(&Attached->Entry);
        RemoveEntryList(&Attached->HashEntry);
        CdDereferenceConsole(Attached->Console, Deferred);
        CdDeferProcess(Attached->Process, Deferred);
        ExFreePoolWithTag(Attached, CD_TAG);
        return;
    }
}

static
VOID
CdFinishIrp(
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    BOOLEAN NoEvent = Irp->Tail.Overlay.DriverContext[1] != NULL;

    if (NoEvent)
        ObReferenceObject(FileObject);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    if (NoEvent)
    {
        PCD_FILE File = FileObject->FsContext;
        KIRQL OldIrql;

        OldIrql = ExAcquireSpinLockExclusive(&CdLock);
        /* A request queued on the file after this one owns the event: signalling it would end that wait early */
        if (File->NoEventIrps == 1)
            KeSetEvent(&FileObject->Event, IO_NO_INCREMENT, FALSE);
        if (InterlockedDecrement(&File->NoEventIrps) == 0 && (FileObject->Flags & FO_SYNCHRONOUS_IO))
            CdUpdateFileEventShared(File, TRUE);
        ExReleaseSpinLockExclusive(&CdLock, OldIrql);
        ObDereferenceObject(FileObject);
    }
}

static
VOID
CdRunDeferred(
    _Inout_ PCD_DEFERRED Deferred)
{
    while (!IsListEmpty(&Deferred->Irps))
    {
        PIRP Irp = CONTAINING_RECORD(RemoveHeadList(&Deferred->Irps), IRP, Tail.Overlay.ListEntry);
        CdFinishIrp(Irp);
    }

    while (!IsListEmpty(&Deferred->Processes))
    {
        PCD_DEFERRED_PROCESS Item = CONTAINING_RECORD(RemoveHeadList(&Deferred->Processes), CD_DEFERRED_PROCESS, Entry);

        ObDereferenceObject(Item->Process);
        ExFreePoolWithTag(Item, CD_TAG);
    }
}

static
VOID
NTAPI
CdCancelIrp(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ _IRQL_uses_cancel_ PIRP Irp)
{
    PCD_CONSOLE Console;
    PCD_REQUEST Request;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    if (ReadPointerAcquire(&Irp->Tail.Overlay.DriverContext[0]))
    {
        Console = Irp->Tail.Overlay.DriverContext[2];
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        Request = Irp->Tail.Overlay.DriverContext[0];
        if (Request)
        {
            Irp->Tail.Overlay.DriverContext[0] = NULL;
            Request->Irp = NULL;
            if (!Request->Delivered)
            {
                RemoveEntryList(&Request->Entry);
                if (Request->Input)
                    CdReleaseInput(Console->Server, Request->Input);
                CdFreeRequest(Request);
            }
            else
            {
                Request->InData = NULL;
            }
        }
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    }
    ExReleaseSpinLockShared(&CdLock, OldIrql);

    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    CdFinishIrp(Irp);
}

static
BOOLEAN
CdQueueWriteBehind(
    _In_ PCD_SERVER Server,
    _In_ PCD_REQUEST Request)
{
    ULONG Cost = sizeof(*Request) + Request->InSize;

    if (Server->Windows || !Server->Console || Request->InSize > CD_WRITE_BEHIND_LIMIT || Cost > CD_WRITE_BEHIND_LIMIT - Server->PendingBytes)
        return FALSE;
    Request->Async = TRUE;
    Server->PendingBytes += Cost;
    Server->Console->RefCount++;
    InsertTailList(&Server->Queue, &Request->Entry);
    CdUpdateServerEvent(Server);
    return TRUE;
}

static
NTSTATUS
CdQueueIrp(
    _In_ PCD_SERVER Server,
    _In_ PCD_FILE File,
    _In_ PIRP Irp,
    _In_ ULONG Code,
    _In_ ULONG Output,
    _In_opt_ PVOID InData,
    _In_ ULONG InSize,
    _In_ ULONG OutSize)
{
    PCD_REQUEST Request;

    if (Code == IOCTL_CONDRV_CLOSE_INPUT)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (Server->Windows && !CdWinSupported(Code))
        return STATUS_NOT_SUPPORTED;
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), CD_TAG);
    if (!Request)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Code = Code;
    Request->Output = Output;
    Request->Irp = Irp;
    CdWinSetTarget(Request, File);
    Request->InData = InSize ? InData : NULL;
    Request->InSize = InSize;
    Request->OutSize = OutSize;
    Request->ProcessId = PsGetCurrentProcessId();
    if (!Server->Windows && CdIsBlockingRead(Code))
    {
        ASSERT(!Output);
        ASSERT(File->Mirror == Server->Console);
        ASSERT(File->Type == CdFileConsole || File->Type == CdFileInput);
        if (!File->Input)
        {
            PCD_INPUT Input;

            if (Server->LastInputId == MAXULONG)
            {
                CdFreeRequest(Request);
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            Input = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Input), CD_TAG);
            if (!Input)
            {
                CdFreeRequest(Request);
                return STATUS_NO_MEMORY;
            }
            RtlZeroMemory(Input, sizeof(*Input));
            Input->Id = ++Server->LastInputId;
            Input->References = 1;
            Input->Close.Code = IOCTL_CONDRV_CLOSE_INPUT;
            File->Input = Input;
        }
        Request->Input = File->Input;
    }
    if (Server->Windows && CdWinTranslated(Code))
    {
        NTSTATUS Status = CdWinPrepare(Request);

        if (Status != STATUS_PENDING)
        {
            CdFreeRequest(Request);
            return Status;
        }
    }

    Irp->Tail.Overlay.DriverContext[0] = Request;
    Irp->Tail.Overlay.DriverContext[1] = NULL;
    Irp->Tail.Overlay.DriverContext[2] = Server->Console;
    IoSetCancelRoutine(Irp, CdCancelIrp);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        Irp->Tail.Overlay.DriverContext[0] = NULL;
        CdFreeRequest(Request);
        return STATUS_CANCELLED;
    }

    if (!Irp->UserEvent || (File->FileObject->Flags & FO_SYNCHRONOUS_IO))
    {
        Irp->Tail.Overlay.DriverContext[1] = (PVOID)1;
        InterlockedIncrement(&File->NoEventIrps);
        if (File->FileObject->Flags & FO_SYNCHRONOUS_IO)
        {
            KeClearEvent(&File->FileObject->Event);
            File->FileObject->Event.Header.Type = SynchronizationEvent;
        }
    }
    if (Request->Input)
    {
        ASSERT(Request->Input->References != 0);
        ASSERT(Request->Input->References < MAXULONG_PTR);
        Request->Input->References++;
    }
    IoMarkIrpPending(Irp);
    InsertTailList(&Server->Queue, &Request->Entry);
    CdUpdateServerEvent(Server);
    return STATUS_PENDING;
}

static
VOID
CdReplyRequest(
    _In_ PCD_REQUEST Request,
    _In_ NTSTATUS Status,
    _In_reads_bytes_(Size) PVOID Data,
    _In_ ULONG Size,
    _Inout_ PCD_DEFERRED Deferred)
{
    PIRP Irp = Request->Irp;

    ASSERT(Request->Code != IOCTL_CONDRV_PROCESS_ATTACHED || Request->Fast);
    if (Status == STATUS_PENDING)
        Status = STATUS_INVALID_PARAMETER;

    if (Request->Fast)
    {
        ULONG Copy = min(Request->OutSize, Size);

        if (Request->Code == IOCTL_CONDRV_PROCESS_ATTACHED)
            Status = STATUS_SUCCESS;
        if (NT_ERROR(Status) || Request->Abandoned)
            Copy = 0;
        if (Copy)
            RtlCopyMemory(Request->OutBuffer, Data, Copy);
        CdFinishFastRequest(Request, Status, Copy);
        return;
    }

    if (Irp)
    {
        ULONG Copy = min(Request->OutSize, Size);
        ULONG_PTR Information;

        if (NT_ERROR(Status))
        {
            Information = 0;
        }
        else
        {
            if (Copy)
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Data, Copy);
            Information = (Request->Code == IOCTL_CONDRV_WRITE_FILE) ? Request->InSize : Copy;
        }
        CdDetachIrp(Request, Status, Information, Deferred);
    }
    CdFreeRequest(Request);
}

static
VOID
CdCollectCtrlTargets(
    _In_ PCD_CONSOLE Console,
    _In_ ULONG GroupId,
    _Out_writes_to_(Max, *Count) PCD_PROCESS_REF Targets,
    _In_ ULONG Max,
    _Out_ PULONG Count)
{
    PLIST_ENTRY Entry;

    *Count = 0;
    for (Entry = CdProcessList.Flink; Entry != &CdProcessList && *Count < Max; Entry = Entry->Flink)
    {
        PCD_PROCESS Attached = CONTAINING_RECORD(Entry, CD_PROCESS, Entry);
        if (Attached->Console != Console || !Attached->CtrlRoutine)
            continue;
        if (GroupId && Attached->GroupId != GroupId)
            continue;
        ObReferenceObject(Attached->Process);
        Targets[*Count].Process = Attached->Process;
        Targets[*Count].Routine = Attached->CtrlRoutine;
        (*Count)++;
    }
}

static
ULONG
CdCountProcesses(
    _In_ PCD_CONSOLE Console)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = CdProcessList.Flink; Entry != &CdProcessList; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, CD_PROCESS, Entry)->Console == Console)
            Count++;
    }
    return Count;
}

static
VOID
CdStartCtrlThread(
    _In_ PEPROCESS Process,
    _In_ ULONGLONG Routine,
    _In_ ULONG Event)
{
    HANDLE ProcessHandle, ThreadHandle;
    NTSTATUS Status;

    Status = ObOpenObjectByPointer(Process, OBJ_KERNEL_HANDLE, NULL, PROCESS_ALL_ACCESS,
                                   *PsProcessType, KernelMode, &ProcessHandle);
    if (!NT_SUCCESS(Status))
        return;
    Status = RtlCreateUserThread(ProcessHandle, NULL, FALSE, 0, 0, 0,
                                 (PVOID)(ULONG_PTR)Routine, ULongToPtr(Event),
                                 &ThreadHandle, NULL);
    if (NT_SUCCESS(Status))
        ZwClose(ThreadHandle);
    else
        DPRINT1("Console control event %lu not delivered: 0x%08lx\n", Event, Status);
    ZwClose(ProcessHandle);
}

static
NTSTATUS
CdPropagateCtrl(
    _In_ PCD_CONSOLE Console,
    _In_ ULONG Event,
    _In_ ULONG GroupId,
    _In_ KIRQL OldIrql)
{
    PCD_PROCESS_REF Targets;
    ULONG Count, Max, Index;

    Max = CdCountProcesses(Console);
    if (!Max)
    {
        ExReleaseSpinLockShared(&CdLock, OldIrql);
        return STATUS_SUCCESS;
    }
    Targets = ExAllocatePoolWithTag(NonPagedPool, Max * sizeof(*Targets), CD_TAG);
    if (!Targets)
    {
        ExReleaseSpinLockShared(&CdLock, OldIrql);
        return STATUS_NO_MEMORY;
    }
    CdCollectCtrlTargets(Console, GroupId, Targets, Max, &Count);
    ExReleaseSpinLockShared(&CdLock, OldIrql);

    for (Index = 0; Index < Count; Index++)
    {
        CdStartCtrlThread(Targets[Index].Process, Targets[Index].Routine, Event);
        ObDereferenceObject(Targets[Index].Process);
    }
    ExFreePoolWithTag(Targets, CD_TAG);
    return STATUS_SUCCESS;
}

static
NTSTATUS
CdGetProcessList(
    _In_ PCD_CONSOLE Console,
    _Out_writes_bytes_(OutLength) PVOID Buffer,
    _In_ ULONG OutLength,
    _Out_ PULONG_PTR Information)
{
    PULONG List = Buffer;
    PLIST_ENTRY Entry;
    ULONG Count;

    *Information = 0;
    if (OutLength < sizeof(ULONG))
        return STATUS_INVALID_PARAMETER;

    Count = CdCountProcesses(Console);
    if (Count * sizeof(ULONG) > OutLength)
    {
        List[0] = Count;
        *Information = sizeof(ULONG);
        return STATUS_BUFFER_OVERFLOW;
    }

    Count = 0;
    for (Entry = CdProcessList.Flink; Entry != &CdProcessList; Entry = Entry->Flink)
    {
        PCD_PROCESS Attached = CONTAINING_RECORD(Entry, CD_PROCESS, Entry);
        if (Attached->Console == Console)
            List[Count++] = HandleToULong(PsGetProcessId(Attached->Process));
    }
    *Information = Count * sizeof(ULONG);
    return STATUS_SUCCESS;
}

static
NTSTATUS
CdConsoleIoctl(
    _In_ PCD_FILE File,
    _In_ PCD_CONSOLE Console,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack,
    _In_ KIRQL OldIrql,
    _Out_ PBOOLEAN Unlocked)
{
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;

    *Unlocked = FALSE;

    switch (Code)
    {
        case IOCTL_CONDRV_CTRL_EVENT:
        {
            PCD_CTRL_EVENT Event = Irp->AssociatedIrp.SystemBuffer;
            PCD_PROCESS Caller;
            ULONG EventType, GroupId;
            NTSTATUS Status;
            BOOLEAN Queued = FALSE;

            if (InLength != sizeof(*Event))
                return STATUS_INVALID_PARAMETER;
            EventType = Event->Event;
            if (EventType != CD_CTRL_C_EVENT && EventType != CD_CTRL_BREAK_EVENT)
                return STATUS_NOT_IMPLEMENTED;
            Caller = CdFindProcess(PsGetCurrentProcess());
            GroupId = Event->GroupId ? Event->GroupId : (Caller ? Caller->GroupId : 0);
            if (!GroupId)
                return STATUS_INVALID_PARAMETER;
            /* TODO: whether a Ctrl+C sent to an explicit process group also ends the server's pending line read */
            if (EventType == CD_CTRL_C_EVENT && !Event->GroupId && Console->Server)
            {
                /* The server ends its pending line read and completes the request; Event may be gone after this */
                KeAcquireSpinLockAtDpcLevel(&Console->Lock);
                Queued = (CdQueueIrp(Console->Server, File, Irp, Code, 0, Event, InLength, 0) == STATUS_PENDING);
                KeReleaseSpinLockFromDpcLevel(&Console->Lock);
            }
            *Unlocked = TRUE;
            Status = CdPropagateCtrl(Console, EventType, GroupId, OldIrql);
            return Queued ? STATUS_PENDING : Status;
        }

        case IOCTL_CONDRV_GET_PROCESS_LIST:
            return CdGetProcessList(Console, Irp->AssociatedIrp.SystemBuffer, OutLength,
                                    &Irp->IoStatus.Information);

        case IOCTL_CONDRV_WRITE_CONSOLE:
        case IOCTL_CONDRV_WRITE_FILE:
            return STATUS_INVALID_HANDLE;

        default:
        {
            NTSTATUS Status;

            if (!Console->Server || DEVICE_TYPE_FROM_CTL_CODE(Code) != FILE_DEVICE_CONSOLE ||
                METHOD_FROM_CTL_CODE(Code) != METHOD_BUFFERED)
            {
                return STATUS_INVALID_HANDLE;
            }
            KeAcquireSpinLockAtDpcLevel(&Console->Lock);
            Status = CdQueueIrp(Console->Server, File, Irp, Code, 0,
                                Irp->AssociatedIrp.SystemBuffer, InLength, OutLength);
            KeReleaseSpinLockFromDpcLevel(&Console->Lock);
            return Status;
        }
    }
}

static
NTSTATUS
CdScreenIoctl(
    _In_ PCD_FILE File,
    _In_ PCD_SCREEN Screen,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    PCD_CONSOLE Console = Screen->Console;
    NTSTATUS Status;

    if (!Console || !Console->Server || DEVICE_TYPE_FROM_CTL_CODE(Code) != FILE_DEVICE_CONSOLE ||
        METHOD_FROM_CTL_CODE(Code) != METHOD_BUFFERED || CdIsBlockingRead(Code))
    {
        return STATUS_INVALID_HANDLE;
    }
    KeAcquireSpinLockAtDpcLevel(&Console->Lock);
    Status = CdQueueIrp(Console->Server, File, Irp, Code, Screen->Id,
                        Irp->AssociatedIrp.SystemBuffer,
                        Stack->Parameters.DeviceIoControl.InputBufferLength,
                        Stack->Parameters.DeviceIoControl.OutputBufferLength);
    KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    return Status;
}

static
NTSTATUS
CdServerGetNext(
    _In_ PCD_SERVER Server,
    _Inout_ PUCHAR Buffer,
    _In_ ULONG InLength,
    _In_ ULONG OutLength,
    _Out_ PULONG_PTR Information)
{
    CONDRV_NEXT_REQUEST_PARAMS Params;
    CONDRV_NEXT_REQUEST_REPLY Reply;
    PCD_REQUEST Request = NULL;
    PCD_CONSOLE Console;
    ULONG Releases = 0;
    CD_DEFERRED Deferred;
    KIRQL OldIrql;

    ASSERT(Server->Legacy && !Server->Windows);
    *Information = 0;
    if (InLength < sizeof(Params) || OutLength < sizeof(Reply))
        return STATUS_INVALID_PARAMETER;

    RtlCopyMemory(&Params, Buffer, sizeof(Params));
    RtlZeroMemory(&Reply, sizeof(Reply));
    CdInitDeferred(&Deferred);

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    Console = Server->Console;
    if (!Console)
    {
        CdUpdateServerEvent(Server);
        ExReleaseSpinLockShared(&CdLock, OldIrql);
        return STATUS_INVALID_HANDLE;
    }
    KeAcquireSpinLockAtDpcLevel(&Console->Lock);

    CdSignalConsole(Console, Params.Signal != 0);

    if (Params.Read)
    {
        if (IsListEmpty(&Server->ReadQueue))
        {
            CdUpdateServerEvent(Server);
            KeReleaseSpinLockFromDpcLevel(&Console->Lock);
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            return STATUS_INVALID_HANDLE;
        }
        Request = CONTAINING_RECORD(RemoveHeadList(&Server->ReadQueue), CD_REQUEST, Entry);
        while (!IsListEmpty(&Server->ReadQueue))
            InsertTailList(&Server->Queue, RemoveHeadList(&Server->ReadQueue));
    }
    else if (Server->Busy)
    {
        Request = CONTAINING_RECORD(RemoveHeadList(&Server->Queue), CD_REQUEST, Entry);
    }

    if (Request)
    {
        if (Request->Input)
        {
            ASSERT(Params.Read);
            ASSERT(Request->Delivered);
            CdReleaseInput(Server, Request->Input);
        }
        CdReplyRequest(Request, (NTSTATUS)Params.Status, Buffer + sizeof(Params),
                       InLength - sizeof(Params), &Deferred);
        if (Params.Read)
        {
            CdUpdateServerEvent(Server);
            KeReleaseSpinLockFromDpcLevel(&Console->Lock);
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            RtlCopyMemory(Buffer, &Reply, sizeof(Reply));
            *Information = sizeof(Reply);
            CdRunDeferred(&Deferred);
            return STATUS_SUCCESS;
        }
        Server->Busy = FALSE;
    }

    if (!IsListEmpty(&Server->Queue) && !IsListEmpty(&Server->ReadQueue))
    {
        Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);
        if (CdIsBlockingRead(Request->Code))
        {
            PLIST_ENTRY Entry = Server->Queue.Flink;

            while (Entry != &Server->Queue)
            {
                PLIST_ENTRY Next = Entry->Flink;

                Request = CONTAINING_RECORD(Entry, CD_REQUEST, Entry);
                if (CdIsBlockingRead(Request->Code))
                {
                    RemoveEntryList(Entry);
                    InsertTailList(&Server->ReadQueue, Entry);
                }
                Entry = Next;
            }
        }
    }

    *Information = sizeof(Reply);
    if (!IsListEmpty(&Server->Queue))
    {
        Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);
        if (OutLength - sizeof(Reply) >= Request->InSize)
        {
            Reply.Status = STATUS_SUCCESS;
            Reply.Code = Request->Code;
            Reply.Output = Request->Output;
            if (Request->Input && (Params.Reserved & CONDRV_NEXT_REQUEST_INPUT_ID))
            {
                ASSERT(!Reply.Output);
                ASSERT(CdIsBlockingRead(Request->Code));
                Reply.Output = Request->Input->Id;
                Request->Input->Close.Output = Reply.Output;
            }
            Reply.OutSize = Request->OutSize;
            if (Request->InSize)
                RtlCopyMemory(Buffer + sizeof(Reply), Request->InData, Request->InSize);
            *Information = sizeof(Reply) + Request->InSize;
            Request->InData = NULL;
            Request->Delivered = TRUE;
            Server->DeliveredProcessId = Request->ProcessId;
            if (Request->Async)
            {
                PLIST_ENTRY Entry = Request->Entry.Flink;

                Server->PendingBytes -= sizeof(*Request) + Request->InSize;
                Releases = 1;
                while (Entry != &Server->Queue)
                {
                    PCD_REQUEST Next = CONTAINING_RECORD(Entry, CD_REQUEST, Entry);

                    if (!Next->Async || Next->Code != Request->Code || Next->Output != Request->Output ||
                        Next->InSize > OutLength - *Information)
                    {
                        break;
                    }
                    RtlCopyMemory(Buffer + *Information, Next->InData, Next->InSize);
                    *Information += Next->InSize;
                    Server->PendingBytes -= sizeof(*Next) + Next->InSize;
                    Entry = Entry->Flink;
                    RemoveEntryList(&Next->Entry);
                    CdFreeRequest(Next);
                    Releases++;
                }
            }
            if (CdIsBlockingRead(Request->Code))
            {
                RemoveEntryList(&Request->Entry);
                InsertTailList(&Server->ReadQueue, &Request->Entry);
            }
            else
            {
                Server->Busy = TRUE;
            }
        }
        else
        {
            Reply.Status = STATUS_BUFFER_OVERFLOW;
            Reply.OutSize = Request->InSize;
        }
    }
    else
    {
        Reply.Status = STATUS_PENDING;
    }

    CdUpdateServerEvent(Server);
    while (Releases && Console->RefCount > 2)
    {
        Console->RefCount--;
        Releases--;
    }
    KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    ExReleaseSpinLockShared(&CdLock, OldIrql);

    if (Releases)
    {
        OldIrql = ExAcquireSpinLockExclusive(&CdLock);
        while (Releases--)
            CdDereferenceConsole(Console, &Deferred);
        ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    }

    RtlCopyMemory(Buffer, &Reply, sizeof(Reply));
    CdRunDeferred(&Deferred);
    return STATUS_SUCCESS;
}

static
NTSTATUS
CdWaitFastRequest(
    _Inout_ PCD_REQUEST *Request,
    _In_ PCD_CONSOLE Console)
{
    LARGE_INTEGER Timeout;
    KIRQL OldIrql;

    KeEnterCriticalRegion();
    for (;;)
    {
        Timeout.QuadPart = -10000000LL;
        if (KeWaitForSingleObject(&(*Request)->Done, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS)
            break;
        if (!PsIsThreadTerminating(PsGetCurrentThread()))
            continue;
        OldIrql = ExAcquireSpinLockShared(&CdLock);
        if (KeReadStateEvent(&(*Request)->Done))
        {
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            break;
        }
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        if (KeReadStateEvent(&(*Request)->Done))
        {
            KeReleaseSpinLockFromDpcLevel(&Console->Lock);
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            break;
        }
        if ((*Request)->Delivered)
        {
            (*Request)->Abandoned = TRUE;
        }
        else
        {
            RemoveEntryList(&(*Request)->Entry);
            CdFreeRequest(*Request);
        }
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
        ExReleaseSpinLockShared(&CdLock, OldIrql);
        *Request = NULL;
        KeLeaveCriticalRegion();
        return STATUS_THREAD_IS_TERMINATING;
    }
    KeLeaveCriticalRegion();
    return (*Request)->Status;
}

static
NTSTATUS
CdCallServer(
    _In_ PCD_CONSOLE Console,
    _In_ ULONG Code,
    _In_ ULONG_PTR Process,
    _In_ ULONG_PTR Object,
    _In_reads_bytes_opt_(InSize) PVOID InData,
    _In_ ULONG InSize,
    _Out_writes_bytes_opt_(OutSize) PVOID OutData,
    _In_ ULONG OutSize,
    _Out_ PULONG_PTR Information)
{
    ULONG InSpace = ALIGN_UP_BY(InSize, sizeof(ULONGLONG));
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Queued = FALSE;
    PCD_REQUEST Request;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Code == CD_IO_CONNECT || Code == CD_IO_CREATE_OBJECT || Code == IOCTL_CONDRV_ACTIVATE ||
           Code == IOCTL_CONDRV_PROCESS_ATTACHED);
    ASSERT(Console->RefCount > 0);

    *Information = 0;
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request) + InSpace + OutSize, CD_TAG);
    if (!Request)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Code = Code;
    Request->WinProcess = Process;
    Request->WinObject = Object;
    Request->ProcessId = PsGetCurrentProcessId();
    Request->InSize = InSize;
    Request->OutSize = OutSize;
    if (InSize)
    {
        Request->InData = Request + 1;
        RtlCopyMemory(Request->InData, InData, InSize);
    }
    if (OutSize)
    {
        Request->OutBuffer = (PUCHAR)(Request + 1) + InSpace;
        RtlZeroMemory(Request->OutBuffer, OutSize);
    }
    Request->Fast = TRUE;
    KeInitializeEvent(&Request->Done, NotificationEvent, FALSE);

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    KeAcquireSpinLockAtDpcLevel(&Console->Lock);
    if (!Console->Server || (Console->Server->Legacy != (Code == IOCTL_CONDRV_PROCESS_ATTACHED)) ||
        (!Console->Server->Windows && Code != CD_IO_CONNECT && Code != IOCTL_CONDRV_PROCESS_ATTACHED))
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else if (Console->Server->Windows && CdWinTranslated(Code) && (Status = CdWinPrepare(Request)) != STATUS_PENDING)
    {
        NOTHING;
    }
    else
    {
        Status = STATUS_SUCCESS;
        InsertTailList(&Console->Server->Queue, &Request->Entry);
        CdUpdateServerEvent(Console->Server);
        Queued = TRUE;
    }
    KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    ExReleaseSpinLockShared(&CdLock, OldIrql);

    if (!Queued)
    {
        CdFreeRequest(Request);
        return Status;
    }

    Status = CdWaitFastRequest(&Request, Console);
    if (Request)
    {
        if (NT_SUCCESS(Status))
        {
            *Information = Request->Information;
            if (OutSize)
                RtlCopyMemory(OutData, Request->OutBuffer, OutSize);
        }
        CdFreeRequest(Request);
    }
    return Status;
}

static
VOID
CdReleaseConsole(
    _In_ PCD_CONSOLE Console)
{
    CD_DEFERRED Deferred;
    KIRQL OldIrql;

    CdInitDeferred(&Deferred);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    CdDereferenceConsole(Console, &Deferred);
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);
}

static
VOID
CdNotifyLegacyAttach(
    _In_ PCD_CONSOLE Console)
{
    ULONG_PTR Information;

    CdCallServer(Console, IOCTL_CONDRV_PROCESS_ATTACHED, (ULONG_PTR)PsGetCurrentProcessId(),
                 (ULONG_PTR)PsGetCurrentThreadId(), NULL, 0, NULL, 0, &Information);
}

static
NTSTATUS
CdWinConnect(
    _In_ PCD_CONSOLE Console,
    _In_ PFILE_OBJECT Connection,
    _In_opt_ PCONDRV_CONNECT_MESSAGE Message)
{
    CD_CONNECTION_INFORMATION Information;
    PCD_PROCESS Attached;
    ULONG_PTR Size;
    NTSTATUS Status;
    KIRQL OldIrql;

    Status = CdCallServer(Console, CD_IO_CONNECT, (ULONG_PTR)PsGetCurrentProcessId(),
                          (ULONG_PTR)PsGetCurrentThreadId(), Message, Message ? sizeof(*Message) : 0,
                          &Information, sizeof(Information), &Size);
    if (!NT_SUCCESS(Status))
        return Status;

    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    Attached = CdFindProcess(PsGetCurrentProcess());
    if (Attached && Attached->Connection == Connection)
    {
        ASSERT(Attached->Console == Console);
        Attached->Cookie = Information.Process;
        Attached->InputCookie = Information.Input;
        Attached->OutputCookie = Information.Output;
    }
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
CdWinCreateObject(
    _In_ PCD_CONSOLE Console,
    _Inout_ PCD_FILE File,
    _In_ ULONG ObjectType,
    _In_ ULONG_PTR ProcessCookie,
    _In_ PIO_STACK_LOCATION Stack)
{
    CD_CREATE_OBJECT_INFORMATION Information;
    ACCESS_MASK Access;
    ULONG_PTR Cookie;
    NTSTATUS Status;

    ASSERT(Stack->Parameters.Create.SecurityContext);
    Information.ObjectType = ObjectType;
    /* Only the creator of a new screen buffer chooses how it is shared */
    Information.ShareMode = (ObjectType == CD_IO_OBJECT_NEW_OUTPUT) ? Stack->Parameters.Create.ShareAccess
                                                                    : FILE_SHARE_READ | FILE_SHARE_WRITE;
    Access = Stack->Parameters.Create.SecurityContext->DesiredAccess;
    Information.DesiredAccess = ((Access & (GENERIC_READ | FILE_READ_DATA)) ? GENERIC_READ : 0) |
                                ((Access & (GENERIC_WRITE | FILE_WRITE_DATA)) ? GENERIC_WRITE : 0);
    Status = CdCallServer(Console, CD_IO_CREATE_OBJECT, ProcessCookie, 0,
                          &Information, sizeof(Information), NULL, 0, &Cookie);
    if (NT_SUCCESS(Status))
    {
        File->Cookie = Cookie;
        File->ProcessCookie = ProcessCookie;
    }
    return Status;
}

static
PCD_REQUEST
CdWinFindPending(
    _In_ PCD_SERVER Server,
    _In_ const LUID *Identifier)
{
    ULONGLONG Id = ((ULONGLONG)(ULONG)Identifier->HighPart << 32) | Identifier->LowPart;
    PLIST_ENTRY Entry;

    for (Entry = Server->Pending.Flink; Entry != &Server->Pending; Entry = Entry->Flink)
    {
        PCD_REQUEST Request = CONTAINING_RECORD(Entry, CD_REQUEST, Entry);

        ASSERT(Request->Delivered);
        if (Request->Identifier == Id)
            return Request;
    }
    return NULL;
}

static
NTSTATUS
CdWinDeliver(
    _In_ PCD_SERVER Server,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    PCD_REQUEST Request = CONTAINING_RECORD(Server->Queue.Flink, CD_REQUEST, Entry);
    PCD_IO_DESCRIPTOR Descriptor = (PCD_IO_DESCRIPTOR)Buffer;
    PCD_WIN_STATE Win = Request->Win;
    ULONG Body;

    ASSERT(Server->Windows);
    ASSERT(!IsListEmpty(&Server->Queue));
    ASSERT(!Request->Delivered);
    ASSERT(CdWinSupported(Request->Code));
    ASSERT(!Win == !CdWinTranslated(Request->Code));

    *Information = 0;
    Body = Win ? Win->MsgSize : ((Request->Code == CD_IO_CREATE_OBJECT) ? Request->InSize : 0);
    if (Length < sizeof(*Descriptor) + Body)
        return STATUS_BUFFER_TOO_SMALL;

    RemoveEntryList(&Request->Entry);
    Request->Identifier = ++Server->NextId;
    Request->Delivered = TRUE;
    Server->DeliveredProcessId = Request->ProcessId;

    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->Identifier.LowPart = (ULONG)Request->Identifier;
    Descriptor->Identifier.HighPart = (LONG)(Request->Identifier >> 32);
    Descriptor->Process = Request->WinProcess;
    Descriptor->Object = Request->WinObject;
    if (Win)
    {
        Descriptor->Function = Win->Function;
        Descriptor->InputSize = Win->MsgSize + Win->InSize;
        Descriptor->OutputSize = Win->ApiSize + Win->OutPayload;
    }
    else
    {
        Descriptor->Function = Request->Code;
        Descriptor->InputSize = Request->InSize;
        Descriptor->OutputSize = Request->OutSize;
    }
    if (Body)
        RtlCopyMemory(Descriptor + 1, Win ? (PVOID)Win->Msg : Request->InData, Body);
    *Information = sizeof(*Descriptor) + Body;

    if (Request->Code == CD_IO_DISCONNECT)
        CdFreeRequest(Request);
    else
        InsertTailList(&Server->Pending, &Request->Entry);
    return STATUS_SUCCESS;
}

static
VOID
CdWinFinishTranslated(
    _In_ PCD_SERVER Server,
    _In_ PCD_REQUEST Request,
    _In_ const CD_IO_COMPLETE *Complete,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _Inout_ PCD_DEFERRED Deferred)
{
    PCD_WIN_STATE Win = Request->Win;
    NTSTATUS Status = Complete->IoStatus.Status;
    ULONG Offset = Complete->Write.Offset;
    ULONG Capacity = Win->ApiSize + Win->OutPayload;

    ASSERT(Request->Delivered);
    ASSERT(CdWinTranslated(Request->Code));
    if (Request->Abandoned || (!Request->Fast && !Request->Irp))
    {
        CdReplyRequest(Request, STATUS_CANCELLED, NULL, 0, Deferred);
        return;
    }
    if (NT_ERROR(Status) || Status == STATUS_PENDING)
    {
        CdReplyRequest(Request, Status, NULL, 0, Deferred);
        return;
    }
    if (Data && Offset < Capacity)
        RtlCopyMemory(Win->Out + Offset, Data, min(Size, Capacity - Offset));
    CdWinParse(Request, Win, Complete->IoStatus.Information);
    Win->Step++;
    Status = CdWinPrepare(Request);
    if (Status == STATUS_PENDING)
    {
        Request->Delivered = FALSE;
        InsertHeadList(&Server->Queue, &Request->Entry);
        return;
    }
    CdReplyRequest(Request, Status, Win->Reply, Win->ReplySize, Deferred);
}

static
VOID
CdWinFinish(
    _In_ PCD_SERVER Server,
    _In_ PCD_REQUEST Request,
    _In_ const CD_IO_COMPLETE *Complete,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _Inout_ PCD_DEFERRED Deferred)
{
    NTSTATUS Status = Complete->IoStatus.Status;
    ULONG Offset = Complete->Write.Offset;

    ASSERT(Request->Delivered);
    if (Request->Win)
    {
        CdWinFinishTranslated(Server, Request, Complete, Data, Size, Deferred);
        return;
    }
    switch (Request->Code)
    {
        case CD_IO_CONNECT:
        case CD_IO_CREATE_OBJECT:
            ASSERT(Request->Fast);
            if (!Request->Abandoned && !NT_ERROR(Status) && Data && Offset < Request->OutSize)
                RtlCopyMemory((PUCHAR)Request->OutBuffer + Offset, Data, min(Size, Request->OutSize - Offset));
            CdFinishFastRequest(Request, (Status == STATUS_PENDING) ? STATUS_INVALID_PARAMETER : Status,
                                Complete->IoStatus.Information);
            break;

        case CD_IO_CLOSE_OBJECT:
            ASSERT(!Request->Fast && !Request->Irp);
            CdFreeRequest(Request);
            break;

        default:
            ASSERT(FALSE);
            CdReplyRequest(Request, Status, NULL, 0, Deferred);
            break;
    }
}

static
NTSTATUS
CdWinComplete(
    _In_ PCD_SERVER Server,
    _In_ const CD_IO_COMPLETE *Complete,
    _In_ KPROCESSOR_MODE Mode)
{
    ULONG Size = Complete->Write.Size;
    PCD_REQUEST Request;
    CD_DEFERRED Deferred;
    PCD_CONSOLE Console;
    PVOID Data = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    if (Size > CD_IO_TRANSFER_LIMIT)
        return STATUS_INVALID_PARAMETER;
    if (Size)
    {
        Data = ExAllocatePoolWithTag(NonPagedPool, Size, CD_TAG);
        if (!Data)
            return STATUS_NO_MEMORY;
        _SEH2_TRY
        {
            if (Mode != KernelMode)
                ProbeForRead(Complete->Write.Data, Size, sizeof(UCHAR));
            RtlCopyMemory(Data, Complete->Write.Data, Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Data, CD_TAG);
            return Status;
        }
    }

    CdInitDeferred(&Deferred);
    OldIrql = ExAcquireSpinLockShared(&CdLock);
    Console = Server->Console;
    if (!Console)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        Request = CdWinFindPending(Server, &Complete->Identifier);
        if (!Request)
        {
            Status = STATUS_CANCELLED;
        }
        else
        {
            RemoveEntryList(&Request->Entry);
            CdWinFinish(Server, Request, Complete, Data, Size, &Deferred);
        }
        CdUpdateServerEvent(Server);
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    }
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);
    if (Data)
        ExFreePoolWithTag(Data, CD_TAG);
    return Status;
}

static
NTSTATUS
CdWinCompleteIo(
    _In_ PCD_SERVER Server,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputLength,
    _In_ KPROCESSOR_MODE Mode)
{
    CD_IO_COMPLETE Complete;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Server->Windows);
    if (InputLength < sizeof(Complete) || !InputBuffer)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(InputBuffer, sizeof(Complete), sizeof(UCHAR));
        RtlCopyMemory(&Complete, InputBuffer, sizeof(Complete));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    return CdWinComplete(Server, &Complete, Mode);
}

static
VOID
NTAPI
CdCancelReadIo(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ _IRQL_uses_cancel_ PIRP Irp)
{
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    if (Irp->Tail.Overlay.DriverContext[0])
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        Irp->Tail.Overlay.DriverContext[0] = NULL;
    }
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);

    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
NTSTATUS
CdWinReadIo(
    _In_ PCD_SERVER Server,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PCD_CONSOLE Console;
    PUCHAR Buffer;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (InLength)
    {
        CD_IO_COMPLETE Complete;

        if (InLength < sizeof(Complete))
            return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(&Complete, Irp->AssociatedIrp.SystemBuffer, sizeof(Complete));
        Status = CdWinComplete(Server, &Complete, Irp->RequestorMode);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (OutLength < sizeof(CD_IO_DESCRIPTOR) || !Irp->MdlAddress)
        return STATUS_INVALID_PARAMETER;
    Buffer = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    Console = Server->Console;
    if (!Console)
    {
        ExReleaseSpinLockShared(&CdLock, OldIrql);
        return STATUS_INVALID_HANDLE;
    }
    KeAcquireSpinLockAtDpcLevel(&Console->Lock);
    if (!IsListEmpty(&Server->Queue))
    {
        Status = CdWinDeliver(Server, Buffer, OutLength, &Irp->IoStatus.Information);
    }
    else if (Server->Disconnected)
    {
        Status = STATUS_PIPE_DISCONNECTED;
    }
    else
    {
        Irp->Tail.Overlay.DriverContext[0] = Server;
        Irp->Tail.Overlay.DriverContext[1] = NULL;
        Irp->Tail.Overlay.DriverContext[3] = Buffer;
        IoSetCancelRoutine(Irp, CdCancelReadIo);
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
        {
            Irp->Tail.Overlay.DriverContext[0] = NULL;
            Status = STATUS_CANCELLED;
        }
        else
        {
            IoMarkIrpPending(Irp);
            InsertTailList(&Server->ReadIoIrps, &Irp->Tail.Overlay.ListEntry);
            Status = STATUS_PENDING;
        }
    }
    KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    return Status;
}

static
VOID
NTAPI
CdWinPump(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PCD_SERVER Server = Context;
    PFILE_OBJECT FileObject = Server->FileObject;
    CD_DEFERRED Deferred;
    PCD_CONSOLE Console;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    ASSERT(Server->Windows);
    ASSERT(FileObject);
    CdInitDeferred(&Deferred);
    InterlockedExchange(&Server->PumpQueued, 0);

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    Console = Server->Console;
    if (Console)
    {
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        while (!IsListEmpty(&Server->Queue))
        {
            PIRP Irp = CdWinTakeReadIo(Server);
            ULONG Length;

            if (!Irp)
                break;
            Length = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
            Irp->IoStatus.Status = CdWinDeliver(Server, Irp->Tail.Overlay.DriverContext[3], Length,
                                                &Irp->IoStatus.Information);
            InsertTailList(&Deferred.Irps, &Irp->Tail.Overlay.ListEntry);
        }
        if (Server->Disconnected && IsListEmpty(&Server->Queue))
            CdWinFailReadIo(Server, &Deferred);
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    }
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);
    ObDereferenceObject(FileObject);
}

static
VOID
CdWinCopyInput(
    _In_ PCD_REQUEST Request,
    _In_ ULONG Position,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    PCD_WIN_STATE Win = Request->Win;
    ULONG Header = Win ? Win->MsgSize : 0;
    PUCHAR Payload = (PUCHAR)Request->InData + (Win ? Win->InOffset : 0);

    ASSERT(Position + Length <= Header + (Win ? Win->InSize : Request->InSize));
    if (Position < Header)
    {
        ULONG Part = min(Length, Header - Position);

        RtlCopyMemory(Buffer, Win->Msg + Position, Part);
        Buffer += Part;
        Length -= Part;
        Position = Header;
    }
    if (Length)
        RtlCopyMemory(Buffer, Payload + (Position - Header), Length);
}

static
NTSTATUS
CdWinTransfer(
    _In_ PCD_SERVER Server,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputLength,
    _In_ KPROCESSOR_MODE Mode,
    _In_ BOOLEAN ToClient,
    _Out_ PULONG_PTR Information)
{
    CD_IO_OPERATION Operation;
    PUCHAR Temp = NULL;
    PCD_REQUEST Request;
    PCD_CONSOLE Console;
    ULONG Copied = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Server->Windows);
    *Information = 0;
    if (InputLength < sizeof(Operation) || !InputBuffer)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(InputBuffer, sizeof(Operation), sizeof(UCHAR));
        RtlCopyMemory(&Operation, InputBuffer, sizeof(Operation));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Operation.Buffer.Size > CD_IO_TRANSFER_LIMIT)
        return STATUS_INVALID_PARAMETER;
    if (Operation.Buffer.Size)
    {
        Temp = ExAllocatePoolWithTag(NonPagedPool, Operation.Buffer.Size, CD_TAG);
        if (!Temp)
            return STATUS_NO_MEMORY;
        if (ToClient)
        {
            _SEH2_TRY
            {
                if (Mode != KernelMode)
                    ProbeForRead(Operation.Buffer.Data, Operation.Buffer.Size, sizeof(UCHAR));
                RtlCopyMemory(Temp, Operation.Buffer.Data, Operation.Buffer.Size);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (!NT_SUCCESS(Status))
            {
                ExFreePoolWithTag(Temp, CD_TAG);
                return Status;
            }
        }
    }

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    Console = Server->Console;
    if (!Console)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        Request = CdWinFindPending(Server, &Operation.Identifier);
        if (!Request || (Request->InSize && !Request->InData))
        {
            Status = STATUS_CANCELLED;
        }
        else if (ToClient)
        {
            PCD_WIN_STATE Win = Request->Win;
            ULONG Capacity = Win ? Win->ApiSize + Win->OutPayload : 0;

            if (Operation.Buffer.Offset > Capacity || Operation.Buffer.Size > Capacity - Operation.Buffer.Offset)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else
            {
                Copied = Operation.Buffer.Size;
                if (Copied)
                    RtlCopyMemory(Win->Out + Operation.Buffer.Offset, Temp, Copied);
            }
        }
        else
        {
            PCD_WIN_STATE Win = Request->Win;
            ULONG Total = Win ? Win->MsgSize + Win->InSize : Request->InSize;
            ULONG Position = Operation.Buffer.Offset;

            if (Position > Total)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else
            {
                Copied = min(Operation.Buffer.Size, Total - Position);
                if (Copied)
                    CdWinCopyInput(Request, Position, Temp, Copied);
            }
        }
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    }
    ExReleaseSpinLockShared(&CdLock, OldIrql);

    if (NT_SUCCESS(Status) && Copied && !ToClient)
    {
        _SEH2_TRY
        {
            if (Mode != KernelMode)
                ProbeForWrite(Operation.Buffer.Data, Copied, sizeof(UCHAR));
            RtlCopyMemory(Operation.Buffer.Data, Temp, Copied);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    if (Temp)
        ExFreePoolWithTag(Temp, CD_TAG);
    if (NT_SUCCESS(Status))
        *Information = Copied;
    return Status;
}

static
BOOLEAN
CdQueueHasLegacy(
    _In_ PCD_SERVER Server)
{
    PLIST_ENTRY Entry;

    for (Entry = Server->Queue.Flink; Entry != &Server->Queue; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, CD_REQUEST, Entry)->Code != CD_IO_CONNECT)
            return TRUE;
    }
    return FALSE;
}

static
NTSTATUS
CdWinStartServer(
    _In_ PCD_SERVER Server,
    _In_ PIO_STACK_LOCATION Stack,
    _In_opt_ PKEVENT Event)
{
    PIO_WORKITEM WorkItem = NULL;
    CD_DEFERRED Deferred;
    BOOLEAN Created;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Server->WorkItem)
    {
        WorkItem = IoAllocateWorkItem(Stack->DeviceObject);
        if (!WorkItem)
        {
            if (Event)
                ObDereferenceObject(Event);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    CdInitDeferred(&Deferred);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    Created = !Server->Console;
    ASSERT(!Created || !Server->ConsoleRef);
    if (Server->Legacy || (!Server->Windows && CdQueueHasLegacy(Server)))
    {
        Status = STATUS_INVALID_DEVICE_STATE;
    }
    else if (!Server->Console && !CdCreateConsole(Server))
    {
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        if (!Server->WorkItem)
        {
            Server->WorkItem = WorkItem;
            WorkItem = NULL;
        }
        if (!Server->ConsoleRef)
        {
            if (!Created)
                Server->Console->RefCount++;
            Server->ConsoleRef = TRUE;
        }

        ASSERT(!Server->FileObject || Server->FileObject == Stack->FileObject);
        if (!Server->Windows)
            InterlockedAnd((PLONG)&Stack->FileObject->Flags, ~(LONG)FO_SKIP_SET_EVENT);
        Server->Windows = TRUE;
        CdDropTitles(Server);
        Server->Process = PsGetCurrentProcess();
        if (Event)
        {
            PKEVENT Old = Server->InputAvailable;

            /* TODO: reflect the input available event in the waits of the console input handles */
            Server->InputAvailable = Event;
            Event = Old;
        }
        CdUpdateServerEvent(Server);
    }
    ASSERT(!NT_SUCCESS(Status) || (Server->Windows && !Server->Legacy && Server->Console && Server->ConsoleRef));
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);
    if (Event)
        ObDereferenceObject(Event);
    if (WorkItem)
        IoFreeWorkItem(WorkItem);
    return Status;
}

static
NTSTATUS
CdWinSetInformation(
    _In_ PCD_SERVER Server,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    CD_IO_SERVER_INFORMATION Information;
    PKEVENT Event;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(Information))
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Stack->Parameters.DeviceIoControl.Type3InputBuffer, sizeof(Information), sizeof(UCHAR));
        RtlCopyMemory(&Information, Stack->Parameters.DeviceIoControl.Type3InputBuffer, sizeof(Information));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(Information.InputAvailableEvent, EVENT_MODIFY_STATE, *ExEventObjectType,
                                       Irp->RequestorMode, (PVOID*)&Event, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    return CdWinStartServer(Server, Stack, Event);
}

static
BOOLEAN
CdIsWinServerCode(
    _In_ ULONG Code)
{
    switch (Code)
    {
        case IOCTL_CONDRV_SERVER_SET_INFORMATION:
        case IOCTL_CONDRV_SERVER_READ_IO:
        case IOCTL_CONDRV_SERVER_COMPLETE_IO:
        case IOCTL_CONDRV_SERVER_READ_INPUT:
        case IOCTL_CONDRV_SERVER_WRITE_OUTPUT:
            return TRUE;
        default:
            return FALSE;
    }
}

static
VOID
CdStartLegacyServer(
    _In_ PCD_SERVER Server)
{
    PLIST_ENTRY Entry, Next;
    KIRQL OldIrql;

    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    if (!Server->Windows && !Server->Legacy)
    {
        Server->Legacy = TRUE;
        for (Entry = Server->Queue.Flink; Entry != &Server->Queue; Entry = Next)
        {
            PCD_REQUEST Request = CONTAINING_RECORD(Entry, CD_REQUEST, Entry);

            Next = Entry->Flink;
            if (Request->Code != CD_IO_CONNECT)
                continue;
            ASSERT(Request->Fast);
            ASSERT(!Request->Delivered);
            Request->Code = IOCTL_CONDRV_PROCESS_ATTACHED;
            Request->InSize = 0;
            Request->OutSize = 0;
        }
        CdQueueTitle(Server);
        CdUpdateServerEvent(Server);
    }
    ASSERT(Server->Windows != Server->Legacy);
    ASSERT(IsListEmpty(&Server->Titles));
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
}

static
NTSTATUS
CdEndClientTask(
    _In_ PCD_SERVER Server,
    _In_ PCONDRV_END_TASK EndTask)
{
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    ULONGLONG Routine = 0;
    PEPROCESS Process;
    PCD_PROCESS Target;
    KIRQL OldIrql;

    PAGED_CODE();

    if (EndTask->Event < CD_CTRL_C_EVENT || EndTask->Event > CD_CTRL_SHUTDOWN_EVENT)
        return STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(PsLookupProcessByProcessId(ULongToHandle(EndTask->ProcessId), &Process)))
        return STATUS_UNSUCCESSFUL;
    OldIrql = ExAcquireSpinLockShared(&CdLock);
    Target = CdFindProcess(Process);
    if (Target && Server->Console && Target->Console == Server->Console)
    {
        ASSERT(Server->Console->Server == Server);
        Routine = Target->CtrlRoutine;
        Status = STATUS_SUCCESS;
    }
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    if (Routine)
        CdStartCtrlThread(Process, Routine, EndTask->Event);
    ObDereferenceObject(Process);
    return Status;
}

static
NTSTATUS
CdServerIoctl(
    _In_ PCD_SERVER Server,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (!Server->Windows && !Server->Legacy && !CdIsWinServerCode(Code))
        CdStartLegacyServer(Server);

    switch (Code)
    {
        case IOCTL_CONDRV_SERVER_SET_INFORMATION:
            return CdWinSetInformation(Server, Irp, Stack);

        case IOCTL_CONDRV_SERVER_READ_IO:
            if (Server->Legacy)
                return STATUS_INVALID_DEVICE_REQUEST;
            if (!Server->Windows)
            {
                Status = CdWinStartServer(Server, Stack, NULL);
                if (!NT_SUCCESS(Status))
                    return Status;
            }
            return CdWinReadIo(Server, Irp, Stack);

        case IOCTL_CONDRV_SERVER_COMPLETE_IO:
            if (!Server->Windows)
                return STATUS_INVALID_DEVICE_REQUEST;
            return CdWinCompleteIo(Server, Stack->Parameters.DeviceIoControl.Type3InputBuffer,
                                   Stack->Parameters.DeviceIoControl.InputBufferLength, Irp->RequestorMode);

        case IOCTL_CONDRV_SERVER_READ_INPUT:
        case IOCTL_CONDRV_SERVER_WRITE_OUTPUT:
            if (!Server->Windows)
                return STATUS_INVALID_DEVICE_REQUEST;
            return CdWinTransfer(Server, Stack->Parameters.DeviceIoControl.Type3InputBuffer,
                                 Stack->Parameters.DeviceIoControl.InputBufferLength, Irp->RequestorMode,
                                 Code == IOCTL_CONDRV_SERVER_WRITE_OUTPUT, &Irp->IoStatus.Information);

        case IOCTL_CONDRV_GET_NEXT_REQUEST:
            if (Server->Windows)
                return STATUS_INVALID_DEVICE_REQUEST;
            return CdServerGetNext(Server, Irp->AssociatedIrp.SystemBuffer,
                                   Stack->Parameters.DeviceIoControl.InputBufferLength,
                                   Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                   &Irp->IoStatus.Information);

        case IOCTL_CONDRV_CTRL_EVENT:
        {
            PCD_CTRL_EVENT Event = Irp->AssociatedIrp.SystemBuffer;

            if (Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*Event))
                return STATUS_INVALID_PARAMETER;
            if (Event->Event < CD_CTRL_C_EVENT || Event->Event > CD_CTRL_SHUTDOWN_EVENT)
                return STATUS_INVALID_PARAMETER;
            OldIrql = ExAcquireSpinLockShared(&CdLock);
            if (!Server->Console)
            {
                ExReleaseSpinLockShared(&CdLock, OldIrql);
                return STATUS_INVALID_HANDLE;
            }
            return CdPropagateCtrl(Server->Console, Event->Event, Event->GroupId, OldIrql);
        }

        case IOCTL_CONDRV_END_TASK:
            if (Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(CONDRV_END_TASK))
                return STATUS_INVALID_PARAMETER;
            return CdEndClientTask(Server, Irp->AssociatedIrp.SystemBuffer);

        case IOCTL_CONDRV_SETUP_INPUT:
            return STATUS_NOT_SUPPORTED;

        case IOCTL_CONDRV_GET_CLIENT_PROCESS:
        {
            PULONG ProcessId = Irp->AssociatedIrp.SystemBuffer;

            if (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*ProcessId))
                return STATUS_INVALID_PARAMETER;
            OldIrql = ExAcquireSpinLockShared(&CdLock);
            *ProcessId = HandleToULong(Server->DeliveredProcessId);
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            Irp->IoStatus.Information = sizeof(*ProcessId);
            return STATUS_SUCCESS;
        }

        case IOCTL_CONDRV_GET_PROCESS_LIST:
        {
            NTSTATUS Status;

            OldIrql = ExAcquireSpinLockShared(&CdLock);
            if (!Server->Console)
                Status = STATUS_INVALID_HANDLE;
            else
                Status = CdGetProcessList(Server->Console, Irp->AssociatedIrp.SystemBuffer,
                                          Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                          &Irp->IoStatus.Information);
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            return Status;
        }

        default:
            return STATUS_INVALID_HANDLE;
    }
}

static
NTSTATUS
CdCheckBindAccess(
    _In_ PEPROCESS Process,
    _In_ KPROCESSOR_MODE RequestorMode)
{
    HANDLE ProcessHandle;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Process);

    if (RequestorMode == KernelMode)
        return STATUS_SUCCESS;

    Status = ObOpenObjectByPointer(Process, 0, NULL, PROCESS_DUP_HANDLE, *PsProcessType, UserMode, &ProcessHandle);
    if (!NT_SUCCESS(Status))
        return STATUS_ACCESS_DENIED;
    ZwClose(ProcessHandle);
    return STATUS_SUCCESS;
}

static
NTSTATUS
CdConnectionIoctl(
    _In_ PFILE_OBJECT FileObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG InLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    PCD_PROCESS Attached, Target;
    PCD_CONSOLE WinConsole = NULL;
    PCD_CONSOLE LegacyConsole = NULL;
    PEPROCESS Process;
    NTSTATUS Status;
    KIRQL OldIrql;

    switch (Code)
    {
        case IOCTL_CONDRV_BIND_PID:
        {
            ULONG Pid;

            if (InLength != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            Pid = *(PULONG)Irp->AssociatedIrp.SystemBuffer;
            if (Pid == CD_ATTACH_PARENT_PROCESS)
                Pid = HandleToULong(PsGetProcessInheritedFromUniqueProcessId(PsGetCurrentProcess()));
            Status = PsLookupProcessByProcessId(ULongToHandle(Pid), &Process);
            if (!NT_SUCCESS(Status))
                return STATUS_INVALID_PARAMETER;

            ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
            Status = CdCheckBindAccess(Process, Irp->RequestorMode);
            if (!NT_SUCCESS(Status))
            {
                ObDereferenceObject(Process);
                return Status;
            }

            OldIrql = ExAcquireSpinLockExclusive(&CdLock);
            if (CdFindProcess(PsGetCurrentProcess()))
            {
                Status = STATUS_INVALID_HANDLE;
            }
            else
            {
                Target = CdFindProcess(Process);
                if (Target)
                    Status = CdAttachProcess(PsGetCurrentProcess(), Target->Console, FileObject);
                else
                    Status = STATUS_INVALID_HANDLE;
                if (NT_SUCCESS(Status) && Target->Console->Server && Target->Console->Server->Windows)
                {
                    WinConsole = Target->Console;
                    WinConsole->RefCount++;
                }
                else if (NT_SUCCESS(Status) && Target->Console->Server && Target->Console->Server->Legacy)
                {
                    LegacyConsole = Target->Console;
                    LegacyConsole->RefCount++;
                }
            }
            ExReleaseSpinLockExclusive(&CdLock, OldIrql);
            ObDereferenceObject(Process);
            if (LegacyConsole)
            {
                CdNotifyLegacyAttach(LegacyConsole);
                CdReleaseConsole(LegacyConsole);
            }
            if (WinConsole)
            {
                Status = CdWinConnect(WinConsole, FileObject, ((PCD_FILE)FileObject->FsContext)->ConnectMessage);
                CdReleaseConsole(WinConsole);
                if (!NT_SUCCESS(Status))
                {
                    CD_DEFERRED Deferred;

                    CdInitDeferred(&Deferred);
                    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
                    CdDetachConnection(FileObject, &Deferred);
                    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
                    CdRunDeferred(&Deferred);
                }
            }
            return Status;
        }

        case IOCTL_CONDRV_END_TASK:
        {
            PCONDRV_END_TASK EndTask = Irp->AssociatedIrp.SystemBuffer;
            ULONGLONG Routine = 0;
            ULONG Event;

            if (InLength != sizeof(*EndTask))
                return STATUS_INVALID_PARAMETER;
            Event = EndTask->Event;
            if (!EndTask->ProcessId)
                return STATUS_INVALID_HANDLE;
            Status = PsLookupProcessByProcessId(ULongToHandle(EndTask->ProcessId), &Process);
            if (!NT_SUCCESS(Status))
                return STATUS_UNSUCCESSFUL;
            if (PsGetProcessExitStatus(Process) != STATUS_PENDING)
            {
                ObDereferenceObject(Process);
                return STATUS_UNSUCCESSFUL;
            }
            OldIrql = ExAcquireSpinLockShared(&CdLock);
            Target = CdFindProcess(Process);
            if (Target && Target->Console->Server && Target->Console->Server->Windows &&
                Target->Console->Server->Process == PsGetCurrentProcess())
            {
                Routine = Target->CtrlRoutine;
            }
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            /* TODO: end the process when its close, logoff or shutdown handlers do not return */
            if (Routine)
                CdStartCtrlThread(Process, Routine, Event);
            ObDereferenceObject(Process);
            return STATUS_SUCCESS;
        }

        case IOCTL_CONDRV_SET_CTRL_ROUTINE:
        {
            PCONDRV_CTRL_ROUTINE Ctrl = Irp->AssociatedIrp.SystemBuffer;

            if (InLength != sizeof(*Ctrl))
                return STATUS_INVALID_PARAMETER;
            OldIrql = ExAcquireSpinLockExclusive(&CdLock);
            Attached = CdFindProcess(PsGetCurrentProcess());
            if (Attached)
            {
                Attached->CtrlRoutine = Ctrl->Routine;
                Attached->GroupId = Ctrl->GroupId;
                Status = STATUS_SUCCESS;
            }
            else
            {
                Status = STATUS_INVALID_HANDLE;
            }
            ExReleaseSpinLockExclusive(&CdLock, OldIrql);
            return Status;
        }

        case IOCTL_CONDRV_CLIENT_REQUEST:
        {
            PCONDRV_CLIENT_REQUEST Header = Irp->AssociatedIrp.SystemBuffer;
            PFILE_OBJECT Target;

            if (InLength < sizeof(*Header))
                return STATUS_INVALID_PARAMETER;
            Status = ObReferenceObjectByHandle(UlongToHandle(Header->Handle),
                                               (ACCESS_MASK)((Header->Code >> 14) & 3),
                                               *IoFileObjectType,
                                               Irp->RequestorMode,
                                               (PVOID*)&Target,
                                               NULL);
            if (!NT_SUCCESS(Status))
                return Status;
            /* Only the fast I/O routine serves the request; a console file falls back to its own IOCTL */
            if (IoGetRelatedDeviceObject(Target) != Stack->DeviceObject || !Target->FsContext)
                Status = STATUS_INVALID_HANDLE;
            else
                Status = STATUS_NOT_SUPPORTED;
            ObDereferenceObject(Target);
            return Status;
        }

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static
NTSTATUS
CdCompleteDispatch(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Status;
        if (NT_ERROR(Status))
            Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    return Status;
}

static
BOOLEAN
CdNameIs(
    _In_ PCUNICODE_STRING Name,
    _In_ PCUNICODE_STRING Expected)
{
    return RtlEqualUnicodeString(Name, Expected, TRUE);
}

static
PCUNICODE_STRING
CdClassifyName(
    _In_ PCUNICODE_STRING Name)
{
    static const PCUNICODE_STRING Names[] =
    {
        &CdNameServer, &CdNameConnection, &CdNameInput, &CdNameOutput, &CdNameCurrentIn, &CdNameCurrentOut,
        &CdNameScreenBuffer, &CdNameConsole, &CdNameRoot, &CdNameReference, &CdNameRelReference, &CdNameRelConnection
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Names); Index++)
    {
        if (CdNameIs(Name, Names[Index]))
            return Names[Index];
    }
    return NULL;
}

static
VOID
CdReleaseFile(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PCD_FILE File,
    _Inout_ PCD_DEFERRED Deferred);

static
VOID
CdFreeFile(
    _In_ PCD_FILE File)
{
    ASSERT(!File->Input);
    if (File->ConnectMessage)
        ExFreePoolWithTag(File->ConnectMessage, CD_TAG);
    ExFreePoolWithTag(File, CD_TAG);
}

static
NTSTATUS
CdCaptureConnectMessage(
    _In_reads_bytes_(Length) PFILE_FULL_EA_INFORMATION Ea,
    _In_ ULONG Length,
    _Outptr_result_maybenull_ PCONDRV_CONNECT_MESSAGE *Message)
{
    static const CHAR Name[] = CONDRV_CONNECT_EA_NAME;
    ULONG Offset = 0;

    *Message = NULL;
    for (;;)
    {
        PFILE_FULL_EA_INFORMATION Entry = (PFILE_FULL_EA_INFORMATION)((PUCHAR)Ea + Offset);
        ULONG Size;

        if (Length - Offset < FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName))
            return STATUS_INVALID_PARAMETER;
        Size = FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + Entry->EaNameLength + 1 + Entry->EaValueLength;
        if (Size > Length - Offset)
            return STATUS_INVALID_PARAMETER;
        if (Entry->EaNameLength == sizeof(Name) - 1 && RtlEqualMemory(Entry->EaName, Name, sizeof(Name) - 1))
        {
            if (Entry->EaValueLength != sizeof(CONDRV_CONNECT_MESSAGE) || *Message)
                return STATUS_INVALID_PARAMETER;
            *Message = ExAllocatePoolWithTag(NonPagedPool, sizeof(CONDRV_CONNECT_MESSAGE), CD_TAG);
            if (!*Message)
                return STATUS_NO_MEMORY;
            RtlCopyMemory(*Message, Entry->EaName + Entry->EaNameLength + 1, sizeof(CONDRV_CONNECT_MESSAGE));
        }
        if (!Entry->NextEntryOffset)
            return STATUS_SUCCESS;
        if (Entry->NextEntryOffset > Length - Offset)
            return STATUS_INVALID_PARAMETER;
        Offset += Entry->NextEntryOffset;
    }
}

static
NTSTATUS
NTAPI
CdDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = Stack->FileObject;
    PUNICODE_STRING Name = &FileObject->FileName;
    PCD_FILE Related = FileObject->RelatedFileObject ? FileObject->RelatedFileObject->FsContext : NULL;
    ACCESS_MASK Access = Stack->Parameters.Create.SecurityContext->DesiredAccess;
    PEPROCESS Process = PsGetCurrentProcess();
    PCUNICODE_STRING Kind;
    PCD_PROCESS Attached;
    PCD_SERVER Server = NULL;
    PCD_REQUEST Title = NULL;
    PCD_CONSOLE WinConsole = NULL;
    PCD_CONSOLE LegacyConsole = NULL;
    ULONG WinObjectType = 0;
    ULONG_PTR WinProcess = 0;
    CD_DEFERRED Deferred;
    NTSTATUS Status = STATUS_SUCCESS;
    PCD_FILE File;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    File = ExAllocatePoolWithTag(NonPagedPool, sizeof(*File), CD_TAG);
    if (!File)
        return CdCompleteDispatch(Irp, STATUS_NO_MEMORY);
    RtlZeroMemory(File, sizeof(*File));
    File->FileObject = FileObject;
    InitializeListHead(&File->MirrorEntry);
    if (Stack->Parameters.Create.EaLength)
    {
        Status = CdCaptureConnectMessage(Irp->AssociatedIrp.SystemBuffer, Stack->Parameters.Create.EaLength,
                                         &File->ConnectMessage);
        if (!NT_SUCCESS(Status))
        {
            CdFreeFile(File);
            return CdCompleteDispatch(Irp, Status);
        }
    }

    Kind = CdClassifyName(Name);
    if (!Related && Kind == &CdNameServer)
    {
        Server = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Server), CD_TAG);
        if (!Server)
        {
            CdFreeFile(File);
            return CdCompleteDispatch(Irp, STATUS_NO_MEMORY);
        }
        RtlZeroMemory(Server, sizeof(*Server));
        InitializeListHead(&Server->Queue);
        InitializeListHead(&Server->ReadQueue);
        InitializeListHead(&Server->ReadIoIrps);
        InitializeListHead(&Server->Pending);
        InitializeListHead(&Server->Titles);
        Server->FileObject = FileObject;
        Server->Process = Process;
    }

    if (Related && Related->Type == CdFileConsole && Kind == &CdNameRelConnection)
        Title = CdAllocateTitle(File->ConnectMessage, FileObject);

    CdInitDeferred(&Deferred);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    Attached = CdFindProcess(Process);

    if (Related && !Name->Length)
    {
        Status = STATUS_NOT_FOUND;
    }
    else if (Related)
    {
        if (Related->Type == CdFileServer &&
            (Kind == &CdNameRelReference || Kind == &CdNameReference))
        {
            if (Related->Server->Console)
            {
                File->Type = CdFileConsole;
                File->Console = Related->Server->Console;
                File->Console->RefCount++;
            }
            else
            {
                File->Type = CdFileConsole;
                File->Console = CdCreateConsole(Related->Server);
                if (!File->Console)
                    Status = STATUS_NO_MEMORY;
            }
        }
        else if (Related->Type == CdFileServer && (Kind == &CdNameInput || Kind == &CdNameOutput))
        {
            if (!Related->Server->Windows)
                Status = STATUS_INVALID_DEVICE_STATE;
            else
                File->Type = Kind == &CdNameInput ? CdFileInput : CdFileOutput;
        }
        else if (Related->Type == CdFileConsole && Kind == &CdNameRelConnection)
        {
            PCD_SERVER ConsoleServer = Related->Console->Server;
            BOOLEAN KeepsTitle = ConsoleServer && !ConsoleServer->Windows &&
                                 (!ConsoleServer->Legacy || !Related->Console->Connected);

            File->Type = CdFileConnection;
            if (KeepsTitle && !Title)
                Status = STATUS_NO_MEMORY;
            else
                Status = CdAttachProcess(Process, Related->Console, FileObject);
            if (NT_SUCCESS(Status))
            {
                Related->Console->Connected = TRUE;
                if (KeepsTitle)
                {
                    ASSERT(!ConsoleServer->Legacy || IsListEmpty(&ConsoleServer->Titles));
                    InsertTailList(&ConsoleServer->Titles, &Title->Entry);
                    Title = NULL;
                    if (ConsoleServer->Legacy)
                        CdQueueTitle(ConsoleServer);
                }
            }
            if (NT_SUCCESS(Status) && Related->Console->Server && !Related->Console->Server->Legacy)
                WinConsole = Related->Console;
            else if (NT_SUCCESS(Status) && Related->Console->Server)
                LegacyConsole = Related->Console;
        }
        else if (Related->Type == CdFileConnection && Kind == &CdNameRelReference)
        {
            if (!Attached)
            {
                Status = STATUS_INVALID_HANDLE;
            }
            else
            {
                File->Type = CdFileConsole;
                File->Console = Attached->Console;
                File->Console->RefCount++;
            }
        }
        else
        {
            Status = STATUS_NOT_FOUND;
        }
    }
    else if (Server)
    {
        File->Type = CdFileServer;
        File->Server = Server;
    }
    else if (Kind == &CdNameConnection)
    {
        File->Type = CdFileConnection;
    }
    else if (Kind == &CdNameInput)
    {
        File->Type = CdFileInput;
    }
    else if (Kind == &CdNameOutput)
    {
        File->Type = CdFileOutput;
    }
    else if (Kind == &CdNameCurrentIn)
    {
        if (!Attached)
        {
            Status = STATUS_INVALID_HANDLE;
        }
        else
        {
            File->Type = CdFileConsole;
            File->Console = Attached->Console;
            File->Console->RefCount++;
            WinObjectType = CD_IO_OBJECT_CURRENT_INPUT;
        }
    }
    else if (Kind == &CdNameCurrentOut)
    {
        if (!Attached || !Attached->Console->Active)
        {
            Status = STATUS_INVALID_HANDLE;
        }
        else
        {
            File->Type = CdFileScreen;
            File->Screen = Attached->Console->Active;
            File->Screen->RefCount++;
            WinObjectType = CD_IO_OBJECT_CURRENT_OUTPUT;
        }
    }
    else if (Kind == &CdNameScreenBuffer)
    {
        if (!Attached)
        {
            Status = STATUS_INVALID_HANDLE;
        }
        else
        {
            File->Type = CdFileScreen;
            File->Screen = CdCreateScreen(Attached->Console);
            if (!File->Screen)
                Status = STATUS_NO_MEMORY;
            WinObjectType = CD_IO_OBJECT_NEW_OUTPUT;
        }
    }
    else if (!Name->Length || Kind == &CdNameRoot)
    {
        Status = STATUS_NOT_FOUND;
    }
    else if (Kind == &CdNameConsole)
    {
        /* CON selects a stream by its complete generic mode. Metadata
         * queries select neither stream. CONIN$ and CONOUT$ name one directly. */
        BOOLEAN IsInput = (Access & GENERIC_READ) || (Access & FILE_GENERIC_READ) == FILE_GENERIC_READ;
        BOOLEAN IsOutput = (Access & GENERIC_WRITE) || (Access & FILE_GENERIC_WRITE) == FILE_GENERIC_WRITE;

        if (!Attached)
        {
            Status = STATUS_INVALID_HANDLE;
        }
        else if (IsInput == IsOutput)
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else if (IsOutput)
        {
            if (!Attached->Console->Active)
            {
                Status = STATUS_INVALID_HANDLE;
            }
            else
            {
                File->Type = CdFileScreen;
                File->Screen = Attached->Console->Active;
                File->Screen->RefCount++;
                WinObjectType = CD_IO_OBJECT_CURRENT_OUTPUT;
            }
        }
        else
        {
            ASSERT(IsInput);
            File->Type = CdFileConsole;
            File->Console = Attached->Console;
            File->Console->RefCount++;
            WinObjectType = CD_IO_OBJECT_CURRENT_INPUT;
        }
    }
    else
    {
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    }

    if (NT_SUCCESS(Status))
    {
        switch (File->Type)
        {
            case CdFileConsole:
                CdSetMirror(File, File->Console);
                break;
            case CdFileScreen:
                CdSetMirror(File, File->Screen->Console);
                break;
            case CdFileInput:
            case CdFileOutput:
                CdSetMirror(File, Attached ? Attached->Console : NULL);
                break;
            default:
                break;
        }
        if (File->Type != CdFileServer && File->Type != CdFileConnection)
        {
            if (FileObject->Flags & FO_SYNCHRONOUS_IO)
            {
                /* A synchronous handle waits on its own input event; the file event belongs to the I/O manager */
                KeInitializeEvent(&File->WaitEvent, NotificationEvent, FALSE);
                FileObject->FsContext2 = &File->WaitEvent;
                FileObject->Flags |= FO_INDIRECT_WAIT_OBJECT;
            }
            else
            {
                KeInitializeEvent(&FileObject->Event, SynchronizationEvent, FALSE);
                File->Opening = TRUE;
            }
            CdSyncFileEvent(File);
        }
        if (WinObjectType)
        {
            PCD_CONSOLE Console = (File->Type == CdFileScreen) ? File->Screen->Console : File->Console;

            if (Console && Console->Server && Console->Server->Windows)
            {
                WinConsole = Console;
                WinProcess = Attached ? Attached->Cookie : 0;
            }
        }
        if (WinConsole)
            WinConsole->RefCount++;
        if (LegacyConsole)
            LegacyConsole->RefCount++;
    }
    else
    {
        LegacyConsole = NULL;
    }
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);
    if (Title)
        CdFreeRequest(Title);

    if (LegacyConsole)
    {
        CdNotifyLegacyAttach(LegacyConsole);
        CdReleaseConsole(LegacyConsole);
    }

    if (WinConsole)
    {
        if (File->Type == CdFileConnection)
        {
            Status = CdWinConnect(WinConsole, FileObject, File->ConnectMessage);
            if (!NT_SUCCESS(Status))
                Status = CdFinishFailedConnect(WinConsole, FileObject, Status);
        }
        else
        {
            Status = CdWinCreateObject(WinConsole, File, WinObjectType, WinProcess, Stack);
        }
        CdReleaseConsole(WinConsole);
        if (!NT_SUCCESS(Status))
        {
            CdInitDeferred(&Deferred);
            OldIrql = ExAcquireSpinLockExclusive(&CdLock);
            CdReleaseFile(FileObject, File, &Deferred);
            ExReleaseSpinLockExclusive(&CdLock, OldIrql);
            CdRunDeferred(&Deferred);
            if (FileObject->FsContext2 == &File->WaitEvent)
            {
                FileObject->FsContext2 = NULL;
                FileObject->Flags &= ~FO_INDIRECT_WAIT_OBJECT;
            }
            CdFreeFile(File);
            return CdCompleteDispatch(Irp, Status);
        }
    }

    if (!NT_SUCCESS(Status))
    {
        if (Server)
            ExFreePoolWithTag(Server, CD_TAG);
        CdFreeFile(File);
        return CdCompleteDispatch(Irp, Status);
    }

    FileObject->FsContext = File;
    Irp->IoStatus.Information = FILE_OPENED;
    if (File->Type == CdFileServer)
    {
        FileObject->Flags &= ~(FO_SYNCHRONOUS_IO | FO_ALERTABLE_IO);
        FileObject->Flags |= FO_SKIP_SET_EVENT;
        KeClearEvent(&FileObject->Event);
    }
    else if (File->Type != CdFileConnection)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoMarkIrpPending(Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        FileObject->Flags |= FO_SKIP_SET_EVENT;
        return STATUS_PENDING;
    }

    return CdCompleteDispatch(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
CdDispatchCleanup(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PCD_FILE File = FileObject->FsContext;
    CD_DEFERRED Deferred;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!File)
        return CdCompleteDispatch(Irp, STATUS_SUCCESS);

    CdInitDeferred(&Deferred);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    if (File->Type == CdFileServer)
    {
        CdDisconnectServer(File->Server, &Deferred);
    }
    else if (File->Type == CdFileConnection)
    {
        CdDetachConnection(FileObject, &Deferred);
    }
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);

    return CdCompleteDispatch(Irp, STATUS_SUCCESS);
}

static
VOID
CdReleaseFile(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PCD_FILE File,
    _Inout_ PCD_DEFERRED Deferred)
{
    if (File->Cookie)
    {
        PCD_CONSOLE Console = NULL;

        if (File->Type == CdFileConsole)
            Console = File->Console;
        else if (File->Type == CdFileScreen)
            Console = File->Screen->Console;
        if (Console && Console->Server && Console->Server->Windows)
            CdWinQueueNotice(Console->Server, CD_IO_CLOSE_OBJECT, File->ProcessCookie, File->Cookie);
    }
    CdSetMirror(File, NULL);
    switch (File->Type)
    {
        case CdFileServer:
            CdDisconnectServer(File->Server, Deferred);
            ASSERT(IsListEmpty(&File->Server->ReadIoIrps));
            ASSERT(IsListEmpty(&File->Server->Pending));
            File->Server->FileObject = NULL;
            if (File->Server->Scratch)
                ExFreePoolWithTag(File->Server->Scratch, CD_TAG);
            if (File->Server->InputAvailable)
                ObDereferenceObject(File->Server->InputAvailable);
            if (File->Server->WorkItem)
                IoFreeWorkItem(File->Server->WorkItem);
            ExFreePoolWithTag(File->Server, CD_TAG);
            break;
        case CdFileConsole:
            CdDereferenceConsole(File->Console, Deferred);
            break;
        case CdFileScreen:
            CdCloseScreen(File->Screen);
            break;
        case CdFileConnection:
            CdDetachConnection(FileObject, Deferred);
            break;
        default:
            break;
    }
}

static
NTSTATUS
NTAPI
CdDispatchClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PCD_FILE File = FileObject->FsContext;
    CD_DEFERRED Deferred;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!File)
        return CdCompleteDispatch(Irp, STATUS_SUCCESS);

    CdInitDeferred(&Deferred);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    CdReleaseFile(FileObject, File, &Deferred);
    FileObject->FsContext = NULL;
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    CdRunDeferred(&Deferred);

    CdFreeFile(File);
    return CdCompleteDispatch(Irp, STATUS_SUCCESS);
}

static
PCD_CONSOLE
CdResolveInput(
    _In_ PCD_FILE File)
{
    PCD_CONSOLE Console;

    Console = CdCurrentConsole();
    if (File->Type == CdFileConsole)
        return (File->Console == Console) ? Console : NULL;
    return Console;
}

static
PCD_SCREEN
CdResolveOutput(
    _In_ PCD_FILE File)
{
    PCD_CONSOLE Console;

    if (File->Type == CdFileScreen)
    {
        if (!File->Screen->Console || File->Screen->Console != CdCurrentConsole())
            return NULL;
        return File->Screen;
    }
    Console = CdCurrentConsole();
    if (!Console)
        return NULL;
    if (File->Screen && File->Screen->Console == Console)
        return File->Screen;
    return Console->Active;
}

static
KIRQL
CdAcquireForFile(
    _In_ PCD_FILE File)
{
    KIRQL OldIrql;

    for (;;)
    {
        OldIrql = ExAcquireSpinLockShared(&CdLock);
        if ((File->Type != CdFileInput && File->Type != CdFileOutput) ||
            File->Mirror == CdCurrentConsole())
        {
            return OldIrql;
        }
        ExReleaseSpinLockShared(&CdLock, OldIrql);

        OldIrql = ExAcquireSpinLockExclusive(&CdLock);
        CdSetMirror(File, CdCurrentConsole());
        CdUpdateFileEvent(File);
        ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    }
}

static
VOID
CdUpdateFileEventShared(
    _In_ PCD_FILE File,
    _In_ BOOLEAN Sync)
{
    PCD_CONSOLE Mirror = File->Mirror;

    if (Mirror)
        KeAcquireSpinLockAtDpcLevel(&Mirror->Lock);
    if (Sync)
        CdSyncFileEvent(File);
    else
        CdUpdateFileEvent(File);
    if (Mirror)
        KeReleaseSpinLockFromDpcLevel(&Mirror->Lock);
}

static
NTSTATUS
CdActivate(
    _In_ PCD_FILE File)
{
    PCD_SCREEN Screen;
    NTSTATUS Status;
    KIRQL OldIrql;

    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    if (File->Type == CdFileOutput)
        CdSetMirror(File, CdCurrentConsole());
    Screen = CdResolveOutput(File);
    if (!Screen || !Screen->Console)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        CdSetActive(Screen->Console, Screen);
        Status = STATUS_SUCCESS;
    }
    CdUpdateFileEvent(File);
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);
    return Status;
}

static
NTSTATUS
CdActivateScreen(
    _In_ PCD_FILE File)
{
    ULONG_PTR Process = 0, Object = 0, Information;
    PCD_CONSOLE Console = NULL;
    PCD_PROCESS Attached;
    PCD_SCREEN Screen;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    OldIrql = ExAcquireSpinLockExclusive(&CdLock);
    if (File->Type == CdFileOutput)
        CdSetMirror(File, CdCurrentConsole());
    Screen = CdResolveOutput(File);
    if (Screen && Screen->Console && Screen->Console->Server && Screen->Console->Server->Windows)
    {
        Console = Screen->Console;
        Console->RefCount++;
        Attached = CdFindProcess(PsGetCurrentProcess());
        Process = Attached ? Attached->Cookie : 0;
        Object = File->Cookie ? File->Cookie : (Attached ? Attached->OutputCookie : 0);
    }
    ExReleaseSpinLockExclusive(&CdLock, OldIrql);

    if (Console)
    {
        Status = CdCallServer(Console, IOCTL_CONDRV_ACTIVATE, Process, Object, NULL, 0, NULL, 0, &Information);
        CdReleaseConsole(Console);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return CdActivate(File);
}

static
NTSTATUS
NTAPI
CdDispatchDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PCD_FILE File = Stack->FileObject->FsContext;
    BOOLEAN Unlocked = FALSE;
    NTSTATUS Status;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    if (!File)
        return CdCompleteDispatch(Irp, STATUS_INVALID_HANDLE);

    switch (File->Type)
    {
        case CdFileServer:
            Status = CdServerIoctl(File->Server, Irp, Stack);
            if (Status != STATUS_PENDING)
            {
                PCD_CONSOLE Console;

                OldIrql = ExAcquireSpinLockShared(&CdLock);
                Console = File->Server->Console;
                if (Console)
                    KeAcquireSpinLockAtDpcLevel(&Console->Lock);
                CdUpdateServerEvent(File->Server);
                if (Console)
                    KeReleaseSpinLockFromDpcLevel(&Console->Lock);
                ExReleaseSpinLockShared(&CdLock, OldIrql);
            }
            return CdCompleteDispatch(Irp, Status);

        case CdFileConnection:
            return CdCompleteDispatch(Irp, CdConnectionIoctl(Stack->FileObject, Irp, Stack));

        case CdFileConsole:
        case CdFileInput:
        {
            PCD_CONSOLE Console;

            OldIrql = CdAcquireForFile(File);
            Console = CdResolveInput(File);
            if (!Console)
                Status = STATUS_INVALID_HANDLE;
            else
                Status = CdConsoleIoctl(File, Console, Irp, Stack, OldIrql, &Unlocked);
            if (!Unlocked)
            {
                CdUpdateFileEventShared(File, FALSE);
                ExReleaseSpinLockShared(&CdLock, OldIrql);
            }
            return CdCompleteDispatch(Irp, Status);
        }

        case CdFileScreen:
        case CdFileOutput:
        {
            PCD_SCREEN Screen;

            if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_CONDRV_ACTIVATE)
                return CdCompleteDispatch(Irp, CdActivateScreen(File));

            OldIrql = CdAcquireForFile(File);
            Screen = CdResolveOutput(File);
            Status = Screen ? CdScreenIoctl(File, Screen, Irp, Stack) : STATUS_INVALID_HANDLE;
            CdUpdateFileEventShared(File, FALSE);
            ExReleaseSpinLockShared(&CdLock, OldIrql);
            return CdCompleteDispatch(Irp, Status);
        }

        default:
            return CdCompleteDispatch(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
}

static
NTSTATUS
NTAPI
CdDispatchRead(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PCD_FILE File = Stack->FileObject->FsContext;
    PCD_CONSOLE Console;
    NTSTATUS Status;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    if (!File || (File->Type != CdFileConsole && File->Type != CdFileInput))
        return CdCompleteDispatch(Irp, STATUS_OBJECT_TYPE_MISMATCH);

    OldIrql = CdAcquireForFile(File);
    Console = CdResolveInput(File);
    if (!Console || !Console->Server)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        Status = CdQueueIrp(Console->Server, File, Irp, IOCTL_CONDRV_READ_FILE, 0, NULL, 0,
                            Stack->Parameters.Read.Length);
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    }
    CdUpdateFileEventShared(File, FALSE);
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    return CdCompleteDispatch(Irp, Status);
}

static
NTSTATUS
NTAPI
CdDispatchWrite(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PCD_FILE File = Stack->FileObject->FsContext;
    ULONG Length = Stack->Parameters.Write.Length;
    PCD_REQUEST Behind = NULL;
    PCD_SCREEN Screen;
    NTSTATUS Status;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    if (!File || (File->Type != CdFileScreen && File->Type != CdFileOutput))
        return CdCompleteDispatch(Irp, STATUS_OBJECT_TYPE_MISMATCH);

    if (Length && Length <= CD_WRITE_BEHIND_LIMIT)
    {
        Behind = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Behind) + Length, CD_TAG);
        if (Behind)
        {
            RtlZeroMemory(Behind, sizeof(*Behind));
            Behind->Code = IOCTL_CONDRV_WRITE_FILE;
            Behind->InData = Behind + 1;
            Behind->InSize = Length;
            RtlCopyMemory(Behind->InData, Irp->AssociatedIrp.SystemBuffer, Length);
        }
    }

    OldIrql = CdAcquireForFile(File);
    Screen = CdResolveOutput(File);
    if (!Screen || !Screen->Console || !Screen->Console->Server)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        PCD_CONSOLE Console = Screen->Console;

        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        if (Behind)
            Behind->Output = Screen->Id;
        if (Behind && CdQueueWriteBehind(Console->Server, Behind))
        {
            Behind = NULL;
            Irp->IoStatus.Information = Length;
            Status = STATUS_SUCCESS;
        }
        else
        {
            Status = CdQueueIrp(Console->Server, File, Irp, IOCTL_CONDRV_WRITE_FILE, Screen->Id,
                                Irp->AssociatedIrp.SystemBuffer, Length, 0);
        }
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
    }
    CdUpdateFileEventShared(File, FALSE);
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    if (Behind)
        ExFreePoolWithTag(Behind, CD_TAG);
    return CdCompleteDispatch(Irp, Status);
}

static
NTSTATUS
NTAPI
CdDispatchFlush(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PCD_FILE File = IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext;
    PCD_CONSOLE Console;
    NTSTATUS Status;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    if (!File || (File->Type != CdFileConsole && File->Type != CdFileInput))
        return CdCompleteDispatch(Irp, STATUS_OBJECT_TYPE_MISMATCH);

    OldIrql = CdAcquireForFile(File);
    Console = CdResolveInput(File);
    if (!Console || !Console->Server)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        KeAcquireSpinLockAtDpcLevel(&Console->Lock);
        CdQueueNotify(Console->Server, IOCTL_CONDRV_FLUSH, 0);
        KeReleaseSpinLockFromDpcLevel(&Console->Lock);
        Status = STATUS_SUCCESS;
    }
    CdUpdateFileEventShared(File, FALSE);
    ExReleaseSpinLockShared(&CdLock, OldIrql);
    return CdCompleteDispatch(Irp, Status);
}

static
NTSTATUS
NTAPI
CdDispatchQueryVolume(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_FS_DEVICE_INFORMATION Info = Irp->AssociatedIrp.SystemBuffer;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    if (Stack->Parameters.QueryVolume.FsInformationClass != FileFsDeviceInformation)
        return CdCompleteDispatch(Irp, STATUS_NOT_IMPLEMENTED);
    if (Stack->Parameters.QueryVolume.Length < sizeof(*Info))
        return CdCompleteDispatch(Irp, STATUS_BUFFER_TOO_SMALL);
    Info->DeviceType = FILE_DEVICE_CONSOLE;
    Info->Characteristics = FILE_DEVICE_ALLOW_APPCONTAINER_TRAVERSAL;
    Irp->IoStatus.Information = sizeof(*Info);
    return CdCompleteDispatch(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
NTAPI
CdDispatchInvalid(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    return CdCompleteDispatch(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

static
BOOLEAN
CdFastIoServer(
    _In_ PCD_SERVER Server,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ ULONG IoControlCode,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ULONG Size = max(InputBufferLength, OutputBufferLength);
    ULONG_PTR Information = 0;
    BOOLEAN Scratch = FALSE;
    PUCHAR Buffer;
    NTSTATUS Status;

    if (Server->Windows)
    {
        switch (IoControlCode)
        {
            case IOCTL_CONDRV_SERVER_COMPLETE_IO:
                Status = CdWinCompleteIo(Server, InputBuffer, InputBufferLength, PreviousMode);
                break;

            case IOCTL_CONDRV_SERVER_READ_INPUT:
            case IOCTL_CONDRV_SERVER_WRITE_OUTPUT:
                Status = CdWinTransfer(Server, InputBuffer, InputBufferLength, PreviousMode,
                                       IoControlCode == IOCTL_CONDRV_SERVER_WRITE_OUTPUT, &Information);
                break;

            default:
                return FALSE;
        }
        ASSERT(Status != STATUS_PENDING);
        IoStatus->Status = Status;
        IoStatus->Information = NT_ERROR(Status) ? 0 : Information;
        return TRUE;
    }
    if (IoControlCode != IOCTL_CONDRV_GET_NEXT_REQUEST || !Size)
        return FALSE;
    if (!Server->Legacy)
        CdStartLegacyServer(Server);
    if (!Server->Legacy)
        return FALSE;

    if (!InterlockedExchange(&Server->ScratchBusy, 1))
    {
        if (Server->ScratchSize < Size)
        {
            if (Server->Scratch)
                ExFreePoolWithTag(Server->Scratch, CD_TAG);
            Server->Scratch = ExAllocatePoolWithTag(NonPagedPool, Size, CD_TAG);
            Server->ScratchSize = Server->Scratch ? Size : 0;
        }
        if (Server->Scratch)
            Scratch = TRUE;
        else
            InterlockedExchange(&Server->ScratchBusy, 0);
    }
    Buffer = Scratch ? Server->Scratch : ExAllocatePoolWithTag(NonPagedPool, Size, CD_TAG);
    if (!Buffer)
        return FALSE;

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            if (InputBufferLength)
                ProbeForRead(InputBuffer, InputBufferLength, sizeof(UCHAR));
            if (OutputBufferLength)
                ProbeForWrite(OutputBuffer, OutputBufferLength, sizeof(UCHAR));
        }
        if (InputBufferLength)
            RtlCopyMemory(Buffer, InputBuffer, InputBufferLength);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
        Status = CdServerGetNext(Server, Buffer, InputBufferLength, OutputBufferLength, &Information);
    if (NT_ERROR(Status))
        Information = 0;
    if (Information)
    {
        _SEH2_TRY
        {
            RtlCopyMemory(OutputBuffer, Buffer, Information);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            Information = 0;
        }
        _SEH2_END;
    }

    if (Scratch)
        InterlockedExchange(&Server->ScratchBusy, 0);
    else
        ExFreePoolWithTag(Buffer, CD_TAG);

    IoStatus->Status = Status;
    IoStatus->Information = Information;
    return TRUE;
}

static FAST_IO_DEVICE_CONTROL CdFastIoDeviceControl;

static
BOOLEAN
CdFastIoClientRequest(
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    CONDRV_CLIENT_REQUEST Header;
    PFILE_OBJECT Target;
    PCD_FILE File;
    NTSTATUS Status = STATUS_SUCCESS;

    IoStatus->Information = 0;
    if (InputBufferLength < sizeof(Header))
    {
        IoStatus->Status = STATUS_INVALID_PARAMETER;
        return TRUE;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(InputBuffer, sizeof(Header), sizeof(UCHAR));
        RtlCopyMemory(&Header, InputBuffer, sizeof(Header));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(UlongToHandle(Header.Handle),
                                           (ACCESS_MASK)((Header.Code >> 14) & 3),
                                           *IoFileObjectType,
                                           PreviousMode,
                                           (PVOID*)&Target,
                                           NULL);
    }
    if (!NT_SUCCESS(Status))
    {
        IoStatus->Status = Status;
        return TRUE;
    }

    File = Target->FsContext;
    if (IoGetRelatedDeviceObject(Target) != DeviceObject || !File)
    {
        IoStatus->Status = STATUS_INVALID_HANDLE;
    }
    else if (File->Type == CdFileConnection || File->Type == CdFileServer ||
             !CdFastIoDeviceControl(Target,
                                    TRUE,
                                    (PUCHAR)InputBuffer + sizeof(Header),
                                    InputBufferLength - sizeof(Header),
                                    OutputBuffer,
                                    OutputBufferLength,
                                    Header.Code,
                                    IoStatus,
                                    DeviceObject))
    {
        IoStatus->Status = STATUS_NOT_SUPPORTED;
        IoStatus->Information = 0;
    }

    ObDereferenceObject(Target);
    return TRUE;
}

static
BOOLEAN
NTAPI
CdFastIoDeviceControl(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Wait,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ ULONG IoControlCode,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PCD_FILE File = FileObject->FsContext;
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PCD_REQUEST Request;
    PCD_CONSOLE Console = NULL;
    ULONG_PTR Information = 0;
    BOOLEAN Queued = FALSE;
    ULONG InSpace;
    NTSTATUS Status;
    ULONG Output = 0;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Wait);
    UNREFERENCED_PARAMETER(DeviceObject);

    if (!File)
        return FALSE;
    if (File->Type == CdFileConnection)
    {
        if (IoControlCode != IOCTL_CONDRV_CLIENT_REQUEST)
            return FALSE;
        return CdFastIoClientRequest(InputBuffer, InputBufferLength, OutputBuffer,
                                     OutputBufferLength, IoStatus, DeviceObject);
    }
    if (File->Type == CdFileServer)
    {
        return CdFastIoServer(File->Server, InputBuffer, InputBufferLength, OutputBuffer,
                              OutputBufferLength, IoControlCode, IoStatus);
    }
    if (DEVICE_TYPE_FROM_CTL_CODE(IoControlCode) != FILE_DEVICE_CONSOLE ||
        METHOD_FROM_CTL_CODE(IoControlCode) != METHOD_BUFFERED ||
        CdIsBlockingRead(IoControlCode) || IoControlCode == IOCTL_CONDRV_CTRL_EVENT ||
        IoControlCode == IOCTL_CONDRV_CLOSE_INPUT)
    {
        return FALSE;
    }
    if (InputBufferLength > MAXUSHORT * 0x100 || OutputBufferLength > MAXUSHORT * 0x100)
        return FALSE;
    if (IoControlCode == IOCTL_CONDRV_ACTIVATE &&
        (File->Type == CdFileScreen || File->Type == CdFileOutput))
    {
        Status = CdActivateScreen(File);
        OldIrql = ExAcquireSpinLockShared(&CdLock);
        CdUpdateFileEventShared(File, TRUE);
        ExReleaseSpinLockShared(&CdLock, OldIrql);
        IoStatus->Status = Status;
        IoStatus->Information = 0;
        return TRUE;
    }

    InSpace = ALIGN_UP_BY(InputBufferLength, sizeof(ULONGLONG));
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request) + InSpace + OutputBufferLength, CD_TAG);
    if (!Request)
        return FALSE;
    RtlZeroMemory(Request, sizeof(*Request));
    Request->ProcessId = PsGetCurrentProcessId();
    if (InputBufferLength)
        Request->InData = Request + 1;
    if (OutputBufferLength)
        Request->OutBuffer = (PUCHAR)(Request + 1) + InSpace;

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            if (InputBufferLength)
                ProbeForRead(InputBuffer, InputBufferLength, sizeof(UCHAR));
            if (OutputBufferLength)
                ProbeForWrite(OutputBuffer, OutputBufferLength, sizeof(UCHAR));
        }
        if (InputBufferLength)
            RtlCopyMemory(Request->InData, InputBuffer, InputBufferLength);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
    {
        OldIrql = CdAcquireForFile(File);
        if (File->Type == CdFileConsole || File->Type == CdFileInput)
        {
            Console = CdResolveInput(File);
            if (!Console)
            {
                Status = STATUS_INVALID_HANDLE;
            }
            else if (IoControlCode == IOCTL_CONDRV_GET_PROCESS_LIST)
            {
                Status = CdGetProcessList(Console, Request->OutBuffer, OutputBufferLength, &Information);
                Console = NULL;
            }
            else if (IoControlCode == IOCTL_CONDRV_WRITE_CONSOLE || IoControlCode == IOCTL_CONDRV_WRITE_FILE)
            {
                Status = STATUS_INVALID_HANDLE;
                Console = NULL;
            }
        }
        else
        {
            PCD_SCREEN Screen = CdResolveOutput(File);

            if (!Screen || !Screen->Console)
            {
                Status = STATUS_INVALID_HANDLE;
            }
            else
            {
                Console = Screen->Console;
                Output = Screen->Id;
            }
        }

        if (Console)
        {
            PCD_SERVER Server;

            KeAcquireSpinLockAtDpcLevel(&Console->Lock);
            Server = Console->Server;
            if (!Server)
            {
                Status = STATUS_INVALID_HANDLE;
            }
            else if (Server->Windows && !CdWinSupported(IoControlCode))
            {
                Status = STATUS_NOT_SUPPORTED;
            }
            else
            {
                CdWinSetTarget(Request, File);
                Request->Code = IoControlCode;
                Request->Output = Output;
                Request->InSize = InputBufferLength;
                Request->OutSize = OutputBufferLength;
                if (Server->Windows && (Status = CdWinPrepare(Request)) != STATUS_PENDING)
                {
                    NOTHING;
                }
                else if ((IoControlCode == IOCTL_CONDRV_WRITE_CONSOLE || IoControlCode == IOCTL_CONDRV_WRITE_FILE) &&
                         InputBufferLength && !OutputBufferLength && CdQueueWriteBehind(Server, Request))
                {
                    Request = NULL;
                }
                else
                {
                    Status = STATUS_SUCCESS;
                    Request->Fast = TRUE;
                    KeInitializeEvent(&Request->Done, NotificationEvent, FALSE);
                    InsertTailList(&Server->Queue, &Request->Entry);
                    CdUpdateServerEvent(Server);
                    Queued = TRUE;
                }
            }
            KeReleaseSpinLockFromDpcLevel(&Console->Lock);
        }
        ExReleaseSpinLockShared(&CdLock, OldIrql);
    }

    if (Queued)
    {
        Status = CdWaitFastRequest(&Request, Console);
        if (Request)
            Information = Request->Information;
    }

    if (NT_ERROR(Status))
        Information = 0;
    if (Request && Information && Request->OutBuffer)
    {
        _SEH2_TRY
        {
            RtlCopyMemory(OutputBuffer, Request->OutBuffer, Information);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            Information = 0;
        }
        _SEH2_END;
    }
    if (Request)
        CdFreeRequest(Request);

    OldIrql = ExAcquireSpinLockShared(&CdLock);
    CdUpdateFileEventShared(File, TRUE);
    ExReleaseSpinLockShared(&CdLock, OldIrql);

    IoStatus->Status = Status;
    IoStatus->Information = Information;
    return TRUE;
}

static FAST_IO_DISPATCH CdFastIoDispatch;

static
VOID
CdCreateLink(
    _In_ PCWSTR Link,
    _In_ PCWSTR Target)
{
    UNICODE_STRING LinkName, TargetName;

    RtlInitUnicodeString(&LinkName, Link);
    RtlInitUnicodeString(&TargetName, Target);
    IoCreateSymbolicLink(&LinkName, &TargetName);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\ConDrv");
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    CdLock = 0;
    InitializeListHead(&CdProcessList);
    for (Index = 0; Index < CD_PROCESS_BUCKETS; Index++)
        InitializeListHead(&CdProcessHash[Index]);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = CdDispatchInvalid;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = CdDispatchCreate;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = CdDispatchCleanup;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = CdDispatchClose;
    DriverObject->MajorFunction[IRP_MJ_READ] = CdDispatchRead;
    DriverObject->MajorFunction[IRP_MJ_WRITE] = CdDispatchWrite;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = CdDispatchDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_FLUSH_BUFFERS] = CdDispatchFlush;
    DriverObject->MajorFunction[IRP_MJ_QUERY_VOLUME_INFORMATION] = CdDispatchQueryVolume;
    CdFastIoDispatch.SizeOfFastIoDispatch = sizeof(CdFastIoDispatch);
    CdFastIoDispatch.FastIoDeviceControl = CdFastIoDeviceControl;
    DriverObject->FastIoDispatch = &CdFastIoDispatch;

    Status = IoCreateDevice(DriverObject, 0, &DeviceName, FILE_DEVICE_CONSOLE,
                            FILE_DEVICE_ALLOW_APPCONTAINER_TRAVERSAL, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    DeviceObject->Flags |= DO_BUFFERED_IO;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

    CdCreateLink(L"\\DosDevices\\CON", L"\\Device\\ConDrv\\Console");
    CdCreateLink(L"\\DosDevices\\CONIN$", L"\\Device\\ConDrv\\CurrentIn");
    CdCreateLink(L"\\DosDevices\\CONOUT$", L"\\Device\\ConDrv\\CurrentOut");
    return STATUS_SUCCESS;
}
