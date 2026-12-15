# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the legacy audio driver only uses pins that the calling process opened
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define OPTIONAL
#define _In_
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define GENERIC_READ 1
#define GENERIC_WRITE 2
#define IRP_MJ_READ 3
#define IRP_MJ_WRITE 4
#define IOCTL_KS_PROPERTY 1
#define IOCTL_KS_RESET_STATE 2
#define IOCTL_KS_READ_STREAM 3
#define IOCTL_KS_WRITE_STREAM 4
#define KSPROPERTY_TYPE_GET 1
#define KSPROPERTY_TYPE_SET 2
#define KSPROPERTY_CONNECTION_STATE 0
#define KSPROPERTY_CONNECTION_ALLOCATORFRAMING 3
#define KSPROPERTY_AUDIO_POSITION 5
#define KSPROBE_STREAMREAD 0
#define KSPROBE_STREAMWRITE 1
#define KSPROBE_ALLOCATEMDL 2
#define KSPROBE_PROBEANDLOCK 4
#define IO_NO_INCREMENT 0
#define RtlMoveMemory memmove
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define WDMAUD_DEFER_IRP_COMPLETION ((PVOID)(ULONG_PTR)1)
typedef void VOID, *PVOID, *HANDLE, **PHANDLE;
typedef unsigned char BOOLEAN, KIRQL;
typedef unsigned int ULONG, *PULONG, ACCESS_MASK, *PACCESS_MASK, DWORD;
typedef int NTSTATUS, LONG, KSSTATE, KSPIN_LOCK, *PKSPIN_LOCK, *PRKEVENT;
typedef unsigned long long ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef enum { KernelMode, UserMode } MODE;
typedef enum { KSRESET_BEGIN, KSRESET_END } KSRESET;
typedef enum { NonPagedPool } POOL_TYPE;
typedef enum { MIXER_DEVICE_TYPE = 1, WAVE_IN_DEVICE_TYPE, WAVE_OUT_DEVICE_TYPE } SOUND_DEVICE_TYPE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h);
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
/* Processes and files are the only objects; both start with the number of references */
typedef struct { LONG References; } EPROCESS, *PEPROCESS;
typedef struct { LONG References; int Requests; PVOID FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { int Set, Id, Flags; } KSPROPERTY;
typedef struct { ULONG FrameSize; } KSALLOCATOR_FRAMING;
typedef struct { ULONGLONG PlayOffset, WriteOffset; } KSAUDIO_POSITION;
typedef struct { ACCESS_MASK GrantedAccess; } OBJECT_HANDLE_INFORMATION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _MDL { int Dummy; } *PMDL;
typedef struct { int MajorFunction; PFILE_OBJECT FileObject; struct { struct { ULONG Length; } Write; struct { ULONG OutputBufferLength, IoControlCode; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { PVOID SystemBuffer; } AssociatedIrp; struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; struct { struct { PVOID DriverContext[4]; } Overlay; } Tail; PVOID UserBuffer; PMDL MdlAddress; int Cancel; IO_STACK_LOCATION Stack, Next; } IRP, *PIRP;
typedef struct { SOUND_DEVICE_TYPE DeviceType; ULONG DeviceIndex; HANDLE hDevice; struct { KSSTATE State; ULONG FrameSize; KSRESET ResetStream; HANDLE hUserDevice; ULONGLONG Position; } u; } WDMAUD_DEVICE_INFO, *PWDMAUD_DEVICE_INFO;
enum { KSPROPSETID_Connection, KSPROPSETID_Audio };

#define FILES 32
static struct { PFILE_OBJECT File; ACCESS_MASK Access; } Table[FILES];
static EPROCESS Processes[2], *Current = &Processes[0];
static int Locked, Wrong, FailPool, Duplicates;
static ACCESS_MASK DuplicateAccess;
static PVOID IoFileObjectTypeValue, *IoFileObjectType = &IoFileObjectTypeValue;
#define HandleOf(i) ((HANDLE)(ULONG_PTR)(0x80000000u + 4 * (i)))
#define IndexOf(h) (((ULONG)(ULONG_PTR)(h) - 0x80000000u) / 4)
static HANDLE NewFile(ACCESS_MASK Access)
{
    int i = 1;
    while (Table[i].File) i++;
    Table[i].File = calloc(1, sizeof(FILE_OBJECT));
    Table[i].File->References = 1;
    Table[i].Access = Access;
    return HandleOf(i);
}
#define FileOf(h) (Table[IndexOf(h)].File)
/* What may wait must not run under the spin lock */
static void Passive(void) { if (Locked) Wrong++; }
static void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *i) { if (*l) Wrong++; *l = 1; Locked++; *i = 0; }
static void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL i) { if (!*l) Wrong++; *l = 0; Locked--; }
#define ExInterlockedInsertTailList(h, e, l) InsertTailList(h, e)
#define ObReferenceObject(o) ((void)++*(LONG *)(o))
static void ObDereferenceObject(PVOID o) { if (--*(LONG *)o < 0) Wrong++; }
static NTSTATUS ObReferenceObjectByHandle(HANDLE h, ACCESS_MASK a, PVOID t, int Mode, PVOID *Object, OBJECT_HANDLE_INFORMATION *Info)
{
    Passive();
    if (IndexOf(h) >= FILES || !FileOf(h)) return STATUS_INVALID_HANDLE;
    *Object = FileOf(h);
    ObReferenceObject(*Object);
    if (Info) Info->GrantedAccess = Table[IndexOf(h)].Access;
    return STATUS_SUCCESS;
}
static NTSTATUS ObOpenObjectByPointer(PVOID o, ULONG a, PVOID s, ACCESS_MASK Access, PVOID t, int Mode, HANDLE *h)
{
    Passive(); Duplicates++; DuplicateAccess = Access; *h = (HANDLE)0x44; return STATUS_SUCCESS;
}
static NTSTATUS ZwClose(HANDLE h)
{
    Passive();
    if (IndexOf(h) >= FILES || !FileOf(h)) { Wrong++; return STATUS_INVALID_HANDLE; }
    ObDereferenceObject(FileOf(h));
    FileOf(h) = NULL;
    return STATUS_SUCCESS;
}
static NTSTATUS KsSynchronousIoControlDevice(PFILE_OBJECT f, int Mode, ULONG Code, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize, ULONG *Returned)
{
    Passive();
    if (f->References < 1) Wrong++;
    f->Requests++;
    if (Code == IOCTL_KS_PROPERTY && ((KSPROPERTY *)In)->Flags == KSPROPERTY_TYPE_GET) { memset(Out, 0, OutSize); *(ULONG *)Out = 480; }
    return STATUS_SUCCESS;
}
#define IoGetCurrentProcess() Current
#define PsGetCurrentProcess() Current
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoGetNextIrpStackLocation(i) (&(i)->Next)
#define IoSkipCurrentIrpStackLocation(i) ((void)0)
#define IoSetCompletionRoutine(...) ((void)0)
#define IoCompleteRequest(i, b) ((void)0)
#define IoGetRelatedDeviceObject(f) (f)
#define KsProbeStreamIrp(...) STATUS_SUCCESS
#define MmGetMdlVirtualAddress(m) ((PVOID)(m))
static NTSTATUS IoCallDriver(PFILE_OBJECT f, PIRP Irp) { f->Requests++; return STATUS_SUCCESS; }
static PVOID AllocateItem(POOL_TYPE t, size_t n) { return FailPool ? NULL : calloc(1, n); }
static void FreeItem(PVOID p) { free(p); }
/* Master asks the mixer library, which takes the handle as it is */
typedef int MIXER_STATUS;
#define MM_STATUS_SUCCESS 0
static int MixerContext;
static MIXER_STATUS MMixerGetWavePosition(int *c, HANDLE h, ULONG *Position)
{
    PFILE_OBJECT f;
    if (!NT_SUCCESS(ObReferenceObjectByHandle(h, 0, NULL, KernelMode, (PVOID *)&f, NULL))) return 1;
    f->Requests++;
    ObDereferenceObject(f);
    *Position = 480;
    return MM_STATUS_SUCCESS;
}
typedef struct { PVOID DeviceHeader; KSPIN_LOCK Lock; LIST_ENTRY WdmAudClientList; } WDMAUD_DEVICE_EXTENSION, *PWDMAUD_DEVICE_EXTENSION;
'''

MAIN = r'''
static WDMAUD_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Device = {&Extension};
static IRP Irp;
static WDMAUD_DEVICE_INFO Info;
static NTSTATUS Close_(PWDMAUD_CLIENT c, HANDLE h) { Info.hDevice = h; return WdmAudIoctlClose(&Device, &Irp, &Info, c); }
static PWDMAUD_CLIENT Client(int Process)
{
    PWDMAUD_CLIENT c = NULL;
    Current = &Processes[Process];
    WdmAudOpenSysaudio(&Device, &c);
    return c;
}
static HANDLE Pin(PWDMAUD_CLIENT c)
{
    HANDLE h = NewFile(GENERIC_READ);
    return INSERT(c, 0, 0, WAVE_OUT_DEVICE_TYPE, h) == STATUS_SUCCESS ? h : NULL;
}
static void Cleanup(PWDMAUD_CLIENT c)
{
    FILE_OBJECT f = {1, 0, c};
    memset(&Irp, 0, sizeof(Irp));
    Irp.Stack.FileObject = &f;
    WdmAudCleanup(&Device, &Irp);
    WdmAudClose(&Device, &Irp);
}
enum { STATE, FRAME, RESET, POSITION, DUPLICATE, WRITE, READ, REQUESTS };
static NTSTATUS Send(PWDMAUD_CLIENT c, int What, HANDLE h)
{
    static struct _MDL Mdl;
    FILE_OBJECT f = {1, 0, c};
    memset(&Info, 0, sizeof(Info));
    Info.DeviceType = WAVE_OUT_DEVICE_TYPE;
    Info.hDevice = h;
    memset(&Irp, 0, sizeof(Irp));
    Irp.AssociatedIrp.SystemBuffer = &Info;
    Irp.MdlAddress = &Mdl;
    Irp.Stack.FileObject = &f;
    Irp.Stack.MajorFunction = What == WRITE ? IRP_MJ_WRITE : IRP_MJ_READ;
    switch (What)
    {
        case STATE: return WdmAudControlDeviceState(&Device, &Irp, &Info, c);
        case FRAME: return WdmAudFrameSize(&Device, &Irp, &Info, c);
        case RESET: return RESETSTREAM(&Device, &Irp, &Info, c);
        case POSITION: return POSITIONOF(&Device, &Irp, &Info, c);
        case DUPLICATE: return DUPLICATEPIN(&Device, &Irp, &Info, c);
        default: return WdmAudReadWrite(&Device, &Irp);
    }
}
static int Cases, Failures;
static const char *Names[REQUESTS] = {"state", "frame size", "reset", "position", "duplicate", "write", "read"};
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, const char *Request, int (*Test)(int), int Argument)
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        InitializeListHead(&Extension.WdmAudClientList);
        Processes[0].References = Processes[1].References = 1;
        _exit(Test(Argument) && !Wrong && !Locked ? 0 : 1);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s%s%s\n", What, *Request ? ": " : "", Request, WIFSIGNALED(Result) ? " (crash)" : "");
}
/* A request that reaches a pin leaves one reference only while the stream request runs */
static int Reaches(PWDMAUD_CLIENT c, int What, HANDLE h)
{
    PFILE_OBJECT f = FileOf(h);
    LONG Before = f->References;
    return Send(c, What, h) == STATUS_SUCCESS && (What == DUPLICATE ? Duplicates == 1 && DuplicateAccess == GENERIC_READ : f->Requests == 1) &&
           f->References == Before + (What == WRITE || What == READ);
}
static int Refused(PWDMAUD_CLIENT c, int What, HANDLE h)
{
    PFILE_OBJECT f = FileOf(h);
    LONG Before = f->References;
    return !NT_SUCCESS(Send(c, What, h)) && !f->Requests && !Duplicates && f->References == Before;
}
static int Own(int What) { PWDMAUD_CLIENT c = Client(0); return Reaches(c, What, Pin(c)); }
static int SameProcess(int What) { PWDMAUD_CLIENT a = Client(0), b = Client(0); return Reaches(b, What, Pin(a)); }
static int OtherProcess(int What) { PWDMAUD_CLIENT a = Client(0), b = Client(1); return Refused(b, What, Pin(a)); }
static int NoPin(int What) { PWDMAUD_CLIENT c = Client(0); Pin(c); return Refused(c, What, NewFile(GENERIC_READ | GENERIC_WRITE)); }
/* The handle value of a closed pin goes to another file */
static int Reused(int What)
{
    PWDMAUD_CLIENT c = Client(0);
    HANDLE h = Pin(c);
    return Close_(c, h) == STATUS_SUCCESS && !FileOf(h) && NewFile(GENERIC_READ) == h && Refused(c, What, h);
}
static int CloseTwice(int x) { PWDMAUD_CLIENT c = Client(0); HANDLE h = Pin(c); PFILE_OBJECT f = FileOf(h); return Close_(c, h) == STATUS_SUCCESS && !f->References && !NT_SUCCESS(Close_(c, h)); }
static int CloseOther(int x) { PWDMAUD_CLIENT a = Client(0), b = Client(1); HANDLE h = Pin(a); return !NT_SUCCESS(Close_(b, h)) && FileOf(h); }
static int CleanupAll(int x)
{
    PWDMAUD_CLIENT c = Client(1);
    HANDLE h[3];
    PFILE_OBJECT f[3];
    int i;
    for (i = 0; i < 3; i++) h[i] = Pin(c), f[i] = FileOf(h[i]);
    Close_(c, h[1]);
    Cleanup(c);
    return !f[0]->References && !f[1]->References && !f[2]->References && Extension.WdmAudClientList.Flink == &Extension.WdmAudClientList && Processes[1].References == 1;
}
static int SlotAgain(int x)
{
    PWDMAUD_CLIENT c = Client(0);
    HANDLE a = Pin(c), b = Pin(c), d;
    Close_(c, a);
    d = Pin(c);
    return c->NumPins == 2 && Reaches(c, STATE, b) && Reaches(c, STATE, d);
}
static int NoMemory(int x)
{
    PWDMAUD_CLIENT c = Client(0);
    HANDLE h = NewFile(GENERIC_READ);
    FailPool = 1;
    return INSERT(c, 0, 0, WAVE_OUT_DEVICE_TYPE, h) == STATUS_INSUFFICIENT_RESOURCES && FileOf(h)->References == 1 && !c->NumPins;
}
int main(void)
{
    int i;
    for (i = 0; i < REQUESTS; i++)
    {
        Case("pin of this open", Names[i], Own, i);
        /* Nobody duplicates a pin through another open */
        if (i != DUPLICATE) Case("pin of another open in the process", Names[i], SameProcess, i);
        Case("pin of another process", Names[i], OtherProcess, i);
        Case("file that is no pin", Names[i], NoPin, i);
        Case("file with the handle of a closed pin", Names[i], Reused, i);
    }
    Case("second close of a pin", "", CloseTwice, 0);
    Case("close of another client's pin", "", CloseOther, 0);
    Case("cleanup with open pins", "", CleanupAll, 0);
    Case("reuse of a free entry", "", SlotAgain, 0);
    Case("no memory for a new entry", "", NoMemory, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def read(name):
    return (options.root / 'drivers/wdm/audio/legacy/wdmaud' / name).read_text(errors='replace').replace('\r\n', '\n')


def function(source, name, kind='NTSTATUS'):
    return f'static {kind} ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


header, control, support = read('wdmaud.h'), read('control.c'), read('sup.c')
types = [re.search(r'typedef struct\s*\{[^}]*\}\s*' + name + r',[^;]*;\n', header).group(0)
         for name in ('WDMAUD_COMPLETION_CONTEXT', 'WDMAUD_HANDLE', 'WDMAUD_CLIENT', 'EVENT_ENTRY')]
new = 'ReferencePin(' in support
code = [PREFIX, *types]
if new:
    code.append(function(support, 'ReferencePin', 'PFILE_OBJECT'))
code += [function(support, 'InsertPinHandle'), function(support, 'SetIrpIoStatus'), function(read('deviface.c'), 'WdmAudOpenSysaudio'),
         # No case opens a mixer
         '#define WdmAudControlCloseMixer(...) STATUS_SUCCESS\n#define WdmAudCloseMixer(...) TRUE\n',
         *(function(support, name, kind) for name, kind in (('WdmAudCloseHandle', 'BOOLEAN'), ('WdmAudCloseHandles', 'VOID')) if name + '(' in support),
         *(function(control, name) for name in ('WdmAudControlDeviceState', 'WdmAudFrameSize', 'WdmAudResetStream', 'WdmAudDuplicatePinHandle', 'WdmAudIoctlClose', 'WdmAudReadWrite')),
         function(read('mmixer.c'), 'WdmAudGetPosition'), *(function(read('entry.c'), name) for name in ('WdmAudCleanup', 'WdmAudClose'))]
# Master passes no client to some routines
calls = {'RESETSTREAM': ('WdmAudResetStream', 'd, i, n'), 'POSITIONOF': ('WdmAudGetPosition', 'd, i, n'), 'DUPLICATEPIN': ('WdmAudDuplicatePinHandle', 'i, n, c')}
for macro, (name, old) in calls.items():
    code.append(f'#define {macro}(d, i, n, c) {name}({"d, i, n, c" if new else old})')
code.append('#define INSERT(c, ...) InsertPinHandle(' + ('&Extension, ' if new else '') + 'c, __VA_ARGS__)')
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join([*code, MAIN]))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
