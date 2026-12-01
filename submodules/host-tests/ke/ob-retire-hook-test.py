# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A type's retire hook takes a zero-reference object at any IRQL without the reaper or the delete procedure, and the retired body is freed once
# COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)


def definition(source, name):
    index = source.index('\n' + name + '(')
    start = index
    while True:
        line_start = source.rfind('\n', 0, start) + 1
        line = source[line_start:start].strip()
        if line == '' or line.endswith('*/') or line.endswith(';') or line.endswith('}') or line.startswith('#'):
            break
        start = line_start - 1
    start = start + 1 if source[start] == '\n' else start
    depth = 1
    end = source.index('{', index) + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


reference = (root / 'ntos/ob/obreference.c').read_text()
lifetime = (root / 'ntos/ob/oblifetime.c').read_text()
code = definition(reference, 'ObpRetireObject') + definition(lifetime, 'ObpSetRetireHook') + definition(lifetime, 'ObpFreeRetiredObject')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define NTAPI
#define _In_
#define _In_opt_
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define PAGED_CODE() CHECK(Irql == PASSIVE_LEVEL)
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef intptr_t LONG_PTR;
typedef void *PVOID;
typedef struct { UCHAR Index; } OBJECT_TYPE, *POBJECT_TYPE;
typedef struct { LONG_PTR PointerCount; UCHAR TypeIndex; int Deferred, Deleted, Deallocated; long long Body; } OBJECT_HEADER, *POBJECT_HEADER;
typedef BOOLEAN (NTAPI *POB_RETIRE_HOOK)(PVOID Object);
#define OBJECT_TO_OBJECT_HEADER(o) ((POBJECT_HEADER)((char *)(o) - __builtin_offsetof(OBJECT_HEADER, Body)))
static const char *Scenario = "setup";
static KIRQL Irql;
static OBJECT_TYPE Types[3] = { { 0 }, { 1 }, { 2 } };
static POBJECT_TYPE ObTypeIndexTable[256] = { NULL, &Types[1], &Types[2] };
static POB_RETIRE_HOOK ObpRetireHooks[256];
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static POBJECT_TYPE ObpGetObjectTypeFromHeader(POBJECT_HEADER Header) { return ObTypeIndexTable[Header->TypeIndex]; }
static PVOID ReadPointerAcquire(PVOID *Pointer) { return __atomic_load_n(Pointer, __ATOMIC_ACQUIRE); }
static PVOID InterlockedExchangePointer(PVOID *Pointer, PVOID Value) { return __atomic_exchange_n(Pointer, Value, __ATOMIC_SEQ_CST); }
static void ObpDeferObjectDeletion(POBJECT_HEADER Header) { Header->Deferred++; }
static void ObpDeleteObject(PVOID Object, BOOLEAN FromWorker) { (void)FromWorker; OBJECT_TO_OBJECT_HEADER(Object)->Deleted++; }
static void ObpDeallocateObject(PVOID Object) { OBJECT_TO_OBJECT_HEADER(Object)->Deallocated++; }
static int HookCalls, HookTakes;
static KIRQL HookIrql;
static BOOLEAN NTAPI Hook(PVOID Object)
{
    HookCalls++;
    HookIrql = Irql;
    CHECK(OBJECT_TO_OBJECT_HEADER(Object)->PointerCount == 0);
    return HookTakes;
}
@CODE@
static OBJECT_HEADER New(UCHAR TypeIndex) { OBJECT_HEADER Header; memset(&Header, 0, sizeof(Header)); Header.TypeIndex = TypeIndex; return Header; }

int main(void)
{
    OBJECT_HEADER A, B, C, D, E;

    Scenario = "no-hook";
    A = New(1);
    ObpRetireObject(&A.Body, FALSE);
    CHECK(A.Deleted == 1 && A.Deferred == 0 && HookCalls == 0);
    Irql = DISPATCH_LEVEL;
    B = New(1);
    ObpRetireObject(&B.Body, FALSE);
    CHECK(B.Deferred == 1 && B.Deleted == 0);
    Irql = PASSIVE_LEVEL;

    Scenario = "hook-takes";
    ObpSetRetireHook(&Types[2], Hook);
    HookTakes = TRUE;
    C = New(2);
    ObpRetireObject(&C.Body, FALSE);
    CHECK(HookCalls == 1 && C.Deleted == 0 && C.Deferred == 0);
    Irql = DISPATCH_LEVEL;
    D = New(2);
    ObpRetireObject(&D.Body, FALSE);
    CHECK(HookCalls == 2 && HookIrql == DISPATCH_LEVEL && D.Deleted == 0 && D.Deferred == 0);
    Irql = PASSIVE_LEVEL;
    E = New(2);
    ObpRetireObject(&E.Body, TRUE);
    CHECK(HookCalls == 3 && E.Deleted == 0 && E.Deferred == 0);

    Scenario = "other-type-untouched";
    Irql = DISPATCH_LEVEL;
    A = New(1);
    ObpRetireObject(&A.Body, FALSE);
    CHECK(HookCalls == 3 && A.Deferred == 1);
    Irql = PASSIVE_LEVEL;

    Scenario = "free-retired";
    ObpFreeRetiredObject(&C.Body);
    ObpFreeRetiredObject(&D.Body);
    CHECK(C.Deallocated == 1 && C.Deleted == 0);
    CHECK(D.Deallocated == 1 && D.Deleted == 0);

    Scenario = "hook-declines";
    HookTakes = FALSE;
    A = New(2);
    ObpRetireObject(&A.Body, FALSE);
    CHECK(HookCalls == 4 && A.Deleted == 1);
    Irql = DISPATCH_LEVEL;
    B = New(2);
    ObpRetireObject(&B.Body, FALSE);
    CHECK(HookCalls == 5 && B.Deferred == 1);
    Irql = PASSIVE_LEVEL;

    Scenario = "hook-removed";
    ObpSetRetireHook(&Types[2], NULL);
    A = New(2);
    ObpRetireObject(&A.Body, FALSE);
    CHECK(HookCalls == 5 && A.Deleted == 1);

    printf("ob retire hook: 6 scenarios passed\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    c_file = pathlib.Path(directory) / 'hook.c'
    binary = pathlib.Path(directory) / 'hook'
    c_file.write_text(fixture.replace('@CODE@', code))
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', str(c_file), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=60)
