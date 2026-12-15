# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that MUP keeps its mailslot blocks while they are in use and frees them once
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

PREFIX = r'''
#include <assert.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NTAPI
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_BAD_NETWORK_PATH ((NTSTATUS)0xC00000BE)
#define RtlMoveMemory memmove
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define TAG_MUP 1
#define NODE_TYPE_VCB 1
#define NODE_TYPE_FCB 2
#define NODE_TYPE_CCB 3
#define NODE_TYPE_MIC 4
#define NODE_STATUS_HEALTHY 1
#define NODE_STATUS_CLEANUP 2
#define FILE_SYSTEM 0x22
#define FILE_DEVICE_DFS 6
#define IRP_MJ_WRITE 4
#define IRP_BUFFERED_IO 0x10
#define IRP_DEALLOCATE_BUFFER 0x20
#define IRP_WRITE_OPERATION 0x200
#define IRP_NOCACHE 1
#define FO_WRITE_THROUGH 0x10
#define FO_NO_INTERMEDIATE_BUFFERING 8
#define SL_WRITE_THROUGH 4
#define DO_BUFFERED_IO 4
#define DO_DIRECT_IO 0x10
#define IO_DISK_INCREMENT 1
#define DISPATCH_LEVEL 2
#define CriticalWorkQueue 0
#define IoReadAccess 0
#define UserMode 1
#define KernelMode 0
#define EXCEPTION_EXECUTE_HANDLER 1
#define FsRtlEnterFileSystem() ((void)0)
#define FsRtlExitFileSystem() ((void)0)
#define ProbeForRead(...) ((void)0)
#define DfsVolumePassThrough(d, i) STATUS_UNSUCCESSFUL
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, BOOLEAN, *PBOOLEAN;
typedef unsigned short USHORT, WCHAR, *PWSTR;
typedef unsigned int ULONG;
typedef int NTSTATUS, LONG, *PNTSTATUS;
typedef struct { long long QuadPart; } LARGE_INTEGER;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Dummy; } SHARE_ACCESS, UNICODE_PREFIX_TABLE_ENTRY, ERESOURCE, MDL, *PMDL;
typedef struct { void (*Routine)(void *); void *Context; } WORK_QUEUE_ITEM;
typedef struct { ULONG Flags, DeviceType, StackSize; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { void *FsContext, *FsContext2; ULONG Flags; LONG References; PDEVICE_OBJECT DeviceObject; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { UCHAR MajorFunction, Flags; PFILE_OBJECT FileObject; struct { struct { ULONG Length; } Write; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
struct _IRP;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(PDEVICE_OBJECT, struct _IRP *, PVOID);
typedef struct _IRP
{
    PMDL MdlAddress; ULONG Flags; struct { void *SystemBuffer; } AssociatedIrp;
    struct { NTSTATUS Status; ULONG Information; } IoStatus; void *UserBuffer; int RequestorMode, Completed;
    struct { struct { PFILE_OBJECT OriginalFileObject; void *Thread; } Overlay; } Tail;
    IO_STACK_LOCATION Stack; PIO_COMPLETION_ROUTINE Routine; void *Context;
} IRP, *PIRP;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static BOOLEAN RemoveEntryList(PLIST_ENTRY e) { PLIST_ENTRY f = e->Flink, b = e->Blink; b->Flink = f; f->Blink = b; return f == b; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
#define IsListEmpty(h) ((h)->Flink == (h))
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
#define InterlockedExchangeAdd(p, n) ((*(p) += (n)) - (n))
static jmp_buf Handler;
static int Caught;
#define _SEH2_TRY if (!(Caught = setjmp(Handler)))
#define _SEH2_EXCEPT(x) else
#define _SEH2_END
#define _SEH2_GetExceptionCode() Caught
#define ExRaiseStatus(s) longjmp(Handler, (s))
#define KeBugCheckEx(...) abort()
enum { NonPagedPool, PagedPool, PagedPoolCacheAligned };
static struct { unsigned char *Memory; size_t Size; int Freed; } Blocks[64];
static int Count, Calls, FailAt, FreedTwice, Held, Checks, Failures;
static void Check(int Good, const char *What)
{
    Checks++;
    if (!Good) { printf("FAIL %s\n", What); Failures++; }
}
static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    if (++Calls == FailAt) return NULL;
    assert(Count < 64);
    Blocks[Count].Size = Size;
    return Blocks[Count++].Memory = calloc(1, Size);
}
static void ExFreePoolWithTag(void *p, ULONG Tag)
{
    int i;
    for (i = 0; i < Count; i++)
        if (Blocks[i].Memory == p && !Blocks[i].Freed) { memset(p, 0xDD, Blocks[i].Size); Blocks[i].Freed = 1; return; }
    FreedTwice++;
}
static int Outstanding(void)
{
    int i, n = 0;
    for (i = 0; i < Count; i++) n += !Blocks[i].Freed;
    return n;
}
static int Touched(void)
{
    int i, n = 0;
    size_t j;
    for (i = 0; i < Count; i++)
        for (j = 0; Blocks[i].Freed && j < Blocks[i].Size; j++) n += Blocks[i].Memory[j] != 0xDD;
    return n;
}
#define ExAllocatePoolWithQuotaTag ExAllocatePoolWithTag
static ERESOURCE MupGlobalLock, MupCcbListLock, MupVcbLock, MupPrefixTableLock;
static BOOLEAN MupEnableDfs;
static LIST_ENTRY MupPrefixList;
static int MupPrefixTable;
static void ExAcquireResourceExclusiveLite(ERESOURCE *r, BOOLEAN w) { Held++; }
static void ExReleaseResourceLite(ERESOURCE *r) { Held--; }
#define RtlRemoveUnicodePrefix(t, e) ((void)0)
#define IoRemoveShareAccess(f, s) ((void)0)
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoGetNextIrpStackLocation(i) (&(i)->Stack)
#define IoGetRelatedDeviceObject(f) ((f)->DeviceObject)
#define IoMarkIrpPending(i) ((void)0)
#define IoCompleteRequest(i, b) ((i)->Completed++)
#define ObDereferenceObject(o) ((o)->References--)
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((i)->Routine = (r), (i)->Context = (c))
static PIRP IoAllocateIrp(ULONG s, BOOLEAN q) { return ExAllocatePoolWithTag(0, sizeof(IRP), 0); }
#define IoFreeIrp(i) ExFreePoolWithTag((i), 0)
static PMDL IoAllocateMdl(void *b, ULONG l, BOOLEAN s, BOOLEAN q, PIRP i) { return i->MdlAddress = ExAllocatePoolWithTag(0, sizeof(MDL), 0); }
#define IoFreeMdl(m) ExFreePoolWithTag((m), 0)
#define MmProbeAndLockPages(m, a, o) ((void)0)
#define MmUnlockPages(m) ((void)0)
static int Irql, Sent;
static WORK_QUEUE_ITEM *Queued;
#define KeGetCurrentIrql() Irql
#define ExInitializeWorkItem(w, r, c) ((w)->Routine = (r), (w)->Context = (c))
#define ExQueueWorkItem(w, q) (Queued = (w))
static NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP i);
'''

