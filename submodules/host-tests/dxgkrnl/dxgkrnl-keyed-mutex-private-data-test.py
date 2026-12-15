#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An acquire returns the private data of the release it consumed, whatever a later release does
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root) / 'drivers/directx/dxgkrnl'
source = (root / 'keyedmutex.c').read_text()


def function(name):
    match = re.search(r'(?ms)^(?:static )?NTSTATUS\n%s\(.*?^\}\n' % name, source)
    if match is None:
        print('FAIL %s found' % name)
        sys.exit(1)
    return match.group(0)


core = (root / 'keyedmutex_core.c').read_text()
header = (root / 'keyedmutex_core.h').read_text()
fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int32_t LONG, NTSTATUS;
typedef uint32_t ULONG, UINT, D3DKMT_HANDLE;
typedef uint64_t UINT64, ULONGLONG;
typedef int64_t LONGLONG;
typedef size_t SIZE_T;
typedef unsigned char BOOLEAN, UCHAR;
typedef void VOID, *PVOID;
typedef char KPROCESSOR_MODE;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
#define TRUE 1
#define CONST const
#define FALSE 0
#define _In_
#define _In_opt_
#define _Inout_
#define _Inout_opt_
#define _Out_
#define _Out_opt_
#define _Out_writes_bytes_opt_(x)
#define _Must_inspect_result_
#define FORCEINLINE static inline
#define PAGED_CODE()
#define ASSERT(x) do { if (!(x)) { printf("FAIL assertion %s\n", #x); exit(1); } } while (0)
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_TIMEOUT 0x102
#define STATUS_USER_APC 0xc0
#define STATUS_ABANDONED 0x80
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xc000000d)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xc000009a)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define UserRequest 0
#define PagedPool 1
#define NonPagedPool 0
#define TAG_DXGK_KEYEDMUTEX 0
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define ExAllocatePoolWithTag(t, n, g) malloc(n)
#define ExFreePoolWithTag(p, g) free(p)
''' + '\n'.join(re.findall(r'(?m)^#define DXGK\w*KEYED\w* .*$', source)) + '\n' + \
    re.sub(r'(?m)^#(?:include|pragma).*$', '', header) + re.sub(r'(?m)^#include.*$', '', core) + r'''
typedef struct
{
    int Lock, StateChanged;
    DXGK_KEYED_MUTEX_STATE State;
    PVOID Owner, PrivateRuntimeData;
    ULONG PrivateRuntimeDataSize;
} DXGKRNL_KEYED_MUTEX, *PDXGKRNL_KEYED_MUTEX;
typedef struct { D3DKMT_HANDLE hKeyedMutex; UINT64 Key; PLARGE_INTEGER pTimeout; UINT64 FenceValue; PVOID pPrivateRuntimeData; UINT PrivateRuntimeDataSize; } D3DKMT_ACQUIREKEYEDMUTEX2;
static DXGKRNL_KEYED_MUTEX Mutex;
static int Races;
static void ExAcquireFastMutex(int *Lock) { ASSERT(*Lock == 0); *Lock = 1; }
/* The next owner hands the mutex on as soon as the lock is free. */
static void ExReleaseFastMutex(int *Lock)
{
    ASSERT(*Lock == 1);
    *Lock = 0;
    if (Mutex.State.Owned && !Races++)
    {
        memset(Mutex.PrivateRuntimeData, 0xdd, Mutex.PrivateRuntimeDataSize);
        free(Mutex.PrivateRuntimeData);
        Mutex.PrivateRuntimeData = malloc(8);
        memcpy(Mutex.PrivateRuntimeData, "later..", 8);
        Mutex.PrivateRuntimeDataSize = 8;
    }
}
static void KeQuerySystemTime(PLARGE_INTEGER Time) { Time->QuadPart = 0; }
static void KeClearEvent(int *Event) { *Event = 0; }
static int ExGetPreviousMode(void) { return 1; }
#define KeWaitForSingleObject(...) STATUS_TIMEOUT
static NTSTATUS DxgkpReferenceKeyedMutexByHandle(D3DKMT_HANDLE Handle, PDXGKRNL_KEYED_MUTEX *Out, PVOID *Owner) { (void)Handle; *Out = &Mutex; *Owner = &Mutex; return 0; }
static void DxgkpDereferenceKeyedMutex(PDXGKRNL_KEYED_MUTEX Object) { (void)Object; }
static NTSTATUS DxgkpCopyToUserBuffer(PVOID To, const void *From, SIZE_T Size, KPROCESSOR_MODE Mode) { (void)Mode; memcpy(To, From, Size); return 0; }
''' + function('DxgkpAcquireKeyedMutexCommon') + function('DxgkAcquireKeyedMutex2') + r'''
int main(void)
{
    char Data[16] = { 0 };
    D3DKMT_ACQUIREKEYEDMUTEX2 Acquire = { 1, 0, NULL, 0, Data, sizeof(Data) };
    NTSTATUS Status;

    DxgkKeyedMutexCoreInitialize(&Mutex.State, 0);
    Mutex.PrivateRuntimeData = malloc(8);
    memcpy(Mutex.PrivateRuntimeData, "first..", 8);
    Mutex.PrivateRuntimeDataSize = 8;
    Status = DxgkAcquireKeyedMutex2(&Acquire, 1);
    if (Status != 0) { printf("FAIL the acquire returned %#x\n", Status); return 1; }
    if (Races == 0) { printf("FAIL the later release did not run\n"); return 1; }
    if (memcmp(Data, "first..", 8) != 0) { printf("FAIL the acquire returned another release's private data\n"); return 1; }
    return 0;
}
'''
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(fixture)
    build = subprocess.run([args.cc, '-std=gnu11', '-g', '-fsanitize=address', '-o', str(binary), str(path)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stderr + 'FAIL fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    errors = re.search(r'AddressSanitizer: ([\w-]+)', run.stderr)
    if errors:
        print('FAIL ' + errors.group(1))
print('keyed mutex private data: %s' % ('FAIL' if run.returncode else 'PASS'))
sys.exit(run.returncode != 0)
