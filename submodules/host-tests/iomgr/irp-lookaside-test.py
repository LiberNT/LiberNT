# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that freed fixed-size IRPs refill the I/O manager's lookaside lists
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "ntos/io/iomgr/iopacket.c").read_text()


def cut(start, end):
    first = source.index(start)
    return source[first:source.index(end, first)]


lookaside = cut("static\nPIRP\nIopAllocateIrpFromLookaside(", "PIOP_IRP_EXTENSION\nIopGetIrpExtension(")
allocate = cut("VOID\nNTAPI\nIoInitializeIrp(", "PIRP\nNTAPI\nIoAllocateIrpEx(")
release = cut("VOID\nNTAPI\nIoFreeIrp(", "VOID\nNTAPI\nIoReuseIrp(")

fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define ASSERT assert
#define TRUE 1
#define FALSE 0
#define TAG_IRP 0x20707249u
#define IO_TYPE_IRP 6
#define IO_NO_INCREMENT 0
#define IOP_FIXED_STACK_SIZE 8
#define IRP_QUOTA_CHARGED 0x01
#define IRP_ALLOCATED_MUST_SUCCEED 0x02
#define IRP_ALLOCATED_FIXED_SIZE 0x04
#define IRP_LOOKASIDE_ALLOCATION 0x08
#define POOL_QUOTA_FAIL_INSTEAD_OF_RAISE 8
typedef unsigned char UCHAR, BOOLEAN;
typedef char CCHAR;
typedef unsigned short USHORT;
typedef uint32_t ULONG;
typedef int32_t LONG, *PLONG;
typedef void VOID, *PVOID;
typedef unsigned char *PUCHAR;
typedef enum { NonPagedPool = 0 } POOL_TYPE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef struct _SLIST_ENTRY { struct _SLIST_ENTRY *Next; } SLIST_ENTRY, *PSLIST_ENTRY;
typedef struct { PSLIST_ENTRY Head; USHORT Depth; } SLIST_HEADER;
typedef struct { uint8_t Bytes[72]; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct
{
    SLIST_HEADER ListHead;
    USHORT Depth;
    POOL_TYPE Type;
    ULONG TotalAllocates, AllocateMisses, TotalFrees, FreeMisses;
} GENERAL_LOOKASIDE, *PGENERAL_LOOKASIDE;
typedef struct _IRP
{
    PVOID Reserved;
    short Type;
    USHORT Size;
    UCHAR AllocationFlags;
    CCHAR StackCount, CurrentLocation, ApcEnvironment;
    LIST_ENTRY ThreadListEntry;
    struct { struct { PIO_STACK_LOCATION CurrentStackLocation; PVOID IrpExtension; } Overlay; } Tail;
} IRP, *PIRP;
static struct { PIRP ReserveIrp; } IopReserveIrpAllocator;
static struct { UCHAR ApcStateIndex; } CurrentThread;
static GENERAL_LOOKASIDE IoSmallIrpLookaside, IoLargeIrpLookaside;
static unsigned PoolAllocations, PoolFrees;
#define KeGetCurrentThread() (&CurrentThread)
#define IoSizeOfIrp(n) ((USHORT)(sizeof(IRP) + (n) * sizeof(IO_STACK_LOCATION)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define InitializeListHead(l) ((l)->Flink = (l)->Blink = (l))
#define IsListEmpty(l) ((l)->Flink == (l))
#define InterlockedIncrement(p) (++*(p))
#define ExQueryDepthSList(h) ((h)->Depth)
static PSLIST_ENTRY InterlockedPopEntrySList(SLIST_HEADER *Head)
{
    PSLIST_ENTRY Entry = Head->Head;
    if (Entry) { Head->Head = Entry->Next; Head->Depth--; }
    return Entry;
}
static void InterlockedPushEntrySList(SLIST_HEADER *Head, PSLIST_ENTRY Entry)
{
    Entry->Next = Head->Head;
    Head->Head = Entry;
    Head->Depth++;
}
static PVOID ExAllocatePoolWithTag(POOL_TYPE Type, size_t Size, ULONG Tag)
{
    (void)Type; (void)Tag;
    PoolAllocations++;
    return calloc(1, Size);
}
static PVOID ExAllocatePoolWithQuotaTag(int Type, size_t Size, ULONG Tag)
{
    return ExAllocatePoolWithTag((POOL_TYPE)Type, Size, Tag);
}
static void ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    (void)Tag;
    PoolFrees++;
    free(Block);
}
static void IopFreeIrpExtension(PIRP Irp) { Irp->Tail.Overlay.IrpExtension = NULL; }
static void IopFreeReserveIrp(int Boost) { (void)Boost; }
""" + lookaside + allocate + release + r"""
static PIRP Allocate(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    PIRP Irp = IoAllocateIrp(StackSize, ChargeQuota);

    assert(Irp != NULL);
    Irp->CurrentLocation = Irp->StackCount + 1;
    return Irp;
}

int main(void)
{
    PIRP Irp;
    unsigned Before;

    IoSmallIrpLookaside.Depth = 4;
    IoLargeIrpLookaside.Depth = 4;

    Irp = Allocate(1, FALSE);
    assert(PoolAllocations == 1 && IoSmallIrpLookaside.AllocateMisses == 1);
    IoFreeIrp(Irp);
    assert(PoolFrees == 0 && ExQueryDepthSList(&IoSmallIrpLookaside.ListHead) == 1);
    Irp = Allocate(1, FALSE);
    assert(PoolAllocations == 1 && (Irp->AllocationFlags & IRP_LOOKASIDE_ALLOCATION));
    IoFreeIrp(Irp);
    assert(PoolFrees == 0);

    Irp = Allocate(3, FALSE);
    IoFreeIrp(Irp);
    assert(ExQueryDepthSList(&IoLargeIrpLookaside.ListHead) == 1);
    Before = PoolAllocations;
    Irp = Allocate(8, FALSE);
    assert(PoolAllocations == Before && Irp->StackCount == 8);
    IoFreeIrp(Irp);

    Before = PoolFrees;
    Irp = Allocate(1, TRUE);
    IoFreeIrp(Irp);
    assert(PoolFrees == Before + 1 && ExQueryDepthSList(&IoSmallIrpLookaside.ListHead) == 1);

    Before = PoolFrees;
    Irp = Allocate(12, FALSE);
    IoFreeIrp(Irp);
    assert(PoolFrees == Before + 1);

    {
        PIRP Held[6];
        unsigned Index;

        for (Index = 0; Index < 6; Index++)
            Held[Index] = Allocate(1, FALSE);
        Before = PoolFrees;
        for (Index = 0; Index < 6; Index++)
            IoFreeIrp(Held[Index]);
        assert(ExQueryDepthSList(&IoSmallIrpLookaside.ListHead) == 4 && PoolFrees == Before + 2);
    }

    puts("freed fixed-size IRPs refill their lookaside list");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "irp-lookaside"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-x", "c", "-", "-o", str(exe)],
                   input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
