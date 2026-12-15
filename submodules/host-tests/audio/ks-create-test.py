# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that kernel streaming answers every open request, also those that match nothing
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define IN
#define OUT
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
typedef int32_t NTSTATUS, LONG;
typedef uint32_t ULONG;
typedef uint16_t USHORT, WCHAR, *LPWSTR;
typedef unsigned char UCHAR, BOOLEAN;
typedef char *PCHAR;
typedef void *PVOID;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct LIST { struct LIST *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct FILE_ { UNICODE_STRING FileName; struct FILE_ *RelatedFileObject; PVOID FsContext2; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { PFILE_OBJECT FileObject; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; uintptr_t Information; } IoStatus; IO_STACK_LOCATION Stack; PVOID Item; int Done, Locked; NTSTATUS Final; } IRP, *PIRP;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef NTSTATUS CREATE(PDEVICE_OBJECT, PIRP);
typedef struct { CREATE *Create; PVOID Context; UNICODE_STRING ObjectClass; ULONG Flags; } KSOBJECT_CREATE_ITEM, *PKSOBJECT_CREATE_ITEM;
typedef struct { LIST_ENTRY Entry; PKSOBJECT_CREATE_ITEM CreateItem; } CREATE_ITEM_ENTRY, *PCREATE_ITEM_ENTRY;
typedef struct { struct { PVOID OuterUnknown; } BasicHeader; LIST_ENTRY ItemList; } KSIDEVICE_HEADER, *PKSIDEVICE_HEADER;
typedef struct { ULONG Type; LIST_ENTRY ItemList; } KSIOBJECT_HEADER, *PKSIOBJECT_HEADER;
typedef struct { PKSIDEVICE_HEADER DeviceHeader; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef int IKsDevice;
#define KSCREATE_ITEM_WILDCARD 2
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define IO_NO_INCREMENT 0
#define KSCREATE_ITEM_IRP_STORAGE(Irp) ((Irp)->Item)
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
static int Held;
#define IKsDevice_fnAcquireDevice(d) ((void)(d), Held++)
#define IKsDevice_fnReleaseDevice(d) ((void)(d), Held--)
static void IoCompleteRequest(PIRP i, int b) { (void)b; i->Done++; i->Locked = Held; i->Final = i->IoStatus.Status; }
#define CompleteRequest IoCompleteRequest
static LONG RtlCompareUnicodeString(PUNICODE_STRING a, PUNICODE_STRING b, BOOLEAN Fold) { (void)Fold; return a->Length != b->Length || memcmp(a->Buffer, b->Buffer, a->Length); }
'''

HARNESS = r'''
static int Cases, Failures, Created;
static NTSTATUS Answer;
static sigjmp_buf Back;
static void Fault(int s) { (void)s; siglongjmp(Back, 1); }
static NTSTATUS Make(PDEVICE_OBJECT d, PIRP i)
{
    (void)d;
    Created++;
    i->IoStatus.Status = Answer;
    if (Answer != STATUS_PENDING) IoCompleteRequest(i, 0);
    return Answer;
}
static WCHAR Pin[] = { 'P', 'i', 'n' }, PinPath[] = { 'P', 'i', 'n', '\\', 'x' }, Wave[] = { 'W', 'a', 'v', 'e' }, WavePath[] = { '\\', 'W', 'a', 'v', 'e' }, Other[] = { '\\', 'N', 'o', 'n', 'e' }, OtherPin[] = { 'N', 'o', '\\', 'x' };
#define NAME(x) { sizeof(x), sizeof(x), x }
#define NONE { 0, 0, NULL }
static void Fill(PLIST_ENTRY h, CREATE_ITEM_ENTRY *e, PKSOBJECT_CREATE_ITEM i) { e->CreateItem = i; h->Flink = h->Blink = &e->Entry; e->Entry.Flink = e->Entry.Blink = h; }
static void Case(const char *What, CREATE *Open, UNICODE_STRING Name, int Relative, int Header, NTSTATUS From, NTSTATUS Expected, int Calls)
{
    KSOBJECT_CREATE_ITEM Filter = { Make, NULL, NAME(Wave), 0 }, OnFilter = { Make, NULL, NAME(Pin), 0 };
    CREATE_ITEM_ENTRY A, B;
    KSIDEVICE_HEADER Device = { { &Device }, { NULL, NULL } };
    KSIOBJECT_HEADER Object = { 1, { NULL, NULL } };
    DEVICE_EXTENSION Extension = { &Device };
    DEVICE_OBJECT DeviceObject = { &Extension };
    FILE_OBJECT Parent = { NONE, NULL, Header ? &Object : NULL }, File = { Name, Relative ? &Parent : NULL, NULL };
    IRP Irp;
    volatile NTSTATUS Status = 1;

    Fill(&Device.ItemList, &A, &Filter);
    Fill(&Object.ItemList, &B, &OnFilter);
    memset(&Irp, 0, sizeof(Irp));
    Irp.Stack.FileObject = &File;
    Irp.IoStatus.Information = 77;
    Created = Held = 0;
    Answer = From;
    Cases++;
    if (sigsetjmp(Back, 1))
    {
        Failures++;
        printf("FAIL %s: it follows a pointer that is NULL\n", What);
        return;
    }
    Status = Open(&DeviceObject, &Irp);
    if (Status != Expected || Created != Calls || Held != 0 || Irp.Done != (Expected != STATUS_PENDING) ||
        (Irp.Done && Irp.Final != Expected) || (!Calls && (Irp.Locked || (!NT_SUCCESS(Expected) && Irp.IoStatus.Information))))
    {
        Failures++;
        printf("FAIL %s: returned 0x%08x, completed %d time(s) with 0x%08x\n", What, (unsigned)Status, Irp.Done, (unsigned)Irp.Final);
    }
}
static void All(const char *Who, CREATE *Open, NTSTATUS Missing)
{
    UNICODE_STRING None = NONE, Known = NAME(WavePath), Unknown = NAME(Other), KnownPin = NAME(PinPath), UnknownPin = NAME(OtherPin);

    printf("%s\n", Who);
    Case("a device without a name", Open, None, 0, 0, 0, STATUS_SUCCESS, 0);
    Case("a filter that exists", Open, Known, 0, 0, STATUS_SUCCESS, STATUS_SUCCESS, 1);
    Case("a filter that refuses", Open, Known, 0, 0, STATUS_UNSUCCESSFUL, STATUS_UNSUCCESSFUL, 1);
    Case("a filter that answers later", Open, Known, 0, 0, STATUS_PENDING, STATUS_PENDING, 1);
    Case("a filter that does not exist", Open, Unknown, 0, 0, 0, Missing, 0);
    Case("a pin that exists", Open, KnownPin, 1, 1, STATUS_SUCCESS, STATUS_SUCCESS, 1);
    Case("a pin that does not exist", Open, UnknownPin, 1, 1, 0, Missing, 0);
    Case("a pin of a device without a name", Open, KnownPin, 1, 0, 0, Missing, 0);
}
int main(void)
{
    struct sigaction s;

    memset(&s, 0, sizeof(s));
    s.sa_handler = Fault;
    sigaction(SIGSEGV, &s, NULL);
    sigaction(SIGBUS, &s, NULL);
    All("KspCreate", KspCreate, STATUS_UNSUCCESSFUL);
    All("IKsDevice_Create", IKsDevice_Create, STATUS_NOT_FOUND);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', required=True)
    parser.add_argument('--cc', required=True)
    args = parser.parse_args()
    parts = []
    for file, name in (('irp.c', 'FindMatchingCreateItem'), ('irp.c', 'KspCreate'), ('device.c', 'IKsDevice_Create')):
        source = (Path(args.root) / 'drivers/ksfilter/ks' / file).read_text(encoding='latin-1')
        match = re.search(r'(?ms)^NTSTATUS\n(?:NTAPI\n)?' + name + r'\(\n.*?^\}\n', source)
        if not match:
            raise SystemExit(name + ' was not found in ' + file)
        parts.append(match.group(0))
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'test.c'
        binary = Path(temp) / 'test'
        text = (PREFIX + '\n'.join(parts) + HARNESS).replace("L'\\\\'", "u'\\\\'")
        path.write_text(text, encoding='latin-1')
        subprocess.run([args.cc, '-std=gnu11', '-w', '-o', str(binary), str(path)], check=True)
        raise SystemExit(subprocess.run([str(binary)]).returncode)


main()
