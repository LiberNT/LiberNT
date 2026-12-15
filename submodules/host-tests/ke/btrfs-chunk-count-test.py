# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Add chunks to Btrfs volumes with few and with many of them
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define _In_
#define _Inout_
#define _Out_
#define _In_reads_bytes_(x)
#define VOID void
#define TRUE 1
#define FALSE 0
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory memcpy
#define ASSERT(x) ((x) ? (void)0 : Fail(#x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_DISK_FULL ((NTSTATUS)0xC000007F)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_FILE_CORRUPT_ERROR ((NTSTATUS)0xC0000102)
#define PagedPool 1
#define TAG_BTRFS 0
#define BTRFS_UUID_SIZE 16
#define ExAllocatePoolZero(t, n, g) calloc(1, (n))
#define ExFreePoolWithTag(p, g) free(p)
#define ExIsResourceAcquiredExclusiveLite(r) (*(r))
typedef int32_t NTSTATUS;
typedef uint8_t UCHAR, BOOLEAN;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
'''

STUBS = r'''
typedef struct
{
    PBTRFS_CHUNK_MAP *Chunks;
    ULONG ChunkCount, ChunkCapacity, SectorSize;
    ULONGLONG DeviceId;
    int TreeLock, TransActive, SpaceLoaded;
    struct { ULONGLONG TotalBytes; struct { UCHAR Uuid[BTRFS_UUID_SIZE]; } DevItem; } Super;
} BTRFS_VCB, *PBTRFS_VCB;

