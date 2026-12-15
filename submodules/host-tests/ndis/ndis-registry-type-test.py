# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that NDIS refuses an Export value that is not a string
# COPYRIGHT:   Copyright 2026 LiberNT
#
# The stand-in RtlQueryRegistryValues follows the rules that the Microsoft Learn page
# "RtlQueryRegistryValues function (wdm.h)" gives for RTL_QUERY_REGISTRY_DIRECT and
# RTL_QUERY_REGISTRY_TYPECHECK: with TYPECHECK the type in the high byte of DefaultType must match the
# stored type or the call fails; without it a non-string value of at most sizeof(ULONG) bytes is stored
# at EntryContext as it is, and a string value is stored in the UNICODE_STRING that EntryContext points at.
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define NDIS_STATUS_FAILURE ((NTSTATUS)0xC0000001)
#define RTL_QUERY_REGISTRY_REQUIRED 0x00000004
#define RTL_QUERY_REGISTRY_NOEXPAND 0x00000010
#define RTL_QUERY_REGISTRY_DIRECT 0x00000020
#define RTL_QUERY_REGISTRY_TYPECHECK 0x00000100
#define RTL_QUERY_REGISTRY_TYPECHECK_SHIFT 24
#define RTL_REGISTRY_CONTROL 2
#define REG_NONE 0
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define REG_DWORD 4
#define REG_MULTI_SZ 7
#define PagedPool 1
#define NDIS6_ADAPTER_TAG 0
#define DevicePropertyDriverKeyName 10
#define NDIS_DbgPrint(l, x) ((void)0)
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef int NTSTATUS, LONG;
typedef unsigned int ULONG, *PULONG;
typedef unsigned short USHORT, WCHAR;
typedef const WCHAR *PCWSTR;
typedef void *PVOID, *PDEVICE_OBJECT, *PDRIVER_OBJECT, *PLOGICAL_ADAPTER, *PNDIS_M_DRIVER_BLOCK;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { PVOID QueryRoutine; ULONG Flags; PCWSTR Name; PVOID EntryContext; ULONG DefaultType; PVOID DefaultData; ULONG DefaultLength; } RTL_QUERY_REGISTRY_TABLE, *PRTL_QUERY_REGISTRY_TABLE;

static ULONG StoredType, StoredLength;
static unsigned char StoredData[64];

static NTSTATUS RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE Table, PVOID Context, PVOID Environment)
{
    for (; Table->QueryRoutine || Table->Name; Table++)
    {
        int IsString = StoredType == REG_SZ || StoredType == REG_EXPAND_SZ || StoredType == REG_MULTI_SZ;

        if (!(Table->Flags & RTL_QUERY_REGISTRY_DIRECT))
            continue;
        if ((Table->Flags & RTL_QUERY_REGISTRY_TYPECHECK) && (Table->DefaultType >> RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) != StoredType)
            return STATUS_OBJECT_TYPE_MISMATCH;
        if (IsString)
        {
            PUNICODE_STRING String = Table->EntryContext;
            String->Buffer = malloc(StoredLength);
            memcpy(String->Buffer, StoredData, StoredLength);
            String->Length = (USHORT)(StoredLength - sizeof(WCHAR));
            String->MaximumLength = (USHORT)StoredLength;
        }
        else if (StoredLength <= sizeof(ULONG))
        {
            memcpy(Table->EntryContext, StoredData, StoredLength);
        }
        else
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
    }
    return STATUS_SUCCESS;
}
static void RtlInitUnicodeString(PUNICODE_STRING s, PCWSTR t) { s->Buffer = (WCHAR *)t; s->Length = s->MaximumLength = 0; }
static NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT Pdo, int Property, ULONG Length, PVOID Buffer, PULONG Result)
{
    static const WCHAR Key[] = { '{', 'K', '}', '\\', '0', '0', '0', '1', 0 };
    *Result = sizeof(Key);
    if (Length < sizeof(Key))
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Buffer, Key, sizeof(Key));
    return STATUS_SUCCESS;
}
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag) { return calloc(1, Size); }
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { free(P); }
#define ExAllocatePool(t, n) ExAllocatePoolWithTag((t), (n), 0)
#define ExFreePool(p) ExFreePoolWithTag((p), 0)
static int Kept;
static UNICODE_STRING KeptName;
static void NdisKeepFirstMultiSzString(PUNICODE_STRING Name) { Kept++; KeptName = *Name; }
static PVOID Miniport;
static PVOID IoGetDriverObjectExtension(PDRIVER_OBJECT Driver, PVOID Id) { return &Miniport; }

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
static void StoreDword(void)
{
    StoredType = REG_DWORD;
    StoredLength = sizeof(ULONG);
    memset(StoredData, 0x41, sizeof(ULONG));
}
'''

EXPORT_NAME_MAIN = r'''
int main(void)
{
    struct { unsigned char Before[16]; UNICODE_STRING Name; unsigned char After[16]; } Slot;
    unsigned char Guard[16];
    NTSTATUS Status;

    memset(&Slot, 0xA5, sizeof(Slot));
    memset(Guard, 0xA5, sizeof(Guard));
    StoreDword();
    Status = Ndis6ReadExportName(NULL, &Slot.Name);
    Check(!NT_SUCCESS(Status), "an Export value of type REG_DWORD was read as the adapter's name");
    Check(!memcmp(Slot.Before, Guard, 16) && !memcmp(Slot.After, Guard, 16), "the read wrote outside the name");
    Check(Slot.Name.Length == 0 && Slot.Name.MaximumLength == 0 && Slot.Name.Buffer == NULL,
          "the name did not keep its empty default");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''

ADD_DEVICE_MAIN = r'''
int main(void)
{
    NTSTATUS Status;

    StoreDword();
    Status = NdisIAddDevice(NULL, NULL);
    Check(!NT_SUCCESS(Status), "an adapter was added although its Export value is a REG_DWORD");
    Check(!Kept || (KeptName.Length == 0 && KeptName.MaximumLength == 0 && KeptName.Buffer == NULL),
          "a device name made of the REG_DWORD's bytes was handed on");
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


def add_device_prefix(source):
    body = function(source, 'NdisIAddDevice')
    stop = body.index('  NdisKeepFirstMultiSzString(&ExportName);\n') + len('  NdisKeepFirstMultiSzString(&ExportName);\n')
    return body[:stop] + '  return STATUS_SUCCESS;\n}\n'


CASES = {
    'export_name': lambda read: function(read('60adapter.c'), 'Ndis6ReadExportName') + EXPORT_NAME_MAIN,
    'add_device': lambda read: add_device_prefix(read('miniport.c')) + ADD_DEVICE_MAIN,
}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
ndis = options.root / 'drivers/network/ndis/ndis'
read = lambda name: (ndis / name).read_text(errors='replace').replace('\r\n', '\n')
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + CASES[options.case](read))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
