#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     VHDX log entries and image regions whose length wraps the bounds check are rejected
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
source = (pathlib.Path(args.root) / 'drivers/storage/vhdmp/image.c').read_text()

helpers = ''.join(re.findall(r'(?m)^static (?:ULONG|ULONG64|VOID|BOOLEAN) (?:Get|Put)\w+\(.*\n', source))
helpers += re.search(r'(?m)^static ULONG64 AlignUp\(.*\n', source).group(0)
functions = ''
for name in ('Crc32c', 'RangeInFile', 'VhdxEntryValid'):
    match = re.search(r'(?ms)^static\n(?:\w+\n)+' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL: %s not found in image.c' % name)
        sys.exit(1)
    functions += match.group(0) + '\n'

fixture = r'''
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <sys/mman.h>
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned int ULONG, *PULONG;
typedef int LONG;
typedef unsigned long long ULONG64, *PULONG64;
typedef size_t SIZE_T;
typedef void VOID;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _In_reads_bytes_(x)
#define VHDX_LOG_SECTOR 4096
#define RtlCompareMemory(a, b, n) (memcmp((a), (b), (n)) ? 0 : (n))
#define InterlockedExchange(p, v) (*(p) = (v))
static ULONG Crc32cTable[256];
static volatile LONG Crc32cReady;
''' + helpers + functions + r'''
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)

static const UCHAR Guid[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

static void MakeEntry(PUCHAR Entry, ULONG Length)
{
    memcpy(Entry, "loge", 4);
    PutLe32(Entry + 8, Length);
    PutLe32(Entry + 12, 0);
    PutLe64(Entry + 16, 7);
    PutLe32(Entry + 24, 0);
    memcpy(Entry + 32, Guid, 16);
}

int main(void)
{
    const ULONG LogLength = 2 * VHDX_LOG_SECTOR;
    PUCHAR Map, Log;
    ULONG EntryLength = 0;
    ULONG64 Sequence = 0;

    /* the log buffer ends on a page nothing may read */
    Map = mmap(NULL, LogLength + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Map == MAP_FAILED)
        return 2;
    mprotect(Map + LogLength, 4096, PROT_NONE);
    Log = Map;

    MakeEntry(Log + VHDX_LOG_SECTOR, VHDX_LOG_SECTOR);
    PutLe32(Log + VHDX_LOG_SECTOR + 4, 0);
    PutLe32(Log + VHDX_LOG_SECTOR + 4, Crc32c(Log + VHDX_LOG_SECTOR, VHDX_LOG_SECTOR));
    CHECK(VhdxEntryValid(Log, LogLength, VHDX_LOG_SECTOR, Guid, &EntryLength, &Sequence));
    CHECK(EntryLength == VHDX_LOG_SECTOR);
    CHECK(Sequence == 7);

    MakeEntry(Log + VHDX_LOG_SECTOR, 2 * VHDX_LOG_SECTOR);
    CHECK(!VhdxEntryValid(Log, LogLength, VHDX_LOG_SECTOR, Guid, &EntryLength, &Sequence));

    MakeEntry(Log + VHDX_LOG_SECTOR, 0xFFFFF000);
    CHECK(!VhdxEntryValid(Log, LogLength, VHDX_LOG_SECTOR, Guid, &EntryLength, &Sequence));

    CHECK(RangeInFile(0, 4096, 4096));
    CHECK(RangeInFile(4096, 0, 4096));
    CHECK(!RangeInFile(4096, 1, 4096));
    CHECK(!RangeInFile(4097, 0, 4096));
    CHECK(!RangeInFile(0xFFFFFFFFFFF00000ULL, 0x200000, 1ULL << 30));
    CHECK(!RangeInFile(1ULL << 20, 0xFFFFFFFFFFFFF000ULL, 1ULL << 30));

    if (Failures)
        return 1;
    printf("vhdmp log entry and region bounds: ok\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    c = pathlib.Path(temp) / 'vhdmp-log-entry.c'
    exe = pathlib.Path(temp) / 'vhdmp-log-entry'
    c.write_text(fixture)
    subprocess.run([args.cc, '-O1', '-w', str(c), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    if result.returncode:
        print('FAIL: exit %d' % result.returncode)
    sys.exit(1 if result.returncode else 0)
