# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the redirector's RxMarkFobxOnCleanup always tells its caller whether to purge
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import pathlib
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef int LONG, NTSTATUS;
typedef void *PVOID;
typedef union { long long QuadPart; } LARGE_INTEGER;
#define TRUE 1
#define VOID void
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define PAGED_CODE()
#define ASSERT(x)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define SetFlag(f, b) ((f) |= (b))
#define FILE_DEVICE_DISK 7
#define RDBSS_NTC_STORAGE_TYPE_FILE 0xeb07
#define FOBX_FLAG_MARKED_AS_DORMANT 0x1
#define RDBSS_SCAVENGER_INACTIVE 0
#define RDBSS_SCAVENGER_DORMANT 1

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}

typedef struct { int State; LONG NumberOfDormantFiles; LONG MaximumNumberOfDormantFiles; LIST_ENTRY ClosePendingFobxsList;
                 int WorkItem; ULONG TimeLimit; } RDBSS_SCAVENGER, *PRDBSS_SCAVENGER;
typedef struct { PRDBSS_SCAVENGER pRdbssScavenger; } RDBSS_DEVICE_OBJECT;
typedef struct { ULONG DeviceType; } NET_ROOT;
typedef struct { NET_ROOT *pNetRoot; } V_NET_ROOT;
typedef struct { USHORT NodeTypeCode; RDBSS_DEVICE_OBJECT *RxDeviceObject; V_NET_ROOT *VNetRoot; } FCB, *PFCB;
typedef struct { PFCB pFcb; } SRV_OPEN;
typedef struct { SRV_OPEN *pSrvOpen; ULONG Flags; LIST_ENTRY ClosePendingList; LARGE_INTEGER CloseTime; } FOBX, *PFOBX;

#define NodeType(p) ((p)->NodeTypeCode)
#define NodeTypeIsFcb(p) 1
#define RX_GET_MRX_FCB(p) (p)
static void RxAcquireScavengerMutex(void) {}
static void RxReleaseScavengerMutex(void) {}
static void KeQueryTickCount(LARGE_INTEGER *Count) { Count->QuadPart = 1; }
static void RxReferenceNetFobx(PFOBX Fobx) {}
static NTSTATUS RxPurgeFobxFromCache(PFOBX Fobx) { return STATUS_SUCCESS; }
static PVOID RxFileSystemDeviceObject, RxScavengerTimerRoutine;
static void RxPostOneShotTimerRequest(PVOID a, PVOID b, PVOID c, PVOID d, ULONG e) {}
'''

MAIN = r'''
static RDBSS_SCAVENGER Scavenger;
static RDBSS_DEVICE_OBJECT Device = { &Scavenger };
static NET_ROOT DiskRoot = { FILE_DEVICE_DISK }, PipeRoot = { 0x11 };
static V_NET_ROOT DiskVNetRoot = { &DiskRoot }, PipeVNetRoot = { &PipeRoot };

/* NeedPurge starts TRUE, as the stack of a caller that does not set it may hold */
static BOOLEAN Mark(PFOBX Fobx)
{
    BOOLEAN NeedPurge = TRUE;

    RxMarkFobxOnCleanup(Fobx, &NeedPurge);
    return NeedPurge;
}

int main(void)
{
    FCB File = { RDBSS_NTC_STORAGE_TYPE_FILE, &Device, &DiskVNetRoot }, Pipe = { RDBSS_NTC_STORAGE_TYPE_FILE, &Device, &PipeVNetRoot };
    SRV_OPEN FileOpen = { &File }, PipeOpen = { &Pipe };
    FOBX First = { &FileOpen }, Second = { &FileOpen }, PipeFobx = { &PipeOpen };
    int Checks = 0, Failures = 0;

    memset(&Scavenger, 0, sizeof(Scavenger));
    InitializeListHead(&Scavenger.ClosePendingFobxsList);
    Scavenger.MaximumNumberOfDormantFiles = 1;

#define CHECK(Ok, What) do { Checks++; if (!(Ok)) { Failures++; printf("FAIL %s\n", What); } } while (0)
    CHECK(Mark(NULL) == FALSE, "a cleanup without a FOBX was told to purge");
    CHECK(Mark(&PipeFobx) == FALSE, "a FOBX that is not a disk file was told to purge");
    CHECK(Mark(&First) == FALSE, "the first dormant disk file was told to purge");
    CHECK(Mark(&Second) == TRUE, "a disk file whose FCB holds the oldest dormant FOBX was not told to purge");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    signature = source.index('\n' + name + '(')
    start = source.rfind('\n\n', 0, signature) + 2
    return source[start:source.index('\n}\n', signature) + 3]


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (pathlib.Path(options.root) / 'sdk/lib/drivers/rxce/rxce.c').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + function(source, 'RxMarkFobxOnCleanup') + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = pathlib.Path(temp) / 'test.c', pathlib.Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
