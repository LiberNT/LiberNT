#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check final amd64 boot-image permissions on both virtual aliases
# COPYRIGHT:   Copyright 2026 LiberNT contributors
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
root = args.root.resolve()
source = (root / "bootloader/arch/amd64/archosl.c").read_text()
finalizer = re.search(r"^static\nBOOLEAN\nAmd64ProtectBootImages\(.*?^\}", source, re.M | re.S)
if not finalizer:
    raise RuntimeError("Missing amd64 boot-image finalizer")

fixture = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define _In_
#define TRUE 1
#define FALSE 0
#define MM_PAGE_SHIFT 12
#define MM_PAGE_SIZE 4096u
#define MM_PAGE_MASK 4095u
#define IMAGE_SIZEOF_SHORT_NAME 8
#define IMAGE_SCN_CNT_CODE 0x20u
#define IMAGE_SCN_MEM_DISCARDABLE 0x02000000u
#define IMAGE_SCN_MEM_EXECUTE 0x20000000u
#define IMAGE_SCN_MEM_READ 0x40000000u
#define IMAGE_SCN_MEM_WRITE 0x80000000u
#define max(a,b) ((a) > (b) ? (a) : (b))
#define OslTrace(...) ((void)0)
#define RtlCompareMemory(a,b,n) (memcmp(a,b,n) == 0 ? (n) : 0)
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef unsigned char BOOLEAN, UCHAR;
typedef void *PVOID;
typedef struct { UCHAR Name[8]; ULONG VirtualAddress, SizeOfRawData, Characteristics;
                 struct { ULONG VirtualSize; } Misc; } IMAGE_SECTION_HEADER, *PIMAGE_SECTION_HEADER;
#include <libernt/imageprotection.h>

typedef struct Link { struct Link *Flink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { LIST_ENTRY LoadOrderListHead; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
typedef struct { LIST_ENTRY InLoadOrderLinks; PVOID DllBase; ULONG SizeOfImage; }
    KLDR_DATA_TABLE_ENTRY, *PKLDR_DATA_TABLE_ENTRY;
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
typedef struct { struct { unsigned NumberOfSections; } FileHeader; IMAGE_SECTION_HEADER Sections[3]; }
    HEADERS, *PIMAGE_NT_HEADERS;
#define IMAGE_FIRST_SECTION(h) ((h)->Sections)
static HEADERS headers;
static const uintptr_t kernelBase = 0x800000, physicalBase = 0x100000;
static PVOID VaToPa(PVOID p) { return (uintptr_t)p == kernelBase ? (PVOID)physicalBase : p; }
static PIMAGE_NT_HEADERS RtlImageNtHeader(PVOID p) { return (uintptr_t)p == physicalBase ? &headers : NULL; }
typedef struct { ULONG Valid, Write, NoExecute; ULONG64 PageFrameNumber; } PTE, *PHARDWARE_PTE;
enum { Pages = 4 };
static PTE identity[Pages], kernel[Pages];
static PHARDWARE_PTE Amd64GetPte(ULONG64 a)
{
    if (a >= kernelBase && a < kernelBase + Pages * MM_PAGE_SIZE)
        return &kernel[(a - kernelBase) / MM_PAGE_SIZE];
    if (a >= physicalBase && a < physicalBase + Pages * MM_PAGE_SIZE)
        return &identity[(a - physicalBase) / MM_PAGE_SIZE];
    return NULL;
}
"""

checks = r"""
int main(void)
{
    LOADER_PARAMETER_BLOCK block;
    KLDR_DATA_TABLE_ENTRY module = {0};
    block.LoadOrderListHead.Flink = &module.InLoadOrderLinks;
    module.InLoadOrderLinks.Flink = &block.LoadOrderListHead;
    module.DllBase = (PVOID)kernelBase;
    module.SizeOfImage = Pages * MM_PAGE_SIZE;
    headers.FileHeader.NumberOfSections = 3;
    headers.Sections[0] = (IMAGE_SECTION_HEADER){".text",4096,0,IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ,{800}};
    headers.Sections[1] = (IMAGE_SECTION_HEADER){".data",8192,600,IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_READ,{0}};
    headers.Sections[2] = (IMAGE_SECTION_HEADER){"INIT",12288,0,IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_DISCARDABLE |
                                                IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ,{64}};
    for (unsigned i = 0; i < Pages; ++i)
        identity[i] = kernel[i] = (PTE){1,1,0,(physicalBase >> MM_PAGE_SHIFT) + i};
    assert(Amd64ProtectBootImages(&block));
    for (unsigned i = 0; i < Pages; ++i)
    {
        assert(kernel[i].Write == (i == 2));
        assert(kernel[i].NoExecute == (i == 0 || i == 2));
        assert(identity[i].Write == kernel[i].Write && identity[i].NoExecute);
        assert(identity[i].PageFrameNumber == kernel[i].PageFrameNumber);
    }
    ++identity[1].PageFrameNumber;
    assert(!Amd64ProtectBootImages(&block));
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temporary:
    directory = Path(temporary)
    test = directory / "aliases.c"
    binary = directory / "aliases.exe"
    test.write_text(fixture + finalizer.group() + checks)
    subprocess.run([args.cc, "-std=c11", "-I", root / "sdk/include", test, "-o", binary], check=True)
    subprocess.run([binary], check=True)
