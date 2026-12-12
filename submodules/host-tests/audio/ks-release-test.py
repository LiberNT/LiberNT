# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that kernel streaming objects survive two threads that drop the last references
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define NTAPI
#define KSDDKAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef void *PVOID;
typedef int LONG, NTSTATUS, BOOLEAN;
typedef unsigned int ULONG;
typedef unsigned short USHORT, WCHAR;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { int Empty; } LIST_ENTRY;
typedef struct { int x; } IKsAllocator, IKsFilter, IKsPin, IKsFilterFactory, IKsDevice, IKsControl, IKsProcessingObject, INonDelegatedUnknown;
typedef struct { void *OuterUnknown; } HEADER;
typedef struct { LONG ref; void *lpVtbl; } ALLOCATOR, *PALLOCATOR;
typedef struct { LONG ref; HEADER Header; void *lpVtblKsControl, *lpVtblKsProcessingObject; } IKsFilterImpl;
typedef struct { LONG ref; HEADER BasicHeader; } IKsPinImpl, KSIDEVICE_HEADER, *PKSIDEVICE_HEADER;
typedef struct { LONG ref; HEADER Header; LIST_ENTRY SymbolicLinkList; struct { PVOID Bag, FilterDescriptor; } FilterFactory; } IKsFilterFactoryImpl;
typedef struct { LONG m_RefCount; void *lpVtbl; } CBaseUnknownImpl;
typedef struct { LONG ReferenceCount; } KSIDEFAULTCLOCK, *PKSIDEFAULTCLOCK, *PKSDEFAULTCLOCK;
typedef struct { PVOID Create, Context; UNICODE_STRING ObjectClass; } KSOBJECT_CREATE_ITEM, *PKSOBJECT_CREATE_ITEM;
typedef PVOID KSDEVICE_HEADER;

static void (*Interfere)(void);
static int Freed;
static LONG InterlockedDecrement(LONG *Value)
{
    LONG Now = --*Value;
    void (*Other)(void) = Interfere;

    Interfere = NULL;
    if (Other) Other();
    return Now;
}
static void FreeItem(PVOID Item)
{
    if (Freed)
    {
        puts("FAIL freed twice");
        exit(1);
    }
    Freed++;
}
static void KsFreeObjectBag(PVOID Bag) { }
static BOOLEAN IsListEmpty(LIST_ENTRY *Head) { return TRUE; }
static void KspSetDeviceInterfacesState(LIST_ENTRY *List, BOOLEAN Enable) { }
static void KspFreeDeviceInterfaces(LIST_ENTRY *List) { }
static size_t Length16(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
static void RtlInitUnicodeString(PUNICODE_STRING s, const WCHAR *t)
{
    s->Buffer = (WCHAR *)t;
    s->Length = Length16(t) * sizeof(WCHAR);
    s->MaximumLength = s->Length + sizeof(WCHAR);
}
'''

MAIN = r'''
static %(object)s Object;
static void Drop(void) { %(call)s(%(pointer)s); }
int main(void)
{
    Object.%(count)s = 2;
    Interfere = Drop;
    %(check)s
    %(after)s
    return 0;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_]\w*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n'


def release(file, name, object_type, pointer, count='ref', frees=True, returns=True):
    def build(read):
        call = f'{name}({pointer})'
        check = f'if ({call} != 1) {{ puts("FAIL the count was read after another thread dropped it"); return 1; }}' if returns else f'{call};'
        return function(read(file), name) + MAIN % {
            'object': object_type, 'call': name, 'pointer': pointer, 'count': count, 'check': check,
            'after': 'assert(Freed == 1);' if frees else 'assert(Object.%s == 0);' % count}
    return build


def create_item(read):
    return r'''
static UNICODE_STRING Seen;
static NTSTATUS KspObjectFreeCreateItems(KSDEVICE_HEADER Header, PKSOBJECT_CREATE_ITEM Item) { Seen = Item->ObjectClass; return 0; }
''' + function(read('api.c'), 'KsFreeObjectCreateItem') + r'''
int main(void)
{
    WCHAR Text[] = L"PinRest";
    UNICODE_STRING Name = {6, 6, Text};

    assert(!KsFreeObjectCreateItem(NULL, &Name));
    if (Seen.Length != 6)
    {
        puts("FAIL read past the end of the counted name");
        return 1;
    }
    return 0;
}
'''


CASES = {
    'allocator': release('allocators.c', 'IKsAllocator_fnRelease', 'ALLOCATOR', '(void *)&Object.lpVtbl'),
    'clock': release('clocks.c', 'KsFreeDefaultClock', 'KSIDEFAULTCLOCK', '&Object', 'ReferenceCount', returns=False),
    'filter': release('filter.c', 'IKsFilter_fnRelease', 'IKsFilterImpl', '(void *)&Object.Header.OuterUnknown'),
    'filter_control': release('filter.c', 'IKsControl_fnRelease', 'IKsFilterImpl', '(void *)&Object.lpVtblKsControl', frees=False),
    'filter_processing': release('filter.c', 'IKsProcessingObject_fnRelease', 'IKsFilterImpl',
                                 '(void *)&Object.lpVtblKsProcessingObject', frees=False),
    'filter_factory': release('filterfactory.c', 'IKsFilterFactory_fnRelease', 'IKsFilterFactoryImpl',
                              '(void *)&Object.Header.OuterUnknown'),
    'pin': release('pin.c', 'IKsPin_fnRelease', 'IKsPinImpl', '(void *)&Object.BasicHeader.OuterUnknown'),
    'device': release('device.c', 'IKsDevice_fnRelease', 'KSIDEVICE_HEADER', '(void *)&Object.BasicHeader.OuterUnknown', frees=False),
    'base_unknown': release('unknown.c', 'INonDelegatedUnknown_fnRelease', 'CBaseUnknownImpl', '(void *)&Object.lpVtbl',
                            'm_RefCount', frees=False),
    'create_item_name': create_item,
}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
source = options.root / 'drivers/ksfilter/ks'
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + CASES[options.case](lambda name: (source / name).read_text(errors='replace').replace('\r\n', '\n')))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    '-o', str(binary), str(path)], check=True)
    raise SystemExit(1 if subprocess.run([str(binary)]).returncode else 0)