MAIN = r'''
static enum { Complete, Refuse, Pend, CloseInside } Lower;
static PIRP Waiting[4];
static MUP_FCB *TheFcb;
static FILE_OBJECT Slots[2];
static DEVICE_OBJECT Mup, Net;
static IRP Request;
static FILE_OBJECT File;
static void Finish(PIRP i, NTSTATUS s) { i->IoStatus.Status = s; i->Routine(&Net, i, i->Context); }
static NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP i)
{
    Sent++;
    if (Lower == Refuse) { Finish(i, STATUS_INVALID_DEVICE_REQUEST); return STATUS_INVALID_DEVICE_REQUEST; }
    if (Lower == Pend) { Waiting[Sent - 1] = i; return STATUS_PENDING; }
    if (Lower == CloseInside && Sent == 1) MupCleanupFcb(&Mup, NULL, TheFcb);
    Finish(i, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}
static void Open(void)
{
    int i;
    TheFcb = MupCreateFcb();
    for (i = 0; i < 2; i++)
    {
        PMUP_CCB Ccb = MupCreateCcb();
        Slots[i].References = 1;
        Slots[i].DeviceObject = Ccb->DeviceObject = &Net;
        Ccb->FileObject = &Slots[i];
        Ccb->Fcb = TheFcb;
        TheFcb->NodeReferences++;
        InsertTailList(&TheFcb->CcbList, &Ccb->CcbListEntry);
    }
    File.FsContext = TheFcb;
    Request.Stack.FileObject = &File;
    Request.Stack.MajorFunction = IRP_MJ_WRITE;
    Request.Stack.Parameters.Write.Length = 4;
    Request.UserBuffer = "abcd";
}
static void Write(void) { MupForwardIoRequest(&Mup, &Request); }
static void Closed(int Expected)
{
    MupDereferenceFcb(TheFcb);
    Check(Request.Completed == Expected, "the write is completed exactly once");
    Check(!Slots[0].References && !Slots[1].References, "every mailslot is released once");
    Check(!Outstanding(), "every block is freed");
}
int main(int argc, char **argv)
{
    int Case = atoi(argv[1]), Kind = argc > 2 ? atoi(argv[2]) : 0;
    Net.Flags = Kind == 0 ? DO_BUFFERED_IO : Kind == 1 ? DO_DIRECT_IO : 0;
    switch (Case)
    {
        case 0:
            Open(); MupCleanupFcb(&Mup, NULL, TheFcb); Closed(0);
            break;
        case 1:
            Open(); Lower = Refuse; Write();
            Check(Sent == 2, "every mailslot gets the write");
            Check(Request.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST, "the failure is reported");
            MupCleanupFcb(&Mup, NULL, TheFcb); Closed(1);
            break;
        case 2:
            Open(); Lower = Pend; Write();
            Check(Sent == 2 && !Request.Completed, "the write waits for both mailslots");
            MupCleanupFcb(&Mup, NULL, TheFcb);
            Finish(Waiting[0], STATUS_SUCCESS); Finish(Waiting[1], STATUS_SUCCESS); Closed(1);
            break;
        case 3:
            Open(); Lower = CloseInside; Write();
            Closed(1);
            break;
        case 4:
            Open(); Lower = Pend; Write(); Irql = DISPATCH_LEVEL;
            for (Kind = 0; Kind < 2; Kind++)
            {
                Finish(Waiting[Kind], STATUS_SUCCESS);
                Check(Queued != NULL, "the completion is moved to a thread");
                Irql = 0; Queued->Routine(Queued->Context); Queued = NULL; Irql = DISPATCH_LEVEL;
            }
            Irql = 0; MupCleanupFcb(&Mup, NULL, TheFcb); Closed(1);
            break;
        case 5:
        {
            MUP_VCB Vcb = {NODE_TYPE_VCB, NODE_STATUS_HEALTHY, 1};
            File.FsContext = &Vcb; Request.Stack.FileObject = &File; Write();
            Check(Request.Completed == 1 && Request.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST, "a write on the volume is refused");
            Check(Vcb.NodeReferences == 1, "a refused write keeps no reference on the volume");
            break;
        }
        case 6:
            Open(); FailAt = Calls + 1 + Kind; Net.Flags = DO_BUFFERED_IO; Write(); FailAt = 0;
            Check(Request.Completed == 1, "a write without memory is completed");
            MupCleanupFcb(&Mup, NULL, TheFcb); Closed(1);
            break;
        case 7:
        {
            PMUP_PFX Prefix;
            int i;
            InitializeListHead(&MupPrefixList);
            for (i = 0; i < 3; i++)
            {
                Prefix = ExAllocatePoolWithTag(0, sizeof(*Prefix), 0);
                Prefix->NodeReferences = 1; Prefix->InTable = TRUE;
                InsertTailList(&MupPrefixList, &Prefix->PrefixListEntry);
            }
            MupInvalidatePrefixTable();
            Check(!Outstanding() && IsListEmpty(&MupPrefixList), "every known prefix is removed");
            break;
        }
        case 8:
            Open(); TheFcb->NodeStatus = NODE_STATUS_CLEANUP;
            _SEH2_TRY { MupCleanupFcb(&Mup, NULL, TheFcb); } _SEH2_EXCEPT(1) { }
            break;
    }
    Check(!Held, "every lock is released");
    Check(!FreedTwice, "no block is freed twice");
    Check(!Touched(), "no freed block is written");
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''

NAMES = ('MupCreateCcb', 'MupCreateFcb', 'MupAllocateMasterIoContext', 'MupFreeNode', 'MupDecodeFileObject',
         'MupDereferenceFcb', 'MupDereferenceCcb', 'MupReferenceNextCcb', 'MupDereferenceVcb',
         'MupDereferenceMasterIoContext', 'MupDereferenceUncProvider', 'MupDereferenceKnownPrefix',
         'MupRemoveKnownPrefixEntry', 'MupInvalidatePrefixTable', 'MupCleanupFcb',
         'CommonForwardedIoCompletionRoutine', 'DeferredForwardedIoCompletionRoutine',
         'ForwardedIoCompletionRoutine', 'BuildAndSubmitIrp', 'MupForwardIoRequest')
OPTIONAL = {'MupReferenceNextCcb'}
CASES = [('close', 0, 0), ('refused write, buffered', 1, 0), ('refused write, direct', 1, 1),
         ('refused write, neither', 1, 2), ('close before the write ends', 2, 0),
         ('close while the write is sent', 3, 0), ('write ends at DISPATCH_LEVEL', 4, 0),
         ('write on the volume', 5, 0), ('no memory for the write', 6, 0), ('no memory for the context', 6, 1),
         ('no memory for the request', 6, 2), ('no memory for the data', 6, 3), ('prefix table', 7, 0),
         ('second cleanup', 8, 0)]


def function(source, name):
    match = re.search(r'(?m)^[A-Z][\w *]*\n(?:NTAPI\n)?' + name + r'\([^;{]*?\)\s*\{.*?^\}', source, re.S)
    if not match:
        assert name in OPTIONAL, name
        return ''
    return 'static ' + match.group(0) + '\n\n'


def structure(source, name):
    return re.search(r'typedef struct _' + name + r'\n\{.*?^\}[^;]*;', source, re.S | re.M).group(0) + '\n'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    folder = args.root / 'drivers/filesystems/mup'
    code = (folder / 'mup.c').read_text(encoding='latin-1')
    header = (folder / 'mup.h').read_text(encoding='latin-1')
    text = PREFIX + ''.join(structure(header, n) for n in
                            ('MUP_VCB', 'MUP_FCB', 'MUP_CCB', 'MUP_MIC', 'MUP_UNC', 'MUP_PFX', 'FORWARDED_IO_CONTEXT'))
    text += ''.join(function(code, n) for n in NAMES) + MAIN
    checks = failures = 0
    with tempfile.TemporaryDirectory() as folder:
        source, program = Path(folder, 'test.c'), Path(folder, 'test')
        source.write_text(text)
        subprocess.run([args.cc, '-std=gnu11', '-w', '-g', str(source), '-o', str(program)], check=True)
        for name, case, kind in CASES:
            try:
                run = subprocess.run([str(program), str(case), str(kind)], capture_output=True, text=True, timeout=10)
                total = re.search(r'(\d+) checks, (\d+) failures', run.stdout)
                lines = [line[5:] for line in run.stdout.splitlines() if line.startswith('FAIL ')]
            except subprocess.TimeoutExpired:
                total, lines = None, []
            if not total:
                lines.append('the driver code crashes or never ends')
            checks += int(total.group(1)) if total else 1
            failures += len(lines)
            for line in lines:
                print(f'FAIL {name}: {line}')
    print(f'{checks} checks, {failures} failures')
    return failures != 0


if __name__ == '__main__':
    sys.exit(main())
