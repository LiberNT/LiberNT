#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Physical memory block regression
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
"""Build MmPhysicalMemoryBlock from a loader memory map that is not in address order."""
import argparse
import pathlib
import subprocess
import tempfile


def body(source, name):
    start = source.index(name + '(')
    start = source.index('{', start)
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start + 1:end - 1]


FIXTURE = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned long long ULONG64, PFN_NUMBER;
typedef unsigned long ULONG;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef enum { LoaderFree = 2, LoaderFirmwarePermanent = 9, LoaderBad = 4 } TYPE_OF_MEMORY;
typedef struct { LIST_ENTRY ListEntry; TYPE_OF_MEMORY MemoryType; PFN_NUMBER BasePage, PageCount; }
    MEMORY_ALLOCATION_DESCRIPTOR, *PMEMORY_ALLOCATION_DESCRIPTOR;
typedef struct { LIST_ENTRY MemoryDescriptorListHead; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
typedef struct { PFN_NUMBER BasePage, PageCount; } PHYSICAL_MEMORY_RUN, *PPHYSICAL_MEMORY_RUN;
typedef struct { ULONG NumberOfRuns; PFN_NUMBER NumberOfPages; PHYSICAL_MEMORY_RUN Run[1]; }
    PHYSICAL_MEMORY_DESCRIPTOR, *PPHYSICAL_MEMORY_DESCRIPTOR;
#define VOID void
#define NonPagedPool 0
#define ASSERT(x) assert(x)
#define RtlMoveMemory memmove
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - (size_t)&((t *)0)->f))
#define ExAllocatePoolWithTag(p, s, t) malloc(s)
static PPHYSICAL_MEMORY_DESCRIPTOR MmPhysicalMemoryBlock;
static int MiMemoryTypeIsInvisible(TYPE_OF_MEMORY Type) { return Type == LoaderFirmwarePermanent || Type == LoaderBad; }
static void MiBuildPhysicalMemoryBlock(PLOADER_PARAMETER_BLOCK LoaderBlock) { @BODY@ }

static const struct { PFN_NUMBER Base, Count; TYPE_OF_MEMORY Type; } Map[] =
{
    { 0xba8c5, 0x17, LoaderFree },
    { 0xa, 0x6, LoaderFree },
    { 0x10, 0x10, LoaderFirmwarePermanent },
    { 0x20, 0x80, LoaderFree },
    { 0x100, 0x700, LoaderFree },
    { 0x808, 0x3, LoaderFree },
    { 0x80c, 0x5, LoaderFree },
    { 0x900, 0xb9fc5, LoaderFree },
    { 0xba8dc, 0x4165, LoaderFree },
    { 0xbeb02, 0x9eb, LoaderFree },
    { 0xbf7ff, 0x6b1, LoaderFree },
    { 0xbfeb6, 0x3e, LoaderFree },
    { 0x100000, 0x40000, LoaderFree },
    { 0x40, 0x0, LoaderFree },
};

int main(void)
{
    static MEMORY_ALLOCATION_DESCRIPTOR Descriptors[sizeof(Map) / sizeof(Map[0])];
    LOADER_PARAMETER_BLOCK Block;
    PFN_NUMBER Pages = 0, Listed = 0;
    ULONG Index;

    Block.MemoryDescriptorListHead.Flink = Block.MemoryDescriptorListHead.Blink = &Block.MemoryDescriptorListHead;
    for (Index = 0; Index < sizeof(Map) / sizeof(Map[0]); Index++)
    {
        Descriptors[Index].BasePage = Map[Index].Base;
        Descriptors[Index].PageCount = Map[Index].Count;
        Descriptors[Index].MemoryType = Map[Index].Type;
        Descriptors[Index].ListEntry.Blink = Block.MemoryDescriptorListHead.Blink;
        Descriptors[Index].ListEntry.Flink = &Block.MemoryDescriptorListHead;
        Block.MemoryDescriptorListHead.Blink->Flink = &Descriptors[Index].ListEntry;
        Block.MemoryDescriptorListHead.Blink = &Descriptors[Index].ListEntry;
        if (!MiMemoryTypeIsInvisible(Map[Index].Type))
            Pages += Map[Index].Count;
    }
    MiBuildPhysicalMemoryBlock(&Block);
    assert(MmPhysicalMemoryBlock);
    for (Index = 0; Index < MmPhysicalMemoryBlock->NumberOfRuns; Index++)
    {
        PPHYSICAL_MEMORY_RUN Run = &MmPhysicalMemoryBlock->Run[Index];
        printf("run %lu: %llx-%llx\n", Index, Run->BasePage, Run->BasePage + Run->PageCount);
        assert(Run->PageCount != 0);
        assert(Index == 0 || Run->BasePage > Run[-1].BasePage + Run[-1].PageCount);
        Listed += Run->PageCount;
    }
    assert(MmPhysicalMemoryBlock->NumberOfRuns == 10);
    assert(MmPhysicalMemoryBlock->Run[5].BasePage == 0x900 && MmPhysicalMemoryBlock->Run[5].PageCount == 0xbe141);
    assert(Listed == Pages && MmPhysicalMemoryBlock->NumberOfPages == Pages);
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    for option in ('source', 'cc'):
        parser.add_argument('--' + option, required=True)
    args = parser.parse_args()
    source = pathlib.Path(args.source).read_text()
    fixture = FIXTURE.replace('@BODY@', body(source, 'MiBuildPhysicalMemoryBlock'))
    with tempfile.TemporaryDirectory(prefix='mm-physical-runs-') as directory:
        root = pathlib.Path(directory)
        test = root / 'test.c'
        test.write_text(fixture)
        exe = root / 'test'
        subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', str(test), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, timeout=10)


if __name__ == '__main__':
    main()