static struct { ULONGLONG Logical, Stripe; USHORT Copies; int Spaces, Items; } Made;
static NTSTATUS BtrfsFindDeviceHole(PBTRFS_VCB v, ULONGLONG n, PULONGLONG Start, PULONGLONG Length) { *Start = 0x100000; *Length = n; return STATUS_SUCCESS; }
static NTSTATUS BtrfsAddSpace(PBTRFS_VCB v, ULONGLONG l, ULONGLONG n, ULONGLONG t) { Made.Spaces++; return STATUS_SUCCESS; }
static NTSTATUS BtrfsInsertChunkItems(PBTRFS_VCB v, ULONGLONG l, PBTRFS_CHUNK c, ULONG n, ULONGLONG s)
{
    Made.Items++; Made.Logical = l; Made.Stripe = s; Made.Copies = c->StripeCount;
    for (USHORT i = 0; i < c->StripeCount; i++) if (c->Stripes[i].DeviceId != 1 || c->Stripes[i].Offset != 0x100000 + i * s) Fail("a copy is in the wrong place");
    return STATUS_SUCCESS;
}
'''

MAIN = r'''
static BTRFS_VCB Volume = {.SectorSize = 4096, .DeviceId = 1, .TreeLock = 1, .TransActive = 1, .SpaceLoaded = 1, .Super = {1ULL << 50}};
static NTSTATUS Add(ULONGLONG Logical, ULONGLONG Length, ULONGLONG Type)
{
    BTRFS_CHUNK c = {0};
    c.Length = Length; c.Type = Type; c.StripeLength = BTRFS_STRIPE_LEN; c.StripeCount = 1; c.SubStripes = 1; c.Stripes[0].DeviceId = 1;
    return BtrfsAddChunk(&Volume, Logical, &c, BTRFS_CHUNK_FIXED_SIZE + sizeof(BTRFS_STRIPE));
}
static int Sorted(ULONG Count)
{
    if (Volume.ChunkCount != Count) return 0;
    for (ULONG i = 1; i < Count; i++) if (Volume.Chunks[i - 1]->Logical + Volume.Chunks[i - 1]->Length > Volume.Chunks[i]->Logical) return 0;
    return 1;
}
/* A volume with so many chunks gets one more, behind all of them */
static int Grow(ULONG Count, ULONGLONG Profile)
{
    const ULONGLONG Type = BTRFS_BLOCK_GROUP_DATA | Profile;
    for (ULONG i = 0; i < Count; i++) if (Add(i * BTRFS_STRIPE_LEN, BTRFS_STRIPE_LEN, Type)) return 0;
    if (BtrfsCreateBlockGroup(&Volume, BTRFS_BLOCK_GROUP_DATA)) return 0;
    return Sorted(Count + 1) && Made.Logical == Count * BTRFS_STRIPE_LEN && Made.Stripe == BTRFS_MAX_DATA_STRIPE && Made.Spaces == 1 && Made.Items == 1 &&
           Made.Copies == (Profile ? 2 : 1) && Volume.Chunks[Count]->Logical == Made.Logical;
}
static int First(void) { return Grow(0, 0); }
static int One(void) { return Grow(1, 0); }
static int Twice(void) { return Grow(3, BTRFS_BLOCK_GROUP_DUP); }
static int Most(void) { return Grow(65535, 0); }
static int OneMore(void) { return Grow(65536, 0); }
static int Many(void) { return Grow(70000, BTRFS_BLOCK_GROUP_DUP); }
/* Where a chunk goes does not depend on when it comes */
static int Backwards(void) { for (ULONG i = 100; i > 0; i--) if (Add(i * BTRFS_STRIPE_LEN, BTRFS_STRIPE_LEN, 1)) return 0; return Sorted(100); }
static int Mixed(void) { for (ULONG i = 0; i < 101; i++) if (Add((i * 37 % 101) * BTRFS_STRIPE_LEN, BTRFS_STRIPE_LEN, 1)) return 0; return Sorted(101) && Volume.Chunks[0]->Logical == 0; }
static int Again(void) { return !Add(BTRFS_STRIPE_LEN, 2 * BTRFS_STRIPE_LEN, 1) && !Add(2 * BTRFS_STRIPE_LEN, BTRFS_STRIPE_LEN, 1) && Sorted(1); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        alarm(30);
        Result = Test() ? 0 : 1;
        fflush(stdout);
        _exit(Result);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, !WIFSIGNALED(Result) ? "" : WTERMSIG(Result) == SIGALRM ? " (does not end)" : " (crashed)");
}
int main(void)
{
    Case("block group on a volume without chunks", First);
    Case("block group on a volume with one chunk", One);
    Case("block group with two copies", Twice);
    Case("block group on a volume with 65535 chunks", Most);
    Case("block group on a volume with 65536 chunks", OneMore);
    Case("block group with two copies on a volume with 70000 chunks", Many);
    Case("chunks from the last to the first", Backwards);
    Case("chunks in no order", Mixed);
    Case("chunk inside another one", Again);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/filesystems/btrfs'
disk, private, chunk, group = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('btrfsfmt.h', 'btrfsp.h', 'chunk.c', 'blockgrp.c'))


def structure(source, name):
    return re.search(r'(?m)^typedef struct _' + name + r'\n\{.*?^\}[^;]*;\n', source, re.S).group(0)


def function(source, result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


code = [PREFIX, *re.findall(r'(?m)^#define BTRFS_(?:BLOCK_GROUP_\w+|STRIPE_LEN|CHUNK_FIXED_SIZE) (?:.*\\\n)*.*$', disk), '#pragma pack(push, 1)', structure(disk, 'BTRFS_STRIPE'), structure(disk, 'BTRFS_CHUNK'), '#pragma pack(pop)',
        structure(private, 'BTRFS_CHUNK_MAP'), *re.findall(r'(?m)^#define BTRFS_(?:MAX|LARGE)_\w+ .*$', group), *re.findall(r'(?m)^#define BTRFS_EXTENT_TREE_OBJECTID .*$', disk), STUBS,
        function(chunk, 'PBTRFS_CHUNK_MAP', 'BtrfsFindChunk'), function(chunk, 'NTSTATUS', 'BtrfsAddChunk'), function(group, 'ULONGLONG', 'BtrfsProfileOf'), function(group, 'NTSTATUS', 'BtrfsCreateBlockGroup'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('#include <signal.h>\n' + '\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
