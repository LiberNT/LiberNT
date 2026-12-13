# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that a repeated TDI entity-list fetch sizes its buffer from the previous result
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "sdk/lib/tdilib/enum.c").read_text()
first = source.index("/* A generic thing-getting function")
enum = source[first:]

fixture = r"""
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int32_t NTSTATUS, LONG;
typedef uint32_t DWORD, ULONG, *PDWORD;
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char BOOLEAN;
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define IOCTL_TCP_QUERY_INFORMATION_EX 0x00120003
#define INFO_CLASS_GENERIC 0x100
#define INFO_TYPE_PROVIDER 0x100
#define ENTITY_LIST_ID 0
#define GENERIC_ENTITY 0
#define MAX_TDI_ENTITIES 4096
#define GetProcessHeap() NULL
#define HeapAlloc(h, f, n) malloc(n)
#define HeapFree(h, f, p) free(p)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap((p), (c), (v))
typedef struct { DWORD tei_entity, tei_instance; } TDIEntityID;
typedef struct { TDIEntityID toi_entity; DWORD toi_class, toi_type, toi_id; } TDIObjectID;
typedef struct { TDIObjectID ID; unsigned char Context[16]; } TCP_REQUEST_QUERY_INFORMATION_EX;
#define TCP_REQUEST_QUERY_INFORMATION_INIT { { { 0, 0 }, 0, 0, 0 }, { 0 } }
typedef struct { NTSTATUS Status; uintptr_t Information; } IO_STATUS_BLOCK;
static DWORD Entities;
static unsigned Ioctls;
static NTSTATUS NtDeviceIoControlFile(HANDLE File, HANDLE Event, PVOID Apc, PVOID Context, IO_STATUS_BLOCK *Iosb,
                                      ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    DWORD i;

    (void)File; (void)Event; (void)Apc; (void)Context; (void)Input; (void)InputLength;
    assert(Code == IOCTL_TCP_QUERY_INFORMATION_EX);
    Ioctls++;
    if (OutputLength < Entities * sizeof(TDIEntityID))
        return STATUS_BUFFER_TOO_SMALL;
    for (i = 0; i < Entities; i++)
    {
        ((TDIEntityID *)Output)[i].tei_entity = 0x401;
        ((TDIEntityID *)Output)[i].tei_instance = i;
    }
    Iosb->Information = Entities * sizeof(TDIEntityID);
    return STATUS_SUCCESS;
}
static NTSTATUS NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PVOID Timeout)
{
    (void)Handle; (void)Alertable; (void)Timeout;
    return STATUS_SUCCESS;
}
""" + enum + r"""
static DWORD Fetch(void)
{
    TDIEntityID *Set;
    DWORD Count = 0;

    Ioctls = 0;
    assert(tdiGetEntityIDSet((HANDLE)0x10, &Set, &Count) == STATUS_SUCCESS);
    assert(Count == Entities && Set[Count - 1].tei_instance == Count - 1);
    tdiFreeThingSet(Set);
    return Ioctls;
}

int main(void)
{
    Entities = 300;
    assert(Fetch() > 1);
    assert(Fetch() == 1);
    Entities = 310;
    assert(Fetch() == 1);
    Entities = 9;
    assert(Fetch() == 1);
    assert(Fetch() == 1);
    Entities = 2000;
    Fetch();
    assert(Fetch() == 1);
    puts("repeated entity-list fetches take one query");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "entity-list"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-Wno-sign-compare", "-fsanitize=address,undefined",
                    "-x", "c", "-", "-o", str(exe)], input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
