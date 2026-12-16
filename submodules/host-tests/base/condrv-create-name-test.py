# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that opening the console driver reads the file name before taking its spin lock
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define _In_opt_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RTL_CONSTANT_STRING(s) { sizeof(s) - sizeof((s)[0]), sizeof(s), (WCHAR *)(s) }
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NT_ERROR(s) ((ULONG)(s) >> 30 == 3)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_READ_DATA 1
#define FILE_WRITE_DATA 2
#define FO_SYNCHRONOUS_IO 0x2
#define FO_ALERTABLE_IO 0x4
#define FO_SKIP_SET_EVENT 0x8
#define FO_INDIRECT_WAIT_OBJECT 0x10
#define FILE_OPENED 1
#define IO_NO_INCREMENT 0
#define NonPagedPool 0
#define NotificationEvent 0
#define SynchronizationEvent 1
#define CD_TAG 0
#define CD_IO_OBJECT_CURRENT_INPUT 1
#define CD_IO_OBJECT_CURRENT_OUTPUT 2
#define CD_IO_OBJECT_NEW_OUTPUT 3
typedef int NTSTATUS, LONG, BOOLEAN;
typedef unsigned int ULONG, ACCESS_MASK;
typedef unsigned long ULONG_PTR;
typedef unsigned char KIRQL;
typedef unsigned short USHORT, WCHAR;
typedef void *PVOID, *PEPROCESS, *PDEVICE_OBJECT;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef struct { int Signaled; } KEVENT;
typedef struct _FILE_OBJECT { UNICODE_STRING FileName; struct _FILE_OBJECT *RelatedFileObject; PVOID FsContext, FsContext2; ULONG Flags; KEVENT Event; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { ACCESS_MASK DesiredAccess; } SECURITY_CONTEXT;
typedef struct { PFILE_OBJECT FileObject; struct { struct { SECURITY_CONTEXT *SecurityContext; ULONG EaLength; } Create; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; struct { PVOID SystemBuffer; } AssociatedIrp; PIO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef enum { CdFileServer = 1, CdFileConsole, CdFileScreen, CdFileInput, CdFileOutput, CdFileConnection } CD_FILE_TYPE;
typedef struct _CD_SERVER CD_SERVER, *PCD_SERVER;
typedef struct _CD_CONSOLE { LONG RefCount; PCD_SERVER Server; struct _CD_SCREEN *Active; } CD_CONSOLE, *PCD_CONSOLE;
typedef struct _CD_SCREEN { LONG RefCount; PCD_CONSOLE Console; } CD_SCREEN, *PCD_SCREEN;
struct _CD_SERVER { LIST_ENTRY Queue, ReadQueue, ReadIoIrps, Pending; PFILE_OBJECT FileObject; PEPROCESS Process; PCD_CONSOLE Console; BOOLEAN Windows, Legacy; };
typedef struct { PCD_CONSOLE Console; ULONG_PTR Cookie; } CD_PROCESS, *PCD_PROCESS;
typedef struct { PVOID Message; } CONDRV_CONNECT_MESSAGE, *PCONDRV_CONNECT_MESSAGE;
typedef struct { PFILE_OBJECT FileObject; LIST_ENTRY MirrorEntry; PCONDRV_CONNECT_MESSAGE ConnectMessage; CD_FILE_TYPE Type;
                 PCD_SERVER Server; PCD_CONSOLE Console; PCD_SCREEN Screen; KEVENT WaitEvent; BOOLEAN Opening; } CD_FILE, *PCD_FILE;
typedef struct { int Unused; } CD_DEFERRED, *PCD_DEFERRED;
typedef int EX_SPIN_LOCK;

static int Locked, ComparedLocked;
static CD_CONSOLE TheConsole;
static CD_SCREEN TheScreen = { 1, &TheConsole };
static CD_PROCESS TheProcess = { &TheConsole, 0 };
static PCD_PROCESS Attached;

static BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING A, PCUNICODE_STRING B, BOOLEAN CaseInSensitive)
{
    USHORT i;

    if (Locked)
        ComparedLocked++;
    if (A->Length != B->Length)
        return FALSE;
    for (i = 0; i < A->Length / sizeof(WCHAR); i++)
    {
        if (towupper(A->Buffer[i]) != towupper(B->Buffer[i]))
            return FALSE;
    }
    return TRUE;
}
static KIRQL ExAcquireSpinLockExclusive(EX_SPIN_LOCK *Lock) { Locked = 1; return 0; }
static void ExReleaseSpinLockExclusive(EX_SPIN_LOCK *Lock, KIRQL Irql) { Locked = 0; }
static PVOID ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag) { return calloc(1, Size); }
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { free(P); }
static void InitializeListHead(LIST_ENTRY *Head) { Head->Flink = Head->Blink = Head; }
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return Irp->Stack; }
static PEPROCESS PsGetCurrentProcess(void) { return &TheProcess; }
static void IoMarkIrpPending(PIRP Irp) { }
static void IoCompleteRequest(PIRP Irp, int Boost) { }
static void KeInitializeEvent(KEVENT *Event, int Type, BOOLEAN State) { }
static void KeClearEvent(KEVENT *Event) { }
static NTSTATUS CdCompleteDispatch(PIRP Irp, NTSTATUS Status) { Irp->IoStatus.Status = Status; return Status; }
static void CdFreeFile(PCD_FILE File) { free(File); }
static NTSTATUS CdCaptureConnectMessage(PVOID Ea, ULONG Length, PCONDRV_CONNECT_MESSAGE *Message) { *Message = NULL; return 0; }
static void CdInitDeferred(PCD_DEFERRED Deferred) { }
static void CdRunDeferred(PCD_DEFERRED Deferred) { }
static PCD_PROCESS CdFindProcess(PEPROCESS Process) { return Attached; }
static PCD_CONSOLE CdCreateConsole(PCD_SERVER Server) { return &TheConsole; }
static NTSTATUS CdAttachProcess(PEPROCESS Process, PCD_CONSOLE Console, PFILE_OBJECT FileObject) { return 0; }
static PCD_SCREEN CdCreateScreen(PCD_CONSOLE Console) { return &TheScreen; }
static void CdSetMirror(PCD_FILE File, PCD_CONSOLE Console) { }
static void CdSyncFileEvent(PCD_FILE File) { }
static NTSTATUS CdWinConnect(PCD_CONSOLE Console, PFILE_OBJECT FileObject, PCONDRV_CONNECT_MESSAGE Message) { return 0; }
static NTSTATUS CdWinCreateObject(PCD_CONSOLE Console, PCD_FILE File, ULONG Type, ULONG_PTR Process, PIO_STACK_LOCATION Stack) { return 0; }
static void CdReleaseConsole(PCD_CONSOLE Console) { }
static void CdReleaseFile(PFILE_OBJECT FileObject, PCD_FILE File, PCD_DEFERRED Deferred) { }
static EX_SPIN_LOCK CdLock;
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What, const char *Name)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s: %s\n", Name, What);
    }
}

