# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the names NDIS builds for lightweight and intermediate adapters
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
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define NDIS_STATUS_RESOURCES ((NTSTATUS)0xC000009A)
#define NDIS_STATUS_INVALID_PARAMETER ((NTSTATUS)0xC0010015)
#define UNICODE_NULL 0
#define UNICODE_STRING_MAX_BYTES ((USHORT)65534)
#define RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE 1
#define REG_DWORD 4
#define PagedPool 1
#define NDIS6_ADAPTER_TAG 0
#define FILE_DEVICE_PHYSICAL_NETCARD 0x17
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
typedef int NTSTATUS, BOOLEAN, NDIS_STATUS;
typedef unsigned int ULONG, *PULONG, NET_IFTYPE, *PNET_IFTYPE;
typedef unsigned short USHORT, WCHAR;
typedef unsigned char UCHAR, *PUCHAR;
typedef const WCHAR *PCWSTR;
typedef void *PVOID, *NDIS_HANDLE;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;
typedef struct { unsigned char b[16]; } GUID;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;

static size_t wcslen_(PCWSTR s) { size_t n = 0; while (s[n]) n++; return n; }
#define wcslen wcslen_
static void RtlInitEmptyUnicodeString(PUNICODE_STRING s, WCHAR *b, USHORT n) { s->Buffer = b; s->Length = 0; s->MaximumLength = n; }
static NTSTATUS RtlAppendUnicodeToString(PUNICODE_STRING d, PCWSTR s)
{
    size_t n = wcslen_(s) * sizeof(WCHAR);
    if (d->Length + n > d->MaximumLength)
        return 0xC0000023;
    memcpy((UCHAR *)d->Buffer + d->Length, s, n);
    d->Length += (USHORT)n;
    if (d->Length + sizeof(WCHAR) <= d->MaximumLength)
        d->Buffer[d->Length / sizeof(WCHAR)] = 0;
    return 0;
}
static NTSTATUS RtlAppendUnicodeStringToString(PUNICODE_STRING d, PCUNICODE_STRING s)
{
    if (d->Length + s->Length > d->MaximumLength)
        return 0xC0000023;
    memcpy((UCHAR *)d->Buffer + d->Length, s->Buffer, s->Length);
    d->Length += s->Length;
    return 0;
}
static void RtlFreeUnicodeString(PUNICODE_STRING s) { free(s->Buffer); s->Buffer = NULL; }
'''

LWM = r'''
#define GUARD 70000
static const WCHAR GuidText[] = { '{', 'G', '}', 0 };
static UCHAR *Block;
static size_t BlockSize;
static ULONG PathChars;
static NTSTATUS RtlStringFromGUID(const GUID *Guid, PUNICODE_STRING s)
{
    s->Buffer = malloc(sizeof(GuidText));
    memcpy(s->Buffer, GuidText, sizeof(GuidText));
    s->Length = 6;
    s->MaximumLength = 8;
    return 0;
}
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    Block = malloc(Size + GUARD);
    memset(Block + Size, 0xA5, GUARD);
    BlockSize = Size;
    return Block;
}
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { if (P != Block) free(P); }
static NTSTATUS Ndis6QueryRegistryValue(PCUNICODE_STRING Key, PCWSTR Value, PKEY_VALUE_PARTIAL_INFORMATION *Information)
{
    size_t Length = Value[0] ? sizeof(ULONG) : 8 * sizeof(ULONG) + (PathChars + 1) * sizeof(WCHAR);
    PKEY_VALUE_PARTIAL_INFORMATION Info = calloc(1, sizeof(*Info) + Length);
    ULONG i;

    Info->DataLength = (ULONG)Length;
    if (Value[0])
    {
        Info->Type = REG_DWORD;
        *(PULONG)Info->Data = 6;
    }
    else
    {
        WCHAR *Path = (WCHAR *)&Info->Data[8 * sizeof(ULONG)];
        for (i = 0; i < PathChars; i++)
            Path[i] = 'a' + i % 26;
    }
    *Information = Info;
    return 0;
}
'''

LWM_MAIN = r'''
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

static int GuardIntact(void)
{
    size_t i;
    for (i = 0; i < GUARD; i++)
    {
        if (Block[BlockSize + i] != 0xA5)
            return 0;
    }
    return 1;
}

