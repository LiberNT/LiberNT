# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Exercise cold NTFS block fills across writes, invalidation, eviction and media errors
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cxx', default='c++')
args = parser.parse_args()
source = (args.root / 'sdk/lib/fslib/ntfslib_new/env/km/km.cpp').read_text()


def function(name):
    start = source.index('\n' + name + '(') + 1
    start = source.rindex('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', start) + 2]


fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <algorithm>
using std::min;
using ULONG = uint32_t;
using ULONGLONG = uint64_t;
using UCHAR = unsigned char;
using PUCHAR = UCHAR *;
using VOID = void;
using BOOLEAN = bool;
using NTSTATUS = int;
struct Device {int refs;};
using PDEVICE_OBJECT = Device *;
#define _In_
#define _In_opt_
#define _Inout_
#define _In_reads_bytes_(n)
#define TRUE true
#define FALSE false
#define ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define NTFS_CACHE_BLOCK_SIZE 4096u
#define NTFS_CACHE_BLOCK_SHIFT 12
#define NTFS_CACHE_WAYS 2
#define NTFS_CACHE_SET_MASK 1
#define NTFS_CACHE_EMPTY UINT64_MAX
#define NonPagedPoolNx 0
#define RtlCopyMemory memcpy
#define ExAllocatePoolUninitialized(p,n,t) malloc(n)
#define ExFreePoolWithTag(p,t) free(p)
struct NTFS_CACHE_SLOT {PDEVICE_OBJECT Owner; ULONGLONG Tag,Generation; bool Dirty; PUCHAR Data;};
static NTFS_CACHE_SLOT NtfsCacheSlots[4];
static ULONGLONG NtfsCacheWriteVersion[2];
static bool NtfsCacheReady = true, locked, failIo;
static int NtfsCacheMutex, NtfsCacheDirtyCount, reads;
static void ExAcquireFastMutex(int*) {assert(!locked); locked = true;}
static void ExReleaseFastMutex(int*) {assert(locked); locked = false;}
static void ObReferenceObject(Device *d) {++d->refs;}
static void ObDereferenceObject(Device *d) {assert(d->refs > 0); --d->refs;}
#define ObDereferenceObjectDeferDelete ObDereferenceObject
static NTSTATUS NtfsCacheWriteBackOne(Device*,ULONGLONG) {assert(!locked); return -1;}
static void (*duringIo)();
static NTSTATUS ReadDisk(Device*,ULONGLONG,ULONG length,PUCHAR buffer) {
    assert(!locked); ++reads; memset(buffer, 0x11, length);
    if (duringIo) duringIo();
    return failIo ? -1 : 0;
}
'''
types = source[source.index('struct _NTFS_BLOCK_READ\n'):source.index('NTFS_BLOCK_READ *\nNtfsPrepareBlockReadKm')]
methods = ['NtfsCacheProbe', 'NtfsCacheVictim', 'NtfsCacheInstall', 'NtfsCacheUpdateRange',
           'NtfsCacheInvalidateRange', 'NtfsCacheDropCleanRange', 'NtfsPrepareBlockReadKm', 'NtfsFetchBlockKm']
fixture += '\n' + types + 'using NTFS_BLOCK_READ = _NTFS_BLOCK_READ;\n' + '\n'.join(map(function, methods))
fixture += r'''
static Device device{};
static UCHAR fresh[4096];
static void invalidate() {NtfsCacheInvalidateRange(&device, 0, 4096);}
static void directWrite() {NtfsCacheUpdateRange(&device, 0, 4096, fresh);}
static void dropClean() {NtfsCacheDropCleanRange(&device, 0, 4096);}
static void replace() {NtfsCacheInstall(&device, 0, fresh);}
static void aba() {replace(); directWrite(); invalidate();}
static void unrelated() {NtfsCacheUpdateRange(&device, 4096, 4096, fresh);}
int main() {
    for (auto &s : NtfsCacheSlots) s.Tag = NTFS_CACHE_EMPTY;
    memset(fresh, 0xa5, sizeof(fresh));
    using Action = void (*)();
    Action actions[] = {nullptr, invalidate, directWrite, dropClean, replace, aba, unrelated};
    for (Action action : actions) {
        for (bool error : {false, true}) {
            invalidate(); duringIo = action; failIo = error;
            assert(!NtfsPrepareBlockReadKm(&device, 4095, 2));
            auto *read = NtfsPrepareBlockReadKm(&device, 1024, 1024);
            assert(read && device.refs == 1);
            NtfsFetchBlockKm(read);
            auto *slot = NtfsCacheProbe(&device, 0);
            bool expected = action == replace || (!error && (!action || action == unrelated));
            assert((slot != nullptr) == expected);
            if (slot) {
                assert(slot->Data[0] == (action == replace ? 0xa5 : 0x11));
                assert(!NtfsPrepareBlockReadKm(&device, 0, 4096));
            }
            invalidate();
            assert(!device.refs && !locked);
        }
    }
    assert(reads == 14);
    for (auto &s : NtfsCacheSlots) free(s.Data);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / 'test.cpp'
    path.write_text(fixture)
    executable = Path(tmp) / 'test'
    subprocess.run([args.cxx, '-std=c++17', '-O2', '-Wall', '-Werror', str(path), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