static void Open(const char *Name, const WCHAR *Text, CD_FILE_TYPE RelatedType, BOOLEAN Windows,
                 ACCESS_MASK Access, NTSTATUS Expected, CD_FILE_TYPE ExpectedType)
{
    static CD_SERVER Server;
    CD_FILE RelatedFile = { 0 };
    FILE_OBJECT Parent = { 0 }, FileObject = { 0 };
    SECURITY_CONTEXT Security = { Access };
    IO_STACK_LOCATION Stack = { 0 };
    IRP Irp = { 0 };
    NTSTATUS Status;
    size_t Length = 0;

    while (Text[Length])
        Length++;
    FileObject.FileName.Buffer = (WCHAR *)Text;
    FileObject.FileName.Length = FileObject.FileName.MaximumLength = (USHORT)(Length * sizeof(WCHAR));
    if (RelatedType)
    {
        Server.Windows = Windows;
        Server.Console = NULL;
        RelatedFile.Type = RelatedType;
        RelatedFile.Server = &Server;
        RelatedFile.Console = &TheConsole;
        Parent.FsContext = &RelatedFile;
        FileObject.RelatedFileObject = &Parent;
    }
    Stack.FileObject = &FileObject;
    Stack.Parameters.Create.SecurityContext = &Security;
    Irp.Stack = &Stack;
    ComparedLocked = 0;
    CdDispatchCreate(NULL, &Irp);
    Status = Irp.IoStatus.Status;
    Check(ComparedLocked == 0, "the file name was compared while CdLock was held", Name);
    Check(Status == Expected && (!NT_SUCCESS(Expected) || ((PCD_FILE)FileObject.FsContext)->Type == ExpectedType),
          "the name did not open the expected kind of file", Name);
}

int main(void)
{
    TheConsole.Active = &TheScreen;
    Attached = &TheProcess;
    Open("server", L"\\Server", 0, FALSE, 0, STATUS_SUCCESS, CdFileServer);
    Open("server reference", L"Reference", CdFileServer, FALSE, 0, STATUS_SUCCESS, CdFileConsole);
    Open("server rooted reference", L"\\Reference", CdFileServer, FALSE, 0, STATUS_SUCCESS, CdFileConsole);
    Open("server input", L"\\Input", CdFileServer, TRUE, 0, STATUS_SUCCESS, CdFileInput);
    Open("server output", L"\\Output", CdFileServer, TRUE, 0, STATUS_SUCCESS, CdFileOutput);
    Open("console connection", L"Connection", CdFileConsole, FALSE, 0, STATUS_SUCCESS, CdFileConnection);
    Open("connection reference", L"Reference", CdFileConnection, FALSE, 0, STATUS_SUCCESS, CdFileConsole);
    Open("connection", L"\\Connection", 0, FALSE, 0, STATUS_SUCCESS, CdFileConnection);
    Open("input", L"\\Input", 0, FALSE, 0, STATUS_SUCCESS, CdFileInput);
    Open("output", L"\\Output", 0, FALSE, 0, STATUS_SUCCESS, CdFileOutput);
    Open("current input", L"\\CurrentIn", 0, FALSE, 0, STATUS_SUCCESS, CdFileConsole);
    Open("current output", L"\\CurrentOut", 0, FALSE, 0, STATUS_SUCCESS, CdFileScreen);
    Open("screen buffer", L"\\ScreenBuffer", 0, FALSE, 0, STATUS_SUCCESS, CdFileScreen);
    Open("console", L"\\Console", 0, FALSE, GENERIC_READ, STATUS_SUCCESS, CdFileConsole);
    Open("root", L"\\", 0, FALSE, GENERIC_WRITE, STATUS_SUCCESS, CdFileScreen);
    Open("other case", L"\\iNPUT", 0, FALSE, 0, STATUS_SUCCESS, CdFileInput);
    Open("unknown", L"\\Unknown", 0, FALSE, 0, STATUS_OBJECT_NAME_NOT_FOUND, 0);
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    if not match:
        return ''
    start = match.start()
    while re.fullmatch(r'[A-Za-z_]\w*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/base/condrv/condrv.c').read_text(errors='replace').replace('\r\n', '\n')
names = ''.join(re.findall(r'(?m)^static const UNICODE_STRING CdName\w+ = .*\n', source))
code = PREFIX + names + ''.join(function(source, name) for name in ('CdNameIs', 'CdClassifyName', 'CdDispatchCreate')) + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