int main(void)
{
    GUID Guid = { { 0 } };
    NET_IFTYPE Type;
    UNICODE_STRING Path;
    NTSTATUS Status;

    PathChars = 32760;
    Block = NULL;
    Status = Ndis6ReadLwmInterface(&Guid, &Type, &Path);
    Check(!NT_SUCCESS(Status), "a configuration path longer than a counted string can hold was accepted");
    Check(!Block || GuardIntact(), "the configuration path was copied past the end of its block");

    PathChars = 20;
    Block = NULL;
    Status = Ndis6ReadLwmInterface(&Guid, &Type, &Path);
    Check(NT_SUCCESS(Status) && Type == 6 && Block && GuardIntact() && Path.Length == (43 + 20) * sizeof(WCHAR) &&
          Path.Buffer[43] == 'a' && Path.Buffer[Path.Length / 2] == 0,
          "a configuration path of normal length was not built after the hive prefix");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''

IM = r'''
typedef void *PNDIS6_DRIVER_BLOCK, *PDRIVER_OBJECT, *PDEVICE_OBJECT, *PNDIS6_ADAPTER_EXT;
typedef struct _LOGICAL_ADAPTER { int Unused; } LOGICAL_ADAPTER, *PLOGICAL_ADAPTER;
typedef struct { int Unused; } LIST_ENTRY;
typedef int KSPIN_LOCK;
typedef unsigned char KIRQL;
static UNICODE_STRING Created;
static int Live;
static PVOID Allocate(size_t Size) { Live++; return calloc(1, Size); }
static BOOLEAN RtlCreateUnicodeString(PUNICODE_STRING d, PCWSTR s)
{
    size_t n = wcslen_(s) * sizeof(WCHAR);
    d->Buffer = Allocate(n + sizeof(WCHAR));
    memcpy(d->Buffer, s, n + sizeof(WCHAR));
    d->Length = (USHORT)n;
    d->MaximumLength = (USHORT)(n + sizeof(WCHAR));
    return TRUE;
}
static NTSTATUS RtlDuplicateUnicodeString(ULONG Flags, PCUNICODE_STRING s, PUNICODE_STRING d)
{
    USHORT n = s->Length + ((Flags & RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE) ? sizeof(WCHAR) : 0);
    d->Buffer = Allocate(n);
    memcpy(d->Buffer, s->Buffer, s->Length);
    if (Flags & RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE)
        d->Buffer[s->Length / sizeof(WCHAR)] = 0;
    d->Length = s->Length;
    d->MaximumLength = n;
    return 0;
}
static void Free(PUNICODE_STRING s) { if (s->Buffer) { Live--; free(s->Buffer); } }
#define RtlFreeUnicodeString Free
static NTSTATUS IoCreateDevice(PDRIVER_OBJECT Driver, ULONG Size, PUNICODE_STRING Name, ULONG Type, ULONG Characteristics,
                               BOOLEAN Exclusive, PDEVICE_OBJECT *Device)
{
    Created.Length = Name->Length;
    Created.MaximumLength = Name->MaximumLength;
    Created.Buffer = malloc(Name->MaximumLength);
    memcpy(Created.Buffer, Name->Buffer, Name->MaximumLength);
    return STATUS_OBJECT_NAME_COLLISION;
}
'''

IM_MAIN = r'''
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

int main(void)
{
    static WCHAR Text[] = { '\\', 'D', 'e', 'v', 'i', 'c', 'e', '\\', 'I', 'm', '1', 'X', 'Y', 'Z', 0 };
    UNICODE_STRING Name = { 11 * sizeof(WCHAR), sizeof(Text), Text };
    PLOGICAL_ADAPTER Adapter;
    int Block = 0;
    NTSTATUS Status;

    Status = Ndis6CreateImInstance(&Block, &Block, &Name, NULL, &Adapter);
    Check(Status == STATUS_OBJECT_NAME_COLLISION && Created.Length == Name.Length && !memcmp(Created.Buffer, Text, Name.Length),
          "the device was created with characters that follow the counted name");
    Check(Created.MaximumLength >= Created.Length + sizeof(WCHAR) && Created.Buffer[Created.Length / sizeof(WCHAR)] == 0,
          "the device name is not terminated within its buffer");
    Check(Live == 0, "the copy of the name was not freed when the device could not be created");
    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w ]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


def create_prefix(source):
    body = function(source, 'Ndis6CreateImInstance')
    create = body.index('IoCreateDevice(')
    stop = body.index('        return Status;\n    }\n', create) + len('        return Status;\n    }\n')
    return body[:stop] + '    return Status;\n}\n'


CASES = {
    'lwm_path': lambda source: LWM + function(source, 'Ndis6ReadLwmInterface') + LWM_MAIN,
    'im_name': lambda source: IM + function(source, 'Ndis6FreeAdapterName') + create_prefix(source) + IM_MAIN,
}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
source = (options.root / 'drivers/network/ndis/ndis/60adapter.c').read_text(errors='replace').replace('\r\n', '\n')
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + CASES[options.case](source))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
