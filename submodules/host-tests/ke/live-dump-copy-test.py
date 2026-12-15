#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A live dump writes copies of physical pages, never a mapping of the pages themselves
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

source = (pathlib.Path(args.root) / 'ntos/kd64/kddump.c').read_text()
match = re.search(r'(?ms)^static NTSTATUS KdpWritePhysicalPages\(.*?^\}\n', source)
if not match:
    print('FAIL: kddump.c writes live dump pages without copying them first (no KdpWritePhysicalPages)')
    sys.exit(1)

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, *PUCHAR;
typedef int32_t LONG, NTSTATUS;
typedef uint32_t ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONG64;
typedef size_t SIZE_T, *PSIZE_T;
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER, PHYSICAL_ADDRESS;
typedef struct { union { PVOID VirtualAddress; PHYSICAL_ADDRESS PhysicalAddress; }; } MM_COPY_ADDRESS;
#define _In_
#define _Inout_
#define _Out_writes_bytes_(n)
#define _In_reads_bytes_(n)
#define NTAPI
#define ASSERT(e) do { if (!(e)) { printf("FAIL: assertion %s\n", #e); Failures++; } } while (0)
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PARTIAL_COPY ((NTSTATUS)0x8000000DL)
#define MM_COPY_MEMORY_PHYSICAL 0x1
#define PAGE_SIZE 4096
static int Failures;
static UCHAR Ram[4 * PAGE_SIZE];
static UCHAR Written[4 * PAGE_SIZE];
static PVOID WrittenFrom;
static ULONG WrittenLength;
static int Mapped;
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, int Type) { (void)Type; (void)Length; Mapped++; return Ram + Address.QuadPart; }
static VOID MmUnmapIoSpace(PVOID Address, SIZE_T Length) { (void)Address; (void)Length; }
static NTSTATUS MmCopyMemory(PVOID Target, MM_COPY_ADDRESS Source, SIZE_T Bytes, ULONG Flags, PSIZE_T Done)
{
    if (Flags != MM_COPY_MEMORY_PHYSICAL) { *Done = 0; return -1; }
    memcpy(Target, Ram + Source.PhysicalAddress.QuadPart, Bytes);
    *Done = Bytes;
    return STATUS_SUCCESS;
}
static NTSTATUS KdpWriteDumpFileChunk(HANDLE File, HANDLE Event, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset)
{
    (void)File; (void)Event;
    WrittenFrom = Buffer;
    WrittenLength = Length;
    memcpy(Written + Offset->QuadPart, Buffer, Length);
    Offset->QuadPart += Length;
    return STATUS_SUCCESS;
}
''' + match.group(0) + r'''
int main(void)
{
    static UCHAR Buffer[2 * PAGE_SIZE];
    LARGE_INTEGER Offset;
    PHYSICAL_ADDRESS Address;
    ULONG i;

    for (i = 0; i < sizeof(Ram); i++)
        Ram[i] = (UCHAR)(i * 7 + 3);
    Offset.QuadPart = 0;
    Address.QuadPart = PAGE_SIZE;
    if (!NT_SUCCESS(KdpWritePhysicalPages(NULL, NULL, Address, 2 * PAGE_SIZE, Buffer, &Offset)))
        printf("FAIL: the write of two pages failed\n"), Failures++;
    if (WrittenFrom == (PVOID)(Ram + PAGE_SIZE) || Mapped)
        printf("FAIL: the dump file write was given a mapping of the physical pages\n"), Failures++;
    if (WrittenFrom != (PVOID)Buffer)
        printf("FAIL: the dump file write did not come from the caller's buffer\n"), Failures++;
    if (WrittenLength != 2 * PAGE_SIZE || memcmp(Written, Ram + PAGE_SIZE, 2 * PAGE_SIZE))
        printf("FAIL: the written bytes are not those of the physical pages\n"), Failures++;
    if (Offset.QuadPart != 2 * PAGE_SIZE)
        printf("FAIL: the file offset did not advance by the written length\n"), Failures++;
    if (Failures)
        return 1;
    printf("PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(path / 'test'), str(path / 'test.c')],
                           capture_output=True, text=True)
    if build.returncode:
        print(build.stdout + build.stderr)
        print('FAIL: the fixture does not build')
        sys.exit(1)
    run = subprocess.run([str(path / 'test')], capture_output=True, text=True)
    print(run.stdout, end='')
    sys.exit(run.returncode)
