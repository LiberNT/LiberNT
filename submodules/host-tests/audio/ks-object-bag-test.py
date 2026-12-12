# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that kernel streaming changes a device's list of object bags only under the bag mutex
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#define IN
#define OUT
#define NTAPI
#define KSDDKAPI
#define VOID void
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
typedef void *PVOID, *KSOBJECT_BAG;
typedef int NTSTATUS, BOOLEAN;
typedef unsigned int ULONG;
typedef struct { int Owned; } KMUTEX, *PRKMUTEX;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { LIST_ENTRY Entry, ObjectList; PRKMUTEX BagMutex; PVOID DeviceHeader; } KSIOBJECT_BAG, *PKSIOBJECT_BAG;
typedef struct { LIST_ENTRY Entry; PVOID Item; ULONG References; void (*Free)(PVOID); } KSIOBJECT_BAG_ENTRY, *PKSIOBJECT_BAG_ENTRY;
typedef struct IKsDevice { struct IKsDeviceVtbl *lpVtbl; } IKsDevice;
struct IKsDeviceVtbl { NTSTATUS (*InitializeObjectBag)(IKsDevice *, PKSIOBJECT_BAG, PRKMUTEX); };
typedef struct { int Unused; } KSDEVICE, *PKSDEVICE;
typedef struct { struct { PVOID OuterUnknown; } BasicHeader; KSDEVICE KsDevice; KMUTEX BagMutex; LIST_ENTRY ObjectBags; } KSIDEVICE_HEADER, *PKSIDEVICE_HEADER;
enum { Executive, KernelMode, NonPagedPool };

static KSIDEVICE_HEADER Device;
static void Fail(const char *Text) { printf("FAIL %s\n", Text); exit(1); }
static NTSTATUS KeWaitForSingleObject(PRKMUTEX Mutex, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout) { Mutex->Owned++; return 0; }
static int KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    if (--Mutex->Owned < 0) Fail("a mutex was released that nobody held");
    return 0;
}
static void CheckOwned(PLIST_ENTRY Entry)
{
    PLIST_ENTRY Walk = Entry;

    do
    {
        if (Walk == &Device.ObjectBags && !Device.BagMutex.Owned) Fail("the device's bag list changed without its mutex");
        Walk = Walk->Flink;
    } while (Walk != Entry);
}
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    CheckOwned(Head);
    Entry->Flink = Head, Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry, Head->Blink = Entry;
}
static void RemoveEntryList(PLIST_ENTRY Entry)
{
    CheckOwned(Entry);
    Entry->Blink->Flink = Entry->Flink, Entry->Flink->Blink = Entry->Blink;
}
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head) { PLIST_ENTRY Entry = Head->Flink; RemoveEntryList(Entry); return Entry; }
static PVOID AllocateItem(int Pool, size_t Size) { return calloc(1, Size); }
static void FreeItem(PVOID Item) { free(Item); }
static ULONG KspGetObjectItemReferenceCount(PKSIDEVICE_HEADER Header, PVOID Item) { return 0; }
'''

MAIN = r'''
static struct IKsDeviceVtbl Vtbl = { IKsDevice_fnInitializeObjectBag };
int main(int Count, char **Arguments)
{
    KSOBJECT_BAG Bag = NULL;
    PKSIOBJECT_BAG First = calloc(1, sizeof(*First));
    IKsDevice *Interface = (IKsDevice *)&Device.BasicHeader.OuterUnknown;

    Device.BasicHeader.OuterUnknown = &Vtbl;
    InitializeListHead(&Device.ObjectBags);
    if (atoi(Arguments[1]) == 0)
    {
        if (Interface->lpVtbl->InitializeObjectBag(Interface, First, NULL)) Fail("the bag was not initialized");
        if (Device.ObjectBags.Flink != &First->Entry || First->BagMutex != &Device.BagMutex) Fail("the bag is not linked");
        KsFreeObjectBag(First);
    }
    else
    {
        Device.BagMutex.Owned = 1;
        if (KsAllocateObjectBag(&Device.KsDevice, &Bag)) Fail("no bag was allocated");
        if (!Bag) Fail("the new bag was not returned");
        if (Device.ObjectBags.Flink != &((PKSIOBJECT_BAG)Bag)->Entry) Fail("another bag was returned");
        KsFreeObjectBag(Bag);
        Device.BagMutex.Owned--;
    }
    if (!IsListEmpty(&Device.ObjectBags)) Fail("the bag is still linked");
    if (Device.BagMutex.Owned) Fail("the mutex is still held");
    return 0;
}
'''

CASES = {'list_lock': 0, 'allocate': 1}


def function(source, result, name):
    return re.search(r'^' + result + r'\nNTAPI\n' + name + r'\(.*?^\}\n', source, re.M | re.S).group(0)


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
device, bag = ((options.root / 'drivers/ksfilter/ks' / name).read_text(errors='replace').replace('\r\n', '\n')
               for name in ('device.c', 'bag.c'))
code = (function(device, 'NTSTATUS', 'IKsDevice_fnInitializeObjectBag') + function(bag, 'NTSTATUS', 'KsAllocateObjectBag') +
        function(bag, 'VOID', 'KsFreeObjectBag'))
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + code + MAIN)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)],
                   check=True)
    raise SystemExit(1 if subprocess.run([str(binary), str(CASES[options.case])]).returncode else 0)
