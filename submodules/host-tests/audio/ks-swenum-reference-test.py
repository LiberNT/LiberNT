# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a failed rescan of a software bus device leaves an existing entry in place
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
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
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define NonPagedPool 0
#define wcslen TestWcslen
#define wcscpy TestWcscpy
#define wcscat TestWcscat
#define _wcsicmp TestWcsicmp
typedef int NTSTATUS, BOOLEAN;
typedef unsigned int ULONG;
typedef size_t SIZE_T;
typedef unsigned char KIRQL;
typedef unsigned short USHORT, WCHAR, *LPWSTR;
typedef const WCHAR *PCWSTR;
typedef void *PVOID, *HANDLE, *PHANDLE, *PDEVICE_OBJECT;
typedef int KSPIN_LOCK;
typedef struct { unsigned char b[16]; } GUID;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { LIST_ENTRY Entry; LIST_ENTRY DeviceInterfaceList; LIST_ENTRY IrpPendingList; PDEVICE_OBJECT PDO; int DeviceState; GUID DeviceGuid;
                 LPWSTR PDODeviceName, DeviceName, BusId; long long TimeCreated, TimeExpired; LPWSTR Instance; } BUS_DEVICE_ENTRY, *PBUS_DEVICE_ENTRY;
typedef struct { struct { LIST_ENTRY Entry; } Common; KSPIN_LOCK Lock; } BUS_ENUM_DEVICE_EXTENSION, *PBUS_ENUM_DEVICE_EXTENSION;
typedef NTSTATUS (*PKSP_BUS_ENUM_CALLBACK)(PHANDLE, PBUS_ENUM_DEVICE_EXTENSION, PBUS_DEVICE_ENTRY, LPWSTR, LPWSTR);

static size_t TestWcslen(PCWSTR s) { size_t n = 0; while (s[n]) n++; return n; }
static LPWSTR TestWcscpy(LPWSTR d, PCWSTR s) { size_t i = 0; do d[i] = s[i]; while (s[i++]); return d; }
static LPWSTR TestWcscat(LPWSTR d, PCWSTR s) { TestWcscpy(d + TestWcslen(d), s); return d; }
static int TestWcsicmp(PCWSTR a, PCWSTR b)
{
    for (;; a++, b++)
    {
        WCHAR x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y || !x)
            return x - y;
    }
}
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static void RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}
static void RtlInitUnicodeString(PUNICODE_STRING s, PCWSTR t) { s->Buffer = (WCHAR *)t; s->Length = s->MaximumLength = (USHORT)(TestWcslen(t) * 2); }
static NTSTATUS RtlGUIDFromString(PUNICODE_STRING s, GUID *g) { memset(g, 0, sizeof(*g)); return STATUS_SUCCESS; }
static void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *o) { }
static void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL o) { }

static void *Freed[64];
static int FreedCount;
static PVOID AllocateItem(int Pool, size_t Size) { return calloc(1, Size); }
static void FreeItem(PVOID Item) { Freed[FreedCount++] = Item; }
static int WasFreed(PVOID Item)
{
    int i;
    for (i = 0; i < FreedCount; i++)
        if (Freed[i] == Item)
            return 1;
    return 0;
}

static LIST_ENTRY NewInterface;
static NTSTATUS EnumerationStatus;
static int AddInterface, Removed;
static NTSTATUS KspCreateDeviceAssociation(PHANDLE Key, PBUS_ENUM_DEVICE_EXTENSION Bus, PBUS_DEVICE_ENTRY Entry, LPWSTR Id, LPWSTR Ref) { return STATUS_SUCCESS; }
static NTSTATUS KspEnumerateBusRegistryKeys(PHANDLE Key, LPWSTR Id, PKSP_BUS_ENUM_CALLBACK Callback, PBUS_ENUM_DEVICE_EXTENSION Bus, PBUS_DEVICE_ENTRY Entry)
{
    if (AddInterface)
        InsertTailList(&Entry->DeviceInterfaceList, &NewInterface);
    return EnumerationStatus;
}
static void KspRemoveDeviceAssociations(PBUS_DEVICE_ENTRY Entry)
{
    Removed++;
    InitializeListHead(&Entry->DeviceInterfaceList);
}
'''

MAIN = r'''
static int Checks, Failures;
static void Check(int Ok, const char *What)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL %s\n", What);
    }
}

static WCHAR DeviceId[] = L"{96E080C7-143C-11D1-B40F-00A0C9223196}";
static WCHAR InterfaceId[] = L"{DEADBEEF-0000-0000-0000-000000000001}";

static BUS_ENUM_DEVICE_EXTENSION Bus;
static PBUS_DEVICE_ENTRY Existing;
static LIST_ENTRY OldInterface;

static void Setup(void)
{
    static WCHAR Name[96];
    FreedCount = Removed = 0;
    InitializeListHead(&Bus.Common.Entry);
    Existing = calloc(1, sizeof(BUS_DEVICE_ENTRY));
    TestWcscpy(Name, DeviceId);
    TestWcscat(Name, L"&");
    TestWcscat(Name, InterfaceId);
    Existing->DeviceName = Name;
    Existing->BusId = DeviceId;
    InitializeListHead(&Existing->DeviceInterfaceList);
    InitializeListHead(&Existing->IrpPendingList);
    InsertTailList(&Existing->DeviceInterfaceList, &OldInterface);
    InsertTailList(&Bus.Common.Entry, &Existing->Entry);
}

static int StillListed(void)
{
    return Bus.Common.Entry.Flink == &Existing->Entry && !WasFreed(Existing) && !WasFreed(Existing->DeviceName) &&
           !WasFreed(Existing->BusId);
}

int main(void)
{
    HANDLE Key = NULL;
    NTSTATUS Status;

    Setup();
    EnumerationStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    AddInterface = 0;
    Status = KspCreateDeviceReference(&Key, &Bus, NULL, InterfaceId, DeviceId);
    Check(Status == STATUS_OBJECT_NAME_NOT_FOUND && StillListed() && Removed == 0 && Existing->DeviceInterfaceList.Flink == &OldInterface,
          "a failed rescan freed or emptied a device entry that is still on the bus list");

    Setup();
    RemoveEntryList(&OldInterface);
    EnumerationStatus = STATUS_SUCCESS;
    Status = KspCreateDeviceReference(&Key, &Bus, NULL, InterfaceId, DeviceId);
    Check(Status == STATUS_INVALID_DEVICE_STATE && StillListed(),
          "a rescan that found no interface freed a device entry that is still on the bus list");

    Setup();
    RemoveEntryList(&Existing->Entry);
    EnumerationStatus = STATUS_OBJECT_NAME_NOT_FOUND;
    Status = KspCreateDeviceReference(&Key, &Bus, NULL, InterfaceId, DeviceId);
    Check(!NT_SUCCESS(Status) && IsListEmpty(&Bus.Common.Entry) && FreedCount >= 3,
          "a new device entry whose scan failed was kept");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?ms)^' + re.escape(name) + r'\([^;{]*?\)\n(?:/\*.*?\*/\n)?\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w ]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'drivers/ksfilter/ks/swenum.c').read_text(errors='replace').replace('\r\n', '\n')
code = PREFIX + function(source, 'KspCreateDeviceReference') + MAIN
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(code)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
